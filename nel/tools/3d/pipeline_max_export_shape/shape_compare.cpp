/**
 * \file shape_compare.cpp
 * \brief See shape_compare.h.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5
 * \author Claude Opus 4.8
 * \author Grok 4.5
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
#include "shape_compare.h"

#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/mem_stream.h>

#include <nel/3d/animated_material.h>
#include <nel/3d/animated_morph.h>
#include <nel/3d/index_buffer.h>
#include <nel/3d/lod_character_texture.h>
#include <nel/3d/mesh.h>
#include <nel/3d/mesh_base.h>
#include <nel/3d/mesh_morpher.h>
#include <nel/3d/mesh_mrm.h>
#include <nel/3d/mesh_mrm_skinned.h>
#include <nel/3d/mesh_multi_lod.h>
#include <nel/3d/mesh_vertex_program.h>
#include <nel/3d/seg_remanence_shape.h>
#include <nel/3d/shadow_skin.h>
#include <nel/3d/shape.h>
#include <nel/3d/texture_blend.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/texture_multi_file.h>
#include <nel/3d/vertex_buffer.h>
#include <nel/3d/water_shape.h>
#include <nel/3d/flare_shape.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace SHAPECOMPARE {

namespace {

uint32 floatUlp(float a, float b)
{
	uint32 ia, ib;
	memcpy(&ia, &a, 4);
	memcpy(&ib, &b, 4);
	if ((ia >> 31) != (ib >> 31)) return 0xFFFFFFFF;
	uint32 d = ia > ib ? ia - ib : ib - ia;
	return d;
}

// Float-noise tolerance: near-zero absolute noise or a few ulp on larger values.
bool floatNoiseTol(float a, float b, float absTol)
{
	if (a == b) return true;
	if (fabsf(a - b) <= absTol) return true;
	return floatUlp(a, b) <= 32;
}

bool floatNoise(float a, float b)
{
	return floatNoiseTol(a, b, 2e-6f);
}

bool vectorNoise(const NLMISC::CVector &a, const NLMISC::CVector &b)
{
	return floatNoise(a.x, b.x) && floatNoise(a.y, b.y) && floatNoise(a.z, b.z);
}

/// An MRM geometry of either class as the comparison reads it, the buffer of the skinned class dequantized
struct CMrmView
{
	struct CPass
	{
		uint32 Material;
		bool Indices16;
		std::vector<uint32> Indices;
	};
	struct CLod
	{
		std::vector<CPass> Passes;
		std::vector<NL3D::CMRMWedgeGeom> Geomorphs;
	};

	/// The class of skinned MRMs (CMeshMRMSkinnedGeom), whose values are packed: positions to 16 bits with a step,
	/// normals and UVs to fixed steps, weights to bytes
	bool Packed;
	/// The step of the packed positions, 0 for floats
	float PositionStep;
	bool Skinned;
	NL3D::CVertexBuffer VB;
	std::vector<NL3D::CMesh::CSkinWeight> SkinWeights;
	std::vector<std::string> Bones;
	std::vector<CLod> Lods;
	NL3D::CMRMLevelDetail LevelDetail;
	NLMISC::CAABBoxExt BBox;
	/// The blend shapes, whose vertices are those of the buffer; null for the class of skinned MRMs, which has none
	const NL3D::CMeshMorpher *Morpher;
	/// The vertex program, null when there is none
	NL3D::IMeshVertexProgram *VertexProgram;
	/// The shadow skin, a mesh of its own over the bones
	const NL3D::CShadowSkin *ShadowSkin;
};

void readIndices(const NL3D::CIndexBuffer &ib, CMrmView::CPass &pass)
{
	pass.Indices16 = ib.getFormat() == NL3D::CIndexBuffer::Indices16;
	pass.Indices.resize(ib.getNumIndexes());
	if (pass.Indices.empty())
		return;
	NL3D::CIndexBufferRead read;
	ib.lock(read);
	for (uint i = 0; i < ib.getNumIndexes(); ++i)
		pass.Indices[i] = pass.Indices16 ? (uint32)((const uint16 *)read.getPtr())[i] : ((const uint32 *)read.getPtr())[i];
}

/// The view of a geometry of one of the two MRM classes, false for another class
bool mrmViewOf(const NL3D::IMeshGeom *geom, CMrmView &view)
{
	if (const NL3D::CMeshMRMGeom *g = dynamic_cast<const NL3D::CMeshMRMGeom *>(geom))
	{
		view.Packed = false;
		view.VB = g->getVertexBuffer();
		view.SkinWeights = g->getSkinWeights();
		view.Bones = g->getBonesName();
		view.Lods.resize(g->getNbLod());
		for (uint l = 0; l < g->getNbLod(); ++l)
		{
			view.Lods[l].Passes.resize(g->getNbRdrPass(l));
			for (uint p = 0; p < g->getNbRdrPass(l); ++p)
			{
				view.Lods[l].Passes[p].Material = g->getRdrPassMaterial(l, p);
				readIndices(g->getRdrPassPrimitiveBlock(l, p), view.Lods[l].Passes[p]);
			}
			view.Lods[l].Geomorphs = g->getGeomorphs(l);
		}
		view.PositionStep = 0.f;
		view.Skinned = g->isSkinned();
		view.LevelDetail = g->getLevelDetail();
		view.BBox = g->getBoundingBox();
		view.Morpher = &g->getMeshMorpher();
		view.VertexProgram = g->getMeshVertexProgram();
		view.ShadowSkin = &g->getShadowSkin();
		return true;
	}
	if (const NL3D::CMeshMRMSkinnedGeom *g = dynamic_cast<const NL3D::CMeshMRMSkinnedGeom *>(geom))
	{
		view.Packed = true;
		g->getVertexBuffer(view.VB);
		g->getSkinWeights(view.SkinWeights);
		view.Bones = g->getBonesName();
		view.Lods.resize(g->getNbLod());
		for (uint l = 0; l < g->getNbLod(); ++l)
		{
			view.Lods[l].Passes.resize(g->getNbRdrPass(l));
			for (uint p = 0; p < g->getNbRdrPass(l); ++p)
			{
				view.Lods[l].Passes[p].Material = g->getRdrPassMaterial(l, p);
				NL3D::CIndexBuffer ib;
				g->getRdrPassPrimitiveBlock(l, p, ib);
				readIndices(ib, view.Lods[l].Passes[p]);
			}
			view.Lods[l].Geomorphs = g->getGeomorphs(l);
		}
		// The positions are packed to 16 bits with a step: the largest coordinate of the buffer packs to 32767 steps,
		// and the step is never under the default one (CPackedVertexBuffer::build)
		float largest = 0.f;
		if (view.VB.getNumVertices())
		{
			NL3D::CVertexBufferRead read;
			view.VB.lock(read);
			for (uint v = 0; v < view.VB.getNumVertices(); ++v)
			{
				const NLMISC::CVector &p = *read.getVertexCoordPointer(v);
				largest = std::max(largest, std::max(fabsf(p.x), std::max(fabsf(p.y), fabsf(p.z))));
			}
		}
		view.PositionStep = std::max(NL3D_MESH_MRM_SKINNED_DEFAULT_POS_SCALE, largest / 32767.f);
		view.Skinned = true;
		view.LevelDetail = g->getLevelDetail();
		view.BBox = g->getBoundingBox();
		view.Morpher = nullptr;
		view.VertexProgram = nullptr;
		view.ShadowSkin = &g->getShadowSkin();
		return true;
	}
	return false;
}

// ---------------------------------------------------------------------------------------------
// The finest level of an MRM as a set

/// The kinds of values of a vertex, as the comparison of the finest level counts them
enum TValueKind
{
	KindPosition,
	KindNormal,
	KindUv,
	KindColour,
	KindWeights,
	KindMorph,
	KindOther,
	NumKinds
};

/// The names of the kinds: in "differ in their ... only" and in the counts of the class line
const char *s_KindName[NumKinds] = { "position", "normal", "UVs", "colours", "weights", "blend shapes", "other values" };
const char *s_KindCount[NumKinds] = { "positions", "normals", "UVs", "colours", "weights", "blend shapes", "other values" };

/// A vertex of the finest level by its values
struct CFinestVertex
{
	NLMISC::CVector Pos;
	/// The normal and the tangent
	std::vector<float> Normal;
	/// The texture coordinates of every stage
	std::vector<float> Uv;
	/// The primary and secondary colours
	std::vector<uint8> Colour;
	/// The weights by the name of their bone, sorted by name (the indices of the bones follow the order of the list of
	/// bones, which follows the buffer)
	std::vector<std::pair<std::string, float> > Weights;
	/// What each blend shape moves the vertex by, the blend shapes in their order (each the components of the values it
	/// moves: position, normal, tangent, UV, colour; 0 for a vertex it does not move)
	std::vector<float> Morph;
	/// The other values byte by byte: the weights and palette of the buffer when the skin weights are not used, the fog
	std::vector<uint8> Other;

	/// (a vertex whose wedge is not in the buffer keeps this position)
	CFinestVertex()
	    : Pos(0.f, 0.f, 0.f)
	{
	}
};

struct CFinestTriangle
{
	uint32 Material;
	uint32 Vertex[3];
};

/// The finest level of an MRM: the wedges it draws, its geomorph slots resolved to the wedges they are at the finest
/// level, and its triangles over them
struct CFinestLevel
{
	std::vector<CFinestVertex> Vertices;
	std::vector<CFinestTriangle> Triangles;
	/// Corners whose wedge is not in the buffer
	uint OutOfBuffer;
};

void appendBytes(std::vector<uint8> &dest, const uint8 *bytes, uint size)
{
	dest.insert(dest.end(), bytes, bytes + size);
}

/// The deltas of the blend shapes at a wedge of the buffer, appended to morph (zeros where a blend shape does not move it)
void appendMorph(const std::vector<NL3D::CBlendShape> &shapes, const std::vector<std::map<uint32, uint32> > &deltaOfWedge, uint32 wedge,
    std::vector<float> &morph)
{
	for (size_t s = 0; s < shapes.size(); ++s)
	{
		const NL3D::CBlendShape &shape = shapes[s];
		std::map<uint32, uint32>::const_iterator it = deltaOfWedge[s].find(wedge);
		const bool moved = it != deltaOfWedge[s].end();
		const uint32 d = moved ? it->second : 0;
		const std::vector<NLMISC::CVector> *vectors[3] = { &shape.deltaPos, &shape.deltaNorm, &shape.deltaTgSpace };
		for (uint k = 0; k < 3; ++k)
		{
			if (vectors[k]->empty())
				continue;
			const NLMISC::CVector v = moved && d < vectors[k]->size() ? (*vectors[k])[d] : NLMISC::CVector::Null;
			morph.push_back(v.x);
			morph.push_back(v.y);
			morph.push_back(v.z);
		}
		if (!shape.deltaUV.empty())
		{
			morph.push_back(moved && d < shape.deltaUV.size() ? shape.deltaUV[d].U : 0.f);
			morph.push_back(moved && d < shape.deltaUV.size() ? shape.deltaUV[d].V : 0.f);
		}
		if (!shape.deltaCol.empty())
		{
			const NLMISC::CRGBAF colour = moved && d < shape.deltaCol.size() ? shape.deltaCol[d] : NLMISC::CRGBAF(0.f, 0.f, 0.f, 0.f);
			morph.push_back(colour.R);
			morph.push_back(colour.G);
			morph.push_back(colour.B);
			morph.push_back(colour.A);
		}
	}
}

/// The finest level of an MRM view; with morph, the deltas of its blend shapes at each vertex (CFinestVertex::Morph). The
/// values of the buffer whose flags leftOut holds are left out of the vertices.
void resolveFinest(const CMrmView &view, CFinestLevel &level, bool morph, uint leftOut = 0)
{
	level.OutOfBuffer = 0;
	if (view.Lods.empty())
		return;
	// A geomorph slot of a level is drawn between the wedges Start and End, at Start when the level is drawn whole
	// (CMeshMRMGeom::applyGeomorph); the finest level drawn whole is the mesh before the collapse
	const CMrmView::CLod &lod = view.Lods.back();
	std::map<uint32, uint32> vertexOfWedge;
	std::vector<uint32> wedges;
	for (uint p = 0; p < lod.Passes.size(); ++p)
	{
		const CMrmView::CPass &pass = lod.Passes[p];
		for (uint t = 0; t + 2 < pass.Indices.size(); t += 3)
		{
			CFinestTriangle triangle;
			triangle.Material = pass.Material;
			for (uint k = 0; k < 3; ++k)
			{
				const uint32 index = pass.Indices[t + k];
				const uint32 wedge = index < lod.Geomorphs.size() ? lod.Geomorphs[index].Start : index;
				std::map<uint32, uint32>::const_iterator it = vertexOfWedge.find(wedge);
				if (it == vertexOfWedge.end())
				{
					it = vertexOfWedge.insert(std::make_pair(wedge, (uint32)wedges.size())).first;
					wedges.push_back(wedge);
				}
				triangle.Vertex[k] = it->second;
			}
			level.Triangles.push_back(triangle);
		}
	}

	level.Vertices.resize(wedges.size());
	// (the delta of each wedge a blend shape moves, by the wedge)
	std::vector<std::map<uint32, uint32> > deltaOfWedge;
	if (morph && view.Morpher)
	{
		deltaOfWedge.resize(view.Morpher->BlendShapes.size());
		for (size_t s = 0; s < deltaOfWedge.size(); ++s)
		{
			const std::vector<uint32> &refs = view.Morpher->BlendShapes[s].VertRefs;
			for (size_t r = 0; r < refs.size(); ++r)
				deltaOfWedge[s][refs[r]] = (uint32)r;
		}
	}
	const NL3D::CVertexBuffer &vb = view.VB;
	NL3D::CVertexBufferRead read;
	if (vb.getNumVertices())
		vb.lock(read);
	const uint16 format = vb.getVertexFormat();
	for (uint v = 0; v < wedges.size(); ++v)
	{
		CFinestVertex &vertex = level.Vertices[v];
		const uint32 wedge = wedges[v];
		if (wedge >= vb.getNumVertices())
		{
			++level.OutOfBuffer;
			continue;
		}
		const uint8 *bytes = (const uint8 *)read.getVertexCoordPointer(wedge);
		for (uint value = 0; value < NL3D::CVertexBuffer::NumValue; ++value)
		{
			if (!(format & (1 << value)) || (leftOut & (1 << value)))
				continue;
			const NL3D::CVertexBuffer::TType type = vb.getValueType(value);
			const uint8 *data = bytes + vb.getValueOffEx((NL3D::CVertexBuffer::TValue)value);
			const uint size = NL3D::CVertexBuffer::SizeType[type];
			const bool isFloat = type == NL3D::CVertexBuffer::Float1 || type == NL3D::CVertexBuffer::Float2
			    || type == NL3D::CVertexBuffer::Float3 || type == NL3D::CVertexBuffer::Float4;
			std::vector<float> *floats = nullptr;
			if (value == NL3D::CVertexBuffer::Position && type == NL3D::CVertexBuffer::Float3)
				memcpy(&vertex.Pos, data, sizeof(NLMISC::CVector));
			else if (isFloat && (value == NL3D::CVertexBuffer::Normal || value == NL3D::CVertexBuffer::Tangent))
				floats = &vertex.Normal;
			else if (isFloat && value >= NL3D::CVertexBuffer::TexCoord0 && value <= NL3D::CVertexBuffer::TexCoord7)
				floats = &vertex.Uv;
			else if (value == NL3D::CVertexBuffer::PrimaryColor || value == NL3D::CVertexBuffer::SecondaryColor)
				appendBytes(vertex.Colour, data, size);
			else if ((value == NL3D::CVertexBuffer::Weight || value == NL3D::CVertexBuffer::PaletteSkin) && !view.SkinWeights.empty())
				continue; // the skin weights by the names of their bones instead
			else
				appendBytes(vertex.Other, data, size);
			if (floats)
			{
				const uint n = NL3D::CVertexBuffer::NumComponentsType[type];
				for (uint c = 0; c < n; ++c)
				{
					float f;
					memcpy(&f, data + c * sizeof(float), sizeof(float));
					floats->push_back(f);
				}
			}
		}
		if (morph && view.Morpher)
			appendMorph(view.Morpher->BlendShapes, deltaOfWedge, wedge, vertex.Morph);
		if (wedge < view.SkinWeights.size())
		{
			std::map<std::string, float> byName;
			const NL3D::CMesh::CSkinWeight &skin = view.SkinWeights[wedge];
			for (uint k = 0; k < NL3D_MESH_SKINNING_MAX_MATRIX; ++k)
			{
				if (skin.Weights[k] <= 0.f)
					continue;
				const uint32 bone = skin.MatrixId[k];
				byName[bone < view.Bones.size() ? view.Bones[bone] : NLMISC::toString("#%u", bone)] += skin.Weights[k];
			}
			vertex.Weights.assign(byName.begin(), byName.end());
		}
	}
}

/// The tolerances of the values of the finest level: those of the field comparison (positions and UVs within 2e-6
/// or 32 ulp, normals within 1e-4 or 32 ulp, weights within 2e-4), and for the packed class one step of its packing
/// (positions one position step, UVs 1/8192, weights 1.5/255; its normal step 1/32767 is under 1e-4)
struct CFinestTolerance
{
	bool Packed;
	float PositionStep;
};

bool floatEqual(float a, float b, float absTol, float step)
{
	return floatNoiseTol(a, b, absTol) || (step > 0.f && fabsf(a - b) <= step * 1.001f);
}

bool floatsEqual(const std::vector<float> &a, const std::vector<float> &b, float absTol, float step)
{
	if (a.size() != b.size())
		return false;
	for (size_t i = 0; i < a.size(); ++i)
		if (!floatEqual(a[i], b[i], absTol, step))
			return false;
	return true;
}

bool positionEqual(const NLMISC::CVector &a, const NLMISC::CVector &b, const CFinestTolerance &tolerance)
{
	return floatEqual(a.x, b.x, 2e-6f, tolerance.PositionStep) && floatEqual(a.y, b.y, 2e-6f, tolerance.PositionStep)
	    && floatEqual(a.z, b.z, 2e-6f, tolerance.PositionStep);
}

/// The largest difference of the weights of two vertices by the names of their bones (a bone one of them does not have
/// has the weight 0 there)
float weightsDifference(const std::vector<std::pair<std::string, float> > &a, const std::vector<std::pair<std::string, float> > &b)
{
	float largest = 0.f;
	size_t i = 0, j = 0;
	while (i < a.size() || j < b.size())
	{
		if (j == b.size() || (i < a.size() && a[i].first < b[j].first))
			largest = std::max(largest, a[i++].second);
		else if (i == a.size() || b[j].first < a[i].first)
			largest = std::max(largest, b[j++].second);
		else
			largest = std::max(largest, fabsf(a[i++].second - b[j++].second));
	}
	return largest;
}

/// The kinds of values in which two vertices differ, as bits
uint differingKinds(const CFinestVertex &a, const CFinestVertex &b, const CFinestTolerance &tolerance)
{
	uint kinds = 0;
	if (!positionEqual(a.Pos, b.Pos, tolerance))
		kinds |= 1 << KindPosition;
	if (!floatsEqual(a.Normal, b.Normal, 1e-4f, 0.f))
		kinds |= 1 << KindNormal;
	if (!floatsEqual(a.Uv, b.Uv, 2e-6f, tolerance.Packed ? 1.f / 8192.f : 0.f))
		kinds |= 1 << KindUv;
	if (a.Colour != b.Colour)
		kinds |= 1 << KindColour;
	if (weightsDifference(a.Weights, b.Weights) > (tolerance.Packed ? 1.5f / 255.f : 2e-4f))
		kinds |= 1 << KindWeights;
	if (!floatsEqual(a.Morph, b.Morph, 1e-4f, 0.f))
		kinds |= 1 << KindMorph;
	if (a.Other != b.Other)
		kinds |= 1 << KindOther;
	return kinds;
}

float largestOf(const std::vector<float> &a, const std::vector<float> &b)
{
	float largest = 0.f;
	for (size_t i = 0; i < a.size() && i < b.size(); ++i)
		largest = std::max(largest, fabsf(a[i] - b[i]));
	return a.size() == b.size() ? largest : 1e30f;
}

float colourDifference(const std::vector<uint8> &a, const std::vector<uint8> &b)
{
	float largest = 0.f;
	for (size_t i = 0; i < a.size() && i < b.size(); ++i)
		largest = std::max(largest, (float)abs((int)a[i] - (int)b[i]));
	return largest;
}

/// How much two vertices differ in one kind of value (the largest difference of a component)
float kindDifference(const CFinestVertex &a, const CFinestVertex &b, uint kind)
{
	switch (kind)
	{
	case KindPosition:
		return std::max(fabsf(a.Pos.x - b.Pos.x), std::max(fabsf(a.Pos.y - b.Pos.y), fabsf(a.Pos.z - b.Pos.z)));
	case KindNormal:
		return largestOf(a.Normal, b.Normal);
	case KindUv:
		return largestOf(a.Uv, b.Uv);
	case KindWeights:
		return weightsDifference(a.Weights, b.Weights);
	case KindMorph:
		return largestOf(a.Morph, b.Morph);
	case KindColour:
		return colourDifference(a.Colour, b.Colour);
	default:
		return 0.f;
	}
}

/// The vertices of a triangle turned so that the least comes first (its winding kept)
struct CTriangleKey
{
	uint32 V[3];
	bool operator<(const CTriangleKey &o) const
	{
		return V[0] != o.V[0] ? V[0] < o.V[0] : (V[1] != o.V[1] ? V[1] < o.V[1] : V[2] < o.V[2]);
	}
};

CTriangleKey triangleKey(uint32 a, uint32 b, uint32 c)
{
	CTriangleKey key;
	if (a <= b && a <= c)
	{
		key.V[0] = a;
		key.V[1] = b;
		key.V[2] = c;
	}
	else if (b <= a && b <= c)
	{
		key.V[0] = b;
		key.V[1] = c;
		key.V[2] = a;
	}
	else
	{
		key.V[0] = c;
		key.V[1] = a;
		key.V[2] = b;
	}
	return key;
}

/// The comparison of two finest levels as sets
struct CFinestComparison
{
	uint VerticesA, VerticesB, TrianglesA, TrianglesB;
	/// Vertices of A that differ from their vertex of B in one kind of value only, and the largest such difference
	uint Kind[NumKinds];
	float Largest[NumKinds];
	/// Vertices of A at the place of a vertex of B that differ from it in several kinds of values
	uint Several;
	/// Vertices without a vertex at their place in the other level
	uint UnpairedA, UnpairedB;
	/// Triangles of one level that are not in the other, between the vertices paired above
	uint TrianglesOnlyA, TrianglesOnlyB;
	/// Triangles of A that are in B with another material
	uint Materials;
	/// Corners whose wedge is not in the buffer
	uint OutOfBuffer;

	CFinestComparison()
	    : VerticesA(0)
	    , VerticesB(0)
	    , TrianglesA(0)
	    , TrianglesB(0)
	    , Several(0)
	    , UnpairedA(0)
	    , UnpairedB(0)
	    , TrianglesOnlyA(0)
	    , TrianglesOnlyB(0)
	    , Materials(0)
	    , OutOfBuffer(0)
	{
		for (uint k = 0; k < NumKinds; ++k)
		{
			Kind[k] = 0;
			Largest[k] = 0.f;
		}
	}

	bool equal() const
	{
		for (uint k = 0; k < NumKinds; ++k)
			if (Kind[k])
				return false;
		return !Several && !UnpairedA && !UnpairedB && !TrianglesOnlyA && !TrianglesOnlyB && !Materials && !OutOfBuffer;
	}

	bool normalsOnly() const
	{
		for (uint k = 0; k < NumKinds; ++k)
			if (k != KindNormal && Kind[k])
				return false;
		return Kind[KindNormal] && !Several && !UnpairedA && !UnpairedB && !TrianglesOnlyA && !TrianglesOnlyB && !Materials
		    && !OutOfBuffer;
	}

	/// The words of the class line: "normals only (12 of 310 vertices)", or the counts of what differs
	std::string classText() const
	{
		if (normalsOnly())
			return NLMISC::toString("normals only (%u of %u vertices)", Kind[KindNormal], VerticesA);
		std::string text;
		for (uint k = 0; k < NumKinds; ++k)
			if (Kind[k])
				text += NLMISC::toString("%s%s %u", text.empty() ? "" : ", ", s_KindCount[k], Kind[k]);
		if (Several)
			text += NLMISC::toString("%sseveral values %u", text.empty() ? "" : ", ", Several);
		if (UnpairedA + UnpairedB)
			text += NLMISC::toString("%sunpaired %u", text.empty() ? "" : ", ", UnpairedA + UnpairedB);
		if (TrianglesOnlyA + TrianglesOnlyB)
			text += NLMISC::toString("%striangles %u", text.empty() ? "" : ", ", TrianglesOnlyA + TrianglesOnlyB);
		if (Materials)
			text += NLMISC::toString("%smaterials %u", text.empty() ? "" : ", ", Materials);
		if (OutOfBuffer)
			text += NLMISC::toString("%soutside the buffer %u", text.empty() ? "" : ", ", OutOfBuffer);
		return text + NLMISC::toString(" (%u vs %u vertices, %u vs %u triangles)", VerticesA, VerticesB, TrianglesA, TrianglesB);
	}
};

/// The order of the vertices by their x, a strict weak order with NaN too: a NaN after every number, the vertices of a NaN
/// by their index (a NaN pairs with no vertex in the first pass, and differs in its position from every number)
bool lessByX(const std::pair<float, uint32> &a, const std::pair<float, uint32> &b)
{
	const bool nanA = a.first != a.first, nanB = b.first != b.first;
	if (nanA || nanB)
		return nanA == nanB ? a.second < b.second : nanB;
	return a.first != b.first ? a.first < b.first : a.second < b.second;
}

void compareFinest(const CFinestLevel &a, const CFinestLevel &b, const CFinestTolerance &tolerance, CFinestComparison &c)
{
	const uint na = (uint)a.Vertices.size(), nb = (uint)b.Vertices.size();
	c.VerticesA = na;
	c.VerticesB = nb;
	c.TrianglesA = (uint)a.Triangles.size();
	c.TrianglesB = (uint)b.Triangles.size();
	c.OutOfBuffer = a.OutOfBuffer + b.OutOfBuffer;
	std::vector<sint32> pairOfA(na, -1);
	std::vector<bool> paired(nb, false);

	// The vertices equal in every value, the nearest first, found among those of B sorted by x
	std::vector<std::pair<float, uint32> > byX(nb);
	for (uint j = 0; j < nb; ++j)
		byX[j] = std::make_pair(b.Vertices[j].Pos.x, j);
	std::sort(byX.begin(), byX.end(), lessByX);
	for (uint i = 0; i < na; ++i)
	{
		const float x = a.Vertices[i].Pos.x;
		// wider than any tolerance of a coordinate: 2e-6, 32 ulp of x, one step of the packed positions
		const float window = std::max(std::max(4e-6f, fabsf(x) * 8e-6f), tolerance.PositionStep * 2.f);
		std::vector<std::pair<float, uint32> >::const_iterator it = std::lower_bound(byX.begin(), byX.end(), std::make_pair(x - window, (uint32)0), lessByX);
		sint32 best = -1;
		float bestDistance = 0.f;
		for (; it != byX.end() && it->first <= x + window; ++it)
		{
			const uint32 j = it->second;
			if (paired[j] || differingKinds(a.Vertices[i], b.Vertices[j], tolerance))
				continue;
			const float distance = (a.Vertices[i].Pos - b.Vertices[j].Pos).norm() + largestOf(a.Vertices[i].Normal, b.Vertices[j].Normal)
			    + largestOf(a.Vertices[i].Uv, b.Vertices[j].Uv);
			if (best < 0 || distance < bestDistance)
			{
				best = (sint32)j;
				bestDistance = distance;
			}
		}
		if (best >= 0)
		{
			pairOfA[i] = best;
			paired[best] = true;
		}
	}

	// The others: a vertex of B that differs in one kind of value only (the nearest in it, normals first), else one at
	// the same place that differs in several
	std::vector<uint32> restB;
	for (uint j = 0; j < nb; ++j)
		if (!paired[j])
			restB.push_back(j);
	static const uint order[NumKinds] = { KindNormal, KindPosition, KindUv, KindColour, KindWeights, KindMorph, KindOther };
	for (uint i = 0; i < na; ++i)
	{
		if (pairOfA[i] >= 0)
			continue;
		sint32 best = -1;
		uint bestRank = NumKinds;
		float bestDifference = 0.f;
		sint32 samePlace = -1;
		for (size_t r = 0; r < restB.size(); ++r)
		{
			const uint32 j = restB[r];
			if (paired[j])
				continue;
			const uint kinds = differingKinds(a.Vertices[i], b.Vertices[j], tolerance);
			uint rank = NumKinds;
			for (uint o = 0; o < NumKinds; ++o)
				if (kinds == (1u << order[o]))
					rank = o;
			if (rank < NumKinds)
			{
				const float difference = kindDifference(a.Vertices[i], b.Vertices[j], order[rank]);
				if (best < 0 || rank < bestRank || (rank == bestRank && difference < bestDifference))
				{
					best = (sint32)j;
					bestRank = rank;
					bestDifference = difference;
				}
			}
			else if (samePlace < 0 && !(kinds & (1 << KindPosition)))
			{
				samePlace = (sint32)j;
			}
		}
		if (best >= 0)
		{
			pairOfA[i] = best;
			paired[best] = true;
			++c.Kind[order[bestRank]];
			c.Largest[order[bestRank]] = std::max(c.Largest[order[bestRank]], bestDifference);
		}
		else if (samePlace >= 0)
		{
			pairOfA[i] = samePlace;
			paired[samePlace] = true;
			++c.Several;
		}
		else
		{
			++c.UnpairedA;
		}
	}
	for (uint j = 0; j < nb; ++j)
		if (!paired[j])
			++c.UnpairedB;

	// The triangles between the paired vertices, per material
	std::map<CTriangleKey, std::vector<uint32> > materialsOfB;
	for (size_t t = 0; t < b.Triangles.size(); ++t)
	{
		const CFinestTriangle &triangle = b.Triangles[t];
		materialsOfB[triangleKey(triangle.Vertex[0], triangle.Vertex[1], triangle.Vertex[2])].push_back(triangle.Material);
	}
	std::vector<const CFinestTriangle *> leftA;
	for (size_t t = 0; t < a.Triangles.size(); ++t)
	{
		const CFinestTriangle &triangle = a.Triangles[t];
		const sint32 v0 = pairOfA[triangle.Vertex[0]], v1 = pairOfA[triangle.Vertex[1]], v2 = pairOfA[triangle.Vertex[2]];
		std::map<CTriangleKey, std::vector<uint32> >::iterator it = v0 < 0 || v1 < 0 || v2 < 0 ? materialsOfB.end() : materialsOfB.find(triangleKey(v0, v1, v2));
		if (it == materialsOfB.end() || it->second.empty())
		{
			leftA.push_back(&triangle);
			continue;
		}
		std::vector<uint32>::iterator material = std::find(it->second.begin(), it->second.end(), triangle.Material);
		if (material == it->second.end())
		{
			material = it->second.begin();
			++c.Materials;
		}
		it->second.erase(material);
	}
	std::vector<CFinestTriangle> leftB;
	for (std::map<CTriangleKey, std::vector<uint32> >::const_iterator it = materialsOfB.begin(); it != materialsOfB.end(); ++it)
		for (size_t m = 0; m < it->second.size(); ++m)
		{
			CFinestTriangle triangle;
			triangle.Material = it->second[m];
			for (uint k = 0; k < 3; ++k)
				triangle.Vertex[k] = it->first.V[k];
			leftB.push_back(triangle);
		}

	// The triangles left are the same when their corners are at the same places in the same turn, each corner of A equal
	// to the corner of B but in what the vertex of A differs from its pair in already: vertices equal within the
	// tolerances, or at one place differing in the same values, may have paired the other way round. The same material
	// first, then another.
	std::vector<uint> allowed(na);
	for (uint i = 0; i < na; ++i)
		allowed[i] = pairOfA[i] >= 0 ? differingKinds(a.Vertices[i], b.Vertices[pairOfA[i]], tolerance) : ~0u;
	std::vector<bool> usedB(leftB.size(), false);
	for (uint pass = 0; pass < 2; ++pass)
	{
		for (size_t i = 0; i < leftA.size(); ++i)
		{
			if (!leftA[i])
				continue;
			const CFinestTriangle &ta = *leftA[i];
			for (size_t j = 0; j < leftB.size(); ++j)
			{
				const CFinestTriangle &tb = leftB[j];
				if (usedB[j] || (pass == 0 && ta.Material != tb.Material))
					continue;
				bool same = false;
				for (uint turn = 0; turn < 3 && !same; ++turn)
				{
					same = true;
					for (uint k = 0; k < 3 && same; ++k)
					{
						const uint32 va = ta.Vertex[k], vb = tb.Vertex[(turn + k) % 3];
						same = positionEqual(a.Vertices[va].Pos, b.Vertices[vb].Pos, tolerance)
						    && !(differingKinds(a.Vertices[va], b.Vertices[vb], tolerance) & ~allowed[va]);
					}
				}
				if (same)
				{
					usedB[j] = true;
					leftA[i] = nullptr;
					if (pass)
						++c.Materials;
					break;
				}
			}
		}
	}
	for (size_t i = 0; i < leftA.size(); ++i)
		if (leftA[i])
			++c.TrianglesOnlyA;
	for (size_t j = 0; j < leftB.size(); ++j)
		if (!usedB[j])
			++c.TrianglesOnlyB;
}

/// The bytes of every value of a vertex, for the vertices equal in all of them
std::string vertexKey(const CFinestVertex &v)
{
	std::string key((const char *)&v.Pos, sizeof(v.Pos));
	const uint32 sizes[5] = { (uint32)v.Normal.size(), (uint32)v.Uv.size(), (uint32)v.Colour.size(), (uint32)v.Morph.size(), (uint32)v.Other.size() };
	key.append((const char *)sizes, sizeof(sizes));
	if (!v.Normal.empty())
		key.append((const char *)&v.Normal[0], v.Normal.size() * sizeof(float));
	if (!v.Uv.empty())
		key.append((const char *)&v.Uv[0], v.Uv.size() * sizeof(float));
	if (!v.Colour.empty())
		key.append((const char *)&v.Colour[0], v.Colour.size());
	if (!v.Morph.empty())
		key.append((const char *)&v.Morph[0], v.Morph.size() * sizeof(float));
	if (!v.Other.empty())
		key.append((const char *)&v.Other[0], v.Other.size());
	for (size_t w = 0; w < v.Weights.size(); ++w)
	{
		key += v.Weights[w].first;
		key.append(1, '\0');
		key.append((const char *)&v.Weights[w].second, sizeof(float));
	}
	return key;
}

/// The vertices of a level equal in every value made one, the triangles over them: a buffer split on values left out
/// gives its vertices once
void mergeEqualVertices(CFinestLevel &level)
{
	std::map<std::string, uint32> indexOfKey;
	std::vector<uint32> remap(level.Vertices.size());
	std::vector<CFinestVertex> merged;
	for (size_t v = 0; v < level.Vertices.size(); ++v)
	{
		const std::pair<std::map<std::string, uint32>::iterator, bool> it = indexOfKey.insert(std::make_pair(vertexKey(level.Vertices[v]), (uint32)merged.size()));
		if (it.second)
			merged.push_back(level.Vertices[v]);
		remap[v] = it.first->second;
	}
	level.Vertices.swap(merged);
	for (size_t t = 0; t < level.Triangles.size(); ++t)
		for (uint k = 0; k < 3; ++k)
			level.Triangles[t].Vertex[k] = remap[level.Triangles[t].Vertex[k]];
}

/// Whether two levels have the same vertices and the same triangles of the same materials, every value bit for bit
bool finestExactlyEqual(const CFinestLevel &a, const CFinestLevel &b)
{
	if (a.Vertices.size() != b.Vertices.size() || a.Triangles.size() != b.Triangles.size() || a.OutOfBuffer || b.OutOfBuffer)
		return false;
	std::vector<std::string> keysA(a.Vertices.size()), keysB(b.Vertices.size());
	for (size_t v = 0; v < a.Vertices.size(); ++v)
		keysA[v] = vertexKey(a.Vertices[v]);
	for (size_t v = 0; v < b.Vertices.size(); ++v)
		keysB[v] = vertexKey(b.Vertices[v]);
	std::vector<std::string> trianglesA, trianglesB;
	for (uint pass = 0; pass < 2; ++pass)
	{
		const CFinestLevel &level = pass ? b : a;
		const std::vector<std::string> &keys = pass ? keysB : keysA;
		std::vector<std::string> &out = pass ? trianglesB : trianglesA;
		for (size_t t = 0; t < level.Triangles.size(); ++t)
		{
			const CFinestTriangle &triangle = level.Triangles[t];
			// the corners turned so that the least key comes first, the winding kept
			uint first = 0;
			for (uint k = 1; k < 3; ++k)
				if (keys[triangle.Vertex[k]] < keys[triangle.Vertex[first]])
					first = k;
			std::string text((const char *)&triangle.Material, sizeof(triangle.Material));
			for (uint k = 0; k < 3; ++k)
			{
				const std::string &key = keys[triangle.Vertex[(first + k) % 3]];
				const uint32 size = (uint32)key.size();
				text.append((const char *)&size, sizeof(size));
				text += key;
			}
			out.push_back(text);
		}
	}
	std::sort(keysA.begin(), keysA.end());
	std::sort(keysB.begin(), keysB.end());
	std::sort(trianglesA.begin(), trianglesA.end());
	std::sort(trianglesB.begin(), trianglesB.end());
	return keysA == keysB && trianglesA == trianglesB;
}

/// A plain mesh geometry as an MRM view of one level: its buffer, and the passes of all its matrix blocks
void meshGeomView(const NL3D::CMeshGeom &geom, CMrmView &view)
{
	view.Packed = false;
	view.PositionStep = 0.f;
	view.Skinned = geom.isSkinned();
	view.VB = geom.getVertexBuffer();
	view.Bones = geom.getBonesName();
	view.Lods.resize(1);
	for (uint block = 0; block < geom.getNbMatrixBlock(); ++block)
	{
		for (uint p = 0; p < geom.getNbRdrPass(block); ++p)
		{
			view.Lods[0].Passes.push_back(CMrmView::CPass());
			view.Lods[0].Passes.back().Material = geom.getRdrPassMaterial(block, p);
			readIndices(geom.getRdrPassPrimitiveBlock(block, p), view.Lods[0].Passes.back());
		}
	}
	view.BBox = geom.getBoundingBox();
	view.Morpher = geom.getMeshMorpher();
	view.VertexProgram = geom.getMeshVertexProgram();
	view.ShadowSkin = nullptr;
}

/// The shadow skin of an MRM as a set: its vertices by their positions and the names of their bones, its triangles over
/// them (a triangle of a vertex that is not there counts as a corner outside the buffer)
void shadowSkinLevel(const NL3D::CShadowSkin &skin, const std::vector<std::string> &bones, CFinestLevel &level)
{
	level.OutOfBuffer = 0;
	level.Vertices.resize(skin.Vertices.size());
	for (size_t v = 0; v < skin.Vertices.size(); ++v)
	{
		const NL3D::CShadowVertex &vertex = skin.Vertices[v];
		level.Vertices[v].Pos = vertex.Vertex;
		level.Vertices[v].Weights.push_back(
		    std::make_pair(vertex.MatrixId < bones.size() ? bones[vertex.MatrixId] : NLMISC::toString("#%u", vertex.MatrixId), 1.f));
	}
	for (size_t t = 0; t + 2 < skin.Triangles.size(); t += 3)
	{
		CFinestTriangle triangle;
		triangle.Material = 0;
		bool inside = true;
		for (uint k = 0; k < 3; ++k)
		{
			triangle.Vertex[k] = skin.Triangles[t + k];
			inside = inside && triangle.Vertex[k] < skin.Vertices.size();
		}
		if (inside)
			level.Triangles.push_back(triangle);
		else
			++level.OutOfBuffer;
	}
}

/// The fields of a vertex program as it is saved (its class and its parameters, as parsed); empty for none
std::string vertexProgramBytes(NL3D::IMeshVertexProgram *program)
{
	if (!program)
		return std::string();
	NLMISC::CMemStream stream;
	NL3D::IMeshVertexProgram *saved = program;
	stream.serialPolyPtr(saved);
	return std::string((const char *)stream.buffer(), stream.length());
}

/// The bytes of a serialisable object as it is saved (its fields as parsed)
template <class T>
std::string savedBytes(const T &object)
{
	NLMISC::CMemStream stream;
	const_cast<T &>(object).serial(stream);
	return std::string((const char *)stream.buffer(), stream.length());
}

/// The names of the flags of a slot of a multi-LOD mesh
std::string slotFlagsText(uint8 flags)
{
	typedef NL3D::CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot TSlot;
	std::string text;
	static const struct
	{
		uint8 Flag;
		const char *Name;
	} names[] = {
		{ TSlot::BlendIn, "blend in" },
		{ TSlot::BlendOut, "blend out" },
		{ TSlot::CoarseMesh, "coarse mesh" },
		{ TSlot::IsOpaque, "opaque" },
		{ TSlot::IsTransparent, "transparent" },
	};
	uint8 known = 0;
	for (uint i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
	{
		known |= names[i].Flag;
		if (flags & names[i].Flag)
			text += (text.empty() ? "" : ", ") + std::string(names[i].Name);
	}
	if (flags & ~known)
		text += (text.empty() ? "" : ", ") + NLMISC::toString("0x%x", (uint)(flags & ~known));
	return text.empty() ? std::string("none") : text;
}

/// The comparison of two loaded shapes: the verdict, raised by each field that differs, and the lines that say how
class CComparer
{
public:
	CComparer(TMask mask, uint versionA, uint versionB)
	    : m_Mask(mask)
	    , m_VersionA(versionA)
	    , m_VersionB(versionB)
	    , m_Verdict(VerdictEqual)
	    , m_OtherVerdict(VerdictEqual)
	    , m_MrmVerdict(VerdictEqual)
	    , m_MrmBufferDiffers(false)
	    , m_MrmWeightsDiffer(false)
	    , m_InMrmGeometry(false)
	    , m_MrmDiffers(false)
	    , m_NormalsOnly(true)
	{
	}

	void compareShapes(NL3D::IShape *sa, NL3D::IShape *sb);

	/// The verdict, the lines and the MRM class
	void result(CComparison &comparison) const;

private:
	void compareFields(NL3D::IShape *sa, NL3D::IShape *sb);
	void line(const char *format, ...);
	/// Raises the verdict for a field that differs: the strict verdict, and the verdict of the MRM geometry being
	/// compared, or the verdict of the fields that do not follow from the collapse
	void raiseVerdict(uint v);
	/// Raises the strict verdict only, for a field derived from the meshes (the polygon counts of a multi-LOD level)
	void raiseStrict(uint v);
	/// A field that does not follow from the collapse differs, which a line of the strict comparison said
	void otherDiffers() { m_OtherVerdict = VerdictDiffers; }
	bool uvMask() const { return m_Mask != MaskNone; }
	bool lightmapMask() const { return m_Mask == MaskLightmap; }
	/** Whether both files hold a field of the class of the shape that its stream holds from that version on. Else a
	 *	field that differs is said with the versions, as a field that the file of the older version does not hold (it
	 *	reads as the default of the class there), and is no difference of the pair; false then.
	 */
	bool bothHold(uint since, bool differs, const char *what, const std::string &values);

	void compareVB(const NL3D::CVertexBuffer &va, const NL3D::CVertexBuffer &vb);
	void compareMeshBase(NL3D::CMeshBase *ma, NL3D::CMeshBase *mb);
	void compareMeshBaseFields(NL3D::CMeshBase *ma, NL3D::CMeshBase *mb);
	void compareTexture(const char *label, NL3D::ITexture *ta, NL3D::ITexture *tb);
	void compareWaterShape(NL3D::CWaterShape *wa, NL3D::CWaterShape *wb);
	void compareFlareShape(NL3D::CFlareShape *fa, NL3D::CFlareShape *fb);
	/// A float field equal, or within float noise; a switch or count equal; a colour equal
	void floatField(const char *what, float a, float b);
	void exactField(const char *what, int a, int b);
	void colourField(const char *what, NLMISC::CRGBA a, NLMISC::CRGBA b);
	void compareRemanence(NL3D::CSegRemanenceShape *ra, NL3D::CSegRemanenceShape *rb);
	void compareMeshGeom(const NL3D::CMeshGeom &ga, const NL3D::CMeshGeom &gb);
	void compareMeshGeomFields(const NL3D::CMeshGeom &ga, const NL3D::CMeshGeom &gb);
	void compareBoundingBox(const NLMISC::CAABBoxExt &a, const NLMISC::CAABBoxExt &b, float step);
	void compareBones(const std::vector<std::string> &a, const std::vector<std::string> &b);
	void compareBlendShapes(const NL3D::CMeshMorpher *a, const NL3D::CMeshMorpher *b, bool content);
	void compareVertexProgram(NL3D::IMeshVertexProgram *a, NL3D::IMeshVertexProgram *b);
	void compareShadowSkin(const CMrmView &a, const CMrmView &b);
	void compareMrm(const CMrmView &a, const CMrmView &b);
	void compareMrmStrict(const CMrmView &a, const CMrmView &b);
	void compareMrmFields(const CMrmView &a, const CMrmView &b);
	void compareMrmFinest(const CMrmView &a, const CMrmView &b);
	void compareLightmapGeometry(const CMrmView &a, const CMrmView &b);
	void compareMultiLod(NL3D::CMeshMultiLod *ma, NL3D::CMeshMultiLod *mb);
	uint compareLevel(NL3D::CMeshMultiLod *ma, NL3D::CMeshMultiLod *mb, uint level);

	TMask m_Mask;
	/// The stream versions of the class of the shapes, as their files hold them (~0u when not known)
	uint m_VersionA, m_VersionB;
	TVerdict m_Verdict;
	/// The verdict of the fields that do not follow from the collapse of an MRM
	TVerdict m_OtherVerdict;
	/// The verdict of the MRM geometry being compared, and whether its buffer, and its skin weights vertex by vertex,
	/// differ strictly
	TVerdict m_MrmVerdict;
	bool m_MrmBufferDiffers;
	bool m_MrmWeightsDiffer;
	bool m_InMrmGeometry;
	/// An MRM geometry of the pair differs
	bool m_MrmDiffers;
	/// The words of each MRM geometry whose finest level differs, and whether all differ in normals only
	std::vector<std::string> m_FinestDiffers;
	bool m_NormalsOnly;
	/// What differs by the collapse in each MRM geometry whose finest level is equal
	std::vector<std::string> m_Collapse;
	/// What of the MRM geometry being compared follows the collapse and is not compared, for its collapse words
	std::vector<std::string> m_NotCompared;
	/// The level of a multi-LOD shape being compared ("level 1: "), empty for a shape of its own
	std::string m_Level;
	std::string m_Text;
	/// Put before each line: the lines of the mesh of a level of a multi-LOD shape are indented under it
	std::string m_Indent;
};

void CComparer::line(const char *format, ...)
{
	char buffer[1024];
	va_list args;
	va_start(args, format);
	vsnprintf(buffer, sizeof(buffer), format, args);
	va_end(args);
	buffer[sizeof(buffer) - 1] = 0;
	m_Text += m_Indent;
	m_Text += buffer;
	m_Text += "\n";
}

void CComparer::raiseVerdict(uint v)
{
	raiseStrict(v);
	TVerdict &part = m_InMrmGeometry ? m_MrmVerdict : m_OtherVerdict;
	if (v > (uint)part)
		part = (TVerdict)v;
}

void CComparer::raiseStrict(uint v)
{
	if (v > (uint)m_Verdict)
		m_Verdict = (TVerdict)v;
}

void CComparer::compareVB(const NL3D::CVertexBuffer &va, const NL3D::CVertexBuffer &vb)
{
	line("  VB: %u vs %u verts, format 0x%x vs 0x%x, size %u vs %u",
	    va.getNumVertices(), vb.getNumVertices(),
	    va.getVertexFormat(), vb.getVertexFormat(),
	    va.getVertexSize(), vb.getVertexSize());
	if (uvMask())
	{
		// The lightmapper adds a second UV set (VB format bit 3) and re-deduplicates verts
		// against the lightmap UV; positions/normals are still the same source data, but the
		// vert order + count follow the lightmap-UV dedup we can't reproduce headlessly.
		// Verify only: both have positions and the same of the base flags (position + normal; a
		// coarse mesh level has no normal in either), vertex counts differ but reference has AT
		// LEAST as many (dedup adds boundaries).
		uint32 baseFlags = NL3D::CVertexBuffer::PositionFlag | NL3D::CVertexBuffer::NormalFlag;
		if (!(va.getVertexFormat() & NL3D::CVertexBuffer::PositionFlag)
		    || (va.getVertexFormat() & baseFlags) != (vb.getVertexFormat() & baseFlags))
		{
			line("  VB base flags 0x%x vs 0x%x under the mask", va.getVertexFormat() & baseFlags, vb.getVertexFormat() & baseFlags);
			raiseVerdict(2);
		}
		// Under the lightmap mask the values of the vertices are compared as a set without the lightmap UVs
		// (compareLightmapGeometry), and the formats agree but for the lightmap UVs
		else if (lightmapMask()
		    && (va.getVertexFormat() & ~NL3D::CVertexBuffer::TexCoord1Flag) != (vb.getVertexFormat() & ~NL3D::CVertexBuffer::TexCoord1Flag))
		{
			line("  VB format 0x%x vs 0x%x besides the lightmap UVs", va.getVertexFormat() & ~NL3D::CVertexBuffer::TexCoord1Flag,
			    vb.getVertexFormat() & ~NL3D::CVertexBuffer::TexCoord1Flag);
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
	va.lock(ra);
	vb.lock(rb);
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
			line("  VB value %u: %u comps differ (first vert %u), maxUlp %u, maxAbs %g",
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
				std::string text = NLMISC::toString("    BIGDIFF v%u pos(", v);
				for (uint c = 0; c < 3; ++c)
				{
					float fp;
					memcpy(&fp, pa + v * stride + c * 4, 4);
					text += NLMISC::toString("%s%.6g", c ? " " : "", fp);
				}
				text += ") val:";
				for (uint c = 0; c < nComp; ++c)
				{
					float fa, fb;
					memcpy(&fa, pa + v * stride + off + c * 4, 4);
					memcpy(&fb, pb + v * stride + off + c * 4, 4);
					text += NLMISC::toString(" %.6g/%.6g", fa, fb);
				}
				line("%s", text.c_str());
			}
		}
		else if (nDiff && isFloat && getenv("PMB_COMPARE_DUMP"))
		{
			for (uint v = 0; v < std::min(va.getNumVertices(), 8u); ++v)
			{
				std::string text = NLMISC::toString("    v%u:", v);
				for (uint c = 0; c < nComp; ++c)
				{
					float fa, fb;
					memcpy(&fa, pa + v * stride + off + c * 4, 4);
					memcpy(&fb, pb + v * stride + off + c * 4, 4);
					text += NLMISC::toString(" %.9g/%.9g", fa, fb);
				}
				line("%s", text.c_str());
			}
		}
	}
}

void CComparer::compareMeshBase(NL3D::CMeshBase *ma, NL3D::CMeshBase *mb)
{
	{
		NLMISC::CVector va = ma->getDefaultPos()->getDefaultValue();
		NLMISC::CVector vb = mb->getDefaultPos()->getDefaultValue();
		if (va != vb)
		{
			line("  DefaultPos: (%.9g %.9g %.9g) vs (%.9g %.9g %.9g)", va.x, va.y, va.z, vb.x, vb.y, vb.z);
			raiseVerdict(vectorNoise(va, vb) ? 1 : 2);
		}
	}
	NLMISC::CQuat qa = ma->getDefaultRotQuat()->getDefaultValue();
	NLMISC::CQuat qb = mb->getDefaultRotQuat()->getDefaultValue();
	if (qa.x != qb.x || qa.y != qb.y || qa.z != qb.z || qa.w != qb.w)
	{
		line("  DefaultRotQuat: (%.9g %.9g %.9g %.9g) vs (%.9g %.9g %.9g %.9g) ulp(%u %u %u %u)",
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
		line("  DefaultScale: (%.9g %.9g %.9g) vs (%.9g %.9g %.9g) ulp(%u %u %u)",
		    sa.x, sa.y, sa.z, sb.x, sb.y, sb.z,
		    floatUlp(sa.x, sb.x), floatUlp(sa.y, sb.y), floatUlp(sa.z, sb.z));
		raiseVerdict(vectorNoise(sa, sb) ? 1 : 2);
	}
	if (ma->getNbMaterial() != mb->getNbMaterial())
	{
		line("  materials: %u vs %u", ma->getNbMaterial(), mb->getNbMaterial());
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
				line("  material %u lightmap-masked: shader/blend/zwrite/2sided/atest differ", i);
				raiseVerdict(2);
			}
			// Slot-0 texture presence match (path may still differ if base UVs changed under
			// dedup — but the presence + class is what the base material carries).
			NL3D::ITexture *ta = const_cast<NL3D::CMaterial &>(m_a).getTexture(0);
			NL3D::ITexture *tb = const_cast<NL3D::CMaterial &>(m_b).getTexture(0);
			if ((ta != nullptr) != (tb != nullptr))
			{
				line("  material %u lightmap-masked: slot-0 texture presence differs", i);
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
			line("  material %u differs (serialized %u vs %u bytes, first diff 0x%x)",
			    i, sa.length(), sb.length(), off);
			raiseVerdict(2);
			if (getenv("PMB_COMPARE_DUMP"))
			{
				for (uint side = 0; side < 2; ++side)
				{
					const NL3D::CMaterial &m = side ? mb->getMaterial(i) : ma->getMaterial(i);
					line("    %c: shader %d flags(dbl %d blend %d atest %d zwrite %d light %d) srcb %d dstb %d",
					    side ? 'B' : 'A', (int)m.getShader(), m.getDoubleSided(), m.getBlend(),
					    m.getAlphaTest(), m.getZWrite(), m.isLighted(),
					    (int)m.getSrcBlend(), (int)m.getDstBlend());
					NLMISC::CRGBA d = m.isLighted() ? m.getDiffuse() : m.getColor();
					NLMISC::CRGBA e = m.getEmissive(), am = m.getAmbient(), sp = m.getSpecular();
					line("       col(%d %d %d %d) emis(%d %d %d) amb(%d %d %d) spec(%d %d %d) shin %g op %d",
					    d.R, d.G, d.B, d.A, e.R, e.G, e.B, am.R, am.G, am.B, sp.R, sp.G, sp.B,
					    m.getShininess(), m.getOpacity());
					for (uint t = 0; t < NL3D::IDRV_MAT_MAXTEXTURES; ++t)
					{
						NL3D::ITexture *tex = m.getTexture((uint8)t);
						if (!tex) continue;
						NL3D::CTextureFile *tf = dynamic_cast<NL3D::CTextureFile *>(tex);
						line("       tex%u %s '%s' wrap(%d %d)", t, tex->getClassName().c_str(),
						    tf ? tf->getFileName().c_str() : "?", (int)tex->getWrapS(), (int)tex->getWrapT());
					}
				}
			}
		}
	}
}

// The fields of the mesh base that compareMeshBase does not compare, by their kind: the pivot and the Euler rotation as
// the other transform defaults, the dist max within float noise, the switches (automatic animation, lightable, local
// attenuation of the lighting, the camera collision) equal, the blend shape factors by their names (their defaults
// within float noise), the animated materials and the texture of the character LOD as they are saved, and the light
// infos of the lightmapped stages equal but under a mask (the lightmapper of the reference made them)
void CComparer::compareMeshBaseFields(NL3D::CMeshBase *ma, NL3D::CMeshBase *mb)
{
	const char *vectorNames[2] = { "DefaultPivot", "DefaultRotEuler" };
	NL3D::CTrackDefaultVector *vectorsA[2] = { ma->getDefaultPivot(), ma->getDefaultRotEuler() };
	NL3D::CTrackDefaultVector *vectorsB[2] = { mb->getDefaultPivot(), mb->getDefaultRotEuler() };
	for (uint i = 0; i < 2; ++i)
	{
		const NLMISC::CVector va = vectorsA[i]->getDefaultValue(), vb = vectorsB[i]->getDefaultValue();
		if (va != vb)
		{
			line("  %s: (%.9g %.9g %.9g) vs (%.9g %.9g %.9g)", vectorNames[i], va.x, va.y, va.z, vb.x, vb.y, vb.z);
			raiseVerdict(vectorNoise(va, vb) ? 1 : 2);
		}
	}
	if (ma->getDistMax() != mb->getDistMax())
	{
		line("  dist max: %g vs %g", ma->getDistMax(), mb->getDistMax());
		raiseVerdict(floatNoise(ma->getDistMax(), mb->getDistMax()) ? 1 : 2);
	}
	if (ma->getAutoAnim() != mb->getAutoAnim())
	{
		line("  automatic animation: %s vs %s", ma->getAutoAnim() ? "yes" : "no", mb->getAutoAnim() ? "yes" : "no");
		raiseVerdict(2);
	}
	if (ma->isLightable() != mb->isLightable())
	{
		line("  lightable: %s vs %s", ma->isLightable() ? "yes" : "no", mb->isLightable() ? "yes" : "no");
		raiseVerdict(2);
	}
	if (ma->useLightingLocalAttenuation() != mb->useLightingLocalAttenuation())
	{
		line("  local attenuation of the lighting: %s vs %s", ma->useLightingLocalAttenuation() ? "yes" : "no",
		    mb->useLightingLocalAttenuation() ? "yes" : "no");
		raiseVerdict(2);
	}
	if (ma->getCollisionMeshGeneration() != mb->getCollisionMeshGeneration())
	{
		line("  camera collision: %d vs %d", (int)ma->getCollisionMeshGeneration(), (int)mb->getCollisionMeshGeneration());
		raiseVerdict(2);
	}

	// The blend shape factors
	const std::vector<NL3D::CMorphBase> &morphA = ma->getAnimatedMorph(), &morphB = mb->getAnimatedMorph();
	if (morphA.size() != morphB.size())
	{
		line("  blend shape factors: %u vs %u", (uint)morphA.size(), (uint)morphB.size());
		raiseVerdict(2);
	}
	else
	{
		for (size_t i = 0; i < morphA.size(); ++i)
		{
			const float fa = morphA[i].DefaultFactor.getDefaultValue();
			const float fb = morphB[i].DefaultFactor.getDefaultValue();
			if (morphA[i].Name != morphB[i].Name)
			{
				line("  blend shape factor %u: '%s' vs '%s'", (uint)i, morphA[i].Name.c_str(), morphB[i].Name.c_str());
				raiseVerdict(2);
			}
			else if (fa != fb)
			{
				line("  blend shape factor '%s': default %g vs %g", morphA[i].Name.c_str(), fa, fb);
				raiseVerdict(floatNoise(fa, fb) ? 1 : 2);
			}
		}
	}

	// The animated materials, by the material they animate
	const uint materials = std::min(ma->getNbMaterial(), mb->getNbMaterial());
	for (uint i = 0; i < materials; ++i)
	{
		NL3D::CMaterialBase *animatedA = ma->getAnimatedMaterial(i), *animatedB = mb->getAnimatedMaterial(i);
		if (!animatedA && !animatedB)
			continue;
		if (!animatedA || !animatedB)
		{
			line("  material %u: animated %s vs %s", i, animatedA ? "yes" : "no", animatedB ? "yes" : "no");
			raiseVerdict(2);
		}
		else if (animatedA->Name != animatedB->Name)
		{
			line("  material %u: animated as '%s' vs '%s'", i, animatedA->Name.c_str(), animatedB->Name.c_str());
			raiseVerdict(2);
		}
		else if (savedBytes(*animatedA) != savedBytes(*animatedB))
		{
			line("  material %u: the default tracks of its animation '%s' differ", i, animatedA->Name.c_str());
			raiseVerdict(2);
		}
	}

	// The texture of the character LOD
	const NL3D::CLodCharacterTexture *lodA = ma->getLodCharacterTexture(), *lodB = mb->getLodCharacterTexture();
	if ((lodA != nullptr) != (lodB != nullptr) || (lodA && savedBytes(*lodA) != savedBytes(*lodB)))
	{
		line("  texture of the character LOD: %s vs %s%s", lodA ? "yes" : "no", lodB ? "yes" : "no", lodA && lodB ? ", its fields differ" : "");
		raiseVerdict(2);
	}

	// The light infos
	if (!uvMask())
	{
		const NL3D::CMeshBase::TLightMapInfo &infosA = ma->getLightInfos(), &infosB = mb->getLightInfos();
		bool same = infosA.size() == infosB.size();
		for (size_t i = 0; i < infosA.size() && same; ++i)
			same = savedBytes(infosA[i]) == savedBytes(infosB[i]);
		if (!same)
		{
			line("  light infos of the lightmapped stages: %u vs %u light groups%s", (uint)infosA.size(), (uint)infosB.size(),
			    infosA.size() == infosB.size() ? ", their fields differ" : "");
			raiseVerdict(2);
		}
	}
}

// Compare two textures by class name + file path. Handles CTextureFile, CTextureMultiFile,
// CTextureBlend (recursive on its two blend inputs). NULL vs NULL = match; NULL vs !NULL = raise.
// Takes non-const refs because ITexture::getClassName is non-const (IClassable convention).
void CComparer::compareTexture(const char *label, NL3D::ITexture *ta, NL3D::ITexture *tb)
{
	if (!ta && !tb) return;
	if (!ta || !tb)
	{
		line("  %s: %s vs %s", label, ta ? ta->getClassName().c_str() : "NULL",
		    tb ? tb->getClassName().c_str() : "NULL");
		raiseVerdict(2);
		return;
	}
	if (ta->getClassName() != tb->getClassName())
	{
		line("  %s: class %s vs %s", label, ta->getClassName().c_str(), tb->getClassName().c_str());
		raiseVerdict(2);
		return;
	}
	NL3D::CTextureFile *fa = dynamic_cast<NL3D::CTextureFile *>(ta);
	NL3D::CTextureFile *fb = dynamic_cast<NL3D::CTextureFile *>(tb);
	if (fa && fb)
	{
		if (NLMISC::toLowerAscii(fa->getFileName()) != NLMISC::toLowerAscii(fb->getFileName()))
		{
			line("  %s: file '%s' vs '%s'", label, fa->getFileName().c_str(), fb->getFileName().c_str());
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
			line("  %s: multi-file slot count %u vs %u", label,
			    mfa->getNumFileName(), mfb->getNumFileName());
			raiseVerdict(2);
			return;
		}
		for (uint i = 0; i < mfa->getNumFileName(); ++i)
			if (NLMISC::toLowerAscii(mfa->getFileName(i)) != NLMISC::toLowerAscii(mfb->getFileName(i)))
			{
				line("  %s: multi-file slot %u '%s' vs '%s'", label, i,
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
	line("  %s: unhandled texture class %s", label, ta->getClassName().c_str());
	raiseVerdict(2);
}

// CWaterShape field walk. CWaterShape does NOT derive from CMeshBase (it's plain IShape) but it
// carries the same default transform triple through separate CTrackDefault* members. Reason for
// the walk: byte-compare of otherwise-correct water shapes fails on the DefaultRotQuat MSB-of-
// x/y/z triple that decompMatrix computes as (-x,-y,-z,-w) on our tree vs (+x,+y,+z,-w) on the
// reference build (double-cover boundary; §10z). Everything else — bump/displace params, textures
// (incl. day/night CTextureBlend), pool ID, splash flag — was already byte-exact in §10z round 2.
void CComparer::compareWaterShape(NL3D::CWaterShape *wa, NL3D::CWaterShape *wb)
{
	// Default transform (same triple as CMeshBase; double-cover aware quat, float-noise triple)
	{
		NLMISC::CVector va = wa->getDefaultPos()->getDefaultValue();
		NLMISC::CVector vb = wb->getDefaultPos()->getDefaultValue();
		if (va != vb)
		{
			line("  DefaultPos: (%.9g %.9g %.9g) vs (%.9g %.9g %.9g)", va.x, va.y, va.z, vb.x, vb.y, vb.z);
			raiseVerdict(vectorNoise(va, vb) ? 1 : 2);
		}
	}
	{
		NLMISC::CQuat qa = wa->getDefaultRotQuat()->getDefaultValue();
		NLMISC::CQuat qb = wb->getDefaultRotQuat()->getDefaultValue();
		if (qa.x != qb.x || qa.y != qb.y || qa.z != qb.z || qa.w != qb.w)
		{
			line("  DefaultRotQuat: (%.9g %.9g %.9g %.9g) vs (%.9g %.9g %.9g %.9g)",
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
			line("  DefaultScale: (%.9g %.9g %.9g) vs (%.9g %.9g %.9g)", sa.x, sa.y, sa.z, sb.x, sb.y, sb.z);
			raiseVerdict(vectorNoise(sa, sb) ? 1 : 2);
		}
	}
	// WaterPoolID, WaveHeightFactor, splash flag, use-scene-env-map
	if (wa->getWaterPoolID() != wb->getWaterPoolID())
	{
		line("  WaterPoolID: %u vs %u", wa->getWaterPoolID(), wb->getWaterPoolID());
		raiseVerdict(2);
	}
	if (wa->getWaveHeightFactor() != wb->getWaveHeightFactor())
	{
		line("  WaveHeightFactor: %g vs %g", wa->getWaveHeightFactor(), wb->getWaveHeightFactor());
		raiseVerdict(floatNoise(wa->getWaveHeightFactor(), wb->getWaveHeightFactor()) ? 1 : 2);
	}
	if (wa->isSplashEnabled() != wb->isSplashEnabled())
	{
		line("  Splash: %d vs %d", (int)wa->isSplashEnabled(), (int)wb->isSplashEnabled());
		raiseVerdict(2);
	}
	for (uint i = 0; i < 2; ++i)
	{
		if (wa->getUseSceneWaterEnvMap(i) != wb->getUseSceneWaterEnvMap(i))
		{
			line("  UsesSceneWaterEnvMap[%u]: %d vs %d", i, (int)wa->getUseSceneWaterEnvMap(i),
			    (int)wb->getUseSceneWaterEnvMap(i));
			raiseVerdict(2);
		}
		NLMISC::CVector2f hsa = wa->getHeightMapScale(i);
		NLMISC::CVector2f hsb = wb->getHeightMapScale(i);
		if (hsa.x != hsb.x || hsa.y != hsb.y)
		{
			line("  HeightMapScale[%u]: (%g %g) vs (%g %g)", i, hsa.x, hsa.y, hsb.x, hsb.y);
			raiseVerdict((floatNoise(hsa.x, hsb.x) && floatNoise(hsa.y, hsb.y)) ? 1 : 2);
		}
		NLMISC::CVector2f hspa = wa->getHeightMapSpeed(i);
		NLMISC::CVector2f hspb = wb->getHeightMapSpeed(i);
		if (hspa.x != hspb.x || hspa.y != hspb.y)
		{
			line("  HeightMapSpeed[%u]: (%g %g) vs (%g %g)", i, hspa.x, hspa.y, hspb.x, hspb.y);
			raiseVerdict((floatNoise(hspa.x, hspb.x) && floatNoise(hspa.y, hspb.y)) ? 1 : 2);
		}
	}
	// Polygon: same vertex count, position float-noise tolerated (world-vertex xform noise, same
	// POS_EPS family as §10g).
	const NLMISC::CPolygon2D &pa = wa->getShape();
	const NLMISC::CPolygon2D &pb = wb->getShape();
	if (pa.Vertices.size() != pb.Vertices.size())
	{
		line("  Poly vertices: %u vs %u", (uint)pa.Vertices.size(), (uint)pb.Vertices.size());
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
			line("  Poly: %u verts differ (first %u), maxAbs %g", nDiff, firstDiff, maxAbs);
	}
	// Textures
	compareTexture("EnvMap[0]", wa->getEnvMap(0), wb->getEnvMap(0));
	compareTexture("EnvMap[1]", wa->getEnvMap(1), wb->getEnvMap(1));
	compareTexture("HeightMap[0]", wa->getHeightMap(0), wb->getHeightMap(0));
	compareTexture("HeightMap[1]", wa->getHeightMap(1), wb->getHeightMap(1));
	compareTexture("ColorMap", wa->getColorMap(), wb->getColorMap());

	// The other fields: the matrix of the colour map, the transition ratio and the dist max within float noise, the
	// lightmap switch equal; and those of the later versions of the class (5: the realtime reflection, 6: the Fresnel
	// terms of its reflectivity, 7: the reflectivity of the environment maps) where both files hold them
	{
		NLMISC::CVector2f a[3], b[3];
		wa->getColorMapMat(a[0], a[1], a[2]);
		wb->getColorMapMat(b[0], b[1], b[2]);
		for (uint i = 0; i < 3; ++i)
		{
			if (a[i].x != b[i].x || a[i].y != b[i].y)
			{
				line("  ColorMapMat[%u]: (%g %g) vs (%g %g)", i, a[i].x, a[i].y, b[i].x, b[i].y);
				raiseVerdict(floatNoise(a[i].x, b[i].x) && floatNoise(a[i].y, b[i].y) ? 1 : 2);
			}
		}
	}
	if (wa->getTransitionRatio() != wb->getTransitionRatio())
	{
		line("  TransitionRatio: %g vs %g", wa->getTransitionRatio(), wb->getTransitionRatio());
		raiseVerdict(floatNoise(wa->getTransitionRatio(), wb->getTransitionRatio()) ? 1 : 2);
	}
	if (wa->getDistMax() != wb->getDistMax())
	{
		line("  dist max: %g vs %g", wa->getDistMax(), wb->getDistMax());
		raiseVerdict(floatNoise(wa->getDistMax(), wb->getDistMax()) ? 1 : 2);
	}
	if (wa->isLightMappingEnabled() != wb->isLightMappingEnabled())
	{
		line("  lightmap: %d vs %d", (int)wa->isLightMappingEnabled(), (int)wb->isLightMappingEnabled());
		raiseVerdict(2);
	}
	{
		const bool differs = wa->isRealtimeReflectionEnabled() != wb->isRealtimeReflectionEnabled();
		if (bothHold(5, differs, "realtime reflection", NLMISC::toString("%d vs %d", (int)wa->isRealtimeReflectionEnabled(), (int)wb->isRealtimeReflectionEnabled())) && differs)
		{
			line("  realtime reflection: %d vs %d", (int)wa->isRealtimeReflectionEnabled(), (int)wb->isRealtimeReflectionEnabled());
			raiseVerdict(2);
		}
	}
	{
		const float ba = wa->getReflectivityFresnelBias(), sa = wa->getReflectivityFresnelScale(), pa2 = wa->getReflectivityFresnelPower();
		const float bb = wb->getReflectivityFresnelBias(), sb = wb->getReflectivityFresnelScale(), pb2 = wb->getReflectivityFresnelPower();
		const bool differs = ba != bb || sa != sb || pa2 != pb2;
		const std::string values = NLMISC::toString("bias %g, scale %g, power %g vs bias %g, scale %g, power %g", ba, sa, pa2, bb, sb, pb2);
		if (bothHold(6, differs, "reflectivity Fresnel terms", values) && differs)
		{
			line("  reflectivity Fresnel terms: %s", values.c_str());
			raiseVerdict(floatNoise(ba, bb) && floatNoise(sa, sb) && floatNoise(pa2, pb2) ? 1 : 2);
		}
	}
	{
		const bool differs = wa->isEnvMapCalcReflectivityEnabled() != wb->isEnvMapCalcReflectivityEnabled();
		if (bothHold(7, differs, "reflectivity of the environment maps",
		        NLMISC::toString("%d vs %d", (int)wa->isEnvMapCalcReflectivityEnabled(), (int)wb->isEnvMapCalcReflectivityEnabled()))
		    && differs)
		{
			line("  reflectivity of the environment maps: %d vs %d", (int)wa->isEnvMapCalcReflectivityEnabled(), (int)wb->isEnvMapCalcReflectivityEnabled());
			raiseVerdict(2);
		}
	}
}

// The fields of a flare as CFlareShape::serial saves them: the colours and the switches equal, the floats within float
// noise, the textures as compareTexture compares them, the name of the occlusion test mesh equal; a field the stream
// holds only under a switch (the attenuation range, the view distances, the dazzle) when both hold it, and those of the
// later versions of the class (2: the dist max, 4: the occlusion test mesh and the disappearance, 5: the size of the
// first flare) where both files hold them
void CComparer::floatField(const char *what, float a, float b)
{
	if (a == b) return;
	line("  %s: %.9g vs %.9g", what, a, b);
	raiseVerdict(floatNoise(a, b) ? 1 : 2);
}

void CComparer::exactField(const char *what, int a, int b)
{
	if (a == b) return;
	line("  %s: %d vs %d", what, a, b);
	raiseVerdict(2);
}

void CComparer::colourField(const char *what, NLMISC::CRGBA a, NLMISC::CRGBA b)
{
	if (a == b) return;
	line("  %s: (%u %u %u %u) vs (%u %u %u %u)", what, (uint)a.R, (uint)a.G, (uint)a.B, (uint)a.A, (uint)b.R, (uint)b.G, (uint)b.B, (uint)b.A);
	raiseVerdict(2);
}

void CComparer::compareFlareShape(NL3D::CFlareShape *fa, NL3D::CFlareShape *fb)
{
	colourField("flare colour", fa->getColor(), fb->getColor());
	floatField("persistence", fa->getPersistence(), fb->getPersistence());
	floatField("flare spacing", fa->getFlareSpacing(), fb->getFlareSpacing());
	exactField("attenuable", fa->getAttenuable(), fb->getAttenuable());
	if (fa->getAttenuable() && fb->getAttenuable())
		floatField("attenuation range", fa->getAttenuationRange(), fb->getAttenuationRange());
	{
		const bool differs = fa->getFirstFlareKeepSize() != fb->getFirstFlareKeepSize();
		if (bothHold(5, differs, "first flare keeps its size", NLMISC::toString("%d vs %d", (int)fa->getFirstFlareKeepSize(), (int)fb->getFirstFlareKeepSize())))
			exactField("first flare keeps its size", fa->getFirstFlareKeepSize(), fb->getFirstFlareKeepSize());
	}
	for (uint k = 0; k < NL3D::MaxFlareNum; ++k)
	{
		const std::string texture = NLMISC::toString("flare %u texture", k);
		compareTexture(texture.c_str(), fa->getTexture(k), fb->getTexture(k));
		floatField(NLMISC::toString("flare %u size", k).c_str(), fa->getSize(k), fb->getSize(k));
		floatField(NLMISC::toString("flare %u position", k).c_str(), fa->getRelativePos(k), fb->getRelativePos(k));
	}
	exactField("at infinite distance", fa->getFlareAtInfiniteDist(), fb->getFlareAtInfiniteDist());
	if (!fa->getFlareAtInfiniteDist() && !fb->getFlareAtInfiniteDist())
	{
		floatField("max view distance", fa->getMaxViewDist(), fb->getMaxViewDist());
		floatField("max view distance ratio", fa->getMaxViewDistRatio(), fb->getMaxViewDistRatio());
	}
	exactField("dazzle", fa->hasDazzle(), fb->hasDazzle());
	if (fa->hasDazzle() && fb->hasDazzle())
	{
		colourField("dazzle colour", fa->getDazzleColor(), fb->getDazzleColor());
		floatField("dazzle attenuation range", fa->getDazzleAttenuationRange(), fb->getDazzleAttenuationRange());
	}
	{
		const bool differs = fa->getDistMax() != fb->getDistMax();
		if (bothHold(2, differs, "dist max", NLMISC::toString("%g vs %g", fa->getDistMax(), fb->getDistMax())))
			floatField("dist max", fa->getDistMax(), fb->getDistMax());
	}
	{
		const bool differs = NLMISC::toLowerAscii(fa->getOcclusionTestMeshName()) != NLMISC::toLowerAscii(fb->getOcclusionTestMeshName())
		    || fa->getScaleWhenDisappear() != fb->getScaleWhenDisappear() || fa->getSizeDisappear() != fb->getSizeDisappear()
		    || fa->getAngleDisappear() != fb->getAngleDisappear()
		    || fa->getOcclusionTestMeshInheritScaleRot() != fb->getOcclusionTestMeshInheritScaleRot() || fa->getLookAtMode() != fb->getLookAtMode();
		const std::string values = NLMISC::toString("mesh '%s', scale %d, size %g, angle %g, inherits %d, look-at %d vs mesh '%s', scale %d, size %g, angle %g, inherits %d, look-at %d",
		    fa->getOcclusionTestMeshName().c_str(), (int)fa->getScaleWhenDisappear(), fa->getSizeDisappear(), fa->getAngleDisappear(),
		    (int)fa->getOcclusionTestMeshInheritScaleRot(), (int)fa->getLookAtMode(), fb->getOcclusionTestMeshName().c_str(),
		    (int)fb->getScaleWhenDisappear(), fb->getSizeDisappear(), fb->getAngleDisappear(), (int)fb->getOcclusionTestMeshInheritScaleRot(),
		    (int)fb->getLookAtMode());
		if (bothHold(4, differs, "occlusion test mesh and disappearance", values))
		{
			if (NLMISC::toLowerAscii(fa->getOcclusionTestMeshName()) != NLMISC::toLowerAscii(fb->getOcclusionTestMeshName()))
			{
				line("  occlusion test mesh: '%s' vs '%s'", fa->getOcclusionTestMeshName().c_str(), fb->getOcclusionTestMeshName().c_str());
				raiseVerdict(2);
			}
			exactField("scale when disappearing", fa->getScaleWhenDisappear(), fb->getScaleWhenDisappear());
			floatField("size when disappeared", fa->getSizeDisappear(), fb->getSizeDisappear());
			floatField("angle when disappeared", fa->getAngleDisappear(), fb->getAngleDisappear());
			exactField("occlusion test mesh inherits scale and rotation", fa->getOcclusionTestMeshInheritScaleRot(), fb->getOcclusionTestMeshInheritScaleRot());
			exactField("look-at mode", fa->getLookAtMode(), fb->getLookAtMode());
		}
	}
}

bool CComparer::bothHold(uint since, bool differs, const char *what, const std::string &values)
{
	if (m_VersionA >= since && m_VersionB >= since)
		return true;
	if (differs)
		line("  newer field: %s: %s (a field of version %u and later of the class; the files are of versions %u and %u, the older one "
		     "does not hold it and reads the default of the class: not compared)",
		    what, values.c_str(), since, m_VersionA, m_VersionB);
	return false;
}

// The fields of a remanence: each equal, or within float noise where its kind has noise (the default transform, the
// slice time, the rollup ratio, the corners, the bounding box); its material and its animated material as they are saved
void CComparer::compareRemanence(NL3D::CSegRemanenceShape *ra, NL3D::CSegRemanenceShape *rb)
{
	// Default transform
	{
		const NLMISC::CVector pa = ra->getDefaultPos()->getDefaultValue();
		const NLMISC::CVector pb = rb->getDefaultPos()->getDefaultValue();
		if (pa != pb)
		{
			line("  DefaultPos: (%.9g %.9g %.9g) vs (%.9g %.9g %.9g)", pa.x, pa.y, pa.z, pb.x, pb.y, pb.z);
			raiseVerdict(vectorNoise(pa, pb) ? 1 : 2);
		}
		const NLMISC::CQuat qa = ra->getDefaultRotQuat()->getDefaultValue();
		const NLMISC::CQuat qb = rb->getDefaultRotQuat()->getDefaultValue();
		if (qa.x != qb.x || qa.y != qb.y || qa.z != qb.z || qa.w != qb.w)
		{
			// double-cover aware
			const bool qSame = (floatNoise(qa.x, qb.x) && floatNoise(qa.y, qb.y) && floatNoise(qa.z, qb.z) && floatNoise(qa.w, qb.w))
			    || (floatNoise(qa.x, -qb.x) && floatNoise(qa.y, -qb.y) && floatNoise(qa.z, -qb.z) && floatNoise(qa.w, -qb.w));
			line("  DefaultRotQuat: (%.9g %.9g %.9g %.9g) vs (%.9g %.9g %.9g %.9g)", qa.x, qa.y, qa.z, qa.w, qb.x, qb.y, qb.z, qb.w);
			raiseVerdict(qSame ? 1 : 2);
		}
		const NLMISC::CVector sa = ra->getDefaultScale()->getDefaultValue();
		const NLMISC::CVector sb = rb->getDefaultScale()->getDefaultValue();
		if (sa != sb)
		{
			line("  DefaultScale: (%.9g %.9g %.9g) vs (%.9g %.9g %.9g)", sa.x, sa.y, sa.z, sb.x, sb.y, sb.z);
			raiseVerdict(vectorNoise(sa, sb) ? 1 : 2);
		}
	}
	if (ra->getNumSlices() != rb->getNumSlices())
	{
		line("  NumSlices %u vs %u", ra->getNumSlices(), rb->getNumSlices());
		raiseVerdict(2);
	}
	if (ra->getSliceTime() != rb->getSliceTime())
	{
		line("  SliceTime: %.9g vs %.9g", ra->getSliceTime(), rb->getSliceTime());
		raiseVerdict(floatNoise(ra->getSliceTime(), rb->getSliceTime()) ? 1 : 2);
	}
	if (ra->getRollupRatio() != rb->getRollupRatio())
	{
		line("  RollupRatio: %.9g vs %.9g", ra->getRollupRatio(), rb->getRollupRatio());
		raiseVerdict(floatNoise(ra->getRollupRatio(), rb->getRollupRatio()) ? 1 : 2);
	}
	if (ra->getTextureShifting() != rb->getTextureShifting())
	{
		line("  TextureShifting differs");
		raiseVerdict(2);
	}
	if (ra->getNumCorners() != rb->getNumCorners())
	{
		line("  NumCorners %u vs %u", ra->getNumCorners(), rb->getNumCorners());
		raiseVerdict(2);
	}
	else
	{
		for (uint i = 0; i < ra->getNumCorners(); ++i)
		{
			const NLMISC::CVector ca = ra->getCorner(i), cb = rb->getCorner(i);
			if (ca != cb)
			{
				line("  Corner[%u] (%.9g,%.9g,%.9g) vs (%.9g,%.9g,%.9g)", i, ca.x, ca.y, ca.z, cb.x, cb.y, cb.z);
				raiseVerdict(vectorNoise(ca, cb) ? 1 : 2);
			}
		}
	}
	{
		NLMISC::CAABBox ba, bb;
		ra->getAABBox(ba);
		rb->getAABBox(bb);
		const NLMISC::CVector minA = ba.getMin(), maxA = ba.getMax(), minB = bb.getMin(), maxB = bb.getMax();
		if (minA != minB || maxA != maxB)
		{
			line("  bounding box: (%.9g %.9g %.9g) to (%.9g %.9g %.9g) vs (%.9g %.9g %.9g) to (%.9g %.9g %.9g)", minA.x, minA.y, minA.z, maxA.x, maxA.y,
			    maxA.z, minB.x, minB.y, minB.z, maxB.x, maxB.y, maxB.z);
			raiseVerdict(vectorNoise(minA, minB) && vectorNoise(maxA, maxB) ? 1 : 2);
		}
	}
	if (savedBytes(ra->getMaterial()) != savedBytes(rb->getMaterial()))
	{
		line("  material differs (shader %d vs %d)", (int)ra->getMaterial().getShader(), (int)rb->getMaterial().getShader());
		raiseVerdict(2);
	}
	NL3D::CMaterialBase *animatedA = ra->getAnimatedMaterial(), *animatedB = rb->getAnimatedMaterial();
	if ((animatedA != nullptr) != (animatedB != nullptr) || (animatedA && (animatedA->Name != animatedB->Name || savedBytes(*animatedA) != savedBytes(*animatedB))))
	{
		line("  animated material: %s vs %s", animatedA ? animatedA->Name.c_str() : "none", animatedB ? animatedB->Name.c_str() : "none");
		raiseVerdict(2);
	}
}

// The geometry of a plain mesh (a CMesh, or a level of a multi-LOD mesh): the VB, then the passes of each matrix block,
// their materials and their indices, then its other fields (compareMeshGeomFields)
void CComparer::compareMeshGeom(const NL3D::CMeshGeom &ga, const NL3D::CMeshGeom &gb)
{
	compareVB(ga.getVertexBuffer(), gb.getVertexBuffer());
	line("  matrix blocks: %u vs %u", ga.getNbMatrixBlock(), gb.getNbMatrixBlock());
	if (ga.getNbMatrixBlock() != gb.getNbMatrixBlock())
		raiseVerdict(2);
	for (uint mbk = 0; mbk < ga.getNbMatrixBlock() && ga.getNbMatrixBlock() == gb.getNbMatrixBlock(); ++mbk)
	{
		if (ga.getNbRdrPass(mbk) != gb.getNbRdrPass(mbk))
		{
			line("  rdrpass count %u vs %u", ga.getNbRdrPass(mbk), gb.getNbRdrPass(mbk));
			raiseVerdict(2);
			continue;
		}
		for (uint rp = 0; rp < ga.getNbRdrPass(mbk); ++rp)
		{
			if (ga.getRdrPassMaterial(mbk, rp) != gb.getRdrPassMaterial(mbk, rp))
			{
				line("  rdrpass %u material %u vs %u", rp, ga.getRdrPassMaterial(mbk, rp), gb.getRdrPassMaterial(mbk, rp));
				raiseVerdict(2);
			}
			const NL3D::CIndexBuffer &ia = ga.getRdrPassPrimitiveBlock(mbk, rp);
			const NL3D::CIndexBuffer &ib = gb.getRdrPassPrimitiveBlock(mbk, rp);
			if (ia.getNumIndexes() != ib.getNumIndexes())
			{
				line("  rdrpass %u indexes %u vs %u", rp, ia.getNumIndexes(), ib.getNumIndexes());
				raiseVerdict(2);
			}
			else if (!uvMask())
			{
				// Under lightmap mask, index CONTENT will legitimately differ because the
				// vert list was re-deduplicated on the lightmap UV: the triangles are
				// compared over the vertices without their lightmap UVs below (compareLightmapGeometry).
				// In normal mode, content must match too.
				NL3D::CIndexBufferRead ira, irb;
				ia.lock(ira);
				ib.lock(irb);
				uint bytesPer = ia.getFormat() == NL3D::CIndexBuffer::Indices16 ? 2 : 4;
				if (ia.getFormat() != ib.getFormat()
				    || memcmp(ira.getPtr(), irb.getPtr(), ia.getNumIndexes() * bytesPer) != 0)
				{
					line("  rdrpass %u index content differs", rp);
					raiseVerdict(2);
				}
			}
		}
	}
	if (lightmapMask())
	{
		CMrmView va, vb;
		meshGeomView(ga, va);
		meshGeomView(gb, vb);
		compareLightmapGeometry(va, vb);
	}
	compareMeshGeomFields(ga, gb);
}

// Under the lightmap mask: the vertices of a geometry (of an MRM, its finest level, the mesh before the collapse) without
// their lightmap UVs, those equal in every other value made one (the buffer is split where the lightmap UVs differ), and
// its triangles over them per material, as sets within the float noise. The lightmap UVs, the split and the order of the
// vertices and of the triangles may differ; positions, normals, the other UVs, colours, weights and the triangles not.
void CComparer::compareLightmapGeometry(const CMrmView &a, const CMrmView &b)
{
	CFinestLevel fa, fb;
	resolveFinest(a, fa, false, NL3D::CVertexBuffer::TexCoord1Flag);
	resolveFinest(b, fb, false, NL3D::CVertexBuffer::TexCoord1Flag);
	mergeEqualVertices(fa);
	mergeEqualVertices(fb);
	if (finestExactlyEqual(fa, fb))
		return;
	CFinestTolerance tolerance;
	tolerance.Packed = a.Packed;
	tolerance.PositionStep = std::max(a.PositionStep, b.PositionStep);
	CFinestComparison c;
	compareFinest(fa, fb, tolerance, c);
	if (c.equal())
	{
		line("  without the lightmap UVs: equal as sets within float noise (%u vertices, %u triangles)", c.VerticesA, c.TrianglesA);
		raiseVerdict(1);
		return;
	}
	line("  without the lightmap UVs: %s", c.classText().c_str());
	for (uint k = 0; k < NumKinds; ++k)
		if (c.Kind[k])
			line("  without the lightmap UVs: %u vertices differ in their %s only (largest difference %g)", c.Kind[k], s_KindName[k], c.Largest[k]);
	raiseVerdict(2);
}

// The fields of a plain mesh besides its buffer and its passes: its bounding box, whether it is skinned, its bones and
// the bones each matrix block uses (by their names; under a mask, which changes how the faces group, the set of the
// bones), its vertex program and its blend shapes
void CComparer::compareMeshGeomFields(const NL3D::CMeshGeom &ga, const NL3D::CMeshGeom &gb)
{
	compareBoundingBox(ga.getBoundingBox(), gb.getBoundingBox(), 0.f);
	if (ga.isSkinned() != gb.isSkinned())
	{
		line("  skinned: %s vs %s", ga.isSkinned() ? "yes" : "no", gb.isSkinned() ? "yes" : "no");
		raiseVerdict(2);
	}
	compareBones(ga.getBonesName(), gb.getBonesName());
	if (!uvMask() && ga.getNbMatrixBlock() == gb.getNbMatrixBlock())
	{
		for (uint block = 0; block < ga.getNbMatrixBlock(); ++block)
		{
			std::string bonesA, bonesB;
			for (uint m = 0; m < ga.getNbMatrixInBlock(block); ++m)
			{
				const uint32 id = ga.getMatrixBlockMatrixId(block, m);
				bonesA += (m ? ", " : "") + (id < ga.getBonesName().size() ? ga.getBonesName()[id] : NLMISC::toString("#%u", id));
			}
			for (uint m = 0; m < gb.getNbMatrixInBlock(block); ++m)
			{
				const uint32 id = gb.getMatrixBlockMatrixId(block, m);
				bonesB += (m ? ", " : "") + (id < gb.getBonesName().size() ? gb.getBonesName()[id] : NLMISC::toString("#%u", id));
			}
			if (bonesA != bonesB)
			{
				line("  matrix block %u: bones %s vs %s", block, bonesA.c_str(), bonesB.c_str());
				raiseVerdict(2);
			}
		}
	}
	compareVertexProgram(ga.getMeshVertexProgram(), gb.getMeshVertexProgram());
	compareBlendShapes(ga.getMeshMorpher(), gb.getMeshMorpher(), true);
}

// The bounding box of a mesh, of the positions of its build: within float noise, or one step of the packed positions of
// a skinned MRM (positions that pack to the same values may be that far apart); not under the mask of the mapping, where
// the positions of the buffer are not compared either (its mapping moved them by more than the noise). Under the lightmap
// mask the positions are compared as a set, and the box with them.
void CComparer::compareBoundingBox(const NLMISC::CAABBoxExt &a, const NLMISC::CAABBoxExt &b, float step)
{
	if (uvMask() && !lightmapMask())
		return;
	const NLMISC::CVector minA = a.getMin(), maxA = a.getMax(), minB = b.getMin(), maxB = b.getMax();
	if (minA != minB || maxA != maxB)
	{
		line("  bounding box: (%.9g %.9g %.9g) to (%.9g %.9g %.9g) vs (%.9g %.9g %.9g) to (%.9g %.9g %.9g)", minA.x, minA.y, minA.z,
		    maxA.x, maxA.y, maxA.z, minB.x, minB.y, minB.z, maxB.x, maxB.y, maxB.z);
		const bool noise = floatEqual(minA.x, minB.x, 2e-6f, step) && floatEqual(minA.y, minB.y, 2e-6f, step) && floatEqual(minA.z, minB.z, 2e-6f, step)
		    && floatEqual(maxA.x, maxB.x, 2e-6f, step) && floatEqual(maxA.y, maxB.y, 2e-6f, step) && floatEqual(maxA.z, maxB.z, 2e-6f, step);
		raiseVerdict(noise ? 1 : 2);
	}
}

// The bones of a skinned mesh in their order; under a mask, whose vertex order follows other UVs and so the order in
// which the bones are first used, as a set
void CComparer::compareBones(const std::vector<std::string> &a, const std::vector<std::string> &b)
{
	if (a == b)
		return;
	std::vector<std::string> sortA = a, sortB = b;
	std::sort(sortA.begin(), sortA.end());
	std::sort(sortB.begin(), sortB.end());
	if (!uvMask() || sortA != sortB)
	{
		line("  bones: %u vs %u (%s mismatch)", (uint)a.size(), (uint)b.size(), sortA == sortB ? "order" : "set");
		raiseVerdict(2);
	}
}

// The blend shapes: their count and names, and with content (a plain mesh, whose blend shapes follow its buffer vertex by
// vertex) the vertices each moves and by how much (within float noise; normals and the rest within 1e-4). Those of an MRM
// are compared through its finest level.
void CComparer::compareBlendShapes(const NL3D::CMeshMorpher *a, const NL3D::CMeshMorpher *b, bool content)
{
	static const std::vector<NL3D::CBlendShape> none;
	const std::vector<NL3D::CBlendShape> &sa = a ? a->BlendShapes : none, &sb = b ? b->BlendShapes : none;
	if (sa.size() != sb.size())
	{
		line("  blend shapes: %u vs %u", (uint)sa.size(), (uint)sb.size());
		raiseVerdict(2);
		return;
	}
	for (size_t i = 0; i < sa.size(); ++i)
	{
		const NL3D::CBlendShape &x = sa[i], &y = sb[i];
		// (the names of the blend shapes of a mesh are those of its mesh base; the shapes of the geometry are by their index)
		const std::string label = NLMISC::toString("%u", (uint)i) + (x.Name.empty() ? std::string() : " '" + x.Name + "'");
		if (x.Name != y.Name)
		{
			line("  blend shape %u: '%s' vs '%s'", (uint)i, x.Name.c_str(), y.Name.c_str());
			raiseVerdict(2);
			continue;
		}
		const bool layout = (x.deltaPos.empty() == y.deltaPos.empty()) && (x.deltaNorm.empty() == y.deltaNorm.empty())
		    && (x.deltaTgSpace.empty() == y.deltaTgSpace.empty()) && (x.deltaUV.empty() == y.deltaUV.empty())
		    && (x.deltaCol.empty() == y.deltaCol.empty());
		if (!layout)
		{
			line("  blend shape %s: moves other kinds of values", label.c_str());
			raiseVerdict(2);
			continue;
		}
		if (!content)
			continue;
		if (x.VertRefs != y.VertRefs || x.deltaPos.size() != y.deltaPos.size() || x.deltaNorm.size() != y.deltaNorm.size()
		    || x.deltaTgSpace.size() != y.deltaTgSpace.size() || x.deltaUV.size() != y.deltaUV.size() || x.deltaCol.size() != y.deltaCol.size())
		{
			line("  blend shape %s: moves %u vs %u vertices%s", label.c_str(), (uint)x.VertRefs.size(), (uint)y.VertRefs.size(),
			    x.VertRefs.size() == y.VertRefs.size() ? ", other ones" : "");
			raiseVerdict(2);
			continue;
		}
		uint verdict = VerdictEqual;
		for (size_t v = 0; v < x.deltaPos.size(); ++v)
			if (x.deltaPos[v] != y.deltaPos[v])
				verdict = std::max(verdict, (uint)(vectorNoise(x.deltaPos[v], y.deltaPos[v]) ? 1 : 2));
		const std::vector<NLMISC::CVector> *vectorsX[2] = { &x.deltaNorm, &x.deltaTgSpace }, *vectorsY[2] = { &y.deltaNorm, &y.deltaTgSpace };
		for (uint k = 0; k < 2; ++k)
			for (size_t v = 0; v < vectorsX[k]->size(); ++v)
			{
				const NLMISC::CVector &p = (*vectorsX[k])[v], &q = (*vectorsY[k])[v];
				if (p != q)
					verdict = std::max(verdict, (uint)(floatNoiseTol(p.x, q.x, 1e-4f) && floatNoiseTol(p.y, q.y, 1e-4f) && floatNoiseTol(p.z, q.z, 1e-4f) ? 1 : 2));
			}
		for (size_t v = 0; v < x.deltaUV.size(); ++v)
			if (x.deltaUV[v].U != y.deltaUV[v].U || x.deltaUV[v].V != y.deltaUV[v].V)
				verdict = std::max(verdict, (uint)(floatNoise(x.deltaUV[v].U, y.deltaUV[v].U) && floatNoise(x.deltaUV[v].V, y.deltaUV[v].V) ? 1 : 2));
		for (size_t v = 0; v < x.deltaCol.size(); ++v)
		{
			const NLMISC::CRGBAF &p = x.deltaCol[v], &q = y.deltaCol[v];
			if (p.R != q.R || p.G != q.G || p.B != q.B || p.A != q.A)
				verdict = std::max(verdict, (uint)(floatNoiseTol(p.R, q.R, 1e-4f) && floatNoiseTol(p.G, q.G, 1e-4f) && floatNoiseTol(p.B, q.B, 1e-4f) && floatNoiseTol(p.A, q.A, 1e-4f) ? 1 : 2));
		}
		if (verdict != VerdictEqual)
		{
			line("  blend shape %s: its deltas differ%s", label.c_str(), verdict == VerdictFloatNoise ? " within float noise" : "");
			raiseVerdict(verdict);
		}
	}
}

// A vertex program by its class and its parameters as they are saved
void CComparer::compareVertexProgram(NL3D::IMeshVertexProgram *a, NL3D::IMeshVertexProgram *b)
{
	if (!a && !b)
		return;
	const std::string classA = a ? a->getClassName() : std::string("none"), classB = b ? b->getClassName() : std::string("none");
	if (classA != classB)
	{
		line("  vertex program: %s vs %s", classA.c_str(), classB.c_str());
		raiseVerdict(2);
	}
	else if (vertexProgramBytes(a) != vertexProgramBytes(b))
	{
		line("  vertex program %s: its parameters differ", classA.c_str());
		raiseVerdict(2);
	}
}

// The shadow skins of two MRM geometries as sets (a mesh of their own over the bones). One is built from a level of the
// MRM, so for a pair whose MRM geometry differs, by the collapse or the finest level, the comparison does not say that it
// differs on its own: the collapse words name it as not compared.
void CComparer::compareShadowSkin(const CMrmView &a, const CMrmView &b)
{
	const NL3D::CShadowSkin &sa = *a.ShadowSkin, &sb = *b.ShadowSkin;
	if (sa.Vertices.empty() && sb.Vertices.empty() && sa.Triangles.empty() && sb.Triangles.empty())
		return;
	CFinestLevel la, lb;
	shadowSkinLevel(sa, a.Bones, la);
	shadowSkinLevel(sb, b.Bones, lb);
	CFinestTolerance tolerance;
	tolerance.Packed = false;
	tolerance.PositionStep = 0.f;
	CFinestComparison c;
	compareFinest(la, lb, tolerance, c);
	if (c.equal())
	{
		bool same = sa.Triangles == sb.Triangles && sa.Vertices.size() == sb.Vertices.size();
		for (size_t v = 0; v < sa.Vertices.size() && same; ++v)
			same = sa.Vertices[v].Vertex == sb.Vertices[v].Vertex && la.Vertices[v].Weights == lb.Vertices[v].Weights;
		if (!same)
		{
			line("  shadow skin: equal as sets within float noise (%u vertices, %u triangles)", c.VerticesA, c.TrianglesA);
			raiseVerdict(1);
		}
		return;
	}
	if (m_MrmVerdict >= VerdictDiffers)
	{
		line("  shadow skin: %s; it is built from a level of the MRM, whose geometry differs: not compared", c.classText().c_str());
		raiseStrict(2);
		m_NotCompared.push_back("shadow skin");
		return;
	}
	line("  shadow skin: %s", c.classText().c_str());
	raiseVerdict(2);
}

// An MRM geometry: strictly (its buffer, weights, bones and levels as they are), then the fields that do not follow from
// the collapse; when the strict comparison differs, its finest level as a set, which says with those fields whether the
// input differs or the collapse
void CComparer::compareMrm(const CMrmView &a, const CMrmView &b)
{
	m_MrmVerdict = VerdictEqual;
	m_MrmBufferDiffers = false;
	m_MrmWeightsDiffer = false;
	m_NotCompared.clear();
	m_InMrmGeometry = true;
	compareMrmStrict(a, b);
	m_InMrmGeometry = false;
	compareMrmFields(a, b);
	if (lightmapMask())
	{
		// the levels follow the collapse, which the vertices split on other lightmap UVs change: the finest level
		compareLightmapGeometry(a, b);
		return;
	}
	if (m_MrmVerdict < VerdictDiffers || uvMask())
		return;
	m_MrmDiffers = true;
	compareMrmFinest(a, b);
}

// CMeshMRM / CMeshMRMSkinned: compare bones, skin weights, the (dequantized) VB, and the
// per-lod rdrpass structure. MRM construction is deterministic on bit-equal inputs (whole
// skinned files compare byte-identical since the world-space fix), so same-topology output
// within the quantization/float-noise tier is FLOATEQ; topology differences (different
// simplification order from float-noise inputs) stay DIFF.
void CComparer::compareMrmStrict(const CMrmView &a, const CMrmView &b)
{
	// Bones + weights
	if (a.Bones != b.Bones)
	{
		// Under a UV mask the used-bone ORDER legitimately differs: BonesNames is the
		// skeleton list reduced by first-use order over the VB, and the reference's VB
		// order follows its garbage-UV/lightmap-UV dedup. The bone SET is still exact
		// signal — compare sorted (2026-07-10, the 12-file mapext bones class).
		std::vector<std::string> sortA = a.Bones, sortB = b.Bones;
		std::sort(sortA.begin(), sortA.end());
		std::sort(sortB.begin(), sortB.end());
		if (!uvMask() || sortA != sortB)
		{
			line("  bones: %u vs %u (%s mismatch)", (uint)a.Bones.size(), (uint)b.Bones.size(),
			    sortA == sortB ? "order" : "set");
			raiseVerdict(2);
		}
	}
	if (a.SkinWeights.size() != b.SkinWeights.size())
	{
		line("  skin weights: %u vs %u verts", (uint)a.SkinWeights.size(), (uint)b.SkinWeights.size());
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
		for (uint v = 0; v < a.SkinWeights.size(); ++v)
		{
			const NL3D::CMesh::CSkinWeight &A = a.SkinWeights[v], &B = b.SkinWeights[v];
			for (uint k = 0; k < NL3D_MESH_SKINNING_MAX_MATRIX; ++k)
			{
				if (A.MatrixId[k] != B.MatrixId[k]
				    && (A.Weights[k] != 0.f || B.Weights[k] != 0.f))
				{
					++nDiff;
					break;
				}
				// CMeshMRMSkinned stores weights quantized uint8/255; tolerate one
				// quantum plus float noise for the CMeshMRM float path.
				if (fabsf(A.Weights[k] - B.Weights[k]) > (a.Packed ? 1.5f / 255.f : 2e-4f))
				{
					++nDiff;
					break;
				}
			}
		}
		if (nDiff)
		{
			line("  skin weights: %u verts differ", nDiff);
			raiseVerdict(2);
			m_MrmWeightsDiffer = true;
		}
	}
	// VB (dequantized for the skinned class; positions there snap to int16 quanta, so
	// matching inputs give bit-equal dequantized floats).
	const TVerdict beforeBuffer = m_MrmVerdict;
	m_MrmVerdict = VerdictEqual;
	compareVB(a.VB, b.VB);
	m_MrmBufferDiffers = m_MrmVerdict >= VerdictDiffers;
	m_MrmVerdict = std::max(m_MrmVerdict, beforeBuffer);
	// Lods / rdrpass structure
	if (a.Lods.size() != b.Lods.size())
	{
		line("  lods: %u vs %u", (uint)a.Lods.size(), (uint)b.Lods.size());
		raiseVerdict(2);
		return;
	}
	for (uint l = 0; l < a.Lods.size(); ++l)
	{
		// The geomorphs of the level (which wedges each slot is drawn between), but under a mask, where they follow the
		// vertex set as the indices do
		const std::vector<NL3D::CMRMWedgeGeom> &ga = a.Lods[l].Geomorphs, &gb = b.Lods[l].Geomorphs;
		bool geomorphs = ga.size() == gb.size();
		for (size_t g = 0; g < ga.size() && geomorphs; ++g)
			geomorphs = ga[g].Start == gb[g].Start && ga[g].End == gb[g].End;
		if (!geomorphs && !uvMask())
		{
			line("  lod %u geomorphs: %u vs %u%s", l, (uint)ga.size(), (uint)gb.size(), ga.size() == gb.size() ? ", other wedges" : "");
			raiseVerdict(2);
		}
		const std::vector<CMrmView::CPass> &pa = a.Lods[l].Passes;
		const std::vector<CMrmView::CPass> &pb = b.Lods[l].Passes;
		if (pa.size() != pb.size())
		{
			line("  lod %u rdrpass %u vs %u", l, (uint)pa.size(), (uint)pb.size());
			raiseVerdict(2);
			continue;
		}
		for (uint rp = 0; rp < pa.size(); ++rp)
		{
			if (pa[rp].Material != pb[rp].Material)
			{
				line("  lod %u rdrpass %u material %u vs %u", l, rp, pa[rp].Material, pb[rp].Material);
				raiseVerdict(2);
			}
			if (pa[rp].Indices.size() != pb[rp].Indices.size())
			{
				line("  lod %u rdrpass %u indexes %u vs %u", l, rp,
				    (uint)pa[rp].Indices.size(), (uint)pb[rp].Indices.size());
				// Per-lod MRM index counts shift with the vertex set under a UV
				// mask (simplification order differs); total face counts are
				// checked via the plain-CMesh path only.
				if (!uvMask()) raiseVerdict(2);
			}
			else if (!uvMask() && (pa[rp].Indices16 != pb[rp].Indices16 || pa[rp].Indices != pb[rp].Indices))
			{
				line("  lod %u rdrpass %u index content differs", l, rp);
				raiseVerdict(2);
			}
		}
	}
}

// The fields of an MRM geometry that do not follow from the collapse, for every pair: its count of levels, its set of
// bones, its vertex format, whether it is skinned, its bounding box (of the mesh before the collapse), its level detail
// but the faces of the coarsest level (not under a mask, where the faces follow other UVs), its blend shapes by their
// names and, for a pair of the same buffer, their deltas, its vertex program and its shadow skin
void CComparer::compareMrmFields(const CMrmView &a, const CMrmView &b)
{
	// (the strict comparison gave the lines of these three)
	std::vector<std::string> sortA = a.Bones, sortB = b.Bones;
	std::sort(sortA.begin(), sortA.end());
	std::sort(sortB.begin(), sortB.end());
	if (a.Lods.size() != b.Lods.size() || sortA != sortB || a.VB.getVertexFormat() != b.VB.getVertexFormat())
		otherDiffers();
	if (a.Skinned != b.Skinned)
	{
		line("  skinned: %s vs %s", a.Skinned ? "yes" : "no", b.Skinned ? "yes" : "no");
		raiseVerdict(2);
	}
	compareBoundingBox(a.BBox, b.BBox, std::max(a.PositionStep, b.PositionStep));
	const NL3D::CMRMLevelDetail &la = a.LevelDetail, &lb = b.LevelDetail;
	// (under the lightmap mask too: the finest level is the mesh before the collapse, whatever its lightmap UVs)
	if ((!uvMask() || lightmapMask()) && la.MaxFaceUsed != lb.MaxFaceUsed)
	{
		line("  level detail: %u vs %u faces at the finest level", la.MaxFaceUsed, lb.MaxFaceUsed);
		raiseVerdict(2);
	}
	if ((!uvMask() || lightmapMask())
	    && (la.DistanceFinest != lb.DistanceFinest || la.DistanceMiddle != lb.DistanceMiddle || la.DistanceCoarsest != lb.DistanceCoarsest
	        || la.OODistanceDelta != lb.OODistanceDelta || la.DistancePow != lb.DistancePow))
	{
		line("  level detail: distances %g %g %g (%g, power %g) vs %g %g %g (%g, power %g)", la.DistanceFinest,
		    la.DistanceMiddle, la.DistanceCoarsest, la.OODistanceDelta, la.DistancePow, lb.DistanceFinest, lb.DistanceMiddle,
		    lb.DistanceCoarsest, lb.OODistanceDelta, lb.DistancePow);
		const bool noise = floatNoise(la.DistanceFinest, lb.DistanceFinest) && floatNoise(la.DistanceMiddle, lb.DistanceMiddle)
		    && floatNoise(la.DistanceCoarsest, lb.DistanceCoarsest) && floatNoise(la.OODistanceDelta, lb.OODistanceDelta)
		    && floatNoise(la.DistancePow, lb.DistancePow);
		raiseVerdict(noise ? 1 : 2);
	}
	// (with the same buffer, the blend shapes are compared vertex by vertex as those of a plain mesh)
	compareBlendShapes(a.Morpher, b.Morpher, m_MrmVerdict < VerdictDiffers && !uvMask());
	compareVertexProgram(a.VertexProgram, b.VertexProgram);
	compareShadowSkin(a, b);
}

// The finest level of two MRM geometries as sets: its lines, and the words of its class (what differs, or what differs
// by the collapse when it is equal)
void CComparer::compareMrmFinest(const CMrmView &a, const CMrmView &b)
{
	// The blend shapes follow the buffer: their deltas are values of the vertices of the finest level, when the two have
	// the same blend shapes moving the same kinds of values (else their fields differ, which compareMrmFields said)
	static const std::vector<NL3D::CBlendShape> none;
	const std::vector<NL3D::CBlendShape> &shapesA = a.Morpher ? a.Morpher->BlendShapes : none, &shapesB = b.Morpher ? b.Morpher->BlendShapes : none;
	bool morph = shapesA.size() == shapesB.size();
	for (size_t i = 0; i < shapesA.size() && morph; ++i)
		morph = shapesA[i].Name == shapesB[i].Name && shapesA[i].deltaPos.empty() == shapesB[i].deltaPos.empty()
		    && shapesA[i].deltaNorm.empty() == shapesB[i].deltaNorm.empty() && shapesA[i].deltaTgSpace.empty() == shapesB[i].deltaTgSpace.empty()
		    && shapesA[i].deltaUV.empty() == shapesB[i].deltaUV.empty() && shapesA[i].deltaCol.empty() == shapesB[i].deltaCol.empty();
	// (the deltas of the wedges only the coarser levels draw follow the collapse: not compared)
	if (morph && !shapesA.empty())
		m_NotCompared.push_back("the blend shapes of the coarser levels");
	CFinestLevel fa, fb;
	resolveFinest(a, fa, morph);
	resolveFinest(b, fb, morph);
	CFinestTolerance tolerance;
	tolerance.Packed = a.Packed;
	tolerance.PositionStep = std::max(a.PositionStep, b.PositionStep);
	CFinestComparison c;
	compareFinest(fa, fb, tolerance, c);
	line("  finest level: %u vs %u vertices, %u vs %u triangles", c.VerticesA, c.VerticesB, c.TrianglesA, c.TrianglesB);
	for (uint k = 0; k < NumKinds; ++k)
		if (c.Kind[k])
			line("  finest level: %u vertices differ in their %s only (largest difference %g)", c.Kind[k], s_KindName[k], c.Largest[k]);
	if (c.Several)
		line("  finest level: %u vertices differ in several values", c.Several);
	if (c.UnpairedA || c.UnpairedB)
		line("  finest level: %u vertices of A and %u of B have no vertex at their place in the other", c.UnpairedA, c.UnpairedB);
	if (c.TrianglesOnlyA || c.TrianglesOnlyB)
		line("  finest level: %u triangles of A are not in B, %u of B are not in A", c.TrianglesOnlyA, c.TrianglesOnlyB);
	if (c.Materials)
		line("  finest level: %u triangles have another material", c.Materials);
	if (c.OutOfBuffer)
		line("  finest level: %u corners have a vertex outside the buffer", c.OutOfBuffer);
	if (!c.equal())
	{
		m_FinestDiffers.push_back(m_Level + c.classText());
		m_NormalsOnly = m_NormalsOnly && c.normalsOnly();
		return;
	}

	// What differs by the collapse
	std::vector<std::string> collapse;
	if (a.VB.getNumVertices() != b.VB.getNumVertices())
		collapse.push_back(NLMISC::toString("buffer %u vs %u vertices", a.VB.getNumVertices(), b.VB.getNumVertices()));
	else if (m_MrmBufferDiffers)
		collapse.push_back("order of the buffer");
	else if (m_MrmWeightsDiffer)
		collapse.push_back("weights of the buffer");
	bool geomorphs = a.Lods.size() != b.Lods.size();
	for (uint l = 0; l < a.Lods.size() && l < b.Lods.size() && !geomorphs; ++l)
	{
		const std::vector<NL3D::CMRMWedgeGeom> &ga = a.Lods[l].Geomorphs, &gb = b.Lods[l].Geomorphs;
		geomorphs = ga.size() != gb.size();
		for (size_t g = 0; g < ga.size() && !geomorphs; ++g)
			geomorphs = ga[g].Start != gb[g].Start || ga[g].End != gb[g].End;
	}
	if (geomorphs)
		collapse.push_back("geomorphs");
	if (a.Bones != b.Bones)
		collapse.push_back("bones in another order");
	std::string facesA, facesB;
	for (uint l = 0; l + 1 < a.Lods.size(); ++l)
	{
		uint faces = 0;
		for (uint p = 0; p < a.Lods[l].Passes.size(); ++p)
			faces += (uint)a.Lods[l].Passes[p].Indices.size() / 3;
		facesA += NLMISC::toString("%s%u", facesA.empty() ? "" : " ", faces);
	}
	for (uint l = 0; l + 1 < b.Lods.size(); ++l)
	{
		uint faces = 0;
		for (uint p = 0; p < b.Lods[l].Passes.size(); ++p)
			faces += (uint)b.Lods[l].Passes[p].Indices.size() / 3;
		facesB += NLMISC::toString("%s%u", facesB.empty() ? "" : " ", faces);
	}
	if (facesA != facesB)
	{
		line("  coarser levels: %s vs %s faces", facesA.c_str(), facesB.c_str());
		collapse.push_back("faces of the coarser levels");
	}
	// Else the passes of the levels: their indices, counts or materials
	if (collapse.empty())
		collapse.push_back("indices of the levels");
	std::string text;
	for (size_t i = 0; i < collapse.size(); ++i)
		text += (i ? ", " : "") + collapse[i];
	// (what follows the collapse and is not compared, said: the class claims no equality that was not checked)
	for (size_t i = 0; i < m_NotCompared.size(); ++i)
		text += (i ? ", " : " (not compared, as it follows the collapse: ") + m_NotCompared[i] + (i + 1 == m_NotCompared.size() ? ")" : "");
	line("  collapse: %s", text.c_str());
	m_Collapse.push_back(m_Level + text);
}

// The levels of a multi-LOD mesh (its mesh base is compared by the caller): whether it is static, the count of its
// levels, and per level its distance, its blend, its flags, its polygon counts and its mesh by the comparison of its
// class
void CComparer::compareMultiLod(NL3D::CMeshMultiLod *ma, NL3D::CMeshMultiLod *mb)
{
	if (ma->isStatic() != mb->isStatic())
	{
		line("  static: %s vs %s", ma->isStatic() ? "yes" : "no", mb->isStatic() ? "yes" : "no");
		raiseVerdict(2);
	}
	if (ma->getNumSlotMesh() != mb->getNumSlotMesh())
	{
		// The levels are sorted by distance; with another count, which level matches which is not known
		line("  levels: %u vs %u", ma->getNumSlotMesh(), mb->getNumSlotMesh());
		raiseVerdict(2);
		return;
	}
	uint polygons = VerdictEqual;
	for (uint l = 0; l < ma->getNumSlotMesh(); ++l)
		polygons = std::max(polygons, compareLevel(ma, mb, l));
	// The polygon counts of a level follow from the meshes of the level and of the next one: from the collapse when an
	// MRM level differs by it
	if (m_MrmDiffers)
		raiseStrict(polygons);
	else
		raiseVerdict(polygons);
}

// A level of a multi-LOD mesh; returns the verdict of its polygon counts, which the caller raises
uint CComparer::compareLevel(NL3D::CMeshMultiLod *ma, NL3D::CMeshMultiLod *mb, uint level)
{
	// A level is drawn from the distance of the level before it, less its own blend length, to its own distance
	const float distA = ma->getSlotDistMax(level), distB = mb->getSlotDistMax(level);
	const float blendA = ma->getSlotBlendLength(level), blendB = mb->getSlotBlendLength(level);
	// (the first level is drawn from the camera on, whatever its blend)
	const float startA = level ? std::max(0.f, ma->getSlotDistMax(level - 1) - blendA) : 0.f;
	const float startB = level ? std::max(0.f, mb->getSlotDistMax(level - 1) - blendB) : 0.f;
	if (distA != distB)
	{
		line("  level %u: distance %g vs %g (drawn from %g to %g vs from %g to %g)", level, distA, distB,
		    startA, distA, startB, distB);
		raiseVerdict(floatNoise(distA, distB) ? 1 : 2);
	}
	if (blendA != blendB)
	{
		line("  level %u: blend length %g vs %g (drawn from %g to %g vs from %g to %g)", level, blendA, blendB,
		    startA, distA, startB, distB);
		raiseVerdict(floatNoise(blendA, blendB) ? 1 : 2);
	}
	const uint8 flagsA = ma->getSlotFlags(level), flagsB = mb->getSlotFlags(level);
	if (flagsA != flagsB)
	{
		line("  level %u: flags %s vs %s", level, slotFlagsText(flagsA).c_str(), slotFlagsText(flagsB).c_str());
		raiseVerdict(2);
	}
	// The polygon counts the level asks for, which the build derives from the meshes of the level and of the next one
	float aA, bA, endA, aB, bB, endB;
	ma->getSlotPolygonCount(level, aA, bA, endA);
	mb->getSlotPolygonCount(level, aB, bB, endB);
	uint polygons = VerdictEqual;
	if (aA != aB || bA != bB || endA != endB)
	{
		line("  level %u: polygons %g * distance + %g, %g at its end vs %g * distance + %g, %g at its end", level,
		    aA, bA, endA, aB, bB, endB);
		polygons = floatNoise(aA, aB) && floatNoise(bA, bB) && floatNoise(endA, endB) ? VerdictFloatNoise : VerdictDiffers;
	}

	// The mesh of the level, by the comparison of its class; its lines under a line that names the level
	bool coarseA, coarseB;
	NL3D::IMeshGeom *ga = ma->getSlotMesh(level, coarseA);
	NL3D::IMeshGeom *gb = mb->getSlotMesh(level, coarseB);
	const std::string classA = ga ? ga->getClassName() : std::string("none");
	const std::string classB = gb ? gb->getClassName() : std::string("none");
	if (classA != classB)
	{
		line("  level %u: mesh %s vs %s", level, classA.c_str(), classB.c_str());
		raiseVerdict(2);
		return polygons;
	}
	if (!ga)
		return polygons;
	const std::string::size_type before = m_Text.size();
	const std::string indent = m_Indent;
	m_Indent += "  ";
	m_Level = NLMISC::toString("level %u: ", level);
	if (const NL3D::CMeshGeom *meshA = dynamic_cast<const NL3D::CMeshGeom *>(ga))
	{
		compareMeshGeom(*meshA, *dynamic_cast<const NL3D::CMeshGeom *>(gb));
	}
	else
	{
		CMrmView viewA, viewB;
		if (mrmViewOf(ga, viewA) && mrmViewOf(gb, viewB))
		{
			compareMrm(viewA, viewB);
		}
		else
		{
			line("  the fields of a mesh of class %s are not compared", classA.c_str());
			raiseVerdict(2);
		}
	}
	m_Level.clear();
	m_Indent = indent;
	if (m_Text.size() != before)
		m_Text.insert(before, m_Indent + NLMISC::toString("  level %u (%s):\n", level, classA.c_str()));
	return polygons;
}

void CComparer::compareFields(NL3D::IShape *sa, NL3D::IShape *sb)
{
	line("  class: %s vs %s", sa->getClassName().c_str(), sb->getClassName().c_str());
	if (sa->getClassName() != sb->getClassName())
	{
		raiseVerdict(2);
		return;
	}
	NL3D::CMeshBase *mba = dynamic_cast<NL3D::CMeshBase *>(sa);
	NL3D::CMeshBase *mbb = dynamic_cast<NL3D::CMeshBase *>(sb);
	if (mba && mbb)
	{
		compareMeshBase(mba, mbb);
		compareMeshBaseFields(mba, mbb);
	}
	NL3D::CWaterShape *wa = dynamic_cast<NL3D::CWaterShape *>(sa);
	NL3D::CWaterShape *wb = dynamic_cast<NL3D::CWaterShape *>(sb);
	if (wa && wb)
	{
		compareWaterShape(wa, wb);
		return;
	}
	NL3D::CSegRemanenceShape *ra = dynamic_cast<NL3D::CSegRemanenceShape *>(sa);
	NL3D::CSegRemanenceShape *rb = dynamic_cast<NL3D::CSegRemanenceShape *>(sb);
	if (ra && rb)
	{
		compareRemanence(ra, rb);
		return;
	}
	NL3D::CFlareShape *fla = dynamic_cast<NL3D::CFlareShape *>(sa);
	NL3D::CFlareShape *flb = dynamic_cast<NL3D::CFlareShape *>(sb);
	if (fla && flb)
	{
		compareFlareShape(fla, flb);
		return;
	}
	NL3D::CMeshMRM *mrma = dynamic_cast<NL3D::CMeshMRM *>(sa);
	NL3D::CMeshMRM *mrmb = dynamic_cast<NL3D::CMeshMRM *>(sb);
	NL3D::CMeshMRMSkinned *msa = dynamic_cast<NL3D::CMeshMRMSkinned *>(sa);
	NL3D::CMeshMRMSkinned *msb = dynamic_cast<NL3D::CMeshMRMSkinned *>(sb);
	if ((mrma && mrmb) || (msa && msb))
	{
		CMrmView viewA, viewB;
		if (mrma)
		{
			mrmViewOf(&mrma->getMeshGeom(), viewA);
			mrmViewOf(&mrmb->getMeshGeom(), viewB);
		}
		else
		{
			mrmViewOf(&msa->getMeshGeom(), viewA);
			mrmViewOf(&msb->getMeshGeom(), viewB);
		}
		compareMrm(viewA, viewB);
		return;
	}
	NL3D::CMeshMultiLod *mla = dynamic_cast<NL3D::CMeshMultiLod *>(sa);
	NL3D::CMeshMultiLod *mlb = dynamic_cast<NL3D::CMeshMultiLod *>(sb);
	if (mla && mlb)
	{
		compareMultiLod(mla, mlb);
		return;
	}
	NL3D::CMesh *ma = dynamic_cast<NL3D::CMesh *>(sa);
	NL3D::CMesh *mb = dynamic_cast<NL3D::CMesh *>(sb);
	if (ma && mb)
	{
		compareMeshGeom(ma->getMeshGeom(), mb->getMeshGeom());
		return;
	}
	line("  the fields of a shape of class %s are not compared", sa->getClassName().c_str());
	raiseVerdict(2);
}

void CComparer::compareShapes(NL3D::IShape *sa, NL3D::IShape *sb)
{
	compareFields(sa, sb);
}

void CComparer::result(CComparison &comparison) const
{
	comparison.Verdict = m_Verdict;
	comparison.Text = m_Text;
	comparison.MrmClass = MrmNone;
	comparison.NormalsOnly = false;
	comparison.ClassLine.clear();
	if (!m_MrmDiffers)
		return;
	if (!m_FinestDiffers.empty())
	{
		comparison.MrmClass = MrmFinestDiffers;
		comparison.NormalsOnly = m_NormalsOnly;
		comparison.ClassLine = "FINEST DIFFERS: ";
		for (size_t i = 0; i < m_FinestDiffers.size(); ++i)
			comparison.ClassLine += (i ? "; " : "") + m_FinestDiffers[i];
	}
	else if (m_OtherVerdict >= VerdictDiffers)
	{
		comparison.MrmClass = MrmOtherFields;
		comparison.ClassLine = "FINEST EQUAL, OTHER FIELDS DIFFER";
	}
	else
	{
		comparison.MrmClass = MrmCollapse;
		comparison.ClassLine = "FINEST EQUAL, COLLAPSE DIFFERS: ";
		for (size_t i = 0; i < m_Collapse.size(); ++i)
			comparison.ClassLine += (i ? "; " : "") + m_Collapse[i];
	}
}

} /* anonymous namespace */

void compareShapes(NL3D::IShape *a, NL3D::IShape *b, TMask mask, CComparison &comparison, uint versionA, uint versionB)
{
	CComparer comparer(mask, versionA, versionB);
	comparer.compareShapes(a, b);
	comparer.result(comparison);
}

uint shapeStreamVersion(const std::vector<uint8> &bytes)
{
	// "SHAP", the id of the pointer of the shape (8 bytes), the name of its class (its length on 4 bytes, then its
	// characters), then the version its serial writes first: one byte, or 0xFF and 4 bytes (IStream::serialVersion)
	if (bytes.size() < 16 || memcmp(&bytes[0], "SHAP", 4) != 0)
		return ~0u;
	uint32 length;
	memcpy(&length, &bytes[12], 4);
	const size_t at = 16 + (size_t)length;
	if (length > 1024 || at >= bytes.size())
		return ~0u;
	if (bytes[at] != 0xFF)
		return bytes[at];
	if (at + 5 > bytes.size())
		return ~0u;
	uint32 version;
	memcpy(&version, &bytes[at + 1], 4);
	return version;
}

NL3D::IShape *loadShapeFile(const std::string &path, std::string &error)
{
	try
	{
		NLMISC::CIFile f;
		if (!f.open(path))
		{
			error = "it cannot be opened";
			return nullptr;
		}
		NL3D::CShapeStream ss;
		ss.serial(f);
		if (!ss.getShapePointer())
			error = "it holds no shape";
		return ss.getShapePointer();
	}
	catch (const NLMISC::Exception &e)
	{
		error = e.what();
		return nullptr;
	}
}

NL3D::IShape *loadShapeFile(const std::string &path)
{
	std::string error;
	NL3D::IShape *shape = loadShapeFile(path, error);
	if (!shape)
		fprintf(stderr, "load %s: %s\n", path.c_str(), error.c_str());
	return shape;
}

int compareShapeFiles(const std::string &a, const std::string &b, TMask mask, std::string &output)
{
	output.clear();
	NLMISC::CIFile fa, fb;
	if (!fa.open(a))
	{
		fprintf(stderr, "cannot open %s\n", a.c_str());
		return 2;
	}
	if (!fb.open(b))
	{
		fprintf(stderr, "cannot open %s\n", b.c_str());
		return 2;
	}
	std::vector<uint8> da(fa.getFileSize()), db(fb.getFileSize());
	if (!da.empty()) fa.serialBuffer(&da[0], (uint)da.size());
	if (!db.empty()) fb.serialBuffer(&db[0], (uint)db.size());
	fa.close();
	fb.close();
	if (da.size() == db.size() && (da.empty() || memcmp(&da[0], &db[0], da.size()) == 0))
	{
		output = NLMISC::toString("IDENTICAL %u bytes\n", (uint)da.size());
		return 0;
	}
	size_t n = std::min(da.size(), db.size());
	size_t diff = 0;
	while (diff < n && da[diff] == db[diff]) ++diff;
	output = NLMISC::toString("DIFF size %u vs %u, first mismatch at 0x%x\n", (uint)da.size(), (uint)db.size(), (uint)diff);
	// The verdict is that of the parsed fields, every field each class saves: the sizes of the files are none (two
	// stream versions of a class hold the same fields in another number of bytes, and a lightmapped reference holds more)
	uint verdict = 0;
	const uint versionA = shapeStreamVersion(da), versionB = shapeStreamVersion(db);
	if (versionA != versionB)
		output += NLMISC::toString("  stream version of the class of the shape: %d vs %d\n", (int)versionA, (int)versionB);
	// A file whose shape cannot be read is compared by nothing: the pair differs, whatever the mask
	std::string errorA, errorB;
	NL3D::IShape *sa = loadShapeFile(a, errorA);
	NL3D::IShape *sb = loadShapeFile(b, errorB);
	if (!sa)
		output += NLMISC::toString("  %s: its shape cannot be read: %s\n", a.c_str(), errorA.c_str());
	if (!sb)
		output += NLMISC::toString("  %s: its shape cannot be read: %s\n", b.c_str(), errorB.c_str());
	if (!sa || !sb)
		verdict = 2;
	if (sa && sb)
	{
		CComparison comparison;
		compareShapes(sa, sb, mask, comparison, versionA, versionB);
		output += comparison.Text;
		if (!comparison.ClassLine.empty())
			output += comparison.ClassLine + "\n";
		verdict = std::max(verdict, (uint)comparison.Verdict);
	}
	delete sa;
	delete sb;
	if (verdict <= 1)
	{
		output += "VERDICT FLOATEQ\n";
		return 0;
	}
	output += "VERDICT DIFF\n";
	return 1;
}

} /* namespace SHAPECOMPARE */

/* end of file */
