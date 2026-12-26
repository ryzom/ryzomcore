/**
 * \file main.cpp
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5
 * \author Claude Opus 4.8
 * \author Grok 4.5
 */
// Shape export: .max -> .shape, replicating the NelExportShapeEx path of the export plugin
// (build_gamedata processes/shape) without the modelling program.
//
// The shape export script (processes/shape/maxscript/shape_export.ms) iterates the geometry and
// shapes categories of every node, skips Bip*-rooted nodes, RklPatch/nel_ps/nel_pacs objects,
// accelerators, DONOTEXPORT/COLLISION-flagged nodes and LOD slave meshes, then calls
// NelExportShapeEx per node — CNelExport::exportMesh -> CExportNel::buildShape
// (plugin_max/nel_mesh_lib/export_mesh.cpp) -> CShapeStream::serial. Output file name is the
// lowercased node name; nodes whose LOD set carries a coarse mesh go to the with-coarse-mesh
// directory, everything else to the without-coarse-mesh directory.
//
// What a node is built into is decided in max_shape_build.cpp (MAXSHAPE::buildNodeShape): a mesh, an MRM
// or a multi-LOD shape with its skin, blend shapes, interfaces and vertex program, a water, a remanence or
// a flare. A wave maker is not built. The lightmaps are not calculated here: a LightMap material is written
// with its base state, and --lm-scene writes the scene shape_lightmapper calculates them from. What is left
// out of a node, and why a node gives no shape, is a line of its own (SKIP, WARNING, ERROR).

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
#include "../pipeline_max_export_common/xref_resolve.h"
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
#include "../pipeline_max_export_common/tool_args.h"
#include "../pipeline_max_export_common/tool_contracts.h"
#include "../nel_gltf/mesh_shape_build.h"
#include "shape_compare.h"

#include "../pipeline_max/builtin/scene_impl.h"
#include "../pipeline_max/builtin/i_node.h"
#include "../pipeline_max/builtin/control_keyframer.h"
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
// --frame: the scene is read at this frame instead of the frame it was saved at
static bool s_FrameGiven = false;
static uint32 s_GivenFrame = 0;

// ---------------------------------------------------------------------------------------------

// Anonymous namespace: the glTF writer (PMB_SHAPE_NO_MAIN) compiles this file into a binary
// whose own main.cpp defines a DIFFERENT file-scope SExportStats — internal linkage keeps the
// two types (and their implicitly-inline members) from ODR-colliding across the TUs.
namespace {

struct SExportStats
{
	uint Exported;
	uint AnimExported;
	/// The light map scene written (0 or 1)
	uint LmScenes;
	MAXSHAPE::SBuildStats Build; // skipped nodes per reason
	SExportStats()
	    : Exported(0)
	    , AnimExported(0)
	    , LmScenes(0)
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
	else if (reason == "value-at-time")
		text = std::string("a value it is made of is not read at ") + (s_FrameGiven ? "the given frame" : "the time of the file");
	else if (!reason.empty())
		text = "its mesh is not built (" + reason + ")";
	else
		text = "its build gave none";
	if (!warnings.empty())
	{
		text += " (";
		for (size_t i = 0; i < warnings.size(); ++i)
			text += (i ? ", " : "") + (warnings[i].compare(0, 5, "time:") == 0 ? warnings[i].substr(5) : warnings[i]);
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
	if (!preloaded && s_FrameGiven && !PMAXLOAD::giveFrame(*lmLocal.Scene, s_GivenFrame, maxPath))
	{
		freeLoadedMax(lmLocal);
		return 1;
	}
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
		// A shape file that several nodes write: an asset authoring fault, said once for the scene (each shape is written,
		// the file holds the last; the export process of the modelling program does not write a shape over a file newer
		// than the .max file, so its file holds the first)
		std::vector<MAXSHAPE::SShapeFileWriters> several;
		MAXSHAPE::shapeFilesOfSeveralNodes(nodes, several);
		for (size_t i = 0; i < several.size(); ++i)
		{
			std::string names;
			for (size_t n = 0; n < several[i].Nodes.size(); ++n)
				names += (n ? ", '" : "'") + several[i].Nodes[n] + "'";
			fprintf(stderr, "ASSET ERROR: the shape '%s' of %s is written by %u nodes (%s): which of their shapes the folder keeps depends on the order of the export (this export leaves the last one's, the export process of the reference the first one's); give each node a name of its own\n",
			    several[i].File.c_str(), maxPath.c_str(), (uint)several[i].Nodes.size(), names.c_str());
		}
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

		// The XRef objects of the node (XREFRESOLVE): one whose source is not found is an error of the run, as the file
		// holds no copy of the object the export plugin reads from that source (the node gives no shape, no light and
		// no occluder here); a source found by the rule the reference shows for a name several nodes have is said
		{
			std::string xrefError;
			std::vector<std::string> xrefWarnings;
			const bool xrefRead = XREFRESOLVE::checkXRefsOf(node, xrefError, xrefWarnings);
			if (!lmOnly)
			{
				for (size_t w = 0; w < xrefWarnings.size(); ++w)
					fprintf(stderr, "WARNING: %s\n", xrefWarnings[w].c_str());
				if (!xrefRead)
				{
					fprintf(stderr, "ERROR: %s; nothing of the node is exported\n", xrefError.c_str());
					ret = 1;
				}
			}
			if (!xrefRead)
				continue;
		}

		// Geometry or shape, through the shared standalone-node selection gate (scene_lib: Bip
		// parts, special classes, accelerators, DONOTEXPORT/COLLISION flags), not a LOD slave
		if (!MAXSHAPE::shapeProcessExportsNode(node, nodes))
			continue;

		// Coarse mesh in the LOD set?
		bool haveCoarse = MAXSHAPE::nodeHasCoarseLod(node, nodes);

		// The shape file is named after the node: a name that cannot name a file in the output folder is an error of
		// the node (the lightmap scene of the glTF writer names no file)
		const std::string shapeFile = NLMISC::toLowerAscii(name) + TOOLCONTRACTS::ShapeExtension;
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

		// The one shared .shape serializer (nel_gltf/shape_export_bytes.cpp): through a temporary file,
		// for the save of CMeshMRMGeom that seeks back and forward, as it says there.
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
	// replicates the reference flow: the shape export script selects the ROOT-level geometry nodes
	// that are no particle system and no accelerator (its isCastShadow), and CRTWorld::addNode then
	// keeps of them the meshes that are no zone and no accelerator and whose node casts shadows
	// (bExcludeNonSelected=true in the batch export).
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
				++stats.LmScenes;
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
			if (!NLMISC::CFile::isUsableFileName(name + TOOLCONTRACTS::AnimExtension, &unusable))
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
			std::string animPath = animDir + "/" + name + TOOLCONTRACTS::AnimExtension; // raw node name, like the reference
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
// Dump modes of the standalone tool (the compare mode is in shape_compare)

#ifndef PMB_SHAPE_NO_MAIN

// Dump a loaded skinned shape's bone names + per-vertex SkinWeights (CMeshMRM and CMeshMRMSkinned
// both expose getSkinWeights()/getBonesName()). Used to validate the Physique decode (the bone of each
// link, the four highest weights divided by their sum) field-by-field against the reference .shape before
// committing to the full build path.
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
	NL3D::IShape *shape = SHAPECOMPARE::loadShapeFile(path);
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
	NL3D::IShape *shape = SHAPECOMPARE::loadShapeFile(path);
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

#endif /* !PMB_SHAPE_NO_MAIN */

// ---------------------------------------------------------------------------------------------

/** Shared flow for the glTF writer (compiled in with PMB_SHAPE_NO_MAIN): run the shape
 *	exporter's whole per-file flow in lightmap-scene-only mode over the caller's already-parsed
 *	scene and return the .lmscene bytes — byte-identical to a direct
 *	`pipeline_max_export_shape --lm-scene` run on the same file. The caller owns process-wide
 *	setup (registerSerial3d, database root). Returns 1 with bytes,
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
static const char *const s_Tool = "pipeline_max_export_shape";
// The options of the tool that take a value (an option given without it is a usage error that names it)
static const char *const s_ValueOptions[] = { "--db", "--path-alias", "--coarse-out", "--anim-out", "--lm-scene", "--frame", "--dump-skin",
	"--dump-mesh", NULL };

static void usage(FILE *f)
{
	fprintf(f, "usage: pipeline_max_export_shape [--db <graphics-root>] [--path-alias <prefix>=<root>] [--coarse-out <dir>] [--anim-out <dir>]\n");
	fprintf(f, "                                 [--lm-scene <dir>] [--no-lighting] [--frame <n>] [-v | --verbose] <input.max> <outdir>\n");
	fprintf(f, "       pipeline_max_export_shape --compare | --compare-mapext-mask | --compare-lightmap-mask <a.shape> <b.shape>\n");
	fprintf(f, "       pipeline_max_export_shape --dump-skin <a.shape> | --dump-mesh <a.shape>\n");
	fprintf(f, "       pipeline_max_export_shape --help\n");
	fprintf(f, "--db: the graphics folder the XRef objects and the textures are found in (default: the folder 'graphics' beside the\n");
	fprintf(f, "        '.nel' folder above the input)\n");
	fprintf(f, "--path-alias: a folder of other paths of the files (an XRef source authored under P:\\old_graphics: P:\\old_graphics=<root>)\n");
	fprintf(f, "--coarse-out: the folder of the shapes with a coarse mesh (default: outdir); --anim-out: the default animations of\n");
	fprintf(f, "        the nodes (none written without it); --lm-scene: the folder of the light map scene of the file\n");
	fprintf(f, "--compare: compare two shapes (exit code 0 when they match); --compare-mapext-mask and --compare-lightmap-mask\n");
	fprintf(f, "        leave out what the mapping extender and the light map computation change\n");
	fprintf(f, "--dump-skin, --dump-mesh: what a shape holds\n");
	fprintf(f, "%s", TOOLARGS::exitCodesHelp(false));
	fprintf(f, "%s", PMAXLOAD::FrameOptionHelp);
}

static int exportMain(int argc, char **argv)
{
	// the arguments in UTF-8, whatever the code page of the system: the editor gives paths in any script
	NLMISC::CUtf8Arguments utf8Arguments(argc, argv);
	NLMISC::CApplicationContext appContext;
	NL3D::registerSerial3d();

	std::string input, outDir, outDirCoarse, animDir, dbRoot, lmSceneDir;
	bool exportLighting = true;
	std::vector<std::string> compareArgs;
	SHAPECOMPARE::TMask compareMask = SHAPECOMPARE::MaskNone;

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
		else if (arg == "--compare" || arg == "--compare-mapext-mask" || arg == "--compare-lightmap-mask")
		{
			// Compare with the lightmap-mask: skip fields/paths the calc-lm phase modifies. See
			// SHAPECOMPARE::MaskLightmap. Same argv form as --compare.
			if (arg == "--compare-mapext-mask")
				compareMask = SHAPECOMPARE::MaskMapExt;
			else if (arg == "--compare-lightmap-mask")
				compareMask = SHAPECOMPARE::MaskLightmap;
			// the two shape files, the rest of the arguments
			if (TOOLARGS::refusedAfterOptions(s_Tool, argc, argv, i + 1, 2))
				return TOOLARGS::ExitUsage;
			if (argc - (i + 1) < 2)
			{
				fprintf(stderr, "ERROR: the option '%s' is given without the two shape files it takes (%s --help lists what it takes)\n", arg.c_str(), s_Tool);
				return TOOLARGS::ExitUsage;
			}
			compareArgs.push_back(argv[i + 1]);
			compareArgs.push_back(argv[i + 2]);
			break;
		}
		else if ((arg == "--dump-skin" || arg == "--dump-mesh") && i + 1 < argc)
		{
			if (i + 2 < argc)
			{
				TOOLARGS::sayUnexpected(s_Tool, argv[i + 2]);
				return TOOLARGS::ExitUsage;
			}
			return arg == "--dump-skin" ? dumpSkin(argv[i + 1]) : dumpMesh(argv[i + 1]);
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

	if (!compareArgs.empty())
	{
		std::string output;
		const int result = SHAPECOMPARE::compareShapeFiles(compareArgs[0], compareArgs[1], compareMask, output);
		fputs(output.c_str(), stdout);
		return result;
	}

	if (input.empty() || outDir.empty())
	{
		usage(stderr);
		return TOOLARGS::ExitUsage;
	}
	// the path in any spelling of the system: the name of the file, which names its light map scene, follows the last
	// separator
	input = TOOLARGS::inputPath(input);
	if (outDirCoarse.empty())
		outDirCoarse = outDir;

	setDatabaseRoot(dbRoot);
	// without --db, the root by the rule of the tools (DBPATH::deduceRoot); a path that gives none is said at the first
	// use of the root, which fails the run
	if (dbRoot.empty())
		DBPATH::setRootFromInput(input);

	SExportStats stats;
	int ret = exportFile(input, outDir, outDirCoarse, animDir, lmSceneDir, exportLighting, stats);
	printf("EXPORTED %u shapes, %u skipped, %u anims\n", stats.Exported, stats.Build.Skipped, stats.AnimExported);
	for (std::map<std::string, uint>::iterator it = stats.Build.SkipReasons.begin(); it != stats.Build.SkipReasons.end(); ++it)
		printf("SKIPCLASS %s %u\n", it->first.c_str(), it->second);
	// a run that wrote nothing, and whose errors do not say why (the build pipeline takes its exit code 0)
	if (ret == 0 && stats.Exported == 0 && stats.AnimExported == 0 && stats.LmScenes == 0)
		printf("Nothing to export in %s: no node of the scene is one the shape export takes\n", input.c_str());
	return ret;
}
// A value of the scene that the file does not give at the time it was saved at fails the run with its error, which names the
// controller and the time, and the node where the reader knows it (PIPELINE::MAX::BUILTIN::EValueAtTime), rather than an
// output made of a value of another time
int main(int argc, char **argv)
{
	try
	{
		const int rc = exportMain(argc, argv);
		// a use of the database root the path of the input gives none of, said with its line, fails the run
		return rc == 0 && DBPATH::missingRootNeeded() ? 1 : rc;
	}
	catch (const PIPELINE::MAX::BUILTIN::EValueAtTime &e)
	{
		fprintf(stderr, "ERROR: %s; nothing more of the file is written\n", e.what());
		return 1;
	}
}

#endif /* !PMB_SHAPE_NO_MAIN */

/* end of file */
