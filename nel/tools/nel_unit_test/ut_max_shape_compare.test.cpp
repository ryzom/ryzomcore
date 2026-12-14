/**
 * \file ut_max_shape_compare.test.cpp
 * \brief The comparison of two shapes as parsed (the compare mode of the shape tool, SHAPECOMPARE), on shapes built in
 * memory: the levels of two multi-LOD shapes, equal, within float noise, at another distance, with another mesh.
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

// The 3D classes are registered and the application context made by the environment of this program
// (ut_max_shape_build.test.cpp)

#include <gtest/gtest.h>

#include <nel/misc/types_nl.h>
#include <nel/misc/file.h>

#include <nel/3d/material.h>
#include <nel/3d/mesh.h>
#include <nel/3d/mesh_multi_lod.h>
#include <nel/3d/shape.h>

#include <cmath>
#include <string>
#include <vector>

#include "../3d/pipeline_max_export_shape/shape_compare.h"

#include "ut_pipeline_scratch.h"

namespace {

typedef NL3D::CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot TSlot;

/// A level of a test multi-LOD shape: its triangles over the four corners of a square, the distance it ends at, its
/// blend and its flags; the x of its first corner is moved by this many ulp
struct SLevel
{
	uint Triangles;
	float DistMax;
	float BlendLength;
	uint8 Flags;
	int MoveUlp;
};

NL3D::CMeshGeom *levelGeom(const SLevel &level)
{
	NL3D::CMesh::CMeshBuild build;
	build.VertexFlags = NL3D::CVertexBuffer::PositionFlag;
	build.Vertices.push_back(NLMISC::CVector(0.25f, 0.f, 0.f));
	build.Vertices.push_back(NLMISC::CVector(1.f, 0.f, 0.f));
	build.Vertices.push_back(NLMISC::CVector(0.f, 0.f, 1.f));
	build.Vertices.push_back(NLMISC::CVector(1.f, 0.f, 1.f));
	for (int u = 0; u < level.MoveUlp; ++u)
		build.Vertices[0].x = nextafterf(build.Vertices[0].x, 2.f);
	build.Faces.resize(level.Triangles);
	for (uint f = 0; f < level.Triangles; ++f)
	{
		build.Faces[f].MaterialId = 0;
		for (uint k = 0; k < 3; ++k)
			build.Faces[f].Corner[k].Vertex = (sint32)((f + k) % 4);
	}
	NL3D::CMeshGeom *geom = new NL3D::CMeshGeom();
	geom->build(build, 1);
	return geom;
}

NL3D::CMeshMultiLod *multiLod(const std::vector<SLevel> &levels)
{
	NL3D::CMeshMultiLod::CMeshMultiLodBuild build;
	build.BaseMesh.Materials.resize(1);
	build.BaseMesh.Materials[0].initUnlit();
	build.LodMeshes.resize(levels.size());
	for (size_t l = 0; l < levels.size(); ++l)
	{
		build.LodMeshes[l].MeshGeom = levelGeom(levels[l]);
		build.LodMeshes[l].DistMax = levels[l].DistMax;
		build.LodMeshes[l].BlendLength = levels[l].BlendLength;
		build.LodMeshes[l].Flags = levels[l].Flags;
	}
	NL3D::CMeshMultiLod *mesh = new NL3D::CMeshMultiLod();
	mesh->build(build);
	return mesh;
}

/// Three levels: 4, 3 and 2 triangles, ending at 10, 20 and 30, the last two blended in
std::vector<SLevel> threeLevels()
{
	std::vector<SLevel> levels(3);
	for (uint l = 0; l < 3; ++l)
	{
		levels[l].Triangles = 4 - l;
		levels[l].DistMax = 10.f * (l + 1);
		levels[l].BlendLength = l ? 2.f : 0.f;
		levels[l].Flags = l ? TSlot::BlendIn : 0;
		levels[l].MoveUlp = 0;
	}
	levels[0].Flags |= TSlot::BlendOut;
	levels[1].Flags |= TSlot::BlendOut;
	return levels;
}

/// The comparison of two shapes; deletes them
SHAPECOMPARE::CComparison compared(NL3D::IShape *a, NL3D::IShape *b)
{
	SHAPECOMPARE::CComparison comparison;
	SHAPECOMPARE::compareShapes(a, b, SHAPECOMPARE::MaskNone, comparison);
	delete a;
	delete b;
	return comparison;
}

bool contains(const std::string &text, const std::string &part)
{
	return text.find(part) != std::string::npos;
}

void save(NL3D::IShape *shape, const std::string &path)
{
	NLMISC::COFile out;
	ASSERT_TRUE(out.open(path)) << path;
	NL3D::CShapeStream stream(shape);
	stream.serial(out);
}

} // namespace

// Two multi-LOD shapes of the same levels are equal: the levels are compared, as the mesh of a plain shape is
TEST(CUTMaxShapeCompare, TheLevelsOfTwoEqualMultiLodShapesAreEqual)
{
	const SHAPECOMPARE::CComparison c = compared(multiLod(threeLevels()), multiLod(threeLevels()));
	EXPECT_EQ(SHAPECOMPARE::VerdictEqual, c.Verdict) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  level 2 (CMeshGeom):\n    VB: 4 vs 4 verts")) << c.Text;
}

// A vertex of a level an ulp away is the float noise of two builds, as in the mesh of a plain shape; from the files, the
// pair is FLOATEQ
TEST(CUTMaxShapeCompare, ALevelWhoseVertexIsAnUlpAwayIsFloatNoise)
{
	std::vector<SLevel> moved = threeLevels();
	moved[1].MoveUlp = 1;
	NLUTPIPELINE::CScratchDir scratch("shape_compare_multi_lod_noise");
	NL3D::IShape *a = multiLod(threeLevels());
	NL3D::IShape *b = multiLod(moved);
	save(a, scratch.dir() + "a.shape");
	save(b, scratch.dir() + "b.shape");
	const SHAPECOMPARE::CComparison c = compared(a, b);
	EXPECT_EQ(SHAPECOMPARE::VerdictFloatNoise, c.Verdict) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  level 1 (CMeshGeom):\n    VB: 4 vs 4 verts")) << c.Text;
	EXPECT_TRUE(contains(c.Text, "    VB value 0: 1 comps differ (first vert 0), maxUlp 1")) << c.Text;

	std::string output;
	EXPECT_EQ(0, SHAPECOMPARE::compareShapeFiles(scratch.dir() + "a.shape", scratch.dir() + "b.shape", SHAPECOMPARE::MaskNone, output)) << output;
	EXPECT_TRUE(contains(output, "VERDICT FLOATEQ\n")) << output;
}

// A level that ends at another distance differs, and the line says which level, its distances and the range it is drawn
// over
TEST(CUTMaxShapeCompare, ALevelThatEndsAtAnotherDistanceDiffers)
{
	std::vector<SLevel> farther = threeLevels();
	farther[1].DistMax = 25.f;
	const SHAPECOMPARE::CComparison c = compared(multiLod(threeLevels()), multiLod(farther));
	EXPECT_EQ(SHAPECOMPARE::VerdictDiffers, c.Verdict) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  level 1: distance 20 vs 25 (drawn from 8 to 20 vs from 8 to 25)\n")) << c.Text;
	EXPECT_FALSE(contains(c.Text, "  level 2: blend length")) << c.Text;
}

// A level with another mesh differs, and its lines are under the line of that level
TEST(CUTMaxShapeCompare, ALevelWithAnotherMeshDiffers)
{
	std::vector<SLevel> other = threeLevels();
	other[2].Triangles = 3;
	const SHAPECOMPARE::CComparison c = compared(multiLod(threeLevels()), multiLod(other));
	EXPECT_EQ(SHAPECOMPARE::VerdictDiffers, c.Verdict) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  level 2 (CMeshGeom):\n    VB: 4 vs 4 verts")) << c.Text;
	EXPECT_TRUE(contains(c.Text, "    rdrpass 0 indexes 6 vs 9\n")) << c.Text;
	EXPECT_FALSE(contains(c.Text, "  level 0: ")) << c.Text;
}

// A level whose flags differ (blended in, a coarse mesh) differs, and the line names the flags
TEST(CUTMaxShapeCompare, ALevelWithOtherFlagsDiffers)
{
	std::vector<SLevel> other = threeLevels();
	other[2].Flags = TSlot::CoarseMesh;
	const SHAPECOMPARE::CComparison c = compared(multiLod(threeLevels()), multiLod(other));
	EXPECT_EQ(SHAPECOMPARE::VerdictDiffers, c.Verdict) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  level 2: flags blend in vs coarse mesh\n")) << c.Text;
}
