/**
 * \file ut_3d_mesh_mrm.test.cpp
 * \brief NL3D::CMeshMRMGeom streams: an MRM whose finer levels add no wedge (one that reduces nothing, plain or
 * skinned, and one whose last collapse joins two corners at one place) saved and read back to the same levels, by
 * the whole load and level by level, and an MRM without such a level saved to the bytes it always had.
 * The GPU skinning buffers of an MRM skin of either class against what the CPU path draws from its levels.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 */

// NeL - MMORPG Framework <https://wiki.ryzom.dev/>
// Copyright (C) 2026  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as
// published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <new>
#include <string>
#include <vector>

#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/sha1.h>

#include <nel/3d/index_buffer.h>
#include <nel/3d/mesh.h>
#include <nel/3d/mesh_mrm.h>
#include <nel/3d/mesh_mrm_skinned.h>
#include <nel/3d/mrm_parameters.h>
#include <nel/3d/scene.h>
#include <nel/3d/shape_bank.h>
#include <nel/3d/skeleton_model.h>
#include <nel/3d/skeleton_shape.h>
#include <nel/3d/transform_shape.h>
#include <nel/3d/vertex_buffer.h>

#include "ut_3d_mrm_levels.h"
#include "ut_pipeline_scratch.h"

namespace {

// A strip of faces along x, one unit wide, over the vertices of its two rows: a normal up and texture coordinates
// that repeat the positions, so that every value the build keeps is a copy of one of these numbers. Skinned, each
// vertex is bound to one bone with the weight 1.
NL3D::CMesh::CMeshBuild strip(uint faces, bool skinned = false)
{
	NL3D::CMesh::CMeshBuild mb;
	mb.VertexFlags = NL3D::CVertexBuffer::PositionFlag | NL3D::CVertexBuffer::NormalFlag | NL3D::CVertexBuffer::TexCoord0Flag;
	const uint columns = (faces + 1) / 2 + 1;
	for (uint i = 0; i < columns; ++i)
	{
		mb.Vertices.push_back(NLMISC::CVector((float)i, 0.f, 0.f));
		mb.Vertices.push_back(NLMISC::CVector((float)i, 1.f, 0.f));
	}
	if (skinned)
	{
		mb.VertexFlags |= NL3D::CVertexBuffer::PaletteSkinFlag;
		mb.SkinWeights.resize(mb.Vertices.size());
		for (size_t v = 0; v < mb.Vertices.size(); ++v)
		{
			mb.SkinWeights[v].MatrixId[0] = 0;
			mb.SkinWeights[v].Weights[0] = 1.f;
		}
		mb.BonesNames.push_back("Bip01");
	}
	for (uint f = 0; f < faces; ++f)
	{
		const uint c = f / 2;
		const sint32 corners[3] = { (sint32)(f % 2 ? 2 * c + 1 : 2 * c), (sint32)(2 * c + 2), (sint32)(f % 2 ? 2 * c + 3 : 2 * c + 1) };
		NL3D::CMesh::CFace face;
		face.MaterialId = 0;
		face.SmoothGroup = 1;
		for (uint k = 0; k < 3; ++k)
		{
			face.Corner[k].Vertex = corners[k];
			face.Corner[k].Normal = NLMISC::CVector(0.f, 0.f, 1.f);
			face.Corner[k].Uvws[0] = NLMISC::CUVW(mb.Vertices[corners[k]].x, mb.Vertices[corners[k]].y, 0.f);
		}
		mb.Faces.push_back(face);
	}
	return mb;
}

// The strip of 4 faces and a fifth face over a vertex that repeats the first one: two of its corners at one place,
// whose edge is the finest step's only collapse, which makes no new wedge
NL3D::CMesh::CMeshBuild stripWithAFaceOfTwoCornersAtOnePlace()
{
	NL3D::CMesh::CMeshBuild mb = strip(4);
	const sint32 repeated = (sint32)mb.Vertices.size();
	mb.Vertices.push_back(mb.Vertices[0]);
	NL3D::CMesh::CFace face = mb.Faces[0];
	face.Corner[0].Vertex = 0;
	face.Corner[1].Vertex = repeated;
	face.Corner[2].Vertex = 1;
	for (uint k = 0; k < 3; ++k)
	{
		const NLMISC::CVector &p = mb.Vertices[face.Corner[k].Vertex];
		face.Corner[k].Uvws[0] = NLMISC::CUVW(p.x, p.y, 0.f);
	}
	mb.Faces.push_back(face);
	return mb;
}

void build(NL3D::CMeshMRMGeom &geom, NL3D::CMesh::CMeshBuild mb, uint32 divisor)
{
	NL3D::CMRMParameters params;
	params.NLods = 11;
	params.Divisor = divisor;
	std::vector<NL3D::CMesh::CMeshBuild *> blendShapes;
	geom.build(mb, blendShapes, 1, params);
}

// The save goes to a file (it seeks back to write the offset of each level, which a stream in memory does not take),
// and gives the bytes written
std::vector<uint8> save(NL3D::CMeshMRMGeom &geom, const std::string &path)
{
	{
		NLMISC::COFile out;
		if (!out.open(path))
			return std::vector<uint8>();
		geom.serial(out);
	}
	NLMISC::CIFile in;
	std::vector<uint8> bytes;
	if (in.open(path))
	{
		bytes.resize(in.getFileSize());
		if (!bytes.empty())
			in.serialBuffer(&bytes[0], (uint)bytes.size());
	}
	return bytes;
}

void loadWhole(NL3D::CMeshMRMGeom &geom, const std::string &path)
{
	NLMISC::CIFile in;
	ASSERT_TRUE(in.open(path)) << path;
	geom.serial(in);
}

// The first level, then the others one by one from their offsets, as the levels of a shape are streamed in
void loadLevelByLevel(NL3D::CMeshMRMGeom &geom, const std::string &path)
{
	NLMISC::CIFile in;
	ASSERT_TRUE(in.open(path)) << path;
	geom.loadFirstLod(in);
	for (uint i = 0; i < geom.getNbLod() && geom.getNbLodLoaded() < geom.getNbLod(); ++i)
		geom.loadNextLod(in);
}

// One past the largest wedge the coarsest level draws: the whole buffer when no finer level adds a wedge
uint wedgesOfTheCoarsestLevel(const NL3D::CMeshMRMGeom &geom)
{
	uint wedges = 0;
	for (uint p = 0; p < geom.getNbRdrPass(0); ++p)
	{
		const NL3D::CIndexBuffer &indices = geom.getRdrPassPrimitiveBlock(0, p);
		NL3D::CIndexBufferRead read;
		indices.lock(read);
		for (uint i = 0; i < indices.getNumIndexes(); ++i)
		{
			const uint index = indices.getFormat() == NL3D::CIndexBuffer::Indices16 ? ((const uint16 *)read.getPtr())[i] : ((const uint32 *)read.getPtr())[i];
			wedges = std::max(wedges, index + 1);
		}
	}
	return wedges;
}

// The first difference between the levels of two MRMs (their passes, materials, indices and geomorphs, the vertices
// of the buffer and the skin weights), or an empty text when there is none
std::string firstDifference(const NL3D::CMeshMRMGeom &a, const NL3D::CMeshMRMGeom &b)
{
	if (a.getNbLod() != b.getNbLod())
		return NLMISC::toString("%u levels against %u", a.getNbLod(), b.getNbLod());
	if (b.getNbLodLoaded() != b.getNbLod())
		return NLMISC::toString("%u levels of %u loaded", b.getNbLodLoaded(), b.getNbLod());
	for (uint l = 0; l < a.getNbLod(); ++l)
	{
		if (a.getNbRdrPass(l) != b.getNbRdrPass(l))
			return NLMISC::toString("level %u: %u passes against %u", l, a.getNbRdrPass(l), b.getNbRdrPass(l));
		for (uint p = 0; p < a.getNbRdrPass(l); ++p)
		{
			if (a.getRdrPassMaterial(l, p) != b.getRdrPassMaterial(l, p))
				return NLMISC::toString("level %u pass %u: the material", l, p);
			const NL3D::CIndexBuffer &ia = a.getRdrPassPrimitiveBlock(l, p);
			const NL3D::CIndexBuffer &ib = b.getRdrPassPrimitiveBlock(l, p);
			if (ia.getNumIndexes() != ib.getNumIndexes() || ia.getFormat() != ib.getFormat())
				return NLMISC::toString("level %u pass %u: %u indices against %u", l, p, ia.getNumIndexes(), ib.getNumIndexes());
			NL3D::CIndexBufferRead ra, rb;
			ia.lock(ra);
			ib.lock(rb);
			if (ia.getNumIndexes() && memcmp(ra.getPtr(), rb.getPtr(), ia.getNumIndexes() * ia.getIndexNumBytes()) != 0)
				return NLMISC::toString("level %u pass %u: the indices", l, p);
		}
		const std::vector<NL3D::CMRMWedgeGeom> &ga = a.getGeomorphs(l);
		const std::vector<NL3D::CMRMWedgeGeom> &gb = b.getGeomorphs(l);
		if (ga.size() != gb.size())
			return NLMISC::toString("level %u: %u geomorphs against %u", l, (uint)ga.size(), (uint)gb.size());
		for (size_t g = 0; g < ga.size(); ++g)
			if (ga[g].Start != gb[g].Start || ga[g].End != gb[g].End)
				return NLMISC::toString("level %u: geomorph %u", l, (uint)g);
	}
	const NL3D::CVertexBuffer &va = a.getVertexBuffer();
	const NL3D::CVertexBuffer &vb = b.getVertexBuffer();
	if (va.getNumVertices() != vb.getNumVertices() || va.getVertexFormat() != vb.getVertexFormat() || va.getVertexSize() != vb.getVertexSize())
		return NLMISC::toString("%u vertices of %u bytes against %u of %u", va.getNumVertices(), va.getVertexSize(), vb.getNumVertices(), vb.getVertexSize());
	if (va.getNumVertices())
	{
		NL3D::CVertexBufferRead ra, rb;
		va.lock(ra);
		vb.lock(rb);
		if (memcmp(ra.getVertexCoordPointer(0), rb.getVertexCoordPointer(0), va.getNumVertices() * va.getVertexSize()) != 0)
			return "the vertices";
	}
	const std::vector<NL3D::CMesh::CSkinWeight> &sa = a.getSkinWeights();
	const std::vector<NL3D::CMesh::CSkinWeight> &sb = b.getSkinWeights();
	if (sa.size() != sb.size())
		return NLMISC::toString("%u skin weights against %u", (uint)sa.size(), (uint)sb.size());
	for (size_t v = 0; v < sa.size(); ++v)
		for (uint k = 0; k < NL3D_MESH_SKINNING_MAX_MATRIX; ++k)
			if (sa[v].MatrixId[k] != sb[v].MatrixId[k] || sa[v].Weights[k] != sb[v].Weights[k])
				return NLMISC::toString("the skin weight of vertex %u", (uint)v);
	return std::string();
}

// Builds the MRM of 11 steps, sees that its levels after the first add no wedge (\a finestFaces: the faces of the
// finest level, the others having 4), saves it and reads it back both ways to the same levels
void expectSavedAndReadBack(const char *name, const NL3D::CMesh::CMeshBuild &mb, uint32 divisor, uint finestFaces)
{
	NL3D::CMeshMRMGeom built;
	build(built, mb, divisor);
	ASSERT_EQ(11u, built.getNbLod());
	ASSERT_EQ(mb.SkinWeights.empty(), built.getSkinWeights().empty()) << "the precondition: the MRM is skinned when its mesh is";
	ASSERT_EQ(built.getVertexBuffer().getNumVertices(), wedgesOfTheCoarsestLevel(built)) << "the precondition: the coarsest level draws every wedge, so that no finer level adds one";
	uint faces = 0;
	for (uint p = 0; p < built.getNbRdrPass(10); ++p)
		faces += built.getRdrPassPrimitiveBlock(10, p).getNumIndexes() / 3;
	ASSERT_EQ(finestFaces, faces);

	NLUTPIPELINE::CScratchDir scratch(name);
	const std::string path = scratch.dir() + "mrm.bin";
	ASSERT_FALSE(save(built, path).empty());
	NL3D::CMeshMRMGeom whole;
	loadWhole(whole, path);
	EXPECT_EQ("", firstDifference(built, whole)) << "read back whole";
	NL3D::CMeshMRMGeom levels;
	loadLevelByLevel(levels, path);
	EXPECT_EQ("", firstDifference(built, levels)) << "read back level by level";
}

// What the CPU path draws an MRM from: the values of its wedges and, for each level, its geomorphs and the indices of
// each of its passes (an index below the number of geomorphs of the level reads the slot of that geomorph)
struct SCpuLevels
{
	std::vector<NLMISC::CVector> Pos, Normal;
	std::vector<NLMISC::CUV> UV;
	std::vector<NL3D::CMesh::CSkinWeight> Skin;
	std::vector<std::vector<NL3D::CMRMWedgeGeom>> Geomorphs;
	std::vector<std::vector<std::vector<uint32>>> Passes;
};

std::vector<uint32> indicesOf(const NL3D::CIndexBuffer &ib)
{
	std::vector<uint32> indices;
	NL3D::CIndexBufferRead read;
	ib.lock(read);
	for (uint i = 0; i < ib.getNumIndexes(); ++i)
		indices.push_back(ib.getFormat() == NL3D::CIndexBuffer::Indices16 ? ((const uint16 *)read.getPtr())[i] : ((const uint32 *)read.getPtr())[i]);
	return indices;
}

/// The values of the wedges; a buffer without normals gives each the normal (0, 0, 1), which the GPU skinning buffers
/// give such vertices (as they do for an MRM that is not a skin)
void readWedges(const NL3D::CVertexBuffer &vb, SCpuLevels &cpu)
{
	NL3D::CVertexBufferRead read;
	vb.lock(read);
	const bool normals = (vb.getVertexFormat() & NL3D::CVertexBuffer::NormalFlag) != 0;
	for (uint v = 0; v < vb.getNumVertices(); ++v)
	{
		cpu.Pos.push_back(*read.getVertexCoordPointer(v));
		cpu.Normal.push_back(normals ? *read.getNormalCoordPointer(v) : NLMISC::CVector::K);
		cpu.UV.push_back(*read.getTexCoordPointer(v, 0));
	}
}

SCpuLevels cpuLevelsOf(const NL3D::CMeshMRMSkinnedGeom &geom)
{
	SCpuLevels cpu;
	NL3D::CVertexBuffer vb;
	geom.getVertexBuffer(vb);
	readWedges(vb, cpu);
	geom.getSkinWeights(cpu.Skin);
	for (uint l = 0; l < geom.getNbLod(); ++l)
	{
		cpu.Geomorphs.push_back(geom.getGeomorphs(l));
		cpu.Passes.push_back(std::vector<std::vector<uint32>>());
		for (uint p = 0; p < geom.getNbRdrPass(l); ++p)
		{
			NL3D::CIndexBuffer ib;
			geom.getRdrPassPrimitiveBlock(l, p, ib);
			cpu.Passes.back().push_back(indicesOf(ib));
		}
	}
	return cpu;
}

SCpuLevels cpuLevelsOf(const NL3D::CMeshMRMGeom &geom)
{
	SCpuLevels cpu;
	readWedges(geom.getVertexBuffer(), cpu);
	cpu.Skin = geom.getSkinWeights();
	for (uint l = 0; l < geom.getNbLod(); ++l)
	{
		cpu.Geomorphs.push_back(geom.getGeomorphs(l));
		cpu.Passes.push_back(std::vector<std::vector<uint32>>());
		for (uint p = 0; p < geom.getNbRdrPass(l); ++p)
			cpu.Passes.back().push_back(indicesOf(geom.getRdrPassPrimitiveBlock(l, p)));
	}
	return cpu;
}

/// A value of a vertex of a GPU skinning buffer as floats: a value of floats as it is, one of shorts or bytes (packed) as
/// its integers times scale
void gpuValue(const NL3D::CVertexBufferRead &gpu, const NL3D::CVertexBuffer &vb, NL3D::CVertexBuffer::TValue value, uint32 v, float scale, float out[4])
{
	const void *p = gpu.getValueEx(value, v);
	out[0] = out[1] = out[2] = out[3] = 0.f;
	switch (vb.getValueType(value))
	{
	case NL3D::CVertexBuffer::Float1:
	case NL3D::CVertexBuffer::Float2:
	case NL3D::CVertexBuffer::Float3:
	case NL3D::CVertexBuffer::Float4:
		for (uint i = 0; i < NL3D::CVertexBuffer::NumComponentsType[vb.getValueType(value)]; ++i)
			out[i] = ((const float *)p)[i];
		break;
	case NL3D::CVertexBuffer::Short2:
	case NL3D::CVertexBuffer::Short3:
	case NL3D::CVertexBuffer::Short4:
		for (uint i = 0; i < NL3D::CVertexBuffer::NumComponentsType[vb.getValueType(value)]; ++i)
			out[i] = (float)((const sint16 *)p)[i] * scale;
		break;
	case NL3D::CVertexBuffer::UChar4:
		for (uint i = 0; i < 4; ++i)
			out[i] = (float)((const uint8 *)p)[i] * scale;
		break;
	default:
		ADD_FAILURE() << "a value of the type " << (uint)vb.getValueType(value);
	}
}

// The GPU skinning buffers of a geometry against what the CPU path draws: each corner of each face of each level reads
// a vertex with the values of the wedge the CPU path reads (for a geomorph slot, its Start) and, for a geomorph slot
// alone, blends (the vertex is at or after the morph start) toward the values of the End of that geomorph, its bones
// and weights included. Packed values (the class of skinned MRMs) are decoded with the scales of the geometry, the
// normal and the weights of the vertex, which the driver normalises, as the CPU path decodes them
template <class TGeom>
void expectTheGpuBuffersOf(const std::string &name, const TGeom &geom, const SCpuLevels &cpu)
{
	ASSERT_TRUE(geom.supportGPUSkinning()) << name << ": the skin bound to the skeleton has no GPU skinning buffers";
	const NL3D::CVertexBuffer &vb = geom.getGPUSkinVertexBuffer();
	const std::vector<uint32> gpuIndices = indicesOf(geom.getGPUSkinIndexBuffer());
	const uint32 morphStart = geom.getGPUSkinMorphStart();
	float positionScale, uvScale, normalScale, weightScale;
	geom.getGPUSkinScales(positionScale, uvScale, normalScale, weightScale);
	NL3D::CVertexBufferRead gpu;
	vb.lock(gpu);
	float value[4];
	uint corners = 0, blending = 0;
	for (uint l = 0; l < cpu.Passes.size(); ++l)
	{
		for (uint p = 0; p < cpu.Passes[l].size(); ++p)
		{
			uint32 first, count;
			geom.getGPUSkinRdrPass(l, p, first, count);
			ASSERT_EQ(cpu.Passes[l][p].size(), count) << name << ", level " << l << ", pass " << p;
			ASSERT_LE(first + count, gpuIndices.size()) << name << ", level " << l << ", pass " << p;
			for (uint32 i = 0; i < count; ++i)
			{
				const uint32 index = cpu.Passes[l][p][i];
				const bool geomorph = index < cpu.Geomorphs[l].size();
				const uint32 start = geomorph ? cpu.Geomorphs[l][index].Start : index;
				const uint32 end = geomorph ? cpu.Geomorphs[l][index].End : index;
				const uint32 v = gpuIndices[first + i];
				const std::string where = NLMISC::toString("%s, level %u, pass %u, corner %u (index %u, vertex %u)", name.c_str(), l, p, i, index, v);
				ASSERT_LT(v, vb.getNumVertices()) << where;
				++corners;
				blending += geomorph ? 1 : 0;
				EXPECT_EQ(geomorph, v >= morphStart) << where << (geomorph ? ": the geomorph does not blend" : ": the wedge blends");
				gpuValue(gpu, vb, NL3D::CVertexBuffer::Position, v, positionScale, value);
				EXPECT_EQ(cpu.Pos[start], NLMISC::CVector(value[0], value[1], value[2])) << where;
				gpuValue(gpu, vb, NL3D::CVertexBuffer::Normal, v, normalScale, value);
				EXPECT_EQ(cpu.Normal[start], NLMISC::CVector(value[0], value[1], value[2])) << where;
				gpuValue(gpu, vb, NL3D::CVertexBuffer::TexCoord0, v, uvScale, value);
				EXPECT_EQ(cpu.UV[start].U, value[0]) << where;
				EXPECT_EQ(cpu.UV[start].V, value[1]) << where;
				float weights[4];
				gpuValue(gpu, vb, NL3D::CVertexBuffer::Weight, v, weightScale, weights);
				const uint8 *bones = (const uint8 *)gpu.getValueEx(NL3D::CVertexBuffer::PaletteSkin, v);
				for (uint k = 0; k < NL3D_MESH_SKINNING_MAX_MATRIX; ++k)
				{
					EXPECT_EQ(cpu.Skin[start].Weights[k], weights[k]) << where << ", weight " << k;
					if (cpu.Skin[start].Weights[k] > 0.f)
						EXPECT_EQ(cpu.Skin[start].MatrixId[k], (uint32)bones[k]) << where << ", bone " << k;
				}
				if (!geomorph)
					continue;
				gpuValue(gpu, vb, NL3D::CVertexBuffer::TexCoord4, v, positionScale, value);
				EXPECT_EQ(cpu.Pos[end], NLMISC::CVector(value[0], value[1], value[2])) << where << ": the morph target";
				gpuValue(gpu, vb, NL3D::CVertexBuffer::TexCoord5, v, normalScale, value);
				EXPECT_EQ(cpu.Normal[end], NLMISC::CVector(value[0], value[1], value[2])) << where << ": the morph target";
				gpuValue(gpu, vb, NL3D::CVertexBuffer::TexCoord6, v, uvScale, value);
				EXPECT_EQ(cpu.UV[end].U, value[0]) << where << ": the morph target";
				EXPECT_EQ(cpu.UV[end].V, value[1]) << where << ": the morph target";
				// its bones, two to a value (the first plus 256 times the second), and its weights
				gpuValue(gpu, vb, NL3D::CVertexBuffer::TexCoord6, v, 1.f, value);
				const uint32 endBones[4] = { (uint32)value[2] & 255, (uint32)value[2] >> 8, (uint32)value[3] & 255, (uint32)value[3] >> 8 };
				float endWeights[4];
				gpuValue(gpu, vb, NL3D::CVertexBuffer::TexCoord7, v, weightScale, endWeights);
				for (uint k = 0; k < NL3D_MESH_SKINNING_MAX_MATRIX; ++k)
				{
					EXPECT_EQ(cpu.Skin[end].Weights[k], endWeights[k]) << where << ": the morph target, weight " << k;
					if (cpu.Skin[end].Weights[k] > 0.f)
						EXPECT_EQ(cpu.Skin[end].MatrixId[k], endBones[k]) << where << ": the morph target, bone " << k;
				}
			}
		}
	}
	std::cout << "  " << name << ": " << corners << " corners, " << blending << " of them on a geomorph; " << vb.getNumVertices() << " GPU vertices of "
	          << vb.getVertexSize() << " bytes, " << morphStart << " of them wedges read directly, for " << cpu.Pos.size() << " vertices of the CPU buffer"
	          << std::endl;
}

/// A skeleton of the bones of the skins of gpuGeomorphLevels(), a root and its arm
NL3D::CSkeletonShape *armSkeleton()
{
	std::vector<NL3D::CBoneBase> bones(2);
	bones[0].Name = "root";
	bones[0].FatherId = -1;
	bones[1].Name = "arm";
	bones[1].FatherId = 0;
	NL3D::CSkeletonShape *skeleton = new NL3D::CSkeletonShape();
	skeleton->build(bones);
	return skeleton;
}

/// Binds an instance of the shape to a skeleton in a scene without a driver, as a scene binds a skin (which makes no GPU
/// skinning buffers: the first draw that uses them does, as prepareGPUSkinning() here), checks the buffers of its
/// geometry, and lets them go. With makeBeforeTheBind, the buffers are made first, with the bone ids of the mesh (as a
/// draw without the skeleton makes them): the bind lets them go, and they are made again with those of the skeleton.
template <class TShape, class TGeom>
void expectTheGpuBuffersOfABoundSkin(const std::string &name, const NLUT3D::CMRMTestLevels &levels, bool makeBeforeTheBind = false)
{
	TGeom geom;
	levels.read(geom);
	NL3D::CMeshBase::CMeshBaseBuild base;
	base.Materials.resize(1);
	TShape *shape = new TShape();
	shape->build(base, geom);
	NL3D::CShapeBank bank;
	bank.add("ut_gpu_geomorph.shape", shape);
	bank.add("ut_gpu_geomorph.skel", armSkeleton());
	NL3D::CScene *scene = new NL3D::CScene(false);
	scene->initDefaultRoots();
	scene->setShapeBank(&bank);
	NL3D::CTransformShape *instance = scene->createInstance("ut_gpu_geomorph.shape");
	NL3D::CSkeletonModel *skeleton = dynamic_cast<NL3D::CSkeletonModel *>(scene->createInstance("ut_gpu_geomorph.skel"));
	TGeom &shapeGeom = const_cast<TGeom &>(shape->getMeshGeom());
	if (makeBeforeTheBind)
	{
		ASSERT_TRUE(shapeGeom.prepareGPUSkinning()) << name << ": no GPU skinning buffers before the bind";
		// the bone of a vertex: the bone of the mesh, 0 (the skeleton's is 1)
		NL3D::CVertexBufferRead before;
		shapeGeom.getGPUSkinVertexBuffer().lock(before);
		EXPECT_EQ(0u, (uint)((const uint8 *)before.getValueEx(NL3D::CVertexBuffer::PaletteSkin, 0))[0]) << name;
	}
	const bool bound = instance && skeleton && skeleton->bindSkin(instance);
	EXPECT_TRUE(bound) << name << ": the skin is not bound to the skeleton";
	if (bound)
	{
		EXPECT_FALSE(shapeGeom.supportGPUSkinning()) << name << (makeBeforeTheBind ? ": the bind keeps the GPU skinning buffers of the bones of the mesh" : ": the bind makes GPU skinning buffers");
		EXPECT_TRUE(shapeGeom.prepareGPUSkinning()) << name << ": no GPU skinning buffers";
		const TGeom &boundGeom = shape->getMeshGeom();
		expectTheGpuBuffersOf(name, boundGeom, cpuLevelsOf(boundGeom));
		skeleton->detachSkeletonSon(instance);
	}
	if (instance)
		scene->deleteInstance(instance);
	if (skeleton)
		scene->deleteInstance(skeleton);
	scene->release();
	delete scene;
}

} // namespace

// An MRM its builder reduces nothing of (4 faces, the coarsest step keeps 4): every level after the first draws the
// wedges of the first and adds none
TEST(CUT3DMeshMRM, anMrmThatReducesNothingIsSavedAndReadBack)
{
	expectSavedAndReadBack("mesh_mrm_reduces_nothing", strip(4), 20, 4);
}

// The same, skinned: an MRM of the engine's general class (a skinned shape is of it when it does not fit the class of
// skinned MRMs, which saves its buffer whole)
TEST(CUT3DMeshMRM, aSkinnedMrmThatReducesNothingIsSavedAndReadBack)
{
	expectSavedAndReadBack("mesh_mrm_skinned", strip(4, true), 20, 4);
}

// A mesh of 5 faces, one of them with two corners at one place: the finest step collapses that edge, which makes no
// new wedge, so the finest level adds none
TEST(CUT3DMeshMRM, anMrmWhoseFinestStepAddsNoWedgeIsSavedAndReadBack)
{
	expectSavedAndReadBack("mesh_mrm_finest_adds_none", stripWithAFaceOfTwoCornersAtOnePlace(), 20, 5);
}

// An MRM each level of which adds a wedge (a strip of 5 faces), and one of vertices and no face, are saved to the
// bytes the save wrote before a level that adds no wedge was written as 0..0 (the length and the SHA-1 of those bytes)
TEST(CUT3DMeshMRM, anMrmWithoutALevelThatAddsNoWedgeIsSavedAsBefore)
{
	NLUTPIPELINE::CScratchDir scratch("mesh_mrm_as_before");
	NL3D::CMeshMRMGeom five;
	build(five, strip(5), 20);
	const std::vector<uint8> fiveBytes = save(five, scratch.dir() + "five.bin");
	ASSERT_FALSE(fiveBytes.empty());
	EXPECT_EQ(1934u, (uint)fiveBytes.size());
	EXPECT_EQ("73E5CCB4DCF3B6B5EA502246BBCDA74F2A1D7FE2", NLMISC::getSHA1(&fiveBytes[0], (uint32)fiveBytes.size()).toString());

	// The build of a mesh without a face sets no level detail (its distances and face counts), which the save writes:
	// the geometry is made in memory that holds zeros, so that these bytes are the same from run to run
	NL3D::CMesh::CMeshBuild noFace = strip(4);
	noFace.Faces.clear();
	void *memory = ::operator new(sizeof(NL3D::CMeshMRMGeom));
	memset(memory, 0, sizeof(NL3D::CMeshMRMGeom));
	NL3D::CMeshMRMGeom *none = new (memory) NL3D::CMeshMRMGeom();
	build(*none, noFace, 20);
	const std::vector<uint8> noneBytes = save(*none, scratch.dir() + "none.bin");
	none->~CMeshMRMGeom();
	::operator delete(memory);
	EXPECT_EQ(124u, (uint)noneBytes.size());
	EXPECT_EQ("9C9C0E50BE4AB555EBAA5646DC82024B150DB09A", noneBytes.empty() ? "" : NLMISC::getSHA1(&noneBytes[0], (uint32)noneBytes.size()).toString());
}

// The GPU skinning buffers of an MRM skin hold what the CPU path draws from its levels, and blend exactly where it
// blends: the MRMs of gpuGeomorphLevels(), whose level 1 has a Start with two Ends, and whose level 2 has that Start
// again, below the wedge count of level 1, the latter also with the Start and the Ends on different bones. Of each
// class, bound to a skeleton in a scene without a driver (the buffers made as the first draw that uses them makes them).
TEST(CUT3DMeshMRM, theGpuSkinningBuffersHoldWhatTheCpuPathDraws)
{
	NL3D::CScene::registerBasics();
	for (uint variant = 0; variant < 3; ++variant)
	{
		const uint flap = variant > 0 ? 1 : 0;
		const NLUT3D::CMRMTestLevels levels = NLUT3D::gpuGeomorphLevels(flap != 0, variant == 2);
		// the preconditions, from the levels as read: two geomorphs of level 1 of one Start and two Ends, and with the
		// flap a geomorph of level 2 of the same Start, which level 1 has among its wedges
		{
			NL3D::CMeshMRMSkinnedGeom geom;
			levels.read(geom);
			ASSERT_EQ(flap ? 3u : 2u, geom.getNbLod());
			const std::vector<NL3D::CMRMWedgeGeom> &level1 = geom.getGeomorphs(1);
			ASSERT_EQ(2u, level1.size());
			ASSERT_EQ(level1[0].Start, level1[1].Start) << "the precondition: a Start with two Ends";
			ASSERT_NE(level1[0].End, level1[1].End) << "the precondition: a Start with two Ends";
			if (flap)
			{
				const std::vector<NL3D::CMRMWedgeGeom> &level2 = geom.getGeomorphs(2);
				ASSERT_EQ(1u, level2.size());
				ASSERT_EQ(level1[0].Start, level2[0].Start) << "the precondition: a Start in two levels";
				ASSERT_LT(level2[0].Start, levels.levelVertices(1)) << "the precondition: a Start below the wedge count of the coarser level";
			}
		}
		const char *const names[] = { "a Start with two Ends", "a Start with two Ends, and in two levels", "a Start with two Ends, and in two levels, on another bone than its Ends" };
		const std::string name = names[variant];
		expectTheGpuBuffersOfABoundSkin<NL3D::CMeshMRMSkinned, NL3D::CMeshMRMSkinnedGeom>(name + ", the class of skinned MRMs", levels);
		expectTheGpuBuffersOfABoundSkin<NL3D::CMeshMRM, NL3D::CMeshMRMGeom>(name + ", the general class", levels);
	}
}

// A skin of the general class whose buffer has no normals keeps no original normals: its GPU skinning buffers give its
// vertices and their morph targets the normal (0, 0, 1), as those of an MRM that is not a skin, and the rest of what the
// CPU path draws
TEST(CUT3DMeshMRM, theGpuSkinningBuffersOfASkinWithoutNormalsHoldWhatTheCpuPathDraws)
{
	NL3D::CScene::registerBasics();
	NLUT3D::CMRMTestLevels levels = NLUT3D::gpuGeomorphLevels(true);
	levels.Normals = false;
	{
		NL3D::CMeshMRMGeom geom;
		levels.read(geom);
		ASSERT_EQ(0u, geom.getVertexBuffer().getVertexFormat() & NL3D::CVertexBuffer::NormalFlag) << "the precondition: a buffer without normals";
	}
	expectTheGpuBuffersOfABoundSkin<NL3D::CMeshMRM, NL3D::CMeshMRMGeom>("without normals, the general class", levels);
}

// The GPU skinning buffers of an MRM skin made before its bind (by a draw without the skeleton) have the bone ids of the
// mesh: the bind lets them go, and they are made again with the bone ids of the skeleton. Of each class.
TEST(CUT3DMeshMRM, gpuSkinningBuffersMadeBeforeTheBindAreMadeAgainWithTheBonesOfTheSkeleton)
{
	NL3D::CScene::registerBasics();
	const NLUT3D::CMRMTestLevels levels = NLUT3D::gpuGeomorphLevels();
	expectTheGpuBuffersOfABoundSkin<NL3D::CMeshMRMSkinned, NL3D::CMeshMRMSkinnedGeom>("made before the bind, the class of skinned MRMs", levels, true);
	expectTheGpuBuffersOfABoundSkin<NL3D::CMeshMRM, NL3D::CMeshMRMGeom>("made before the bind, the general class", levels, true);
}
