/**
 * \file ut_max_shape_compare.test.cpp
 * \brief The comparison of two shapes as parsed (the compare mode of the shape tool, SHAPECOMPARE), on shapes built in
 * memory: the levels of two multi-LOD shapes, equal, within float noise, at another distance, with another mesh; two
 * MRM shapes of the same finest level and another collapse, and of a finest level that differs in one normal.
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

#include <nel/3d/flare_shape.h>
#include <nel/3d/material.h>
#include <nel/3d/mesh.h>
#include <nel/3d/mesh_mrm.h>
#include <nel/3d/mesh_mrm_skinned.h>
#include <nel/3d/mesh_multi_lod.h>
#include <nel/3d/meshvp_wind_tree.h>
#include <nel/3d/index_buffer.h>
#include <nel/3d/mrm_parameters.h>
#include <nel/3d/seg_remanence_shape.h>
#include <nel/3d/shadow_skin.h>
#include <nel/3d/shape.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/vertex_buffer.h>
#include <nel/3d/water_shape.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <vector>

#include "../3d/nel_gltf/shape_export_bytes.h"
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

/// The squares of the test grid of MRM meshes along x and y
const uint s_GridSquares = 8;

/// The vertex at the middle of the grid, away from its border
const uint s_MiddleVertex = (s_GridSquares / 2) * (s_GridSquares + 1) + s_GridSquares / 2;

/** A flat grid of squares at the height 1, two triangles a square, a normal up and texture coordinates that repeat the
 *	positions, so that the collapse of its MRM is decided by the order of equal costs. Skinned, each vertex is bound to
 *	the bone of the quarter of the grid it is in and to the next one. The faces are given in their order, or the other
 *	way round.
 */
NL3D::CMesh::CMeshBuild grid(bool skinned, bool reversed = false, uint squares = s_GridSquares)
{
	NL3D::CMesh::CMeshBuild mb;
	mb.VertexFlags = NL3D::CVertexBuffer::PositionFlag | NL3D::CVertexBuffer::NormalFlag | NL3D::CVertexBuffer::TexCoord0Flag;
	const uint n = squares;
	for (uint y = 0; y <= n; ++y)
		for (uint x = 0; x <= n; ++x)
			mb.Vertices.push_back(NLMISC::CVector(x * 0.25f, y * 0.25f, 1.f));
	if (skinned)
	{
		mb.VertexFlags |= NL3D::CVertexBuffer::PaletteSkinFlag;
		mb.SkinWeights.resize(mb.Vertices.size());
		for (uint y = 0; y <= n; ++y)
			for (uint x = 0; x <= n; ++x)
			{
				NL3D::CMesh::CSkinWeight &skin = mb.SkinWeights[y * (n + 1) + x];
				const uint bone = (x < n / 2 ? 0 : 1) + (y < n / 2 ? 0 : 2);
				skin.MatrixId[0] = bone;
				skin.Weights[0] = 0.75f;
				skin.MatrixId[1] = (bone + 1) % 4;
				skin.Weights[1] = 0.25f;
			}
		mb.BonesNames.push_back("Bip01 Pelvis");
		mb.BonesNames.push_back("Bip01 Spine");
		mb.BonesNames.push_back("Bip01 L Thigh");
		mb.BonesNames.push_back("Bip01 R Thigh");
	}
	for (uint y = 0; y < n; ++y)
		for (uint x = 0; x < n; ++x)
		{
			const sint32 v00 = (sint32)(y * (n + 1) + x), v10 = v00 + 1, v01 = v00 + (sint32)(n + 1), v11 = v01 + 1;
			const sint32 corners[2][3] = { { v00, v10, v11 }, { v00, v11, v01 } };
			for (uint t = 0; t < 2; ++t)
			{
				NL3D::CMesh::CFace face;
				face.MaterialId = 0;
				face.SmoothGroup = 1;
				for (uint k = 0; k < 3; ++k)
				{
					const NLMISC::CVector &p = mb.Vertices[corners[t][k]];
					face.Corner[k].Vertex = corners[t][k];
					face.Corner[k].Normal = NLMISC::CVector(0.f, 0.f, 1.f);
					face.Corner[k].Uvws[0] = NLMISC::CUVW(p.x, p.y, 0.f);
				}
				mb.Faces.push_back(face);
			}
		}
	if (reversed)
		std::reverse(mb.Faces.begin(), mb.Faces.end());
	return mb;
}

/// The grid with the x of its middle vertex an ulp larger (its texture coordinates as they were): the edges from it are
/// no longer as long as the others, whose costs were equal
NL3D::CMesh::CMeshBuild gridMovedByAnUlp(bool skinned)
{
	NL3D::CMesh::CMeshBuild mb = grid(skinned);
	mb.Vertices[s_MiddleVertex].x = nextafterf(mb.Vertices[s_MiddleVertex].x, 2.f);
	return mb;
}

NL3D::CMeshBase::CMeshBaseBuild oneMaterial()
{
	NL3D::CMeshBase::CMeshBaseBuild base;
	base.Materials.resize(1);
	base.Materials[0].initLighted();
	return base;
}

/// The MRM shape of a mesh: of the class of skinned MRMs for a skinned mesh, of the general class otherwise
NL3D::IShape *mrmShape(NL3D::CMesh::CMeshBuild mb)
{
	NL3D::CMeshBase::CMeshBaseBuild base = oneMaterial();
	NL3D::CMRMParameters params;
	if (!mb.SkinWeights.empty())
	{
		NL3D::CMeshMRMSkinned *skinned = new NL3D::CMeshMRMSkinned();
		skinned->build(base, mb, params);
		return skinned;
	}
	NL3D::CMeshMRM *mrm = new NL3D::CMeshMRM();
	std::vector<NL3D::CMesh::CMeshBuild *> blendShapes;
	mrm->build(base, mb, blendShapes, params);
	return mrm;
}

/// A multi-LOD shape of an MRM level and a plain one
NL3D::IShape *multiLodWithAnMrmLevel(NL3D::CMesh::CMeshBuild mb)
{
	NL3D::CMeshMultiLod::CMeshMultiLodBuild build;
	build.BaseMesh = oneMaterial();
	build.LodMeshes.resize(2);
	NL3D::CMeshMRMGeom *mrm = new NL3D::CMeshMRMGeom();
	std::vector<NL3D::CMesh::CMeshBuild *> blendShapes;
	mrm->build(mb, blendShapes, 1, NL3D::CMRMParameters());
	build.LodMeshes[0].MeshGeom = mrm;
	build.LodMeshes[0].DistMax = 50.f;
	SLevel plain = { 2, 0.f, 0.f, 0, 0 };
	build.LodMeshes[1].MeshGeom = levelGeom(plain);
	build.LodMeshes[1].DistMax = 200.f;
	NL3D::CMeshMultiLod *mesh = new NL3D::CMeshMultiLod();
	mesh->build(build);
	return mesh;
}

/// A plain mesh of the grid, its geometry given a vertex program when one is given
NL3D::CMesh *plainMesh(NL3D::IMeshVertexProgram *program = nullptr)
{
	NL3D::CMeshBase::CMeshBaseBuild base = oneMaterial();
	NL3D::CMesh::CMeshBuild mb = grid(false);
	mb.MeshVertexProgram = program;
	NL3D::CMesh *mesh = new NL3D::CMesh();
	mesh->build(base, mb);
	return mesh;
}

/// An MRM of the grid with a blend shape that moves its middle vertex up by dz, the faces in their order or the other way
/// round
NL3D::IShape *mrmWithABlendShape(float dz, bool reversed = false)
{
	NL3D::CMeshBase::CMeshBaseBuild base = oneMaterial();
	base.BSNames.push_back("up");
	base.DefaultBSFactors.push_back(0.f);
	NL3D::CMesh::CMeshBuild mb = grid(false, reversed);
	NL3D::CMesh::CMeshBuild target = mb;
	target.Vertices[s_MiddleVertex].z += dz;
	std::vector<NL3D::CMesh::CMeshBuild *> blendShapes(1, &target);
	NL3D::CMeshMRM *mrm = new NL3D::CMeshMRM();
	mrm->build(base, mb, blendShapes, NL3D::CMRMParameters());
	return mrm;
}

/// An MRM of the grid with a vertex program, the faces in their order or the other way round
NL3D::IShape *mrmWithAVertexProgram(NL3D::IMeshVertexProgram *program, bool reversed)
{
	NL3D::CMeshBase::CMeshBaseBuild base = oneMaterial();
	NL3D::CMesh::CMeshBuild mb = grid(false, reversed);
	mb.MeshVertexProgram = program;
	std::vector<NL3D::CMesh::CMeshBuild *> blendShapes;
	NL3D::CMeshMRM *mrm = new NL3D::CMeshMRM();
	mrm->build(base, mb, blendShapes, NL3D::CMRMParameters());
	return mrm;
}

/// Saves two shapes and compares the files; returns the exit code of the compare mode
int comparedFiles(NL3D::IShape *a, NL3D::IShape *b, const std::string &name, std::string &output)
{
	NLUTPIPELINE::CScratchDir scratch(name);
	save(a, scratch.dir() + "a.shape");
	save(b, scratch.dir() + "b.shape");
	delete a;
	delete b;
	return SHAPECOMPARE::compareShapeFiles(scratch.dir() + "a.shape", scratch.dir() + "b.shape", SHAPECOMPARE::MaskNone, output);
}

} // namespace

// Two multi-LOD shapes of the same levels are equal: the levels are compared, as the mesh of a plain shape is
TEST(CUTMaxShapeCompare, TheLevelsOfTwoEqualMultiLodShapesAreEqual)
{
	const SHAPECOMPARE::CComparison c = compared(multiLod(threeLevels()), multiLod(threeLevels()));
	EXPECT_EQ(SHAPECOMPARE::VerdictEqual, c.Verdict) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  level 2 (CMeshGeom):\n    VB: 4 vs 4 verts")) << c.Text;
}

// Under the masks of the lightmaps and of the mapping plugin, a level without normals in either shape (as the vertex
// format of a coarse mesh is) is compared as any other: two multi-LOD shapes of the same levels of positions only are
// equal; a mesh with normals and the same without them differ in the base flags of their vertices
TEST(CUTMaxShapeCompare, ALevelWithoutNormalsInEitherShapeIsEqualUnderTheMasks)
{
	const SHAPECOMPARE::TMask masks[] = { SHAPECOMPARE::MaskLightmap, SHAPECOMPARE::MaskMapExt };
	for (SHAPECOMPARE::TMask mask : masks)
	{
		SCOPED_TRACE((int)mask);
		NL3D::IShape *a = multiLod(threeLevels());
		NL3D::IShape *b = multiLod(threeLevels());
		SHAPECOMPARE::CComparison c;
		SHAPECOMPARE::compareShapes(a, b, mask, c);
		delete a;
		delete b;
		EXPECT_EQ(SHAPECOMPARE::VerdictEqual, c.Verdict) << c.Text;
		EXPECT_FALSE(contains(c.Text, "base flags")) << c.Text;

		NL3D::CMeshBase::CMeshBaseBuild base = oneMaterial();
		NL3D::CMesh::CMeshBuild mb = grid(false);
		mb.VertexFlags &= ~NL3D::CVertexBuffer::NormalFlag;
		NL3D::CMesh *withoutNormals = new NL3D::CMesh();
		withoutNormals->build(base, mb);
		NL3D::IShape *withNormals = plainMesh();
		SHAPECOMPARE::CComparison d;
		SHAPECOMPARE::compareShapes(withNormals, withoutNormals, mask, d);
		delete withNormals;
		delete withoutNormals;
		EXPECT_EQ(SHAPECOMPARE::VerdictDiffers, d.Verdict) << d.Text;
		EXPECT_TRUE(contains(d.Text, "  VB base flags 0x3 vs 0x1 under the mask")) << d.Text;
	}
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

// A file whose shape cannot be read is a pair that differs, under a mask too, with a line that names the file and says what
// the reader said (a copy of a shape of the same size, 32 bytes changed at its start)
TEST(CUTMaxShapeCompare, AShapeThatCannotBeReadDiffers)
{
	NLUTPIPELINE::CScratchDir scratch("shape_compare_unreadable");
	const std::string a = scratch.dir() + "a.shape", b = scratch.dir() + "b.shape";
	NL3D::IShape *shape = multiLod(threeLevels());
	save(shape, a);
	delete shape;
	std::vector<uint8> bytes;
	{
		NLMISC::CIFile in;
		ASSERT_TRUE(in.open(a));
		bytes.resize(in.getFileSize());
		in.serialBuffer(&bytes[0], (uint)bytes.size());
	}
	ASSERT_GT(bytes.size(), 32u);
	for (uint i = 0; i < 32; ++i)
		bytes[i] ^= 0x5a;
	{
		NLMISC::COFile out;
		ASSERT_TRUE(out.open(b));
		out.serialBuffer(&bytes[0], (uint)bytes.size());
	}
	const SHAPECOMPARE::TMask masks[] = { SHAPECOMPARE::MaskNone, SHAPECOMPARE::MaskLightmap, SHAPECOMPARE::MaskMapExt };
	for (SHAPECOMPARE::TMask mask : masks)
	{
		std::string output;
		EXPECT_EQ(1, SHAPECOMPARE::compareShapeFiles(a, b, mask, output)) << output;
		EXPECT_TRUE(contains(output, "  " + b + ": its shape cannot be read: ")) << output;
		EXPECT_FALSE(contains(output, "  " + a + ": its shape cannot be read")) << output;
		EXPECT_TRUE(contains(output, "VERDICT DIFF\n")) << output;
	}
}

// A shape of the current stream versions (a vertex buffer of version 4, an index buffer of version 3) is read by the
// compare mode, and a vertex an ulp away is said
TEST(CUTMaxShapeCompare, AShapeOfTheCurrentStreamVersionsIsRead)
{
	NLUTPIPELINE::CScratchDir scratch("shape_compare_current_versions");
	std::vector<SLevel> moved = threeLevels();
	moved[1].MoveUlp = 1;
	NL3D::IShape *a = multiLod(threeLevels());
	NL3D::IShape *b = multiLod(moved);
	save(a, scratch.dir() + "a.shape");
	save(b, scratch.dir() + "b.shape");
	delete a;
	delete b;
	std::string output;
	const int result = SHAPECOMPARE::compareShapeFiles(scratch.dir() + "a.shape", scratch.dir() + "b.shape", SHAPECOMPARE::MaskNone, output);
	EXPECT_EQ(0, result) << output;
	EXPECT_FALSE(contains(output, "cannot be read")) << output;
	EXPECT_TRUE(contains(output, "  class: CMeshMultiLod vs CMeshMultiLod\n")) << output;
	EXPECT_TRUE(contains(output, "    VB value 0: 1 comps differ (first vert 0), maxUlp 1")) << output;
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

// Two skinned MRMs of one mesh, one coordinate of it an ulp larger, away from the border: the finest levels are equal,
// the collapse differs (it reacts to the last bit of its input), and the class says so with what the collapse changed
TEST(CUTMaxShapeCompare, AnMrmOfACoordinateAnUlpAwayDiffersByItsCollapseOnly)
{
	const SHAPECOMPARE::CComparison c = compared(mrmShape(grid(true)), mrmShape(gridMovedByAnUlp(true)));
	ASSERT_EQ(SHAPECOMPARE::VerdictDiffers, c.Verdict) << "the precondition: the collapse differs; " << c.Text;
	EXPECT_EQ(SHAPECOMPARE::MrmCollapse, c.MrmClass) << c.Text << c.ClassLine;
	EXPECT_EQ(0u, c.ClassLine.find("FINEST EQUAL, COLLAPSE DIFFERS: ")) << c.ClassLine;
	EXPECT_TRUE(contains(c.Text, "  finest level: 81 vs 81 vertices, 128 vs 128 triangles\n")) << c.Text;
	EXPECT_FALSE(contains(c.Text, "  finest level: 1 vertices")) << c.Text;
}

// Two MRMs of one mesh whose faces are given in the other order: the same finest level in another order, and another
// collapse
TEST(CUTMaxShapeCompare, AnMrmOfFacesInAnotherOrderDiffersByItsCollapseOnly)
{
	const SHAPECOMPARE::CComparison c = compared(mrmShape(grid(false)), mrmShape(grid(false, true)));
	ASSERT_EQ(SHAPECOMPARE::VerdictDiffers, c.Verdict) << "the precondition: the collapse differs; " << c.Text;
	EXPECT_EQ(SHAPECOMPARE::MrmCollapse, c.MrmClass) << c.Text << c.ClassLine;
	EXPECT_TRUE(contains(c.Text, "  finest level: 81 vs 81 vertices, 128 vs 128 triangles\n")) << c.Text;
}

// Two MRMs of one mesh but the normal of one vertex: the finest level differs in normals only, one vertex of 81, whatever
// the collapse does
TEST(CUTMaxShapeCompare, AnMrmOfAnotherNormalDiffersInNormalsOnly)
{
	NL3D::CMesh::CMeshBuild tilted = grid(false);
	for (size_t f = 0; f < tilted.Faces.size(); ++f)
		for (uint k = 0; k < 3; ++k)
			if (tilted.Faces[f].Corner[k].Vertex == (sint32)s_MiddleVertex)
				tilted.Faces[f].Corner[k].Normal = NLMISC::CVector(0.1f, 0.f, 1.f).normed();
	const SHAPECOMPARE::CComparison c = compared(mrmShape(grid(false)), mrmShape(tilted));
	EXPECT_EQ(SHAPECOMPARE::VerdictDiffers, c.Verdict) << c.Text;
	EXPECT_EQ(SHAPECOMPARE::MrmFinestDiffers, c.MrmClass) << c.Text << c.ClassLine;
	EXPECT_TRUE(c.NormalsOnly) << c.ClassLine;
	EXPECT_EQ("FINEST DIFFERS: normals only (1 of 81 vertices)", c.ClassLine) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  finest level: 1 vertices differ in their normal only (largest difference 0.0995")) << c.Text;
}

// The same for a moved vertex of a skinned MRM: positions, not normals only
TEST(CUTMaxShapeCompare, AnMrmOfAMovedVertexDiffersInPositions)
{
	NL3D::CMesh::CMeshBuild moved = grid(true);
	moved.Vertices[s_MiddleVertex].z += 0.01f;
	const SHAPECOMPARE::CComparison c = compared(mrmShape(grid(true)), mrmShape(moved));
	EXPECT_EQ(SHAPECOMPARE::MrmFinestDiffers, c.MrmClass) << c.Text << c.ClassLine;
	EXPECT_FALSE(c.NormalsOnly) << c.ClassLine;
	EXPECT_EQ("FINEST DIFFERS: positions 1 (81 vs 81 vertices, 128 vs 128 triangles)", c.ClassLine) << c.Text;
}

// A multi-LOD shape whose MRM level differs by its collapse only (its faces given in the other order) is of the class of
// the collapse, the level named; the polygon counts the build derives from the faces of that level's coarsest step are
// no field of their own. A grid of 15 x 15 squares: in the two orders its coarsest step ends on another count of faces
// (a last collapse of one face on its border or of two inside).
TEST(CUTMaxShapeCompare, AMultiLodShapeOfAnMrmLevelOfAnotherCollapseDiffersByItsCollapseOnly)
{
	const SHAPECOMPARE::CComparison c = compared(multiLodWithAnMrmLevel(grid(false, false, 15)), multiLodWithAnMrmLevel(grid(false, true, 15)));
	ASSERT_EQ(SHAPECOMPARE::VerdictDiffers, c.Verdict) << "the precondition: the collapse differs; " << c.Text;
	ASSERT_TRUE(contains(c.Text, "  level 0: polygons ")) << "the precondition: the polygon counts differ; " << c.Text;
	EXPECT_EQ(SHAPECOMPARE::MrmCollapse, c.MrmClass) << c.Text << c.ClassLine;
	EXPECT_EQ(0u, c.ClassLine.find("FINEST EQUAL, COLLAPSE DIFFERS: level 0: ")) << c.ClassLine;
	EXPECT_TRUE(contains(c.Text, "  level 0 (CMeshMRMGeom):\n")) << c.Text;
}

// ---------------------------------------------------------------------------------------------
// The fields besides the geometry and the materials

// Two multi-LOD shapes of the same levels, one animated automatically: the files are of the same size, and the pair
// differs in that field, which the line names
TEST(CUTMaxShapeCompare, AMultiLodShapeAnimatedAutomaticallyDiffers)
{
	NL3D::CMeshMultiLod *animated = multiLod(threeLevels());
	animated->setAutoAnim(true);
	std::string output;
	EXPECT_EQ(1, comparedFiles(multiLod(threeLevels()), animated, "shape_compare_auto_anim", output)) << output;
	EXPECT_TRUE(contains(output, "  automatic animation: no vs yes\n")) << output;
	EXPECT_TRUE(contains(output, "VERDICT DIFF\n")) << output;
}

// A plain mesh of another dist max, or of another pivot, differs
TEST(CUTMaxShapeCompare, AMeshOfAnotherDistMaxOrPivotDiffers)
{
	NL3D::CMesh *farther = plainMesh();
	farther->setDistMax(50.f);
	SHAPECOMPARE::CComparison c = compared(plainMesh(), farther);
	EXPECT_EQ(SHAPECOMPARE::VerdictDiffers, c.Verdict) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  dist max: -1 vs 50\n")) << c.Text;

	NL3D::CMesh *moved = plainMesh();
	moved->getDefaultPivot()->setDefaultValue(NLMISC::CVector(0.f, 0.f, 1.f));
	c = compared(plainMesh(), moved);
	EXPECT_EQ(SHAPECOMPARE::VerdictDiffers, c.Verdict) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  DefaultPivot: (0 0 0) vs (0 0 1)\n")) << c.Text;
}

// A plain mesh whose vertex program has other parameters differs, and one without a vertex program as well
TEST(CUTMaxShapeCompare, AMeshOfAnotherVertexProgramDiffers)
{
	NL3D::CMeshVPWindTree *program = new NL3D::CMeshVPWindTree();
	program->Frequency[1] = 2.f;
	SHAPECOMPARE::CComparison c = compared(plainMesh(new NL3D::CMeshVPWindTree()), plainMesh(program));
	EXPECT_EQ(SHAPECOMPARE::VerdictDiffers, c.Verdict) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  vertex program CMeshVPWindTree: its parameters differ\n")) << c.Text;

	c = compared(plainMesh(new NL3D::CMeshVPWindTree()), plainMesh());
	EXPECT_EQ(SHAPECOMPARE::VerdictDiffers, c.Verdict) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  vertex program: CMeshVPWindTree vs none\n")) << c.Text;

	c = compared(plainMesh(new NL3D::CMeshVPWindTree()), plainMesh(new NL3D::CMeshVPWindTree()));
	EXPECT_EQ(SHAPECOMPARE::VerdictEqual, c.Verdict) << c.Text;
}

// Two MRMs of the same mesh and collapse whose blend shape moves the middle vertex by another height: the buffers are the
// same, and the pair differs in the deltas of the blend shape
TEST(CUTMaxShapeCompare, AnMrmOfTheSameCollapseWithOtherBlendShapeDeltasDiffers)
{
	const SHAPECOMPARE::CComparison c = compared(mrmWithABlendShape(0.5f), mrmWithABlendShape(0.9f));
	EXPECT_EQ(SHAPECOMPARE::VerdictDiffers, c.Verdict) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  blend shape 0: its deltas differ\n")) << c.Text;
	EXPECT_EQ(SHAPECOMPARE::MrmNone, c.MrmClass) << c.ClassLine;
}

// An MRM of the same mesh and collapse with a shadow skin of a vertex moved differs; the same shadow skin in another
// order is float noise
TEST(CUTMaxShapeCompare, AnMrmOfTheSameCollapseWithAnotherShadowSkinDiffers)
{
	std::vector<NL3D::CShadowVertex> vertices(3);
	for (uint v = 0; v < 3; ++v)
	{
		vertices[v].Vertex = NLMISC::CVector((float)v, (float)(v % 2), 1.f);
		vertices[v].MatrixId = v % 2;
	}
	std::vector<uint32> triangles;
	triangles.push_back(0);
	triangles.push_back(1);
	triangles.push_back(2);
	NL3D::CMeshMRMSkinned *a = static_cast<NL3D::CMeshMRMSkinned *>(mrmShape(grid(true)));
	NL3D::CMeshMRMSkinned *b = static_cast<NL3D::CMeshMRMSkinned *>(mrmShape(grid(true)));
	NL3D::CMeshMRMSkinned *c2 = static_cast<NL3D::CMeshMRMSkinned *>(mrmShape(grid(true)));
	const_cast<NL3D::CMeshMRMSkinnedGeom &>(a->getMeshGeom()).setShadowMesh(vertices, triangles);
	std::vector<NL3D::CShadowVertex> moved = vertices;
	moved[2].Vertex.z = 2.f;
	const_cast<NL3D::CMeshMRMSkinnedGeom &>(b->getMeshGeom()).setShadowMesh(moved, triangles);
	std::vector<NL3D::CShadowVertex> turned(vertices.rbegin(), vertices.rend());
	std::vector<uint32> turnedTriangles;
	turnedTriangles.push_back(2);
	turnedTriangles.push_back(1);
	turnedTriangles.push_back(0);
	const_cast<NL3D::CMeshMRMSkinnedGeom &>(c2->getMeshGeom()).setShadowMesh(turned, turnedTriangles);
	NL3D::CMeshMRMSkinned *a2 = static_cast<NL3D::CMeshMRMSkinned *>(mrmShape(grid(true)));
	const_cast<NL3D::CMeshMRMSkinnedGeom &>(a2->getMeshGeom()).setShadowMesh(vertices, triangles);

	SHAPECOMPARE::CComparison c = compared(a, b);
	EXPECT_EQ(SHAPECOMPARE::VerdictDiffers, c.Verdict) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  shadow skin: positions 1 (3 vs 3 vertices, 1 vs 1 triangles)\n")) << c.Text;

	c = compared(a2, c2);
	EXPECT_EQ(SHAPECOMPARE::VerdictFloatNoise, c.Verdict) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  shadow skin: equal as sets within float noise (3 vertices, 1 triangles)\n")) << c.Text;
}

// ---------------------------------------------------------------------------------------------
// Stream versions

/// A water shape over a square, with height maps
NL3D::CWaterShape *waterShape()
{
	NL3D::CWaterShape *water = new NL3D::CWaterShape();
	NLMISC::CPolygon2D square;
	square.Vertices.push_back(NLMISC::CVector2f(0.f, 0.f));
	square.Vertices.push_back(NLMISC::CVector2f(4.f, 0.f));
	square.Vertices.push_back(NLMISC::CVector2f(4.f, 4.f));
	square.Vertices.push_back(NLMISC::CVector2f(0.f, 4.f));
	water->setShape(square);
	// (the comparison reads the height maps, which a water shape of the export always has)
	for (uint k = 0; k < 2; ++k)
		water->setHeightMap(k, new NL3D::CTextureFile(NLMISC::toString("water_height_%u.tga", k)));
	return water;
}

/// waterShape() as the export plugin of 2004 wrote it: CWaterShape of version 4, without the last four fields of version
/// 7 (the realtime reflection, the fresnel bias, scale and power, the reflectivity of the environment map). The tools
/// write only version 7.
const uint8 s_WaterOfThePluginOf2004[] = {
	0x53, 0x48, 0x41, 0x50, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0b, 0x00, 0x00, 0x00,
	0x43, 0x57, 0x61, 0x74, 0x65, 0x72, 0x53, 0x68, 0x61, 0x70, 0x65, 0x04, 0x00, 0x04, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x40, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x80, 0x40, 0x00, 0x00, 0x80, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80,
	0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0c, 0x00, 0x00,
	0x00, 0x43, 0x54, 0x65, 0x78, 0x74, 0x75, 0x72, 0x65, 0x42, 0x75, 0x6d, 0x70, 0x03, 0x01, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x01,
	0x00, 0x00, 0x00, 0x01, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0c, 0x00, 0x00, 0x00,
	0x43, 0x54, 0x65, 0x78, 0x74, 0x75, 0x72, 0x65, 0x46, 0x69, 0x6c, 0x65, 0x01, 0x01, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x01, 0x00,
	0x00, 0x00, 0x01, 0x12, 0x00, 0x00, 0x00, 0x77, 0x61, 0x74, 0x65, 0x72, 0x5f, 0x68, 0x65, 0x69,
	0x67, 0x68, 0x74, 0x5f, 0x30, 0x2e, 0x74, 0x67, 0x61, 0x01, 0x00, 0x00, 0x01, 0x04, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x0c, 0x00, 0x00, 0x00, 0x43, 0x54, 0x65, 0x78, 0x74, 0x75, 0x72,
	0x65, 0x42, 0x75, 0x6d, 0x70, 0x03, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x05, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x0c, 0x00, 0x00, 0x00, 0x43, 0x54, 0x65, 0x78, 0x74, 0x75, 0x72, 0x65,
	0x46, 0x69, 0x6c, 0x65, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x12, 0x00, 0x00, 0x00, 0x77,
	0x61, 0x74, 0x65, 0x72, 0x5f, 0x68, 0x65, 0x69, 0x67, 0x68, 0x74, 0x5f, 0x31, 0x2e, 0x74, 0x67,
	0x61, 0x01, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80,
	0x3f, 0x00, 0x00, 0x80, 0x3f, 0x00, 0x00, 0x80, 0x3f, 0x00, 0x00, 0x80, 0x3f, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80,
	0x3f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x3f, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x3f, 0x00, 0x00, 0x80, 0x3f, 0x00, 0x00, 0x80, 0x3f, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x3f,
	0x9a, 0x99, 0x19, 0x3f, 0x00, 0x00, 0x40, 0x40, 0x00, 0x00, 0x00, 0x80, 0xbf, 0x01, 0x00, 0x00
};

/// Saves a water shape as the current serializer writes it (its stream version 7), and waterShape() as the export plugin
/// of 2004 wrote it (version 4, the version of the older reference exports), from its stored bytes
void saveWater(NL3D::CWaterShape *current, const std::string &currentPath, const std::string &olderPath)
{
	save(current, currentPath);
	delete current;
	std::string error;
	EXPECT_TRUE(NLGLTF::writeOutputFile(olderPath, std::vector<uint8>(s_WaterOfThePluginOf2004, s_WaterOfThePluginOf2004 + sizeof(s_WaterOfThePluginOf2004)), &error))
	    << error;
}

// A water shape of version 7 and the same of version 4 are of other sizes and are equal: the verdict is that of the
// fields, and a line says the versions
TEST(CUTMaxShapeCompare, TwoStreamVersionsOfTheSameShapeAreEqual)
{
	NLUTPIPELINE::CScratchDir scratch("shape_compare_water_versions");
	saveWater(waterShape(), scratch.dir() + "a.shape", scratch.dir() + "b.shape");
	std::string output;
	EXPECT_EQ(0, SHAPECOMPARE::compareShapeFiles(scratch.dir() + "a.shape", scratch.dir() + "b.shape", SHAPECOMPARE::MaskNone, output)) << output;
	EXPECT_TRUE(contains(output, "DIFF size ")) << output;
	EXPECT_TRUE(contains(output, "  stream version of the class of the shape: 7 vs 4\n")) << output;
	EXPECT_TRUE(contains(output, "VERDICT FLOATEQ\n")) << output;
}

// A field of version 5 of the water shape (its realtime reflection) set in the file of version 7: the file of version 4
// does not hold it, a line says that it differs and the pair does not; between two files of version 7 it differs
TEST(CUTMaxShapeCompare, AFieldOfANewerVersionThanAFileHoldsIsSaidAndNoDifference)
{
	NLUTPIPELINE::CScratchDir scratch("shape_compare_water_newer_field");
	NL3D::CWaterShape *reflecting = waterShape();
	reflecting->enableRealtimeReflection(true);
	saveWater(reflecting, scratch.dir() + "a.shape", scratch.dir() + "b.shape");
	std::string output;
	EXPECT_EQ(0, SHAPECOMPARE::compareShapeFiles(scratch.dir() + "a.shape", scratch.dir() + "b.shape", SHAPECOMPARE::MaskNone, output)) << output;
	EXPECT_TRUE(contains(output, "  newer field: realtime reflection: 1 vs 0 (a field of version 5 and later of the class; the files are of versions 7 and 4")) << output;

	NL3D::CWaterShape *a = waterShape(), *b = waterShape();
	b->enableRealtimeReflection(true);
	const SHAPECOMPARE::CComparison c = compared(a, b);
	EXPECT_EQ(SHAPECOMPARE::VerdictDiffers, c.Verdict) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  realtime reflection: 0 vs 1\n")) << c.Text;
}

// A water shape of another transition ratio, or another dist max, differs
TEST(CUTMaxShapeCompare, AWaterShapeOfAnotherTransitionRatioDiffers)
{
	NL3D::CWaterShape *a = waterShape(), *b = waterShape();
	b->setTransitionRatio(0.25f);
	b->setDistMax(80.f);
	const SHAPECOMPARE::CComparison c = compared(a, b);
	EXPECT_EQ(SHAPECOMPARE::VerdictDiffers, c.Verdict) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  TransitionRatio: 0.6 vs 0.25\n")) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  dist max: ")) << c.Text;
}

// ---------------------------------------------------------------------------------------------
// The class of an MRM pair whose collapse differs

// An MRM of the grid with a blend shape that moves its middle vertex up by 0.5, against the faces in the other order and
// the vertex moved by 0.9: the collapse differs, and so do the deltas of the blend shape at a vertex of the finest level,
// which the class says (the blend shapes follow the buffer and are values of its vertices)
TEST(CUTMaxShapeCompare, AnMrmOfOtherBlendShapeDeltasDiffersInItsFinestLevel)
{
	const SHAPECOMPARE::CComparison c = compared(mrmWithABlendShape(0.5f), mrmWithABlendShape(0.9f, true));
	ASSERT_EQ(SHAPECOMPARE::VerdictDiffers, c.Verdict) << c.Text;
	EXPECT_EQ(SHAPECOMPARE::MrmFinestDiffers, c.MrmClass) << c.Text << c.ClassLine;
	EXPECT_EQ("FINEST DIFFERS: blend shapes 1 (81 vs 81 vertices, 128 vs 128 triangles)", c.ClassLine) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  finest level: 1 vertices differ in their blend shapes only (largest difference 0.4")) << c.Text;
}

// The same blend shape in both, the faces in the other order: the collapse alone differs, and the class line says that
// the blend shapes of the coarser levels, which follow the collapse, are not compared
TEST(CUTMaxShapeCompare, AnMrmOfTheSameBlendShapesDiffersByItsCollapseAndSaysWhatIsNotCompared)
{
	const SHAPECOMPARE::CComparison c = compared(mrmWithABlendShape(0.5f), mrmWithABlendShape(0.5f, true));
	ASSERT_EQ(SHAPECOMPARE::VerdictDiffers, c.Verdict) << c.Text;
	EXPECT_EQ(SHAPECOMPARE::MrmCollapse, c.MrmClass) << c.Text << c.ClassLine;
	EXPECT_EQ(0u, c.ClassLine.find("FINEST EQUAL, COLLAPSE DIFFERS: ")) << c.ClassLine;
	EXPECT_TRUE(contains(c.ClassLine, " (not compared, as it follows the collapse: the blend shapes of the coarser levels)")) << c.ClassLine;
}

// An MRM whose vertex program has other parameters, the faces in the other order: the finest levels are equal, a field
// that does not follow from the collapse differs, and the class says so
TEST(CUTMaxShapeCompare, AnMrmOfAnotherVertexProgramIsOfTheClassOfOtherFields)
{
	NL3D::CMeshVPWindTree *program = new NL3D::CMeshVPWindTree();
	program->Frequency[0] = 3.f;
	const SHAPECOMPARE::CComparison c = compared(mrmWithAVertexProgram(new NL3D::CMeshVPWindTree(), false), mrmWithAVertexProgram(program, true));
	ASSERT_EQ(SHAPECOMPARE::VerdictDiffers, c.Verdict) << c.Text;
	EXPECT_EQ(SHAPECOMPARE::MrmOtherFields, c.MrmClass) << c.Text << c.ClassLine;
	EXPECT_EQ("FINEST EQUAL, OTHER FIELDS DIFFER", c.ClassLine) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  vertex program CMeshVPWindTree: its parameters differ\n")) << c.Text;
}

// ---------------------------------------------------------------------------------------------
// The cases of the comparison of the levels and of the finest level

// Under a mask (the UVs of the reference are garbage, its vertex set follows them), an MRM pair of another collapse has
// no class: the finest level is not compared
TEST(CUTMaxShapeCompare, AnMrmPairUnderAMaskHasNoClass)
{
	NL3D::IShape *a = mrmShape(grid(false)), *b = mrmShape(grid(false, true));
	SHAPECOMPARE::CComparison c;
	SHAPECOMPARE::compareShapes(a, b, SHAPECOMPARE::MaskMapExt, c);
	delete a;
	delete b;
	EXPECT_EQ(SHAPECOMPARE::MrmNone, c.MrmClass) << c.ClassLine;
	EXPECT_TRUE(c.ClassLine.empty()) << c.ClassLine;
	EXPECT_FALSE(contains(c.Text, "finest level")) << c.Text;
}

// In the output of the compare mode, the class line comes after the lines of the fields, before the verdict
TEST(CUTMaxShapeCompare, TheClassLineIsBeforeTheVerdict)
{
	std::string output;
	EXPECT_EQ(1, comparedFiles(mrmShape(grid(false)), mrmShape(grid(false, true)), "shape_compare_class_line", output)) << output;
	const std::string::size_type at = output.find("\nFINEST EQUAL, COLLAPSE DIFFERS: ");
	ASSERT_NE(std::string::npos, at) << output;
	const std::string::size_type end = output.find('\n', at + 1);
	EXPECT_EQ(output.size() - std::string("VERDICT DIFF\n").size() - 1, end) << output;
	EXPECT_TRUE(contains(output, "  finest level: 81 vs 81 vertices")) << output;
	EXPECT_LT(output.find("  finest level: 81 vs 81 vertices"), at) << output;
}

// Two multi-LOD shapes of another count of levels differ, and their levels are not compared one by one
TEST(CUTMaxShapeCompare, MultiLodShapesOfAnotherCountOfLevelsDiffer)
{
	std::vector<SLevel> two = threeLevels();
	two.pop_back();
	const SHAPECOMPARE::CComparison c = compared(multiLod(threeLevels()), multiLod(two));
	EXPECT_EQ(SHAPECOMPARE::VerdictDiffers, c.Verdict) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  levels: 3 vs 2\n")) << c.Text;
	EXPECT_FALSE(contains(c.Text, "  level 0 (")) << c.Text;
}

// A level whose mesh is of another class (an MRM against a plain mesh) differs, and the line names the classes
TEST(CUTMaxShapeCompare, ALevelOfAnotherMeshClassDiffers)
{
	NL3D::CMeshMultiLod::CMeshMultiLodBuild build;
	build.BaseMesh = oneMaterial();
	build.LodMeshes.resize(2);
	SLevel plain = { 2, 0.f, 0.f, 0, 0 };
	build.LodMeshes[0].MeshGeom = levelGeom(plain);
	build.LodMeshes[0].DistMax = 50.f;
	build.LodMeshes[1].MeshGeom = levelGeom(plain);
	build.LodMeshes[1].DistMax = 200.f;
	NL3D::CMeshMultiLod *plainLevels = new NL3D::CMeshMultiLod();
	plainLevels->build(build);
	const SHAPECOMPARE::CComparison c = compared(multiLodWithAnMrmLevel(grid(false)), plainLevels);
	EXPECT_EQ(SHAPECOMPARE::VerdictDiffers, c.Verdict) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  level 0: mesh CMeshMRMGeom vs CMeshGeom\n")) << c.Text;
}

/// The grid with its middle vertex doubled: the second at x + secondDx, the first moved by firstDx, the faces of the
/// right of the middle vertex on the second; the faces in their order or the other way round
NL3D::CMesh::CMeshBuild gridWithADoubledVertex(float firstDx, float secondDx, bool reversed)
{
	NL3D::CMesh::CMeshBuild mb = grid(false, reversed);
	const sint32 second = (sint32)mb.Vertices.size();
	mb.Vertices.push_back(mb.Vertices[s_MiddleVertex]);
	mb.Vertices.back().x += secondDx;
	mb.Vertices[s_MiddleVertex].x += firstDx;
	for (size_t f = 0; f < mb.Faces.size(); ++f)
	{
		bool right = true;
		for (uint k = 0; k < 3; ++k)
			if (mb.Faces[f].Corner[k].Vertex != (sint32)s_MiddleVertex)
				right = right && mb.Vertices[mb.Faces[f].Corner[k].Vertex].x >= mb.Vertices[s_MiddleVertex].x - 0.01f;
		for (uint k = 0; k < 3 && right; ++k)
			if (mb.Faces[f].Corner[k].Vertex == (sint32)s_MiddleVertex)
				mb.Faces[f].Corner[k].Vertex = second;
	}
	return mb;
}

// Two near-duplicate vertices of the finest level within the tolerances of each other, which the first pass of the pairing
// pairs crosswise (the first of A with the second of B, nearer): their triangles are the same corner by corner, and the
// finest levels are equal
TEST(CUTMaxShapeCompare, NearDuplicateVerticesPairedCrosswiseAreEqual)
{
	const SHAPECOMPARE::CComparison c = compared(mrmShape(gridWithADoubledVertex(0.f, 1.5e-6f, false)), mrmShape(gridWithADoubledVertex(1.4e-6f, 0.1e-6f, true)));
	ASSERT_EQ(SHAPECOMPARE::VerdictDiffers, c.Verdict) << "the precondition: the collapse differs; " << c.Text;
	EXPECT_EQ(SHAPECOMPARE::MrmCollapse, c.MrmClass) << c.Text << c.ClassLine;
	EXPECT_TRUE(contains(c.Text, "  finest level: 82 vs 82 vertices, 128 vs 128 triangles\n")) << c.Text;
	EXPECT_FALSE(contains(c.Text, "  finest level: 1 ")) << c.Text;
}

// A triangle of the finest level turned the other way, and one of another material: the class counts the triangles of
// each level that the other does not have, and the triangles of another material
TEST(CUTMaxShapeCompare, TheClassCountsTrianglesOfOneLevelOnlyAndOfAnotherMaterial)
{
	NL3D::CMesh::CMeshBuild turned = grid(false);
	std::swap(turned.Faces[0].Corner[1], turned.Faces[0].Corner[2]);
	SHAPECOMPARE::CComparison c = compared(mrmShape(grid(false)), mrmShape(turned));
	EXPECT_EQ(SHAPECOMPARE::MrmFinestDiffers, c.MrmClass) << c.Text << c.ClassLine;
	EXPECT_EQ("FINEST DIFFERS: triangles 2 (81 vs 81 vertices, 128 vs 128 triangles)", c.ClassLine) << c.Text;

	NL3D::CMeshBase::CMeshBaseBuild twoMaterials = oneMaterial();
	twoMaterials.Materials.push_back(twoMaterials.Materials[0]);
	twoMaterials.Materials[1].setDoubleSided(true);
	NL3D::CMesh::CMeshBuild other = grid(false), same = grid(false);
	other.Faces[0].MaterialId = 1;
	NL3D::CMeshMRM *a = new NL3D::CMeshMRM(), *b = new NL3D::CMeshMRM();
	std::vector<NL3D::CMesh::CMeshBuild *> blendShapes;
	NL3D::CMeshBase::CMeshBaseBuild baseA = twoMaterials, baseB = twoMaterials;
	a->build(baseA, same, blendShapes, NL3D::CMRMParameters());
	b->build(baseB, other, blendShapes, NL3D::CMRMParameters());
	c = compared(a, b);
	EXPECT_EQ(SHAPECOMPARE::MrmFinestDiffers, c.MrmClass) << c.Text << c.ClassLine;
	EXPECT_TRUE(contains(c.ClassLine, "materials 1 (81 vs 81 vertices, 128 vs 128 triangles)")) << c.ClassLine;
}

// ---------------------------------------------------------------------------------------------
// Remanence

/// A remanence of two corners, the second at the height given
NL3D::CSegRemanenceShape *remanence(float height)
{
	NL3D::CSegRemanenceShape *shape = new NL3D::CSegRemanenceShape();
	shape->setNumSlices(8);
	shape->setSliceTime(0.02f);
	shape->setNumCorners(2);
	shape->setCorner(0, NLMISC::CVector(0.f, 0.f, 0.f));
	shape->setCorner(1, NLMISC::CVector(0.f, 0.f, height));
	NLMISC::CAABBox box;
	box.setMinMax(NLMISC::CVector(0.f, 0.f, 0.f), NLMISC::CVector(0.f, 0.f, 1.f));
	shape->setBBox(box);
	// (a new remanence leaves its default transform and the fields of its material as they were in memory)
	shape->getDefaultPos()->setDefaultValue(NLMISC::CVector::Null);
	shape->getDefaultRotQuat()->setDefaultValue(NLMISC::CQuat::Identity);
	shape->getDefaultScale()->setDefaultValue(NLMISC::CVector(1.f, 1.f, 1.f));
	NL3D::CMaterial material;
	material.initUnlit();
	shape->setMaterial(material);
	return shape;
}

// A remanence whose corner moved beyond float noise differs; moved by an ulp it is float noise
TEST(CUTMaxShapeCompare, ARemanenceOfAMovedCornerDiffers)
{
	SHAPECOMPARE::CComparison c = compared(remanence(1.f), remanence(1.5f));
	EXPECT_EQ(SHAPECOMPARE::VerdictDiffers, c.Verdict) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  Corner[1] (0,0,1) vs (0,0,1.5)\n")) << c.Text;

	c = compared(remanence(1.f), remanence(nextafterf(1.f, 2.f)));
	EXPECT_EQ(SHAPECOMPARE::VerdictFloatNoise, c.Verdict) << c.Text;

	NL3D::CSegRemanenceShape *slower = remanence(1.f);
	slower->setSliceTime(0.05f);
	c = compared(remanence(1.f), slower);
	EXPECT_EQ(SHAPECOMPARE::VerdictDiffers, c.Verdict) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  SliceTime: 0.0199999996 vs 0.0500000007\n")) << c.Text;
}

// ---------------------------------------------------------------------------------------------
// The edges of the values

// The first level of a multi-LOD shape is drawn from the camera on, whatever its blend length: the line of a distance that
// differs says it is drawn from 0
TEST(CUTMaxShapeCompare, TheFirstLevelIsDrawnFromTheCameraOn)
{
	std::vector<SLevel> blended = threeLevels(), farther = threeLevels();
	blended[0].BlendLength = 2.f;
	farther[0].BlendLength = 2.f;
	farther[0].DistMax = 12.f;
	const SHAPECOMPARE::CComparison c = compared(multiLod(blended), multiLod(farther));
	EXPECT_EQ(SHAPECOMPARE::VerdictDiffers, c.Verdict) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  level 0: distance 10 vs 12 (drawn from 0 to 10 vs from 0 to 12)\n")) << c.Text;
}

// A vertex of a set at a position that is not a number (a shadow skin of a vertex at NaN) differs from a vertex at a
// number in its position, whichever file holds it, and the vertices are sorted and paired all the same
TEST(CUTMaxShapeCompare, AVertexAtNaNDiffersInItsPosition)
{
	std::vector<NL3D::CShadowVertex> vertices(3);
	for (uint v = 0; v < 3; ++v)
	{
		vertices[v].Vertex = NLMISC::CVector((float)v, (float)(v % 2), 1.f);
		vertices[v].MatrixId = v % 2;
	}
	std::vector<NL3D::CShadowVertex> notANumber = vertices;
	notANumber[0].Vertex.x = std::numeric_limits<float>::quiet_NaN();
	std::vector<uint32> triangles;
	triangles.push_back(0);
	triangles.push_back(1);
	triangles.push_back(2);
	for (uint side = 0; side < 2; ++side)
	{
		NL3D::CMeshMRMSkinned *a = static_cast<NL3D::CMeshMRMSkinned *>(mrmShape(grid(true)));
		NL3D::CMeshMRMSkinned *b = static_cast<NL3D::CMeshMRMSkinned *>(mrmShape(grid(true)));
		const_cast<NL3D::CMeshMRMSkinnedGeom &>(a->getMeshGeom()).setShadowMesh(side ? notANumber : vertices, triangles);
		const_cast<NL3D::CMeshMRMSkinnedGeom &>(b->getMeshGeom()).setShadowMesh(side ? vertices : notANumber, triangles);
		const SHAPECOMPARE::CComparison c = compared(a, b);
		EXPECT_EQ(SHAPECOMPARE::VerdictDiffers, c.Verdict) << c.Text;
		EXPECT_TRUE(contains(c.Text, "  shadow skin: positions 1 (3 vs 3 vertices, 1 vs 1 triangles)\n")) << c.Text;
	}
}

namespace {

/// How the test grid is lightmapped, and what else of it is changed
enum TLightmapVariant
{
	/// Lightmap UVs that repeat the positions: the vertices are shared as in the grid
	LightmapShared,
	/// Lightmap UVs of their own at each corner of each face: every corner a vertex of its own, another packing
	LightmapSplit,
	/// As LightmapShared, every vertex moved 5 m along x and mirrored in z, the normals turned over
	LightmapMoved,
	/// As LightmapShared, the first UVs shifted by a quarter
	LightmapOtherUvs
};

/// The test grid with lightmap UVs (the second UV set)
NL3D::CMesh::CMeshBuild lightmappedGrid(TLightmapVariant variant)
{
	NL3D::CMesh::CMeshBuild mb = grid(false);
	mb.VertexFlags |= NL3D::CVertexBuffer::TexCoord1Flag;
	if (variant == LightmapMoved)
		for (size_t v = 0; v < mb.Vertices.size(); ++v)
			mb.Vertices[v] = NLMISC::CVector(mb.Vertices[v].x + 5.f, mb.Vertices[v].y, -mb.Vertices[v].z);
	for (size_t f = 0; f < mb.Faces.size(); ++f)
	{
		for (uint k = 0; k < 3; ++k)
		{
			NL3D::CMesh::CCorner &corner = mb.Faces[f].Corner[k];
			const NLMISC::CVector &p = grid(false).Vertices[corner.Vertex];
			corner.Uvws[1] = variant == LightmapSplit ? NLMISC::CUVW(0.01f * f + 0.003f * k, 0.5f, 0.f) : NLMISC::CUVW(p.x, p.y, 0.f);
			if (variant == LightmapMoved)
				corner.Normal = -corner.Normal;
			if (variant == LightmapOtherUvs)
				corner.Uvws[0].U += 0.25f;
		}
	}
	return mb;
}

/// The comparison of two shapes under the lightmap mask; deletes them
SHAPECOMPARE::CComparison comparedUnderTheLightmapMask(NL3D::IShape *a, NL3D::IShape *b)
{
	SHAPECOMPARE::CComparison comparison;
	SHAPECOMPARE::compareShapes(a, b, SHAPECOMPARE::MaskLightmap, comparison);
	delete a;
	delete b;
	return comparison;
}

NL3D::IShape *plainShape(const NL3D::CMesh::CMeshBuild &mb)
{
	NL3D::CMeshBase::CMeshBaseBuild base = oneMaterial();
	NL3D::CMesh::CMeshBuild build = mb;
	NL3D::CMesh *mesh = new NL3D::CMesh();
	mesh->build(base, build);
	return mesh;
}

/// A multi-LOD shape of a plain level of the mesh and a level of the grid without lightmap UVs
NL3D::IShape *multiLodOf(const NL3D::CMesh::CMeshBuild &mb)
{
	NL3D::CMeshMultiLod::CMeshMultiLodBuild build;
	build.BaseMesh = oneMaterial();
	build.LodMeshes.resize(2);
	NL3D::CMeshGeom *geom = new NL3D::CMeshGeom();
	NL3D::CMesh::CMeshBuild level = mb;
	geom->build(level, 1);
	build.LodMeshes[0].MeshGeom = geom;
	build.LodMeshes[0].DistMax = 50.f;
	NL3D::CMeshGeom *coarser = new NL3D::CMeshGeom();
	NL3D::CMesh::CMeshBuild unlit = grid(false);
	coarser->build(unlit, 1);
	build.LodMeshes[1].MeshGeom = coarser;
	build.LodMeshes[1].DistMax = 200.f;
	NL3D::CMeshMultiLod *mesh = new NL3D::CMeshMultiLod();
	mesh->build(build);
	return mesh;
}

} // namespace

// Under the lightmap mask the lightmap UVs, and the vertices split or shared on them, may differ: a mesh, an MRM and a
// multi-LOD level whose lightmaps are packed otherwise are equal
TEST(CUTMaxShapeCompare, AnotherPackingOfTheLightmapsIsEqualUnderTheLightmapMask)
{
	SHAPECOMPARE::CComparison c = comparedUnderTheLightmapMask(plainShape(lightmappedGrid(LightmapShared)), plainShape(lightmappedGrid(LightmapSplit)));
	EXPECT_EQ(SHAPECOMPARE::VerdictEqual, c.Verdict) << c.Text;
	c = comparedUnderTheLightmapMask(mrmShape(lightmappedGrid(LightmapShared)), mrmShape(lightmappedGrid(LightmapSplit)));
	EXPECT_EQ(SHAPECOMPARE::VerdictEqual, c.Verdict) << c.Text;
	c = comparedUnderTheLightmapMask(multiLodOf(lightmappedGrid(LightmapShared)), multiLodOf(lightmappedGrid(LightmapSplit)));
	EXPECT_EQ(SHAPECOMPARE::VerdictEqual, c.Verdict) << c.Text;
}

// Under the lightmap mask the positions, the normals and the first UVs are compared all the same: a mesh, an MRM and a
// multi-LOD level whose vertices moved, or whose first UVs changed, differ
TEST(CUTMaxShapeCompare, MovedVerticesDifferUnderTheLightmapMask)
{
	SHAPECOMPARE::CComparison c = comparedUnderTheLightmapMask(plainShape(lightmappedGrid(LightmapShared)), plainShape(lightmappedGrid(LightmapMoved)));
	EXPECT_EQ(SHAPECOMPARE::VerdictDiffers, c.Verdict) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  without the lightmap UVs: ")) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  bounding box: ")) << c.Text;
	c = comparedUnderTheLightmapMask(mrmShape(lightmappedGrid(LightmapShared)), mrmShape(lightmappedGrid(LightmapMoved)));
	EXPECT_EQ(SHAPECOMPARE::VerdictDiffers, c.Verdict) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  without the lightmap UVs: ")) << c.Text;
	c = comparedUnderTheLightmapMask(multiLodOf(lightmappedGrid(LightmapShared)), multiLodOf(lightmappedGrid(LightmapMoved)));
	EXPECT_EQ(SHAPECOMPARE::VerdictDiffers, c.Verdict) << c.Text;
	c = comparedUnderTheLightmapMask(plainShape(lightmappedGrid(LightmapShared)), plainShape(lightmappedGrid(LightmapOtherUvs)));
	EXPECT_EQ(SHAPECOMPARE::VerdictDiffers, c.Verdict) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  without the lightmap UVs: ")) << c.Text;
}

// ---------------------------------------------------------------------------------------------
// Flares: every field CFlareShape::serial saves is compared, by its kind

namespace {

/// A flare of two textured flares, attenuable, with a dazzle, at a finite distance, with an occlusion test mesh
NL3D::CFlareShape *flareShape()
{
	NL3D::CFlareShape *flare = new NL3D::CFlareShape();
	flare->setColor(NLMISC::CRGBA(255, 200, 100, 255));
	flare->setPersistence(0.5f);
	flare->setFlareSpacing(1.5f);
	flare->setAttenuable(true);
	flare->setAttenuationRange(0.75f);
	for (uint k = 0; k < 2; ++k)
	{
		flare->setTexture(k, new NL3D::CTextureFile(NLMISC::toString("flare_%u.tga", k)));
		flare->setSize(k, 0.25f + k);
		flare->setRelativePos(k, 0.5f * k);
	}
	flare->setFlareAtInfiniteDist(false);
	flare->setMaxViewDist(300.f);
	flare->setMaxViewDistRatio(0.8f);
	flare->enableDazzle(true);
	flare->setDazzleColor(NLMISC::CRGBA(10, 20, 30, 255));
	flare->setDazzleAttenuationRange(0.25f);
	flare->setOcclusionTestMeshName("flare_occlusion.shape");
	flare->setScaleWhenDisappear(true);
	flare->setSizeDisappear(0.5f);
	flare->setAngleDisappear(10.f);
	return flare;
}

} // namespace

// Two equal flares are equal
TEST(CUTMaxShapeCompare, TwoEqualFlaresAreEqual)
{
	const SHAPECOMPARE::CComparison c = compared(flareShape(), flareShape());
	EXPECT_EQ(SHAPECOMPARE::VerdictEqual, c.Verdict) << c.Text;
	EXPECT_FALSE(contains(c.Text, "are not compared")) << c.Text;
}

// A colour of another value differs: the colour of the flares and that of the dazzle
TEST(CUTMaxShapeCompare, AFlareOfAnotherColourDiffers)
{
	NL3D::CFlareShape *b = flareShape();
	b->setColor(NLMISC::CRGBA(255, 200, 101, 255));
	SHAPECOMPARE::CComparison c = compared(flareShape(), b);
	EXPECT_EQ(SHAPECOMPARE::VerdictDiffers, c.Verdict) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  flare colour: (255 200 100 255) vs (255 200 101 255)\n")) << c.Text;
	b = flareShape();
	b->setDazzleColor(NLMISC::CRGBA(10, 20, 31, 255));
	c = compared(flareShape(), b);
	EXPECT_EQ(SHAPECOMPARE::VerdictDiffers, c.Verdict) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  dazzle colour: ")) << c.Text;
}

// A float an ulp away is float noise, one further away differs: the size and the position of a flare, the spacing, the
// persistence, the ranges, the view distances and the disappearance
TEST(CUTMaxShapeCompare, AFlareFloatAnUlpAwayIsNoiseAndFurtherDiffers)
{
	NL3D::CFlareShape *b = flareShape();
	b->setSize(1, nextafterf(1.25f, 2.f));
	SHAPECOMPARE::CComparison c = compared(flareShape(), b);
	EXPECT_EQ(SHAPECOMPARE::VerdictFloatNoise, c.Verdict) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  flare 1 size: ")) << c.Text;
	b = flareShape();
	b->setRelativePos(1, 0.75f);
	b->setFlareSpacing(2.f);
	b->setPersistence(1.f);
	b->setAttenuationRange(0.5f);
	b->setMaxViewDist(200.f);
	b->setMaxViewDistRatio(0.5f);
	b->setDazzleAttenuationRange(0.5f);
	b->setSizeDisappear(0.25f);
	b->setAngleDisappear(20.f);
	c = compared(flareShape(), b);
	EXPECT_EQ(SHAPECOMPARE::VerdictDiffers, c.Verdict) << c.Text;
	for (const char *field : { "  flare 1 position: ", "  flare spacing: ", "  persistence: ", "  attenuation range: ", "  max view distance: ",
	         "  max view distance ratio: ", "  dazzle attenuation range: ", "  size when disappeared: ", "  angle when disappeared: " })
		EXPECT_TRUE(contains(c.Text, field)) << field << "\n"
		                                     << c.Text;
}

// A switch of another state differs; a field the stream holds under a switch that is off is not compared
TEST(CUTMaxShapeCompare, AFlareSwitchDiffersAndAFieldUnderASwitchOffIsNotCompared)
{
	NL3D::CFlareShape *b = flareShape();
	b->enableDazzle(false);
	b->setLookAtMode(false);
	b->setFirstFlareKeepSize(true);
	SHAPECOMPARE::CComparison c = compared(flareShape(), b);
	EXPECT_EQ(SHAPECOMPARE::VerdictDiffers, c.Verdict) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  dazzle: 1 vs 0\n")) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  look-at mode: 1 vs 0\n")) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  first flare keeps its size: 0 vs 1\n")) << c.Text;
	EXPECT_FALSE(contains(c.Text, "dazzle colour")) << c.Text;
	NL3D::CFlareShape *a = flareShape();
	b = flareShape();
	a->setAttenuable(false);
	b->setAttenuable(false);
	b->setAttenuationRange(0.5f);
	c = compared(a, b);
	EXPECT_EQ(SHAPECOMPARE::VerdictEqual, c.Verdict) << c.Text;
}

// A texture of another file, or a flare without its texture, differs; so does another occlusion test mesh
TEST(CUTMaxShapeCompare, AFlareOfAnotherTextureOrOcclusionMeshDiffers)
{
	NL3D::CFlareShape *b = flareShape();
	b->setTexture(1, new NL3D::CTextureFile("other.tga"));
	SHAPECOMPARE::CComparison c = compared(flareShape(), b);
	EXPECT_EQ(SHAPECOMPARE::VerdictDiffers, c.Verdict) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  flare 1 texture: file 'flare_1.tga' vs 'other.tga'\n")) << c.Text;
	b = flareShape();
	b->setTexture(1, NULL);
	c = compared(flareShape(), b);
	EXPECT_EQ(SHAPECOMPARE::VerdictDiffers, c.Verdict) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  flare 1 texture: ")) << c.Text;
	b = flareShape();
	b->setOcclusionTestMeshName("other_occlusion.shape");
	c = compared(flareShape(), b);
	EXPECT_EQ(SHAPECOMPARE::VerdictDiffers, c.Verdict) << c.Text;
	EXPECT_TRUE(contains(c.Text, "  occlusion test mesh: 'flare_occlusion.shape' vs 'other_occlusion.shape'\n")) << c.Text;
}

// ---------------------------------------------------------------------------------------------
// Stream versions of the export: a file of an older version and the same of the current one compare as equal

namespace {

/// The bytes of a file
std::vector<uint8> fileBytes(const std::string &path)
{
	std::vector<uint8> bytes;
	NLMISC::CIFile in;
	if (in.open(path))
	{
		bytes.resize(in.getFileSize());
		if (!bytes.empty())
			in.serialBuffer(&bytes[0], (uint)bytes.size());
	}
	return bytes;
}

/// The shapes of the tests of the stream versions: a multi-LOD of three levels, a plain mesh, an MRM and a skinned MRM
NL3D::IShape *versionTestShape(int s)
{
	switch (s)
	{
	case 0:
		return multiLod(threeLevels());
	case 1:
		return plainShape(grid(false));
	case 2:
		return mrmShape(grid(false));
	default:
		return mrmShape(grid(true));
	}
}

/// Two files of a shape read by the compare mode and by loadShapeFile: their fields are equal (the strict verdict of
/// compareShapes with the stream versions of the files)
void expectFieldsEqual(const std::string &a, const std::string &b)
{
	std::string output;
	EXPECT_EQ(0, SHAPECOMPARE::compareShapeFiles(a, b, SHAPECOMPARE::MaskNone, output)) << output;
	NL3D::IShape *sa = SHAPECOMPARE::loadShapeFile(a), *sb = SHAPECOMPARE::loadShapeFile(b);
	ASSERT_TRUE(sa && sb);
	SHAPECOMPARE::CComparison c;
	SHAPECOMPARE::compareShapes(sa, sb, SHAPECOMPARE::MaskNone, c, SHAPECOMPARE::shapeStreamVersion(fileBytes(a)), SHAPECOMPARE::shapeStreamVersion(fileBytes(b)));
	EXPECT_EQ(SHAPECOMPARE::VerdictEqual, c.Verdict) << c.Text;
	delete sa;
	delete sb;
}

/// A quad of two triangles over its four corners, of positions only
NL3D::CMesh::CMeshBuild quad()
{
	NL3D::CMesh::CMeshBuild build;
	build.VertexFlags = NL3D::CVertexBuffer::PositionFlag;
	build.Vertices.push_back(NLMISC::CVector(0.f, 0.f, 0.f));
	build.Vertices.push_back(NLMISC::CVector(1.f, 0.f, 0.f));
	build.Vertices.push_back(NLMISC::CVector(0.f, 0.f, 1.f));
	build.Vertices.push_back(NLMISC::CVector(1.f, 0.f, 1.f));
	build.Faces.resize(2);
	for (uint f = 0; f < 2; ++f)
	{
		build.Faces[f].MaterialId = 0;
		for (uint k = 0; k < 3; ++k)
			build.Faces[f].Corner[k].Vertex = (sint32)(f + k);
	}
	return build;
}

/// plainShape(quad()) as the export plugin of 2004 wrote it: CMeshBase of version 9, the header of its vertex buffer of
/// version 3 and its index buffer of version 2 (the use of a buffer as the older enum of preferred memory). The engine
/// writes only the current versions of the buffers.
const uint8 s_QuadOfThePluginOf2004[] = {
	0x53, 0x48, 0x41, 0x50, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00,
	0x43, 0x4d, 0x65, 0x73, 0x68, 0x06, 0x09, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x80, 0x3f, 0x00, 0x00, 0x00, 0x80, 0x3f, 0x00, 0x00, 0x80, 0x3f, 0x00, 0x00, 0x80, 0x3f,
	0x01, 0x00, 0x00, 0x00, 0x09, 0x00, 0x00, 0x00, 0x00, 0x14, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00,
	0x00, 0x03, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xff, 0xff, 0xff,
	0xff, 0x00, 0x00, 0x00, 0xff, 0x00, 0x00, 0x00, 0xff, 0x00, 0x00, 0x00, 0xff, 0x00, 0x00, 0x00,
	0xff, 0x00, 0x00, 0x20, 0x41, 0x00, 0x00, 0x00, 0x3f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00, 0x01, 0x00, 0x02, 0x01, 0x02, 0x01,
	0x02, 0xff, 0xff, 0xff, 0xff, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00,
	0x01, 0x00, 0x01, 0x00, 0x01, 0x00, 0x02, 0x01, 0x02, 0x01, 0x02, 0xff, 0xff, 0xff, 0xff, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00, 0x01, 0x00,
	0x02, 0x01, 0x02, 0x01, 0x02, 0xff, 0xff, 0xff, 0xff, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x01, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00, 0x01, 0x00, 0x02, 0x01, 0x02, 0x01, 0x02, 0xff,
	0xff, 0xff, 0xff, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x01, 0x00, 0x00, 0x00, 0x00, 0x80, 0xbf, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x03, 0x01, 0x00, 0x07, 0x07, 0x04, 0x04, 0x04, 0x04, 0x04,
	0x04, 0x04, 0x04, 0x0c, 0x0c, 0x0a, 0x0c, 0x01, 0x01, 0x04, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x3f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x3f, 0x00, 0x00, 0x80, 0x3f, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x3f, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x01,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x02, 0x06, 0x00, 0x00, 0x00, 0x06, 0x00, 0x00, 0x00, 0x06, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02, 0x00,
	0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x3f, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x3f, 0x00, 0x00, 0x00, 0x3f, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x3f, 0x00
};

} // namespace

// The quad as the export plugin of 2004 wrote it (its stored bytes: the buffers and CMeshBase of their older versions) and
// as the export writes it compare as equal by their fields
TEST(CUTMaxShapeCompare, AMeshOfThePluginOf2004AndTheSameOfTheExportAreEqual)
{
	NLUTPIPELINE::CScratchDir scratch("shape_compare_plugin_2004_mesh");
	const std::string older = scratch.dir() + "older.shape", current = scratch.dir() + "current.shape";
	std::string error;
	ASSERT_TRUE(NLGLTF::writeOutputFile(older, std::vector<uint8>(s_QuadOfThePluginOf2004, s_QuadOfThePluginOf2004 + sizeof(s_QuadOfThePluginOf2004)), &error))
	    << error;
	NL3D::IShape *shape = plainShape(quad());
	EXPECT_TRUE(NLGLTF::writeShapeExportFile(shape, current, &error)) << error;
	delete shape;
	const std::vector<uint8> olderBytes = fileBytes(older), currentBytes = fileBytes(current);
	EXPECT_EQ(9, olderBytes[4 + 8 + 4 + 5 + 1]) << "the version byte of CMeshBase";
	EXPECT_EQ(10, currentBytes[4 + 8 + 4 + 5 + 1]) << "the version byte of CMeshBase";
	EXPECT_TRUE(olderBytes != currentBytes);
	expectFieldsEqual(older, current);
}

namespace {

/// The bytes the serializer of NeL writes of a shape, its current versions
std::vector<uint8> currentSerializerBytes(NL3D::IShape *shape, const std::string &path)
{
	save(shape, path);
	return fileBytes(path);
}

/// The offsets at which two byte strings of one size differ
std::vector<size_t> differingOffsets(const std::vector<uint8> &a, const std::vector<uint8> &b)
{
	std::vector<size_t> out;
	for (size_t i = 0; i < a.size() && i < b.size(); ++i)
		if (a[i] != b[i])
			out.push_back(i);
	return out;
}

} // namespace

// The export writes a mesh as the serializer of NeL writes it, of its current stream versions (a vertex buffer of
// version 4, an index buffer of version 3, CMeshBase of version 10): a multi-LOD, a plain mesh, an MRM and a skinned MRM
// exported are the bytes of the serializer
TEST(CUTMaxShapeCompare, TheExportWritesAMeshAsTheCurrentSerializer)
{
	NLUTPIPELINE::CScratchDir scratch("shape_compare_export_mesh");
	for (int s = 0; s < 4; ++s)
	{
		SCOPED_TRACE(s);
		NL3D::IShape *shape = versionTestShape(s);
		std::vector<uint8> exported;
		std::string error;
		ASSERT_TRUE(NLGLTF::shapeToExportFileBytes(shape, exported, &error)) << error;
		const std::vector<uint8> current = currentSerializerBytes(shape, scratch.dir() + "current.shape");
		const std::string className = shape->getClassName();
		delete shape;
		ASSERT_EQ(current.size(), exported.size());
		EXPECT_TRUE(differingOffsets(current, exported).empty()) << differingOffsets(current, exported).size() << " bytes differ";
		EXPECT_EQ(10, exported[4 + 8 + 4 + className.size() + 1]) << "the version byte of CMeshBase";
	}
}

// The export writes a water shape as the serializer of NeL writes it, of its current stream version (7, with the realtime
// reflection, the fresnel terms and the reflectivity of the environment map): its bytes are those of the serializer
TEST(CUTMaxShapeCompare, TheExportWritesAWaterShapeAsTheCurrentSerializer)
{
	NLUTPIPELINE::CScratchDir scratch("shape_compare_export_water");
	NL3D::CWaterShape *water = waterShape();
	std::vector<uint8> exported;
	std::string error;
	ASSERT_TRUE(NLGLTF::shapeToExportFileBytes(water, exported, &error)) << error;
	const std::vector<uint8> current = currentSerializerBytes(water, scratch.dir() + "current.shape");
	delete water;
	EXPECT_TRUE(current == exported) << current.size() << " vs " << exported.size() << " bytes";
	ASSERT_GT(exported.size(), 4u + 8u + 4u + 11u);
	EXPECT_EQ(7, exported[4 + 8 + 4 + 11]) << "the version byte of CWaterShape";
}