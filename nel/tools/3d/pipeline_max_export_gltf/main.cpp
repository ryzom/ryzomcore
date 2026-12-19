/**
 * \file main.cpp
 * \brief max2gltf: whole-.max-file conversion to glTF 2.0 with nel_* extras (wiki
 * drafts/max2gltf_plan.md stage 1). Branches at the pre-build model: the same scene_lib/
 * mesh_eval/material_build/mesh_build extraction the direct .shape exporter consumes feeds the
 * glTF encoder, so glTF fidelity measures format loss only, never decode drift. One .gltf +
 * .bin per .max: the full node hierarchy (every node, bit-exact TRS extras), evaluated meshes
 * on the nodes the shape process would export (plus LOD slaves, which the direct route folds
 * into their parent's CMeshMultiLod), materials as PBR interop + exact nel_* extras, and the
 * per-node NeL appdata the shape build consumes downstream.
 *
 * Node selection replicates pipeline_max_export_shape's exportFile; special shape classes the
 * mesh path can't carry yet (water/flare/remanence/wavemaker) tag the node with nel_skip_class
 * instead of a mesh — the differential harness buckets them like the direct route's SKIP lines.
 * Physique skinning and MRM morph targets ARE carried (nel_skin_*, nel_bs_* — stage 2).
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5
 */

/*
 * Copyright (C) 2026  by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE.  If not, see
 * <http://www.gnu.org/licenses/>.
 */

#include <nel/misc/cmd_args.h>
#include <nel/misc/types_nl.h>

// MSVC 9.0 (VS2008) has no C99 snprintf; _snprintf is equivalent for our fixed-size formatting.
#if defined(_MSC_VER) && _MSC_VER < 1900
#define snprintf _snprintf
#endif

#include <nel/misc/app_context.h>
#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>
#include <nel/3d/register_3d.h>
#include <nel/3d/animation.h>
#include <nel/3d/u_track.h>
#include <nel/misc/mem_stream.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "../pipeline_max_export_shape/scene_lib.h"
#include "../pipeline_max_export_common/db_path.h"
#include "../pipeline_max_export_common/xref_resolve.h"
#include "../pipeline_max_export_shape/mesh_eval.h"
#include "../pipeline_max_export_shape/material_build.h"
#include "../pipeline_max_export_shape/mesh_build.h"
#include "../pipeline_max_export_shape/interface_build.h"
#include "../pipeline_max_export_shape/anim_build.h"
#include "../pipeline_max_export_shape/water_build.h"
#include "../pipeline_max_export_shape/remanence_build.h"
#include "../pipeline_max_export_shape/flare_build.h"
#include "../pipeline_max_export_common/physique_skin.h"
#include "../pipeline_max_export_common/biped_rig.h"
#include "../pipeline_max_export_common/export_ids.h"
#include "../pipeline_max_export_common/max_scene.h"
#include "../pipeline_max/builtin/control_keyframer.h"
#include "../pipeline_max_export_common/node_props.h"
#include "../pipeline_max_export_common/tool_args.h"
#include "../pipeline_max_export_zone/pmb_zone_gltf.h"
#include "../pipeline_max_export_zone/zone_export.h"

#include <nel/3d/shape.h>
#include <nel/3d/mesh_mrm_skinned.h>
#include <nel/3d/seg_remanence_shape.h>
#include <nel/3d/vertex_buffer.h>
#include <nel/3d/index_buffer.h>
#include <nel/3d/bezier_patch.h>

#include "../pipeline_max/builtin/control_transform.h"
#include "../pipeline_max/builtin/scene_impl.h"
#include "../pipeline_max/builtin/i_node.h"
#include "../pipeline_max/builtin/node_impl.h"

#include "gltf_build.h"
#include "../nel_gltf/gltf_special_shape.h"
#include "../nel_gltf/gltf_node_props.h"
#include "../nel_gltf/mesh_shape_build.h"
#include "../nel_gltf/shape_export_bytes.h"
#include "../nel_gltf/hex_blob.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;
using namespace MAXMATH;
using namespace SCENELIB;
using namespace MESHEVAL;
using namespace MATBUILD;
using namespace MESHBUILD;
using namespace GLTFBUILD;
using namespace NLGLTF;
using namespace PMAX_RIG;

// NeL export AppData sub-ids + special-object class ids: pipeline_max_export_common/export_ids.h
using PMAX_EXPORT_IDS::CLASSID_PACS_BOX;
using PMAX_EXPORT_IDS::CLASSID_PACS_CYL;
using PMAX_EXPORT_IDS::CLASSID_MAP_EXTENDER;

static bool g_verbose = false;
static std::string g_zoneBank;
static float g_zoneCellSize = 160.0f;
static float g_zoneSnap = 1.0f;
// --frame: the scene is read at this frame instead of the frame it was saved at
static bool s_FrameGiven = false;
static uint32 s_GivenFrame = 0;

// A ligo brick is known by the name of its file, by the protocol of the ligo process (MAXZONE::ligoProtocol:
// zonematerial-<a>-<b>, zonetransition-<a>-<b>-<c>, zonespecial-<a>): the reading the zone flow follows and by which
// the Material Editor's export of a .max file gives the instance group and collision tools their --ligo. The
// processes of the instance groups and of the collision meshes have a flow of their own for a brick.
static bool isLigoBrick(const std::string &maxPath)
{
	return MAXZONE::ligoProtocol(NLMISC::CFile::getFilenameWithoutExtension(maxPath)) != MAXZONE::LigoNone;
}

// The per-process flows compiled in with their PMB_*_NO_MAIN guarded mains. Every flow
// receives the SAME already-parsed scene (the writer parses each .max exactly once — the
// pipeline_max parse-once design); the standalone tools load via PMAXLOAD::loadMaxFile and
// call the identical flow.

// From ../pipeline_max_export_ig/main.cpp: the flow of the instance group process over the file, each group as the
// name of its file and its bytes. ligoMode: the flow of a ligo brick (the tool's --ligo), by the name of the file
// and with the cell size of the zones. 0, or 1 when a group was not built or not taken (the flow's error lines say
// which): the list holds the others.
int pmbExportIgsForGltf(const std::string &inputPath, PMAXLOAD::SLoadedMax &lm, bool ligoMode, float cellSize,
    std::vector<std::pair<std::string, std::vector<uint8> > > &igsOut);

// From ../pipeline_max_export_anim/main.cpp: the anim process's whole-file flow, returning the
// serialized CAnimation (1 = produced, 3 = nothing). bareNodesOut: selection nodes exported
// with an EMPTY prefix — they own the bare "pos"/"rotquat"/"scale"/"<target>MorphFactor" track
// names (Ryzom per-node convention).
int pmbExportAnimForGltf(const std::string &maxPath, PMAXLOAD::SLoadedMax &lm,
                         std::vector<uint8> &animOut,
                         std::vector<std::string> *bareNodesOut = nullptr);

// From ../pipeline_max_export_swt/main.cpp and ../pipeline_max_export_pacs_prim/main.cpp:
// single-output whole-file flows — 1 = produced, 3 = nothing to export (said by no line), -1 = error.
int pmbExportSwtForGltf(PMAXLOAD::SLoadedMax &lm, std::vector<uint8> &out);
int pmbExportPacsPrimForGltf(PMAXLOAD::SLoadedMax &lm, std::vector<uint8> &out);

// From ../pipeline_max_export_veget/main.cpp: the veget process's whole-file flow, one
// (node name, .veget bytes) pair per vegetable node.
int pmbExportVegetsForGltf(PMAXLOAD::SLoadedMax &lm, bool exportLighting,
                           std::vector<std::pair<std::string, std::vector<uint8> > > &out,
                           uint &skipped);

// From ../pipeline_max_export_clod/main.cpp: the clod process's whole-file flow, one
// (node name, .clod bytes) pair per character-lod node.
int pmbExportClodsForGltf(PMAXLOAD::SLoadedMax &lm, bool exportLighting,
                          std::vector<std::pair<std::string, std::vector<uint8> > > &out,
                          uint &skipped);

// From ../pipeline_max_export_cmb/main.cpp: the cmb process's whole-file flow, one
// (igname, .cmb bytes) pair per collision group. ligoMode: the flow of a ligo brick (the tool's --ligo, with the
// collision nodes that are objects of other files), for a file named as one (isLigoBrick). notRead: the nodes whose mesh
// is not read (their groups are built without them).
int pmbExportCmbsForGltf(const std::string &inputPath, PMAXLOAD::SLoadedMax &lm, bool ligoMode,
    std::vector<std::pair<std::string, std::vector<uint8> > > &filesOut, uint &notRead);

// From ../pipeline_max_export_skel/main.cpp: the skel process's Bip01-rooted whole-file flow —
// 1 = produced, 3 = no Bip01, -1 = error.
int pmbExportSkelForGltf(PMAXLOAD::SLoadedMax &lm, std::vector<uint8> &out);

// From ../pipeline_max_export_shape/main.cpp (PMB_SHAPE_NO_MAIN): the shape exporter's whole
// per-file flow in lightmap-scene-only mode — the .lmscene bytes a direct `--lm-scene` run
// writes (1 = produced, 3 = no lightmap receivers, -1 = error).
int pmbExportLmSceneForGltf(const std::string &maxPath, PMAXLOAD::SLoadedMax &lm,
                            bool exportLighting,
                            std::string &nameOut, std::vector<uint8> &out);

struct SExportStats
{
	uint Meshes;
	uint Skipped;
	uint Igs;
	uint Anims;
	uint Specials;
	uint Zones;
	uint Others; // single-output process blobs (swt, pacs_prim, ...)
	std::map<std::string, uint> SkipReasons;
	SExportStats() : Meshes(0), Skipped(0), Igs(0), Anims(0), Specials(0), Zones(0), Others(0) { }
	void skip(const std::string &reason)
	{
		++Skipped;
		++SkipReasons[reason];
	}
};

// Asset-level blob embed: every byte-exact process output rides asset.extras as
// { "name": <output stem>, "data": <hex> } — one object for single-output processes, a list of
// them for per-node/per-group processes.
static void embedBlob(CGltfBuilder &b, const char *key, const std::string &name,
                      const std::vector<uint8> &bytes)
{
	CJsonValue *js = b.assetExtras()->setObject(key);
	js->setString("name", name);
	js->set("data")->setString(bytesToHex(bytes));
}

static void embedBlobList(CGltfBuilder &b, const char *key,
                          const std::vector<std::pair<std::string, std::vector<uint8> > > &files)
{
	CJsonValue *jv = b.assetExtras()->setArray(key);
	for (size_t i = 0; i < files.size(); ++i)
	{
		CJsonValue *e = jv->push();
		e->setString("name", files[i].first);
		e->set("data")->setString(bytesToHex(files[i].second));
	}
}

// isGeometryOrShape / rootOf / startsWithBip (scene_lib) and interfaceToWorldMat
// (interface_build) are shared with the direct shape exporter — the selection gate and the
// weld-space derivation must never drift between the routes.

// Per-node glTF TRS + composed world matrix (pass 1). Biped rig nodes decode through the skel
// exporter's figure-mode reconstruction (biped TM controllers are not PRS — the plain
// getLocalMatrix path leaves the whole rig at identity, useless as a glTF rest pose): COM nodes
// from the rig's COM record, biped bones via getBipedLocal, and the PRS-child-of-COM
// world-frame-rotation rule replayed from walkNode (biped_rig.cpp). A Look At node under a part of
// a biped turns toward its target as walkNode turns it (getNodeTM places no part of a biped, so its
// father's world is not one getNodeTM has). Every other node keeps the established
// decompMatrix(getLocalMatrix(...)) path unchanged. Viewing tier only — the exact
// tier's mesh data never reads node TRS; the composed worlds feed the glTF skins' inverse bind
// matrices, so viewers (which compose exactly these floats) cancel at bind pose.
struct SNodeTRS
{
	NLMISC::CVector Pos, Scale;
	NLMISC::CQuat Rot;
	NLMISC::CMatrix World;
	std::string Name; // duplicate scene names get the skeleton walk's "_Second" suffix — glTF
	                  // node names stay unique (assimp refuses duplicate bone names) and match
	                  // nel_bones_names exactly; a third node of a name gets the suffix twice, and so on.
	                  // The node keeps the name of the scene in nel_name.
};

// Whether a node hangs under a part of a biped (its COM or a bone of it), at any depth
static bool underBipedPart(INode *node)
{
	for (INode *p = node ? node->parent() : NULL; p && dynamic_cast<CNodeImpl *>(p); p = p->parent())
		if (isBipedComNode(p) || isBipedBoneNode(p))
			return true;
	return false;
}

// What the walk of the nodes has placed so far, as the skeleton walk's places (the node and its world): where the rotation of a
// Look At node finds its target, or the father of its target
static std::vector<Bone> placedNodes(const std::map<INode *, SNodeTRS> &out)
{
	std::vector<Bone> bones;
	bones.reserve(out.size());
	for (std::map<INode *, SNodeTRS>::const_iterator it = out.begin(); it != out.end(); ++it)
	{
		Bone b = Bone();
		b.Node = it->first;
		b.WorldTM = it->second.World;
		bones.push_back(b);
	}
	return bones;
}

static void computeNodeTRS(INode *node, const NLMISC::CMatrix &parentWorld,
                           const std::map<INode *, std::vector<INode *> > &childrenOf,
                           SNodeTMCache &tmCache, CSceneClassContainer *ssc,
                           std::map<INode *, SNodeTRS> &out, std::set<std::string> &nameSet)
{
	SNodeTRS t;
	t.Name = nodeName(*node);
	while (!nameSet.insert(t.Name).second)
		t.Name += "_Second";
	CReferenceMaker *tmCtrl = node->getReference(0);
	CSceneClass *bipedSys = bipedSystemOfCtrl(tmCtrl);
	if (bipedSys && isBipedComNode(node) && rigFor(bipedSys, ssc).HasCom)
	{
		SBipedRig &rig = rigFor(bipedSys, ssc);
		g_rig = &rig;
		t.Scale = NLMISC::CVector(1, 1, 1);
		NLMISC::CQuat pinv = parentWorld.getRot();
		pinv.invert();
		t.Rot = pinv * rig.ComRot;
		NLMISC::CMatrix pinvM = parentWorld;
		pinvM.invert();
		t.Pos = pinvM * rig.ComPos;
		t.Rot.normalize();
	}
	else if (bipedSys && isBipedBoneNode(node))
	{
		SBipedRig &rig = rigFor(bipedSys, ssc);
		g_rig = &rig;
		NLMISC::CQuat worldRotOut;
		getBipedLocal(node, parentWorld, t.Pos, t.Rot, t.Scale, worldRotOut);
		t.Rot.normalize();
	}
	else if (node->parent() && isBipedComNode(node->parent()))
	{
		// PRS child of a COM node: stored rotation is world-frame, position parent-relative
		// (walkNode's rule, verified bit-exact on the corpus marker bones); a Look At node turns toward
		// its target from the places walked so far, in the frame of its father, as walkNode turns it
		std::vector<MAXSCENE::STransformGap> gaps;
		MAXMATH::ScaleValueM stretch;
		const std::vector<Bone> placed = placedNodes(out);
		SWalkPlaces places;
		places.ParentWorld = parentWorld;
		places.Bones = &placed;
		const bool lookAt = getLocalTransform(node, t.Pos, t.Rot, stretch, &gaps, places);
		t.Scale = boneScale(stretch);
		if (isBipedFootstepsNode(node))
		{
			// the skeleton puts the footsteps on the ground; the node of the glTF stays at its COM
			MAXSCENE::STransformGap footsteps;
			footsteps.Kind = MAXSCENE::STransformGap::Footsteps;
			footsteps.Node = ucstring(node->userName()).toUtf8();
			gaps.push_back(footsteps);
		}
		MAXSCENE::sayTransformGaps(gaps, nullptr);
		if (!lookAt)
		{
			NLMISC::CQuat pinv = parentWorld.getRot();
			pinv.invert();
			t.Rot = pinv * t.Rot;
		}
		t.Rot.normalize();
	}
	else if (dynamic_cast<CControlLookAt *>(node->getReference(0)) && underBipedPart(node))
	{
		// a Look At node deeper under a biped (a camera under the head): getNodeTM places no part of a biped, so it would
		// measure the level of the node against the father's identity; it turns toward its target from the places walked so
		// far, in the frame of its father, as walkNode turns it
		std::vector<MAXSCENE::STransformGap> gaps;
		MAXMATH::ScaleValueM stretch;
		const std::vector<Bone> placed = placedNodes(out);
		SWalkPlaces places;
		places.ParentWorld = parentWorld;
		places.Bones = &placed;
		getLocalTransform(node, t.Pos, t.Rot, stretch, &gaps, places);
		t.Scale = boneScale(stretch);
		MAXSCENE::sayTransformGaps(gaps, nullptr);
		t.Rot.normalize();
	}
	else
	{
		MAXSCENE::decompMatrix(t.Scale, t.Rot, t.Pos, getLocalMatrix(*node, tmCache));
	}
	t.World = parentWorld * makeLocalTM(t.Pos, t.Rot, t.Scale);
	out[node] = t;

	std::map<INode *, std::vector<INode *> >::const_iterator ci = childrenOf.find(node);
	if (ci != childrenOf.end())
		for (size_t i = 0; i < ci->second.size(); ++i)
			computeNodeTRS(ci->second[i], t.World, childrenOf, tmCache, ssc, out, nameSet);
}

// Morph-carrying mesh node record (viewing tier): feeds the sampled "weights" animation
// channels — track names are "<raw node name>.<target name>MorphFactor".
struct SMorphMeshNode
{
	std::string RawName;
	sint Node;
	std::vector<std::string> Names;
	std::vector<float> Defaults; // 0..1 (NeL percents / 100)
};

// buildBSList (mesh_build, shared with the direct route): Morpher blend-shape targets,
// consumed only by the single-mesh MRM branch exactly like the direct route.

// Base-mesh context of an export node (materials + base build). A LOD node of another node has its
// own: its mesh names its own materials, as the slot of the multi-LOD shape does.
struct SBaseCtx
{
	bool Ok;
	bool HasLightMap;
	NL3D::CMeshBase::CMeshBaseBuild Bbm;
	SMaxMeshBaseBuild MaxBB;
	std::vector<sint> GltfMats;
	SBaseCtx() : Ok(false), HasLightMap(false) { }
};

typedef std::map<INode *, SBaseCtx> TBaseCtxCache;

// Whether two matrices are the same, bit for bit
static bool sameMatrix(const NLMISC::CMatrix &m, const NLMISC::CMatrix &n)
{
	float a[16], b[16];
	m.get(a);
	n.get(b);
	return memcmp(a, b, sizeof(a)) == 0;
}

// Whether two matrices of the plugin are the same, bit for bit, and in the same state
static bool sameMatrix(const MAXSCENE::SPluginMatrix &m, const MAXSCENE::SPluginMatrix &n)
{
	return memcmp(m.a, n.a, sizeof(m.a)) == 0 && m.State == n.State && memcmp(&m.Scale33, &n.Scale33, sizeof(m.Scale33)) == 0;
}

// Whether a matrix is the identity, bit for bit
static bool isIdentityMatrix(const NLMISC::CMatrix &m)
{
	return sameMatrix(m, NLMISC::CMatrix::Identity);
}

// The base context of a node; NULL when a material of the node is not carried, with why in error
static SBaseCtx *baseCtxFor(INode *node, SNodeTMCache &tmCache, bool exportLighting,
    CGltfBuilder &b, TBaseCtxCache &cache, std::string &error)
{
	TBaseCtxCache::iterator it = cache.find(node);
	if (it != cache.end())
		return it->second.Ok ? &it->second : nullptr;
	SBaseCtx &ctx = cache[node];
	Matrix3M localTM = getLocalMatrix(*node, tmCache);
	buildBaseMeshInterface(ctx.Bbm, ctx.MaxBB, *node, tmCache, localTM, exportLighting);
	for (uint i = 0; i < ctx.Bbm.Materials.size(); ++i)
	{
		if (ctx.Bbm.Materials[i].getShader() == NL3D::CMaterial::LightMap)
			ctx.HasLightMap = true;
		std::string err;
		sint mi = b.addMaterial(ctx.Bbm.Materials[i], ctx.MaxBB.MaterialInfo[i].MaterialName, &err);
		if (mi < 0)
		{
			error = "its material is not carried: " + err;
			return nullptr;
		}
		ctx.GltfMats.push_back(mi);
	}
	if (ctx.HasLightMap)
		printf("LIGHTMAP %s\n", NLMISC::toLowerAscii(nodeName(*node)).c_str());
	ctx.Ok = true;
	return &ctx;
}

// What a node with a LOD list is to the LOD nodes it lists, in the glTF
enum TLodListerKind
{
	/// no build reads its LOD list: no geometry, a part of a skeleton, an object of a class the shape process does not
	/// build, or a LOD node itself
	LodListerNotCarried,
	/// the glTF carries it with its LOD list, and a switch of its own keeps it out (flagged not to export, a collision
	/// mesh, a portal or a cluster): turned in the glTF, the switch gives its shape
	LodListerSwitchedOff,
	/// it gives a shape (the shape process selects it)
	LodListerGivesShape
};

static TLodListerKind lodListerKind(INode &node, const std::set<std::string> &lodNames)
{
	CSceneClass *base = baseObjectOf(node);
	if (!base || !isGeometryOrShape(base) || lodNames.count(NLMISC::toLowerAscii(nodeName(node)))
	    || !shapeProcessConsidersNode(node, base->classDesc()->classId()))
		return LodListerNotCarried;
	return shapeProcessSwitchedOff(node) ? LodListerSwitchedOff : LodListerGivesShape;
}

// A mesh the glTF does not carry: why, in the words of the shape exporter's error lines (with what the build said), and
// whether the shape of its node is lost with it where the node has a LOD list (a skinning that is not read: the shape
// exporter builds no shape of such a node then; a material the glTF does not carry: the build from the glTF has no base
// for the shape; an object that is not read as a mesh leaves its level out). A material the glTF does not carry
// (materialToExtras) and a mesh it does not encode are failures of the glTF alone, which the shape exporter builds: the
// conversion fails its run for them where the shape exporter does not, as the build from the glTF would not have them.
struct SNotCarried
{
	std::string Reason;
	bool WholeShape;
	SNotCarried()
	    : WholeShape(false)
	{
	}
	SNotCarried(const std::string &reason, bool wholeShape)
	    : Reason(reason)
	    , WholeShape(wholeShape)
	{
	}
};

// Why the mesh of a node is not read, with what its evaluation said (as the shape exporter says it)
static std::string notReadAsMesh(const std::vector<std::string> &warnings)
{
	std::string text = "its object is not read as a mesh";
	if (!warnings.empty())
	{
		text += " (";
		for (size_t i = 0; i < warnings.size(); ++i)
			text += (i ? ", " : "") + warnings[i];
		text += ")";
	}
	return text;
}

static int exportFile(const std::string &maxPath, const std::string &outPath, bool exportLighting,
                      SExportStats &stats)
{
	SLoadedMax lm;
	if (!loadMaxFile(maxPath, lm, true))
		return 1;
	if (s_FrameGiven && !PMAXLOAD::giveFrame(*lm.Scene, s_GivenFrame, maxPath))
		return 1;
	// The warnings about its materials name the file
	MATBUILD::setMessageSource(maxPath);
	// The NeL Materials are checked against the definition the file stores (its Config stream), by every flow
	MATBUILD::CMaterialConfigScope configScope(lm.Config);
	// A node whose material is not read fails the run once the file is written (exit code 1, an error)
	bool unreadMaterials = false;
	// So does an instance group the flow of the instance groups did not build or give, and one whose name cannot name its file
	bool missingIgs = false;
	// And a skeleton or an animation its flow refused (an error line says why)
	bool refusedFlows = false;
	// And a level of a LOD node the glTF cannot carry for a node that lists it (lodNotCarried below)
	bool notCarriedLevels = false;
	// And a node the shape exporter is asked to write whose shape, or a level of whose shape, it does not build (after the
	// nodes, below)
	bool unbuiltShapes = false;
	// And an output of another process that its tool does not build or write for this file (its flow says why)
	bool unbuiltOutputs = false;

	CSceneClassContainer *ssc = lm.Scene->container();
	SNodeTMCache tmCache;
	tmCache.SceneRoot = nullptr;

	// Node collection (storage order — the same enumeration the direct exporters walk)
	std::map<std::string, INode *> nodesByName;
	// (the nodes of each name, as the shape exporter counts them: MAXSHAPE::SSceneNodes::NodesOfName)
	std::map<std::string, uint> nodesOfName;
	std::vector<INode *> allNodes;
	for (CStorageContainer::TStorageObjectConstIt it = ssc->chunks().begin(); it != ssc->chunks().end(); ++it)
	{
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(it->second);
		if (!node) continue;
		allNodes.push_back(node);
		nodesByName[NLMISC::toLowerAscii(nodeName(*node))] = node;
		++nodesOfName[NLMISC::toLowerAscii(nodeName(*node))];
	}
	// A property that names a node by a name several nodes have: a mistake in the file. The glTF carries the
	// property as it is written, and no build follows the reference (MAXSHAPE::buildNodeShape, exportNelGltfScene)
	{
		std::vector<CNodeImpl *> impls;
		for (size_t i = 0; i < allNodes.size(); ++i)
			impls.push_back(dynamic_cast<CNodeImpl *>(allNodes[i]));
		std::vector<std::string> mistakes;
		NODEPROPS::ambiguousNodeReferences(impls, mistakes);
		for (size_t i = 0; i < mistakes.size(); ++i)
			fprintf(stderr, "%s\n", mistakes[i].c_str());
	}

	// LOD slave set + every node that lists each LOD node, in the order of the file + the one whose space its mesh is
	// carried in (slaveOwner, below)
	std::set<std::string> lodNames;
	std::map<std::string, INode *> slaveOwner;
	std::map<std::string, std::vector<INode *> > slaveListers;
	for (uint i = 0; i < allNodes.size(); ++i)
	{
		CNodeImpl *n = dynamic_cast<CNodeImpl *>(allNodes[i]);
		uint count = (uint)getScriptAppDataInt(n, NEL3D_APPDATA_LOD_NAME_COUNT, 0);
		for (uint l = 0; l < count && l < 10; ++l)
		{
			std::string nm = getScriptAppDataStr(n, NEL3D_APPDATA_LOD_NAME + l, "");
			if (nm.empty()) continue;
			std::string key = NLMISC::toLowerAscii(nm);
			lodNames.insert(key);
			std::vector<INode *> &listers = slaveListers[key];
			if (std::find(listers.begin(), listers.end(), allNodes[i]) == listers.end())
				listers.push_back(allNodes[i]);
		}
	}
	// The glTF carries the mesh of a LOD node once, in the space of one node that lists it (the basis of
	// MESHBUILD::lodNodeBasis): the first of the file that gives a shape, else the first the glTF carries with its LOD
	// list (a switch of its own keeps it out), else the first. Every other node the glTF carries with its LOD list that
	// has another basis for it (to the bit) cannot take its level from that mesh: its slot is marked as not carried
	// (nel_lod_not_carried) whatever its switches say, and the build from the glTF refuses its shape. Said with an error
	// for a node that gives a shape, with a warning for one a switch keeps out (its shape is refused once the switch is
	// turned in the glTF). The shape exporter builds each level in the space of its own node.
	std::map<INode *, std::vector<std::string> > lodNotCarried;
	for (std::map<std::string, std::vector<INode *> >::const_iterator it = slaveListers.begin(); it != slaveListers.end(); ++it)
	{
		const std::vector<INode *> &listers = it->second;
		std::vector<TLodListerKind> kinds(listers.size());
		size_t owner = 0;
		for (size_t k = 0; k < listers.size(); ++k)
		{
			kinds[k] = lodListerKind(*listers[k], lodNames);
			if (kinds[k] > kinds[owner])
				owner = k;
		}
		slaveOwner[it->first] = listers[owner];
		std::map<std::string, INode *>::const_iterator slaveIt = nodesByName.find(it->first);
		if (listers.size() < 2 || slaveIt == nodesByName.end())
			continue;
		INode &slave = *slaveIt->second;
		// (a skinned mesh is in world space and takes no basis)
		{
			std::vector<CSceneClass *> slaveMods;
			baseObjectOf(slave, &slaveMods, nullptr);
			if (PHYSIQUESKIN::hasSkinModifier(slaveMods) && !isCoarseMeshSlot(dynamic_cast<CNodeImpl *>(&slave)))
				continue;
		}
		INode &first = *listers[owner];
		std::vector<CSceneClass *> firstMods;
		baseObjectOf(first, &firstMods, nullptr);
		const MAXSCENE::SPluginMatrix firstBasis = lodNodeBasis(slave, first, tmCache, PHYSIQUESKIN::hasSkinModifier(firstMods));
		for (size_t k = 0; k < listers.size(); ++k)
		{
			if (k == owner || kinds[k] == LodListerNotCarried)
				continue;
			INode &other = *listers[k];
			std::vector<CSceneClass *> otherMods;
			baseObjectOf(other, &otherMods, nullptr);
			if (sameMatrix(firstBasis, lodNodeBasis(slave, other, tmCache, PHYSIQUESKIN::hasSkinModifier(otherMods))))
				continue;
			lodNotCarried[&other].push_back(nodeName(slave));
			if (kinds[k] == LodListerGivesShape)
			{
				fprintf(stderr, "ERROR: node '%s': its level in the shape of '%s' is not carried: it is a LOD node of '%s' too, which places it otherwise, "
				                "and the glTF carries the mesh of a LOD node once, in the space of one node that lists it. The shape of '%s' is not built "
				                "from this glTF (the shape exporter builds it from the .max file); give each of the two a LOD node of its own\n",
				    nodeName(slave).c_str(), nodeName(other).c_str(), nodeName(first).c_str(), nodeName(other).c_str());
				notCarriedLevels = true;
			}
			else
				fprintf(stderr, "WARNING: node '%s': its level in the shape of '%s' is not carried: it is a LOD node of '%s' too, which places it "
				                "otherwise, and the glTF carries the mesh of a LOD node once, in the space of one node that lists it. '%s' gives no shape, "
				                "a switch of its own keeps it out; turned in the glTF, that switch gives a shape the build from the glTF does not write "
				                "(the shape exporter builds it from the .max file); give each of the two a LOD node of its own\n",
				    nodeName(slave).c_str(), nodeName(other).c_str(), nodeName(first).c_str(), nodeName(other).c_str());
		}
	}

	CGltfBuilder b;
	b.assetExtras()->setString("nel_source", NLMISC::CFile::getFilename(maxPath));
	// The layout of the NeL data of the file, for a reader to tell a file it cannot build from as it would build
	// from this one (NLGLTF::NelDataLayout says what each number means). A .max file read at another time than tick 0
	// (the time it was saved at, or the frame given) is converted at that time, which the file says (nel_time,
	// nel_frame_rate: NLGLTF::FileTimeLayout); one read at tick 0 is written as before, with the layout before that one
	{
		sint32 ticks = 0;
		std::string why;
		const bool known = lm.Scene->readTime(ticks, why);
		if (known && ticks == 0)
		{
			b.assetExtras()->setInt("nel_layout", NLGLTF::FileTimeLayout - 1);
		}
		else if (known)
		{
			b.assetExtras()->setInt("nel_layout", NLGLTF::NelDataLayout);
			b.assetExtras()->setInt("nel_time", ticks);
			b.assetExtras()->setInt("nel_frame_rate", lm.Scene->frameRate());
		}
		else
		{
			// (a value a controller with keys drives is not read then, and its node says so; every other value is the
			// same at every time)
			fprintf(stderr, "WARNING: %s: %s; the glTF says no time\n", maxPath.c_str(), why.c_str());
			b.assetExtras()->setInt("nel_layout", NLGLTF::FileTimeLayout - 1);
		}
	}

	// Pass 1: every scene node becomes a glTF node (bit-exact TRS extras). TRS + world matrices
	// come from a hierarchy walk so biped rig nodes get their figure-mode rest pose — see
	// computeNodeTRS.
	std::map<INode *, std::vector<INode *> > childrenNodes;
	std::vector<INode *> rootNodes;
	for (uint i = 0; i < allNodes.size(); ++i)
	{
		INode *p = allNodes[i]->parent();
		if (p && dynamic_cast<CNodeImpl *>(p))
			childrenNodes[p].push_back(allNodes[i]);
		else
			rootNodes.push_back(allNodes[i]);
	}
	std::map<INode *, SNodeTRS> nodeTRS;
	{
		NLMISC::CMatrix ident;
		ident.identity();
		std::set<std::string> nameSet;
		for (uint i = 0; i < rootNodes.size(); ++i)
			computeNodeTRS(rootNodes[i], ident, childrenNodes, tmCache, ssc, nodeTRS, nameSet);
	}
	std::map<INode *, sint> nodeIdx;
	for (uint i = 0; i < allNodes.size(); ++i)
	{
		INode &node = *allNodes[i];
		const SNodeTRS &t = nodeTRS[&node];
		nodeIdx[&node] = b.addNode(t.Name, t.Pos, t.Rot, t.Scale);
	}
	std::vector<sint> roots; // scene roots — proxy nodes append later, setSceneRoots at the end
	{
		for (uint i = 0; i < rootNodes.size(); ++i)
			roots.push_back(nodeIdx[rootNodes[i]]);
		for (std::map<INode *, std::vector<INode *> >::iterator it = childrenNodes.begin();
		     it != childrenNodes.end(); ++it)
		{
			std::vector<sint> ch(it->second.size());
			for (size_t c = 0; c < it->second.size(); ++c)
				ch[c] = nodeIdx[it->second[c]];
			b.setNodeChildren(nodeIdx[it->first], ch);
		}
	}

	// Pass 2: meshes + per-node NeL appdata on the shape-process node selection
	TBaseCtxCache ctxCache;
	// the entries of the nodes that are no value of a row of the property table: (entry, row or NodePropCount) -> count
	std::map<std::pair<uint32, uint>, uint> rawEntries;
	std::vector<SMorphMeshNode> morphNodes;
	// What the shape exporter would build of the nodes and the glTF does not carry, said after the nodes: the meshes the
	// glTF does not carry, those it carries, the nodes whose material is not read (said here, with their error), the
	// nodes of a special shape class, and the shapes the glTF carries as the .max file holds them while the build of the
	// shape refuses them (a special shape, a skinned MRM; the build from the glTF refuses them as well), with why
	std::map<INode *, SNotCarried> notCarried;
	std::set<INode *> carriedMeshes;
	std::set<INode *> unreadNodes;
	std::set<INode *> specialNodes;
	std::map<INode *, std::string> refusedShapes;
	for (uint i = 0; i < allNodes.size(); ++i)
	{
		INode &node = *allNodes[i];
		CNodeImpl *n = dynamic_cast<CNodeImpl *>(&node);
		std::string name = nodeName(node);
		CJsonValue *extras = b.nodeExtras(nodeIdx[&node]);
		// A node whose name another node has before it is written under another name (computeNodeTRS). What names a
		// node in the properties (a LOD list) names it by the name of the scene: the node keeps that one too, and the
		// build from the glTF counts the nodes of a name by it, as the build from the .max file does.
		if (nodeTRS[&node].Name != name)
			extras->setString("nel_name", name);

		// The NeL properties the node stores, whatever the node is and whether the export writes anything of it: the
		// file keeps the stored-or-default state of every node of the scene (gltf_node_props, by the property table)
		{
			NODEPROPS::CMaxNodeProps stored(n);
			NLGLTF::writeNodeProps(stored, *extras);
			NLGLTF::writeNodeProps(stored, *extras, NLGLTF::NodePropsConvertedMember);
			// what the node holds that is no value of a row of the table is carried as it is stored, and counted
			// by kind for the message after the nodes
			{
				std::vector<NODEPROPS::CMaxNodeProps::SUnreadEntry> unread;
				stored.unreadEntries(unread);
				for (size_t u = 0; u < unread.size(); ++u)
				{
					NLGLTF::writeRawNodeEntry(*extras, unread[u].SubId, unread[u].Bytes);
					++rawEntries[std::make_pair(unread[u].SubId, (uint)unread[u].Row)];
				}
			}
			// a byte of a stored text that is no character of the file's code page is carried as '_': said, as the
			// text of the glTF is then not the bytes of the .max file
			for (uint p = 0; p < (uint)NLSCENEPROPS::NodePropCount; ++p)
			{
				const uint undefined = stored.undefinedTextBytes((NLSCENEPROPS::TNodeProp)p);
				if (undefined)
					fprintf(stderr, "WARNING: node '%s': %u bytes of the text of its NeL property '%s' are no characters of the code page of the file: "
					                "each is carried as '_'\n",
					    name.c_str(), undefined, NLSCENEPROPS::nodePropDesc((NLSCENEPROPS::TNodeProp)p).Key);
			}
		}

		// The XRef objects of the node (XREFRESOLVE): one whose source is not found leaves the node's object unknown, as the
		// file holds no copy of the object the export plugin reads from that source: the node is carried without it and
		// the conversion fails once the file is written. A source found by the rule the reference shows for a name several
		// nodes have is said.
		{
			std::string xrefError;
			std::vector<std::string> xrefWarnings;
			if (!XREFRESOLVE::checkXRefsOf(node, xrefError, xrefWarnings))
			{
				fprintf(stderr, "ERROR: %s: %s; the node is carried without its object\n", maxPath.c_str(), xrefError.c_str());
				unbuiltShapes = true;
			}
			for (size_t w = 0; w < xrefWarnings.size(); ++w)
				fprintf(stderr, "WARNING: %s: %s\n", maxPath.c_str(), xrefWarnings[w].c_str());
		}

		// IG membership tag (artist-visible; the byte-exact ig data rides the asset-level
		// nel_igs blob — see below)
		{
			std::string igName = getScriptAppDataStr(n, NEL3D_APPDATA_IGNAME, "");
			if (!igName.empty())
				extras->setString("nel_ig_name", igName);
		}

		std::vector<CSceneClass *> mods;
		std::vector<CStorageContainer *> modApps;
		CSceneClass *base = baseObjectOf(node, &mods, &modApps);
		// what the node's object is: a node without a mesh says nothing of it else (a light, a camera, a helper, a
		// bone, a PACS primitive, a particle system), and the class as the modelling program names it
		extras->setString("nel_class", nodeObjectKind(base));
		if (base)
		{
			// (the name the file's own class directory has for the class, where it has the class: the object of
			// another file is of a class of that file)
			uint16 classIndex;
			if (lm.Cd && lm.Cd->findIndex(base->classDesc()->superClassId(), base->classDesc()->classId(), classIndex) && lm.Cd->get(classIndex))
				extras->setString("nel_class_name", lm.Cd->get(classIndex)->displayName().toUtf8());
			else
				extras->setString("nel_class_name", ucstring(base->classDesc()->displayName()).toUtf8());
		}
		// (an object of another file is in the glTF as it was at the conversion: the node says that it was one)
		{
			const CNodeImpl *impl = dynamic_cast<const CNodeImpl *>(&node);
			if (impl && impl->showsXRefObject())
				extras->setBool("nel_xref", true);
		}
		// whether the file hides the node (its own hidden flag), and the file of a particle system as its object stores it, which
		// the instance group export names the instance of the system after (MAXSCENE::instanceShapeName; a system without one
		// carries none)
		if (n && n->isHidden())
			extras->setBool("nel_hidden", true);
		if (MAXSCENE::isParticleSystemObject(base))
		{
			std::string psFile;
			if (MAXSCENE::particleSystemFile(base, psFile) && !psFile.empty())
				extras->setString("nel_ps_file", psFile);
		}
		if (!isGeometryOrShape(base))
			continue;
		NLMISC::CClassId cid = base->classDesc()->classId();

		bool isSlave = lodNames.count(NLMISC::toLowerAscii(name)) != 0;

		// The shared standalone-node selection gate (scene_lib — the direct route's exportFile
		// gate). LOD slaves bypass it entirely: the direct multilod branch resolves slaves by
		// name and takes them straight to the mesh eval — no bip/classid/appdata checks on
		// slave nodes.
		// A node that would give a shape but for a switch of its own (flagged not to export, a collision mesh, a
		// portal or a cluster) is carried in full, as a shape node is, with nel_shape false: the file holds what the
		// .max file holds, and the switch decides in the file as it does there.
		const bool exported = isSlave || shapeProcessSelectsNode(node, cid);
		if (!exported && !shapeProcessConsidersNode(node, cid))
			continue;

		// A NeL Material whose stored data does not match the definition the file stores is not read: no mesh of a
		// node with it; the default material in its place would be a guess. A LOD node is asked for its own
		// materials when it gives a mesh (the materials of one that gives none are not read, as in the direct
		// route), and is not carried when the node that lists it has such a material, as that node gives no shape.
		// The build from the glTF writes no multi-LOD shape with a slot that is not carried for this reason.
		// A material of its own that is not read fails the run, with an error line, for a node the shape exporter is
		// asked to write, and for a LOD node whose owner (slaveOwner) is one, as the shape exporter fails its run for
		// them; for another (a switch of its own keeps it out, or no node that lists it gives a shape) a SKIP line
		// says it (after the nodes). A LOD node not carried for the material of its owner is said with a SKIP line
		// too, the error line of the owner saying the material (or, for another node that lists it and gives a
		// shape, the error line of that node saying its level).
		{
			std::string unreadMaterial, mismatch;
			INode *owner = NULL;
			if (isSlave)
			{
				std::map<std::string, INode *>::iterator so = slaveOwner.find(NLMISC::toLowerAscii(name));
				if (so != slaveOwner.end())
					owner = so->second;
			}
			if (owner && nodeMaterialBlocksMismatch(*owner, unreadMaterial, mismatch))
			{
				extras->setString("nel_skip_class", "unread-material");
				stats.skip("unread-material");
				notCarried[&node] = SNotCarried("it is a LOD of the node '" + nodeName(*owner) + "', which gives no shape: " + unreadMaterialText(unreadMaterial, mismatch), false);
				continue;
			}
			const bool asked = isSlave ? owner && lodListerKind(*owner, lodNames) == LodListerGivesShape : exported;
			if (nodeMaterialBlocksMismatch(node, unreadMaterial, mismatch))
			{
				bool givesMesh = true;
				std::vector<std::string> probeWarnings;
				if (isSlave)
				{
					SEvalMesh probe;
					givesMesh = evalNodeMesh(node, probe, &probeWarnings);
				}
				if (!givesMesh)
				{
					extras->setString("nel_skip_class", "mesh-eval");
					stats.skip("mesh-eval");
					notCarried[&node] = SNotCarried(notReadAsMesh(probeWarnings), false);
					continue;
				}
				extras->setString("nel_skip_class", "unread-material");
				stats.skip("unread-material");
				if (asked)
				{
					fprintf(stderr, "ERROR: %s: node '%s': it is not carried: %s\n", maxPath.c_str(), name.c_str(),
					    unreadMaterialText(unreadMaterial, mismatch).c_str());
					unreadMaterials = true;
					unreadNodes.insert(&node);
				}
				else
					notCarried[&node] = SNotCarried(unreadMaterialText(unreadMaterial, mismatch), false);
				continue;
			}
		}

		// Special shape classes — same dispatch order as buildShapeForNode. Water/remanence/
		// flare build through the SAME class builders the direct route uses; the built shape
		// serializes (same version patches) into a per-node nel_shape_blob — dual
		// representation, structural extras when Blender authoring needs them. A NULL builder
		// result tags the node like the direct route's skip. A Skin or a Physique modifier is
		// CARRIED (skinning applies onto the mesh build below), on a LOD node as on any node:
		// PHYSIQUESKIN::hasSkinModifier, the rule of the direct route.
		const char *skipClass = nullptr;
		bool hasPhysique = false;
		NL3D::IShape *specialShape = nullptr;
		const char *specialClass = nullptr;
		if (!isSlave && cid.a() == CLASSID_PARTA_NEL_WAVE_MAKER)
			skipClass = "wavemaker";
		else if (!isSlave && getScriptAppDataInt(n, NEL3D_APPDATA_USE_REMANENCE, 0))
		{
			specialShape = REMANENCEBUILD::buildRemanenceShape(node, tmCache, exportLighting);
			if (specialShape) specialClass = "remanence"; else skipClass = "remanence";
		}
		else if (!isSlave && cid.a() == CLASSID_PARTA_NEL_FLARE)
		{
			specialShape = FLAREBUILD::buildFlareShape(node, tmCache);
			if (specialShape) specialClass = "flare"; else skipClass = "flare";
		}
		else if (!isSlave && hasWaterMaterial(node))
		{
			specialShape = WATERBUILD::buildWaterShape(node, tmCache);
			if (specialShape) specialClass = "water"; else skipClass = "water";
		}
		else
			hasPhysique = PHYSIQUESKIN::hasSkinModifier(mods);
		// a coarse mesh slot has no skin, is never MRM and has the vertex format of the coarse mesh manager,
		// as the direct route builds it. Only a slot of a multi-LOD shape is one (the node with the LOD list and
		// the nodes it names): a mesh on its own keeps its skin, its MRM and its format whatever the switch says
		const uint lodCount = isSlave ? 0 : (uint)getScriptAppDataInt(n, NEL3D_APPDATA_LOD_NAME_COUNT, 0);
		const bool coarseSlot = (isSlave || lodCount > 0) && isCoarseMeshSlot(n);
		if (coarseSlot)
			hasPhysique = false;
		if (skipClass || specialShape)
			specialNodes.insert(&node);
		if (skipClass)
		{
			extras->setString("nel_skip_class", skipClass);
			stats.skip(skipClass);
			notCarried[&node] = SNotCarried(std::string(skipClass) == "wavemaker" ? std::string("it is a wave maker, which the export does not build")
			                                                                      : "its " + std::string(skipClass) + " is not built",
			    true);
			continue;
		}
		if (specialShape)
		{
			std::vector<uint8> bytes;
			std::string serr;
			bool ok = shapeToExportFileBytes(specialShape, bytes, &serr);
			if (!ok || bytes.empty())
			{
				delete specialShape;
				extras->setString("nel_skip_class", "shape-serial");
				stats.skip("shape-serial");
				notCarried[&node] = SNotCarried("its shape is not serialized: " + serr, true);
				continue;
			}
			// (a remanence whose trail its render does not draw: the shape exporter builds no shape of it, and the build
			// from the glTF refuses it; the glTF carries it as the .max file holds it)
			if (const NL3D::CSegRemanenceShape *remanence = dynamic_cast<const NL3D::CSegRemanenceShape *>(specialShape))
			{
				const std::string trail = remanenceTrailProblem(remanence->getNumCorners(), remanence->getNumSlices());
				if (!trail.empty())
					refusedShapes[&node] = trail;
			}
			extras->setBool("nel_shape", exported);
			extras->setString("nel_shape_name", NLMISC::toLowerAscii(name));
			extras->setString("nel_shape_class", specialClass);

			// Structural extras (full parity: every builder-set field as artist-visible keys),
			// self-checked by construction — rebuild from the extras and byte-compare against
			// the directly-built shape. On match the structural form is the carrier; any gap
			// falls back to the opaque blob with a warning, never silent loss.
			bool structuralOk = false;
			{
				CJsonValue structural(CJsonValue::Object);
				std::string cls, cerr;
				if (specialShapeToExtras(specialShape, structural, &cls, &cerr) && cls == specialClass)
				{
					NL3D::IShape *re = specialShapeFromExtras(structural, cls, &cerr);
					if (re)
					{
						std::vector<uint8> rebytes;
						structuralOk = shapeToExportFileBytes(re, rebytes, &cerr) && rebytes == bytes;
						if (!structuralOk && cerr.empty())
							cerr = "rebuilt shape bytes differ";
						delete re;
					}
				}
				if (structuralOk)
				{
					// decompose is deterministic — emit the verified extras straight onto the node
					std::string cls2, tmp;
					specialShapeToExtras(specialShape, *extras, &cls2, &tmp);
				}
				else
					fprintf(stderr, "WARNING gltf '%s': structural %s extras self-check failed (%s); carrying blob\n",
					        name.c_str(), specialClass, cerr.c_str());
			}
			delete specialShape;
			if (!structuralOk)
				extras->setString("nel_shape_blob", bytesToHex(bytes));
			++stats.Specials;
			continue;
		}

		// Map Extender tag (garbage-UV bucket, design §9)
		for (uint m = 0; m < mods.size(); ++m)
		{
			if (mods[m]->classDesc()->classId() == CLASSID_MAP_EXTENDER)
			{
				printf("MAPEXT %s\n", NLMISC::toLowerAscii(name).c_str());
				extras->setBool("nel_mapext", true);
				break;
			}
		}

		// Base context: the node's own, for a LOD node of another node too. The slot of the multi-LOD shape is built
		// with the materials of its own node, which the build of the shape puts after those of the node with the LOD
		// list (gltf_nel_scene, as the direct route does).
		if (isSlave && slaveOwner.find(NLMISC::toLowerAscii(name)) == slaveOwner.end())
		{
			stats.skip("slave-orphan");
			continue;
		}
		std::string ctxError;
		SBaseCtx *ctx = baseCtxFor(&node, tmCache, exportLighting, b, ctxCache, ctxError);
		if (!ctx)
		{
			extras->setString("nel_skip_class", "material");
			stats.skip("material");
			notCarried[&node] = SNotCarried(ctxError, true);
			continue;
		}

		// Mesh evaluation + CMeshBuild (identical calls to the direct route's evalAndBuildMesh).
		// A failed eval or encode tags the node but does NOT abandon it: the direct route drops a
		// failed slot / standalone shape the same way, but a multilod PARENT still exports from
		// its surviving slave slots — so the lod extras and nel_shape below must emit regardless.
		// Exception: a failed Physique decode on the node itself kills the whole shape on the
		// direct route (only a failed SLAVE decode merely drops its slot) — shapeSuppressed
		// mirrors that.
		bool haveMesh = false;
		bool shapeSuppressed = false;
		{
			SEvalMesh mesh;
			std::vector<std::string> warnings;
			if (!evalNodeMesh(node, mesh, &warnings))
			{
				extras->setString("nel_skip_class", "mesh-eval");
				stats.skip("mesh-eval");
				notCarried[&node] = SNotCarried(notReadAsMesh(warnings), false);
			}
			else
			{
				// The mesh of a LOD node is in the space of the node with its LOD list, as the slot of the shape is
				// built (MESHBUILD::lodNodeBasis); of several, the one slaveOwner names (the first that gives a shape).
				// The mesh of the node with the list, the first level, in the basis the plugin makes of its own local
				// matrix (MESHBUILD::listerBasis)
				MAXSCENE::SPluginMatrix lodBasis;
				const MAXSCENE::SPluginMatrix *basis = nullptr;
				if (isSlave)
				{
					INode *owner = slaveOwner.find(NLMISC::toLowerAscii(name))->second;
					std::vector<CSceneClass *> ownerMods;
					baseObjectOf(*owner, &ownerMods, nullptr);
					lodBasis = lodNodeBasis(node, *owner, tmCache, PHYSIQUESKIN::hasSkinModifier(ownerMods));
					basis = &lodBasis;
				}
				else if (lodCount > 0)
				{
					lodBasis = listerBasis(node, tmCache);
					basis = &lodBasis;
				}
				NL3D::CMesh::CMeshBuild mb;
				buildMeshInterface(mesh, mb, ctx->Bbm, ctx->MaxBB, node, tmCache, hasPhysique, nullptr, basis);
				std::string err;
				bool physOk = true;
				std::vector<INode *> skinJointNodes; // BonesNames order (glTF skins tier)
				if (hasPhysique)
				{
					if (!PHYSIQUESKIN::applyPhysiqueSkinning(mb, node, mods, modApps, ssc, &err,
							&skinJointNodes))
					{
						extras->setString("nel_skip_class", "skinned-physique");
						stats.skip("skinned-physique");
						notCarried[&node] = SNotCarried("its skinning is not read: " + err, !isSlave);
						physOk = false;
						if (!isSlave)
							shapeSuppressed = true;
					}
					else
						mb.VertexFlags |= NL3D::CVertexBuffer::PaletteSkinFlag;
				}
				if (physOk)
				{
					if (IFACEBUILD::useInterfaceMesh(node))
					{
						IFACEBUILD::applyInterfaceToMeshBuild(node, mb,
						    IFACEBUILD::interfaceToWorldMat(node, tmCache, hasPhysique, basis),
						    tmCache);
						extras->setBool("nel_interface", true);
					}
					if (coarseSlot)
						mb.VertexFlags = coarseMeshVertexFormat();

					// MRM morph targets — the direct route consumes bsList only in the
					// single-mesh wantMrm branch (multilod slots and plain meshes never do)
					std::vector<NL3D::CMesh::CMeshBuild *> bsList;
					if (!isSlave && lodCount == 0
						&& getScriptAppDataInt(n, NEL3D_APPDATA_LOD_MRM, 0))
						buildBSList(node, tmCache, mods, mb, hasPhysique, exportLighting, bsList);

					// glTF-skins viewing tier: the joints are the exact scene nodes behind
					// BonesNames (from the physique decode itself — duplicate-name-safe),
					// all-or-nothing. Failure only drops the viewing skin, never the exact-tier
					// nel_skin_* emission.
					bool skinInterop = false;
					std::vector<sint> skinJoints;
					if (((uint32)mb.VertexFlags & NL3D::CVertexBuffer::PaletteSkinFlag)
						&& skinJointNodes.size() == mb.BonesNames.size()
						&& !skinJointNodes.empty())
					{
						skinInterop = true;
						for (uint bn = 0; bn < skinJointNodes.size(); ++bn)
						{
							if (!skinJointNodes[bn] || !nodeIdx.count(skinJointNodes[bn]))
							{
								fprintf(stderr, "WARNING gltf '%s': skin bone '%s' not in scene; no glTF skin emitted\n",
								        name.c_str(), mb.BonesNames[bn].c_str());
								skinInterop = false;
								break;
							}
							skinJoints.push_back(nodeIdx[skinJointNodes[bn]]);
						}
					}

					// A viewer draws the mesh of a LOD node through that node's transform: its viewing tier is in the
					// node's own space, the exact build in the space of the node with the list (where the basis moves
					// it; a skinned mesh is in world space and has none)
					NLMISC::CMatrix viewFromExact;
					const bool otherSpace = basis && !hasPhysique && !isIdentityMatrix(basis->toMatrix());
					if (otherSpace)
						viewFromExact = basis->toMatrix().inverted();
					sint meshIdx = b.addMesh(name, mb, ctx->GltfMats, &err,
					    bsList.empty() ? nullptr : &bsList, &skinInterop, otherSpace ? &viewFromExact : nullptr);
					size_t bsCount = bsList.size();
					for (uint bi = 0; bi < bsList.size(); ++bi)
						delete bsList[bi];
					// The shape exporter builds an MRM of a single mesh in the vertex format of a skinned MRM and without
					// morph targets as a CMeshMRMSkinned (NLGLTF::buildMeshShape), and refuses it when the mesh its MRM
					// build gives has more vertices than the buffer of the skin manager holds, which only that build
					// tells: built here on a copy for that answer (the build from the glTF refuses it as well; the glTF
					// carries the node as the .max file holds it)
					if (meshIdx >= 0 && !isSlave && lodCount == 0 && bsCount == 0 && getScriptAppDataInt(n, NEL3D_APPDATA_LOD_MRM, 0)
					    && NL3D::CMeshMRMSkinned::isCompatible(mb))
					{
						NL3D::CMRMParameters parameters;
						buildMRMParameters(n, parameters);
						// (numbers the builder does not take are said after the nodes; it is not asked of them)
						if (mrmParametersProblem(parameters).empty())
						{
							NL3D::CMeshBase::CMeshBaseBuild baseCopy = ctx->Bbm;
							NL3D::CMesh::CMeshBuild meshCopy = mb;
							std::vector<NL3D::CMesh::CMeshBuild *> noMorphTargets;
							std::vector<sint> materialRemap;
							std::string reason;
							NL3D::CMeshBase *built = buildMeshShape(baseCopy, meshCopy, noMorphTargets, true, parameters, materialRemap, &reason);
							if (!built && reason == "skinned-maxverts")
								refusedShapes[&node] = "its skinned MRM mesh has more vertices than the buffer of the skin manager holds";
							delete built;
						}
					}
					if (meshIdx < 0)
					{
						extras->setString("nel_skip_class", "encode");
						stats.skip("encode");
						notCarried[&node] = SNotCarried("its mesh is not carried: " + err, false);
					}
					else
					{
						b.attachMesh(nodeIdx[&node], meshIdx);
						carriedMeshes.insert(&node);
						if (skinInterop)
						{
							std::vector<float> ibms(skinJoints.size() * 16);
							for (size_t ji = 0; ji < skinJointNodes.size(); ++ji)
							{
								NLMISC::CMatrix w = nodeTRS[skinJointNodes[ji]].World;
								w.invert();
								w.get(&ibms[ji * 16]);
							}
							b.setNodeSkin(nodeIdx[&node], b.addSkin(skinJoints, &ibms[0]));
						}
						// Morph meta (viewing tier): mesh.weights defaults + targetNames; record
						// the node for sampled "weights" channels (BSNames parallels bsList)
						if (bsCount && ctx->Bbm.BSNames.size() == bsCount)
						{
							SMorphMeshNode mn;
							mn.RawName = name;
							mn.Node = nodeIdx[&node];
							mn.Names = ctx->Bbm.BSNames;
							mn.Defaults.resize(bsCount);
							for (size_t k = 0; k < bsCount; ++k)
								mn.Defaults[k] = (k < ctx->Bbm.DefaultBSFactors.size()
									? ctx->Bbm.DefaultBSFactors[k] : 0.0f) / 100.0f;
							b.setMeshMorphMeta(meshIdx, mn.Names, mn.Defaults);
							morphNodes.push_back(mn);
						}
						++stats.Meshes;
						haveMesh = true;
					}
				}
			}
		}

		// Per-node NeL data the shape build consumes downstream
		extras->setBool("nel_cast_shadows", ctx->Bbm.bCastShadows);
		extras->setBool("nel_rcv_shadows", ctx->Bbm.bRcvShadows);
		extras->setBool("nel_lighting_local_atten", ctx->Bbm.UseLightingLocalAttenuation);
		extras->setInt("nel_collision_mesh_gen", (sint64)ctx->Bbm.CollisionMeshGeneration);
		if (ctx->HasLightMap)
			extras->setBool("nel_lightmap", true);
		if (!ctx->Bbm.BSNames.empty())
		{
			extras->setBool("nel_has_morpher", true);
			CJsonValue *bsn = extras->setArray("nel_bs_names");
			for (uint k = 0; k < ctx->Bbm.BSNames.size(); ++k)
				bsn->pushString(ctx->Bbm.BSNames[k]);
			CJsonValue *bsf = extras->setArray("nel_bs_factors");
			for (uint k = 0; k < ctx->Bbm.DefaultBSFactors.size(); ++k)
				bsf->pushDouble(ctx->Bbm.DefaultBSFactors[k]);
		}

		// LOD slot data (used whether this node is a multilod LOD0, a plain mesh, or a slave)
		extras->setDouble("nel_lod_dist_max", getScriptAppDataFloat(n, NEL3D_APPDATA_LOD_DIST_MAX, 1000.f));
		extras->setDouble("nel_lod_blend_length", NODEPROPS::nodePropFloat(n, NLSCENEPROPS::LodBlendLength));
		if (NODEPROPS::nodePropBool(n, NLSCENEPROPS::LodBlendIn))
			extras->setBool("nel_lod_blend_in", true);
		if (NODEPROPS::nodePropBool(n, NLSCENEPROPS::LodBlendOut))
			extras->setBool("nel_lod_blend_out", true);
		if (NODEPROPS::nodePropBool(n, NLSCENEPROPS::LodCoarseMesh))
			extras->setBool("nel_lod_coarse_mesh", true);
		if (getScriptAppDataInt(n, NEL3D_APPDATA_LOD_MRM, 0) && !coarseSlot)
		{
			extras->setBool("nel_lod_mrm", true);
			NL3D::CMRMParameters params;
			buildMRMParameters(n, params);
			extras->setInt("nel_mrm_nlods", params.NLods);
			extras->setInt("nel_mrm_divisor", params.Divisor);
			extras->setInt("nel_mrm_skin_reduction", (sint64)params.SkinReduction);
			extras->setDouble("nel_mrm_dist_finest", params.DistanceFinest);
			extras->setDouble("nel_mrm_dist_middle", params.DistanceMiddle);
			extras->setDouble("nel_mrm_dist_coarsest", params.DistanceCoarsest);
		}

		if (isSlave)
		{
			extras->setBool("nel_lod_slave", true);
			continue;
		}

		// No standalone shape from a meshless node (direct parity: buildShapeForNode returns
		// NULL when the eval fails) — unless it is a multilod parent, whose shape can still
		// assemble from the slave slots alone (not after a Physique-decode failure, which kills
		// the whole shape on the direct route).
		if (!haveMesh && (lodCount == 0 || shapeSuppressed))
			continue;

		// A node with the data of a shape: nel_shape_name. Whether the shape is written is the node's own switches
		// (nel_shape repeats them for a reader that does not know the properties)
		extras->setBool("nel_shape", exported);
		extras->setString("nel_shape_name", NLMISC::toLowerAscii(name));

		bool haveCoarse = false;
		if (lodCount > 0)
		{
			extras->setInt("nel_lod_count", lodCount);
			// The materials of the node start the base of the shape. Its mesh carries them (nel_materials); a node
			// whose mesh was not evaluated carries them itself, for the shape its LOD nodes still give
			if (!haveMesh)
			{
				CJsonValue *mats = extras->setArray("nel_base_materials");
				for (size_t m = 0; m < ctx->GltfMats.size(); ++m)
					mats->pushInt(ctx->GltfMats[m]);
			}
			for (uint l = 0; l < lodCount && l < 10; ++l)
			{
				std::string nm = getScriptAppDataStr(n, NEL3D_APPDATA_LOD_NAME + l, "");
				char keyBuf[32];
				snprintf(keyBuf, sizeof(keyBuf), "nel_lod_name_%u", l);
				extras->setString(keyBuf, nm);
				if (!nm.empty())
				{
					std::map<std::string, INode *>::iterator lodIt = nodesByName.find(NLMISC::toLowerAscii(nm));
					if (lodIt != nodesByName.end()
					    && NODEPROPS::nodePropBool(dynamic_cast<CNodeImpl *>(lodIt->second), NLSCENEPROPS::LodCoarseMesh))
						haveCoarse = true;
				}
			}
			if (NODEPROPS::nodePropBool(n, NLSCENEPROPS::LodDynamicMesh))
				extras->setBool("nel_lod_dynamic_mesh", true);
			// the LOD nodes whose level the glTF does not carry for this node (their mesh is in the space of another)
			std::map<INode *, std::vector<std::string> >::const_iterator notCarried = lodNotCarried.find(&node);
			if (notCarried != lodNotCarried.end())
			{
				CJsonValue *names = extras->setArray("nel_lod_not_carried");
				for (size_t k = 0; k < notCarried->second.size(); ++k)
					names->pushString(notCarried->second[k]);
			}
		}
		extras->setBool("nel_coarse", haveCoarse);
		if (getScriptAppDataInt(n, NEL3D_APPDATA_EXPORT_ANIMATED_MATERIALS, 0))
			extras->setBool("nel_animated_materials", true);
		if (getScriptAppDataInt(n, NEL3D_APPDATA_AUTOMATIC_ANIMATION, 0))
			extras->setBool("nel_auto_anim", true);
	}

	// The shape exporter fails its run for a node it is asked to write whose shape, or a level of whose shape, it does not
	// build (its exportFile and MAXSHAPE::buildNodeShape, in their order): so does the conversion, once the file is
	// written, for such a node whose shape or level the glTF does not carry, and for one the glTF carries as the .max file
	// holds it whose shape that build refuses (the build from the glTF refuses it as well). An error line names the file,
	// the node and why; a node whose mesh is not carried and that no such line names (a switch of its own keeps it out, or
	// no node that lists it gives a shape) is said with a SKIP line. A node whose own material is not read and that fails
	// the run (unreadNodes) is said above. Beyond the rule of the shape exporter, the conversion fails for a shape or a
	// level the glTF alone does not carry (a material it does not carry, a mesh it does not encode: SNotCarried), which the
	// shape exporter builds.
	{
		std::set<INode *> named;
		for (uint i = 0; i < allNodes.size(); ++i)
		{
			INode &node = *allNodes[i];
			CNodeImpl *n = dynamic_cast<CNodeImpl *>(&node);
			const std::string name = nodeName(node);
			CSceneClass *base = baseObjectOf(node);
			if (!isGeometryOrShape(base) || lodNames.count(NLMISC::toLowerAscii(name)) || !shapeProcessSelectsNode(node, base->classDesc()->classId())
			    || unreadNodes.count(&node))
				continue;
			const char *path = maxPath.c_str();
			// the shape file is named after the node
			std::string unusable;
			if (!NLMISC::CFile::isUsableFileName(NLMISC::toLowerAscii(name) + ".shape", &unusable))
			{
				fprintf(stderr, "ERROR: %s: node '%s': its name cannot name its shape file (%s): rename the node\n", path, name.c_str(), unusable.c_str());
				unbuiltShapes = true;
				named.insert(&node);
				continue;
			}
			std::map<INode *, SNotCarried>::const_iterator own = notCarried.find(&node);
			if (specialNodes.count(&node))
			{
				std::map<INode *, std::string>::const_iterator refused = refusedShapes.find(&node);
				if (own != notCarried.end())
					fprintf(stderr, "ERROR: %s: node '%s': its shape is not carried: %s\n", path, name.c_str(), own->second.Reason.c_str());
				else if (refused != refusedShapes.end())
					fprintf(stderr, "ERROR: %s: node '%s': its shape is not built: %s; the glTF carries the node as the .max file holds it\n", path,
					    name.c_str(), refused->second.c_str());
				else
					continue;
				unbuiltShapes = true;
				named.insert(&node);
				continue;
			}
			// the numbers of an MRM the builder does not take, of the node and of each of its LOD nodes that gives an MRM
			const uint lodCount = (uint)getScriptAppDataInt(n, NEL3D_APPDATA_LOD_NAME_COUNT, 0);
			{
				std::vector<CNodeImpl *> mrmNodes;
				if (getScriptAppDataInt(n, NEL3D_APPDATA_LOD_MRM, 0) != 0 && (lodCount == 0 || !isCoarseMeshSlot(n)))
					mrmNodes.push_back(n);
				for (uint l = 0; l < lodCount && l < 10; ++l)
				{
					std::map<std::string, INode *>::const_iterator it = nodesByName.find(NLMISC::toLowerAscii(getScriptAppDataStr(n, NEL3D_APPDATA_LOD_NAME + l, "")));
					CNodeImpl *sn = it != nodesByName.end() ? dynamic_cast<CNodeImpl *>(it->second) : NULL;
					if (sn && getScriptAppDataInt(sn, NEL3D_APPDATA_LOD_MRM, 0) != 0 && !isCoarseMeshSlot(sn))
						mrmNodes.push_back(sn);
				}
				std::string problem;
				for (size_t m = 0; m < mrmNodes.size() && problem.empty(); ++m)
				{
					NL3D::CMRMParameters parameters;
					buildMRMParameters(mrmNodes[m], parameters);
					problem = mrmParametersProblem(parameters);
					if (!problem.empty() && mrmNodes[m] != n)
						problem = "its LOD '" + nodeName(*mrmNodes[m]) + "': " + problem;
				}
				if (!problem.empty())
				{
					fprintf(stderr, "ERROR: %s: node '%s': its shape is not built: %s; the glTF carries the node as the .max file holds it\n", path, name.c_str(),
					    problem.c_str());
					unbuiltShapes = true;
					named.insert(&node);
					continue;
				}
			}
			if (lodCount == 0)
			{
				std::map<INode *, std::string>::const_iterator refused = refusedShapes.find(&node);
				if (own != notCarried.end())
					fprintf(stderr, "ERROR: %s: node '%s': its shape is not carried: %s\n", path, name.c_str(), own->second.Reason.c_str());
				else if (refused != refusedShapes.end())
					fprintf(stderr, "ERROR: %s: node '%s': its shape is not built: %s; the glTF carries the node as the .max file holds it\n", path,
					    name.c_str(), refused->second.c_str());
				else
					continue;
				unbuiltShapes = true;
				named.insert(&node);
				continue;
			}
			// a multi-LOD shape: its own level, then the level of each LOD node it lists (a name no node has gives none, the
			// shape exporter warns of it; a name several nodes have gives no shape)
			std::string whole, refused;
			std::vector<std::string> left;
			std::vector<INode *> leftNodes;
			bool anyCarried = carriedMeshes.count(&node) != 0, said = false;
			if (own != notCarried.end())
			{
				if (own->second.WholeShape)
					whole = own->second.Reason;
				else
					left.push_back("its own level: " + own->second.Reason);
			}
			for (uint l = 0; l < lodCount && l < 10 && whole.empty() && refused.empty() && !said; ++l)
			{
				const std::string lodName = getScriptAppDataStr(n, NEL3D_APPDATA_LOD_NAME + l, "");
				const std::string key = NLMISC::toLowerAscii(lodName);
				std::map<std::string, uint>::const_iterator count = nodesOfName.find(key);
				if (lodName.empty() || count == nodesOfName.end())
					continue;
				if (count->second > 1)
				{
					refused = NLMISC::toString("its LOD list names '%s', and %u nodes of the scene have that name (the ASSET ERROR of this node says which)",
					    lodName.c_str(), count->second);
					break;
				}
				INode *lod = nodesByName[key];
				// (a LOD node whose own material is not read is said above)
				if (unreadNodes.count(lod))
					said = true;
				else if (!carriedMeshes.count(lod))
				{
					std::map<INode *, SNotCarried>::const_iterator nc = notCarried.find(lod);
					std::string reason;
					if (nc != notCarried.end())
						reason = nc->second.Reason;
					else
					{
						// (a node that is no geometry, which the glTF carries without a mesh: the shape exporter evaluates
						// it as a level, and its object is not read as a mesh)
						SEvalMesh probe;
						std::vector<std::string> warnings;
						reason = evalNodeMesh(*lod, probe, &warnings) ? std::string("its object is not carried as a mesh") : notReadAsMesh(warnings);
					}
					left.push_back("its LOD '" + nodeName(*lod) + "': " + reason);
					leftNodes.push_back(lod);
				}
				else
					anyCarried = true;
			}
			if (said && whole.empty())
				continue;
			std::string levels;
			for (size_t k = 0; k < left.size(); ++k)
				levels += (k ? "; " : "") + left[k];
			if (!whole.empty())
				fprintf(stderr, "ERROR: %s: node '%s': its shape is not carried: %s\n", path, name.c_str(), whole.c_str());
			else if (!refused.empty())
				fprintf(stderr, "ERROR: %s: node '%s': its shape is not built: %s; the glTF carries the node as the .max file holds it\n", path, name.c_str(),
				    refused.c_str());
			else if (!left.empty() && !anyCarried)
				fprintf(stderr, "ERROR: %s: node '%s': its shape is not carried: no level of it is: %s\n", path, name.c_str(), levels.c_str());
			else if (!left.empty())
				fprintf(stderr, "ERROR: %s: node '%s': a level of its shape is not carried: %s; the glTF carries its shape without it\n", path, name.c_str(),
				    levels.c_str());
			else
				continue;
			unbuiltShapes = true;
			// what the line says is not said again with a SKIP line; the line about a name several nodes have says no
			// level, and the levels not carried before it keep their SKIP lines (its own too)
			if (refused.empty())
			{
				named.insert(&node);
				named.insert(leftNodes.begin(), leftNodes.end());
			}
		}
		for (uint i = 0; i < allNodes.size(); ++i)
		{
			std::map<INode *, SNotCarried>::const_iterator nc = notCarried.find(allNodes[i]);
			if (nc != notCarried.end() && !named.count(allNodes[i]))
				fprintf(stderr, "SKIP gltf '%s': %s\n", nodeName(*allNodes[i]).c_str(), nc->second.Reason.c_str());
		}
	}

	// What the nodes hold that no tool reads through the property table, by kind: carried in nel_props_raw
	for (std::map<std::pair<uint32, uint>, uint>::const_iterator it = rawEntries.begin(); it != rawEntries.end(); ++it)
	{
		const char *plural = it->second == 1 ? "" : "s";
		if (it->first.second < (uint)NLSCENEPROPS::NodePropCount)
			fprintf(stderr, "WARNING: the text in the entry %u of the NeL property '%s' is no value of it, or has no end (on %u node%s): the default "
			                "applies, as in the .max file, and the entry is carried as it is stored (nel_props_raw)\n",
			    it->first.first, NLSCENEPROPS::nodePropDesc((NLSCENEPROPS::TNodeProp)it->first.second).Key, it->second, plural);
		else
			fprintf(stderr, "WARNING: the entry %u of the NeL scripts is no NeL property of the property table (on %u node%s): it is carried as it "
			                "is stored (nel_props_raw), and no tool reads it from the glTF\n",
			    it->first.first, it->second, plural);
	}

	// Instance groups: the ig process's full flow over this file (selection order, XRef
	// resolution, clusters/portals/lights — pipeline_max_export_ig's code compiled in), each
	// built CInstanceGroup serialized verbatim into the asset-level nel_igs blob list. The
	// structural per-node nel_ig_name tags above are the artist-visible view; the blob is the
	// byte-exact carrier (dual representation, same rule as animation tracks).
	// A ligo brick goes through the flow of a brick, as the export of the .max file runs the tool with --ligo.
	{
		std::vector<std::pair<std::string, std::vector<uint8> > > igs;
		if (pmbExportIgsForGltf(maxPath, lm, isLigoBrick(maxPath), g_zoneCellSize, igs) != 0)
		{
			fprintf(stderr, "ERROR: %s: not every instance group of the file is in the glTF (the lines above say which is not, and why): it carries %u\n",
			    maxPath.c_str(), (uint)igs.size());
			missingIgs = true;
		}
		// (the instance group tool names the file of a group after it: a name that cannot name it fails its run, and the
		// build from the glTF refuses it as well; the glTF carries the group. The flow of a brick builds no group of such a
		// name, and its error line says so)
		for (size_t i = 0; i < igs.size(); ++i)
		{
			std::string unusable;
			if (!NLMISC::CFile::isUsableFileName(igs[i].first + ".ig", &unusable))
			{
				fprintf(stderr, "ERROR: %s: instance group '%s': its name cannot name its file (%s): rename it on its nodes\n", maxPath.c_str(),
				    igs[i].first.c_str(), unusable.c_str());
				missingIgs = true;
			}
		}
		if (!igs.empty())
		{
			embedBlobList(b, "nel_igs", igs);
			stats.Igs = (uint)igs.size();
		}
	}

	// Default animations: what the shape process writes of each node flagged for automatic animation (its pass over
	// every node of the scene: SHAPEANIM::isAnimToBeExported, buildNodeAnim), one file per node, named after the
	// node. Carried as the bytes of each, as the animation of the file is.
	{
		std::vector<std::pair<std::string, std::vector<uint8> > > shapeAnims;
		for (uint i = 0; i < allNodes.size(); ++i)
		{
			INode &node = *allNodes[i];
			if (!SHAPEANIM::isAnimToBeExported(node))
				continue;
			const std::string name = nodeName(node);
			// (the shape exporter names the file of the animation after the node as it is: a name that cannot name it fails
			// its run, and the build from the glTF refuses it as well; the glTF carries it)
			std::string unusable;
			if (!NLMISC::CFile::isUsableFileName(name + ".anim", &unusable))
			{
				fprintf(stderr, "ERROR: %s: node '%s': its name cannot name the file of its default animation (%s): rename the node\n", maxPath.c_str(),
				    name.c_str(), unusable.c_str());
				unbuiltShapes = true;
			}
			// (the material tracks are read from the material's blocks: none of a material that is not read)
			std::string unreadMaterial, mismatch;
			if (nodeMaterialBlocksMismatch(node, unreadMaterial, mismatch))
			{
				fprintf(stderr, "ERROR: %s: node '%s': its default animation is not carried: %s\n", maxPath.c_str(), name.c_str(),
				    unreadMaterialText(unreadMaterial, mismatch).c_str());
				unreadMaterials = true;
				continue;
			}
			NL3D::CAnimation animation;
			SHAPEANIM::buildNodeAnim(node, animation);
			NLMISC::CMemStream ms(false);
			animation.serial(ms);
			shapeAnims.push_back(std::make_pair(name, std::vector<uint8>(ms.buffer(), ms.buffer() + ms.length())));
		}
		if (!shapeAnims.empty())
			embedBlobList(b, "nel_shape_anims", shapeAnims);
	}

	// Animation: the anim process's whole-file flow ($Bip01-first + EXPORT_NODE_ANIMATION
	// selection, biped COM decode, track build — pipeline_max_export_anim's code compiled in),
	// the built CAnimation serialized verbatim into the asset-level nel_anim blob. Dual
	// representation per the plan: sampled glTF animation channels are a later additive interop
	// tier; the blob is the byte-exact carrier the corpus gates on.
	{
		std::vector<uint8> anim;
		std::vector<std::string> bareNodes;
		const int animResult = pmbExportAnimForGltf(maxPath, lm, anim, &bareNodes);
		if (animResult < 0)
			refusedFlows = true;
		if (animResult == 1 && !anim.empty())
		{
			std::string animName = NLMISC::toLowerAscii(NLMISC::CFile::getFilenameWithoutExtension(maxPath));
			embedBlob(b, "nel_anim", animName, anim);
			stats.Anims = 1;

			// Sampled glTF animation channels (viewing tier): the blob deserialized back into a
			// CAnimation, TRS tracks LINEAR-sampled at 30 fps onto the nodes whose names match
			// the track prefixes (rig rest pose landed with the skins tier). Lossy view — DCC
			// edits do not flow back; the blob stays authoritative. Non-TRS tracks (materials,
			// morph factors, note tracks) are not sampled yet.
			try
			{
				NLMISC::CMemStream ms(true);
				ms.fill(&anim[0], (uint32)anim.size());
				NL3D::CAnimation na;
				na.serial(ms);
				std::map<std::string, sint> byName;
				for (uint i = 0; i < allNodes.size(); ++i)
					byName[nodeTRS[allNodes[i]].Name] = nodeIdx[allNodes[i]];
				std::set<std::string> trackNames;
				na.getTrackNames(trackNames);
				const float fps = 30.0f;
				// Bare track names ("pos", not "Node.pos") belong to the selection node exported
				// with an empty prefix — the Ryzom per-node convention.
				std::string bareRoot = bareNodes.empty() ? std::string() : bareNodes[0];
				for (std::set<std::string>::const_iterator tn = trackNames.begin(); tn != trackNames.end(); ++tn)
				{
					std::string::size_type dot = tn->rfind('.');
					std::string chan = (dot == std::string::npos) ? *tn : tn->substr(dot + 1);
					std::string target = (dot == std::string::npos) ? bareRoot : tn->substr(0, dot);
					const char *path;
					int nComp;
					if (chan == "pos") { path = "translation"; nComp = 3; }
					else if (chan == "rotquat") { path = "rotation"; nComp = 4; }
					else if (chan == "scale") { path = "scale"; nComp = 3; }
					else continue;
					std::map<std::string, sint>::iterator ni = byName.find(target);
					if (target.empty() || ni == byName.end())
						continue;
					NL3D::UTrack *tr = na.getTrackByName(tn->c_str());
					if (!tr)
						continue;
					float t0 = tr->getBeginTime(), t1 = tr->getEndTime();
					uint n = (t1 > t0) ? (uint)((t1 - t0) * fps + 0.5f) + 1 : 1;
					std::vector<float> times(n), values;
					values.reserve((size_t)n * nComp);
					NLMISC::CQuat prevQ;
					bool ok = true, havePrev = false;
					for (uint s = 0; s < n && ok; ++s)
					{
						float t = (s + 1 == n) ? t1 : t0 + (float)s / fps;
						times[s] = t;
						if (nComp == 4)
						{
							NLMISC::CQuat q;
							ok = tr->interpolate(t, q);
							// hemisphere-align consecutive samples so viewers' slerp stays short
							if (havePrev && (q.x * prevQ.x + q.y * prevQ.y + q.z * prevQ.z + q.w * prevQ.w) < 0.0f)
							{
								q.x = -q.x; q.y = -q.y; q.z = -q.z; q.w = -q.w;
							}
							prevQ = q;
							havePrev = true;
							values.push_back(q.x);
							values.push_back(q.y);
							values.push_back(q.z);
							values.push_back(q.w);
						}
						else
						{
							NLMISC::CVector v;
							ok = tr->interpolate(t, v);
							values.push_back(v.x);
							values.push_back(v.y);
							values.push_back(v.z);
						}
					}
					if (!ok || times.empty())
						continue;
					b.addAnimChannel(animName, ni->second, path, times, values, nComp);
				}

				// Morph factor tracks -> "weights" channels (percent tracks / 100; targets
				// without a track hold their default). Track name replicates the anim
				// exporter's addMorphTracks: "<raw node name>.<target name>MorphFactor".
				for (size_t mi2 = 0; mi2 < morphNodes.size(); ++mi2)
				{
					const SMorphMeshNode &mn = morphNodes[mi2];
					std::vector<NL3D::UTrack *> ftracks(mn.Names.size(), (NL3D::UTrack *)nullptr);
					float t0 = 0.0f, t1 = 0.0f;
					bool any = false;
					for (size_t k = 0; k < mn.Names.size(); ++k)
					{
						NL3D::UTrack *tr = na.getTrackByName((mn.RawName + "." + mn.Names[k] + "MorphFactor").c_str());
						if (!tr && mn.RawName == bareRoot)
							tr = na.getTrackByName((mn.Names[k] + "MorphFactor").c_str());
						if (!tr)
							continue;
						ftracks[k] = tr;
						if (!any) { t0 = tr->getBeginTime(); t1 = tr->getEndTime(); any = true; }
						else
						{
							t0 = std::min(t0, tr->getBeginTime());
							t1 = std::max(t1, tr->getEndTime());
						}
					}
					if (!any)
						continue;
					uint n = (t1 > t0) ? (uint)((t1 - t0) * fps + 0.5f) + 1 : 1;
					std::vector<float> times(n), weights;
					weights.reserve((size_t)n * mn.Names.size());
					bool ok = true;
					for (uint s = 0; s < n && ok; ++s)
					{
						float t = (s + 1 == n) ? t1 : t0 + (float)s / fps;
						times[s] = t;
						for (size_t k = 0; k < mn.Names.size(); ++k)
						{
							float w = mn.Defaults[k];
							if (ftracks[k])
							{
								float f = 0.0f;
								ok = ok && ftracks[k]->interpolate(t, f);
								w = f / 100.0f;
							}
							weights.push_back(w);
						}
					}
					if (!ok)
						continue;
					b.addWeightsChannel(animName, mn.Node, times, weights, (int)mn.Names.size());
				}
			}
			catch (const std::exception &e)
			{
				fprintf(stderr, "WARNING: sampled animation channels failed: %s\n", e.what());
			}
		}
	}

	// Skeleton (.skel): the skel process's Bip01-rooted whole-file flow. It clears the
	// pointer-keyed rig caches before its walk (a fresh reconstruction from the shared scene —
	// deterministic, so flows before/after are unaffected; the clear predates the single-parse
	// refactor, when a previous flow's freed scene could alias under allocator reuse).
	{
		std::vector<uint8> bytes;
		const int skelResult = pmbExportSkelForGltf(lm, bytes);
		if (skelResult < 0)
			refusedFlows = true;
		if (skelResult == 1 && !bytes.empty())
		{
			embedBlob(b, "nel_skel", NLMISC::toLowerAscii(NLMISC::CFile::getFilenameWithoutExtension(maxPath)), bytes);
			++stats.Others;
		}
	}

	// Lightmap scene graph (.lmscene, design doc §11-lm): the 1_export half of the standalone
	// lightmapper, as produced by the direct exporter's --lm-scene run — receivers as pre-build
	// mesh data, occluders, and source-fidelity lights. Rides as an asset blob (the pre-build
	// intermediate is its own versioned NeL contract; the glTF mesh accessors feed the SHAPE
	// build, not the lightmapper's unwrap). A lightmap scene that is not made (-1, its error line says why) fails the run, as
	// it fails the shape exporter's --lm-scene run; 3 is a scene without lightmap receivers.
	{
		std::string lmName;
		std::vector<uint8> bytes;
		const int lmResult = pmbExportLmSceneForGltf(maxPath, lm, exportLighting, lmName, bytes);
		if (lmResult < 0)
		{
			fprintf(stderr, "ERROR: %s: the lightmap scene of the file is not in the glTF (the line above says why)\n", maxPath.c_str());
			unbuiltOutputs = true;
		}
		if (lmResult == 1 && !bytes.empty())
		{
			embedBlob(b, "nel_lmscene", lmName, bytes);
			++stats.Others;
		}
	}

	// Skeleton weight (.swt) and PACS primitives (.pacs_prim): single-output whole-file
	// processes — the shared flows (also the standalone tools' only code path) serialize into
	// asset-level blobs; mesh_export re-emits <stem>.swt / <stem>.pacs_prim. Full-parity rule:
	// every artifact the .max pipeline produces must be producible from the .gltf. An output the flow does not make
	// (-1, its error line says why) fails the run, as it fails the tool's; 3 is a file with nothing of the kind, which is
	// no warning of the conversion (the tool asked for that kind alone says it).
	{
		std::vector<uint8> bytes;
		const int swtResult = pmbExportSwtForGltf(lm, bytes);
		if (swtResult < 0)
		{
			fprintf(stderr, "ERROR: %s: the skeleton weights of the file are not in the glTF (the line above says why)\n", maxPath.c_str());
			unbuiltOutputs = true;
		}
		if (swtResult == 1 && !bytes.empty())
		{
			embedBlob(b, "nel_swt", NLMISC::toLowerAscii(NLMISC::CFile::getFilenameWithoutExtension(maxPath)), bytes);
			++stats.Others;
		}
	}
	{
		std::vector<uint8> bytes;
		const int pacsResult = pmbExportPacsPrimForGltf(lm, bytes);
		if (pacsResult < 0)
		{
			fprintf(stderr, "ERROR: %s: the PACS primitives of the file are not in the glTF (the line above says why)\n", maxPath.c_str());
			unbuiltOutputs = true;
		}
		if (pacsResult == 1 && !bytes.empty())
		{
			embedBlob(b, "nel_pacs_prim", NLMISC::toLowerAscii(NLMISC::CFile::getFilenameWithoutExtension(maxPath)), bytes);
			++stats.Others;
		}
	}

	// Vegetables (.veget): per-node outputs from the veget process's whole-file flow, in the
	// nel_vegets blob list (names as authored — the process writes <node>.veget). A node flagged as a vegetable that is
	// not built (the flow's error line says which and why), and one whose name cannot name its file, fail the run once
	// the file is written, as they fail the veget tool's; the list holds the vegetables that were built.
	{
		std::vector<std::pair<std::string, std::vector<uint8> > > vegets;
		uint vskipped = 0;
		if (pmbExportVegetsForGltf(lm, exportLighting, vegets, vskipped) != 0 || vskipped != 0)
		{
			fprintf(stderr, "ERROR: %s: not every node flagged as a vegetable is in the glTF (the lines above say which is not, and why): it carries %u\n",
			    maxPath.c_str(), (uint)vegets.size());
			unbuiltOutputs = true;
		}
		for (size_t i = 0; i < vegets.size(); ++i)
		{
			std::string unusable;
			if (!NLMISC::CFile::isUsableFileName(vegets[i].first + ".veget", &unusable))
			{
				fprintf(stderr, "ERROR: %s: veget '%s': its name cannot name its file (%s): rename the node\n", maxPath.c_str(), vegets[i].first.c_str(),
				    unusable.c_str());
				unbuiltOutputs = true;
			}
		}
		if (!vegets.empty())
		{
			embedBlobList(b, "nel_vegets", vegets);
			stats.Others += (uint)vegets.size();
		}
	}

	// Character LODs (.clod): per-node outputs from the clod process, in the nel_clods list. A node flagged as a
	// character LOD that is not built (the flow's error line says which and why), and one whose name cannot name its
	// file, fail the run once the file is written, as they fail the clod tool's; the list holds the character LODs that
	// were built.
	{
		std::vector<std::pair<std::string, std::vector<uint8> > > clods;
		uint cskipped = 0;
		if (pmbExportClodsForGltf(lm, exportLighting, clods, cskipped) != 0 || cskipped != 0)
		{
			fprintf(stderr, "ERROR: %s: not every node flagged as a character LOD is in the glTF (the lines above say which is not, and why): it carries %u\n",
			    maxPath.c_str(), (uint)clods.size());
			unbuiltOutputs = true;
		}
		for (size_t i = 0; i < clods.size(); ++i)
		{
			std::string unusable;
			if (!NLMISC::CFile::isUsableFileName(clods[i].first + ".clod", &unusable))
			{
				fprintf(stderr, "ERROR: %s: clod '%s': its name cannot name its file (%s): rename the node\n", maxPath.c_str(), clods[i].first.c_str(),
				    unusable.c_str());
				unbuiltOutputs = true;
			}
		}
		if (!clods.empty())
		{
			embedBlobList(b, "nel_clods", clods);
			stats.Others += (uint)clods.size();
		}
	}

	// Collision mesh builds (.cmb): per-igname outputs from the cmb process, in the nel_cmbs
	// list. A ligo brick goes through the flow of a brick (the tool's --ligo). A collision node whose mesh is not read
	// (the collision mesh of its group is built without it), a collision mesh the flow does not build (1; 3 is a file
	// without collision geometry, said by no line) and a group whose name cannot name its file fail the run once the file is written, as
	// they fail the collision tool's (the flow's error lines say which and why); the list holds the collision meshes
	// that were built.
	{
		std::vector<std::pair<std::string, std::vector<uint8> > > cmbs;
		uint cnotread = 0;
		const int cmbResult = pmbExportCmbsForGltf(maxPath, lm, isLigoBrick(maxPath), cmbs, cnotread);
		if (cnotread != 0)
		{
			if (cnotread == 1)
				fprintf(stderr, "ERROR: %s: a collision node of the file is not read (the line above says which, and why): the glTF carries the collision mesh "
				                "of its group without it\n",
				    maxPath.c_str());
			else
				fprintf(stderr, "ERROR: %s: %u collision nodes of the file are not read (the lines above say which, and why): the glTF carries the collision "
				                "meshes of their groups without them\n",
				    maxPath.c_str(), cnotread);
			unbuiltOutputs = true;
		}
		if (cmbResult != 0 && cmbResult != 3)
		{
			fprintf(stderr, "ERROR: %s: not every collision mesh of the file is in the glTF (the lines above say which is not, and why): it carries %u\n",
			    maxPath.c_str(), (uint)cmbs.size());
			unbuiltOutputs = true;
		}
		for (size_t i = 0; i < cmbs.size(); ++i)
		{
			std::string unusable;
			if (!NLMISC::CFile::isUsableFileName(cmbs[i].first + ".cmb", &unusable))
			{
				fprintf(stderr, "ERROR: %s: instance group '%s': its name cannot name its collision file (%s): rename it on its nodes\n", maxPath.c_str(),
				    cmbs[i].first.c_str(), unusable.c_str());
				unbuiltOutputs = true;
			}
		}
		if (!cmbs.empty())
		{
			embedBlobList(b, "nel_cmbs", cmbs);
			stats.Others += (uint)cmbs.size();
		}
	}

	// Ligo zone sources (zonematerial-*/zonetransition-*/zonespecial-*): the zone process's
	// whole-file flow (pipeline_max_export_zone compiled in with PMB_ZONE_NO_MAIN). Outputs
	// ride verbatim in the nel_zones blob list (authoritative — PatchMesh has no faithful glTF
	// form); the AUTHORED patches additionally tessellate into nel_proxy viewing meshes any
	// glTF consumer renders and the exact-tier importer ignores.
	{
		std::vector<std::pair<std::string, std::vector<uint8> > > zoneFiles;
		std::vector<SPmbZoneProxy> proxies;
		int nZones = pmbExportZonesForGltf(maxPath, lm, g_zoneBank, g_zoneCellSize, g_zoneSnap,
		                                   zoneFiles, &proxies);
		// A file the flow refuses, or a file of a brick it does not write (its error lines say why), fails the run once the
		// file is written, as it fails the zone tool's; the glTF carries the files of the bricks that were written, the files
		// the tool writes (the other bricks of a transition). A folder of the run that cannot be made or removed, or a file it
		// wrote that cannot be read back, is a fault of the run, not of the file (its error line says the path and the
		// remedy): the run fails, and nel_zones is not written
		if (nZones == -1)
		{
			fprintf(stderr, "ERROR: %s: not every ligo zone of the file is in the glTF (the lines above say which is not, and why): it carries %u files\n",
			    maxPath.c_str(), (uint)zoneFiles.size());
			unbuiltOutputs = true;
		}
		else if (nZones < 0)
		{
			fprintf(stderr, "ERROR: %s: the ligo zones of the file are not in the glTF (the lines above say why)\n", maxPath.c_str());
			refusedFlows = true;
		}
		if (!zoneFiles.empty())
		{
			embedBlobList(b, "nel_zones", zoneFiles);
			stats.Zones = (uint)zoneFiles.size();
		}
		for (size_t i = 0; i < proxies.size(); ++i)
		{
			const SPmbZoneProxy &pr = proxies[i];
			std::vector<float> pos, norm, uv;
			std::vector<uint32> idx;
			for (size_t p = 0; p < pr.Patches.size(); ++p)
			{
				const NL3D::CPatchInfo &pi = pr.Patches[p];
				const NL3D::CBezierPatch &patch = pi.Patch;
				uint ns = (pi.OrderS ? (uint)pi.OrderS : 1) * 2;
				uint nt = (pi.OrderT ? (uint)pi.OrderT : 1) * 2;
				uint32 base = (uint32)(pos.size() / 3);
				for (uint j = 0; j <= nt; ++j)
					for (uint k = 0; k <= ns; ++k)
					{
						float s = (float)k / (float)ns, t = (float)j / (float)nt;
						NLMISC::CVector v = patch.eval(s, t);
						NLMISC::CVector nv = patch.evalNormal(s, t);
						pos.push_back(v.x); pos.push_back(v.y); pos.push_back(v.z);
						norm.push_back(nv.x); norm.push_back(nv.y); norm.push_back(nv.z);
						uv.push_back(s); uv.push_back(t);
					}
				for (uint j = 0; j < nt; ++j)
					for (uint k = 0; k < ns; ++k)
					{
						uint32 va = base + j * (ns + 1) + k;
						uint32 vb = va + 1;
						uint32 vc = va + (ns + 1);
						uint32 vd = vc + 1;
						idx.push_back(va); idx.push_back(vc); idx.push_back(vb);
						idx.push_back(vb); idx.push_back(vc); idx.push_back(vd);
					}
			}
			sint meshIdx = b.addProxyMesh(pr.NodeName, pos, norm, uv, idx);
			if (meshIdx < 0)
				continue;
			sint nodeIdx2 = b.addNode(pr.NodeName + ".zoneproxy", NLMISC::CVector(0, 0, 0),
			                          NLMISC::CQuat(0, 0, 0, 1), NLMISC::CVector(1, 1, 1));
			b.attachMesh(nodeIdx2, meshIdx);
			CJsonValue *px = b.nodeExtras(nodeIdx2);
			px->setBool("nel_proxy", true);
			if (pr.Frozen)
				px->setBool("nel_proxy_frozen", true);
			roots.push_back(nodeIdx2);
		}
	}

	b.setSceneRoots(roots);

	if (!b.save(outPath))
	{
		fprintf(stderr, "ERROR: cannot write %s\n", outPath.c_str());
		return 1;
	}
	if (g_verbose)
		printf("OK %s\n", outPath.c_str());
	return (unreadMaterials || missingIgs || refusedFlows || notCarriedLevels || unbuiltShapes || unbuiltOutputs) ? 1 : 0;
}

static const char *const s_Tool = "pipeline_max_export_gltf";
// The options of the converter that take a value (an option given without it is a usage error that names it)
static const char *const s_ValueOptions[] = { "--db", "--path-alias", "--zone-bank", "--zone-cellsize", "--zone-snap", "--frame", NULL };

static void usage(FILE *f)
{
	fprintf(f, "usage: pipeline_max_export_gltf [--db <graphics-root>] [--path-alias <prefix>=<root>] [--zone-bank <bank.smallbank>]\n");
	fprintf(f, "                                [--zone-cellsize 160] [--zone-snap 1] [--no-lighting] [--frame <n>] [-v | --verbose]\n");
	fprintf(f, "                                <input.max> <outdir>\n");
	fprintf(f, "       pipeline_max_export_gltf --help\n");
	fprintf(f, "--zone-bank, --zone-cellsize, --zone-snap: the tile bank, the cell size and the snap of the zones of a ligo brick\n");
	fprintf(f, "%s", TOOLARGS::exitCodesHelp(false));
	fprintf(f, "%s", PMAXLOAD::FrameOptionHelp);
}

static int exportMain(int argc, char **argv)
{
	// the arguments in UTF-8, whatever the code page of the system: the editor gives paths in any script
	NLMISC::CUtf8Arguments utf8Arguments(argc, argv);
	NLMISC::CApplicationContext appContext;
	NL3D::registerSerial3d();

	std::string input, outDir;
	bool exportLighting = true;

	for (int i = 1; i < argc; ++i)
	{
		std::string arg = argv[i];
		if (arg == "--verbose" || arg == "-v")
			g_verbose = true;
		else if (arg == "--db" && i + 1 < argc)
			setDatabaseRoot(argv[++i]);
		else if (arg == "--path-alias" && i + 1 < argc)
		{
			std::string kv = argv[++i];
			std::string::size_type eq = kv.find('=');
			if (eq == std::string::npos)
				fprintf(stderr, "WARNING: --path-alias expects <prefix>=<root>, got '%s'\n", kv.c_str());
			else
				DBPATH::addAlias(kv.substr(0, eq), kv.substr(eq + 1));
		}
		else if (arg == "--zone-bank" && i + 1 < argc)
			g_zoneBank = argv[++i];
		else if (arg == "--zone-cellsize" && i + 1 < argc)
			NLMISC::fromString(argv[++i], g_zoneCellSize);
		else if (arg == "--zone-snap" && i + 1 < argc)
			NLMISC::fromString(argv[++i], g_zoneSnap);
		else if (arg == "--no-lighting")
			exportLighting = false;
		else if (arg == "--frame" && i + 1 < argc)
		{
			std::string why;
			if (!PMAXLOAD::parseFrameOption(argv[++i], s_GivenFrame, why))
			{
				fprintf(stderr, "%s\n", why.c_str());
				return TOOLARGS::ExitUsage;
			}
			s_FrameGiven = true;
		}
		else if (TOOLARGS::isHelp(arg))
		{
			usage(stdout);
			return TOOLARGS::ExitOk;
		}
		else if (TOOLARGS::refused(s_Tool, arg, s_ValueOptions))
			return TOOLARGS::ExitUsage;
		else if (input.empty())
			input = arg;
		else if (outDir.empty())
			outDir = arg;
		else
		{
			TOOLARGS::sayUnexpected(s_Tool, arg);
			return TOOLARGS::ExitUsage;
		}
	}

	if (input.empty() || outDir.empty())
	{
		usage(stderr);
		return TOOLARGS::ExitUsage;
	}
#ifdef NL_OS_WINDOWS
	// The path of the file in any spelling of the system: '\' and '/' both separate its folders here, and the name of the
	// file (the glTF and the outputs carried are named after it, a ligo brick is known by it) follows the last of either
	input = NLMISC::CPath::standardizePath(input, false);
#endif

	// Deduce the database root from the input path when not given (same as the shape exporter)
	if (databaseRoot().empty())
	{
		std::string abs = NLMISC::CPath::getFullPath(input, false);
		std::string::size_type p = abs.find("/stuff/");
		if (p == std::string::npos) p = abs.find("/landscape/");
		if (p == std::string::npos) p = abs.find("/sky_v2/");
		if (p != std::string::npos)
			setDatabaseRoot(abs.substr(0, p));
	}

	std::string stem = NLMISC::toLowerAscii(NLMISC::CFile::getFilenameWithoutExtension(input));
	std::string outPath = outDir + "/" + stem + ".gltf";

	SExportStats stats;
	int ret = exportFile(input, outPath, exportLighting, stats);
	printf("GLTF %s (%u meshes, %u special shapes, %u igs, %u anims, %u zones, %u others, %u skipped)\n", outPath.c_str(),
	       stats.Meshes, stats.Specials, stats.Igs, stats.Anims, stats.Zones, stats.Others, stats.Skipped);
	for (std::map<std::string, uint>::iterator it = stats.SkipReasons.begin(); it != stats.SkipReasons.end(); ++it)
		printf("SKIPCLASS %s %u\n", it->first.c_str(), it->second);
	return ret;
}

// A value of the scene that the file does not give at the time it was saved at fails the run with its error, which names the
// controller and the time, and the node where the reader knows it (PIPELINE::MAX::BUILTIN::EValueAtTime), rather than an
// output made of a value of another time
int main(int argc, char **argv)
{
	try
	{
		return exportMain(argc, argv);
	}
	catch (const PIPELINE::MAX::BUILTIN::EValueAtTime &e)
	{
		fprintf(stderr, "ERROR: %s; nothing more of the file is written\n", e.what());
		return 1;
	}
}

/* end of file */
