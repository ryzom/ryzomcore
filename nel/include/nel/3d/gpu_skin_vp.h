// NeL - MMORPG Framework <https://wiki.ryzom.dev/>
// Copyright (C) 2025-2026  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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

#ifndef NL3D_GPU_SKIN_VP_H
#define NL3D_GPU_SKIN_VP_H

#include "nel/misc/types_nl.h"
#include "nel/3d/vertex_program.h"
#include "nel/3d/mrm_mesh.h"

#include <vector>

namespace NL3D {

class CUniformBuffer;
class CSkeletonModel;

/// Maximum bones supported by GPU skinning UBO.
/// 80 bones * 3 vec4 = 240 vec4 entries = 3840 bytes.
#define NL3D_GPU_SKIN_MAX_BONES 80

/// NlMorph UBO entry indices.
// clang-format off
enum TGPUSkinMorphEntry
{
	GPUSkinMorphThreshold = 0,    // SInt: the first vertex that blends (CGPUGeomorphLayout::getMorphStart())
	GPUSkinMorphAlpha = 1,        // Float: geomorph blend factor [0,1]
	GPUSkinUseSkeleton = 2,       // SInt: 1 = apply bone skinning, 0 = geomorph only
	GPUSkinPositionScale = 3,     // Float: the scale of the positions (1 for floats)
	GPUSkinUVScale = 4,           // Float: the scale of the texture coordinates
	GPUSkinMorphNormalScale = 5,  // Float: the scale of the normals of the morph targets
	GPUSkinMorphWeightScale = 6,  // Float: the scale of the weights of the morph targets
};
// clang-format on

/** The vertices the GPU geomorph of an MRM draws, and the vertex each corner of a face of a level reads: the layout of
 *	the GPU skinning buffers of CMeshMRMGeom and CMeshMRMSkinnedGeom.
 *
 *	The CPU path draws a corner of a face of a level from a wedge of the vertex buffer or, when its index is below the
 *	number of geomorphs of the level, from the slot that the geomorph of that index fills with a blend of its Start and
 *	its End. A wedge can be the Start of several geomorphs: of two in one level (toward the wedges on both sides of a seam
 *	or a hard edge of the vertex it collapses onto), or of geomorphs in several levels, where it can also be a wedge of the
 *	coarser level. So here each geomorph of each level is a vertex of its own, with the values of its Start and, as its
 *	morph target, those of its End, and each wedge that faces read directly is a vertex once. The wedges come first, in
 *	their order, and never blend; the geomorphs come after them, level after level, and always blend. The faces of a
 *	level read the wedges and the geomorphs of that level only, so a vertex blends at a level exactly when it is one of
 *	its geomorphs.
 */
class CGPUGeomorphLayout
{
public:
	CGPUGeomorphLayout();

	/// Starts the layout of an MRM of numWedges wedges (the geomorph slots at their start included) and numLevels levels
	void init(uint32 numWedges, uint numLevels);
	/// The geomorphs of a level: of each level, from the first to the last, before the indices of its faces
	void addGeomorphs(uint level, const std::vector<CMRMWedgeGeom> &geomorphs);
	/// An index of a face of a level
	void addIndex(uint level, uint32 index);
	/** Gives each vertex its place, once every level is in. False when an index of a face, a Start or an End is beyond the
	 *	wedges (the first such value in badIndex): there is no layout then. */
	bool finish(uint32 &badIndex);

	/// The vertices (after finish())
	uint32 getNumVertices() const { return m_MorphStart + (uint32)m_Geomorphs.size(); }
	/// The first vertex that blends: the number of wedges the faces read directly
	uint32 getMorphStart() const { return m_MorphStart; }
	/// The wedge whose values a vertex has
	uint32 getSource(uint32 vertex) const { return vertex < m_MorphStart ? m_DirectWedges[vertex] : m_Geomorphs[vertex - m_MorphStart].Start; }
	/// The wedge whose values a vertex blends toward: the End of a geomorph, the wedge itself for one read directly
	uint32 getTarget(uint32 vertex) const { return vertex < m_MorphStart ? m_DirectWedges[vertex] : m_Geomorphs[vertex - m_MorphStart].End; }
	/// The vertex a corner of a face of a level reads, from its index in the level
	uint32 getVertex(uint level, uint32 index) const
	{
		return index < m_LevelGeomorphs[level] ? m_MorphStart + m_FirstGeomorph[level] + index : (uint32)m_DirectVertex[index];
	}

private:
	uint32 m_NumWedges;
	/// The geomorphs of every level, level after level
	std::vector<CMRMWedgeGeom> m_Geomorphs;
	/// For each level: the number of its geomorphs, and the first of them in m_Geomorphs
	std::vector<uint32> m_LevelGeomorphs;
	std::vector<uint32> m_FirstGeomorph;
	/// For each wedge: its vertex when faces read it directly, else -1 (1 when read, before finish())
	std::vector<sint32> m_DirectVertex;
	/// The wedges the faces read directly, in their order
	std::vector<uint32> m_DirectWedges;
	uint32 m_MorphStart;
	/// The first index beyond the wedges, if any
	bool m_Bad;
	uint32 m_BadIndex;
};

/// Get the singleton GPU skinning VP insert program (MRM geomorph + bone skinning).
/// Created lazily on first call. Shared by all MRM skinned meshes.
/// The returned program uses the glsl3vi profile.
CVertexProgram *getGPUSkinInsertVP();

/// Get the singleton simple GPU skinning VP insert program (bone skinning only).
/// Created lazily on first call. Shared by all simple skinned meshes (CMeshGeom).
/// The returned program uses the glsl3vi profile.
/// No morph UBO needed — only NlSkeleton UBO at UBBindingSkeleton.
CVertexProgram *getGPUSkinSimpleInsertVP();

/// Get the singleton bone UBO (lazy-created with NlSkeleton format).
CUniformBuffer *getGPUSkinBoneUBO();

/// Get the singleton morph UBO (lazy-created with NlMorph format).
CUniformBuffer *getGPUSkinMorphUBO();

/// Fill the bone UBO with matrices from the given skeleton.
void fillGPUSkinBoneUBO(CUniformBuffer *ub, CSkeletonModel *skeleton);

/// Set the scales of the values of a GPU skinning buffer (position, texture coordinates, normal and weights of the
/// morph target, see CMeshMRMSkinnedGeom::getGPUSkinScales()) into the locked morph UBO.
void setGPUSkinMorphScales(CUniformBuffer *ub, const float scales[4]);

} // NL3D

#endif // NL3D_GPU_SKIN_VP_H

/* end of file */
