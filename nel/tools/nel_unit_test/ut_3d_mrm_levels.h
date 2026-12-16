/**
 * \file ut_3d_mrm_levels.h
 * \brief An MRM written level by level: its wedges, the geomorph slots before them, and the faces and geomorphs of each
 * level, written as the stream of a geometry of either MRM class, so that a test has exactly the levels it names
 * whatever the builder would make. And one such MRM whose geomorphs are the cases the GPU geomorph must hold.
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

#ifndef NL_UT_3D_MRM_LEVELS_H
#define NL_UT_3D_MRM_LEVELS_H

#include <nel/misc/types_nl.h>
#include <nel/misc/aabbox.h>
#include <nel/misc/mem_stream.h>
#include <nel/misc/uv.h>
#include <nel/misc/vector.h>

#include <nel/3d/index_buffer.h>
#include <nel/3d/mesh.h>
#include <nel/3d/mesh_mrm.h>
#include <nel/3d/mesh_mrm_skinned.h>
#include <nel/3d/mesh_morpher.h>
#include <nel/3d/mesh_vertex_program.h>
#include <nel/3d/mrm_level_detail.h>
#include <nel/3d/mrm_mesh.h>
#include <nel/3d/shadow_skin.h>
#include <nel/3d/vertex_buffer.h>

#include <algorithm>
#include <set>
#include <string>
#include <vector>

namespace NLUT3D {

/// The values of a wedge
struct CMRMTestWedge
{
	NLMISC::CVector Pos;
	NLMISC::CVector Normal;
	NLMISC::CUV UV;
	/// Bone ids into the bone names of the MRM, weights in decreasing order, 0 after the last
	NL3D::CMesh::CSkinWeight Skin;
};

/// A level: its faces, three indices each into the buffer (below the count of its geomorphs, the slot of a geomorph;
/// else a wedge), and its geomorphs (the wedges of the buffer, slots included)
struct CMRMTestLevel
{
	std::vector<uint32> Indices;
	std::vector<NL3D::CMRMWedgeGeom> Geomorphs;
};

/// An MRM of one material, skinned, as the levels it is made of
struct CMRMTestLevels
{
	std::vector<std::string> Bones;
	/// The geomorph slots at the start of the buffer: the most geomorphs of a level
	uint32 GeomSpace;
	/// The wedges after the slots: wedge i is vertex GeomSpace + i of the buffer
	std::vector<CMRMTestWedge> Wedges;
	/// From the coarsest to the finest
	std::vector<CMRMTestLevel> Levels;
	/// The buffer has normals (the Normal of the wedges), else positions and texture coordinates alone
	bool Normals;

	CMRMTestLevels()
	    : GeomSpace(0)
	    , Normals(true)
	{
	}

	uint32 numVertices() const { return GeomSpace + (uint32)Wedges.size(); }

	/// The vertices a level needs: one past the largest it reads (a wedge of its faces, a Start or an End), at least
	/// what the level before needs
	uint32 levelVertices(uint level) const
	{
		uint32 n = level ? levelVertices(level - 1) : GeomSpace;
		const CMRMTestLevel &l = Levels[level];
		for (size_t i = 0; i < l.Indices.size(); ++i)
			n = std::max(n, l.Indices[i] + 1);
		for (size_t g = 0; g < l.Geomorphs.size(); ++g)
			n = std::max(n, std::max(l.Geomorphs[g].Start, l.Geomorphs[g].End) + 1);
		return n;
	}

	/// The values of a vertex of the buffer: a slot is a vertex of zero with the weight 1 on its first bone
	CMRMTestWedge vertex(uint32 v) const
	{
		if (v >= GeomSpace)
			return Wedges[v - GeomSpace];
		CMRMTestWedge slot;
		slot.Pos = NLMISC::CVector::Null;
		slot.Normal = NLMISC::CVector::Null;
		slot.UV = NLMISC::CUV(0.f, 0.f);
		slot.Skin.Weights[0] = 1.f;
		return slot;
	}

	/// The buffer: position, normal (with Normals), texture coordinates
	void buildVertexBuffer(NL3D::CVertexBuffer &vb) const
	{
		vb.setVertexFormat(NL3D::CVertexBuffer::PositionFlag | (Normals ? NL3D::CVertexBuffer::NormalFlag : 0) | NL3D::CVertexBuffer::TexCoord0Flag);
		vb.setNumVertices(numVertices());
		NL3D::CVertexBufferReadWrite vba;
		vb.lock(vba);
		for (uint32 v = 0; v < numVertices(); ++v)
		{
			const CMRMTestWedge w = vertex(v);
			vba.setVertexCoord(v, w.Pos);
			if (Normals)
				vba.setNormalCoord(v, w.Normal);
			vba.setTexCoord(v, 0, w.UV);
		}
	}

	std::vector<NL3D::CMesh::CSkinWeight> skinWeights() const
	{
		std::vector<NL3D::CMesh::CSkinWeight> r;
		for (uint32 v = 0; v < numVertices(); ++v)
			r.push_back(vertex(v).Skin);
		return r;
	}

	/// The level of detail: its faces from the coarsest to the finest level, from 1 to 4 m
	NL3D::CMRMLevelDetail levelDetail() const
	{
		NL3D::CMRMLevelDetail ld;
		ld.MinFaceUsed = (uint32)Levels.front().Indices.size() / 3;
		ld.MaxFaceUsed = (uint32)Levels.back().Indices.size() / 3;
		ld.DistanceFinest = 1.f;
		ld.DistanceMiddle = 2.f;
		ld.DistanceCoarsest = 4.f;
		ld.compileDistanceSetup();
		return ld;
	}

	NLMISC::CAABBoxExt box() const
	{
		NLMISC::CAABBox b;
		b.setCenter(Wedges[0].Pos);
		for (size_t i = 0; i < Wedges.size(); ++i)
			b.extend(Wedges[i].Pos);
		return NLMISC::CAABBoxExt(b);
	}

	/// The vertices a level skins, by number of bones (as the builder lists them: those of its faces, and the Start
	/// and the End of each geomorph a face reads), and the bones they use
	void influences(uint level, std::vector<uint32> (&vertices)[NL3D_MESH_SKINNING_MAX_MATRIX], std::vector<uint32> &matrices) const
	{
		const CMRMTestLevel &l = Levels[level];
		std::set<uint32> used;
		for (size_t i = 0; i < l.Indices.size(); ++i)
		{
			const uint32 index = l.Indices[i];
			if (index < l.Geomorphs.size())
			{
				used.insert(l.Geomorphs[index].Start);
				used.insert(l.Geomorphs[index].End);
			}
			else
			{
				used.insert(index);
			}
		}
		for (uint k = 0; k < NL3D_MESH_SKINNING_MAX_MATRIX; ++k)
			vertices[k].clear();
		matrices.clear();
		for (std::set<uint32>::const_iterator it = used.begin(); it != used.end(); ++it)
		{
			const NL3D::CMesh::CSkinWeight &s = vertex(*it).Skin;
			uint n = 0;
			while (n < NL3D_MESH_SKINNING_MAX_MATRIX && s.Weights[n] > 0.f)
				++n;
			vertices[n ? n - 1 : 0].push_back(*it);
			for (uint k = 0; k < n; ++k)
				if (std::find(matrices.begin(), matrices.end(), s.MatrixId[k]) == matrices.end())
					matrices.push_back(s.MatrixId[k]);
		}
	}

	/// The stream of a geometry of the class of skinned MRMs (CMeshMRMSkinnedGeom::serial)
	void writeSkinnedGeom(NLMISC::IStream &f) const
	{
		(void)f.serialVersion(0);
		std::vector<std::string> bones = Bones;
		f.serialCont(bones);
		NLMISC::CAABBoxExt bbox = box();
		f.serial(bbox);
		NL3D::CMRMLevelDetail ld = levelDetail();
		f.serial(ld.MaxFaceUsed);
		f.serial(ld.MinFaceUsed);
		f.serial(ld.DistanceFinest);
		f.serial(ld.DistanceMiddle);
		f.serial(ld.DistanceCoarsest);
		f.serial(ld.OODistanceDelta);
		f.serial(ld.DistancePow);
		NL3D::CVertexBuffer vb;
		buildVertexBuffer(vb);
		NL3D::CMeshMRMSkinnedGeom::CPackedVertexBuffer packed;
		packed.build(vb, skinWeights());
		f.serial(packed);
		std::vector<NL3D::CShadowVertex> shadowVertices;
		std::vector<uint32> shadowTriangles;
		f.serialCont(shadowVertices);
		f.serialCont(shadowTriangles);
		uint32 numLevels = (uint32)Levels.size();
		f.serial(numLevels);
		for (uint l = 0; l < numLevels; ++l)
		{
			(void)f.serialVersion(0);
			uint32 nWedges = levelVertices(l);
			f.serial(nWedges);
			// one pass, of the material 0
			uint32 numPasses = 1;
			f.serial(numPasses);
			(void)f.serialVersion(0);
			uint32 material = 0;
			f.serial(material);
			std::vector<uint16> indices(Levels[l].Indices.begin(), Levels[l].Indices.end());
			f.serialCont(indices);
			std::vector<NL3D::CMRMWedgeGeom> geomorphs = Levels[l].Geomorphs;
			f.serialCont(geomorphs);
			std::vector<uint32> vertices[NL3D_MESH_SKINNING_MAX_MATRIX], matrices;
			influences(l, vertices, matrices);
			f.serialCont(matrices);
			for (uint k = 0; k < NL3D_MESH_SKINNING_MAX_MATRIX; ++k)
				f.serialCont(vertices[k]);
		}
	}

	/// The stream of a skinned geometry of the general MRM class, without blend shapes (CMeshMRMGeom::save)
	void writeGeom(NLMISC::IStream &f) const
	{
		(void)f.serialVersion(5);
		std::vector<std::string> bones = Bones;
		f.serialCont(bones);
		NL3D::IMeshVertexProgram *program = nullptr;
		f.serialPolyPtr(program);
		NL3D::CMeshMorpher morpher;
		f.serial(morpher);
		bool skinned = true;
		f.serial(skinned);
		NLMISC::CAABBoxExt bbox = box();
		f.serial(bbox);
		NL3D::CMRMLevelDetail ld = levelDetail();
		f.serial(ld.MaxFaceUsed);
		f.serial(ld.MinFaceUsed);
		f.serial(ld.DistanceFinest);
		f.serial(ld.DistanceMiddle);
		f.serial(ld.DistanceCoarsest);
		f.serial(ld.OODistanceDelta);
		f.serial(ld.DistancePow);
		// the wedges each level adds
		uint32 numLevels = (uint32)Levels.size();
		f.serial(numLevels);
		for (uint l = 0; l < numLevels; ++l)
		{
			(void)f.serialVersion(0);
			uint32 start = l ? levelVertices(l - 1) : 0;
			uint32 end = levelVertices(l);
			f.serial(start, end);
		}
		uint32 nWedges = numVertices();
		f.serial(nWedges);
		NL3D::CVertexBuffer vb;
		buildVertexBuffer(vb);
		vb.serialHeader(f);
		std::vector<NL3D::CMesh::CSkinWeight> weights = skinWeights();
		f.serialCont(weights);
		std::vector<NL3D::CShadowVertex> shadowVertices;
		std::vector<uint32> shadowTriangles;
		f.serialCont(shadowVertices);
		f.serialCont(shadowTriangles);
		// each level apart, then their offsets from here
		std::vector<std::vector<uint8>> levels(numLevels);
		for (uint l = 0; l < numLevels; ++l)
		{
			NLMISC::CMemStream s(false);
			(void)s.serialVersion(2);
			uint32 levelWedges = levelVertices(l);
			s.serial(levelWedges);
			uint32 numPasses = 1;
			s.serial(numPasses);
			(void)s.serialVersion(0);
			uint32 material = 0;
			s.serial(material);
			using NL3D::CIndexBuffer;
			CIndexBuffer ib;
			ib.setFormat(NL_MESH_MRM_INDEX_FORMAT);
			ib.setNumIndexes((uint32)Levels[l].Indices.size());
			{
				NL3D::CIndexBufferReadWrite iba;
				ib.lock(iba);
				for (size_t i = 0; i + 2 < Levels[l].Indices.size(); i += 3)
					iba.setTri((uint)i, Levels[l].Indices[i], Levels[l].Indices[i + 1], Levels[l].Indices[i + 2]);
			}
			s.serial(ib);
			std::vector<NL3D::CMRMWedgeGeom> geomorphs = Levels[l].Geomorphs;
			s.serialCont(geomorphs);
			std::vector<uint32> vertices[NL3D_MESH_SKINNING_MAX_MATRIX], matrices;
			influences(l, vertices, matrices);
			s.serialCont(matrices);
			for (uint k = 0; k < NL3D_MESH_SKINNING_MAX_MATRIX; ++k)
				s.serialCont(vertices[k]);
			// the blocks of consecutive vertices the level skins (CMeshMRMGeom::CLod::buildSkinVertexBlocks)
			std::vector<bool> skinned(levelWedges, false);
			for (uint k = 0; k < NL3D_MESH_SKINNING_MAX_MATRIX; ++k)
				for (size_t i = 0; i < vertices[k].size(); ++i)
					skinned[vertices[k][i]] = true;
			std::vector<uint32> blocks;
			for (uint32 v = 0; v < levelWedges; ++v)
			{
				if (!skinned[v])
					continue;
				if (v && skinned[v - 1])
					++blocks.back();
				else
				{
					blocks.push_back(v);
					blocks.push_back(1);
				}
			}
			uint32 numBlocks = (uint32)blocks.size() / 2;
			s.serial(numBlocks);
			for (size_t b = 0; b < blocks.size(); ++b)
				s.serial(blocks[b]);
			// the wedges the level adds
			(void)s.serialVersion(1);
			vb.serialSubset(s, l ? levelVertices(l - 1) : 0, levelVertices(l));
			levels[l].assign(s.buffer(), s.buffer() + s.length());
		}
		sint32 offset = (sint32)(numLevels * sizeof(sint32));
		for (uint l = 0; l < numLevels; ++l)
		{
			f.serial(offset);
			offset += (sint32)levels[l].size();
		}
		for (uint l = 0; l < numLevels; ++l)
			f.serialBuffer(&levels[l][0], (uint)levels[l].size());
	}

	/// The geometry of each class read from its stream
	void read(NL3D::CMeshMRMSkinnedGeom &geom) const
	{
		NLMISC::CMemStream out(false);
		writeSkinnedGeom(out);
		NLMISC::CMemStream in(true);
		in.fill(out.buffer(), out.length());
		geom.serial(in);
	}

	void read(NL3D::CMeshMRMGeom &geom) const
	{
		NLMISC::CMemStream out(false);
		writeGeom(out);
		NLMISC::CMemStream in(true);
		in.fill(out.buffer(), out.length());
		geom.serial(in);
	}
};

inline CMRMTestWedge mrmTestWedge(float x, float y, float z, float u, float v, uint32 bone)
{
	CMRMTestWedge w;
	w.Pos = NLMISC::CVector(x, y, z);
	w.Normal = NLMISC::CVector(0.f, -1.f, 0.f);
	w.UV = NLMISC::CUV(u, v);
	w.Skin.MatrixId[0] = bone;
	w.Skin.Weights[0] = 1.f;
	return w;
}

/** An MRM of three levels in the plane y = 0 (x to the right, z up, its faces towards -y) whose geomorphs are the
 * cases the GPU geomorph must hold besides the plain one:
 * - level 0: a square of two triangles from (-1, -1) to (1, 1), whose corner A at (-1, -1) has two wedges, one for each
 *   triangle (a seam of the texture coordinates there, A1 and A2);
 * - level 1: the square cut into four triangles around M at its centre, which collapses onto A: the corners of M in the
 *   two triangles towards B go to A1, the other two to A2, so that M is the Start of two geomorphs of the level, one
 *   for each End;
 * - level 2 (with flap): the four triangles, and a flap in front of the square (y = -0.3), from a vertex at M with the
 *   values of M (the same wedge) to E and F; the vertex at M collapses onto E, so that M is the Start of a geomorph of
 *   this level too, and there it is below the wedge count of level 1, which has M.
 * Every wedge is on the bone "arm"; with two bones, the square (A, B, C, D) is on the bone "root", so that the Start of
 * the geomorphs of level 1 and their Ends are on different bones.
 */
inline CMRMTestLevels gpuGeomorphLevels(bool flap = true, bool twoBones = false)
{
	CMRMTestLevels m;
	if (twoBones)
		m.Bones.push_back("root");
	m.Bones.push_back("arm");
	const uint32 arm = twoBones ? 1 : 0, square = 0;
	m.GeomSpace = 2;
	enum
	{
		A1,
		A2,
		B,
		C,
		D,
		M,
		E,
		F
	};
	m.Wedges.push_back(mrmTestWedge(-1.f, 0.f, -1.f, 0.f, 0.f, square));
	m.Wedges.push_back(mrmTestWedge(-1.f, 0.f, -1.f, 0.25f, 0.5f, square));
	m.Wedges.push_back(mrmTestWedge(1.f, 0.f, -1.f, 1.f, 0.f, square));
	m.Wedges.push_back(mrmTestWedge(1.f, 0.f, 1.f, 1.f, 1.f, square));
	m.Wedges.push_back(mrmTestWedge(-1.f, 0.f, 1.f, 0.f, 1.f, square));
	m.Wedges.push_back(mrmTestWedge(0.f, 0.f, 0.f, 0.5f, 0.5f, arm));
	if (flap)
	{
		m.Wedges.push_back(mrmTestWedge(0.7f, -0.3f, -0.5f, 0.9f, 0.2f, arm));
		m.Wedges.push_back(mrmTestWedge(0.7f, -0.3f, 0.5f, 0.9f, 0.8f, arm));
	}
	const uint32 g = m.GeomSpace;
	m.Levels.resize(flap ? 3 : 2);
	// level 0
	{
		const uint32 faces[] = { g + A1, g + B, g + C, g + A2, g + C, g + D };
		m.Levels[0].Indices.assign(faces, faces + 6);
	}
	// level 1: slot 0 is M towards A1, slot 1 M towards A2
	{
		NL3D::CMRMWedgeGeom toA1 = { g + M, g + A1 }, toA2 = { g + M, g + A2 };
		m.Levels[1].Geomorphs.push_back(toA1);
		m.Levels[1].Geomorphs.push_back(toA2);
		const uint32 faces[] = { g + A1, g + B, 0, g + B, g + C, 0, g + C, g + D, 1, g + D, g + A2, 1 };
		m.Levels[1].Indices.assign(faces, faces + 12);
	}
	// level 2: the four triangles around M, and the flap, whose slot 0 is M towards E
	if (flap)
	{
		NL3D::CMRMWedgeGeom toE = { g + M, g + E };
		m.Levels[2].Geomorphs.push_back(toE);
		const uint32 faces[] = { g + A1, g + B, g + M, g + B, g + C, g + M, g + C, g + D, g + M, g + D, g + A2, g + M, 0, g + E, g + F };
		m.Levels[2].Indices.assign(faces, faces + 15);
	}
	return m;
}

} /* namespace NLUT3D */

#endif /* NL_UT_3D_MRM_LEVELS_H */
