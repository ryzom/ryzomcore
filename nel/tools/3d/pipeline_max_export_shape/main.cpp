/**
 * \file main.cpp
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5
 * \author Claude Opus 4.8
 * \author Grok 4.5
 */
// Shape export: .max -> .shape, replicating the NelExportShapeEx path of the 3ds Max plugin
// (build_gamedata processes/shape) without 3ds Max.
//
// The shape maxscript (processes/shape/maxscript/shape_export.ms) iterates the geometry and
// shapes categories of every node, skips Bip*-rooted nodes, RklPatch/nel_ps/nel_pacs objects,
// accelerators, DONOTEXPORT/COLLISION-flagged nodes and LOD slave meshes, then calls
// NelExportShapeEx per node — CNelExport::exportMesh -> CExportNel::buildShape
// (plugin_max/nel_mesh_lib/export_mesh.cpp) -> CShapeStream::serial. Output file name is the
// lowercased node name; nodes whose LOD set carries a coarse mesh go to the with-coarse-mesh
// directory, everything else to the without-coarse-mesh directory.
//
// Milestone 1 scope (see pipeline_max_design.md §10i): plain CMesh and CMeshMRM from Editable
// Mesh objects (+ Edit Mesh / XForm modifiers), NeL materials v14, no lightmap computation
// (lightmapped materials export with their base state), no skinning, no multi-lod, no
// flare/remanence/water/wavemaker. Every skipped feature reports a SKIP/WARNING line the
// corpus harness buckets.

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
#include <nel/misc/app_context.h>
#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/mem_stream.h>
#include <nel/misc/path.h>

#include <nel/3d/vertex_buffer.h>
#include <nel/3d/index_buffer.h>
#include <nel/3d/mesh.h>
#include <nel/3d/mesh_mrm.h>
#include <nel/3d/mesh_mrm_skinned.h>
#include <nel/3d/mesh_multi_lod.h>
#include <nel/3d/mesh_geom.h>
#include <nel/3d/register_3d.h>
#include <nel/3d/shape.h>
#include <nel/3d/animation.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/texture_multi_file.h>
#include <nel/3d/texture_blend.h>
#include <nel/3d/water_shape.h>
#include <nel/3d/seg_remanence_shape.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

#ifdef NL_OS_WINDOWS
#include <process.h>
#define PMB_GETPID _getpid
#else
#include <unistd.h>
#define PMB_GETPID getpid
#endif

#include "scene_lib.h"
#include "../pipeline_max_export_common/db_path.h"
#include "mesh_eval.h"
#include "material_build.h"
#include "mesh_build.h"
#include "anim_build.h"
#include "water_build.h"
#include "flare_build.h"
#include "remanence_build.h"
#include "../pipeline_max_export_common/physique_skin.h"
#include "../pipeline_max_export_common/export_ids.h"
#include "interface_build.h"
#include "max_shape_build.h"
#include "lm_scene_build.h"
#include "../nel_gltf/shape_export_bytes.h"
#include "../pipeline_max_export_common/node_props.h"
#include "../nel_gltf/mesh_shape_build.h"

#include "../pipeline_max/builtin/scene_impl.h"
#include "../pipeline_max/builtin/i_node.h"
#include "../pipeline_max/builtin/node_impl.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;
using namespace MAXMATH;
using namespace SCENELIB;
using namespace MESHEVAL;
using namespace MATBUILD;
using namespace MESHBUILD;

// NeL export AppData sub-ids + special-object class ids: pipeline_max_export_common/export_ids.h
using PMAX_EXPORT_IDS::CLASSID_PACS_BOX;
using PMAX_EXPORT_IDS::CLASSID_PACS_CYL;

static bool g_verbose = false;

// ---------------------------------------------------------------------------------------------

// Anonymous namespace: the glTF writer (PMB_SHAPE_NO_MAIN) compiles this file into a binary
// whose own main.cpp defines a DIFFERENT file-scope SExportStats — internal linkage keeps the
// two types (and their implicitly-inline members) from ODR-colliding across the TUs.
namespace {

struct SExportStats
{
	uint Exported;
	uint AnimExported;
	MAXSHAPE::SBuildStats Build; // skipped nodes per reason
	SExportStats()
	    : Exported(0)
	    , AnimExported(0)
	{
	}
};

} // anonymous namespace

// The per-node build (buildNodeShape: specials, multi-lod, single mesh, skinning, interface weld,
// animated materials) lives in max_shape_build, shared with tools that build the shapes in memory.
// The node classification helpers (isGeometryOrShape / rootOf / startsWithBip) live in scene_lib.

// ---------------------------------------------------------------------------------------------
// Per-file export

// What the build of a node left out, by the reason it counted (MAXSHAPE::SBuildStats::skip), for the error line of a node
// whose shape is not built; the warnings are what the mesh evaluation of the node said it does not read
static std::string notBuiltText(const std::string &reason, const std::vector<std::string> &warnings)
{
	std::string text;
	if (reason == "mesh-eval")
		text = "its object is not read as a mesh";
	else if (reason == "skinned-physique")
		text = "its skinning is not read";
	else if (reason == "skinned-maxverts")
		text = "its skinned MRM mesh has more vertices than the buffer of the skin manager holds";
	else if (reason == "wavemaker")
		text = "it is a wave maker, which the export does not build";
	else if (reason == "remanence" || reason == "flare" || reason == "water")
		text = "its " + reason + " is not built";
	else if (!reason.empty())
		text = "its mesh is not built (" + reason + ")";
	else
		text = "its build gave none";
	if (!warnings.empty())
	{
		text += " (";
		for (size_t i = 0; i < warnings.size(); ++i)
			text += (i ? ", " : "") + warnings[i];
		text += ")";
	}
	return text;
}

static int exportFile(const std::string &maxPath, const std::string &outDir, const std::string &outDirCoarse,
                      const std::string &animDir, const std::string &lmSceneDir,
                      bool exportLighting, SExportStats &stats,
                      std::vector<uint8> *lmSceneBytesOut = nullptr,
                      SLoadedMax *preloaded = nullptr)
{
	// preloaded = the caller's already-parsed scene (the glTF writer parses each .max once and
	// feeds every process flow the same instance); standalone runs load their own.
	SLoadedMax lmLocal;
	if (!preloaded && !loadMaxFile(maxPath, lmLocal, true))
		return 1;
	SLoadedMax &lm = preloaded ? *preloaded : lmLocal;
	// The warnings about its materials name the file
	MATBUILD::setMessageSource(maxPath);
	// The NeL Materials are checked against the definition the file stores (its Config stream)
	MATBUILD::CMaterialConfigScope configScope(lm.Config);

	CSceneClassContainer *ssc = lm.Scene->container();
	SNodeTMCache tmCache;
	tmCache.SceneRoot = nullptr;

	// lmSceneBytesOut = lightmap-scene-only mode (nel_lmscene blob): collect the scene graph
	// exactly like --lm-scene but serialize to memory, skip every file output, and skip the
	// build of nodes that can't be receivers.
	const bool lmOnly = lmSceneBytesOut != nullptr;
	LMSCENE::SCollector lmCollector;
	LMSCENE::SCollector *lmc = (lmSceneDir.empty() && !lmOnly) ? nullptr : &lmCollector;

	// Collect the nodes, the LOD slave set (case-insensitive) and coarse-mesh info
	MAXSHAPE::SSceneNodes nodes;
	MAXSHAPE::collectSceneNodes(ssc, nodes);
	const std::vector<INode *> &allNodes = nodes.AllNodes;
	// A property that names a node by a name several nodes have: a mistake in the file, said once for the scene.
	// The shape that follows such a reference is not built (MAXSHAPE::buildNodeShape).
	if (!lmOnly)
	{
		std::vector<CNodeImpl *> impls;
		for (size_t i = 0; i < allNodes.size(); ++i)
			impls.push_back(dynamic_cast<CNodeImpl *>(allNodes[i]));
		std::vector<std::string> mistakes;
		NODEPROPS::ambiguousNodeReferences(impls, mistakes);
		for (size_t i = 0; i < mistakes.size(); ++i)
			fprintf(stderr, "%s\n", mistakes[i].c_str());
	}
	if (lmc)
		MAXSHAPE::beginLightmapScene(nodes, *lmc);

	MAXSHAPE::SBuildOptions buildOptions;
	buildOptions.ExportLighting = exportLighting;
	buildOptions.PrintHarnessTags = true;
	// A file of a node that its name cannot name, of one whose material is not read, or of one whose shape is not built
	// fails the run once every other file is written, as in the other export tools: exit code 1 (an error), the error
	// lines naming each node
	int ret = 0;

	// Per node
	for (uint i = 0; i < allNodes.size(); ++i)
	{
		INode &node = *allNodes[i];
		std::string name = nodeName(node);

		// Geometry or shape, through the shared standalone-node selection gate (scene_lib: Bip
		// parts, special classes, accelerators, DONOTEXPORT/COLLISION flags), not a LOD slave
		if (!MAXSHAPE::shapeProcessExportsNode(node, nodes))
			continue;

		// Coarse mesh in the LOD set?
		bool haveCoarse = MAXSHAPE::nodeHasCoarseLod(node, nodes);

		// The shape file is named after the node: a name that cannot name a file in the output folder is an error of
		// the node (the lightmap scene of the glTF writer names no file)
		const std::string shapeFile = NLMISC::toLowerAscii(name) + ".shape";
		std::string unusable;
		if (!lmOnly && !NLMISC::CFile::isUsableFileName(shapeFile, &unusable))
		{
			fprintf(stderr, "ERROR: node '%s': its name cannot name its shape file (%s): rename the node\n", name.c_str(), unusable.c_str());
			++stats.Build.Skipped;
			++stats.Build.SkipReasons["unusable-name"];
			ret = 1;
			continue;
		}
		// A NeL Material of the node whose stored data does not match the definition the file stores is not read:
		// no shape of the node (the default material in its place would be a guess), and the run fails. The same
		// for a material of a LOD of the node that gives a slot, which the build asks (it knows which give one).
		// The lightmap scene of the glTF writer leaves the node out, and the writer says why.
		std::string unreadMaterial, mismatch;
		if (MATBUILD::nodeMaterialBlocksMismatch(node, unreadMaterial, mismatch))
		{
			if (!lmOnly)
			{
				fprintf(stderr, "ERROR: node '%s': its shape file is not written: %s\n", name.c_str(), MATBUILD::unreadMaterialText(unreadMaterial, mismatch).c_str());
				ret = 1;
			}
			++stats.Build.Skipped;
			++stats.Build.SkipReasons["unread-material"];
			continue;
		}
		std::string outPath = (haveCoarse ? outDirCoarse : outDir) + "/" + shapeFile;

		if (lmc)
			lmc->CurrentCoarse = haveCoarse;

		const uint unreadBefore = stats.Build.SkipReasons["unread-material"] + stats.Build.SkipReasons["ambiguous-lod-name"]
		    + stats.Build.SkipReasons["mrm-numbers"] + stats.Build.SkipReasons["remanence-trail"];
		const uint skippedBefore = stats.Build.Skipped;
		const size_t warningsBefore = stats.Build.EvalWarnings.size();
		NL3D::IShape *shape = MAXSHAPE::buildNodeShape(node, tmCache, nodes, buildOptions, stats.Build, ssc, lmc, lmOnly, nullptr);
		// A node whose shape, or a LOD of its shape, is not built is an error of the run, as above (its other files and
		// those of the other nodes are written): a material of a LOD of the node that is not read, a LOD list that names
		// a name several nodes have, numbers of an MRM the builder does not take and the trail of a remanence longer than
		// its render draws have their error line from the build; for the others (an object not read as a mesh, a skinning
		// not read, a special shape not built) the build says what it left out, and the error line is said here
		if (!lmOnly && (!shape || stats.Build.Skipped != skippedBefore))
		{
			if (stats.Build.SkipReasons["unread-material"] + stats.Build.SkipReasons["ambiguous-lod-name"] + stats.Build.SkipReasons["mrm-numbers"]
			        + stats.Build.SkipReasons["remanence-trail"]
			    == unreadBefore)
			{
				const std::vector<std::string> warnings(stats.Build.EvalWarnings.begin() + warningsBefore, stats.Build.EvalWarnings.end());
				const std::string what = notBuiltText(stats.Build.Skipped != skippedBefore ? stats.Build.LastSkipReason : std::string(), warnings);
				if (shape)
					fprintf(stderr, "ERROR: node '%s': a LOD of its shape is not built: %s; its shape is written without it\n", name.c_str(), what.c_str());
				else
					fprintf(stderr, "ERROR: node '%s': its shape is not built: %s\n", name.c_str(), what.c_str());
			}
			ret = 1;
		}
		if (!shape)
			continue;
		if (lmOnly)
		{
			// Collection happened inside the build; no shape file output in this mode.
			delete shape;
			continue;
		}

		// setDistMax was previously called uniformly here; the reference exporter's
		// CExportNel::buildShape gates it on its tri-object path (`!multiLodObject && buildLods`
		// at its end) and RETURNS EARLY before that for flare/remanence/wavemaker/particle-system
		// builds, so those keep their shape ctor default (CFlareShape default = 1000). Discovered
		// when flare export was off by exactly LOD_DIST_MAX on zo_flare (300 vs ref 1000) even
		// though every other field matched byte-for-byte. Now applied in the plain mesh branch of
		// MAXSHAPE::buildNodeShape and in the water builder.

		// The one shared .shape serializer (nel_gltf/shape_export_bytes.cpp): temp-COFile route
		// for CMeshMRMGeom's seek-back-then-forward save, CMeshBase v10->v9 and CWaterShape
		// v7->v4 version patches — see there for the full rationale on each.
		{
			std::string serr;
			if (NLGLTF::writeShapeExportFile(shape, outPath, &serr))
			{
				++stats.Exported;
				if (g_verbose)
					printf("OK %s\n", outPath.c_str());
			}
			else
			{
				// a file that is not written fails the run once the others are written
				fprintf(stderr, "ERROR: shape serialization failed for %s: %s\n", outPath.c_str(), serr.c_str());
				ret = 1;
			}
		}
		delete shape;
	}

	// Lightmap scene-graph: when receivers were collected, add the lights and the occluder
	// meshes and write <lmSceneDir>/<maxstem>.lmscene (design doc §11-lm). Occluder selection
	// replicates the reference flow: the shape maxscript selects ROOT-level geometry nodes
	// with the cast-shadow node flag, and CRTWorld::addNode then filters non-zone,
	// non-accelerator, shadow-casting meshes (bExcludeNonSelected=true in the batch export).
	// Receivers themselves ride the lightmapper's include path, not this list.
	if (lmc && !lmc->Scene.Receivers.empty())
	{
		// The lights, the occluders and the project name (the source scene's file stem, which
		// prefixes the lightmap texture names): the shared collection, MAXSHAPE::collectLightmapScene
		MAXSHAPE::finishLightmapScene(ssc, nodes, tmCache, exportLighting,
		    NLMISC::CFile::getFilenameWithoutExtension(maxPath), *lmc);

		if (lmSceneBytesOut)
		{
			// Memory output for the nel_lmscene blob. Serialize through a real file exactly like
			// save() so the bytes cannot diverge from the direct --lm-scene write (the shape
			// serializer above takes the same detour for CMemStream's seek limitation).
			std::string tmpPath = NLMISC::CPath::getTemporaryDirectory() + NLMISC::toString("pipeline_max_export_shape.%d.lmscene.tmp", (int)PMB_GETPID());
			// a lightmap scene that is not made fails the run, as a file that is not written
			try
			{
				lmc->Scene.save(tmpPath);
				NLMISC::CIFile ifile;
				if (ifile.open(tmpPath))
				{
					lmSceneBytesOut->resize(ifile.getFileSize());
					if (!lmSceneBytesOut->empty())
						ifile.serialBuffer(&(*lmSceneBytesOut)[0], (uint)lmSceneBytesOut->size());
					ifile.close();
				}
				else
				{
					fprintf(stderr, "ERROR: lmscene serialization failed for %s: %s cannot be read back\n", maxPath.c_str(), tmpPath.c_str());
					ret = 1;
				}
				NLMISC::CFile::deleteFile(tmpPath);
			}
			catch (const NLMISC::Exception &e)
			{
				lmSceneBytesOut->clear();
				NLMISC::CFile::deleteFile(tmpPath);
				fprintf(stderr, "ERROR: lmscene serialization failed for %s: %s\n",
				        maxPath.c_str(), e.what());
				ret = 1;
			}
		}
		else
		{
			std::string scenePath = lmSceneDir + "/"
				+ NLMISC::toLowerAscii(NLMISC::CFile::getFilenameWithoutExtension(maxPath)) + ".lmscene";
			try
			{
				lmc->Scene.save(scenePath);
				printf("LMSCENE %s (%u receivers, %u occluders, %u lights)\n", scenePath.c_str(),
				       (uint)lmc->Scene.Receivers.size(), (uint)lmc->Scene.Occluders.size(),
				       (uint)lmc->Scene.Lights.size());
			}
			catch (const NLMISC::Exception &e)
			{
				fprintf(stderr, "ERROR: cannot write %s: %s\n", scenePath.c_str(), e.what());
				ret = 1;
			}
		}
	}

	// Shape process "Export default animations" (shape_export.ms):
	//   for node in objects do if isAnimToBeExported node then NelExportAnimation #(node)
	// This is a SEPARATE pass over ALL scene objects — not just geometry. Lights with
	// AUTOMATIC_ANIMATION + LM_ANIMATED produce LightmapController tracks (brazero/lanterne);
	// mesh nodes produce transform / material-texmat / morph tracks. Gating only on the
	// geometry branch previously dropped every light-only and transform-only .anim.
	if (!animDir.empty())
	{
		for (uint i = 0; i < allNodes.size(); ++i)
		{
			INode &node = *allNodes[i];
			if (!SHAPEANIM::isAnimToBeExported(node))
				continue;
			std::string name = nodeName(node);
			// the animation file is named after the node as it is: a name that cannot name a file is the node's error
			std::string unusable;
			if (!NLMISC::CFile::isUsableFileName(name + ".anim", &unusable))
			{
				fprintf(stderr, "ERROR: node '%s': its name cannot name its animation file (%s): rename the node\n", name.c_str(), unusable.c_str());
				ret = 1;
				continue;
			}
			// the material tracks are read from the material's blocks: none of a material that is not read
			std::string unreadMaterial, mismatch;
			if (MATBUILD::nodeMaterialBlocksMismatch(node, unreadMaterial, mismatch))
			{
				fprintf(stderr, "ERROR: node '%s': its animation file is not written: %s\n", name.c_str(), MATBUILD::unreadMaterialText(unreadMaterial, mismatch).c_str());
				ret = 1;
				continue;
			}
			NL3D::CAnimation animation;
			uint nTracks = SHAPEANIM::buildNodeAnim(node, animation);
			// Always write when the node is flagged — empty NEL_ANIM files exist in the
			// reference corpus (Sun.anim, 29 bytes) for nodes with AUTOMATIC_ANIMATION but
			// no exportable keyed controllers.
			(void)nTracks;
			std::string animPath = animDir + "/" + name + ".anim"; // raw node name, like the reference
			// a file that is not written fails the run once the others are written
			try
			{
				NLMISC::COFile f;
				if (!f.open(animPath))
				{
					fprintf(stderr, "ERROR: cannot open %s for writing\n", animPath.c_str());
					ret = 1;
				}
				else
				{
					animation.serial(f);
					if (f.close())
					{
						++stats.AnimExported;
					}
					else
					{
						fprintf(stderr, "ERROR: %s is not written completely\n", animPath.c_str());
						ret = 1;
					}
				}
			}
			catch (const NLMISC::Exception &e)
			{
				fprintf(stderr, "ERROR: anim serialization failed for %s: %s\n", animPath.c_str(), e.what());
				ret = 1;
			}
		}
	}

	return ret;
}

// ---------------------------------------------------------------------------------------------
// Compare mode: byte compare, then a field-level triage over the loaded shapes.

static NL3D::IShape *loadShape(const std::string &path)
{
	try
	{
		NLMISC::CIFile f;
		if (!f.open(path)) return nullptr;
		NL3D::CShapeStream ss;
		ss.serial(f);
		return ss.getShapePointer();
	}
	catch (const NLMISC::Exception &e)
	{
		fprintf(stderr, "load %s: %s\n", path.c_str(), e.what());
		return nullptr;
	}
}

// Dump a loaded skinned shape's bone names + per-vertex SkinWeights (CMeshMRM and CMeshMRMSkinned
// both expose getSkinWeights()/getBonesName()). Used to validate the Physique decode (boneRef =
// ~index into the modifier's reference array; raw weight normalized top-4) field-by-field against
// the reference .shape before committing to the full build path.
static const std::vector<NL3D::CMesh::CSkinWeight> *dumpSkinWeightsOf(NL3D::IShape *shape,
                                                                       std::vector<std::string> &bonesNames)
{
	NL3D::CMeshMRM *mrm = dynamic_cast<NL3D::CMeshMRM *>(shape);
	NL3D::CMeshMRMSkinned *mrms = dynamic_cast<NL3D::CMeshMRMSkinned *>(shape);
	if (mrm)
	{
		const NL3D::CMeshMRMGeom &g = mrm->getMeshGeom();
		bonesNames = g.getBonesName();
		// _SkinWeights lives on the geom; store a copy so the caller holds stable storage.
		static std::vector<NL3D::CMesh::CSkinWeight> sw;
		sw = g.getSkinWeights();
		return &sw;
	}
	if (mrms)
	{
		// CMeshMRMSkinned reconstructs the full SkinWeights array on demand.
		static std::vector<NL3D::CMesh::CSkinWeight> sw;
		const NL3D::CMeshMRMSkinnedGeom &g = mrms->getMeshGeom();
		g.getSkinWeights(sw);
		bonesNames = g.getBonesName();
		return &sw;
	}
	return nullptr;
}

static int dumpSkin(const std::string &path)
{
	NL3D::IShape *shape = loadShape(path);
	if (!shape) { fprintf(stderr, "cannot load %s\n", path.c_str()); return 2; }
	printf("class %s\n", shape->getClassName().c_str());
	std::vector<std::string> bones;
	const std::vector<NL3D::CMesh::CSkinWeight> *sw = dumpSkinWeightsOf(shape, bones);
	if (!sw) { printf("(not a skinned MRM shape)\n"); delete shape; return 0; }
	printf("bones %u\n", (uint)bones.size());
	for (uint i = 0; i < bones.size(); ++i)
		printf("  bone[%u] '%s'\n", i, bones[i].c_str());
	printf("verts %u\n", (uint)sw->size());
	// Positions: both CMeshMRM and CMeshMRMSkinned expose the final VB (the skinned class
	// dequantizes its packed int16 positions), parallel to the SkinWeights array — used for
	// position-matched weight comparison against a reference shape (PMB_SKIN_DUMP_ALL for the
	// full listing; default keeps the original 16-vert preview).
	NL3D::CVertexBuffer vbStore;
	const NL3D::CVertexBuffer *vbp = nullptr;
	if (NL3D::CMeshMRM *mrm = dynamic_cast<NL3D::CMeshMRM *>(shape))
		vbp = &mrm->getMeshGeom().getVertexBuffer();
	else if (NL3D::CMeshMRMSkinned *mrms = dynamic_cast<NL3D::CMeshMRMSkinned *>(shape))
	{
		mrms->getMeshGeom().getVertexBuffer(vbStore);
		vbp = &vbStore;
	}
	uint nShow = getenv("PMB_SKIN_DUMP_ALL") ? (uint)sw->size() : std::min((uint)sw->size(), (uint)16u);
	NL3D::CVertexBufferRead vbr;
	const uint8 *posPtr = nullptr;
	uint stride = 0;
	if (vbp && vbp->getNumVertices() >= sw->size())
	{
		const_cast<NL3D::CVertexBuffer *>(vbp)->lock(vbr);
		posPtr = (const uint8 *)vbr.getVertexCoordPointer();
		stride = vbp->getVertexSize();
	}
	for (uint v = 0; v < nShow; ++v)
	{
		const NL3D::CMesh::CSkinWeight &s = (*sw)[v];
		printf("  v%u:", v);
		if (posPtr)
		{
			float p[3];
			memcpy(p, posPtr + v * stride, 12);
			printf(" pos(%.9g %.9g %.9g)", p[0], p[1], p[2]);
		}
		for (uint i = 0; i < 4; ++i) printf(" [%u]=%.6g", s.MatrixId[i], s.Weights[i]);
		printf("  |");
		for (uint i = 0; i < 4; ++i)
			if (s.Weights[i] != 0.f && s.MatrixId[i] < bones.size())
				printf(" %s=%.6g", bones[s.MatrixId[i]].c_str(), s.Weights[i]);
		printf("\n");
	}
	delete shape;
	return 0;
}

// Print every value of every vertex of a VB, one vertex per line.
static void dumpVertexBuffer(const NL3D::CVertexBuffer &vb)
{
	printf("verts %u format 0x%x size %u\n", vb.getNumVertices(), vb.getVertexFormat(), vb.getVertexSize());
	NL3D::CVertexBufferRead vbr;
	const_cast<NL3D::CVertexBuffer &>(vb).lock(vbr);
	const uint8 *p = (const uint8 *)vbr.getVertexCoordPointer();
	uint stride = vb.getVertexSize();
	for (uint v = 0; v < vb.getNumVertices(); ++v)
	{
		printf("  v%u:", v);
		for (uint value = 0; value < NL3D::CVertexBuffer::NumValue; ++value)
		{
			if (!(vb.getVertexFormat() & (1 << value))) continue;
			uint off = vb.getValueOffEx((NL3D::CVertexBuffer::TValue)value);
			NL3D::CVertexBuffer::TType type = vb.getValueType(value);
			uint nComp = NL3D::CVertexBuffer::NumComponentsType[type];
			bool isFloat = type == NL3D::CVertexBuffer::Float1 || type == NL3D::CVertexBuffer::Float2
				|| type == NL3D::CVertexBuffer::Float3 || type == NL3D::CVertexBuffer::Float4;
			printf(" val%u(", value);
			for (uint c = 0; c < nComp; ++c)
			{
				if (isFloat)
				{
					float f;
					memcpy(&f, p + v * stride + off + c * 4, 4);
					printf("%s%.9g", c ? " " : "", f);
				}
				else
				{
					printf("%s%u", c ? " " : "", (uint)p[v * stride + off + c]);
				}
			}
			printf(")");
		}
		printf("\n");
	}
}

// --dump-mesh: print a CMesh's VB (all values) + per-rdrpass index triples — GT extraction for
// decode work (spline caps, UVW Map projections) against reference shapes. A CMeshMRM prints its
// full-detail VB only.
static int dumpMesh(const std::string &path)
{
	NL3D::IShape *shape = loadShape(path);
	if (!shape) { fprintf(stderr, "cannot load %s\n", path.c_str()); return 2; }
	printf("class %s\n", shape->getClassName().c_str());
	if (NL3D::CMeshMRM *mrm = dynamic_cast<NL3D::CMeshMRM *>(shape))
	{
		dumpVertexBuffer(mrm->getMeshGeom().getVertexBuffer());
		delete shape;
		return 0;
	}
	NL3D::CMesh *m = dynamic_cast<NL3D::CMesh *>(shape);
	if (!m) { printf("(not a CMesh or CMeshMRM)\n"); delete shape; return 0; }
	dumpVertexBuffer(m->getVertexBuffer());
	for (uint mbk = 0; mbk < m->getNbMatrixBlock(); ++mbk)
	{
		for (uint rp = 0; rp < m->getNbRdrPass(mbk); ++rp)
		{
			const NL3D::CIndexBuffer &ib = m->getRdrPassPrimitiveBlock(mbk, rp);
			printf("rdrpass %u material %u tris %u:", rp, m->getRdrPassMaterial(mbk, rp), ib.getNumIndexes() / 3);
			NL3D::CIndexBufferRead ibr;
			const_cast<NL3D::CIndexBuffer &>(ib).lock(ibr);
			if (ib.getFormat() == NL3D::CIndexBuffer::Indices16)
			{
				const uint16 *ix = (const uint16 *)ibr.getPtr();
				for (uint i = 0; i + 2 < ib.getNumIndexes(); i += 3)
					printf(" (%u %u %u)", ix[i], ix[i+1], ix[i+2]);
			}
			else
			{
				const uint32 *ix = (const uint32 *)ibr.getPtr();
				for (uint i = 0; i + 2 < ib.getNumIndexes(); i += 3)
					printf(" (%u %u %u)", ix[i], ix[i+1], ix[i+2]);
			}
			printf("\n");
		}
	}
	delete shape;
	return 0;
}

static uint32 floatUlp(float a, float b)
{
	uint32 ia, ib;
	memcpy(&ia, &a, 4);
	memcpy(&ib, &b, 4);
	if ((ia >> 31) != (ib >> 31)) return 0xFFFFFFFF;
	uint32 d = ia > ib ? ia - ib : ib - ia;
	return d;
}

// Verdict aggregation for the compare mode: 0 = identical, 1 = float-noise only (the x87
// reference-build tier: VB float values within tolerance, transform quat/scale within a few
// ulp, everything else byte-identical), 2 = structural difference.
static int g_verdict = 0;

// --compare-lightmap-mask mode: the reference plugin's calc-lm runs at export time and appends
// lightmap textures to LightMap-shader materials + a second UV set to the VB, before writing
// (design doc §9 T3 caveats; the lightmapper is scheduled as a separate standalone tool
// downstream). Our headless output is unmapped by design, so full-shape byte compare against a
// lightmapped reference cannot pass without simulating the lightmapper. This mode compares only
// the fields the lightmapper does NOT touch: transform, material COUNT + shader types + core
// flags (blend/twosided/zwrite/color) + slot-0 texture presence, matrix-block/rdrpass counts,
// and total index count per rdrpass (topology count is preserved under lightmap-UV re-dedup;
// content isn't). VB content and per-material texture list beyond slot 0 are skipped.
static bool g_lightmapMask = false;

// --compare-mapext-mask mode: the reference .shape UVs of Map Extender assets are garbage
// (the 2004 plugin leaked uninitialized memory — design doc §9 / defective_max_files §4.4),
// which poisons everything the vertex dedup touches: UV values, vertex count/order, index
// content. This mode compares what garbage UVs canNOT poison — transform, the full material
// serialization, matrix-block/rdrpass counts, per-rdrpass material assignment and index
// COUNT (3× the per-material face count, dedup-independent) — upgrading the mapext bucket
// from "excluded" to "verified except UV". Shares the VB/index handling with the lightmap
// mask via g_uvMask; the LightMap material masking stays lightmap-only.
static bool g_mapextMask = false;

// Either mask that makes VB content/count and index CONTENT incomparable-by-design.
static bool uvMask()
{
	return g_lightmapMask || g_mapextMask;
}

static void raiseVerdict(int v)
{
	if (v > g_verdict) g_verdict = v;
}

// Float-noise tolerance: near-zero absolute noise or a few ulp on larger values.
static bool floatNoiseTol(float a, float b, float absTol)
{
	if (a == b) return true;
	if (fabsf(a - b) <= absTol) return true;
	return floatUlp(a, b) <= 32;
}

static bool floatNoise(float a, float b)
{
	return floatNoiseTol(a, b, 2e-6f);
}

static void compareVB(const NL3D::CVertexBuffer &va, const NL3D::CVertexBuffer &vb)
{
	printf("  VB: %u vs %u verts, format 0x%x vs 0x%x, size %u vs %u\n",
	       va.getNumVertices(), vb.getNumVertices(),
	       va.getVertexFormat(), vb.getVertexFormat(),
	       va.getVertexSize(), vb.getVertexSize());
	if (uvMask())
	{
		// The lightmapper adds a second UV set (VB format bit 3) and re-deduplicates verts
		// against the lightmap UV; positions/normals are still the same source data, but the
		// vert order + count follow the lightmap-UV dedup we can't reproduce headlessly.
		// Verify only: reference VB has AT LEAST the base flags (position + normal + primary UV),
		// vertex counts differ but reference has AT LEAST as many (dedup adds boundaries).
		uint32 baseFlags = NL3D::CVertexBuffer::PositionFlag | NL3D::CVertexBuffer::NormalFlag;
		if ((va.getVertexFormat() & baseFlags) != baseFlags
			|| (vb.getVertexFormat() & baseFlags) != baseFlags)
		{
			printf("  VB missing base flags under lightmap mask\n");
			raiseVerdict(2);
		}
		return;
	}
	if (va.getNumVertices() != vb.getNumVertices() || va.getVertexFormat() != vb.getVertexFormat()
		|| va.getVertexSize() != vb.getVertexSize())
	{
		raiseVerdict(2);
		return;
	}
	NL3D::CVertexBufferRead ra, rb;
	const_cast<NL3D::CVertexBuffer &>(va).lock(ra);
	const_cast<NL3D::CVertexBuffer &>(vb).lock(rb);
	const uint8 *pa = (const uint8 *)ra.getVertexCoordPointer();
	const uint8 *pb = (const uint8 *)rb.getVertexCoordPointer();
	uint stride = va.getVertexSize();
	for (uint value = 0; value < NL3D::CVertexBuffer::NumValue; ++value)
	{
		if (!(va.getVertexFormat() & (1 << value))) continue;
		uint off = va.getValueOffEx((NL3D::CVertexBuffer::TValue)value);
		NL3D::CVertexBuffer::TType type = va.getValueType(value);
		uint nComp = NL3D::CVertexBuffer::NumComponentsType[type];
		bool isFloat = type == NL3D::CVertexBuffer::Float1 || type == NL3D::CVertexBuffer::Float2
			|| type == NL3D::CVertexBuffer::Float3 || type == NL3D::CVertexBuffer::Float4;
		uint nDiff = 0;
		uint firstDiff = 0xFFFFFFFF;
		uint32 maxUlp = 0;
		float maxAbs = 0.0f;
		for (uint v = 0; v < va.getNumVertices(); ++v)
		{
			for (uint c = 0; c < nComp; ++c)
			{
				if (isFloat)
				{
					float fa, fb;
					memcpy(&fa, pa + v * stride + off + c * 4, 4);
					memcpy(&fb, pb + v * stride + off + c * 4, 4);
					if (fa != fb)
					{
						++nDiff;
						if (firstDiff == 0xFFFFFFFF) firstDiff = v;
						uint32 u = floatUlp(fa, fb);
						maxUlp = std::max(maxUlp, u);
						maxAbs = std::max(maxAbs, (float)fabs(fa - fb));
						// Normals (value 1) tolerate 1e-4 (~0.006 deg on a unit vector): the
						// angle-weighted accumulation amplifies x87-vs-SSE tails through
						// near-cancellation sums; positions/UVs stay at the tight tier.
						raiseVerdict(floatNoiseTol(fa, fb, value == 1 ? 1e-4f : 2e-6f) ? 1 : 2);
					}
				}
				else
				{
					if (memcmp(pa + v * stride + off + c, pb + v * stride + off + c, 1) != 0)
					{
						++nDiff;
						if (firstDiff == 0xFFFFFFFF) firstDiff = v;
						raiseVerdict(2);
					}
				}
			}
		}
		if (nDiff)
			printf("  VB value %u: %u comps differ (first vert %u), maxUlp %u, maxAbs %g\n",
			       value, nDiff, firstDiff, maxUlp, maxAbs);
		if (nDiff && isFloat && getenv("PMB_COMPARE_DUMP") && !strcmp(getenv("PMB_COMPARE_DUMP"), "big"))
		{
			// print verts whose value differs by more than 0.01, with their position
			uint printed = 0;
			for (uint v = 0; v < va.getNumVertices() && printed < 20; ++v)
			{
				bool big = false;
				for (uint c = 0; c < nComp; ++c)
				{
					float fa, fb;
					memcpy(&fa, pa + v * stride + off + c * 4, 4);
					memcpy(&fb, pb + v * stride + off + c * 4, 4);
					if (fabsf(fa - fb) > 0.01f) big = true;
				}
				if (!big) continue;
				++printed;
				printf("    BIGDIFF v%u pos(", v);
				for (uint c = 0; c < 3; ++c)
				{
					float fp;
					memcpy(&fp, pa + v * stride + c * 4, 4);
					printf("%s%.6g", c ? " " : "", fp);
				}
				printf(") val:");
				for (uint c = 0; c < nComp; ++c)
				{
					float fa, fb;
					memcpy(&fa, pa + v * stride + off + c * 4, 4);
					memcpy(&fb, pb + v * stride + off + c * 4, 4);
					printf(" %.6g/%.6g", fa, fb);
				}
				printf("\n");
			}
		}
		else if (nDiff && isFloat && getenv("PMB_COMPARE_DUMP"))
		{
			for (uint v = 0; v < std::min(va.getNumVertices(), 8u); ++v)
			{
				printf("    v%u:", v);
				for (uint c = 0; c < nComp; ++c)
				{
					float fa, fb;
					memcpy(&fa, pa + v * stride + off + c * 4, 4);
					memcpy(&fb, pb + v * stride + off + c * 4, 4);
					printf(" %.9g/%.9g", fa, fb);
				}
				printf("\n");
			}
		}
	}
}

static void compareMeshBase(NL3D::CMeshBase *ma, NL3D::CMeshBase *mb)
{
	{
		NLMISC::CVector va = ma->getDefaultPos()->getDefaultValue();
		NLMISC::CVector vb = mb->getDefaultPos()->getDefaultValue();
		if (va != vb)
		{
			printf("  DefaultPos: (%.9g %.9g %.9g) vs (%.9g %.9g %.9g)\n", va.x, va.y, va.z, vb.x, vb.y, vb.z);
			raiseVerdict((floatNoise(va.x, vb.x) && floatNoise(va.y, vb.y) && floatNoise(va.z, vb.z)) ? 1 : 2);
		}
	}
	NLMISC::CQuat qa = ma->getDefaultRotQuat()->getDefaultValue();
	NLMISC::CQuat qb = mb->getDefaultRotQuat()->getDefaultValue();
	if (qa.x != qb.x || qa.y != qb.y || qa.z != qb.z || qa.w != qb.w)
	{
		printf("  DefaultRotQuat: (%.9g %.9g %.9g %.9g) vs (%.9g %.9g %.9g %.9g) ulp(%u %u %u %u)\n",
		       qa.x, qa.y, qa.z, qa.w, qb.x, qb.y, qb.z, qb.w,
		       floatUlp(qa.x, qb.x), floatUlp(qa.y, qb.y), floatUlp(qa.z, qb.z), floatUlp(qa.w, qb.w));
		// double-cover aware: q and -q are the same rotation; the x87 reference build lands on
		// the other representative at 180-degree sign boundaries (w ~ 0)
		bool direct = floatNoise(qa.x, qb.x) && floatNoise(qa.y, qb.y) && floatNoise(qa.z, qb.z) && floatNoise(qa.w, qb.w);
		bool negated = floatNoise(qa.x, -qb.x) && floatNoise(qa.y, -qb.y) && floatNoise(qa.z, -qb.z) && floatNoise(qa.w, -qb.w);
		raiseVerdict((direct || negated) ? 1 : 2);
	}
	NLMISC::CVector sa = ma->getDefaultScale()->getDefaultValue();
	NLMISC::CVector sb = mb->getDefaultScale()->getDefaultValue();
	if (sa != sb)
	{
		printf("  DefaultScale: (%.9g %.9g %.9g) vs (%.9g %.9g %.9g) ulp(%u %u %u)\n",
		       sa.x, sa.y, sa.z, sb.x, sb.y, sb.z,
		       floatUlp(sa.x, sb.x), floatUlp(sa.y, sb.y), floatUlp(sa.z, sb.z));
		raiseVerdict((floatNoise(sa.x, sb.x) && floatNoise(sa.y, sb.y) && floatNoise(sa.z, sb.z)) ? 1 : 2);
	}
	if (ma->getNbMaterial() != mb->getNbMaterial())
	{
		printf("  materials: %u vs %u\n", ma->getNbMaterial(), mb->getNbMaterial());
		raiseVerdict(2);
		return;
	}
	for (uint i = 0; i < ma->getNbMaterial(); ++i)
	{
		const NL3D::CMaterial &m_a = ma->getMaterial(i);
		const NL3D::CMaterial &m_b = mb->getMaterial(i);

		// Under EITHER UV mask: skip appended-texture + calc-lm-touched compare paths, verify
		// only the base fields the lightmapper does not modify. LightMap-shaded materials in
		// the reference carry (a) lightmap textures appended after slot 0, (b) calc-lm-modified
		// ambient/specular/shininess, (c) an added Stage-1 texenv. Compare shader type + blend
		// + z-write + two-sided + color + slot-0 texture presence and STOP. Initially lightmap-
		// mask-only; extended to the mapext mask 2026-07-10 — 27 of the 47 mapext-diff files
		// (the gen_bt construction class) are mapext+LightMap combos whose reference materials
		// carry the same calc-lm modifications regardless of which bucket routed the compare.
		if (uvMask() && m_b.getShader() == NL3D::CMaterial::LightMap)
		{
			if (m_a.getShader() != m_b.getShader()
				|| m_a.getBlend() != m_b.getBlend()
				|| m_a.getZWrite() != m_b.getZWrite()
				|| m_a.getDoubleSided() != m_b.getDoubleSided()
				|| m_a.getAlphaTest() != m_b.getAlphaTest())
			{
				printf("  material %u lightmap-masked: shader/blend/zwrite/2sided/atest differ\n", i);
				raiseVerdict(2);
			}
			// Slot-0 texture presence match (path may still differ if base UVs changed under
			// dedup — but the presence + class is what the base material carries).
			NL3D::ITexture *ta = const_cast<NL3D::CMaterial &>(m_a).getTexture(0);
			NL3D::ITexture *tb = const_cast<NL3D::CMaterial &>(m_b).getTexture(0);
			if ((ta != nullptr) != (tb != nullptr))
			{
				printf("  material %u lightmap-masked: slot-0 texture presence differs\n", i);
				raiseVerdict(2);
			}
			continue;
		}

		NLMISC::CMemStream sa, sb;
		const_cast<NL3D::CMaterial &>(m_a).serial(sa);
		const_cast<NL3D::CMaterial &>(m_b).serial(sb);
		if (sa.length() != sb.length() || memcmp(sa.buffer(), sb.buffer(), sa.length()) != 0)
		{
			uint32 off = 0;
			uint32 n = std::min(sa.length(), sb.length());
			while (off < n && sa.buffer()[off] == sb.buffer()[off]) ++off;
			printf("  material %u differs (serialized %u vs %u bytes, first diff 0x%x)\n",
			       i, sa.length(), sb.length(), off);
			raiseVerdict(2);
			if (getenv("PMB_COMPARE_DUMP"))
			{
				for (uint side = 0; side < 2; ++side)
				{
					const NL3D::CMaterial &m = side ? mb->getMaterial(i) : ma->getMaterial(i);
					printf("    %c: shader %d flags(dbl %d blend %d atest %d zwrite %d light %d) srcb %d dstb %d\n",
					       side ? 'B' : 'A', (int)m.getShader(), m.getDoubleSided(), m.getBlend(),
					       m.getAlphaTest(), m.getZWrite(), m.isLighted(),
					       (int)m.getSrcBlend(), (int)m.getDstBlend());
					NLMISC::CRGBA d = m.isLighted() ? m.getDiffuse() : m.getColor();
					NLMISC::CRGBA e = m.getEmissive(), am = m.getAmbient(), sp = m.getSpecular();
					printf("       col(%d %d %d %d) emis(%d %d %d) amb(%d %d %d) spec(%d %d %d) shin %g op %d\n",
					       d.R, d.G, d.B, d.A, e.R, e.G, e.B, am.R, am.G, am.B, sp.R, sp.G, sp.B,
					       m.getShininess(), m.getOpacity());
					for (uint t = 0; t < NL3D::IDRV_MAT_MAXTEXTURES; ++t)
					{
						NL3D::ITexture *tex = m.getTexture((uint8)t);
						if (!tex) continue;
						NL3D::CTextureFile *tf = dynamic_cast<NL3D::CTextureFile *>(tex);
						printf("       tex%u %s '%s' wrap(%d %d)\n", t, tex->getClassName().c_str(),
						       tf ? tf->getFileName().c_str() : "?", (int)tex->getWrapS(), (int)tex->getWrapT());
					}
				}
			}
		}
	}
}

// Compare two textures by class name + file path. Handles CTextureFile, CTextureMultiFile,
// CTextureBlend (recursive on its two blend inputs). NULL vs NULL = match; NULL vs !NULL = raise.
// Takes non-const refs because ITexture::getClassName is non-const (IClassable convention).
static void compareTexture(const char *label, NL3D::ITexture *ta, NL3D::ITexture *tb)
{
	if (!ta && !tb) return;
	if (!ta || !tb)
	{
		printf("  %s: %s vs %s\n", label, ta ? ta->getClassName().c_str() : "NULL",
		       tb ? tb->getClassName().c_str() : "NULL");
		raiseVerdict(2);
		return;
	}
	if (ta->getClassName() != tb->getClassName())
	{
		printf("  %s: class %s vs %s\n", label, ta->getClassName().c_str(), tb->getClassName().c_str());
		raiseVerdict(2);
		return;
	}
	NL3D::CTextureFile *fa = dynamic_cast<NL3D::CTextureFile *>(ta);
	NL3D::CTextureFile *fb = dynamic_cast<NL3D::CTextureFile *>(tb);
	if (fa && fb)
	{
		if (NLMISC::toLowerAscii(fa->getFileName()) != NLMISC::toLowerAscii(fb->getFileName()))
		{
			printf("  %s: file '%s' vs '%s'\n", label, fa->getFileName().c_str(), fb->getFileName().c_str());
			raiseVerdict(2);
		}
		return;
	}
	NL3D::CTextureMultiFile *mfa = dynamic_cast<NL3D::CTextureMultiFile *>(ta);
	NL3D::CTextureMultiFile *mfb = dynamic_cast<NL3D::CTextureMultiFile *>(tb);
	if (mfa && mfb)
	{
		if (mfa->getNumFileName() != mfb->getNumFileName())
		{
			printf("  %s: multi-file slot count %u vs %u\n", label,
			       mfa->getNumFileName(), mfb->getNumFileName());
			raiseVerdict(2);
			return;
		}
		for (uint i = 0; i < mfa->getNumFileName(); ++i)
			if (NLMISC::toLowerAscii(mfa->getFileName(i)) != NLMISC::toLowerAscii(mfb->getFileName(i)))
			{
				printf("  %s: multi-file slot %u '%s' vs '%s'\n", label, i,
				       mfa->getFileName(i).c_str(), mfb->getFileName(i).c_str());
				raiseVerdict(2);
			}
		return;
	}
	NL3D::CTextureBlend *ba = dynamic_cast<NL3D::CTextureBlend *>(ta);
	NL3D::CTextureBlend *bb = dynamic_cast<NL3D::CTextureBlend *>(tb);
	if (ba && bb)
	{
		compareTexture(label, ba->getBlendtexture(0), bb->getBlendtexture(0));
		compareTexture(label, ba->getBlendtexture(1), bb->getBlendtexture(1));
		return;
	}
	// Fall through: unknown texture class — flag structurally
	printf("  %s: unhandled texture class %s\n", label, ta->getClassName().c_str());
	raiseVerdict(2);
}

// CWaterShape field walk. CWaterShape does NOT derive from CMeshBase (it's plain IShape) but it
// carries the same default transform triple through separate CTrackDefault* members. Reason for
// the walk: byte-compare of otherwise-correct water shapes fails on the DefaultRotQuat MSB-of-
// x/y/z triple that decompMatrix computes as (-x,-y,-z,-w) on our tree vs (+x,+y,+z,-w) on the
// reference build (double-cover boundary; §10z). Everything else — bump/displace params, textures
// (incl. day/night CTextureBlend), pool ID, splash flag — was already byte-exact in §10z round 2.
static void compareWaterShape(NL3D::CWaterShape *wa, NL3D::CWaterShape *wb)
{
	// Default transform (same triple as CMeshBase; double-cover aware quat, float-noise triple)
	{
		NLMISC::CVector va = wa->getDefaultPos()->getDefaultValue();
		NLMISC::CVector vb = wb->getDefaultPos()->getDefaultValue();
		if (va != vb)
		{
			printf("  DefaultPos: (%.9g %.9g %.9g) vs (%.9g %.9g %.9g)\n", va.x, va.y, va.z, vb.x, vb.y, vb.z);
			raiseVerdict((floatNoise(va.x, vb.x) && floatNoise(va.y, vb.y) && floatNoise(va.z, vb.z)) ? 1 : 2);
		}
	}
	{
		NLMISC::CQuat qa = wa->getDefaultRotQuat()->getDefaultValue();
		NLMISC::CQuat qb = wb->getDefaultRotQuat()->getDefaultValue();
		if (qa.x != qb.x || qa.y != qb.y || qa.z != qb.z || qa.w != qb.w)
		{
			printf("  DefaultRotQuat: (%.9g %.9g %.9g %.9g) vs (%.9g %.9g %.9g %.9g)\n",
			       qa.x, qa.y, qa.z, qa.w, qb.x, qb.y, qb.z, qb.w);
			bool direct = floatNoise(qa.x, qb.x) && floatNoise(qa.y, qb.y) && floatNoise(qa.z, qb.z) && floatNoise(qa.w, qb.w);
			bool negated = floatNoise(qa.x, -qb.x) && floatNoise(qa.y, -qb.y) && floatNoise(qa.z, -qb.z) && floatNoise(qa.w, -qb.w);
			raiseVerdict((direct || negated) ? 1 : 2);
		}
	}
	{
		NLMISC::CVector sa = wa->getDefaultScale()->getDefaultValue();
		NLMISC::CVector sb = wb->getDefaultScale()->getDefaultValue();
		if (sa != sb)
		{
			printf("  DefaultScale: (%.9g %.9g %.9g) vs (%.9g %.9g %.9g)\n", sa.x, sa.y, sa.z, sb.x, sb.y, sb.z);
			raiseVerdict((floatNoise(sa.x, sb.x) && floatNoise(sa.y, sb.y) && floatNoise(sa.z, sb.z)) ? 1 : 2);
		}
	}
	// WaterPoolID, WaveHeightFactor, splash flag, use-scene-env-map
	if (wa->getWaterPoolID() != wb->getWaterPoolID())
	{
		printf("  WaterPoolID: %u vs %u\n", wa->getWaterPoolID(), wb->getWaterPoolID());
		raiseVerdict(2);
	}
	if (wa->getWaveHeightFactor() != wb->getWaveHeightFactor())
	{
		printf("  WaveHeightFactor: %g vs %g\n", wa->getWaveHeightFactor(), wb->getWaveHeightFactor());
		raiseVerdict(floatNoise(wa->getWaveHeightFactor(), wb->getWaveHeightFactor()) ? 1 : 2);
	}
	if (wa->isSplashEnabled() != wb->isSplashEnabled())
	{
		printf("  Splash: %d vs %d\n", (int)wa->isSplashEnabled(), (int)wb->isSplashEnabled());
		raiseVerdict(2);
	}
	for (uint i = 0; i < 2; ++i)
	{
		if (wa->getUseSceneWaterEnvMap(i) != wb->getUseSceneWaterEnvMap(i))
		{
			printf("  UsesSceneWaterEnvMap[%u]: %d vs %d\n", i, (int)wa->getUseSceneWaterEnvMap(i),
			       (int)wb->getUseSceneWaterEnvMap(i));
			raiseVerdict(2);
		}
		NLMISC::CVector2f hsa = wa->getHeightMapScale(i);
		NLMISC::CVector2f hsb = wb->getHeightMapScale(i);
		if (hsa.x != hsb.x || hsa.y != hsb.y)
		{
			printf("  HeightMapScale[%u]: (%g %g) vs (%g %g)\n", i, hsa.x, hsa.y, hsb.x, hsb.y);
			raiseVerdict((floatNoise(hsa.x, hsb.x) && floatNoise(hsa.y, hsb.y)) ? 1 : 2);
		}
		NLMISC::CVector2f hspa = wa->getHeightMapSpeed(i);
		NLMISC::CVector2f hspb = wb->getHeightMapSpeed(i);
		if (hspa.x != hspb.x || hspa.y != hspb.y)
		{
			printf("  HeightMapSpeed[%u]: (%g %g) vs (%g %g)\n", i, hspa.x, hspa.y, hspb.x, hspb.y);
			raiseVerdict((floatNoise(hspa.x, hspb.x) && floatNoise(hspa.y, hspb.y)) ? 1 : 2);
		}
	}
	// Polygon: same vertex count, position float-noise tolerated (world-vertex xform noise, same
	// POS_EPS family as §10g).
	const NLMISC::CPolygon2D &pa = wa->getShape();
	const NLMISC::CPolygon2D &pb = wb->getShape();
	if (pa.Vertices.size() != pb.Vertices.size())
	{
		printf("  Poly vertices: %u vs %u\n", (uint)pa.Vertices.size(), (uint)pb.Vertices.size());
		raiseVerdict(2);
	}
	else
	{
		uint firstDiff = 0xFFFFFFFF;
		uint nDiff = 0;
		float maxAbs = 0.0f;
		for (uint i = 0; i < pa.Vertices.size(); ++i)
		{
			const NLMISC::CVector2f &va = pa.Vertices[i];
			const NLMISC::CVector2f &vb = pb.Vertices[i];
			if (va.x != vb.x || va.y != vb.y)
			{
				++nDiff;
				if (firstDiff == 0xFFFFFFFF) firstDiff = i;
				maxAbs = std::max(maxAbs, (float)std::max(fabs(va.x - vb.x), fabs(va.y - vb.y)));
				raiseVerdict((floatNoise(va.x, vb.x) && floatNoise(va.y, vb.y)) ? 1 : 2);
			}
		}
		if (nDiff)
			printf("  Poly: %u verts differ (first %u), maxAbs %g\n", nDiff, firstDiff, maxAbs);
	}
	// Textures
	compareTexture("EnvMap[0]", wa->getEnvMap(0), wb->getEnvMap(0));
	compareTexture("EnvMap[1]", wa->getEnvMap(1), wb->getEnvMap(1));
	compareTexture("HeightMap[0]", wa->getHeightMap(0), wb->getHeightMap(0));
	compareTexture("HeightMap[1]", wa->getHeightMap(1), wb->getHeightMap(1));
	compareTexture("ColorMap", wa->getColorMap(), wb->getColorMap());
}

static void compareShapesFields(const std::string &a, const std::string &b)
{
	NL3D::IShape *sa = loadShape(a);
	NL3D::IShape *sb = loadShape(b);
	if (!sa || !sb)
	{
		delete sa;
		delete sb;
		return;
	}
	printf("  class: %s vs %s\n", sa->getClassName().c_str(), sb->getClassName().c_str());
	if (sa->getClassName() != sb->getClassName())
	{
		raiseVerdict(2);
		delete sa;
		delete sb;
		return;
	}
	NL3D::CMeshBase *mba = dynamic_cast<NL3D::CMeshBase *>(sa);
	NL3D::CMeshBase *mbb = dynamic_cast<NL3D::CMeshBase *>(sb);
	if (mba && mbb)
		compareMeshBase(mba, mbb);
	NL3D::CWaterShape *wa = dynamic_cast<NL3D::CWaterShape *>(sa);
	NL3D::CWaterShape *wb = dynamic_cast<NL3D::CWaterShape *>(sb);
	if (wa && wb)
	{
		compareWaterShape(wa, wb);
		delete sa;
		delete sb;
		return;
	}
	NL3D::CSegRemanenceShape *ra = dynamic_cast<NL3D::CSegRemanenceShape *>(sa);
	NL3D::CSegRemanenceShape *rb = dynamic_cast<NL3D::CSegRemanenceShape *>(sb);
	if (ra && rb)
	{
		// Default transform
		{
			NLMISC::CVector pa = ra->getDefaultPos()->getDefaultValue();
			NLMISC::CVector pb = rb->getDefaultPos()->getDefaultValue();
			if (!floatNoise(pa.x, pb.x) || !floatNoise(pa.y, pb.y) || !floatNoise(pa.z, pb.z))
			{ printf("  DefaultPos differs\n"); raiseVerdict(1); }
			NLMISC::CQuat qa = ra->getDefaultRotQuat()->getDefaultValue();
			NLMISC::CQuat qb = rb->getDefaultRotQuat()->getDefaultValue();
			// double-cover aware
			bool qSame = (floatNoise(qa.x, qb.x) && floatNoise(qa.y, qb.y)
			              && floatNoise(qa.z, qb.z) && floatNoise(qa.w, qb.w))
			          || (floatNoise(qa.x, -qb.x) && floatNoise(qa.y, -qb.y)
			              && floatNoise(qa.z, -qb.z) && floatNoise(qa.w, -qb.w));
			if (!qSame) { printf("  DefaultRotQuat differs\n"); raiseVerdict(1); }
			NLMISC::CVector sa2 = ra->getDefaultScale()->getDefaultValue();
			NLMISC::CVector sb2 = rb->getDefaultScale()->getDefaultValue();
			if (!floatNoise(sa2.x, sb2.x) || !floatNoise(sa2.y, sb2.y) || !floatNoise(sa2.z, sb2.z))
			{ printf("  DefaultScale differs\n"); raiseVerdict(1); }
		}
		if (ra->getNumSlices() != rb->getNumSlices())
		{ printf("  NumSlices %u vs %u\n", ra->getNumSlices(), rb->getNumSlices()); raiseVerdict(2); }
		if (!floatNoise(ra->getSliceTime(), rb->getSliceTime()))
		{ printf("  SliceTime differs\n"); raiseVerdict(1); }
		if (!floatNoise(ra->getRollupRatio(), rb->getRollupRatio()))
		{ printf("  RollupRatio differs\n"); raiseVerdict(1); }
		if (ra->getTextureShifting() != rb->getTextureShifting())
		{ printf("  TextureShifting differs\n"); raiseVerdict(2); }
		if (ra->getNumCorners() != rb->getNumCorners())
		{
			printf("  NumCorners %u vs %u\n", ra->getNumCorners(), rb->getNumCorners());
			raiseVerdict(2);
		}
		else
		{
			for (uint i = 0; i < ra->getNumCorners(); ++i)
			{
				NLMISC::CVector ca = ra->getCorner(i), cb = rb->getCorner(i);
				if (!floatNoise(ca.x, cb.x) || !floatNoise(ca.y, cb.y) || !floatNoise(ca.z, cb.z))
				{
					printf("  Corner[%u] (%.9g,%.9g,%.9g) vs (%.9g,%.9g,%.9g)\n",
					       i, ca.x, ca.y, ca.z, cb.x, cb.y, cb.z);
					raiseVerdict(1);
				}
			}
		}
		// Material — structural (shader/blend); float noise on colors is FLOATEQ
		if (ra->getMaterial().getShader() != rb->getMaterial().getShader())
		{ printf("  Material shader differs\n"); raiseVerdict(2); }
		delete sa;
		delete sb;
		return;
	}
	// CMeshMRM / CMeshMRMSkinned: compare bones, skin weights, the (dequantized) VB, and the
	// per-lod rdrpass structure. MRM construction is deterministic on bit-equal inputs (whole
	// skinned files compare byte-identical since the world-space fix), so same-topology output
	// within the quantization/float-noise tier is FLOATEQ; topology differences (different
	// simplification order from float-noise inputs) stay DIFF.
	{
		NL3D::CMeshMRM *mrma = dynamic_cast<NL3D::CMeshMRM *>(sa);
		NL3D::CMeshMRM *mrmb = dynamic_cast<NL3D::CMeshMRM *>(sb);
		NL3D::CMeshMRMSkinned *msa = dynamic_cast<NL3D::CMeshMRMSkinned *>(sa);
		NL3D::CMeshMRMSkinned *msb = dynamic_cast<NL3D::CMeshMRMSkinned *>(sb);
		if ((mrma && mrmb) || (msa && msb))
		{
			compareMeshBase(dynamic_cast<NL3D::CMeshBase *>(sa), dynamic_cast<NL3D::CMeshBase *>(sb));
			// Bones + weights
			std::vector<std::string> bonesA, bonesB;
			const std::vector<NL3D::CMesh::CSkinWeight> *swa = dumpSkinWeightsOf(sa, bonesA);
			std::vector<NL3D::CMesh::CSkinWeight> swbStore;
			const std::vector<NL3D::CMesh::CSkinWeight> *swb = nullptr;
			if (mrmb) { bonesB = mrmb->getMeshGeom().getBonesName(); swbStore = mrmb->getMeshGeom().getSkinWeights(); swb = &swbStore; }
			else { msb->getMeshGeom().getSkinWeights(swbStore); bonesB = msb->getMeshGeom().getBonesName(); swb = &swbStore; }
			if (bonesA != bonesB)
			{
				// Under a UV mask the used-bone ORDER legitimately differs: BonesNames is the
				// skeleton list reduced by first-use order over the VB, and the reference's VB
				// order follows its garbage-UV/lightmap-UV dedup. The bone SET is still exact
				// signal — compare sorted (2026-07-10, the 12-file mapext bones class).
				std::vector<std::string> sortA = bonesA, sortB = bonesB;
				std::sort(sortA.begin(), sortA.end());
				std::sort(sortB.begin(), sortB.end());
				if (!uvMask() || sortA != sortB)
				{
					printf("  bones: %u vs %u (%s mismatch)\n", (uint)bonesA.size(), (uint)bonesB.size(),
					       sortA == sortB ? "order" : "set");
					raiseVerdict(2);
				}
			}
			if (swa && swb)
			{
				if (swa->size() != swb->size())
				{
					printf("  skin weights: %u vs %u verts\n", (uint)swa->size(), (uint)swb->size());
					// Under a UV mask the vertex sets legitimately differ (dedup on garbage or
					// lightmap UVs) — count mismatch is not a verdict by itself there.
					if (!uvMask()) raiseVerdict(2);
				}
				else if (!uvMask())
				{
					// Per-vertex weight compare needs matching vertex ORDER; under a UV mask the
					// dedup orders diverge even when the counts happen to match, so this is
					// skipped there (the bone SET + rdrpass material assignment stay gated).
					uint nDiff = 0;
					for (uint v = 0; v < swa->size(); ++v)
					{
						const NL3D::CMesh::CSkinWeight &A = (*swa)[v], &B = (*swb)[v];
						for (uint k = 0; k < NL3D_MESH_SKINNING_MAX_MATRIX; ++k)
						{
							if (A.MatrixId[k] != B.MatrixId[k]
								&& (A.Weights[k] != 0.f || B.Weights[k] != 0.f))
							{ ++nDiff; break; }
							// CMeshMRMSkinned stores weights quantized uint8/255; tolerate one
							// quantum plus float noise for the CMeshMRM float path.
							if (fabsf(A.Weights[k] - B.Weights[k]) > (msa ? 1.5f / 255.f : 2e-4f))
							{ ++nDiff; break; }
						}
					}
					if (nDiff)
					{
						printf("  skin weights: %u verts differ\n", nDiff);
						raiseVerdict(2);
					}
				}
			}
			// VB (dequantized for the skinned class; positions there snap to int16 quanta, so
			// matching inputs give bit-equal dequantized floats).
			{
				NL3D::CVertexBuffer va, vbb;
				if (mrma) va = mrma->getMeshGeom().getVertexBuffer();
				else msa->getMeshGeom().getVertexBuffer(va);
				if (mrmb) vbb = mrmb->getMeshGeom().getVertexBuffer();
				else msb->getMeshGeom().getVertexBuffer(vbb);
				compareVB(va, vbb);
			}
			// Lods / rdrpass structure
			uint nLodA = mrma ? mrma->getMeshGeom().getNbLod() : msa->getMeshGeom().getNbLod();
			uint nLodB = mrmb ? mrmb->getMeshGeom().getNbLod() : msb->getMeshGeom().getNbLod();
			if (nLodA != nLodB)
			{
				printf("  lods: %u vs %u\n", nLodA, nLodB);
				raiseVerdict(2);
			}
			else
			{
				for (uint l = 0; l < nLodA; ++l)
				{
					uint rpA = mrma ? mrma->getMeshGeom().getNbRdrPass(l) : msa->getMeshGeom().getNbRdrPass(l);
					uint rpB = mrmb ? mrmb->getMeshGeom().getNbRdrPass(l) : msb->getMeshGeom().getNbRdrPass(l);
					if (rpA != rpB)
					{
						printf("  lod %u rdrpass %u vs %u\n", l, rpA, rpB);
						raiseVerdict(2);
						continue;
					}
					for (uint rp = 0; rp < rpA; ++rp)
					{
						uint mA = mrma ? mrma->getMeshGeom().getRdrPassMaterial(l, rp) : msa->getMeshGeom().getRdrPassMaterial(l, rp);
						uint mB = mrmb ? mrmb->getMeshGeom().getRdrPassMaterial(l, rp) : msb->getMeshGeom().getRdrPassMaterial(l, rp);
						if (mA != mB)
						{
							printf("  lod %u rdrpass %u material %u vs %u\n", l, rp, mA, mB);
							raiseVerdict(2);
						}
						NL3D::CIndexBuffer iaStore, ibStore;
						if (mrma) iaStore = mrma->getMeshGeom().getRdrPassPrimitiveBlock(l, rp);
						else msa->getMeshGeom().getRdrPassPrimitiveBlock(l, rp, iaStore);
						if (mrmb) ibStore = mrmb->getMeshGeom().getRdrPassPrimitiveBlock(l, rp);
						else msb->getMeshGeom().getRdrPassPrimitiveBlock(l, rp, ibStore);
						const NL3D::CIndexBuffer &ia = iaStore;
						const NL3D::CIndexBuffer &ib2 = ibStore;
						if (ia.getNumIndexes() != ib2.getNumIndexes())
						{
							printf("  lod %u rdrpass %u indexes %u vs %u\n", l, rp,
							       ia.getNumIndexes(), ib2.getNumIndexes());
							// Per-lod MRM index counts shift with the vertex set under a UV
							// mask (simplification order differs); total face counts are
							// checked via the plain-CMesh path only.
							if (!uvMask()) raiseVerdict(2);
						}
						else if (!uvMask())
						{
							NL3D::CIndexBufferRead ira, irb;
							const_cast<NL3D::CIndexBuffer &>(ia).lock(ira);
							const_cast<NL3D::CIndexBuffer &>(ib2).lock(irb);
							uint bytesPer = ia.getFormat() == NL3D::CIndexBuffer::Indices16 ? 2 : 4;
							if (ia.getFormat() != ib2.getFormat()
								|| memcmp(ira.getPtr(), irb.getPtr(), ia.getNumIndexes() * bytesPer) != 0)
							{
								printf("  lod %u rdrpass %u index content differs\n", l, rp);
								raiseVerdict(2);
							}
						}
					}
				}
			}
			delete sa;
			delete sb;
			return;
		}
	}
	NL3D::CMesh *ma = dynamic_cast<NL3D::CMesh *>(sa);
	NL3D::CMesh *mb = dynamic_cast<NL3D::CMesh *>(sb);
	if (!ma || !mb)
		raiseVerdict(2); // CMeshMultiLod and anything else unclassified stays DIFF for now
	if (ma && mb)
	{
		compareVB(ma->getVertexBuffer(), mb->getVertexBuffer());
		printf("  matrix blocks: %u vs %u\n", ma->getNbMatrixBlock(), mb->getNbMatrixBlock());
		if (ma->getNbMatrixBlock() == mb->getNbMatrixBlock())
		{
			for (uint mbk = 0; mbk < ma->getNbMatrixBlock(); ++mbk)
			{
				if (ma->getNbRdrPass(mbk) != mb->getNbRdrPass(mbk))
				{
					printf("  rdrpass count %u vs %u\n", ma->getNbRdrPass(mbk), mb->getNbRdrPass(mbk));
					raiseVerdict(2);
					continue;
				}
				for (uint rp = 0; rp < ma->getNbRdrPass(mbk); ++rp)
				{
					if (ma->getRdrPassMaterial(mbk, rp) != mb->getRdrPassMaterial(mbk, rp))
					{
						printf("  rdrpass %u material %u vs %u\n", rp, ma->getRdrPassMaterial(mbk, rp), mb->getRdrPassMaterial(mbk, rp));
						raiseVerdict(2);
					}
					const NL3D::CIndexBuffer &ia = ma->getRdrPassPrimitiveBlock(mbk, rp);
					const NL3D::CIndexBuffer &ib = mb->getRdrPassPrimitiveBlock(mbk, rp);
					if (ia.getNumIndexes() != ib.getNumIndexes())
					{
						printf("  rdrpass %u indexes %u vs %u\n", rp, ia.getNumIndexes(), ib.getNumIndexes());
						raiseVerdict(2);
					}
					else if (!uvMask())
					{
						// Under lightmap mask, index CONTENT will legitimately differ because the
						// vert list was re-deduplicated on the lightmap UV — the count is what
						// tells us the topology matches. In normal mode, content must match too.
						NL3D::CIndexBufferRead ira, irb;
						const_cast<NL3D::CIndexBuffer &>(ia).lock(ira);
						const_cast<NL3D::CIndexBuffer &>(ib).lock(irb);
						uint bytesPer = ia.getFormat() == NL3D::CIndexBuffer::Indices16 ? 2 : 4;
						if (ia.getFormat() != ib.getFormat()
							|| memcmp(ira.getPtr(), irb.getPtr(), ia.getNumIndexes() * bytesPer) != 0)
						{
							printf("  rdrpass %u index content differs\n", rp);
							raiseVerdict(2);
						}
					}
				}
			}
		}
	}
	delete sa;
	delete sb;
}

static int compareShapes(const std::string &a, const std::string &b)
{
	NLMISC::CIFile fa, fb;
	if (!fa.open(a)) { fprintf(stderr, "cannot open %s\n", a.c_str()); return 2; }
	if (!fb.open(b)) { fprintf(stderr, "cannot open %s\n", b.c_str()); return 2; }
	std::vector<uint8> da(fa.getFileSize()), db(fb.getFileSize());
	if (!da.empty()) fa.serialBuffer(&da[0], (uint)da.size());
	if (!db.empty()) fb.serialBuffer(&db[0], (uint)db.size());
	fa.close();
	fb.close();
	if (da.size() == db.size() && (da.empty() || memcmp(&da[0], &db[0], da.size()) == 0))
	{
		printf("IDENTICAL %u bytes\n", (uint)da.size());
		return 0;
	}
	size_t n = std::min(da.size(), db.size());
	size_t diff = 0;
	while (diff < n && da[diff] == db[diff]) ++diff;
	printf("DIFF size %u vs %u, first mismatch at 0x%x\n", (uint)da.size(), (uint)db.size(), (uint)diff);
	// Under lightmap mask the sizes ALWAYS differ (calc-lm adds textures + a UV set) — don't
	// let the size-differs alone prevent the FLOATEQ verdict.
	g_verdict = (da.size() == db.size() || uvMask()) ? 0 : 2;
	compareShapesFields(a, b);
	if (g_verdict <= 1)
	{
		printf("VERDICT FLOATEQ\n");
		return 0;
	}
	printf("VERDICT DIFF\n");
	return 1;
}

// ---------------------------------------------------------------------------------------------

/** Shared flow for the glTF writer (compiled in with PMB_SHAPE_NO_MAIN): run the shape
 *	exporter's whole per-file flow in lightmap-scene-only mode over the caller's already-parsed
 *	scene and return the .lmscene bytes — byte-identical to a direct
 *	`pipeline_max_export_shape --lm-scene` run on the same file. The caller owns process-wide
 *	setup (registerSerial3d, SerialOldPreferredMemory, database root). Returns 1 with bytes,
 *	3 when the scene has no lightmap receivers, -1 on error.
 */
int pmbExportLmSceneForGltf(const std::string &maxPath, PMAXLOAD::SLoadedMax &lm,
                            bool exportLighting,
                            std::string &nameOut, std::vector<uint8> &out)
{
	out.clear();
	SExportStats stats;
	int ret = exportFile(maxPath, std::string(), std::string(), std::string(), std::string(),
	                     exportLighting, stats, &out, &lm);
	if (ret != 0)
		return -1;
	if (out.empty())
		return 3;
	nameOut = NLMISC::toLowerAscii(NLMISC::CFile::getFilenameWithoutExtension(maxPath));
	return 1;
}

#ifndef PMB_SHAPE_NO_MAIN
int main(int argc, char **argv)
{
	// the arguments in UTF-8, whatever the code page of the system: the editor gives paths in any script
	NLMISC::CUtf8Arguments utf8Arguments(argc, argv);
	NLMISC::CApplicationContext appContext;
	NL3D::registerSerial3d();

	// Write export-era stream versions (see the SerialOldPreferredMemory notes): the reference
	// exports predate the buffer-usage refactor.
	NL3D::CVertexBuffer::SerialOldPreferredMemory = true;
	NL3D::CIndexBuffer::SerialOldPreferredMemory = true;

	std::string input, outDir, outDirCoarse, animDir, dbRoot, lmSceneDir;
	bool exportLighting = true;
	std::vector<std::string> compareArgs;

	for (int i = 1; i < argc; ++i)
	{
		std::string arg = argv[i];
		if (arg == "--verbose" || arg == "-v")
			g_verbose = true;
		else if (arg == "--db" && i + 1 < argc)
			dbRoot = argv[++i];
		else if (arg == "--path-alias" && i + 1 < argc)
		{
			// --path-alias <windows-prefix>=<root>, e.g. --path-alias "P:\old_graphics=/mnt/old"
			// for corpus content authored under a different drive/root than "R:\graphics\...".
			std::string kv = argv[++i];
			std::string::size_type eq = kv.find('=');
			if (eq == std::string::npos)
				fprintf(stderr, "WARNING: --path-alias expects <prefix>=<root>, got '%s'\n", kv.c_str());
			else
				DBPATH::addAlias(kv.substr(0, eq), kv.substr(eq + 1));
		}
		else if (arg == "--coarse-out" && i + 1 < argc)
			outDirCoarse = argv[++i];
		else if (arg == "--anim-out" && i + 1 < argc)
			animDir = argv[++i];
		else if (arg == "--lm-scene" && i + 1 < argc)
			lmSceneDir = argv[++i];
		else if (arg == "--no-lighting")
			exportLighting = false;
		else if (arg == "--compare")
		{
			for (int j = i + 1; j < argc; ++j)
				compareArgs.push_back(argv[j]);
			break;
		}
		else if (arg == "--compare-mapext-mask")
		{
			g_mapextMask = true;
			for (int j = i + 1; j < argc; ++j)
				compareArgs.push_back(argv[j]);
			break;
		}
		else if (arg == "--compare-lightmap-mask")
		{
			// Compare with the lightmap-mask: skip fields/paths the calc-lm phase modifies. See
			// g_lightmapMask above. Same argv form as --compare.
			g_lightmapMask = true;
			for (int j = i + 1; j < argc; ++j)
				compareArgs.push_back(argv[j]);
			break;
		}
		else if (input.empty())
			input = arg;
		else if (outDir.empty())
			outDir = arg;
		else
		{
			fprintf(stderr, "unexpected argument: %s\n", arg.c_str());
			return 2;
		}
	}

	if (compareArgs.size() == 2)
		return compareShapes(compareArgs[0], compareArgs[1]);

	for (int i = 1; i < argc; ++i)
	{
		if (std::string(argv[i]) == "--dump-skin" && i + 1 < argc)
			return dumpSkin(argv[i + 1]);
		if (std::string(argv[i]) == "--dump-mesh" && i + 1 < argc)
			return dumpMesh(argv[i + 1]);
	}

	if (input.empty() || outDir.empty())
	{
		fprintf(stderr, "usage: pipeline_max_export_shape [--db <graphics-root>] [--coarse-out <dir>] [--anim-out <dir>] [--lm-scene <dir>] [--no-lighting] [-v] <input.max> <outdir>\n");
		fprintf(stderr, "       pipeline_max_export_shape --compare <a.shape> <b.shape>\n");
		return 2;
	}
	if (outDirCoarse.empty())
		outDirCoarse = outDir;

	// Deduce the database root from the input path when not given (…/ryzomcore_graphics/…)
	if (dbRoot.empty())
	{
		std::string abs = NLMISC::CPath::getFullPath(input, false);
		std::string::size_type p = abs.find("/stuff/");
		if (p == std::string::npos) p = abs.find("/landscape/");
		if (p == std::string::npos) p = abs.find("/sky_v2/");
		if (p != std::string::npos)
			dbRoot = abs.substr(0, p);
	}
	setDatabaseRoot(dbRoot);

	SExportStats stats;
	int ret = exportFile(input, outDir, outDirCoarse, animDir, lmSceneDir, exportLighting, stats);
	printf("EXPORTED %u shapes, %u skipped, %u anims\n", stats.Exported, stats.Build.Skipped, stats.AnimExported);
	for (std::map<std::string, uint>::iterator it = stats.Build.SkipReasons.begin(); it != stats.Build.SkipReasons.end(); ++it)
		printf("SKIPCLASS %s %u\n", it->first.c_str(), it->second);
	return ret;
}
#endif /* !PMB_SHAPE_NO_MAIN */

/* end of file */
