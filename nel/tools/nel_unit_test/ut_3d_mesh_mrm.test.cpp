/**
 * \file ut_3d_mesh_mrm.test.cpp
 * \brief NL3D::CMeshMRMGeom streams: an MRM whose finer levels add no wedge (one that reduces nothing, plain or
 * skinned, and one whose last collapse joins two corners at one place) saved and read back to the same levels, by
 * the whole load and level by level, and an MRM each level of which adds wedges saved with the ranges it was built
 * with. And what the builder does to the vertices: the levels draw vertices of the mesh where they are, a raised vertex
 * of a flat grid stays, no level of a flat mesh turns a face over, no level of two tubes one in the other passes a face
 * through another, no level shows the pocket inside a box, no level drags the texture of a disc across its border, the
 * blend shape values of a wedge two levels share are one, and a blend shape that moves no normal moves none in any
 * level. The GPU skinning buffers of an MRM skin of either class against what the CPU path draws from its levels.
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
#include <cmath>
#include <cstring>
#include <map>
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

// A grid of n x n squares of a quarter unit, two faces each, at z = 0 but for the heights given (one per vertex, or
// none), the vertices of its inside moved by up to a third of a square in x and y by a fixed pattern when jittered;
// a normal up and texture coordinates that repeat the positions
NL3D::CMesh::CMeshBuild grid(uint n, bool jittered, const std::vector<float> &heights)
{
	NL3D::CMesh::CMeshBuild mb;
	mb.VertexFlags = NL3D::CVertexBuffer::PositionFlag | NL3D::CVertexBuffer::NormalFlag | NL3D::CVertexBuffer::TexCoord0Flag;
	for (uint y = 0; y <= n; ++y)
		for (uint x = 0; x <= n; ++x)
		{
			const uint v = y * (n + 1) + x;
			float dx = 0.f, dy = 0.f;
			if (jittered && x > 0 && x < n && y > 0 && y < n)
			{
				dx = ((float)((v * 7919u + 13u) % 97u) / 96.f - 0.5f) * 0.16f;
				dy = ((float)((v * 104729u + 71u) % 89u) / 88.f - 0.5f) * 0.16f;
			}
			mb.Vertices.push_back(NLMISC::CVector(x * 0.25f + dx, y * 0.25f + dy, heights.empty() ? 0.f : heights[v]));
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

// The geometry of the skinned class, which takes no blend shapes
void build(NL3D::CMeshMRMSkinnedGeom &geom, NL3D::CMesh::CMeshBuild mb, uint32 divisor)
{
	NL3D::CMRMParameters params;
	params.NLods = 11;
	params.Divisor = divisor;
	geom.build(mb, 1, params);
}

// The save goes to a file (it seeks back to write the offset of each level, which a stream in memory does not take),
// and gives the bytes written
template <class TGeom>
std::vector<uint8> save(TGeom &geom, const std::string &path)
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

// The geometry of a mesh of vertices and no face is built and saved in memory that held a byte of the given value
// before the geometry was made in it, so that whatever the build leaves out shows in the bytes
template <class TGeom>
std::vector<uint8> savedWithoutAFace(const std::string &path, int fill)
{
	NL3D::CMesh::CMeshBuild noFace = strip(4);
	noFace.Faces.clear();
	void *memory = ::operator new(sizeof(TGeom));
	memset(memory, fill, sizeof(TGeom));
	TGeom *geom = new (memory) TGeom();
	build(*geom, noFace, 20);
	const std::vector<uint8> bytes = save(*geom, path);
	geom->~TGeom();
	::operator delete(memory);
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

// One past the largest wedge a level draws or geomorphs from or to
uint wedgesOfLevel(const NL3D::CMeshMRMGeom &geom, uint lod)
{
	uint wedges = 0;
	for (uint p = 0; p < geom.getNbRdrPass(lod); ++p)
	{
		const NL3D::CIndexBuffer &indices = geom.getRdrPassPrimitiveBlock(lod, p);
		NL3D::CIndexBufferRead read;
		indices.lock(read);
		for (uint i = 0; i < indices.getNumIndexes(); ++i)
		{
			const uint index = indices.getFormat() == NL3D::CIndexBuffer::Indices16 ? ((const uint16 *)read.getPtr())[i] : ((const uint32 *)read.getPtr())[i];
			wedges = std::max(wedges, index + 1);
		}
	}
	const std::vector<NL3D::CMRMWedgeGeom> &geomorphs = geom.getGeomorphs(lod);
	for (size_t g = 0; g < geomorphs.size(); ++g)
		wedges = std::max(wedges, std::max(geomorphs[g].Start, geomorphs[g].End) + 1);
	return wedges;
}

// The triangles a level draws at its own detail (a geomorphed wedge where its geomorph starts), as positions
std::vector<NLMISC::CVector> trianglesOfLevel(const NL3D::CMeshMRMGeom &geom, uint lod)
{
	std::vector<NLMISC::CVector> corners;
	NL3D::CVertexBufferRead vertices;
	geom.getVertexBuffer().lock(vertices);
	const std::vector<NL3D::CMRMWedgeGeom> &geomorphs = geom.getGeomorphs(lod);
	for (uint p = 0; p < geom.getNbRdrPass(lod); ++p)
	{
		const NL3D::CIndexBuffer &indices = geom.getRdrPassPrimitiveBlock(lod, p);
		NL3D::CIndexBufferRead read;
		indices.lock(read);
		for (uint i = 0; i < indices.getNumIndexes(); ++i)
		{
			uint index = indices.getFormat() == NL3D::CIndexBuffer::Indices16 ? ((const uint16 *)read.getPtr())[i] : ((const uint32 *)read.getPtr())[i];
			if (index < geomorphs.size())
				index = geomorphs[index].Start;
			corners.push_back(*vertices.getVertexCoordPointer(index));
		}
	}
	return corners;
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

// Two open tubes along x, one inside the other: radius 1 and 1 + gap, a unit long, of the given numbers of sides and
// of rings of faces, their faces turned out from the axis, a normal out from the axis at each corner
NL3D::CMesh::CMeshBuild tubes(uint innerSides, uint outerSides, uint rings, float gap)
{
	NL3D::CMesh::CMeshBuild mb;
	mb.VertexFlags = NL3D::CVertexBuffer::PositionFlag | NL3D::CVertexBuffer::NormalFlag;
	for (uint t = 0; t < 2; ++t)
	{
		const sint32 first = (sint32)mb.Vertices.size();
		const float radius = t ? 1.f + gap : 1.f;
		const uint sides = t ? outerSides : innerSides;
		for (uint r = 0; r <= rings; ++r)
			for (uint s = 0; s < sides; ++s)
			{
				const float angle = 2.f * (float)NLMISC::Pi * (float)s / (float)sides;
				mb.Vertices.push_back(NLMISC::CVector((float)r / (float)rings, radius * cosf(angle), radius * sinf(angle)));
			}
		for (uint r = 0; r < rings; ++r)
			for (uint s = 0; s < sides; ++s)
			{
				const sint32 v00 = first + (sint32)(r * sides + s), v01 = first + (sint32)(r * sides + (s + 1) % sides);
				const sint32 v10 = v00 + (sint32)sides, v11 = v01 + (sint32)sides;
				const sint32 corners[2][3] = { { v00, v11, v10 }, { v00, v01, v11 } };
				for (uint k = 0; k < 2; ++k)
				{
					NL3D::CMesh::CFace face;
					face.MaterialId = 0;
					face.SmoothGroup = 1;
					for (uint c = 0; c < 3; ++c)
					{
						const NLMISC::CVector &p = mb.Vertices[corners[k][c]];
						face.Corner[c].Vertex = corners[k][c];
						face.Corner[c].Normal = NLMISC::CVector(0.f, p.y, p.z).normed();
					}
					mb.Faces.push_back(face);
				}
			}
	}
	return mb;
}

// Does the segment p q pass through the inside of the triangle a b c (Moller and Trumbore, in double)?
bool segmentCrossesTriangle(const NLMISC::CVector &p, const NLMISC::CVector &q, const NLMISC::CVector &a, const NLMISC::CVector &b, const NLMISC::CVector &c)
{
	const double d[3] = { (double)q.x - p.x, (double)q.y - p.y, (double)q.z - p.z };
	const double e1[3] = { (double)b.x - a.x, (double)b.y - a.y, (double)b.z - a.z };
	const double e2[3] = { (double)c.x - a.x, (double)c.y - a.y, (double)c.z - a.z };
	const double h[3] = { d[1] * e2[2] - d[2] * e2[1], d[2] * e2[0] - d[0] * e2[2], d[0] * e2[1] - d[1] * e2[0] };
	const double det = e1[0] * h[0] + e1[1] * h[1] + e1[2] * h[2];
	if (fabs(det) < 1e-12)
		return false;
	const double s[3] = { (double)p.x - a.x, (double)p.y - a.y, (double)p.z - a.z };
	const double u = (s[0] * h[0] + s[1] * h[1] + s[2] * h[2]) / det;
	if (u <= 0.0 || u >= 1.0)
		return false;
	const double k[3] = { s[1] * e1[2] - s[2] * e1[1], s[2] * e1[0] - s[0] * e1[2], s[0] * e1[1] - s[1] * e1[0] };
	const double v = (d[0] * k[0] + d[1] * k[1] + d[2] * k[2]) / det;
	if (v <= 0.0 || u + v >= 1.0)
		return false;
	const double t = (e2[0] * k[0] + e2[1] * k[1] + e2[2] * k[2]) / det;
	return t > 0.0 && t < 1.0;
}

// The pairs of triangles (three corners each) that share no corner position and one of which has an edge through the
// other
uint crossingPairs(const std::vector<NLMISC::CVector> &corners)
{
	uint pairs = 0;
	for (size_t i = 0; i + 2 < corners.size(); i += 3)
		for (size_t j = i + 3; j + 2 < corners.size(); j += 3)
		{
			bool shared = false;
			for (uint a = 0; a < 3 && !shared; ++a)
				for (uint b = 0; b < 3 && !shared; ++b)
					shared = corners[i + a] == corners[j + b];
			if (shared)
				continue;
			bool cross = false;
			for (uint e = 0; e < 3 && !cross; ++e)
				cross = segmentCrossesTriangle(corners[i + e], corners[i + (e + 1) % 3], corners[j], corners[j + 1], corners[j + 2])
				    || segmentCrossesTriangle(corners[j + e], corners[j + (e + 1) % 3], corners[i], corners[i + 1], corners[i + 2]);
			if (cross)
				++pairs;
		}
	return pairs;
}

// The triangles a level draws half way through its geomorph (each geomorphed corner between its Start and its End), as
// positions
std::vector<NLMISC::CVector> trianglesOfLevelHalfWay(const NL3D::CMeshMRMGeom &geom, uint lod)
{
	std::vector<NLMISC::CVector> corners;
	NL3D::CVertexBufferRead vertices;
	geom.getVertexBuffer().lock(vertices);
	const std::vector<NL3D::CMRMWedgeGeom> &geomorphs = geom.getGeomorphs(lod);
	for (uint p = 0; p < geom.getNbRdrPass(lod); ++p)
	{
		const NL3D::CIndexBuffer &indices = geom.getRdrPassPrimitiveBlock(lod, p);
		NL3D::CIndexBufferRead read;
		indices.lock(read);
		for (uint i = 0; i < indices.getNumIndexes(); ++i)
		{
			const uint index = indices.getFormat() == NL3D::CIndexBuffer::Indices16 ? ((const uint16 *)read.getPtr())[i] : ((const uint32 *)read.getPtr())[i];
			if (index < geomorphs.size())
				corners.push_back((*vertices.getVertexCoordPointer(geomorphs[index].Start) + *vertices.getVertexCoordPointer(geomorphs[index].End)) * 0.5f);
			else
				corners.push_back(*vertices.getVertexCoordPointer(index));
		}
	}
	return corners;
}

// A closed box of 2 units whose top is a grid of 4 x 4 squares, with a low pyramid over its middle (its top 0.01 above
// the box), and under the pyramid a flat closed box 0.4 wide, the pocket, from 0.0003 to 0.001 above the top of the box;
// the faces turned out; the positions of the pocket in pocket
NL3D::CMesh::CMeshBuild boxWithAPocket(std::vector<NLMISC::CVector> &pocket)
{
	NL3D::CMesh::CMeshBuild mb;
	mb.VertexFlags = NL3D::CVertexBuffer::PositionFlag | NL3D::CVertexBuffer::NormalFlag;
	std::vector<sint32> faces;
	// the top: (n + 1) x (n + 1) vertices at z = 1, the middle one raised
	const uint n = 4;
	for (uint y = 0; y <= n; ++y)
		for (uint x = 0; x <= n; ++x)
			mb.Vertices.push_back(NLMISC::CVector(-1.f + 2.f * x / n, -1.f + 2.f * y / n, x == n / 2 && y == n / 2 ? 1.01f : 1.f));
	for (uint y = 0; y < n; ++y)
		for (uint x = 0; x < n; ++x)
		{
			const sint32 v00 = (sint32)(y * (n + 1) + x), v10 = v00 + 1, v01 = v00 + (sint32)(n + 1), v11 = v01 + 1;
			const sint32 t[6] = { v00, v10, v11, v00, v11, v01 };
			faces.insert(faces.end(), t, t + 6);
		}
	// the bottom corners, and each side a fan from a bottom corner to the top border
	const sint32 bottom = (sint32)mb.Vertices.size();
	mb.Vertices.push_back(NLMISC::CVector(-1.f, -1.f, -1.f));
	mb.Vertices.push_back(NLMISC::CVector(1.f, -1.f, -1.f));
	mb.Vertices.push_back(NLMISC::CVector(1.f, 1.f, -1.f));
	mb.Vertices.push_back(NLMISC::CVector(-1.f, 1.f, -1.f));
	const sint32 b[6] = { bottom, bottom + 2, bottom + 1, bottom, bottom + 3, bottom + 2 };
	faces.insert(faces.end(), b, b + 6);
	for (uint side = 0; side < 4; ++side)
	{
		// the top border of the side, from the corner above bottom + side to the corner above bottom + side + 1
		std::vector<sint32> border;
		for (uint i = 0; i <= n; ++i)
		{
			const uint x = side == 0 ? i : (side == 1 ? n : (side == 2 ? n - i : 0));
			const uint y = side == 0 ? 0 : (side == 1 ? i : (side == 2 ? n : n - i));
			border.push_back((sint32)(y * (n + 1) + x));
		}
		const sint32 b0 = bottom + (sint32)side, b1 = bottom + (sint32)((side + 1) % 4);
		const sint32 t0[3] = { b0, b1, border[n] };
		faces.insert(faces.end(), t0, t0 + 3);
		for (uint i = n; i > 0; --i)
		{
			const sint32 t[3] = { b0, border[i], border[i - 1] };
			faces.insert(faces.end(), t, t + 3);
		}
	}
	// the pocket
	const sint32 first = (sint32)mb.Vertices.size();
	for (uint k = 0; k < 8; ++k)
	{
		pocket.push_back(NLMISC::CVector(k & 1 ? 0.2f : -0.2f, k & 2 ? 0.2f : -0.2f, k & 4 ? 1.001f : 1.0003f));
		mb.Vertices.push_back(pocket.back());
	}
	const sint32 q[36] = { 0, 2, 3, 0, 3, 1, 4, 5, 7, 4, 7, 6, 0, 1, 5, 0, 5, 4, 2, 6, 7, 2, 7, 3, 0, 4, 6, 0, 6, 2, 1, 3, 7, 1, 7, 5 };
	for (uint i = 0; i < 36; ++i)
		faces.push_back(first + q[i]);
	for (size_t f = 0; f + 2 < faces.size(); f += 3)
	{
		NL3D::CMesh::CFace face;
		face.MaterialId = 0;
		face.SmoothGroup = 0;
		const NLMISC::CVector normal = ((mb.Vertices[faces[f + 1]] - mb.Vertices[faces[f]]) ^ (mb.Vertices[faces[f + 2]] - mb.Vertices[faces[f]])).normed();
		for (uint c = 0; c < 3; ++c)
		{
			face.Corner[c].Vertex = faces[f + c];
			face.Corner[c].Normal = normal;
		}
		mb.Faces.push_back(face);
	}
	return mb;
}

// The triangles whose three corners are in inner that are seen from outside: a ray from the centre, a little off the
// face, over the hemisphere of its normal (directions of a Fibonacci sphere) meets no other triangle
uint seenFaces(const std::vector<NLMISC::CVector> &corners, const std::vector<NLMISC::CVector> &inner)
{
	uint seen = 0;
	for (size_t t = 0; t + 2 < corners.size(); t += 3)
	{
		bool isInner = true;
		for (uint k = 0; k < 3 && isInner; ++k)
			isInner = std::find(inner.begin(), inner.end(), corners[t + k]) != inner.end();
		const NLMISC::CVector n = (corners[t + 1] - corners[t]) ^ (corners[t + 2] - corners[t]);
		if (!isInner || n.norm() <= 0.f)
			continue;
		const NLMISC::CVector centre = (corners[t] + corners[t + 1] + corners[t + 2]) / 3.f + n.normed() * 1e-4f;
		bool escaped = false;
		for (uint i = 0; i < 96 && !escaped; ++i)
		{
			const float z = 1.f - 2.f * ((float)i + 0.5f) / 96.f, r = sqrtf(std::max(0.f, 1.f - z * z)), phi = 2.39996323f * (float)i;
			const NLMISC::CVector d(r * cosf(phi), r * sinf(phi), z);
			if (d * n.normed() < 0.1f)
				continue;
			bool blocked = false;
			for (size_t u = 0; u + 2 < corners.size() && !blocked; u += 3)
				blocked = u != t && segmentCrossesTriangle(centre, centre + d * 100.f, corners[u], corners[u + 1], corners[u + 2]);
			escaped = !blocked;
		}
		if (escaped)
			++seen;
	}
	return seen;
}

// A dome 1 high over a disc of radius 1 (z = 1 - r^2), of material 0, in 4 rings of 16 segments around its centre,
// whose texture coordinates are its own planar mapping (u = 0.5 + x / 2, v = 0.5 + y / 2, as a painted iris is mapped),
// and around it a flat band of material 1 a hundredth wide, its outer border open, of texture coordinates of its own;
// the vertices of each ring half a segment round from those of the ring inside it, a normal up
NL3D::CMesh::CMeshBuild discInABand()
{
	const uint segments = 16, rings = 4;
	NL3D::CMesh::CMeshBuild mb;
	mb.VertexFlags = NL3D::CVertexBuffer::PositionFlag | NL3D::CVertexBuffer::NormalFlag | NL3D::CVertexBuffer::TexCoord0Flag;
	mb.Vertices.push_back(NLMISC::CVector(0.f, 0.f, 1.f));
	// ring i (1 to rings, then the outer border of the band), vertex j: 1 + (i - 1) * segments + j
	for (uint i = 1; i <= rings + 1; ++i)
	{
		const float r = i <= rings ? (float)i / rings : 1.01f;
		for (uint j = 0; j < segments; ++j)
		{
			const float a = 2.f * (float)NLMISC::Pi * (j + 0.5f * (i % 2)) / segments;
			mb.Vertices.push_back(NLMISC::CVector(r * cosf(a), r * sinf(a), i <= rings ? 1.f - r * r : 0.f));
		}
	}
	for (uint i = 0; i <= rings; ++i)
	{
		for (uint j = 0; j < segments; ++j)
		{
			sint32 corners[2][3];
			uint count = 1;
			const sint32 a = i ? (sint32)(1 + (i - 1) * segments + j) : 0, b = i ? (sint32)(1 + (i - 1) * segments + (j + 1) % segments) : 0;
			const sint32 c = (sint32)(1 + i * segments + j), d = (sint32)(1 + i * segments + (j + 1) % segments);
			if (i == 0)
			{
				// the fan of the centre
				corners[0][0] = 0, corners[0][1] = c, corners[0][2] = d;
			}
			else if (i % 2)
			{
				corners[0][0] = a, corners[0][1] = c, corners[0][2] = b;
				corners[1][0] = b, corners[1][1] = c, corners[1][2] = d;
				count = 2;
			}
			else
			{
				corners[0][0] = a, corners[0][1] = c, corners[0][2] = d;
				corners[1][0] = a, corners[1][1] = d, corners[1][2] = b;
				count = 2;
			}
			for (uint t = 0; t < count; ++t)
			{
				NL3D::CMesh::CFace face;
				face.MaterialId = i < rings ? 0 : 1;
				face.SmoothGroup = 1;
				for (uint k = 0; k < 3; ++k)
				{
					const NLMISC::CVector &q = mb.Vertices[corners[t][k]];
					face.Corner[k].Vertex = corners[t][k];
					face.Corner[k].Normal = NLMISC::CVector(0.f, 0.f, 1.f);
					if (face.MaterialId == 0)
						face.Corner[k].Uvws[0] = NLMISC::CUVW(0.5f + 0.5f * q.x, 0.5f + 0.5f * q.y, 0.f);
					else
						face.Corner[k].Uvws[0] = NLMISC::CUVW(2.f + atan2f(q.y, q.x), 2.f + sqrtf(q.x * q.x + q.y * q.y), 0.f);
				}
				mb.Faces.push_back(face);
			}
		}
	}
	return mb;
}

// The largest distance of the UV of a corner of a face of the disc of discInABand, drawn by a level at its own detail or
// half way through its geomorph, from the disc's own mapping at the place of the corner
float discCornersOffTheirMapping(const NL3D::CMeshMRMGeom &geom, uint lod, bool halfWay)
{
	float largest = 0.f;
	NL3D::CVertexBufferRead vertices;
	geom.getVertexBuffer().lock(vertices);
	const std::vector<NL3D::CMRMWedgeGeom> &geomorphs = geom.getGeomorphs(lod);
	for (uint p = 0; p < geom.getNbRdrPass(lod); ++p)
	{
		if (geom.getRdrPassMaterial(lod, p) != 0)
			continue;
		const NL3D::CIndexBuffer &indices = geom.getRdrPassPrimitiveBlock(lod, p);
		NL3D::CIndexBufferRead read;
		indices.lock(read);
		for (uint i = 0; i < indices.getNumIndexes(); ++i)
		{
			const uint index = indices.getFormat() == NL3D::CIndexBuffer::Indices16 ? ((const uint16 *)read.getPtr())[i] : ((const uint32 *)read.getPtr())[i];
			const uint start = index < geomorphs.size() ? geomorphs[index].Start : index;
			const uint end = index < geomorphs.size() ? geomorphs[index].End : index;
			const float t = halfWay ? 0.5f : 1.f;
			const NLMISC::CVector q = *vertices.getVertexCoordPointer(start) * t + *vertices.getVertexCoordPointer(end) * (1.f - t);
			const NLMISC::CUV uv = *vertices.getTexCoordPointer(start, 0) * t + *vertices.getTexCoordPointer(end, 0) * (1.f - t);
			const float du = uv.U - (0.5f + 0.5f * q.x), dv = uv.V - (0.5f + 0.5f * q.y);
			largest = std::max(largest, sqrtf(du * du + dv * dv));
		}
	}
	return largest;
}

// A grid of 8 x 8 squares at z = slope x, its normals up, built as an MRM of 11 levels down to a quarter of its faces
// with one blend shape: the same grid at z = (slope + rise) x, its normals up as well
void buildWithAShape(NL3D::CMeshMRMGeom &geom, float slope, float rise)
{
	const uint n = 8;
	std::vector<float> mesh((n + 1) * (n + 1)), shaped((n + 1) * (n + 1));
	for (uint y = 0; y <= n; ++y)
		for (uint x = 0; x <= n; ++x)
		{
			mesh[y * (n + 1) + x] = slope * x * 0.25f;
			shaped[y * (n + 1) + x] = (slope + rise) * x * 0.25f;
		}
	NL3D::CMesh::CMeshBuild mb = grid(n, false, mesh);
	NL3D::CMesh::CMeshBuild shape = grid(n, false, shaped);
	std::vector<NL3D::CMesh::CMeshBuild *> blendShapes(1, &shape);
	NL3D::CMRMParameters params;
	params.NLods = 11;
	params.Divisor = 4;
	geom.build(mb, blendShapes, 1, params);
}

// The places of the corners of every level of an MRM of buildWithAShape, at the level's own detail and at the start of
// its geomorph, where its blend shape does not move them by (0, 0, rise x) and leave their normal as it was
std::vector<std::string> cornersTheShapeMovesOtherwise(const NL3D::CMeshMRMGeom &geom, float rise)
{
	std::vector<std::string> wrong;
	const NL3D::CBlendShape &bs = geom.getMeshMorpher().BlendShapes[0];
	std::map<uint32, uint> deltaOf;
	for (uint r = 0; r < bs.VertRefs.size(); ++r)
		deltaOf[bs.VertRefs[r]] = r;
	NL3D::CVertexBufferRead vertices;
	geom.getVertexBuffer().lock(vertices);
	for (uint l = 0; l < geom.getNbLod(); ++l)
	{
		const std::vector<NL3D::CMRMWedgeGeom> &geomorphs = geom.getGeomorphs(l);
		for (uint p = 0; p < geom.getNbRdrPass(l); ++p)
		{
			const NL3D::CIndexBuffer &indices = geom.getRdrPassPrimitiveBlock(l, p);
			NL3D::CIndexBufferRead read;
			indices.lock(read);
			for (uint i = 0; i < indices.getNumIndexes(); ++i)
			{
				const uint index = indices.getFormat() == NL3D::CIndexBuffer::Indices16 ? ((const uint16 *)read.getPtr())[i] : ((const uint32 *)read.getPtr())[i];
				for (uint end = 0; end < 2; ++end)
				{
					const uint wedge = index < geomorphs.size() ? (end ? geomorphs[index].End : geomorphs[index].Start) : index;
					const NLMISC::CVector &pos = *vertices.getVertexCoordPointer(wedge);
					std::map<uint32, uint>::const_iterator it = deltaOf.find(wedge);
					const NLMISC::CVector dp = it != deltaOf.end() && it->second < bs.deltaPos.size() ? bs.deltaPos[it->second] : NLMISC::CVector::Null;
					const NLMISC::CVector dn = it != deltaOf.end() && it->second < bs.deltaNorm.size() ? bs.deltaNorm[it->second] : NLMISC::CVector::Null;
					if (fabs(dp.z - rise * pos.x) > 1e-5f || dp.x != 0.f || dp.y != 0.f || dn.norm() > 1e-5f)
						wrong.push_back(NLMISC::toString("level %u%s at (%g, %g): moved by (%g, %g, %g), its normal by (%g, %g, %g)", l, end ? " (geomorph start)" : "", pos.x,
						    pos.y, dp.x, dp.y, dp.z, dn.x, dn.y, dn.z));
				}
			}
		}
	}
	return wrong;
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

// An MRM each level of which adds wedges (a strip of 40 faces in 11 levels of 10 to 40 faces) is saved as before a
// level that adds none was written as 0..0: each level's range of the wedges it adds as built, so that the levels read
// back level by level, from those ranges, as they read back whole. And the geometry of vertices and no face is saved
// to the bytes it always had (the length and the SHA-1 of those bytes).
TEST(CUT3DMeshMRM, anMrmWithoutALevelThatAddsNoWedgeIsSavedAsBefore)
{
	NLUTPIPELINE::CScratchDir scratch("mesh_mrm_as_before");
	NL3D::CMeshMRMGeom forty;
	build(forty, strip(40), 4);
	ASSERT_EQ(11u, forty.getNbLod());
	for (uint l = 1; l < forty.getNbLod(); ++l)
		ASSERT_LT(wedgesOfLevel(forty, l - 1), wedgesOfLevel(forty, l)) << "the precondition: level " << l << " adds a wedge";
	const std::string path = scratch.dir() + "forty.bin";
	ASSERT_FALSE(save(forty, path).empty());
	NL3D::CMeshMRMGeom whole;
	loadWhole(whole, path);
	EXPECT_EQ("", firstDifference(forty, whole)) << "read back whole";
	NL3D::CMeshMRMGeom levels;
	loadLevelByLevel(levels, path);
	EXPECT_EQ("", firstDifference(forty, levels)) << "read back level by level";

	// The geometry of vertices and no face
	const std::vector<uint8> noneBytes = savedWithoutAFace<NL3D::CMeshMRMGeom>(scratch.dir() + "none.bin", 0x00);
	EXPECT_EQ(124u, (uint)noneBytes.size());
	EXPECT_EQ("9C9C0E50BE4AB555EBAA5646DC82024B150DB09A", noneBytes.empty() ? "" : NLMISC::getSHA1(&noneBytes[0], (uint32)noneBytes.size()).toString());
}

// A mesh without a face has no level detail to measure, and the geometry of it is saved to the same bytes whatever
// the memory it was made in held: the face counts and the distances of the level detail are written as zeros
TEST(CUT3DMeshMRM, anMrmWithoutAFaceIsSavedToTheSameBytesFromAnyMemory)
{
	NLUTPIPELINE::CScratchDir scratch("mesh_mrm_no_face_memory");
	const std::vector<uint8> first = savedWithoutAFace<NL3D::CMeshMRMGeom>(scratch.dir() + "first.bin", 0xCD);
	const std::vector<uint8> second = savedWithoutAFace<NL3D::CMeshMRMGeom>(scratch.dir() + "second.bin", 0x5A);
	ASSERT_FALSE(first.empty());
	EXPECT_EQ(first, second);
}

// The same for the geometry of the skinned class
TEST(CUT3DMeshMRM, aSkinnedMrmClassWithoutAFaceIsSavedToTheSameBytesFromAnyMemory)
{
	NLUTPIPELINE::CScratchDir scratch("mesh_mrm_skinned_no_face_memory");
	const std::vector<uint8> first = savedWithoutAFace<NL3D::CMeshMRMSkinnedGeom>(scratch.dir() + "first.bin", 0xCD);
	const std::vector<uint8> second = savedWithoutAFace<NL3D::CMeshMRMSkinnedGeom>(scratch.dir() + "second.bin", 0x5A);
	ASSERT_FALSE(first.empty());
	EXPECT_EQ(first, second);
}

// Every level of an MRM draws vertices of the mesh it was built from, where the mesh has them: a collapse keeps one of
// the two vertices of its edge in place (the end of the lesser quadric error), it never makes a new position
TEST(CUT3DMeshMRM, theLevelsDrawTheVerticesOfTheMeshWhereTheyAre)
{
	std::vector<float> heights(7 * 7, 0.f);
	for (uint v = 0; v < heights.size(); ++v)
		heights[v] = 0.05f * (float)((v * 31u) % 7u);
	const NL3D::CMesh::CMeshBuild mb = grid(6, true, heights);
	NL3D::CMeshMRMGeom geom;
	build(geom, mb, 4);
	ASSERT_EQ(11u, geom.getNbLod());
	for (uint l = 0; l < geom.getNbLod(); ++l)
	{
		const std::vector<NLMISC::CVector> corners = trianglesOfLevel(geom, l);
		ASSERT_FALSE(corners.empty()) << "level " << l;
		for (size_t c = 0; c < corners.size(); ++c)
			EXPECT_NE(mb.Vertices.end(), std::find(mb.Vertices.begin(), mb.Vertices.end(), corners[c])) << "level " << l << ": a corner at "
			                                                                                            << corners[c].x << " " << corners[c].y << " " << corners[c].z;
	}
}

// The raised middle vertex of a flat grid stays in every level: removing it costs the distance of its faces to the
// plane, removing a vertex of the flat part costs nothing
TEST(CUT3DMeshMRM, theRaisedVertexOfAFlatGridStaysInEveryLevel)
{
	std::vector<float> heights(7 * 7, 0.f);
	const uint middle = 3 * 7 + 3;
	heights[middle] = 0.5f;
	const NL3D::CMesh::CMeshBuild mb = grid(6, false, heights);
	NL3D::CMeshMRMGeom geom;
	build(geom, mb, 4);
	ASSERT_EQ(11u, geom.getNbLod());
	for (uint l = 0; l < geom.getNbLod(); ++l)
	{
		const std::vector<NLMISC::CVector> corners = trianglesOfLevel(geom, l);
		EXPECT_NE(corners.end(), std::find(corners.begin(), corners.end(), mb.Vertices[middle])) << "level " << l << " (" << corners.size() / 3 << " faces)";
	}
}

// No level of a flat mesh of uneven triangles turns a face over: a collapse that would turn the normal of a face it
// keeps by more than about 78 degrees waits behind the others, and a flat mesh always has another collapse
TEST(CUT3DMeshMRM, noLevelOfAFlatMeshTurnsAFaceOver)
{
	const NL3D::CMesh::CMeshBuild mb = grid(8, true, std::vector<float>());
	NL3D::CMeshMRMGeom geom;
	build(geom, mb, 20);
	ASSERT_EQ(11u, geom.getNbLod());
	for (uint l = 0; l < geom.getNbLod(); ++l)
	{
		const std::vector<NLMISC::CVector> corners = trianglesOfLevel(geom, l);
		for (size_t c = 0; c + 2 < corners.size(); c += 3)
		{
			const NLMISC::CVector n = (corners[c + 1] - corners[c]) ^ (corners[c + 2] - corners[c]);
			EXPECT_GE(n.z, 0.f) << "level " << l << ": face " << c / 3 << " turned over";
		}
	}
}

// A collapse that deletes a face takes it out of the lists of faces of its three vertices, and the builder checks at
// each collapse that the lists of the two vertices of its edge hold no deleted face (an assertion): the collapses of a
// grid reach vertices that were the third vertex of a face deleted before, at every level, down to the faces the divisor
// asks (its 128 faces over 20)
TEST(CUT3DMeshMRM, aGridIsBuiltWithTheListsOfFacesOfItsVerticesHoldingNoDeletedFace)
{
	NL3D::CMeshMRMGeom geom;
	build(geom, grid(8, true, std::vector<float>()), 20);
	EXPECT_EQ(11u, geom.getNbLod());
	uint coarsest = 0;
	for (uint p = 0; p < geom.getNbRdrPass(0); ++p)
		coarsest += geom.getRdrPassPrimitiveBlock(0, p).getNumIndexes() / 3;
	EXPECT_GT(coarsest, 0u);
	EXPECT_LE(coarsest, 128u / 20u);
}

// No level passes a face through another: a collapse that would leave a face it keeps crossing a face it did not cross
// waits behind the others. Two tubes one ring of faces long (no collapse along them is free), the outer of twice the
// sides of the inner and a hundredth of their radius outside it: the outer tube costs less to collapse, and an outer
// vertex at the angle of an inner one, collapsed onto its neighbour around the tube, leaves a face that passes inside
// the inner tube
TEST(CUT3DMeshMRM, noLevelOfTwoTubesOneInTheOtherPassesAFaceThroughAnother)
{
	const NL3D::CMesh::CMeshBuild mb = tubes(12, 24, 1, 0.01f);
	NL3D::CMeshMRMGeom geom;
	build(geom, mb, 2);
	ASSERT_EQ(11u, geom.getNbLod());
	for (uint l = 0; l < geom.getNbLod(); ++l)
	{
		const std::vector<NLMISC::CVector> corners = trianglesOfLevel(geom, l);
		EXPECT_EQ(0u, crossingPairs(corners)) << "level " << l << " (" << corners.size() / 3 << " faces)";
	}
}

// No level shows a surface from inside the mesh: a collapse after which, or half way through whose geomorph, a face of
// vertices seen from nowhere at the finest level would be seen from outside waits behind the others, and where every
// collapse left would show it, those that take the inside away go first. A box with a low pyramid on its top and a
// small closed pocket under the pyramid: the pyramid flattened leaves the pocket over the top of the box without a face
// crossing another, unless the pocket went before
TEST(CUT3DMeshMRM, noLevelShowsThePocketInsideABox)
{
	std::vector<NLMISC::CVector> pocket;
	const NL3D::CMesh::CMeshBuild mb = boxWithAPocket(pocket);
	NL3D::CMeshMRMGeom geom;
	build(geom, mb, 4);
	ASSERT_EQ(11u, geom.getNbLod());
	ASSERT_EQ(0u, seenFaces(trianglesOfLevel(geom, 10), pocket)) << "the precondition: the finest level hides the pocket";
	for (uint l = 0; l < geom.getNbLod(); ++l)
	{
		const std::vector<NLMISC::CVector> corners = trianglesOfLevel(geom, l);
		EXPECT_EQ(0u, seenFaces(corners, pocket)) << "level " << l << " (" << corners.size() / 3 << " faces)";
		EXPECT_EQ(0u, seenFaces(trianglesOfLevelHalfWay(geom, l), pocket)) << "half way through the geomorph of level " << l;
	}
}

// No level drags the texture of a disc across its border: a collapse after which a corner of the vertex that goes would
// keep a UV no face of the edge holds (across a seam of the UV set or a border of materials) costs the length of its
// edge as the bound of the distance of the original vertices, the distance the texels of the corner move. The vertices
// of the border of the disc are those of the band, whose outer border is open: the collapse of an edge across the band,
// which keeps its open vertex in place, leaves the corners of the disc at the vertex that goes with their UV about a fifth
// of the radius away (the band's vertices are half a segment round from the disc's), the texture of the disc dragged by
// the length of the edge (about a tenth of its width in UV); costed by the geometry alone, which the band a hundredth
// wide hardly changes, such collapses come from 100 faces down. Every corner of the disc keeps the UV of its place, at
// every level and half way through every geomorph, down to the faces the divisor asks (144 over 2)
TEST(CUT3DMeshMRM, noLevelDragsTheTextureOfADiscAcrossItsBorder)
{
	NL3D::CMRMParameters params;
	params.NLods = 11;
	params.Divisor = 2;
	std::vector<NL3D::CMesh::CMeshBuild *> blendShapes;
	NL3D::CMeshMRMGeom geom;
	NL3D::CMesh::CMeshBuild mesh = discInABand();
	geom.build(mesh, blendShapes, 2, params);
	ASSERT_EQ(11u, geom.getNbLod());
	for (uint l = 0; l < geom.getNbLod(); ++l)
	{
		EXPECT_GT(1e-4f, discCornersOffTheirMapping(geom, l, false)) << "level " << l << " (" << trianglesOfLevel(geom, l).size() / 3 << " faces)";
		EXPECT_GT(1e-4f, discCornersOffTheirMapping(geom, l, true)) << "half way through the geomorph of level " << l;
	}
	EXPECT_GE(144u / 2u, trianglesOfLevel(geom, 0).size() / 3) << "the coarsest level";
}

// The blend shape values of a wedge two levels share are one: the final build takes a wedge of equal values of the
// mesh in two levels for one, and writes its blend shape values from every corner that reaches it
// (CLevelStats::BlendShapeConflicts), so a wedge a level keeps as it was keeps the values of its blend shapes too. A
// flat grid whose blend shape tilts it by 45 degrees (z = x), the normals up in the shape as in the mesh: no level's
// normals turn in the mesh, so none changes in the shape, and every corner of every level, at the level's own detail
// and at the start of its geomorph, is moved by the shape's own delta: raised by its x, its normal as it was.
TEST(CUT3DMeshMRM, theBlendShapeValuesOfAWedgeTwoLevelsShareAreOne)
{
	NL3D::CMeshMRMGeom geom;
	buildWithAShape(geom, 0.f, 1.f);
	ASSERT_EQ(11u, geom.getNbLod());
	ASSERT_EQ(1u, geom.getMeshMorpher().BlendShapes.size());
	const std::vector<std::string> wrong = cornersTheShapeMovesOtherwise(geom, 1.f);
	EXPECT_TRUE(wrong.empty()) << wrong.size() << " corners, the first " << wrong[0];
}

// A blend shape that moves no normal moves none in any level: where a coarser level's normal is made again from its
// faces, the blend shape keeps the move of its normal (its normal less the mesh's), here none. A grid tilted by 45
// degrees (z = x) whose normals are up, so that the normals of its coarser levels are made again from their faces, and
// a blend shape that raises it by a fifth of its x, its normals up as well: every corner of every level is raised by a
// fifth of its x and keeps its normal.
TEST(CUT3DMeshMRM, aBlendShapeThatMovesNoNormalMovesNoneInAnyLevel)
{
	NL3D::CMeshMRMGeom geom;
	buildWithAShape(geom, 1.f, 0.2f);
	ASSERT_EQ(11u, geom.getNbLod());
	ASSERT_EQ(1u, geom.getMeshMorpher().BlendShapes.size());
	const std::vector<std::string> wrong = cornersTheShapeMovesOtherwise(geom, 0.2f);
	EXPECT_TRUE(wrong.empty()) << wrong.size() << " corners, the first " << wrong[0];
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
