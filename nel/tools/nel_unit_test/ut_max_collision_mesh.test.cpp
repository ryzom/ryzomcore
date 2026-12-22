/**
 * \file ut_max_collision_mesh.test.cpp
 * \brief The meshes of the splines the collision nodes of ligo bricks are made of, against what the modelling program
 * recorded of them (the vertex and face counts an Edit Mesh keeps of the mesh it was made on), and the collision meshes
 * the collision export makes of ligo bricks, against the reference collision meshes (their values as constants). Files
 * of the graphics folder (NEL_GRAPHICS_DIR, skipped without it); and the material ids and the hidden edges of the faces of
 * the primitives of the test scene, against the editable meshes the program made of such primitives there; and a mesh
 * given to a node in place of its object (pipeline_max_node_mesh), read by the collision export and the shape export.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 * \author Claude Opus 5.6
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

#include <gtest/gtest.h>

#include <nel/misc/types_nl.h>
#include <nel/misc/algo.h>
#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/mem_stream.h>
#include <nel/misc/path.h>
#include <nel/misc/ucstring.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "ut_max_edit_copy.h"
#include "ut_pipeline_scratch.h"
#include "../3d/pipeline_max/scene.h"
#include "../3d/pipeline_max/builtin/node_impl.h"
#include "../3d/pipeline_max/builtin/derived_object.h"
#include "../3d/pipeline_max_export_common/max_load.h"
#include "../3d/pipeline_max_export_common/edit_mesh_mod.h"
#include "../3d/pipeline_max_export_common/spline_shape.h"
#include "../3d/pipeline_max_export_common/spline_mesh.h"
#include "../3d/pipeline_max_export_common/db_path.h"
#include "../3d/pipeline_max_export_common/parametric_mesh.h"
#include "../3d/pipeline_max_export_shape/mesh_eval.h"
#include "../3d/pipeline_max/builtin/geom_object.h"
#include "../3d/pipeline_max/builtin/param_block.h"
#include "../3d/pipeline_max/builtin/storage/app_data.h"
#include "../3d/pipeline_max/builtin/storage/geom_buffers.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;

namespace {

/// The graphics folder with a closing slash, empty when NEL_GRAPHICS_DIR is not set
std::string graphicsFolder()
{
	const char *graphics = getenv("NEL_GRAPHICS_DIR");
	return graphics && *graphics ? NLMISC::CPath::standardizePath(graphics, true) : std::string();
}

uint32 toBits(float f)
{
	uint32 bits;
	memcpy(&bits, &f, sizeof(bits));
	return bits;
}

/// The mesh of the spline at the bottom of a node's modifiers, and the vertex and face counts the lowest Edit Mesh of
/// the node recorded of the mesh it was made on
struct SSplineUnderEditMesh
{
	SPLINEMESH::SSplineMesh Mesh;
	uint32 RecordedVerts = 0;
	uint32 RecordedFaces = 0;
};

/// Reads the node of the file (relative to the graphics folder); false with the reason
bool splineUnderEditMesh(const std::string &file, const std::string &nodeName, SSplineUnderEditMesh &out, std::string &why)
{
	PMAXLOAD::SLoadedMax *lm = PMAXLOAD::loadMaxFileCached(graphicsFolder() + file);
	if (!lm || !lm->Scene)
	{
		why = file + " does not load";
		return false;
	}
	CSceneClassContainer *ssc = lm->Scene->container();
	CNodeImpl *node = nullptr;
	for (CStorageContainer::TStorageObjectConstIt it = ssc->chunks().begin(); it != ssc->chunks().end() && !node; ++it)
	{
		CNodeImpl *n = dynamic_cast<CNodeImpl *>(it->second);
		if (n && ucstring(n->userName()).toUtf8() == nodeName)
			node = n;
	}
	if (!node)
	{
		why = file + " has no node " + nodeName;
		return false;
	}
	// the modifiers from the top; the last Edit Mesh met is the lowest
	CStorageContainer *lowestEditMesh = nullptr;
	CSceneClass *obj = dynamic_cast<CSceneClass *>(node->getReference(1));
	while (CDerivedObject *derived = dynamic_cast<CDerivedObject *>(obj))
	{
		for (uint m = 0; m < derived->modifierCount(); ++m)
			if (derived->modifier(m)->classDesc()->classId() == NLMISC::CClassId(0x00000050, 0x00000000))
				lowestEditMesh = derived->modApp(m);
		obj = derived->baseObject();
	}
	SPLINESHAPE::SShape shape;
	if (!obj || !SPLINESHAPE::decodeShapeObject(obj, shape))
	{
		why = nodeName + " is not a spline under its modifiers";
		return false;
	}
	EDITMESH::SEdits edits;
	if (!lowestEditMesh || !EDITMESH::readModApp(lowestEditMesh, edits) || !edits.HasInputCounts)
	{
		why = nodeName + " has no Edit Mesh that recorded the counts of its mesh";
		return false;
	}
	out.RecordedVerts = edits.InputVertCount;
	out.RecordedFaces = edits.InputFaceCount;
	if (!SPLINEMESH::buildSplineMesh(shape, shape.HaveSteps ? shape.Steps : 0, true, false, out.Mesh))
	{
		why = "the mesh of the spline of " + nodeName + " is not built";
		return false;
	}
	return true;
}

} // namespace

// The mesh of a spline of five curves (an open one first, then four closed ones apart from each other) has the points
// of every curve as vertices and a cap of each closed curve: the 81 vertices and 62 faces the program's Edit Mesh over
// it recorded (the collision node Ruine_Matis_COL01 of the brick zonematerial-foret-ruines_newbieland)
TEST(CUTMaxCollisionMesh, TheMeshOfASplineHasThePointsOfEveryCurveAndACapOfEachClosedOne)
{
	if (graphicsFolder().empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	SSplineUnderEditMesh s;
	std::string why;
	ASSERT_TRUE(splineUnderEditMesh("landscape/ligo/jungle/max/zonematerial-foret-ruines_newbieland.max", "Ruine_Matis_COL01", s, why)) << why;
	EXPECT_EQ(81u, s.RecordedVerts);
	EXPECT_EQ(62u, s.RecordedFaces);
	EXPECT_EQ(s.RecordedVerts, s.Mesh.Verts.size());
	EXPECT_EQ(s.RecordedFaces, s.Mesh.Faces.size());
	EXPECT_EQ(0u, s.Mesh.NestedCurves);
}

// A closed curve inside another one is a hole of the program's cap, which is not built: it is said
// (SSplineMesh::NestedCurves), and the program's count of faces (one cap of 72 vertices with a hole: 72 faces) is not
// reached (the collision node zo_mairie_col_ext of the zorai town hall)
TEST(CUTMaxCollisionMesh, ACurveInsideAnotherIsSaid)
{
	if (graphicsFolder().empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	SSplineUnderEditMesh s;
	std::string why;
	ASSERT_TRUE(splineUnderEditMesh("stuff/zorai/decors/constructions/zo_cn_mairie.max", "zo_mairie_col_ext", s, why)) << why;
	EXPECT_EQ(72u, s.RecordedVerts);
	EXPECT_EQ(72u, s.RecordedFaces);
	EXPECT_EQ(1u, s.Mesh.NestedCurves);
	EXPECT_EQ(s.RecordedVerts, s.Mesh.Verts.size());
	EXPECT_NE(s.RecordedFaces, s.Mesh.Faces.size());
}

// A curve segment between two corner knots is straight and has no steps: the spline of 39 corner knots (nine segments
// of curve type, the shape's steps 6) and two open curves of two knots each is converted to the 43 vertices and 37
// faces the program's Edit Mesh over it recorded (the collision node ma_com_col_ext of the matis shop)
TEST(CUTMaxCollisionMesh, ASegmentBetweenTwoCornerKnotsHasNoSteps)
{
	if (graphicsFolder().empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	SSplineUnderEditMesh s;
	std::string why;
	ASSERT_TRUE(splineUnderEditMesh("stuff/matis/decors/constructions/module-commerce/ma_module_commerce04.max", "ma_com_col_ext", s, why)) << why;
	EXPECT_EQ(43u, s.RecordedVerts);
	EXPECT_EQ(37u, s.RecordedFaces);
	EXPECT_EQ(s.RecordedVerts, s.Mesh.Verts.size());
	EXPECT_EQ(s.RecordedFaces, s.Mesh.Faces.size());
}

#ifdef PMB_CMB_EXPORTER
namespace {

// The collision mesh fy_module_village_nb_01 of the brick landscape/ligo/desert/max/zonematerial-desert-nb01.max as the
// reference holds it: its 52 vertices bit for bit (the 37 first ones those of fy_module_col_nb01, an XRef object of the
// node Shape01 of stuff/fyros/decors/constructions/village_nb/fy_cn_module.max, a spline of one closed curve running
// clockwise under an Edit Mesh that moves 35 of its vertices), and its 49 faces
// clang-format off
const uint32 s_ModuleVerts[][3] = {
	{ 0x42b249bau, 0x425f4bc1u, 0x427b60e9u },
	{ 0x42b2166du, 0x425cbea6u, 0x427b5b93u },
	{ 0x42ae84deu, 0x4253199eu, 0x427b5b93u },
	{ 0x42ad20f1u, 0x4251e916u, 0x427b60e9u },
	{ 0x42abc862u, 0x424ff456u, 0x427b60e9u },
	{ 0x42ad2608u, 0x424c217eu, 0x427b60e9u },
	{ 0x42ac6a16u, 0x42488b66u, 0x427b60e9u },
	{ 0x42ab94e0u, 0x4240c8b7u, 0x427b60e9u },
	{ 0x42ab4a4eu, 0x423cb5dcu, 0x427b60e9u },
	{ 0x42ab44a6u, 0x4238f51au, 0x427b60e9u },
	{ 0x42aae181u, 0x4235f213u, 0x427b60f0u },
	{ 0x42aedcfdu, 0x422a4366u, 0x427b60f2u },
	{ 0x42b48e1cu, 0x4221a1fbu, 0x427b60f0u },
	{ 0x42bcdc67u, 0x4217e266u, 0x427b60f5u },
	{ 0x42c275ccu, 0x421401fcu, 0x427b60ecu },
	{ 0x42c2d0a0u, 0x420fb38fu, 0x427b60eau },
	{ 0x42c5e226u, 0x420b26eau, 0x427b60e9u },
	{ 0x42c9ea54u, 0x420ce183u, 0x427b60e6u },
	{ 0x42cae836u, 0x4211a508u, 0x427b60ccu },
	{ 0x42cd7ae6u, 0x420f44ccu, 0x427b60b2u },
	{ 0x42dce639u, 0x4216e613u, 0x427b60c6u },
	{ 0x42dc03b2u, 0x4235f547u, 0x427b60d2u },
	{ 0x42da4005u, 0x423c355bu, 0x427b60cbu },
	{ 0x42dc3ee7u, 0x423fb78bu, 0x427b60e6u },
	{ 0x42dbd547u, 0x42478125u, 0x427b60e8u },
	{ 0x42d8bf37u, 0x424b4b72u, 0x427b60eau },
	{ 0x42d68507u, 0x424ae76bu, 0x427b60f3u },
	{ 0x42d2a152u, 0x4253ab63u, 0x427b60feu },
	{ 0x42cbdbc1u, 0x42605292u, 0x427b60fbu },
	{ 0x42c6105cu, 0x42689138u, 0x427b60ebu },
	{ 0x42bfebe8u, 0x426be78cu, 0x427b60e6u },
	{ 0x42bde3eeu, 0x426b499fu, 0x427b60e9u },
	{ 0x42bbcf1du, 0x426a1059u, 0x427b60e9u },
	{ 0x42b9e8c6u, 0x42685180u, 0x427b60e9u },
	{ 0x42b69ca8u, 0x4264a05cu, 0x427b60e9u },
	{ 0x42b59da5u, 0x4261217bu, 0x427b60e9u },
	{ 0x42b27683u, 0x4262bb1fu, 0x427b60e9u },
	{ 0x42b895c6u, 0x425045e5u, 0x427b5e72u },
	{ 0x42b096dau, 0x42500551u, 0x427b5eabu },
	{ 0x42b42b6du, 0x4259a5ddu, 0x427b5611u },
	{ 0x42b976fdu, 0x4252a385u, 0x427b5c55u },
	{ 0x42b059c0u, 0x424f6642u, 0x427b5f3au },
	{ 0x42b57172u, 0x4247d303u, 0x427b65ffu },
	{ 0x42b65fa2u, 0x424a5384u, 0x427b63c2u },
	{ 0x42b45f4au, 0x425a36c2u, 0x427b5590u },
	{ 0x42b8e6c0u, 0x424fcd71u, 0x427b5edeu },
	{ 0x42b6b09du, 0x4249db11u, 0x427b642eu },
	{ 0x42b937bau, 0x424f54fdu, 0x427b5f4au },
	{ 0x42b70197u, 0x4249629cu, 0x427b649au },
	{ 0x42b969e7u, 0x4245cddau, 0x427b67cdu },
	{ 0x42bba00bu, 0x424bc03du, 0x427b627du },
	{ 0x42b21970u, 0x425cba2au, 0x427b52f9u },
};

struct SModuleFace
{
	uint32 V[3];
	bool Visibility[3];
	sint32 Surface, Material;
};

const SModuleFace s_ModuleFaces[] = {
	{ { 35, 36, 0 }, { 1, 0, 1 }, -1, 0 },
	{ { 3, 4, 5 }, { 1, 0, 1 }, -1, 0 },
	{ { 19, 20, 21 }, { 1, 0, 1 }, -1, 0 },
	{ { 18, 19, 21 }, { 0, 0, 1 }, -1, 0 },
	{ { 18, 21, 22 }, { 1, 0, 0 }, -1, 0 },
	{ { 22, 23, 24 }, { 1, 0, 1 }, -1, 0 },
	{ { 22, 24, 25 }, { 1, 0, 0 }, -1, 0 },
	{ { 22, 25, 26 }, { 1, 0, 0 }, -1, 0 },
	{ { 18, 22, 26 }, { 0, 0, 0 }, -1, 0 },
	{ { 18, 26, 27 }, { 1, 0, 0 }, -1, 0 },
	{ { 18, 27, 28 }, { 1, 0, 0 }, -1, 0 },
	{ { 16, 17, 18 }, { 1, 0, 1 }, -1, 0 },
	{ { 15, 16, 18 }, { 0, 0, 1 }, -1, 0 },
	{ { 14, 15, 18 }, { 0, 0, 1 }, -1, 0 },
	{ { 14, 18, 28 }, { 0, 0, 0 }, -1, 0 },
	{ { 13, 14, 28 }, { 0, 0, 1 }, -1, 0 },
	{ { 12, 13, 28 }, { 0, 0, 1 }, -1, 0 },
	{ { 12, 28, 29 }, { 1, 0, 0 }, -1, 0 },
	{ { 11, 12, 29 }, { 0, 0, 1 }, -1, 0 },
	{ { 11, 29, 30 }, { 1, 0, 0 }, -1, 0 },
	{ { 11, 30, 31 }, { 1, 0, 0 }, -1, 0 },
	{ { 11, 31, 32 }, { 1, 0, 0 }, -1, 0 },
	{ { 11, 32, 33 }, { 1, 0, 0 }, -1, 0 },
	{ { 11, 33, 34 }, { 1, 0, 0 }, -1, 0 },
	{ { 11, 34, 35 }, { 1, 0, 0 }, -1, 0 },
	{ { 10, 11, 35 }, { 0, 0, 1 }, -1, 0 },
	{ { 9, 10, 35 }, { 0, 0, 1 }, -1, 0 },
	{ { 8, 9, 35 }, { 0, 0, 1 }, -1, 0 },
	{ { 7, 8, 35 }, { 0, 0, 1 }, -1, 0 },
	{ { 1, 35, 0 }, { 0, 1, 0 }, -1, 0 },
	{ { 7, 35, 1 }, { 0, 0, 0 }, -1, 0 },
	{ { 2, 3, 5 }, { 0, 0, 1 }, -1, 0 },
	{ { 1, 2, 5 }, { 0, 0, 0 }, -1, 0 },
	{ { 7, 1, 5 }, { 0, 0, 0 }, -1, 0 },
	{ { 6, 7, 5 }, { 0, 1, 1 }, -1, 0 },
	{ { 38, 37, 39 }, { 0, 0, 0 }, 1, 0 },
	{ { 40, 39, 37 }, { 0, 1, 0 }, 1, 0 },
	{ { 38, 41, 42 }, { 1, 0, 1 }, 1, 0 },
	{ { 43, 38, 42 }, { 0, 1, 0 }, 1, 0 },
	{ { 37, 38, 43 }, { 0, 0, 0 }, 1, 0 },
	{ { 44, 39, 40 }, { 0, 1, 1 }, 1, 0 },
	{ { 46, 45, 43 }, { 0, 1, 0 }, 1, 0 },
	{ { 37, 43, 45 }, { 0, 1, 0 }, 1, 0 },
	{ { 49, 47, 48 }, { 0, 1, 0 }, 1, 0 },
	{ { 47, 49, 50 }, { 1, 1, 0 }, 1, 0 },
	{ { 48, 47, 46 }, { 0, 1, 0 }, 1, 0 },
	{ { 45, 46, 47 }, { 0, 1, 0 }, 1, 0 },
	{ { 51, 2, 39 }, { 0, 1, 0 }, 1, 0 },
	{ { 38, 39, 2 }, { 0, 1, 0 }, 1, 0 },
};
// clang-format on

/// Exports the collision meshes of a ligo brick (relative to the graphics folder) into the scratch folder, with more
/// options of the tool when given; false with the output of the tool
bool exportBrick(const NLUTPIPELINE::CScratchDir &scratch, const std::string &brick, std::string &output, const std::string &options = std::string())
{
	const int rc = NLUTPIPELINE::runProgram(PMB_CMB_EXPORTER, "--ligo " + options + "\"" + graphicsFolder() + brick + "\" \"" + scratch.dir() + "\"", output);
	return rc == 0 || rc == 3;
}

} // namespace

// A collision node of a brick that shows a Boolean object of another file under an Edit Mesh: the asset error names that
// file and its node, where the object is to be collapsed, and the counts the Edit Mesh recorded of the object, which the
// object of today may not have. The collision meshes of the other nodes are written, and the run fails. The brick shows
// mairie-annexe-all06.max here as it was made (booleanCopy), from a folder of the test
TEST(CUTMaxCollisionMesh, ABooleanObjectOfAnotherFileIsAnAssetErrorOfThatFile)
{
	if (graphicsFolder().empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	NLUTPIPELINE::CScratchDir scratch("max_collision_mesh_boolean");
	const std::string brick = "landscape/ligo/jungle/max/zonematerial-foret-18_village_a.max";
	std::string output, why;
	const std::string stored = "stuff/matis/decors/constructions/annexe", folder = scratch.mkdir("annexe");
	ASSERT_TRUE(NLUTPIPELINE::booleanCopy(graphicsFolder() + stored + "/mairie-annexe-all06.max", folder + "mairie-annexe-all06.max", "ma_annexe_col_int", why)) << why;
	EXPECT_FALSE(exportBrick(scratch, brick, output, "--path-alias \"R:/graphics/" + stored + "=" + folder.substr(0, folder.size() - 1) + "\" ")) << output;
	const std::string head = "ASSET ERROR: node 'ma_annexe_col_int' in " + graphicsFolder() + brick
	    + ": its object, which is the object of the node 'ma_annexe_col_int' of ";
	const size_t at = output.find(head);
	ASSERT_NE(std::string::npos, at) << output;
	const std::string line = output.substr(at, output.find('\n', at) - at);
	EXPECT_NE(std::string::npos, line.find("annexe/mairie-annexe-all06.max, is a Boolean compound object (0x51db4f2f, 0x1c596b1a): the file stores "
	                                       "its operands and its operation, not the mesh they give, and the export does not make that mesh. Collapse "
	                                       "the object to an Editable Mesh in that file; the Edit Mesh modifier on it was made when the object had 161 "
	                                       "vertices and 260 faces, and its edits land on other vertices and faces when the object has other counts: "
	                                       "check the mesh before collapsing it"))
	    << line;
	// four nodes of the brick of that name show it, each in a group of its own: one line of the fault, an error per group
	EXPECT_EQ(std::string::npos, output.find("ASSET ERROR: ", at + 1)) << output;
	const std::string error = "ERROR: collision node 'ma_annexe_col_int': its mesh is not read: ";
	uint errors = 0;
	for (size_t p = output.find(error); p != std::string::npos; p = output.find(error, p + 1))
		++errors;
	EXPECT_EQ(4u, errors) << output;
	EXPECT_TRUE(NLMISC::CFile::fileExists(scratch.dir() + "ma_agora_village_a.cmb")) << output;
}

// The vertices of a spline running clockwise are laid in reverse, as the program lays them: the Edit Mesh over the
// spline moves the vertices it numbered, and the collision mesh has the vertices of the reference, bit for bit
TEST(CUTMaxCollisionMesh, AClockwiseCurveIsLaidInReverse)
{
	if (graphicsFolder().empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	NLUTPIPELINE::CScratchDir scratch("max_collision_mesh_module");
	std::string output;
	ASSERT_TRUE(exportBrick(scratch, "landscape/ligo/desert/max/zonematerial-desert-nb01.max", output)) << output;
	NLMISC::CIFile f;
	ASSERT_TRUE(f.open(scratch.dir() + "fy_module_village_nb_01.cmb")) << output;
	std::vector<NLMISC::CVector> vertices;
	f.serialCont(vertices);
	ASSERT_EQ(sizeof(s_ModuleVerts) / sizeof(s_ModuleVerts[0]), vertices.size());
	for (size_t i = 0; i < vertices.size(); ++i)
	{
		EXPECT_EQ(s_ModuleVerts[i][0], toBits(vertices[i].x)) << "vertex " << i;
		EXPECT_EQ(s_ModuleVerts[i][1], toBits(vertices[i].y)) << "vertex " << i;
		EXPECT_EQ(s_ModuleVerts[i][2], toBits(vertices[i].z)) << "vertex " << i;
	}
}
#endif

#ifdef PMB_CMB_EXPORTER
// The edges of a cap along its curve are visible, those inside it not: the faces of the collision mesh, their
// vertices, visibility, surface and material, are those of the reference
TEST(CUTMaxCollisionMesh, TheEdgesInsideACapAreInvisible)
{
	if (graphicsFolder().empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	NLUTPIPELINE::CScratchDir scratch("max_collision_mesh_module_faces");
	std::string output;
	ASSERT_TRUE(exportBrick(scratch, "landscape/ligo/desert/max/zonematerial-desert-nb01.max", output)) << output;
	NLMISC::CIFile f;
	ASSERT_TRUE(f.open(scratch.dir() + "fy_module_village_nb_01.cmb")) << output;
	std::vector<NLMISC::CVector> vertices;
	f.serialCont(vertices);
	uint32 faceCount = 0;
	f.serial(faceCount);
	ASSERT_EQ(sizeof(s_ModuleFaces) / sizeof(s_ModuleFaces[0]), faceCount);
	for (uint32 i = 0; i < faceCount; ++i)
	{
		uint32 v[3];
		bool visibility[3];
		sint32 surface, material;
		f.serial(v[0], v[1], v[2]);
		f.serial(visibility[0], visibility[1], visibility[2]);
		f.serial(surface, material);
		const SModuleFace &r = s_ModuleFaces[i];
		for (uint k = 0; k < 3; ++k)
		{
			EXPECT_EQ(r.V[k], v[k]) << "face " << i << ", corner " << k;
			EXPECT_EQ(r.Visibility[k], visibility[k]) << "face " << i << ", edge " << k;
		}
		EXPECT_EQ(r.Surface, surface) << "face " << i;
		EXPECT_EQ(r.Material, material) << "face " << i;
	}
}

// The shape export evaluates a spline to the visible edges of the mesh the program makes of it, which a UVW Map of face
// mapping reads: the node fy_module_col_nb01 of the same brick (the spline of its XRef object under an Edit Mesh) evaluates
// to the first 35 faces of the reference collision mesh, their corners and their visible edges
TEST(CUTMaxCollisionMesh, ASplineEvaluatesToTheVisibleEdgesOfTheMeshTheProgramMakesOfIt)
{
	if (graphicsFolder().empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	DBPATH::reset();
	DBPATH::setDefaultRoot(graphicsFolder());
	PMAXLOAD::SLoadedMax *lm = PMAXLOAD::loadMaxFileCached(graphicsFolder() + "landscape/ligo/desert/max/zonematerial-desert-nb01.max");
	ASSERT_TRUE(lm && lm->Scene);
	CNodeImpl *node = nullptr;
	CSceneClassContainer *ssc = lm->Scene->container();
	for (CStorageContainer::TStorageObjectConstIt it = ssc->chunks().begin(); it != ssc->chunks().end() && !node; ++it)
	{
		CNodeImpl *n = dynamic_cast<CNodeImpl *>(it->second);
		if (n && ucstring(n->userName()).toUtf8() == "fy_module_col_nb01")
			node = n;
	}
	ASSERT_TRUE(node);
	MESHEVAL::SEvalMesh mesh;
	ASSERT_TRUE(MESHEVAL::evalNodeMesh(*node, mesh));
	const uint32 faces = 35;
	ASSERT_EQ(faces, mesh.Faces.size());
	for (uint32 i = 0; i < faces; ++i)
	{
		const SModuleFace &r = s_ModuleFaces[i];
		// (Visibility 0, 1 and 2 of a collision face are the edges 1, 2 and 0 of the face)
		const bool visibility[3] = { (mesh.Faces[i].Flags & 2) != 0, (mesh.Faces[i].Flags & 4) != 0, (mesh.Faces[i].Flags & 1) != 0 };
		for (uint k = 0; k < 3; ++k)
		{
			EXPECT_EQ(r.V[k], mesh.Faces[i].V[k]) << "face " << i << ", corner " << k;
			EXPECT_EQ(r.Visibility[k], visibility[k]) << "face " << i << ", edge " << k;
		}
	}
}
#endif

#ifdef PMB_CMB_EXPORTER
namespace {

// The collision mesh FY_CN_bridge_D02_MZ_bridge of the brick landscape/ligo/desert/max/zonematerial-converted-bridge_a.max
// as the reference holds it: its vertices 28 to 39, the first ones of the node FY_CN_bridge_D02_MZ_colint, an
// editable mesh under an XForm modifier, bit for bit
// clang-format off
const uint32 s_BridgeVerts[][3] = {
	{ 0x43a05d36u, 0x42874095u, 0x4015a50au },
	{ 0x439effdau, 0x428c860fu, 0x4013f31au },
	{ 0x439c2ca9u, 0x426bcbeau, 0x4015a50au },
	{ 0x439acf4eu, 0x427656e0u, 0x4013f31au },
	{ 0x439cb164u, 0x42956edfu, 0x4013f31au },
	{ 0x439880d8u, 0x42841440u, 0x4013f31au },
	{ 0x439a724cu, 0x429e1c52u, 0x4013f31au },
	{ 0x439641c0u, 0x428cc1b2u, 0x4013f31au },
	{ 0x439d291cu, 0x42642da3u, 0x4015a50au },
	{ 0x43a159a8u, 0x42837172u, 0x4015a50au },
	{ 0x43928e7eu, 0x42bc9655u, 0x4015a50au },
	{ 0x43913122u, 0x42c1dbd0u, 0x4013f31au },
};
// clang-format on

} // namespace

// The XForm modifier of a collision node moves its vertices through its gizmo: the vertices are those of the reference
TEST(CUTMaxCollisionMesh, TheXFormOfACollisionNodeMovesItsVertices)
{
	if (graphicsFolder().empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	NLUTPIPELINE::CScratchDir scratch("max_collision_mesh_bridge");
	std::string output;
	ASSERT_TRUE(exportBrick(scratch, "landscape/ligo/desert/max/zonematerial-converted-bridge_a.max", output)) << output;
	NLMISC::CIFile f;
	ASSERT_TRUE(f.open(scratch.dir() + "FY_CN_bridge_D02_MZ_bridge.cmb")) << output;
	std::vector<NLMISC::CVector> vertices;
	f.serialCont(vertices);
	ASSERT_EQ(130u, vertices.size());
	for (size_t i = 0; i < sizeof(s_BridgeVerts) / sizeof(s_BridgeVerts[0]); ++i)
	{
		EXPECT_EQ(s_BridgeVerts[i][0], toBits(vertices[28 + i].x)) << "vertex " << 28 + i;
		EXPECT_EQ(s_BridgeVerts[i][1], toBits(vertices[28 + i].y)) << "vertex " << 28 + i;
		EXPECT_EQ(s_BridgeVerts[i][2], toBits(vertices[28 + i].z)) << "vertex " << 28 + i;
	}
}
#endif

#ifdef PMB_CMB_EXPORTER
namespace {

// The collision mesh tr_villagec of the brick landscape/ligo/lacustre/max/zonematerial-bassin-new_village_c.max as the
// reference holds it: its vertices 822 to 833, the first ones of the node col_exterieur, a cylinder of negative height
// (-30.73, radius 31.35, 12 sides) under an Edit Mesh that keeps and clones vertices of its rings
// clang-format off
const uint32 s_VillageCVerts[][3] = {
	{ 0x431576fdu, 0x42a7dffau, 0xbfefcfc0u },
	{ 0x42f1b421u, 0x42afc0e2u, 0xbfefcfc0u },
	{ 0x4303797bu, 0x42d468feu, 0xbfefcfc0u },
	{ 0x43151a71u, 0x42cb211fu, 0xbfefcfc0u },
	{ 0x431f4782u, 0x42dc466au, 0xbfefcfc0u },
	{ 0x4326e88fu, 0x42d40ea2u, 0xbfefcfc0u },
	{ 0x433158e1u, 0x42af84bdu, 0xbfefcfc0u },
	{ 0x43313d60u, 0x429f5d38u, 0xbfefcfc0u },
	{ 0x4331cb87u, 0x4285f80au, 0xbfefcfc0u },
	{ 0x431f28dfu, 0x42640467u, 0xbfefcfc0u },
	{ 0x430a8e1du, 0x42632c65u, 0xbfefcfc0u },
	{ 0x43054800u, 0x42954bb2u, 0xbfefcfc0u },
};
// clang-format on

float fromBits(uint32 bits)
{
	float f;
	memcpy(&f, &bits, sizeof(f));
	return f;
}

} // namespace

// The rings of a cylinder of negative height run clockwise: the vertices of the cylinder's node are those of the
// reference within a ten-thousandth (on the counter-clockwise rings, the vertices with a y off the axis are mirrored,
// up to 62 units away)
TEST(CUTMaxCollisionMesh, TheRingsOfACylinderOfNegativeHeightRunClockwise)
{
	if (graphicsFolder().empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	NLUTPIPELINE::CScratchDir scratch("max_collision_mesh_village_c");
	std::string output;
	ASSERT_TRUE(exportBrick(scratch, "landscape/ligo/lacustre/max/zonematerial-bassin-new_village_c.max", output)) << output;
	NLMISC::CIFile f;
	ASSERT_TRUE(f.open(scratch.dir() + "tr_villagec.cmb")) << output;
	std::vector<NLMISC::CVector> vertices;
	f.serialCont(vertices);
	ASSERT_EQ(887u, vertices.size());
	for (size_t i = 0; i < sizeof(s_VillageCVerts) / sizeof(s_VillageCVerts[0]); ++i)
	{
		const NLMISC::CVector r(fromBits(s_VillageCVerts[i][0]), fromBits(s_VillageCVerts[i][1]), fromBits(s_VillageCVerts[i][2]));
		EXPECT_LT((vertices[822 + i] - r).norm(), 1e-4f) << "vertex " << 822 + i;
	}
}
#endif

#ifdef PMB_CMB_EXPORTER
namespace {

// The collision mesh tr_village_nb_01 of the brick landscape/ligo/lacustre/max/zonematerial-bassin-village_nb_01.max as
// the reference holds it: its vertices 257 to 280, those of the node col_externe, a cylinder (radius 29.16, height 23.14,
// 18 sides) under two Edit Mesh modifiers that keep, move and clone vertices of its rings, bit for bit
// clang-format off
const uint32 s_VillageNb01Verts[][3] = {
	{ 0x42acf6aau, 0x42c8ce0du, 0xbff16280u },
	{ 0x42bea512u, 0x42e87100u, 0xbff1db40u },
	{ 0x426e8fb0u, 0x42def12au, 0xbff1db10u },
	{ 0x425395acu, 0x42c7b38cu, 0xbff17f10u },
	{ 0x426f3d8cu, 0x42b32cacu, 0xbff1db20u },
	{ 0x427fab50u, 0x42a5ded0u, 0xbff1db20u },
	{ 0x42befe42u, 0x42a99a5du, 0xbff16830u },
	{ 0x42e18c0au, 0x42b3ef4bu, 0xbff1db20u },
	{ 0x42d11314u, 0x42c91a38u, 0xbff138a0u },
	{ 0x42e98b7eu, 0x42a615e8u, 0xbff1db10u },
	{ 0x42d987f4u, 0x41d85968u, 0xbff1db10u },
	{ 0x42e9884au, 0x41d85770u, 0xbff1db10u },
	{ 0x4259a854u, 0x42d16e53u, 0xbff1b650u },
	{ 0x425aa454u, 0x42bf3b8au, 0xbff1b930u },
	{ 0x429eff58u, 0x42d6f7d6u, 0x4154d754u },
	{ 0x42a71182u, 0x42caa83au, 0x4154d74eu },
	{ 0x42a89f10u, 0x42cd58ceu, 0x4154d74eu },
	{ 0x4299ec2cu, 0x42ce2d9bu, 0x4154d754u },
	{ 0x4299ec2cu, 0x42c40745u, 0x4154d754u },
	{ 0x42a89f10u, 0x42c4dc91u, 0x4154d74eu },
	{ 0x42a71184u, 0x42c78d24u, 0x4154d74eu },
	{ 0x429eff58u, 0x42bb3d0au, 0x4154d756u },
	{ 0x42a7c992u, 0x42b629ddu, 0x4154d754u },
	{ 0x42ae6abau, 0x42c34f05u, 0x4154d74eu },
};
// clang-format on

} // namespace

// The vertices of the rings of a cylinder are computed as the program computes them (the angle summed step by step in
// single precision, the cosine times the radius rounded once): the vertices of the cylinder's node are those of the
// reference to the bit
TEST(CUTMaxCollisionMesh, TheVerticesOfACylinderAreThePrograms)
{
	if (graphicsFolder().empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	NLUTPIPELINE::CScratchDir scratch("max_collision_mesh_village_nb_01");
	std::string output;
	ASSERT_TRUE(exportBrick(scratch, "landscape/ligo/lacustre/max/zonematerial-bassin-village_nb_01.max", output)) << output;
	NLMISC::CIFile f;
	ASSERT_TRUE(f.open(scratch.dir() + "tr_village_nb_01.cmb")) << output;
	std::vector<NLMISC::CVector> vertices;
	f.serialCont(vertices);
	ASSERT_EQ(331u, vertices.size());
	for (size_t i = 0; i < sizeof(s_VillageNb01Verts) / sizeof(s_VillageNb01Verts[0]); ++i)
	{
		EXPECT_EQ(s_VillageNb01Verts[i][0], toBits(vertices[257 + i].x)) << "vertex " << 257 + i;
		EXPECT_EQ(s_VillageNb01Verts[i][1], toBits(vertices[257 + i].y)) << "vertex " << 257 + i;
		EXPECT_EQ(s_VillageNb01Verts[i][2], toBits(vertices[257 + i].z)) << "vertex " << 257 + i;
	}
}
#endif

#ifdef PMB_CMB_EXPORTER
namespace {

// The collision mesh tr_villagea of the brick landscape/ligo/lacustre/max/zonematerial-converted-village_a.max as the
// reference holds it: its faces 3414 to 3431, the faces of the bottom cap of the cylinder col_externe (18 sides) that
// its Edit Mesh keeps (one of them with an edge it hides itself)
// clang-format off
const SModuleFace s_VillageAFaces[] = {
	{ { 2976, 2963, 2964 }, { 1, 0, 0 }, -1, 665 },
	{ { 2976, 3094, 2965 }, { 1, 0, 0 }, -1, 665 },
	{ { 2976, 3093, 2966 }, { 1, 0, 0 }, -1, 665 },
	{ { 2976, 2966, 1565 }, { 0, 0, 0 }, -1, 665 },
	{ { 2976, 3089, 2967 }, { 1, 0, 0 }, -1, 665 },
	{ { 2976, 3090, 2968 }, { 1, 0, 0 }, -1, 665 },
	{ { 2976, 2968, 2969 }, { 1, 0, 0 }, -1, 665 },
	{ { 2976, 2969, 2970 }, { 1, 0, 0 }, -1, 665 },
	{ { 2976, 2970, 2971 }, { 1, 0, 0 }, -1, 665 },
	{ { 2976, 2971, 2291 }, { 1, 0, 0 }, -1, 665 },
	{ { 2976, 3091, 2972 }, { 1, 0, 0 }, -1, 665 },
	{ { 2976, 3092, 2296 }, { 1, 0, 0 }, -1, 665 },
	{ { 2976, 2296, 2973 }, { 1, 0, 0 }, -1, 665 },
	{ { 2976, 2973, 2974 }, { 1, 0, 0 }, -1, 665 },
	{ { 2976, 2974, 2304 }, { 1, 0, 0 }, -1, 665 },
	{ { 2976, 2304, 2975 }, { 1, 0, 0 }, -1, 665 },
	{ { 2976, 2975, 2234 }, { 1, 0, 0 }, -1, 665 },
	{ { 2976, 2234, 2963 }, { 1, 0, 0 }, -1, 665 },
};
// clang-format on

} // namespace

// A cylinder hides the spokes of its caps: the faces of the bottom cap an Edit Mesh keeps show the edge on the ring
// only, as in the reference
TEST(CUTMaxCollisionMesh, ACylinderHidesTheSpokesOfItsCaps)
{
	if (graphicsFolder().empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	NLUTPIPELINE::CScratchDir scratch("max_collision_mesh_village_a");
	std::string output;
	ASSERT_TRUE(exportBrick(scratch, "landscape/ligo/lacustre/max/zonematerial-converted-village_a.max", output)) << output;
	NLMISC::CIFile f;
	ASSERT_TRUE(f.open(scratch.dir() + "tr_villagea.cmb")) << output;
	std::vector<NLMISC::CVector> vertices;
	f.serialCont(vertices);
	uint32 faceCount = 0;
	f.serial(faceCount);
	ASSERT_EQ(3685u, faceCount);
	const uint32 first = 3414;
	const uint32 count = (uint32)(sizeof(s_VillageAFaces) / sizeof(s_VillageAFaces[0]));
	for (uint32 i = 0; i < first + count; ++i)
	{
		uint32 v[3];
		bool visibility[3];
		sint32 surface, material;
		f.serial(v[0], v[1], v[2]);
		f.serial(visibility[0], visibility[1], visibility[2]);
		f.serial(surface, material);
		if (i < first)
			continue;
		const SModuleFace &r = s_VillageAFaces[i - first];
		for (uint k = 0; k < 3; ++k)
		{
			EXPECT_EQ(r.V[k], v[k]) << "face " << i << ", corner " << k;
			EXPECT_EQ(r.Visibility[k], visibility[k]) << "face " << i << ", edge " << k;
		}
		EXPECT_EQ(r.Surface, surface) << "face " << i;
		EXPECT_EQ(r.Material, material) << "face " << i;
	}
}

namespace {

/// The surface and the material of each face of a collision mesh file, false when it does not read
bool cmbFaces(const std::string &path, std::vector<std::pair<sint32, sint32> > &faces)
{
	NLMISC::CIFile f;
	if (!f.open(path))
		return false;
	std::vector<NLMISC::CVector> vertices;
	f.serialCont(vertices);
	uint32 faceCount = 0;
	f.serial(faceCount);
	faces.clear();
	for (uint32 i = 0; i < faceCount; ++i)
	{
		uint32 v[3];
		bool visibility[3];
		sint32 surface, material;
		f.serial(v[0], v[1], v[2]);
		f.serial(visibility[0], visibility[1], visibility[2]);
		f.serial(surface, material);
		faces.push_back(std::make_pair(surface, material));
	}
	return true;
}

} // namespace

// The faces of a parametric primitive take the material ids its generator gives them, as the export plugin takes the ids of
// the mesh the program converts the object to: in the group TestScene of the test scene, the box col_int (its last 12 faces,
// after the Editable Mesh col_rs made from a box and the exterior box col_ext) has the ids of the sides of a box, those the
// mesh of col_rs keeps of the box it was made from, and its surfaces follow those of the nodes before it; so has the box
// col_nogroup, alone in unknown_ig
TEST(CUTMaxCollisionMesh, TheFacesOfAPrimitiveHaveTheMaterialIdsOfItsSides)
{
	NLUTPIPELINE::CScratchDir scratch("max_collision_mesh_primitive_ids");
	std::string output;
	ASSERT_EQ(0, NLUTPIPELINE::runProgram(PMB_CMB_EXPORTER, std::string("\"") + PIPELINE_MAX_TEST_SCENE + "\" \"" + scratch.dir() + "\"", output)) << output;
	std::vector<std::pair<sint32, sint32> > group, alone;
	ASSERT_TRUE(cmbFaces(scratch.dir() + "TestScene.cmb", group)) << output;
	ASSERT_TRUE(cmbFaces(scratch.dir() + "unknown_ig.cmb", alone)) << output;
	ASSERT_EQ(36u, group.size());
	ASSERT_EQ(12u, alone.size());
	std::vector<bool> sides(6, false);
	for (uint32 k = 0; k < 12; ++k)
	{
		const sint32 side = group[k].second;
		ASSERT_GE(side, 0) << "face " << k;
		ASSERT_LT(side, 6) << "face " << k;
		sides[side] = true;
		// col_rs, the first node: its surfaces are its ids; col_ext, exterior: no surface; col_int after both (6 + 1)
		EXPECT_EQ(side, group[k].first) << "face " << k;
		EXPECT_EQ(-1, group[12 + k].first) << "face " << 12 + k;
		EXPECT_EQ(side, group[24 + k].second) << "face " << 24 + k;
		EXPECT_EQ(7 + side, group[24 + k].first) << "face " << 24 + k;
		EXPECT_EQ(side, alone[k].second) << "face " << k << " of unknown_ig";
		EXPECT_EQ(side, alone[k].first) << "face " << k << " of unknown_ig";
	}
	for (uint32 s = 0; s < 6; ++s)
		EXPECT_TRUE(sides[s]) << "side " << s;
}
#endif

namespace {

/// A primitive the script of the test scene made and converted to an editable mesh, with the node that holds the mesh
struct SConvertedPrimitive
{
	const char *Node;
	NLMISC::CClassId ClassId;
	// the parameters of the generator, by index (box: length, width, height, width, length and height segments; plane:
	// length, width, length and width segments)
	float Sizes[3];
	sint32 Segments[3];
};

/// The faces of the editable mesh at the bottom of a node of the test scene; false with the reason
bool editableMeshFaces(PMAXLOAD::SLoadedMax &lm, const std::string &nodeName, std::vector<STORAGE::CGeomTriIndexInfo> &faces, std::string &why)
{
	CSceneClassContainer *ssc = lm.Scene->container();
	for (CStorageContainer::TStorageObjectConstIt it = ssc->chunks().begin(); it != ssc->chunks().end(); ++it)
	{
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(it->second);
		if (!node || ucstring(node->userName()).toUtf8() != nodeName)
			continue;
		CSceneClass *obj = dynamic_cast<CSceneClass *>(node->getReference(1));
		while (CDerivedObject *derived = dynamic_cast<CDerivedObject *>(obj))
			obj = derived->baseObject();
		CGeomObject *geom = dynamic_cast<CGeomObject *>(obj);
		STORAGE::CGeomBuffers *buffers = geom ? geom->geomBuffers() : nullptr;
		if (!buffers || !buffers->triFaces())
		{
			why = nodeName + " has no editable mesh";
			return false;
		}
		faces = *buffers->triFaces();
		return true;
	}
	why = "the test scene has no node " + nodeName;
	return false;
}

} // namespace

// A box and a plane hide the edges the meshes the program makes of them hide: the editable meshes of the test scene
// converted from boxes (col_rs; skin_mesh, of four height segments; morph_base, of two) and from planes (uv_crop; lm_floor,
// of two segments each way) have the faces of the generator, corner for corner, with its material ids and its hidden edges
// (the diagonal of each quad: the third edge of every triangle of a box, the second of every triangle of a plane)
TEST(CUTMaxCollisionMesh, ABoxAndAPlaneHideTheEdgesOfTheMeshesTheProgramMakesOfThem)
{
	PMAXLOAD::SLoadedMax *lm = PMAXLOAD::loadMaxFileCached(PIPELINE_MAX_TEST_SCENE);
	ASSERT_TRUE(lm && lm->Scene);
	const SConvertedPrimitive primitives[] = {
		{ "col_rs", PRIMMESH::CLASSID_BOX, { 1.0f, 2.0f, 0.5f }, { 1, 1, 1 } },
		{ "skin_mesh", PRIMMESH::CLASSID_BOX, { 0.5f, 0.5f, 2.0f }, { 1, 1, 4 } },
		{ "morph_base", PRIMMESH::CLASSID_BOX, { 1.0f, 1.0f, 1.0f }, { 1, 1, 2 } },
		{ "uv_crop", PRIMMESH::CLASSID_PLANE, { 2.0f, 2.0f, 0.0f }, { 1, 1, 0 } },
		{ "lm_floor", PRIMMESH::CLASSID_PLANE, { 10.0f, 10.0f, 0.0f }, { 2, 2, 0 } },
	};
	for (size_t p = 0; p < sizeof(primitives) / sizeof(primitives[0]); ++p)
	{
		const SConvertedPrimitive &prim = primitives[p];
		std::vector<STORAGE::CGeomTriIndexInfo> faces;
		std::string why;
		ASSERT_TRUE(editableMeshFaces(*lm, prim.Node, faces, why)) << why;
		const bool box = prim.ClassId == PRIMMESH::CLASSID_BOX;
		std::map<sint32, OLDPBLOCK::SParam> params;
		const sint32 sizes = box ? 3 : 2;
		for (sint32 k = 0; k < sizes; ++k)
		{
			OLDPBLOCK::SParam &param = params[k];
			param.IsPoint3 = false;
			param.IsInt = false;
			param.I = 0;
			param.V[0] = prim.Sizes[k];
			param.V[1] = param.V[2] = 0.0f;
		}
		for (sint32 k = 0; k < sizes; ++k)
		{
			OLDPBLOCK::SParam &param = params[sizes + k];
			param.IsPoint3 = false;
			param.IsInt = true;
			param.I = prim.Segments[k];
			param.V[0] = (float)prim.Segments[k];
			param.V[1] = param.V[2] = 0.0f;
		}
		if (box)
		{
			// generate mapping coordinates, off (no map channel)
			OLDPBLOCK::SParam &param = params[6];
			param.IsPoint3 = false;
			param.IsInt = true;
			param.I = 0;
			param.V[0] = param.V[1] = param.V[2] = 0.0f;
		}
		std::vector<NLMISC::CVector> verts;
		std::vector<PRIMMESH::SPrimTri> tris;
		ASSERT_TRUE(PRIMMESH::buildParametricMesh(prim.ClassId, params, verts, tris)) << prim.Node;
		ASSERT_EQ(faces.size(), tris.size()) << prim.Node;
		for (size_t f = 0; f < faces.size(); ++f)
		{
			EXPECT_EQ(faces[f].a, tris[f].V[0]) << prim.Node << " face " << f;
			EXPECT_EQ(faces[f].b, tris[f].V[1]) << prim.Node << " face " << f;
			EXPECT_EQ(faces[f].c, tris[f].V[2]) << prim.Node << " face " << f;
			// (the second word of a face holds its flags: the visible edges in its low bits, its material id in its high half)
			const uint32 flags = faces[f].smoothingGroups;
			EXPECT_EQ(flags >> 16, tris[f].MatId) << prim.Node << " face " << f;
			EXPECT_EQ(~flags & 7u, tris[f].HiddenEdges) << prim.Node << " face " << f;
		}
	}
}

// The shape export evaluates a box to the visible edges of the mesh the program makes of one, which a UVW Map of face
// mapping reads: the faces of the box col_int of the test scene have the visible edges (and the material ids) of the
// editable mesh col_rs made from a box, one face after the other
TEST(CUTMaxCollisionMesh, ABoxEvaluatesToTheVisibleEdgesOfTheMeshTheProgramMakesOfIt)
{
	PMAXLOAD::SLoadedMax *lm = PMAXLOAD::loadMaxFileCached(PIPELINE_MAX_TEST_SCENE);
	ASSERT_TRUE(lm && lm->Scene);
	CNodeImpl *box = nullptr, *mesh = nullptr;
	CSceneClassContainer *ssc = lm->Scene->container();
	for (CStorageContainer::TStorageObjectConstIt it = ssc->chunks().begin(); it != ssc->chunks().end(); ++it)
	{
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(it->second);
		if (node && ucstring(node->userName()).toUtf8() == "col_int")
			box = node;
		if (node && ucstring(node->userName()).toUtf8() == "col_rs")
			mesh = node;
	}
	ASSERT_TRUE(box && mesh);
	MESHEVAL::SEvalMesh boxMesh, meshMesh;
	ASSERT_TRUE(MESHEVAL::evalNodeMesh(*box, boxMesh));
	ASSERT_TRUE(MESHEVAL::evalNodeMesh(*mesh, meshMesh));
	ASSERT_EQ(12u, boxMesh.Faces.size());
	ASSERT_EQ(meshMesh.Faces.size(), boxMesh.Faces.size());
	for (size_t f = 0; f < boxMesh.Faces.size(); ++f)
	{
		EXPECT_EQ(meshMesh.Faces[f].Flags & 7u, boxMesh.Faces[f].Flags & 7u) << "face " << f;
		EXPECT_EQ(meshMesh.Faces[f].matID(), boxMesh.Faces[f].matID()) << "face " << f;
	}
}

#ifdef PMB_CMB_EXPORTER
// The faces of a box take the edges the box hides in the collision mesh: in the group TestScene of the test scene, the
// boxes col_ext and col_int (its last 24 faces) have the visibility of the editable mesh col_rs made from a box (its first
// 12), the diagonal of each side hidden, and so has the box col_nogroup alone in unknown_ig
TEST(CUTMaxCollisionMesh, TheFacesOfABoxHideTheDiagonalsOfItsSides)
{
	NLUTPIPELINE::CScratchDir scratch("max_collision_mesh_box_edges");
	std::string output;
	ASSERT_EQ(0, NLUTPIPELINE::runProgram(PMB_CMB_EXPORTER, std::string("\"") + PIPELINE_MAX_TEST_SCENE + "\" \"" + scratch.dir() + "\"", output)) << output;
	for (uint g = 0; g < 2; ++g)
	{
		NLMISC::CIFile f;
		ASSERT_TRUE(f.open(scratch.dir() + (g == 0 ? "TestScene.cmb" : "unknown_ig.cmb"))) << output;
		std::vector<NLMISC::CVector> vertices;
		f.serialCont(vertices);
		uint32 faceCount = 0;
		f.serial(faceCount);
		ASSERT_EQ(g == 0 ? 36u : 12u, faceCount);
		for (uint32 i = 0; i < faceCount; ++i)
		{
			uint32 v[3];
			bool visibility[3];
			sint32 surface, material;
			f.serial(v[0], v[1], v[2]);
			f.serial(visibility[0], visibility[1], visibility[2]);
			f.serial(surface, material);
			// (Visibility 0, 1 and 2 are the edges 1, 2 and 0 of the face: the third edge is the diagonal)
			EXPECT_TRUE(visibility[0]) << "group " << g << " face " << i;
			EXPECT_FALSE(visibility[1]) << "group " << g << " face " << i;
			EXPECT_TRUE(visibility[2]) << "group " << g << " face " << i;
		}
	}
}
#endif

#if defined(PMB_CMB_EXPORTER) && defined(PMB_TOOL_PIPELINE_MAX_NODE_MESH)
namespace {

/// A collision mesh as the collision export writes it
struct SCollisionFile
{
	struct SFace
	{
		uint32 V[3];
		bool Visibility[3];
		sint32 Surface, Material;
	};
	std::vector<NLMISC::CVector> Vertices;
	std::vector<SFace> Faces;
};

bool readCollisionFile(const std::string &path, SCollisionFile &out)
{
	NLMISC::CIFile f;
	if (!f.open(path)) return false;
	f.serialCont(out.Vertices);
	uint32 count = 0;
	f.serial(count);
	out.Faces.resize(count);
	for (uint32 i = 0; i < count; ++i)
	{
		f.serial(out.Faces[i].V[0], out.Faces[i].V[1], out.Faces[i].V[2]);
		f.serial(out.Faces[i].Visibility[0], out.Faces[i].Visibility[1], out.Faces[i].Visibility[2]);
		f.serial(out.Faces[i].Surface, out.Faces[i].Material);
	}
	return true;
}

/// The mesh of a node of a file as the shape export evaluates it
bool evalNodeOf(const std::string &file, const std::string &name, MESHEVAL::SEvalMesh &mesh)
{
	PMAXLOAD::SLoadedMax lm;
	if (!PMAXLOAD::loadMaxFile(file, lm)) return false;
	bool read = false;
	CSceneClassContainer *ssc = lm.Scene->container();
	for (CStorageContainer::TStorageObjectConstIt it = ssc->chunks().begin(); it != ssc->chunks().end() && !read; ++it)
	{
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(it->second);
		if (node && ucstring(node->userName()).toUtf8() == name)
			read = MESHEVAL::evalNodeMesh(*node, mesh);
	}
	PMAXLOAD::freeLoadedMax(lm);
	return read;
}

} /* anonymous namespace */

// The node mesh tool gives the collision node col_int of the test scene, a box, a mesh of five vertices and four faces: the
// shape export evaluates the node to that mesh, and the collision export writes it, with its material ids and visible
// edges, at the place of the box in the group TestScene; every other face of the group and the other group stay as they
// were. The tool writes back the mesh it gave
TEST(CUTMaxCollisionMesh, AMeshGivenToANodeIsTheOneTheExportsRead)
{
	NLUTPIPELINE::CScratchDir scratch("max_collision_mesh_given");
	const std::string text = "node_mesh 1 5 4\n"
	                         "v 0 -0.5 -0.5 0\nv 1 0.5 -0.5 0\nv 2 0.5 0.5 0.125\nv 3 -0.5 0.5 0\nv 4 0 0 1.5\n"
	                         "f 0 0 1 2 51 0x0 1 1 0\nf 1 2 3 0 51 0x1 0 0 0\nf 2 0 1 4 52 0x80000004 1 0 1\nf 3 1 2 4 53 0x2 0 1 0\n";
	const uint32 corners[4][3] = { { 0, 1, 2 }, { 2, 3, 0 }, { 0, 1, 4 }, { 1, 2, 4 } };
	const uint32 smoothing[4] = { 0, 1, 0x80000004u, 2 };
	const uint32 edges[4] = { 3, 0, 5, 2 };
	const sint32 materials[4] = { 51, 51, 52, 53 };
	const std::string given = scratch.dir() + "given.max", tool = PMB_TOOL_PIPELINE_MAX_NODE_MESH;
	std::string output;
	ASSERT_EQ(0, NLUTPIPELINE::runProgram(tool, std::string("set \"") + PIPELINE_MAX_TEST_SCENE + "\" \"" + given + "\" col_int \"" + scratch.write("mesh.txt", text) + "\"", output))
	    << output;
	EXPECT_NE(std::string::npos, output.find("col_int: an Editable Mesh of 5 vertices and 4 faces")) << output;
	EXPECT_NE(std::string::npos, output.find("in place of: Box")) << output;
	output.clear();
	EXPECT_EQ(0, NLUTPIPELINE::runProgram(tool, "get \"" + given + "\" col_int", output)) << output;
	NLMISC::strFindReplace(output, "\r", "");
	EXPECT_EQ(text, output);

	MESHEVAL::SEvalMesh box, mesh;
	ASSERT_TRUE(evalNodeOf(PIPELINE_MAX_TEST_SCENE, "col_int", box));
	ASSERT_TRUE(evalNodeOf(given, "col_int", mesh));
	EXPECT_EQ(8u, box.Verts.size());
	ASSERT_EQ(5u, mesh.Verts.size());
	EXPECT_EQ(0.125f, mesh.Verts[2].z);
	EXPECT_EQ(1.5f, mesh.Verts[4].z);
	EXPECT_TRUE(mesh.Maps.empty());
	ASSERT_EQ(4u, mesh.Faces.size());
	for (uint f = 0; f < 4; ++f)
	{
		EXPECT_EQ(0, memcmp(corners[f], mesh.Faces[f].V, sizeof(corners[f]))) << "face " << f;
		EXPECT_EQ(smoothing[f], mesh.Faces[f].SmGroup) << "face " << f;
		EXPECT_EQ(edges[f], mesh.Faces[f].Flags & 7u) << "face " << f;
		EXPECT_EQ(materials[f], (sint32)mesh.Faces[f].matID()) << "face " << f;
	}

	const std::string before = scratch.mkdir("before"), after = scratch.mkdir("after");
	output.clear();
	ASSERT_EQ(0, NLUTPIPELINE::runProgram(PMB_CMB_EXPORTER, std::string("\"") + PIPELINE_MAX_TEST_SCENE + "\" \"" + before + "\"", output)) << output;
	ASSERT_EQ(0, NLUTPIPELINE::runProgram(PMB_CMB_EXPORTER, "\"" + given + "\" \"" + after + "\"", output)) << output;
	SCollisionFile was, is, otherWas, otherIs;
	ASSERT_TRUE(readCollisionFile(before + "TestScene.cmb", was) && readCollisionFile(after + "TestScene.cmb", is));
	ASSERT_TRUE(readCollisionFile(before + "unknown_ig.cmb", otherWas) && readCollisionFile(after + "unknown_ig.cmb", otherIs));
	EXPECT_EQ(otherWas.Vertices, otherIs.Vertices);
	EXPECT_EQ(otherWas.Faces.size(), otherIs.Faces.size());
	// (col_int is the last node of the group)
	ASSERT_EQ(24u, was.Vertices.size());
	ASSERT_EQ(36u, was.Faces.size());
	ASSERT_EQ(21u, is.Vertices.size());
	ASSERT_EQ(28u, is.Faces.size());
	for (uint v = 0; v < 16; ++v)
		EXPECT_EQ(was.Vertices[v], is.Vertices[v]) << "vertex " << v;
	for (uint f = 0; f < 24; ++f)
	{
		EXPECT_EQ(0, memcmp(was.Faces[f].V, is.Faces[f].V, sizeof(was.Faces[f].V))) << "face " << f;
		EXPECT_EQ(was.Faces[f].Surface, is.Faces[f].Surface) << "face " << f;
	}
	// where the box was: the node is moved, not turned
	const NLMISC::CVector place = was.Vertices[16] - NLMISC::CVector(box.Verts[0].x, box.Verts[0].y, box.Verts[0].z);
	for (uint v = 0; v < 8; ++v)
		EXPECT_NEAR(0.0f, (was.Vertices[16 + v] - NLMISC::CVector(box.Verts[v].x, box.Verts[v].y, box.Verts[v].z) - place).norm(), 1.0e-5f) << "vertex " << v;
	for (uint v = 0; v < 5; ++v)
		EXPECT_NEAR(0.0f, (is.Vertices[16 + v] - NLMISC::CVector(mesh.Verts[v].x, mesh.Verts[v].y, mesh.Verts[v].z) - place).norm(), 1.0e-5f) << "vertex " << v;
	for (uint f = 0; f < 4; ++f)
	{
		const SCollisionFile::SFace &face = is.Faces[24 + f];
		for (uint c = 0; c < 3; ++c)
			EXPECT_EQ(16 + corners[f][c], face.V[c]) << "face " << f;
		EXPECT_EQ(materials[f], face.Material) << "face " << f;
		// (Visibility 0, 1 and 2 are the edges 1, 2 and 0 of the face)
		EXPECT_EQ((edges[f] & 2) != 0, face.Visibility[0]) << "face " << f;
		EXPECT_EQ((edges[f] & 4) != 0, face.Visibility[1]) << "face " << f;
		EXPECT_EQ((edges[f] & 1) != 0, face.Visibility[2]) << "face " << f;
	}
}

// The node mesh tool leaves a node that shows an object of another file as it is: the object is replaced in the file that
// holds it (a node of a brick of the graphics folder; the test scene has no such node)
TEST(CUTMaxCollisionMesh, AMeshIsNotGivenToANodeThatShowsAnObjectOfAnotherFile)
{
	if (graphicsFolder().empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	NLUTPIPELINE::CScratchDir scratch("max_collision_mesh_xref");
	const std::string brick = graphicsFolder() + "landscape/ligo/jungle/max/zonematerial-foret-mz_ilot_butte_new.max", out = scratch.dir() + "out.max";
	const std::string text = scratch.write("mesh.txt", "node_mesh 1 3 1\nv 0 0 0 0\nv 1 1 0 0\nv 2 0 1 0\nf 0 0 1 2 0 0 1 1 1\n");
	std::string output;
	EXPECT_EQ(1, NLUTPIPELINE::runProgram(PMB_TOOL_PIPELINE_MAX_NODE_MESH, "set \"" + brick + "\" \"" + out + "\" ma_annexe_col_int01 \"" + text + "\"", output)) << output;
	EXPECT_NE(std::string::npos, output.find("the node shows an object of another file (an XRef object): the object is replaced in the file that holds it")) << output;
	EXPECT_FALSE(NLMISC::CFile::fileExists(out));
}
#endif

#ifdef PMB_CMB_EXPORTER
// The collision export's flow (pipeline_max_export_cmb/main.cpp, compiled in)
int pmbExportCmbsForGltf(const std::string &inputPath, PMAXLOAD::SLoadedMax &lm, bool ligoMode,
    std::vector<std::pair<std::string, std::vector<uint8> > > &filesOut, uint &notRead);

// The collision export evaluates a node as the shape export does, and its skin modifiers as the world state of the node
// takes them: the node skin_mesh of the test scene (an editable mesh made from a box, under a Skin), made in memory a
// collision node of a group of its own, gives a collision mesh of the vertices and faces the shape export's evaluation
// gives it, with a warning that the skin, which deforms it by the pose of the scene, is left out (the shape export, which
// takes the mesh without the skin, says nothing of it)
TEST(CUTMaxCollisionMesh, TheCollisionExportEvaluatesANodeAsTheShapeExportDoes)
{
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(PMAXLOAD::loadMaxFile(PIPELINE_MAX_TEST_SCENE, lm));
	CNodeImpl *node = nullptr;
	CSceneClassContainer *ssc = lm.Scene->container();
	for (CStorageContainer::TStorageObjectConstIt it = ssc->chunks().begin(); it != ssc->chunks().end() && !node; ++it)
	{
		CNodeImpl *n = dynamic_cast<CNodeImpl *>(it->second);
		if (n && ucstring(n->userName()).toUtf8() == "skin_mesh")
			node = n;
	}
	ASSERT_TRUE(node);
	// (the application data of the collision flag and of the instance group name)
	ASSERT_TRUE(node->appData()->setScriptString(1423062613, "1"));
	ASSERT_TRUE(node->appData()->setScriptString(1423062564, "skin_group"));
	MESHEVAL::SEvalMesh shape;
	std::vector<std::string> shapeWarnings;
	ASSERT_TRUE(MESHEVAL::evalNodeMesh(*node, shape, &shapeWarnings));
	EXPECT_EQ(shapeWarnings.end(), std::find(shapeWarnings.begin(), shapeWarnings.end(), "modifier:skin"));

	std::vector<std::pair<std::string, std::vector<uint8> > > files;
	uint notRead = 0;
	testing::internal::CaptureStderr();
	const int rc = pmbExportCmbsForGltf(PIPELINE_MAX_TEST_SCENE, lm, false, files, notRead);
	const std::string output = testing::internal::GetCapturedStderr();
	PMAXLOAD::freeLoadedMax(lm);
	EXPECT_EQ(0, rc) << output;
	EXPECT_EQ(0u, notRead) << output;
	EXPECT_NE(std::string::npos, output.find("skin modifier")) << output;
	EXPECT_NE(std::string::npos, output.find("deforms the mesh by the pose of the scene")) << output;
	EXPECT_EQ(std::string::npos, output.find("unhandled modifier")) << output;
	const std::vector<uint8> *bytes = nullptr;
	for (size_t i = 0; i < files.size(); ++i)
		if (files[i].first == "skin_group")
			bytes = &files[i].second;
	ASSERT_TRUE(bytes) << output;
	NLMISC::CMemStream stream;
	stream.serialBuffer(const_cast<uint8 *>(&(*bytes)[0]), (uint)bytes->size());
	stream.invert();
	std::vector<NLMISC::CVector> vertices;
	stream.serialCont(vertices);
	uint32 faceCount = 0;
	stream.serial(faceCount);
	EXPECT_EQ(shape.Verts.size(), vertices.size());
	EXPECT_EQ(shape.Faces.size(), faceCount);
}
#endif

// The cap segments and the slice of a cylinder are not built, and the evaluation of a node says so: the cylinder
// cluster_module_commerce of the brick landscape/ligo/jungle/max/zonematerial-foret-18_village_a.max (one cap segment, no
// slice, as every cylinder of the graphics folder), given three cap segments and a slice in memory, evaluates to the mesh
// it has without them, with a warning that names both and the warning class of the primitive
TEST(CUTMaxCollisionMesh, TheCapSegmentsAndTheSliceOfACylinderAreSaid)
{
	if (graphicsFolder().empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(PMAXLOAD::loadMaxFile(graphicsFolder() + "landscape/ligo/jungle/max/zonematerial-foret-18_village_a.max", lm));
	INode *cylinderNode = nullptr;
	CParamBlock *block = nullptr;
	CSceneClassContainer *ssc = lm.Scene->container();
	for (CStorageContainer::TStorageObjectConstIt it = ssc->chunks().begin(); it != ssc->chunks().end() && !cylinderNode; ++it)
	{
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(it->second);
		if (!node || ucstring(node->userName()).toUtf8() != "cluster_module_commerce")
			continue;
		CSceneClass *obj = dynamic_cast<CSceneClass *>(node->getReference(1));
		while (CDerivedObject *derived = dynamic_cast<CDerivedObject *>(obj))
			obj = derived->baseObject();
		CReferenceMaker *maker = dynamic_cast<CReferenceMaker *>(obj);
		if (!maker || obj->classDesc()->classId() != PRIMMESH::CLASSID_CYLINDER)
			continue;
		for (uint r = 0; r < maker->nbReferences() && !block; ++r)
			block = dynamic_cast<CParamBlock *>(maker->getReference(r));
		if (block)
			cylinderNode = node;
	}
	ASSERT_TRUE(cylinderNode) << "the brick has no cylinder cluster_module_commerce";
	MESHEVAL::SEvalMesh before;
	std::vector<std::string> warningsBefore;
	testing::internal::CaptureStderr();
	const bool evaluatedBefore = MESHEVAL::evalNodeMesh(*cylinderNode, before, &warningsBefore);
	const std::string outputBefore = testing::internal::GetCapturedStderr();
	ASSERT_TRUE(evaluatedBefore) << outputBefore;
	EXPECT_EQ(std::string::npos, outputBefore.find("does not build")) << outputBefore;

	ASSERT_TRUE(block->setInt(3, 3));
	ASSERT_TRUE(block->setInt(6, 1));
	MESHEVAL::SEvalMesh after;
	std::vector<std::string> warnings;
	testing::internal::CaptureStderr();
	const bool evaluated = MESHEVAL::evalNodeMesh(*cylinderNode, after, &warnings);
	const std::string output = testing::internal::GetCapturedStderr();
	PMAXLOAD::freeLoadedMax(lm);
	ASSERT_TRUE(evaluated) << output;
	EXPECT_NE(std::string::npos, output.find("settings of its primitive the export does not build")) << output;
	EXPECT_NE(std::string::npos, output.find("cap segments 3")) << output;
	EXPECT_NE(std::string::npos, output.find("slice from")) << output;
	EXPECT_NE(warnings.end(), std::find(warnings.begin(), warnings.end(), "primitive:" + PRIMMESH::CLASSID_CYLINDER.toString()));
	ASSERT_EQ(before.Verts.size(), after.Verts.size());
	ASSERT_EQ(before.Faces.size(), after.Faces.size());
	for (size_t v = 0; v < before.Verts.size(); ++v)
	{
		EXPECT_EQ(before.Verts[v].x, after.Verts[v].x) << "vertex " << v;
		EXPECT_EQ(before.Verts[v].y, after.Verts[v].y) << "vertex " << v;
		EXPECT_EQ(before.Verts[v].z, after.Verts[v].z) << "vertex " << v;
	}
}

// A primitive whose block does not give a parameter its generator builds from is not built: no value stands in for it. The
// box Box01 of stuff/fyros/agents/actors/female/animation/anims/fy_hof_dam_elec_end.max has an animated length, which the
// reader of the block leaves out: its evaluation fails with a warning that names the parameter (it was built of length 0)
TEST(CUTMaxCollisionMesh, APrimitiveWhoseBlockDoesNotGiveAParameterIsNotBuilt)
{
	if (graphicsFolder().empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	PMAXLOAD::SLoadedMax *lm = PMAXLOAD::loadMaxFileCached(graphicsFolder() + "stuff/fyros/agents/actors/female/animation/anims/fy_hof_dam_elec_end.max");
	ASSERT_TRUE(lm && lm->Scene);
	CNodeImpl *node = nullptr;
	CSceneClassContainer *ssc = lm->Scene->container();
	for (CStorageContainer::TStorageObjectConstIt it = ssc->chunks().begin(); it != ssc->chunks().end() && !node; ++it)
	{
		CNodeImpl *n = dynamic_cast<CNodeImpl *>(it->second);
		if (n && ucstring(n->userName()).toUtf8() == "Box01")
			node = n;
	}
	ASSERT_TRUE(node);
	MESHEVAL::SEvalMesh mesh;
	std::vector<std::string> warnings;
	testing::internal::CaptureStderr();
	const bool evaluated = MESHEVAL::evalNodeMesh(*node, mesh, &warnings);
	const std::string output = testing::internal::GetCapturedStderr();
	EXPECT_FALSE(evaluated) << output;
	EXPECT_NE(std::string::npos, output.find("'Box01' is not read")) << output;
	EXPECT_NE(std::string::npos, output.find("gives no value of length (0)")) << output;
	EXPECT_NE(warnings.end(), std::find(warnings.begin(), warnings.end(), "primitive:" + PRIMMESH::CLASSID_BOX.toString()));
}

// The generator refuses a primitive whose parameters do not hold one it builds from, and names those that are missing: a
// box without its length, a plane without its width segments, a cylinder with its slice on and no slice angles
TEST(CUTMaxCollisionMesh, TheGeneratorNamesTheParametersItIsNotGiven)
{
	const auto param = [](float f, bool isInt) {
		OLDPBLOCK::SParam p;
		p.IsPoint3 = false;
		p.IsInt = isInt;
		p.I = (sint32)f;
		p.V[0] = f;
		p.V[1] = p.V[2] = 0.0f;
		return p;
	};
	std::map<sint32, OLDPBLOCK::SParam> box;
	box[1] = param(1.0f, false);
	box[2] = param(1.0f, false);
	for (sint32 k = 3; k < 7; ++k)
		box[k] = param(k == 6 ? 0.0f : 1.0f, true);
	std::map<sint32, OLDPBLOCK::SParam> plane;
	plane[0] = param(2.0f, false);
	plane[1] = param(2.0f, false);
	plane[2] = param(1.0f, true);
	std::map<sint32, OLDPBLOCK::SParam> cylinder;
	cylinder[0] = param(1.0f, false);
	cylinder[1] = param(2.0f, false);
	cylinder[2] = param(1.0f, true);
	cylinder[3] = param(1.0f, true);
	cylinder[4] = param(8.0f, true);
	cylinder[6] = param(1.0f, true);
	cylinder[9] = param(0.0f, true);
	EXPECT_EQ("length (0)", PRIMMESH::parametersNotGiven(PRIMMESH::CLASSID_BOX, box));
	EXPECT_EQ("width segments (3)", PRIMMESH::parametersNotGiven(PRIMMESH::CLASSID_PLANE, plane));
	EXPECT_EQ("slice from (7), slice to (8)", PRIMMESH::parametersNotGiven(PRIMMESH::CLASSID_CYLINDER, cylinder));
	std::vector<NLMISC::CVector> verts;
	std::vector<PRIMMESH::SPrimTri> tris;
	EXPECT_FALSE(PRIMMESH::buildParametricMesh(PRIMMESH::CLASSID_BOX, box, verts, tris));
	EXPECT_FALSE(PRIMMESH::buildParametricMesh(PRIMMESH::CLASSID_PLANE, plane, verts, tris));
	EXPECT_FALSE(PRIMMESH::buildParametricMesh(PRIMMESH::CLASSID_CYLINDER, cylinder, verts, tris));
	box[0] = param(1.0f, false);
	EXPECT_EQ("", PRIMMESH::parametersNotGiven(PRIMMESH::CLASSID_BOX, box));
	EXPECT_TRUE(PRIMMESH::buildParametricMesh(PRIMMESH::CLASSID_BOX, box, verts, tris));
	EXPECT_EQ(12u, tris.size());
}
