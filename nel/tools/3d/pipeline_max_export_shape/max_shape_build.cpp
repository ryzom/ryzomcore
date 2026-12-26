/**
 * \file max_shape_build.cpp
 * \brief See max_shape_build.h. The per-node build is the shape exporter's buildShapeForNode,
 * moved here from main.cpp unchanged in what it builds.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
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

#include <nel/misc/types_nl.h>
#include "max_shape_build.h"
#include "../pipeline_max_export_common/tool_contracts.h"

#include <nel/misc/atomic.h>
#include <nel/misc/common.h>

#include <nel/3d/mesh.h>
#include <nel/3d/mesh_mrm.h>
#include <nel/3d/mesh_mrm_skinned.h>
#include <nel/3d/mesh_multi_lod.h>
#include <nel/3d/mesh_geom.h>
#include <nel/3d/animation.h>
#include <nel/3d/water_shape.h>
#include <nel/3d/flare_shape.h>
#include <nel/3d/seg_remanence_shape.h>

#include <cstdio>
#include <cstdlib>

#include "../pipeline_max_export_common/db_path.h"
#include "../pipeline_max_export_common/max_load.h"
#include "../pipeline_max_export_common/xref_resolve.h"
#include "../pipeline_max_export_common/biped_rig.h"
#include "../pipeline_max_export_common/physique_skin.h"
#include "../pipeline_max_export_common/export_ids.h"
#include "../pipeline_max_export_common/node_props.h"
#include "mesh_eval.h"
#include "material_build.h"
#include "material_scene.h"
#include "mesh_build.h"
#include "anim_build.h"
#include "water_build.h"
#include "flare_build.h"
#include "remanence_build.h"
#include "interface_build.h"
#include "lm_scene_build.h"
#include "../nel_gltf/mesh_shape_build.h"
#include "../nel_gltf/gltf_special_shape.h"

#include "../pipeline_max/builtin/control_keyframer.h"
#include "../pipeline_max/builtin/scene_impl.h"
#include "../pipeline_max/builtin/i_node.h"
#include "../pipeline_max/builtin/node_impl.h"
#include "../pipeline_max/builtin/reference_maker.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;
using namespace MAXMATH;
using namespace SCENELIB;
using namespace MESHEVAL;
using namespace MATBUILD;
using namespace MESHBUILD;

namespace MAXSHAPE {

const char *shapeClassName(TShapeClass c)
{
	switch (c)
	{
	case ShapeMesh:
		return "mesh";
	case ShapeMeshMRM:
		return "mrm";
	case ShapeMeshMRMSkinned:
		return "mrm_skinned";
	case ShapeMultiLod:
		return "multi_lod";
	case ShapeWater:
		return "water";
	case ShapeFlare:
		return "flare";
	case ShapeRemanence:
		return "remanence";
	default:
		return "other";
	}
}

void SBuildStats::skip(const std::string &reason)
{
	++Skipped;
	++SkipReasons[reason];
	LastSkipReason = reason;
}

TShapeClass classOfShape(NL3D::IShape *shape)
{
	// Most derived first: CMeshMRMSkinned and CMeshMRM are not CMesh, but test them first anyway.
	if (dynamic_cast<NL3D::CMeshMRMSkinned *>(shape))
		return ShapeMeshMRMSkinned;
	if (dynamic_cast<NL3D::CMeshMRM *>(shape))
		return ShapeMeshMRM;
	if (dynamic_cast<NL3D::CMeshMultiLod *>(shape))
		return ShapeMultiLod;
	if (dynamic_cast<NL3D::CMesh *>(shape))
		return ShapeMesh;
	if (dynamic_cast<NL3D::CWaterShape *>(shape))
		return ShapeWater;
	if (dynamic_cast<NL3D::CFlareShape *>(shape))
		return ShapeFlare;
	if (dynamic_cast<NL3D::CSegRemanenceShape *>(shape))
		return ShapeRemanence;
	return ShapeOther;
}

// ---------------------------------------------------------------------------------------------
// PMB_SKIN_DUMP diagnostic — recursive dump of a Physique/Skin mod-app payload.
// Emits (chunk id, container flag, raw byte size, depth) so a future decode session has the
// structure map. Sizes come from CStorageRaw::Value size for leaves; containers recurse.
static void dumpModAppTree(const CStorageContainer *c, uint depth, uint maxDepth)
{
	if (!c || depth > maxDepth) return;
	const CStorageContainer::TStorageObjectContainer &children = c->chunks();
	std::string indent(depth * 2, ' ');
	for (CStorageContainer::TStorageObjectConstIt it = children.begin(); it != children.end(); ++it)
	{
		CStorageContainer *sub = dynamic_cast<CStorageContainer *>(it->second);
		CStorageRaw *raw = dynamic_cast<CStorageRaw *>(it->second);
		if (sub && !raw)
		{
			// Container
			uint childCount = (uint)sub->chunks().size();
			fprintf(stderr, "%s0x%04x container children=%u\n", indent.c_str(), it->first, childCount);
			if (depth + 1 <= maxDepth)
				dumpModAppTree(sub, depth + 1, maxDepth);
		}
		else if (raw)
		{
			size_t sz = raw->Value.size();
			fprintf(stderr, "%s0x%04x leaf size=%u", indent.c_str(), it->first, (uint)sz);
			if (sz >= 4 && sz <= 128)
			{
				fprintf(stderr, "  bytes[");
				for (size_t k = 0; k < sz && k < 128; ++k)
				{
					if (k && k % 4 == 0) fprintf(stderr, " ");
					fprintf(stderr, "%02x", raw->Value[k]);
				}
				fprintf(stderr, "]");
			}
			fprintf(stderr, "\n");
		}
		else
		{
			fprintf(stderr, "%s0x%04x (typed non-raw)\n", indent.c_str(), it->first);
		}
	}
}

static void dumpPhysiquePayload(const CStorageContainer *app)
{
	dumpModAppTree(app, 1, 5);
}

// ---------------------------------------------------------------------------------------------
// buildShape: the mesh path (CMesh / CMeshMRM / CMeshMultiLod)

namespace {

/// The geometries of the slots of a multi-LOD shape, deleted when the build of the shape ends before CMeshMultiLod::build
/// takes them (taken): by a return, or by a value the file does not give at its time (EValueAtTime), which buildNodeShape
/// catches
class CLodGeomsGuard
{
public:
	explicit CLodGeomsGuard(NL3D::CMeshMultiLod::CMeshMultiLodBuild &build)
	    : m_Build(build)
	    , m_Taken(false)
	{
	}
	~CLodGeomsGuard()
	{
		if (m_Taken)
			return;
		for (size_t s = 0; s < m_Build.LodMeshes.size(); ++s)
			delete m_Build.LodMeshes[s].MeshGeom;
	}
	/// CMeshMultiLod::build took them
	void taken() { m_Taken = true; }

private:
	CLodGeomsGuard(const CLodGeomsGuard &);
	CLodGeomsGuard &operator=(const CLodGeomsGuard &);
	NL3D::CMeshMultiLod::CMeshMultiLodBuild &m_Build;
	bool m_Taken;
};

/// The meshes of the morph targets of a node (buildBSList), deleted however the build of its shape ends: also by a value the
/// file does not give at its time, thrown while they are read
class CBlendShapesGuard
{
public:
	explicit CBlendShapesGuard(std::vector<NL3D::CMesh::CMeshBuild *> &list)
	    : m_List(list)
	{
	}
	~CBlendShapesGuard()
	{
		for (size_t i = 0; i < m_List.size(); ++i)
			delete m_List[i];
		m_List.clear();
	}

private:
	CBlendShapesGuard(const CBlendShapesGuard &);
	CBlendShapesGuard &operator=(const CBlendShapesGuard &);
	std::vector<NL3D::CMesh::CMeshBuild *> &m_List;
};

} /* anonymous namespace */

// Evaluate a node's mesh + build the CMesh::CMeshBuild against a caller-supplied CMeshBaseBuild
// (base materials + transform stay owned by the caller). Returns NULL on eval failure; sets
// noteMapExt/noteLightmap for the harness tags. The base node's CMeshBaseBuild is what feeds
// UVRouting + material count; a multi-lod slave rides on that same base.
bool evalAndBuildMesh(INode &node, SNodeTMCache &tmCache,
    const NL3D::CMeshBase::CMeshBaseBuild &buildBaseMesh,
    const SMaxMeshBaseBuild &maxBaseBuild,
    NL3D::CMesh::CMeshBuild &buildMesh, SBuildStats &stats,
    bool skinned, const MAXSCENE::SPluginMatrix *newBasis)
{
	std::string name = nodeName(node);
	SEvalMesh mesh;
	std::vector<std::string> warnings;
	const bool evaluated = evalNodeMesh(node, mesh, &warnings);
	stats.EvalWarnings.insert(stats.EvalWarnings.end(), warnings.begin(), warnings.end());
	if (!evaluated)
	{
		stats.skip("mesh-eval");
		return false;
	}
	buildMeshInterface(mesh, buildMesh, buildBaseMesh, maxBaseBuild, node, tmCache, skinned, nullptr, newBasis);
	return true;
}

// Apply Physique skinning onto a just-built CMeshBuild (fills SkinWeights + BonesNames + the
// PaletteSkin vertex flag). Returns false only on hard failure (caller may still ship the
// unskinned mesh or skip — currently we skip to keep the harness honest).
static bool tryApplyPhysique(INode &node, NL3D::CMesh::CMeshBuild &buildMesh,
                             const std::vector<CSceneClass *> &mods,
                             const std::vector<CStorageContainer *> &modApps,
                             CSceneClassContainer *ssc, SBuildStats &stats)
{
	std::string err;
	if (!PHYSIQUESKIN::applyPhysiqueSkinning(buildMesh, node, mods, modApps, ssc, &err))
	{
		stats.skip("skinned-physique");
		fprintf(stderr, "SKIP shape '%s': skinning failed: %s\n",
		        nodeName(node).c_str(), err.c_str());
		return false;
	}
	// Reference sets PaletteSkinFlag after a successful buildSkinning (export_mesh.cpp).
	buildMesh.VertexFlags |= NL3D::CVertexBuffer::PaletteSkinFlag;
	return true;
}

// Apply the interface weld when the node carries the appdata (post skinning, like the reference; the
// blend shapes of a Morpher, which buildBSList makes of their own nodes, are built without it).
// `newBasis`: the basis the mesh was built with.
static void tryApplyInterface(INode &node, NL3D::CMesh::CMeshBuild &buildMesh,
    SNodeTMCache &tmCache, bool skinned, const MAXSCENE::SPluginMatrix *newBasis = nullptr)
{
	if (!IFACEBUILD::useInterfaceMesh(node))
		return;
	IFACEBUILD::applyInterfaceToMeshBuild(node, buildMesh,
	    IFACEBUILD::interfaceToWorldMat(node, tmCache, skinned, newBasis), tmCache);
}

// buildBSList (Morpher blend-shape target list) lives in mesh_build — shared with the glTF
// writer's morph-target encoding.

// Construct an IMeshGeom (CMeshGeom or CMeshMRMGeom) from a built CMeshBuild — used per LOD slot
// in the multi-lod path (the slot node's own LOD_MRM appdata decides; the geom build itself is
// the shared NLGLTF::buildMeshGeom both routes call). Caller owns the returned pointer until
// CMeshMultiLod::build takes it.
static NL3D::IMeshGeom *buildMeshGeomFor(INode &node, NL3D::CMesh::CMeshBuild &buildMesh,
                                          uint numMaxMaterial)
{
	CNodeImpl *n = dynamic_cast<CNodeImpl *>(&node);
	NL3D::CMRMParameters parameters;
	bool wantMrm = getScriptAppDataInt(n, NEL3D_APPDATA_LOD_MRM, 0) != 0 && !isCoarseMeshSlot(n);
	if (wantMrm)
		buildMRMParameters(n, parameters);
	return NLGLTF::buildMeshGeom(buildMesh, numMaxMaterial, wantMrm, parameters);
}

// LOD slot flags from a slave's appdata.
static uint8 lodSlotFlags(CNodeImpl *n)
{
	uint8 flags = 0;
	// a slot blends in and out unless its node says otherwise, as the reference exporter plugin reads it
	if (NODEPROPS::nodePropBool(n, NLSCENEPROPS::LodBlendIn))
		flags |= NL3D::CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot::BlendIn;
	if (NODEPROPS::nodePropBool(n, NLSCENEPROPS::LodBlendOut))
		flags |= NL3D::CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot::BlendOut;
	if (NODEPROPS::nodePropBool(n, NLSCENEPROPS::LodCoarseMesh))
		flags |= NL3D::CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot::CoarseMesh;
	return flags;
}

// The material mapping of a mesh-class shape: build index k -> scene material and shape index.
static void fillMeshMaterials(INode &node, const NL3D::CMeshBase::CMeshBaseBuild &buildBaseMesh,
    const SMaxMeshBaseBuild &maxBaseBuild, const std::vector<sint> &materialRemap,
    std::vector<SBuiltMaterial> &out)
{
	std::vector<MATSCENE::SSceneMaterial> sceneMaterials;
	MATSCENE::nodeSceneMaterials(node, sceneMaterials);
	out.resize(maxBaseBuild.NumMaterials);
	for (uint k = 0; k < maxBaseBuild.NumMaterials; ++k)
	{
		SBuiltMaterial &m = out[k];
		if (k < sceneMaterials.size())
		{
			m.SceneMaterial = sceneMaterials[k].Material;
			m.MultiMaterial = sceneMaterials[k].Multi;
			m.SubMaterialSlot = sceneMaterials[k].Slot;
		}
		// (its place in the base: after the materials of the slots before it, for a LOD node of a multi-LOD shape)
		m.ShapeMaterial = maxBaseBuild.FirstMaterial + k < materialRemap.size() ? materialRemap[maxBaseBuild.FirstMaterial + k] : -1;
		if (k < maxBaseBuild.MaterialInfo.size())
			m.Name = maxBaseBuild.MaterialInfo[k].MaterialName;
		if (maxBaseBuild.FirstMaterial + k < buildBaseMesh.Materials.size())
			m.Material = buildBaseMesh.Materials[maxBaseBuild.FirstMaterial + k];
	}
}

// The material of a remanence or water shape: the node's single material.
static void fillSingleMaterial(INode &node, const NL3D::CMaterial *built, sint shapeMaterial,
    std::vector<SBuiltMaterial> &out)
{
	std::vector<MATSCENE::SSceneMaterial> sceneMaterials;
	MATSCENE::nodeSceneMaterials(node, sceneMaterials);
	out.resize(1);
	SBuiltMaterial &m = out[0];
	if (!sceneMaterials.empty())
	{
		m.SceneMaterial = sceneMaterials[0].Material;
		m.MultiMaterial = sceneMaterials[0].Multi;
		m.SubMaterialSlot = sceneMaterials[0].Slot;
		m.Name = materialName(m.SceneMaterial);
	}
	else
	{
		m.Name = "Default";
	}
	m.ShapeMaterial = shapeMaterial;
	if (built)
		m.Material = *built;
}

static NL3D::IShape *buildNodeShapeAtTime(INode &node, SNodeTMCache &tmCache, const SSceneNodes &nodes,
    const SBuildOptions &options, SBuildStats &stats, CSceneClassContainer *ssc,
    LMSCENE::SCollector *lmc, bool lmOnly, SNodeShapeInfo *info)
{
	const bool exportLighting = options.ExportLighting;
	CNodeImpl *n = dynamic_cast<CNodeImpl *>(&node);
	std::string name = nodeName(node);

	std::vector<CSceneClass *> mods;
	std::vector<CStorageContainer *> modApps;
	CSceneClass *base = baseObjectOf(node, &mods, &modApps);
	if (!base) return nullptr;
	NLMISC::CClassId cid = base->classDesc()->classId();

	// The special shape classes, each with a builder of its own; a wave maker has none
	if (cid.a() == CLASSID_PARTA_NEL_WAVE_MAKER)
	{
		stats.skip("wavemaker");
		fprintf(stderr, "SKIP shape '%s': wave maker not implemented\n", name.c_str());
		return nullptr;
	}
	if (getScriptAppDataInt(n, NEL3D_APPDATA_USE_REMANENCE, 0))
	{
		if (lmOnly) return nullptr; // specials never collect as lightmap receivers
		NL3D::IShape *rs = REMANENCEBUILD::buildRemanenceShape(node, tmCache, exportLighting);
		if (!rs)
		{
			stats.skip("remanence");
			return nullptr;
		}
		// (a remanence whose trail its render does not draw: an error of the node, as the build from a glTF of the
		// converter says it of its node)
		{
			const NL3D::CSegRemanenceShape *srs = dynamic_cast<const NL3D::CSegRemanenceShape *>(rs);
			const std::string problem = srs ? NLGLTF::remanenceTrailProblem(srs->getNumCorners(), srs->getNumSlices()) : std::string();
			if (!problem.empty())
			{
				fprintf(stderr, "ERROR: node '%s': its shape is not built: %s\n", name.c_str(), problem.c_str());
				delete rs;
				stats.skip("remanence-trail");
				return nullptr;
			}
		}
		if (info)
		{
			info->Class = ShapeRemanence;
			info->Skinned = false;
			NL3D::CSegRemanenceShape *srs = dynamic_cast<NL3D::CSegRemanenceShape *>(rs);
			fillSingleMaterial(node, srs ? &srs->getMaterial() : nullptr, 0, info->Materials);
		}
		return rs;
	}
	if (cid.a() == CLASSID_PARTA_NEL_FLARE)
	{
		if (lmOnly) return nullptr;
		NL3D::IShape *fs = FLAREBUILD::buildFlareShape(node, tmCache);
		if (!fs)
		{
			stats.skip("flare");
			return nullptr;
		}
		if (info)
		{
			// The flare textures come from the flare object, not from a material.
			info->Class = ShapeFlare;
			info->Skinned = false;
			info->Materials.clear();
		}
		return fs;
	}
	if (hasWaterMaterial(node))
	{
		if (lmOnly) return nullptr;
		NL3D::IShape *ws = WATERBUILD::buildWaterShape(node, tmCache);
		if (!ws)
		{
			// The water builder logs its own reason; count as a skip so the harness bucket is
			// specific (the reference exporter returns NULL in the same cases without further
			// output — missing required maps, empty geometry).
			stats.skip("water");
			return nullptr;
		}
		if (info)
		{
			info->Class = ShapeWater;
			info->Skinned = false;
			fillSingleMaterial(node, nullptr, -1, info->Materials);
		}
		return ws;
	}

	// Skinning detection (Physique/Skin): PHYSIQUESKIN::hasSkinModifier, the rule of the converter and of the editor's
	// view as well. Both decode in PHYSIQUESKIN (a Skin first when a node has both, as the reference export does); the
	// skin is applied after the mesh evaluation, which leaves both modifiers out. Both are asked on (ClassId,
	// SuperClassId): the ClassId (0x100, 0) is shared by four classes (Physique is SuperClassId 0x810).
	const bool skinModifier = PHYSIQUESKIN::hasSkinModifier(mods);
	bool hasPhysique = skinModifier;
	for (uint i = 0; i < mods.size(); ++i)
	{
		NLMISC::CClassId mcid = mods[i]->classDesc()->classId();
		TSClassId mscid = mods[i]->classDesc()->superClassId();
		bool isPhysique = PHYSIQUESKIN::isPhysiqueModifier(mods[i]);
		bool isSkin = PHYSIQUESKIN::isSkinModifier(mods[i]);
		if (isPhysique || isSkin)
		{
			if (getenv("PMB_SKIN_DUMP"))
			{
				CStorageContainer *app = (i < modApps.size()) ? modApps[i] : nullptr;
				fprintf(stderr, "PMB_SKIN_DUMP node='%s' modifier=%s cid=(0x%x,0x%x) sup=0x%x\n",
				        name.c_str(), isPhysique ? "Physique" : "Skin",
				        mcid.a(), mcid.b(), (uint32)mscid);
				if (app)
					dumpPhysiquePayload(app);
				else
					fprintf(stderr, "  (no mod-app slot)\n");
				CReferenceMaker *mrm = dynamic_cast<CReferenceMaker *>(mods[i]);
				if (mrm)
				{
					fprintf(stderr, "  MODREFS count=%u\n", (uint)mrm->nbReferences());
					for (uint r = 0; r < mrm->nbReferences(); ++r)
					{
						CSceneClass *ref = dynamic_cast<CSceneClass *>(mrm->getReference(r));
						if (!ref) { fprintf(stderr, "    ref[%u] = NULL\n", r); continue; }
						INode *rn = dynamic_cast<INode *>(ref);
						fprintf(stderr, "    ref[%u] cid=(0x%x,0x%x) sup=0x%x %s%s\n", r,
						        ref->classDesc()->classId().a(), ref->classDesc()->classId().b(),
						        (uint32)ref->classDesc()->superClassId(),
						        rn ? "NODE '" : "", rn ? nodeName(*rn).c_str() : "");
					}
				}
			}
		}
	}
	if (hasPhysique && getenv("PMB_NO_SKIN"))
	{
		// Debug: export the evaluated mesh rigid, to compare its geometry with a reference export that
		// came out without its skin
		fprintf(stderr, "PMB_NO_SKIN: '%s' exported without its skin\n", name.c_str());
		hasPhysique = false;
	}
	// Viewport build without a skeleton: the evaluated mesh, rigid, in the node's local space
	if (options.SkinnedRigid)
		hasPhysique = false;

	// Multi-lod object detection (LOD_NAME_COUNT > 0 = the node has LOD slaves — LOD 0 is the
	// node itself + up to 9 slaves resolved by NAME from the LOD_NAME + i appdata; each slave
	// contributes ONE MeshGeom slot to a CMeshMultiLod. The materials live at the base level: those of
	// the node, then those each slave adds for its own faces. The default transform and the camera
	// collision are those of the node.
	// Note: multi-lod + Physique is rare in the corpus; we still apply skinning per slot when
	// the parent/slave carries Physique (hasPhysique covers the parent; slaves re-detect).
	uint lodCount = (uint)getScriptAppDataInt(n, NEL3D_APPDATA_LOD_NAME_COUNT, 0);

	// The numbers of an MRM the builder does not take (it ends the program on them): no shape, with the node and
	// the numbers said, before anything of the node is collected.
	{
		const std::string problem = mrmProblemOf(node, nodes, options.NoMrm);
		if (!problem.empty())
		{
			if (!lmOnly)
				fprintf(stderr, "ERROR: node '%s': its shape is not built: %s\n", name.c_str(), problem.c_str());
			stats.skip("mrm-numbers");
			return nullptr;
		}
	}

	// Interface meshes (border normal welding against another .max via INTERFACE_FILE appdata)
	// are applied post-build per mesh below (IFACEBUILD::applyInterfaceToMeshBuild — the
	// headless replication of the reference's export_mesh_interface.cpp).

	// Nodes carrying the custom UVW-mapping plugin modifier ("Map Extender", mapext198m3.dlm,
	// (0x2ec82081, 0x045a6271)): the reference .shape UVs of these assets are garbage (see
	// pipeline_max_design.md §9 T3 caveats) — export proceeds, but the harness buckets them
	// out of UV-sensitive comparison via this tag.
	if (options.PrintHarnessTags)
	{
		static const NLMISC::CClassId CLASSID_MAP_EXTENDER(0x2ec82081, 0x045a6271);
		for (uint i = 0; i < mods.size(); ++i)
		{
			if (mods[i]->classDesc()->classId() == CLASSID_MAP_EXTENDER)
			{
				printf("MAPEXT %s\n", NLMISC::toLowerAscii(name).c_str());
				break;
			}
		}
	}

	// Base mesh (materials, flags, default transform) of the node: the start of the base of a
	// multi-lod, which its slots add to, and the sole build for the single-mesh path.
	Matrix3M localTM = getLocalMatrix(node, tmCache);
	SMaxMeshBaseBuild maxBaseBuild;
	NL3D::CMeshBase::CMeshBaseBuild buildBaseMesh;
	buildBaseMeshInterface(buildBaseMesh, maxBaseBuild, node, tmCache, localTM, exportLighting);

	// Lightmapped materials: the reference computed lightmaps at export time (exportLighting);
	// the headless design exports unmapped (design doc §9) — tag for the harness bucket.
	bool hasLightMapMaterial = false;
	for (uint i = 0; i < buildBaseMesh.Materials.size(); ++i)
	{
		if (buildBaseMesh.Materials[i].getShader() == NL3D::CMaterial::LightMap)
		{
			hasLightMapMaterial = true;
			if (options.PrintHarnessTags)
				printf("LIGHTMAP %s\n", NLMISC::toLowerAscii(name).c_str());
			break;
		}
	}

	// Lightmap scene-graph collection (--lm-scene, design doc §11-lm): record this node as a
	// receiver — pre-build base + per-geom mesh builds (copied BEFORE the shape build mutates
	// them) + the shape-build recipe. The standalone lightmapper re-runs calc_lm on these and
	// finishes the build; the exporter's own output stays unmapped as before.
	bool lmCollect = lmc && hasLightMapMaterial;
	if (lmCollect && hasPhysique)
	{
		// Skinned receivers would break the object-space convention (skinned VBs export in
		// world space, §10z-treize) and the reference never lightmaps skinned content.
		fprintf(stderr, "WARNING: '%s' is skinned AND lightmapped — not collected as a"
		                " lightmap receiver\n", name.c_str());
		lmCollect = false;
	}
	// Lightmap-scene-only mode (the nel_lmscene blob flow): nodes that don't collect as
	// receivers contribute nothing — skip the expensive mesh eval/build for them. Receiver
	// nodes still take the FULL build path below so the collected pre-build data (and any
	// build-failure bail-out) is bit-for-bit the direct --lm-scene run's.
	if (lmOnly && !lmCollect)
		return nullptr;
	NL3D::CLightmapReceiver lmRecv;
	if (lmCollect)
	{
		lmRecv.NodeName = name;
		lmRecv.BaseBuild = buildBaseMesh;
		lmRecv.MultiLod = lodCount > 0;
		lmRecv.StaticLod = !NODEPROPS::nodePropBool(n, NLSCENEPROPS::LodDynamicMesh);
		lmRecv.WantMrm = getScriptAppDataInt(n, NEL3D_APPDATA_LOD_MRM, 0) != 0;
		if (lmRecv.WantMrm)
		{
			NL3D::CMRMParameters parameters;
			buildMRMParameters(n, parameters);
			lmRecv.MrmNLods = parameters.NLods;
			lmRecv.MrmDivisor = parameters.Divisor;
			lmRecv.MrmSkinReduction = (uint32)parameters.SkinReduction;
			lmRecv.MrmDistanceFinest = parameters.DistanceFinest;
			lmRecv.MrmDistanceMiddle = parameters.DistanceMiddle;
			lmRecv.MrmDistanceCoarsest = parameters.DistanceCoarsest;
		}
		for (uint i = 0; i < maxBaseBuild.MaterialInfo.size(); ++i)
			lmRecv.MaterialNames.push_back(maxBaseBuild.MaterialInfo[i].MaterialName);
		lmRecv.AnimatedMaterials = getScriptAppDataInt(n, NEL3D_APPDATA_EXPORT_ANIMATED_MATERIALS, 0) != 0;
		lmRecv.AutoAnim = getScriptAppDataInt(n, NEL3D_APPDATA_AUTOMATIC_ANIMATION, 0) != 0;
		lmRecv.DistMax = getScriptAppDataFloat(n, NEL3D_APPDATA_LOD_DIST_MAX, 1000.f);
		lmRecv.CoarseOutput = lmc->CurrentCoarse;
	}

	NL3D::CMeshBase *meshBase = nullptr;
	std::vector<sint> materialRemap;
	bool anySkinned = false;
	// a multi-LOD shape: the names of the materials of its base in order (those of the node with the LOD list, then
	// those of each slot), and the materials each LOD node gave
	std::vector<std::string> lodMaterialNames;
	std::vector<std::pair<INode *, SMaxMeshBaseBuild> > lodSlotBases;
	// the node of each slot of a multi-LOD shape, in the order of its slots
	std::vector<INode *> lodSlots;

	if (lodCount > 0)
	{
		// Build the CMeshMultiLod: LOD 0 = this node's own mesh, LOD 1..count from the slave
		// nodes named in the LOD_NAME + i appdata (case-insensitive lookup — same discipline as
		// the LOD-slave gate in exportFile that keeps slaves from producing their own .shape).
		NL3D::CMeshMultiLod::CMeshMultiLodBuild mlBuild;
		mlBuild.StaticLod = !NODEPROPS::nodePropBool(n, NLSCENEPROPS::LodDynamicMesh);
		// (the geometries of the slots built so far go with a build that ends before the shape takes them)
		CLodGeomsGuard lodGeoms(mlBuild);

		// The base of the shape holds the materials of the node with the LOD list, then those of every LOD node that
		// gives a mesh, each after the ones before it, and the faces of a slot name the materials of its own node
		// there: the reference exporter plugin builds the base once per slot (buildMeshGeom calls
		// buildBaseMeshInterface, which appends). A LOD node that has the material of the node with the LOD list
		// adds the same materials a second time.
		uint numMaterials = (uint)buildBaseMesh.Materials.size();
		bool anyOk = false;
		// what the shape keeps of the node with the LOD list, whatever a slot puts into the base after it
		const NLMISC::CVector lod0Scale = buildBaseMesh.DefaultScale;
		const NLMISC::CQuat lod0RotQuat = buildBaseMesh.DefaultRotQuat;
		const NLMISC::CVector lod0Pos = buildBaseMesh.DefaultPos;
		const NL3D::CMeshBase::TCameraCollisionGenerate lod0CollisionMeshGeneration = buildBaseMesh.CollisionMeshGeneration;
		for (uint i = 0; i < maxBaseBuild.MaterialInfo.size(); ++i)
			lodMaterialNames.push_back(maxBaseBuild.MaterialInfo[i].MaterialName);

		// LOD 0 = the parent node itself
		{
			NL3D::CMesh::CMeshBuild buildMesh;
			const bool coarse0 = isCoarseMeshSlot(n);
			const bool skin0 = hasPhysique && !coarse0;
			// the first level in the space of its own node as the plugin makes it, which is not the mesh alone
			const MAXSCENE::SPluginMatrix basis0 = listerBasis(node, tmCache);
			if (evalAndBuildMesh(node, tmCache, buildBaseMesh, maxBaseBuild, buildMesh, stats,
			        skin0, &basis0))
			{
				if (skin0 && !tryApplyPhysique(node, buildMesh, mods, modApps, ssc, stats))
					return nullptr;
				anySkinned |= skin0;
				tryApplyInterface(node, buildMesh, tmCache, skin0, &basis0);
				if (coarse0)
					buildMesh.VertexFlags = coarseMeshVertexFormat();
				NL3D::CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot slot;
				slot.DistMax = getScriptAppDataFloat(n, NEL3D_APPDATA_LOD_DIST_MAX, 1000.f);
				slot.BlendLength = NODEPROPS::nodePropFloat(n, NLSCENEPROPS::LodBlendLength);
				slot.Flags = lodSlotFlags(n)
				    | NLGLTF::lodSlotOpacityFlags(buildBaseMesh.Materials, maxBaseBuild.FirstMaterial, (uint)maxBaseBuild.MaterialInfo.size());
				if (lmCollect)
				{
					NL3D::CLightmapReceiverGeom lmGeom;
					lmGeom.NodeName = name;
					lmGeom.MeshBuild = buildMesh; // pre-build copy
					lmGeom.DistMax = slot.DistMax;
					lmGeom.BlendLength = slot.BlendLength;
					lmGeom.SlotFlags = slot.Flags;
					lmGeom.FirstMaterial = maxBaseBuild.FirstMaterial;
					lmGeom.NumMaterials = (uint32)maxBaseBuild.MaterialInfo.size();
					// (the base holds the flags of this node until the slots of the LOD nodes put theirs into it)
					lmGeom.CastShadows = buildBaseMesh.bCastShadows;
					lmGeom.RcvShadows = buildBaseMesh.bRcvShadows;
					lmGeom.GeomMrm = getScriptAppDataInt(n, NEL3D_APPDATA_LOD_MRM, 0) != 0 && !coarse0;
					if (lmGeom.GeomMrm)
					{
						NL3D::CMRMParameters gp;
						buildMRMParameters(n, gp);
						lmGeom.MrmNLods = gp.NLods; lmGeom.MrmDivisor = gp.Divisor;
						lmGeom.MrmSkinReduction = (uint32)gp.SkinReduction;
						lmGeom.MrmDistanceFinest = gp.DistanceFinest;
						lmGeom.MrmDistanceMiddle = gp.DistanceMiddle;
						lmGeom.MrmDistanceCoarsest = gp.DistanceCoarsest;
					}
			LMSCENE::fillGeomAppData(lmGeom, n, *lmc, name);
					lmRecv.Geoms.push_back(lmGeom);
				}
				slot.MeshGeom = buildMeshGeomFor(node, buildMesh, numMaterials);
				mlBuild.LodMeshes.push_back(slot);
				lodSlots.push_back(&node);
				anyOk = true;
			}
		}

		// LOD 1..count = slave nodes
		for (uint i = 0; i < lodCount && i < 10; ++i)
		{
			std::string slaveName = getScriptAppDataStr(n, NEL3D_APPDATA_LOD_NAME + i, "");
			if (slaveName.empty()) continue;
			std::map<std::string, INode *>::const_iterator it = nodes.NodesByName.find(NLMISC::toLowerAscii(slaveName));
			if (it == nodes.NodesByName.end())
			{
				fprintf(stderr, "WARNING: multilod '%s': slave LOD '%s' not found\n",
				        name.c_str(), slaveName.c_str());
				continue;
			}
			// A name several nodes of the scene have names none of them: the modelling program gives one for such a
			// name by a table of its own that nothing in the file records (asked of it: neither the first nor the last
			// in the order of the file, and another after a load than before). No shape, as a guess of the node would
			// be a shape of another mesh than the reference's.
			{
				std::map<std::string, uint>::const_iterator several = nodes.NodesOfName.find(NLMISC::toLowerAscii(slaveName));
				if (several != nodes.NodesOfName.end() && several->second > 1)
				{
					if (!lmOnly)
						fprintf(stderr, "ERROR: node '%s': its shape is not built: its LOD list names '%s', and %u nodes of the scene have that name "
						                "(the ASSET ERROR of this node says which)\n",
						    name.c_str(), slaveName.c_str(), several->second);
					stats.skip("ambiguous-lod-name");
					return nullptr;
				}
			}
			INode *slave = it->second;
			CNodeImpl *sn = dynamic_cast<CNodeImpl *>(slave);
			// Slave may carry its own Physique (rare); detect BEFORE the mesh build so the
			// vertex export space (world for skinned) is decided up front like the parent's.
			std::vector<CSceneClass *> sMods;
			std::vector<CStorageContainer *> sApps;
			baseObjectOf(*slave, &sMods, &sApps);
			bool slavePhys = PHYSIQUESKIN::hasSkinModifier(sMods);
			if (options.SkinnedRigid)
				slavePhys = false;
			const bool slaveCoarse = isCoarseMeshSlot(sn);
			if (slaveCoarse)
				slavePhys = false;
			// The mesh of the node first: a node that gives none adds nothing to the base (the reference builds the
			// base of a slot once its object has given a mesh)
			SEvalMesh slaveMesh;
			{
				std::vector<std::string> warnings;
				const bool evaluated = evalNodeMesh(*slave, slaveMesh, &warnings);
				stats.EvalWarnings.insert(stats.EvalWarnings.end(), warnings.begin(), warnings.end());
				if (!evaluated)
				{
					stats.skip("mesh-eval");
					continue;
				}
			}
			// A material of the LOD node that is not read (MATBUILD::nodeMaterialBlocksMismatch): no shape, as for
			// a material of the node with the LOD list, which the exporters ask before the build; the default
			// material in its place would be a guess. Only a LOD node that gives a mesh is asked: the reference
			// does not read the materials of another.
			{
				std::string unreadMaterial, mismatch;
				if (MATBUILD::nodeMaterialBlocksMismatch(*slave, unreadMaterial, mismatch))
				{
					if (!lmOnly)
						fprintf(stderr, "ERROR: node '%s': its shape is not built: its LOD '%s': %s\n", name.c_str(), nodeName(*slave).c_str(),
						    MATBUILD::unreadMaterialText(unreadMaterial, mismatch).c_str());
					stats.skip("unread-material");
					return nullptr;
				}
			}
			// The base as the reference builds it for this slot: the materials of the node after those the base
			// holds, and the flags of the node over those of the slot before it (the lighting attenuation of the
			// shape and the names of its morph targets are so those the slots leave). The default transform and the
			// camera collision are put back after the slots. A node that gives no slot leaves the base as it was.
			SMaxMeshBaseBuild slaveBase;
			NL3D::CMeshBase::CMeshBaseBuild slotBaseMesh = buildBaseMesh;
			buildBaseMeshInterface(slotBaseMesh, slaveBase, *slave, tmCache, localTM, exportLighting);
			// The mesh of the slot in the space of the node with the LOD list, which places the shape. Whether that node is
			// skinned is asked of its modifiers, not of how this build makes its mesh: the editor's view, which builds a
			// skinned mesh rigid (SkinnedRigid), places the levels as the export does
			const MAXSCENE::SPluginMatrix slaveBasis = lodNodeBasis(*slave, node, tmCache, skinModifier);
			NL3D::CMesh::CMeshBuild buildMesh;
			buildMeshInterface(slaveMesh, buildMesh, slotBaseMesh, slaveBase, *slave, tmCache, slavePhys, nullptr, &slaveBasis);
			if (slavePhys && !tryApplyPhysique(*slave, buildMesh, sMods, sApps, ssc, stats))
				continue;
			buildBaseMesh = slotBaseMesh;
			numMaterials = (uint)buildBaseMesh.Materials.size();
			for (uint m = 0; m < slaveBase.MaterialInfo.size(); ++m)
				lodMaterialNames.push_back(slaveBase.MaterialInfo[m].MaterialName);
			lodSlotBases.push_back(std::make_pair(slave, slaveBase));
			anySkinned |= slavePhys;
			tryApplyInterface(*slave, buildMesh, tmCache, slavePhys, &slaveBasis);
			if (slaveCoarse)
				buildMesh.VertexFlags = coarseMeshVertexFormat();
			NL3D::CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot slot;
			slot.DistMax = getScriptAppDataFloat(sn, NEL3D_APPDATA_LOD_DIST_MAX, 1000.f);
			slot.BlendLength = NODEPROPS::nodePropFloat(sn, NLSCENEPROPS::LodBlendLength);
			// the render passes of the slot are those of the materials of its own node
			slot.Flags = lodSlotFlags(sn)
			    | NLGLTF::lodSlotOpacityFlags(buildBaseMesh.Materials, slaveBase.FirstMaterial, (uint)slaveBase.MaterialInfo.size());
			if (lmCollect && slavePhys)
			{
				// The lightmapper builds the shape from the geometries of all its slots, and a skinned one is never collected
				// (the rule of a skinned node with the LOD list, above)
				fprintf(stderr, "WARNING: '%s' is lightmapped AND its LOD '%s' is skinned — not collected as a lightmap receiver\n", name.c_str(),
				    nodeName(*slave).c_str());
				lmCollect = false;
				lmRecv.Geoms.clear();
			}
			if (lmCollect)
			{
				NL3D::CLightmapReceiverGeom lmGeom;
				lmGeom.NodeName = nodeName(*slave);
				lmGeom.MeshBuild = buildMesh; // pre-build copy
				lmGeom.DistMax = slot.DistMax;
				lmGeom.BlendLength = slot.BlendLength;
				lmGeom.SlotFlags = slot.Flags;
				lmGeom.FirstMaterial = slaveBase.FirstMaterial;
				lmGeom.NumMaterials = (uint32)slaveBase.MaterialInfo.size();
				// the flags of the LOD node: the export plugin calculated the slot with them
				lmGeom.CastShadows = buildBaseMesh.bCastShadows;
				lmGeom.RcvShadows = buildBaseMesh.bRcvShadows;
				lmGeom.GeomMrm = getScriptAppDataInt(sn, NEL3D_APPDATA_LOD_MRM, 0) != 0 && !slaveCoarse;
				if (lmGeom.GeomMrm)
				{
					NL3D::CMRMParameters gp;
					buildMRMParameters(sn, gp);
					lmGeom.MrmNLods = gp.NLods; lmGeom.MrmDivisor = gp.Divisor;
					lmGeom.MrmSkinReduction = (uint32)gp.SkinReduction;
					lmGeom.MrmDistanceFinest = gp.DistanceFinest;
					lmGeom.MrmDistanceMiddle = gp.DistanceMiddle;
					lmGeom.MrmDistanceCoarsest = gp.DistanceCoarsest;
				}
				LMSCENE::fillGeomAppData(lmGeom, sn, *lmc, lmGeom.NodeName);
				lmRecv.Geoms.push_back(lmGeom);
			}
			slot.MeshGeom = buildMeshGeomFor(*slave, buildMesh, numMaterials);
			mlBuild.LodMeshes.push_back(slot);
			lodSlots.push_back(slave);
			anyOk = true;
		}

		if (!anyOk)
		{
			// No LOD came through — bail rather than serialize an empty multi-lod.
			stats.skip("mesh-eval");
			return nullptr;
		}

		// the default transform and the camera collision of the shape are those of the node with the LOD list
		buildBaseMesh.DefaultScale = lod0Scale;
		buildBaseMesh.DefaultRotQuat = lod0RotQuat;
		buildBaseMesh.DefaultPos = lod0Pos;
		buildBaseMesh.CollisionMeshGeneration = lod0CollisionMeshGeneration;
		mlBuild.BaseMesh = buildBaseMesh;
		if (lmCollect)
		{
			// the receiver's base is the one the shape is built with: with the materials of the slots
			lmRecv.BaseBuild = buildBaseMesh;
			lmRecv.MaterialNames = lodMaterialNames;
		}

		NL3D::CMeshMultiLod *ml = new NL3D::CMeshMultiLod;
		ml->build(mlBuild);
		lodGeoms.taken();
		// No optimizeMaterialUsage on CMeshMultiLod — the base material list is fixed and shared
		// across every LOD's MeshGeom, so we can't drop unreferenced ones without walking every
		// per-LOD index buffer for its actual material use. Fill an identity remap for the
		// animated-material path below.
		materialRemap.resize(buildBaseMesh.Materials.size());
		for (uint i = 0; i < materialRemap.size(); ++i)
			materialRemap[i] = (sint)i;
		meshBase = ml;
	}
	else
	{
		NL3D::CMesh::CMeshBuild buildMesh;
		if (!evalAndBuildMesh(node, tmCache, buildBaseMesh, maxBaseBuild, buildMesh, stats,
		                      hasPhysique))
			return nullptr;
		if (hasPhysique && !tryApplyPhysique(node, buildMesh, mods, modApps, ssc, stats))
			return nullptr;
		anySkinned = hasPhysique;
		// (a node built for a view alone is not welded to its interface: the weld sweeps the scene for every polygon
		// of the interface, which was most of the time of such a node, for normals no exporter writes)
		if (!options.NoMrm)
			tryApplyInterface(node, buildMesh, tmCache, hasPhysique);

		if (lmCollect)
		{
			NL3D::CLightmapReceiverGeom lmGeom;
			lmGeom.NodeName = name;
			lmGeom.MeshBuild = buildMesh; // pre-build copy (CMesh::build mutates VertLink etc.)
			lmGeom.FirstMaterial = maxBaseBuild.FirstMaterial;
			lmGeom.NumMaterials = (uint32)maxBaseBuild.MaterialInfo.size();
			lmGeom.CastShadows = buildBaseMesh.bCastShadows;
			lmGeom.RcvShadows = buildBaseMesh.bRcvShadows;
			LMSCENE::fillGeomAppData(lmGeom, n, *lmc, name);
			lmRecv.Geoms.push_back(lmGeom);
		}

		// LOD_MRM alone selects the MRM branch, matching the reference plugin
		// (export_mesh.cpp:360): a skinned node with LOD_MRM=0 exports as a plain CMesh carrying
		// SkinWeights (that's how ca_spaceship2/ship_tank_karavan ship in the reference). Earlier
		// this branch OR'd `!SkinWeights.empty()` in to force MRM for any skinned mesh, which
		// mislabelled those two files as CMeshMRMSkinned and blew NL3D_MESH_SKIN_MANAGER_MAXVERTICES
		// on their post-MRM VB (both are big ship meshes without LOD_MRM authored).
		const bool wantMrm = getScriptAppDataInt(n, NEL3D_APPDATA_LOD_MRM, 0) != 0 && !options.NoMrm;

		NL3D::CMRMParameters parameters;
		std::vector<NL3D::CMesh::CMeshBuild *> bsList;
		CBlendShapesGuard blendShapes(bsList);
		if (wantMrm)
		{
			buildMRMParameters(n, parameters);
			// Morpher blend-shape targets — a non-empty bsList forces the CMeshMRM branch (the
			// shared build's isCompatible gate), which is how the visage files ship as
			// CMeshMRM-with-SkinWeights instead of CMeshMRMSkinned.
			buildBSList(node, tmCache, mods, buildMesh, hasPhysique, exportLighting, bsList);
		}
		// The shared mesh-path shape build (NLGLTF::buildMeshShape — same call on the glTF
		// import route).
		std::string skipReason;
		meshBase = NLGLTF::buildMeshShape(buildBaseMesh, buildMesh, bsList, wantMrm, parameters,
		                                  materialRemap, &skipReason);
		if (!meshBase)
		{
			// skinned-maxverts: artist-facing message so the authoring gets fixed
			if (skipReason == "skinned-maxverts")
				fprintf(stderr, "SKIP shape '%s': CMeshMRMSkinned post-MRM vertex count "
				                "exceeds NL3D_MESH_SKIN_MANAGER_MAXVERTICES. Author "
				                "LOD_MRM=0 to export as plain CMesh with SkinWeights, or "
				                "split the geometry so each part's post-MRM VB fits in "
				                "the skin-manager buffer.\n",
				        name.c_str());
			stats.skip(skipReason.empty() ? "build" : skipReason);
			return nullptr;
		}
	}

	// Animated materials
	if (getScriptAppDataInt(n, NEL3D_APPDATA_EXPORT_ANIMATED_MATERIALS, 0) != 0)
	{
		if (lodCount > 0)
		{
			// every material of the base, those of the slots too, by the name its node gave it (the reference
			// collects the names of every slot's materials in one list, in the order of the base)
			for (uint i = 0; i < lodMaterialNames.size() && i < materialRemap.size(); i++)
				meshBase->setAnimatedMaterial(i, lodMaterialNames[i]);
		}
		else
		{
			for (uint i = 0; i < maxBaseBuild.NumMaterials; i++)
			{
				std::string matName = maxBaseBuild.MaterialInfo[i].MaterialName;
				sint dstMatId = materialRemap[i];
				if (dstMatId >= 0)
					meshBase->setAnimatedMaterial(dstMatId, matName);
			}
		}
	}

	// Auto anim
	if (getScriptAppDataInt(n, NEL3D_APPDATA_AUTOMATIC_ANIMATION, 0) != 0)
		meshBase->setAutoAnim(true);

	// Dist max: only for a plain mesh (and water, set in its builder), matching the reference
	// exporter's buildShape, which sets it at its end when `!multiLodObject && buildLods` and returns
	// early before that for flare/remanence/wavemaker/particle-system builds. A multi-lod shape keeps
	// the dist max its build takes from the last lod. See the corresponding comment in exportFile.
	if (lodCount == 0)
		meshBase->setDistMax(getScriptAppDataFloat(n, NEL3D_APPDATA_LOD_DIST_MAX, 1000.f));

	if (lmCollect && !lmRecv.Geoms.empty())
		lmc->Scene.Receivers.push_back(lmRecv);

	if (info)
	{
		info->Class = classOfShape(meshBase);
		info->Skinned = anySkinned;
		info->LodSlots = lodSlots;
		fillMeshMaterials(node, buildBaseMesh, maxBaseBuild, materialRemap, info->Materials);
		// the materials the LOD nodes gave a multi-LOD shape follow, each with the node it is of
		for (size_t s = 0; s < lodSlotBases.size(); ++s)
		{
			std::vector<SBuiltMaterial> slotMaterials;
			fillMeshMaterials(*lodSlotBases[s].first, buildBaseMesh, lodSlotBases[s].second, materialRemap, slotMaterials);
			for (size_t m = 0; m < slotMaterials.size(); ++m)
			{
				slotMaterials[m].LodNode = lodSlotBases[s].first;
				info->Materials.push_back(slotMaterials[m]);
			}
		}
	}

	return meshBase;
}

NL3D::IShape *buildNodeShape(INode &node, SNodeTMCache &tmCache, const SSceneNodes &nodes,
    const SBuildOptions &options, SBuildStats &stats, CSceneClassContainer *ssc,
    LMSCENE::SCollector *lmc, bool lmOnly, SNodeShapeInfo *info)
{
	try
	{
		return buildNodeShapeAtTime(node, tmCache, nodes, options, stats, ssc, lmc, lmOnly, info);
	}
	catch (EValueAtTime &e)
	{
		// A value the shape is made of that the file does not give at its time: no shape, rather than one made of a
		// value of another time. The error goes with the warnings of the build as "time:<error>", where the words of the
		// skipped node name the node: it names another node only (the transform of a parent, a target)
		EValueAtTime own = e;
		if (own.Node == nodeName(node)) own.Node.clear();
		stats.skip("value-at-time");
		stats.EvalWarnings.push_back(std::string("time:") + own.text());
		return nullptr;
	}
}

// ---------------------------------------------------------------------------------------------
// Node selection

void collectSceneNodes(CSceneClassContainer *ssc, SSceneNodes &out)
{
	out.AllNodes.clear();
	out.NodesByName.clear();
	out.NodesOfName.clear();
	out.LodSlaveNames.clear();
	for (CStorageContainer::TStorageObjectConstIt it = ssc->chunks().begin(); it != ssc->chunks().end(); ++it)
	{
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(it->second);
		if (!node) continue;
		out.AllNodes.push_back(node);
		out.NodesByName[NLMISC::toLowerAscii(nodeName(*node))] = node;
		++out.NodesOfName[NLMISC::toLowerAscii(nodeName(*node))];
	}
	for (uint i = 0; i < out.AllNodes.size(); ++i)
	{
		CNodeImpl *n = dynamic_cast<CNodeImpl *>(out.AllNodes[i]);
		uint count = (uint)getScriptAppDataInt(n, NEL3D_APPDATA_LOD_NAME_COUNT, 0);
		for (uint l = 0; l < count && l < 10; ++l)
		{
			std::string nm = getScriptAppDataStr(n, NEL3D_APPDATA_LOD_NAME + l, "");
			if (nm.empty())
				continue;
			out.LodSlaveNames.insert(NLMISC::toLowerAscii(nm));
		}
	}
}

bool shapeProcessExportsNode(INode &node, const SSceneNodes &nodes)
{
	CSceneClass *base = baseObjectOf(node, nullptr, nullptr);
	if (!isGeometryOrShape(base))
		return false;
	// The shared standalone-node selection gate (scene_lib) — Bip parts, special classes,
	// accelerators, DONOTEXPORT/COLLISION flags.
	if (!shapeProcessSelectsNode(node, base->classDesc()->classId()))
		return false;
	// LOD slave?
	if (nodes.LodSlaveNames.count(NLMISC::toLowerAscii(nodeName(node))))
		return false;
	return true;
}

std::string mrmProblemOf(INode &node, const SSceneNodes &nodes, bool noMrm)
{
	CNodeImpl *n = dynamic_cast<CNodeImpl *>(&node);
	const uint lodCount = (uint)getScriptAppDataInt(n, NEL3D_APPDATA_LOD_NAME_COUNT, 0);
	std::vector<CNodeImpl *> mrmNodes;
	if (getScriptAppDataInt(n, NEL3D_APPDATA_LOD_MRM, 0) != 0 && (lodCount > 0 ? !isCoarseMeshSlot(n) : !noMrm))
		mrmNodes.push_back(n);
	for (uint i = 0; i < lodCount && i < 10; ++i)
	{
		std::map<std::string, INode *>::const_iterator it = nodes.NodesByName.find(NLMISC::toLowerAscii(getScriptAppDataStr(n, NEL3D_APPDATA_LOD_NAME + i, "")));
		CNodeImpl *sn = it != nodes.NodesByName.end() ? dynamic_cast<CNodeImpl *>(it->second) : NULL;
		if (sn && getScriptAppDataInt(sn, NEL3D_APPDATA_LOD_MRM, 0) != 0 && !isCoarseMeshSlot(sn))
			mrmNodes.push_back(sn);
	}
	for (size_t i = 0; i < mrmNodes.size(); ++i)
	{
		NL3D::CMRMParameters parameters;
		buildMRMParameters(mrmNodes[i], parameters);
		const std::string problem = NLGLTF::mrmParametersProblem(parameters);
		if (!problem.empty())
			return mrmNodes[i] == n ? problem : "its LOD '" + nodeName(*mrmNodes[i]) + "': " + problem;
	}
	return std::string();
}

void shapeFilesOfSeveralNodes(const SSceneNodes &nodes, std::vector<SShapeFileWriters> &out)
{
	out.clear();
	// (a file and its folder: the shapes with a coarse mesh go to a folder of their own)
	std::map<std::pair<bool, std::string>, size_t> at;
	std::vector<SShapeFileWriters> files;
	for (size_t i = 0; i < nodes.AllNodes.size(); ++i)
	{
		INode &node = *nodes.AllNodes[i];
		if (!shapeProcessExportsNode(node, nodes))
			continue;
		const std::string name = nodeName(node);
		const std::pair<bool, std::string> key(nodeHasCoarseLod(node, nodes), NLMISC::toLowerAscii(name) + TOOLCONTRACTS::ShapeExtension);
		std::map<std::pair<bool, std::string>, size_t>::const_iterator it = at.find(key);
		if (it == at.end())
		{
			at[key] = files.size();
			files.push_back(SShapeFileWriters());
			files.back().File = key.second;
			files.back().Coarse = key.first;
			it = at.find(key);
		}
		files[it->second].Nodes.push_back(name);
	}
	for (size_t i = 0; i < files.size(); ++i)
		if (files[i].Nodes.size() > 1)
			out.push_back(files[i]);
}

// Geometry classes the shape build has no builder for (built only by other processes).
static bool hasNoShapeBuilder(const NLMISC::CClassId &cid)
{
	return cid == CLASSID_RPO
	    || cid.a() == CLASSID_PARTA_NEL_PS
	    || cid == PMAX_EXPORT_IDS::CLASSID_PACS_BOX
	    || cid == PMAX_EXPORT_IDS::CLASSID_PACS_CYL
	    || cid == CLASSID_TARGET;
}

namespace {

// The caller's material parameters and value check for the time of one build
struct CMaterialParamsScope
{
	const IMaterialParamsSource *Previous;
	bool PreviousCheck;

	CMaterialParamsScope(const IMaterialParamsSource *source, bool checkValues)
	    : Previous(materialParamsSource())
	    , PreviousCheck(materialValueCheck())
	{
		setMaterialParamsSource(source);
		setMaterialValueCheck(checkValues);
	}
	~CMaterialParamsScope()
	{
		setMaterialParamsSource(Previous);
		setMaterialValueCheck(PreviousCheck);
	}
};

} // namespace

void buildSceneShapes(PMAXLOAD::SLoadedMax &scene, const SSceneBuildOptions &options, SSceneShapes &out)
{
	out.Shapes.clear();
	out.Skipped.clear();
	if (!scene.Scene)
		return;
	CMaterialParamsScope paramsScope(options.MaterialParams, options.CheckMaterialValues);
	// the NeL Materials checked against the definition the scene's file stores, when it was loaded with it
	MATBUILD::CMaterialConfigScope configScope(scene.Config);
	CSceneClassContainer *ssc = scene.Scene->container();
	SSceneNodes nodes;
	collectSceneNodes(ssc, nodes);
	SNodeTMCache tmCache;
	tmCache.SceneRoot = nullptr;

	std::set<INode *> only(options.OnlyNodes.begin(), options.OnlyNodes.end());
	for (uint i = 0; i < nodes.AllNodes.size(); ++i)
	{
		INode &node = *nodes.AllNodes[i];
		if (!only.empty() && !only.count(&node))
			continue;
		// a node whose XRef object's source is not found: its object is not known (XREFRESOLVE::unresolvedXRefOf says
		// why), and the shape exporter fails on it
		std::string xrefError;
		if (XREFRESOLVE::unresolvedXRefOf(node, xrefError))
		{
			SSkippedNode skipped;
			skipped.NodeName = nodeName(node);
			skipped.Node = &node;
			skipped.Reason = "xref-source";
			out.Skipped.push_back(skipped);
			continue;
		}
		CSceneClass *base = baseObjectOf(node, nullptr, nullptr);
		if (!isGeometryOrShape(base))
			continue;
		bool exported = shapeProcessExportsNode(node, nodes);
		if (!exported)
		{
			if (!options.AllGeometryNodes)
				continue;
			if (hasNoShapeBuilder(base->classDesc()->classId()))
			{
				SSkippedNode skipped;
				skipped.NodeName = nodeName(node);
				skipped.Node = &node;
				skipped.Reason = "no-shape-builder";
				out.Skipped.push_back(skipped);
				continue;
			}
		}

		SBuildStats stats;
		SNodeShapeInfo info;
		SBuildOptions nodeOptions = options;
		if (!exported && options.UnexportedWithoutMrm)
			nodeOptions.NoMrm = true;
		NL3D::IShape *shape = buildNodeShape(node, tmCache, nodes, nodeOptions, stats, ssc, nullptr, false, &info);
		if (!shape)
		{
			SSkippedNode skipped;
			skipped.NodeName = nodeName(node);
			skipped.Node = &node;
			skipped.Reason = stats.LastSkipReason.empty() ? std::string("no-shape") : stats.LastSkipReason;
			skipped.EvalWarnings = stats.EvalWarnings;
			out.Skipped.push_back(skipped);
			continue;
		}

		out.Shapes.push_back(SBuiltShape());
		SBuiltShape &built = out.Shapes.back();
		built.NodeName = nodeName(node);
		built.Node = &node;
		built.Shape = shape;
		built.Class = info.Class;
		MAXSCENE::convertMatrix(built.WorldMatrix, getNodeTM(&node, tmCache));
		built.Skinned = info.Skinned;
		built.ExportedByShapeProcess = exported;
		built.HasDefaultAnimation = SHAPEANIM::isAnimToBeExported(node);
		built.Materials.swap(info.Materials);
		built.LodSlots.swap(info.LodSlots);
		built.EvalWarnings.swap(stats.EvalWarnings);
	}
}

uint buildNodeAnimation(INode &node, NL3D::CAnimation &animation)
{
	return SHAPEANIM::buildNodeAnim(node, animation);
}

// ---------------------------------------------------------------------------------------------
// The lightmap scene (moved from the exporter's per-file flow, unchanged in what it collects)

bool nodeHasCoarseLod(INode &node, const SSceneNodes &nodes)
{
	CNodeImpl *n = dynamic_cast<CNodeImpl *>(&node);
	bool haveCoarse = false;
	uint count = (uint)getScriptAppDataInt(n, NEL3D_APPDATA_LOD_NAME_COUNT, 0);
	for (uint l = 0; l < count && l < 10; ++l)
	{
		std::string nm = getScriptAppDataStr(n, NEL3D_APPDATA_LOD_NAME + l, "");
		if (nm.empty()) continue;
		std::map<std::string, INode *>::const_iterator lodIt = nodes.NodesByName.find(NLMISC::toLowerAscii(nm));
		if (lodIt == nodes.NodesByName.end()) continue;
		CNodeImpl *lodNode = dynamic_cast<CNodeImpl *>(lodIt->second);
		if (NODEPROPS::nodePropBool(lodNode, NLSCENEPROPS::LodCoarseMesh))
			haveCoarse = true;
	}
	return haveCoarse;
}

void beginLightmapScene(const SSceneNodes &nodes, LMSCENE::SCollector &collector)
{
	const std::vector<INode *> &allNodes = nodes.AllNodes;
	for (uint i = 0; i < allNodes.size(); ++i)
	{
		CNodeImpl *n = dynamic_cast<CNodeImpl *>(allNodes[i]);
		uint count = (uint)getScriptAppDataInt(n, NEL3D_APPDATA_LOD_NAME_COUNT, 0);
		for (uint l = 0; l < count && l < 10; ++l)
		{
			std::string nm = getScriptAppDataStr(n, NEL3D_APPDATA_LOD_NAME + l, "");
			if (nm.empty())
				continue;
			// LOD relations for the scene-graph exclusion sets, on RESOLVED node names
			// (the appdata value's case may differ from the actual node name)
			std::map<std::string, INode *>::const_iterator sit = nodes.NodesByName.find(NLMISC::toLowerAscii(nm));
			if (sit != nodes.NodesByName.end())
			{
				std::string slaveName = nodeName(*sit->second);
				collector.LodSlaveNames.insert(slaveName);
				collector.LodParents[NLMISC::toLowerAscii(slaveName)].insert(nodeName(*allNodes[i]));
			}
		}
	}
}

// What a light's exclusion list held that excludes nothing in the scene (LMSCENE::convertLightmapLight), once per file.
// The list of the light of an XRef object names nodes of the XRef's file: a NOTE, information only, since the export
// plugin skips the entries that find no node too. An entry of a light of the file that no node of the scene has: a
// WARNING, since the lists of the lightmap projects name nothing but nodes their files hold, so such an entry is more
// likely a node the reader does not collect than a node deleted from the file.
static void sayLightExclusionNotes(const std::string &light, const LMSCENE::SLightExclusionNotes &notes)
{
	const std::string source = MATBUILD::messageSource();
	const std::string inSource = source.empty() ? std::string() : " in " + source;
	if (notes.FromXRef && !notes.XRefNames.empty())
	{
		std::string names;
		for (size_t i = 0; i < notes.XRefNames.size(); ++i)
			names += (i ? ", " : "") + notes.XRefNames[i];
		const std::string line = NLMISC::toString(
		    "NOTE: light '%s'%s is the light '%s' of %s (an XRef object): its exclusion list holds the handles of nodes of that "
		    "file (%s), not of nodes of this scene, so it excludes nothing here (the export plugin skips an entry that finds no node)",
		    light.c_str(), inSource.c_str(), notes.XRefObject.c_str(), notes.XRefFile.c_str(), names.c_str());
		if (MATBUILD::firstSaid(line))
			fprintf(stderr, "%s\n", line.c_str());
	}
	if (!notes.Unresolved.empty())
	{
		std::string handles;
		for (size_t i = 0; i < notes.Unresolved.size(); ++i)
			handles += NLMISC::toString(i ? ", %u" : "%u", notes.Unresolved[i]);
		const std::string line = NLMISC::toString(
		    "WARNING: light '%s'%s: its exclusion list names the node handles %s, which no node of the scene has: they exclude "
		    "nothing. A list names the nodes of its file by their handles; a node the reader does not collect would be one",
		    light.c_str(), inSource.c_str(), handles.c_str());
		if (MATBUILD::firstSaid(line))
			fprintf(stderr, "%s\n", line.c_str());
	}
}

void finishLightmapScene(CSceneClassContainer *ssc, const SSceneNodes &nodes, SNodeTMCache &tmCache,
    bool exportLighting, const std::string &projectName, LMSCENE::SCollector &collector,
    const NLMISC::CAtomicInt *cancel, ILightmapSceneProgress *progress, uint stepBase, uint stepTotal)
{
	const std::vector<INode *> &allNodes = nodes.AllNodes;

	// Persistent node handles (chunk 0x0a32) — light exclusion lists reference nodes
	// by handle.
	std::map<uint32, std::string> nodeByHandle;
	for (uint i = 0; i < allNodes.size(); ++i)
	{
		CNodeImpl *n = dynamic_cast<CNodeImpl *>(allNodes[i]);
		uint32 h;
		if (n && LMSCENE::nodeHandle(n, h))
			nodeByHandle[h] = nodeName(*allNodes[i]);
	}

	// Lights (all scene lights checked for lightmap export, hidden included). The
	// reference enumerates them by NODE-TREE pre-order recursion (getLightNodeList),
	// not storage order — the enumeration order decides the light order inside each
	// lightmap layer and the layer creation order (the §10w tree-vs-storage lesson).
	{
		std::map<INode *, std::vector<INode *> > kids;
		for (uint i = 0; i < allNodes.size(); ++i)
		{
			CNodeImpl *n = dynamic_cast<CNodeImpl *>(allNodes[i]);
			if (n) kids[n->parent()].push_back(n);
		}
		std::vector<INode *> stack;
		INode *sceneRoot = ssc->scene()->rootNode();
		INode *seeds[2] = { sceneRoot, nullptr };
		for (int s = 0; s < 2; ++s)
		{
			if (s == 1 && seeds[0] == seeds[1]) continue;
			std::map<INode *, std::vector<INode *> >::iterator it = kids.find(seeds[s]);
			if (it == kids.end()) continue;
			for (std::vector<INode *>::const_reverse_iterator ki = it->second.rbegin(); ki != it->second.rend(); ++ki)
				stack.push_back(*ki);
		}
		while (!stack.empty())
		{
			INode *node = stack.back();
			stack.pop_back();
			NL3D::CLightmapLight light;
			LMSCENE::SLightExclusionNotes notes;
			if (LMSCENE::convertLightmapLight(light, *node, tmCache, nodeByHandle, &notes))
			{
				collector.Scene.Lights.push_back(light);
				sayLightExclusionNotes(light.Name, notes);
			}
			std::map<INode *, std::vector<INode *> >::iterator it = kids.find(node);
			if (it != kids.end())
				for (std::vector<INode *>::const_reverse_iterator ki = it->second.rbegin(); ki != it->second.rend(); ++ki)
					stack.push_back(*ki);
		}
	}

	// Occluders
	SBuildStats occStats; // throwaway (occluder eval failures don't count as skips)
	for (uint i = 0; i < allNodes.size(); ++i)
	{
		if (cancel && cancel->load())
			break;
		if (progress)
			progress->steps(stepBase + i, stepTotal);
		INode &node = *allNodes[i];
		CNodeImpl *n = dynamic_cast<CNodeImpl *>(&node);
		if (!n) continue;
		// Root-level only (the export script's `node.parent == undefined` selection)
		if (dynamic_cast<CNodeImpl *>(n->parent())) continue;
		std::string name = nodeName(node);
		CSceneClass *base = baseObjectOf(node, nullptr, nullptr);
		if (!base || base->classDesc()->superClassId() != SCLASS_GEOMOBJECT) continue;
		NLMISC::CClassId cid = base->classDesc()->classId();
		if (cid == CLASSID_RPO) continue; // zones never occlude (RPO::isZone in addNode)
		if (cid.a() == CLASSID_PARTA_NEL_PS) continue;
		if (cid == PMAX_EXPORT_IDS::CLASSID_PACS_BOX || cid == PMAX_EXPORT_IDS::CLASSID_PACS_CYL) continue;
		// Accelerators don't occlude ((accel & 3) == 0 filter in addNode)
		{
			int accel = getScriptAppDataInt(n, NEL3D_APPDATA_ACCEL, 32);
			if ((accel & 3) != 0) continue;
		}
		// Collision meshes don't occlude: addNode asks CExportNel::isMesh, which by default answers no for a node whose
		// collision flag is checked
		if (getScriptAppDataInt(n, NEL3D_APPDATA_COLLISION, 0) == 1) continue;
		if (collector.OccluderNames.count(name)) continue;

		NL3D::CLightmapSceneMesh occ;
		occ.NodeName = name;
		SMaxMeshBaseBuild occMaxBase;
		Matrix3M occLocalTM = getLocalMatrix(node, tmCache);
		buildBaseMeshInterface(occ.BaseBuild, occMaxBase, node, tmCache, occLocalTM, exportLighting);
		// The cast-shadow node flag gates the world (addNode's bCastShadows check)
		if (!occ.BaseBuild.bCastShadows) continue;
		// Occluders evaluate as plain meshes (the reference's createMeshBuild ignores
		// skinning for the raytrace world)
		if (!evalAndBuildMesh(node, tmCache, occ.BaseBuild, occMaxBase, occ.MeshBuild, occStats, false))
			continue;
		collector.OccluderNames.insert(name);
		collector.Scene.Occluders.push_back(occ);
	}

	// Project name = the source scene's file stem (prefixes the lightmap texture names)
	collector.Scene.ProjectName = projectName;
}

bool collectLightmapScene(PMAXLOAD::SLoadedMax &scene, const std::string &projectName,
    const SLightmapSceneOptions &options, NL3D::CLightmapScene &out)
{
	out = NL3D::CLightmapScene();
	if (!scene.Scene)
		return false;
	CMaterialParamsScope paramsScope(options.MaterialParams, options.CheckMaterialValues);
	// the NeL Materials checked against the definition the scene's file stores, when it was loaded with it
	MATBUILD::CMaterialConfigScope configScope(scene.Config);
	CSceneClassContainer *ssc = scene.Scene->container();
	SNodeTMCache tmCache;
	tmCache.SceneRoot = nullptr;
	SSceneNodes nodes;
	collectSceneNodes(ssc, nodes);

	// The exporter's per-file flow in its lightmap-scene-only mode (receivers take the full
	// build, the other nodes are skipped)
	LMSCENE::SCollector collector;
	beginLightmapScene(nodes, collector);
	SBuildOptions buildOptions;
	buildOptions.ExportLighting = options.ExportLighting;
	SBuildStats stats;
	const uint steps = (uint)nodes.AllNodes.size() * 2;
	for (uint i = 0; i < nodes.AllNodes.size(); ++i)
	{
		if (options.Cancel && options.Cancel->load())
			return false;
		if (options.Progress)
			options.Progress->steps(i, steps);
		INode &node = *nodes.AllNodes[i];
		if (!shapeProcessExportsNode(node, nodes))
			continue;
		collector.CurrentCoarse = nodeHasCoarseLod(node, nodes);
		NL3D::IShape *shape = buildNodeShape(node, tmCache, nodes, buildOptions, stats, ssc, &collector, true, nullptr);
		delete shape;
	}
	if (collector.Scene.Receivers.empty())
		return false;
	finishLightmapScene(ssc, nodes, tmCache, options.ExportLighting, projectName, collector, options.Cancel, options.Progress,
	    (uint)nodes.AllNodes.size(), steps);
	if (options.Cancel && options.Cancel->load())
		return false;
	if (options.Progress)
		options.Progress->steps(steps, steps);

	std::swap(out.ProjectName, collector.Scene.ProjectName);
	out.Lights.swap(collector.Scene.Lights);
	out.Occluders.swap(collector.Scene.Occluders);
	out.Receivers.swap(collector.Scene.Receivers);
	return true;
}

void listSceneLights(PMAXLOAD::SLoadedMax &scene, std::vector<SSceneLight> &out)
{
	out.clear();
	if (!scene.Scene)
		return;
	CSceneClassContainer *ssc = scene.Scene->container();
	SNodeTMCache tmCache;
	tmCache.SceneRoot = nullptr;
	SSceneNodes nodes;
	collectSceneNodes(ssc, nodes);

	std::map<uint32, std::string> nodeByHandle;
	std::map<INode *, std::vector<INode *> > kids;
	for (uint i = 0; i < nodes.AllNodes.size(); ++i)
	{
		CNodeImpl *n = dynamic_cast<CNodeImpl *>(nodes.AllNodes[i]);
		if (!n)
			continue;
		uint32 h;
		if (LMSCENE::nodeHandle(n, h))
			nodeByHandle[h] = nodeName(*n);
		kids[n->parent()].push_back(n);
	}

	// Node-tree pre-order, as finishLightmapScene
	std::vector<INode *> stack;
	INode *sceneRoot = ssc->scene()->rootNode();
	INode *seeds[2] = { sceneRoot, nullptr };
	for (int s = 0; s < 2; ++s)
	{
		if (s == 1 && seeds[0] == seeds[1]) continue;
		std::map<INode *, std::vector<INode *> >::iterator it = kids.find(seeds[s]);
		if (it == kids.end()) continue;
		for (std::vector<INode *>::const_reverse_iterator ki = it->second.rbegin(); ki != it->second.rend(); ++ki)
			stack.push_back(*ki);
	}
	while (!stack.empty())
	{
		INode *node = stack.back();
		stack.pop_back();
		CSceneClass *obj = baseObjectOf(*node, nullptr, nullptr);
		if (obj && obj->classDesc()->superClassId() == SCLASS_LIGHT)
		{
			SSceneLight light;
			light.Node = node;
			light.Name = nodeName(*node);
			light.Lightmap = LMSCENE::convertLightmapLight(light.LightmapLight, *node, tmCache, nodeByHandle);
			light.Realtime = LMSCENE::convertRealtimeLight(light.RealtimeLight, *node, obj, tmCache, light.Sun);
			out.push_back(light);
		}
		std::map<INode *, std::vector<INode *> >::iterator it = kids.find(node);
		if (it != kids.end())
			for (std::vector<INode *>::const_reverse_iterator ki = it->second.rbegin(); ki != it->second.rend(); ++ki)
				stack.push_back(*ki);
	}
}

// ---------------------------------------------------------------------------------------------
// Process-wide state

void setDatabaseRoot(const std::string &graphicsRoot)
{
	DBPATH::reset();
	DBPATH::setDefaultRoot(graphicsRoot);
	resetSceneCaches();
}

void resetSceneCaches()
{
	PMAXLOAD::clearCache();
	IFACEBUILD::clearInterfaceCache();
	PMAX_RIG::clearRigState();
}

uint dropChangedSceneCaches()
{
	uint dropped = PMAXLOAD::dropChangedCachedFiles();
	if (dropped)
		IFACEBUILD::clearInterfaceCache();
	return dropped;
}

uint dropCachedScene(const std::string &path)
{
	uint dropped = PMAXLOAD::dropCachedFile(path);
	if (dropped)
		IFACEBUILD::clearInterfaceCache();
	return dropped;
}

} /* namespace MAXSHAPE */

/* end of file */
