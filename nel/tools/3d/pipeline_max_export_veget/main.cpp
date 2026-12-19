/**
 * \file main.cpp
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 4.7 (1M context)
 */
// Vegetable export: .max -> .veget, replicating the NelExportVegetable path of the export
// plugin (build_gamedata processes/veget) without the modelling program.
//
// The veget export script (processes/veget/maxscript/veget_export.ms::isToBeExported) iterates
// $geometry, keeps only scene-root nodes (parent == undefined) that aren't "Bip01", filters out
// nel_ps and DONOTEXPORT flagged nodes, and emits one .veget per node whose
// NEL3D_APPDATA_VEGETABLE appdata == "1". Per node: NelExportVegetable
// (nel_export/nel_export_export.cpp) -> CExportNel::buildVegetableShape
// (nel_mesh_lib/export_vegetable.cpp): convert to TriObject, build the CMeshBase / CMesh via the
// shared mesh_build/material_build/mesh_eval paths (same infrastructure the shape exporter uses),
// verify the mesh has UV1 + exactly one matrix block + one render pass, then copy the VB + PB
// into a CVegetableShapeBuild along with a fixed set of vegetable appdata flags
// (VEGETABLE_ALPHA_BLEND / VEGETABLE_ALPHA_BLEND_ON_LIGHTED / VEGETABLE_ALPHA_BLEND_OFF_LIGHTED /
// VEGETABLE_ALPHA_BLEND_OFF_DOUBLE_SIDED / VEGETABLE_FORCE_BEST_SIDED_LIGHTING, plus BEND_FACTOR
// and BEND_CENTER), and CVegetableShape::build. Serialize via `CVegetableShape::serial`.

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
#include <nel/misc/path.h>

#include <nel/3d/vertex_buffer.h>
#include <nel/3d/index_buffer.h>
#include <nel/3d/mesh.h>
#include <nel/3d/register_3d.h>
#include <nel/3d/vegetable_shape.h>
#include <nel/misc/mem_stream.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../pipeline_max_export_shape/scene_lib.h"
#include "../pipeline_max_export_shape/mesh_eval.h"
#include "../pipeline_max_export_shape/material_build.h"
#include "../pipeline_max_export_shape/mesh_build.h"
#include "../pipeline_max_export_common/db_path.h"
#include "../pipeline_max_export_common/xref_resolve.h"
#include "../pipeline_max_export_common/max_scene.h"
#include "../pipeline_max/builtin/control_keyframer.h"
#include "../pipeline_max_export_common/export_ids.h"
#include "../pipeline_max_export_common/node_props.h"
#include "../pipeline_max_export_common/tool_args.h"
#include "../pipeline_max_export_common/tool_contracts.h"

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

// NeL vegetable appdata sub-ids: pipeline_max_export_common/export_ids.h. (A former local
// NEL3D_APPDATA_CHARACTER_LOD define here carried a wrong id — 1423062634 is
// REMANENCE_SHIFTING_TEXTURE — but was never used; the veget export script's isToBeExported
// filters on nel_ps / DONOTEXPORT / VEGETABLE only.)

// Windows tri-state checkbox constants (BST_UNCHECKED=0, BST_CHECKED=1) — the reference impl
// mixes 0/1/2 semantics via getScriptAppData integer comparisons; reproduce the same values.
#define VEG_BST_UNCHECKED 0
#define VEG_BST_CHECKED 1

// PS class part-A id (skip nel_ps nodes)

static bool g_verbose = false;

// ---------------------------------------------------------------------------------------------

// Is this node a scene-root geometry node eligible for vegetable export?
static bool isToBeExported(INode &node)
{
	// Root only: parent must be the scene root (not a CNodeImpl)
	CNodeImpl *n = dynamic_cast<CNodeImpl *>(&node);
	if (!n) return false;
	INode *p = n->parent();
	if (p && dynamic_cast<CNodeImpl *>(p))
		return false; // has a non-root parent

	std::string name = nodeName(node);
	if (name == "Bip01") return false;

	std::vector<CSceneClass *> mods;
	CSceneClass *base = baseObjectOf(node, &mods, nullptr);
	if (!base) return false;

	// The export script takes the nodes of the scene's geometry (for node in geometry), those whose object is geometry
	// as the modifiers of the node leave it: a helper, a shape, a light or a camera without modifiers flagged as a
	// vegetable is no node of it. One with modifiers stays taken, as a modifier can make geometry of it (Edit Mesh on a
	// shape), and its build reads it or says it does not.
	if (base->classDesc()->superClassId() != SCLASS_GEOMOBJECT && mods.empty())
		return false;

	// Skip nel_ps
	NLMISC::CClassId cid = base->classDesc()->classId();
	if (cid.a() == CLASSID_PARTA_NEL_PS)
		return false;

	// The export script takes the nodes whose Vegetable entry is 1
	if (!NODEPROPS::nodePropBool(n, NLSCENEPROPS::Vegetable)) return false;

	// A node flagged not to export gives no product (the script tests it before the Vegetable entry)
	if (NODEPROPS::nodePropBool(n, NLSCENEPROPS::DontExport))
		return false;

	return true;
}

// Build a CVegetableShape from a node — the mesh path stays common with the shape exporter
// (same evalNodeMesh + buildMeshInterface); vegetables just add appdata flags on top and enforce
// the 1-matblock/1-rdrpass/UV1 constraint that CVegetableShapeBuild requires.
static bool buildVegetableShape(INode &node, SNodeTMCache &tmCache, NL3D::CVegetableShape &out,
                                bool exportLighting)
{
	CNodeImpl *n = dynamic_cast<CNodeImpl *>(&node);
	std::string name = nodeName(node);

	// Base mesh (materials, transform)
	Matrix3M localTM = getLocalMatrix(node, tmCache);
	SMaxMeshBaseBuild maxBaseBuild;
	NL3D::CMeshBase::CMeshBaseBuild buildBaseMesh;
	buildBaseMeshInterface(buildBaseMesh, maxBaseBuild, node, tmCache, localTM, exportLighting);

	// Mesh eval
	SEvalMesh evalMesh;
	std::vector<std::string> warnings;
	if (!evalNodeMesh(node, evalMesh, &warnings))
	{
		fprintf(stderr, "ERROR: veget '%s' mesh eval failed\n", name.c_str());
		return false;
	}
	NL3D::CMesh::CMeshBuild buildMesh;
	buildMeshInterface(evalMesh, buildMesh, buildBaseMesh, maxBaseBuild, node, tmCache);

	// Verify UV1 present (reference outputs error message + returns false without a UV1)
	if ((buildMesh.VertexFlags & NL3D::CVertexBuffer::TexCoord0Flag) == 0)
	{
		fprintf(stderr, "ERROR: veget '%s' needs UV1 coordinates\n", name.c_str());
		return false;
	}

	// Build a plain CMesh so we can inspect matrix blocks / rdrpass counts / VB / PB
	NL3D::CMesh mesh;
	mesh.build(buildBaseMesh, buildMesh);

	if (mesh.getNbMatrixBlock() != 1)
	{
		fprintf(stderr, "ERROR: veget '%s' must have exactly 1 matrix block (has %u)\n",
		        name.c_str(), mesh.getNbMatrixBlock());
		return false;
	}
	if (mesh.getNbRdrPass(0) != 1)
	{
		fprintf(stderr, "ERROR: veget '%s' must have exactly 1 render pass (has %u)\n",
		        name.c_str(), mesh.getNbRdrPass(0));
		return false;
	}

	// Fill the veget build
	NL3D::CVegetableShapeBuild vegetableBuild;
	vegetableBuild.VB = mesh.getVertexBuffer();
	vegetableBuild.PB = mesh.getRdrPassPrimitiveBlock(0, 0);

	// AlphaBlend — reference: `getScriptAppData(node, NEL3D_APPDATA_VEGETABLE_ALPHA_BLEND, 0) == 0`
	// means AlphaBlend TRUE. The default when the appdata is missing is 0 (== 0 → true).
	vegetableBuild.AlphaBlend = (getScriptAppDataInt(n, NEL3D_APPDATA_VEGETABLE_ALPHA_BLEND, 0) == 0);

	if (vegetableBuild.AlphaBlend)
	{
		vegetableBuild.PreComputeLighting = true;
		vegetableBuild.DoubleSided = true;
		vegetableBuild.Lighted = (getScriptAppDataInt(n, NEL3D_APPDATA_VEGETABLE_ALPHA_BLEND_ON_LIGHTED, 0) == 0);
	}
	else
	{
		// Lighted ?
		vegetableBuild.Lighted = (getScriptAppDataInt(n, NEL3D_APPDATA_VEGETABLE_ALPHA_BLEND_OFF_LIGHTED, 0) != 2);
		// PreComputeLighting ?
		vegetableBuild.PreComputeLighting = (getScriptAppDataInt(n, NEL3D_APPDATA_VEGETABLE_ALPHA_BLEND_OFF_LIGHTED, 0) == 0);
		// DoubleSided ?
		vegetableBuild.DoubleSided = (getScriptAppDataInt(n, NEL3D_APPDATA_VEGETABLE_ALPHA_BLEND_OFF_DOUBLE_SIDED, 0) != VEG_BST_UNCHECKED);
	}

	if (vegetableBuild.PreComputeLighting)
	{
		vegetableBuild.BestSidedPreComputeLighting = (getScriptAppDataInt(n, NEL3D_APPDATA_VEGETABLE_FORCE_BEST_SIDED_LIGHTING, 0) != VEG_BST_UNCHECKED);
	}

	// Max bend weight — default 1.0f. Reference reads as int-into-float via getScriptAppData;
	// the appdata value is stored as a float on the node.
	vegetableBuild.MaxBendWeight = getScriptAppDataFloat(n, NEL3D_APPDATA_BEND_FACTOR, NEL3D_APPDATA_BEND_FACTOR_DEFAULT);

	// BendCenter mode
	int bcm = getScriptAppDataInt(n, NEL3D_APPDATA_BEND_CENTER, 0);
	vegetableBuild.BendCenterMode = (NL3D::CVegetableShapeBuild::TBendCenterMode)bcm;

	out.build(vegetableBuild);
	return true;
}

// ---------------------------------------------------------------------------------------------
// Per-file export — the whole-file flow shared by the standalone tool and the max2gltf writer
// (PMB_VEGET_NO_MAIN + nel_vegets blob list): one code path, the blob and the tool's files
// cannot drift.

int pmbExportVegetsForGltf(PMAXLOAD::SLoadedMax &lm, bool exportLighting,
                           std::vector<std::pair<std::string, std::vector<uint8> > > &out,
                           uint &skipped)
{
	CSceneClassContainer *ssc = lm.Scene->container();
	SNodeTMCache tmCache;
	tmCache.SceneRoot = nullptr;

	std::vector<INode *> allNodes;
	for (CStorageContainer::TStorageObjectConstIt it = ssc->chunks().begin(); it != ssc->chunks().end(); ++it)
	{
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(it->second);
		if (!node) continue;
		allNodes.push_back(node);
	}

	for (uint i = 0; i < allNodes.size(); ++i)
	{
		INode &node = *allNodes[i];
		// A node flagged as a vegetable whose XRef object's source is not found (XREFRESOLVE): the file holds no copy of
		// the object the export plugin reads from that source, so its vegetable is not built
		std::string xrefError;
		std::vector<std::string> xrefWarnings;
		if (!XREFRESOLVE::checkXRefsOf(node, xrefError, xrefWarnings))
		{
			CNodeImpl *n = dynamic_cast<CNodeImpl *>(&node);
			if (n && NODEPROPS::nodePropBool(n, NLSCENEPROPS::Vegetable) && !NODEPROPS::nodePropBool(n, NLSCENEPROPS::DontExport))
			{
				fprintf(stderr, "ERROR: %s; its vegetable is not built\n", xrefError.c_str());
				++skipped;
			}
			continue;
		}
		if (!isToBeExported(node))
			continue;
		for (size_t w = 0; w < xrefWarnings.size(); ++w)
			fprintf(stderr, "WARNING: %s\n", xrefWarnings[w].c_str());

		std::string name = nodeName(node);

		try
		{
			NL3D::CVegetableShape shape;
			if (!buildVegetableShape(node, tmCache, shape, exportLighting))
			{
				++skipped;
				continue;
			}

			NLMISC::CMemStream ms;
			shape.serial(ms);
			out.push_back(std::make_pair(name,
				std::vector<uint8>(ms.buffer(), ms.buffer() + ms.length())));
			if (g_verbose)
				printf("OK %s.veget\n", name.c_str());
		}
		catch (const NLMISC::Exception &e)
		{
			fprintf(stderr, "ERROR: veget serialization failed for %s: %s\n", name.c_str(), e.what());
			++skipped;
		}
	}

	return 0;
}

// ---------------------------------------------------------------------------------------------

#ifndef PMB_VEGET_NO_MAIN
static const char *const s_Tool = "pipeline_max_export_veget";
// The options of the tool that take a value (an option given without it is a usage error that names it)
static const char *const s_ValueOptions[] = { "--frame", "--db", "--path-alias", NULL };

static void usage(FILE *f)
{
	fprintf(f, "usage: pipeline_max_export_veget [--db <graphics-root>] [--path-alias <prefix>=<root>] [--no-lighting] [--frame <n>]\n");
	fprintf(f, "                                 [-v | --verbose] <input.max> <outdir>\n");
	fprintf(f, "       pipeline_max_export_veget --help\n");
	fprintf(f, "%s", TOOLARGS::exitCodesHelp(false));
	fprintf(f, "%s", PMAXLOAD::FrameOptionHelp);
}

static int exportMain(int argc, char **argv)
{
	// the arguments in UTF-8, whatever the code page of the system: the editor gives paths in any script
	NLMISC::CUtf8Arguments utf8Arguments(argc, argv);
	NLMISC::CApplicationContext appContext;
	NL3D::registerSerial3d();

	std::string input, outDir, dbRoot;
	bool exportLighting = true;
	bool frameGiven = false;
	uint32 givenFrame = 0;

	for (int i = 1; i < argc; ++i)
	{
		std::string arg = argv[i];
		if (arg == "--verbose" || arg == "-v")
			g_verbose = true;
		else if (arg == "--frame" && i + 1 < argc)
		{
			std::string why;
			if (!PMAXLOAD::parseFrameOption(argv[++i], givenFrame, why))
			{
				fprintf(stderr, "%s\n", why.c_str());
				return TOOLARGS::ExitUsage;
			}
			frameGiven = true;
		}
		else if (arg == "--db" && i + 1 < argc)
			dbRoot = argv[++i];
		else if (arg == "--path-alias" && i + 1 < argc)
		{
			std::string kv = argv[++i];
			std::string::size_type eq = kv.find('=');
			if (eq == std::string::npos)
				fprintf(stderr, "WARNING: --path-alias expects <prefix>=<root>, got '%s'\n", kv.c_str());
			else
				DBPATH::addAlias(kv.substr(0, eq), kv.substr(eq + 1));
		}
		else if (arg == "--no-lighting")
			exportLighting = false;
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

	setDatabaseRoot(dbRoot);
	// without --db, the root by the rule of the tools (DBPATH::deduceRoot); a path that gives none is said at the first
	// use of the root, which fails the run
	if (dbRoot.empty())
		DBPATH::setRootFromInput(input);

	uint skipped = 0;
	std::vector<std::pair<std::string, std::vector<uint8> > > files;
	PMAXLOAD::SLoadedMax lm;
	if (!PMAXLOAD::loadMaxFile(input, lm))
		return 1;
	if (frameGiven && !PMAXLOAD::giveFrame(*lm.Scene, givenFrame, input))
		return 1;
	// The warnings about its materials name the file
	MATBUILD::setMessageSource(input);
	int ret = pmbExportVegetsForGltf(lm, exportLighting, files, skipped);
	// a node flagged as a vegetable whose file is not built (its error line says why) fails the run once the files of the
	// others are written (exit code 1, an error); the flow itself returns 0 then and counts them, as the glTF writer keeps
	// the vegetables that were built and fails its run as well
	if (skipped != 0)
		ret = 1;
	for (size_t i = 0; i < files.size(); ++i)
	{
		// the file is named after the node: a name that cannot name a file in the output folder is the node's error
		std::string unusable;
		if (!NLMISC::CFile::isUsableFileName(files[i].first + TOOLCONTRACTS::VegetExtension, &unusable))
		{
			fprintf(stderr, "ERROR: veget '%s': its name cannot name its file (%s): rename the node\n", files[i].first.c_str(), unusable.c_str());
			++skipped;
			// the run fails once the other files are written (exit code 1, an error)
			ret = 1;
			continue;
		}
		std::string outPath = outDir + "/" + files[i].first + TOOLCONTRACTS::VegetExtension;
		// a file that is not written fails the run once the others are written
		NLMISC::COFile file;
		if (!file.open(outPath))
		{
			fprintf(stderr, "ERROR: cannot open %s for writing\n", outPath.c_str());
			++skipped;
			ret = 1;
			continue;
		}
		try
		{
			file.serialBuffer(&files[i].second[0], (uint)files[i].second.size());
			if (!file.close())
			{
				fprintf(stderr, "ERROR: %s is not written completely\n", outPath.c_str());
				++skipped;
				ret = 1;
			}
		}
		catch (const NLMISC::Exception &e)
		{
			fprintf(stderr, "ERROR: write failed for %s: %s\n", outPath.c_str(), e.what());
			++skipped;
			ret = 1;
		}
	}
	printf("EXPORTED %u vegets, %u skipped\n", (uint)files.size(), skipped);
	// a run that wrote nothing, and whose errors do not say why (its exit code is 0, as the build pipeline takes it)
	if (ret == 0 && files.empty())
		printf("Nothing to export in %s: no node at the top of the scene is flagged as a vegetable\n", input.c_str());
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

#endif /* PMB_VEGET_NO_MAIN */

/* end of file */
