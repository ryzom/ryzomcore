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

#include "std3d.h"

#include "nel/3d/gpu_skin_vp.h"
#include "nel/3d/program.h"
#include "nel/3d/uniform_buffer_format.h"
#include "nel/3d/uniform_buffer.h"
#include "nel/3d/skeleton_model.h"

namespace NL3D {

// GLSL snippet for the VP insert.
// The UBO block declarations are handled separately via UniformBufferFormats;
// this source only contains the function body.
// morphThreshold and morphAlpha come from the NlMorph UBO (VP binding). The vertices from morphThreshold on are the
// geomorphs of the levels of the MRM, each with the values of its End as morph target (CGPUGeomorphLayout): position,
// normal, texture coordinates and, with the skeleton, its own bones and weights, so that the End is skinned as the End
// and the skinned positions and normals are blended, as the CPU path blends them (the coarser level draws the End with
// its own weights: the bind pose blended and skinned with the weights of the Start moved the End at the switch).
// The bones of the morph target are two to a value (the first plus 256 times the second) in vtexCoord6.zw, its
// weights in vtexCoord7.
// The values may be packed (the class of skinned MRMs keeps its vertices packed and its GPU buffer holds them so):
// positions, texture coordinates, the normals and the weights of the morph targets are integers times the scales of
// the block (positionScale, uvScale, morphNormalScale, morphWeightScale, 1 for values that are floats); the normal and
// the weights of the vertex are normalised by the driver.
// bones[] comes from the NlSkeleton UBO (skeleton binding).
// Bones are stored as 3 row-vectors (vec4) per bone in the UBO:
//   bones[b+0] = row0 = (Xx, Xy, Xz, Tx)
//   bones[b+1] = row1 = (Yx, Yy, Yz, Ty)
//   bones[b+2] = row2 = (Zx, Zy, Zz, Tz)
// Skinning: skinnedPos = bone * vec4(pos, 1) via 3 dot products per row.
// Normal/tangent: use .xyz of each row (rotation only, no translation).
// clang-format off
static const char *s_GPUSkinInsertGLSL =
	"void nlSkin(ivec4 boneIdx, vec4 boneWgt, vec3 pos, vec3 norm, vec3 tangent, out vec3 skinnedPos, out vec3 skinnedNorm, out vec3 skinnedTan)\n"
	"{\n"
	"    // Weighted bone skinning (3 row-vectors per bone)\n"
	"    skinnedPos = vec3(0.0);\n"
	"    skinnedNorm = vec3(0.0);\n"
	"    skinnedTan = vec3(0.0);\n"
	"    vec4 p = vec4(pos, 1.0);\n"
	"    for (int i = 0; i < 4; i++) {\n"
	"        float w = boneWgt[i];\n"
	"        if (w <= 0.0) continue;\n"
	"        int b = boneIdx[i] * 3;\n"
	"        vec4 row0 = bones[b];\n"
	"        vec4 row1 = bones[b+1];\n"
	"        vec4 row2 = bones[b+2];\n"
	"        skinnedPos += w * vec3(dot(row0, p), dot(row1, p), dot(row2, p));\n"
	"        skinnedNorm += w * vec3(dot(row0.xyz, norm), dot(row1.xyz, norm), dot(row2.xyz, norm));\n"
	"        skinnedTan += w * vec3(dot(row0.xyz, tangent), dot(row1.xyz, tangent), dot(row2.xyz, tangent));\n"
	"    }\n"
	"}\n"
	"\n"
	"void nlPreTransform(inout vec4 pos, inout vec3 norm, inout vec4 tc0, inout vec4 tangent)\n"
	"{\n"
	"    ivec4 boneIdx = ivec4(vpaletteSkin);\n"
	"    vec4 boneWgt = vweight;\n"
	"\n"
	"    pos = vec4(pos.xyz * positionScale, 1.0);\n"
	"    tc0.xy *= uvScale;\n"
	"\n"
	"    // MRM geomorph: the vertices from the threshold on blend toward their morph target\n"
	"    bool morph = gl_VertexID >= morphThreshold;\n"
	"    vec3 endPos = vtexCoord4.xyz * positionScale;\n"
	"    vec3 endNorm = vtexCoord5.xyz * morphNormalScale;\n"
	"    if (morph)\n"
	"        tc0.xy = mix(vtexCoord6.xy * uvScale, tc0.xy, morphAlpha);\n"
	"\n"
	"    if (useSkeleton != 0) {\n"
	"        vec3 skinnedPos, skinnedNorm, skinnedTan;\n"
	"        nlSkin(boneIdx, boneWgt, pos.xyz, norm, tangent.xyz, skinnedPos, skinnedNorm, skinnedTan);\n"
	"        if (morph) {\n"
	"            // the morph target skinned with its own bones and weights\n"
	"            int bones01 = int(vtexCoord6.z);\n"
	"            int bones23 = int(vtexCoord6.w);\n"
	"            ivec4 endIdx = ivec4(bones01 & 255, bones01 >> 8, bones23 & 255, bones23 >> 8);\n"
	"            vec3 skinnedEndPos, skinnedEndNorm, skinnedEndTan;\n"
	"            nlSkin(endIdx, vtexCoord7 * morphWeightScale, endPos, endNorm, tangent.xyz, skinnedEndPos, skinnedEndNorm, skinnedEndTan);\n"
	"            skinnedPos = mix(skinnedEndPos, skinnedPos, morphAlpha);\n"
	"            skinnedNorm = mix(skinnedEndNorm, skinnedNorm, morphAlpha);\n"
	"        }\n"
	"        pos = vec4(skinnedPos, 1.0);\n"
	"        norm = normalize(skinnedNorm);\n"
	"        tangent = vec4(normalize(skinnedTan), tangent.w);\n"
	"    } else {\n"
	"        // Geomorph only -- normalize after interpolation\n"
	"        if (morph) {\n"
	"            pos.xyz = mix(endPos, pos.xyz, morphAlpha);\n"
	"            norm = mix(endNorm, norm, morphAlpha);\n"
	"        }\n"
	"        norm = normalize(norm);\n"
	"        tangent = vec4(normalize(tangent.xyz), tangent.w);\n"
	"    }\n"
	"}\n";
// clang-format on

static CVertexProgram *s_GPUSkinInsertVP = nullptr;

CVertexProgram *getGPUSkinInsertVP()
{
	if (s_GPUSkinInsertVP)
		return s_GPUSkinInsertVP;

	CVertexProgram *vp = new CVertexProgram();
	IProgram::CSource *src = new IProgram::CSource();
	src->Profile = IProgram::glsl3vi;
	src->DisplayName = "GPU Skinning Insert";
	src->setSource(s_GPUSkinInsertGLSL);

	// NlMorph UBO at VP binding: morphThreshold + morphAlpha + useSkeleton, and the scales of packed values
	CUniformBufferFormat *morphFmt = new CUniformBufferFormat();
	morphFmt->Name = "NlMorph";
	morphFmt->push("morphThreshold", CUniformBufferFormat::SInt, 1);
	morphFmt->push("morphAlpha", CUniformBufferFormat::Float, 1);
	morphFmt->push("useSkeleton", CUniformBufferFormat::SInt, 1);
	morphFmt->push("positionScale", CUniformBufferFormat::Float, 1);
	morphFmt->push("uvScale", CUniformBufferFormat::Float, 1);
	morphFmt->push("morphNormalScale", CUniformBufferFormat::Float, 1);
	morphFmt->push("morphWeightScale", CUniformBufferFormat::Float, 1);
	src->UniformBufferFormats[UBBindingVertexProgram] = morphFmt;

	// NlSkeleton UBO at skeleton binding: bones
	CUniformBufferFormat *skelFmt = new CUniformBufferFormat();
	skelFmt->Name = "NlSkeleton";
	skelFmt->push("bones", CUniformBufferFormat::FloatVec4, NL3D_GPU_SKIN_MAX_BONES * 3);
	src->UniformBufferFormats[UBBindingSkeleton] = skelFmt;

	vp->addSource(src);

	s_GPUSkinInsertVP = vp;
	return vp;
}

// Simple insert VP: bone skinning only (no MRM geomorph, no morph UBO).
// Used by CMeshGeom which has no MRM/LOD.
static const char *s_GPUSkinSimpleInsertGLSL =
	"void nlPreTransform(inout vec4 pos, inout vec3 norm, inout vec4 tc0, inout vec4 tangent)\n"
	"{\n"
	"    ivec4 boneIdx = ivec4(vpaletteSkin);\n"
	"    vec4 boneWgt = vweight;\n"
	"\n"
	"    // Weighted bone skinning (3 row-vectors per bone)\n"
	"    vec3 skinnedPos = vec3(0.0);\n"
	"    vec3 skinnedNorm = vec3(0.0);\n"
	"    vec3 skinnedTan = vec3(0.0);\n"
	"    vec4 p = vec4(pos.xyz, 1.0);\n"
	"    for (int i = 0; i < 4; i++) {\n"
	"        float w = boneWgt[i];\n"
	"        if (w <= 0.0) continue;\n"
	"        int b = boneIdx[i] * 3;\n"
	"        vec4 row0 = bones[b];\n"
	"        vec4 row1 = bones[b+1];\n"
	"        vec4 row2 = bones[b+2];\n"
	"        skinnedPos += w * vec3(dot(row0, p), dot(row1, p), dot(row2, p));\n"
	"        skinnedNorm += w * vec3(dot(row0.xyz, norm), dot(row1.xyz, norm), dot(row2.xyz, norm));\n"
	"        skinnedTan += w * vec3(dot(row0.xyz, tangent.xyz), dot(row1.xyz, tangent.xyz), dot(row2.xyz, tangent.xyz));\n"
	"    }\n"
	"    pos = vec4(skinnedPos, 1.0);\n"
	"    norm = normalize(skinnedNorm);\n"
	"    tangent = vec4(normalize(skinnedTan), tangent.w);\n"
	"}\n";

static CVertexProgram *s_GPUSkinSimpleInsertVP = nullptr;

CVertexProgram *getGPUSkinSimpleInsertVP()
{
	if (s_GPUSkinSimpleInsertVP)
		return s_GPUSkinSimpleInsertVP;

	CVertexProgram *vp = new CVertexProgram();
	IProgram::CSource *src = new IProgram::CSource();
	src->Profile = IProgram::glsl3vi;
	src->DisplayName = "GPU Skinning Simple Insert";
	src->setSource(s_GPUSkinSimpleInsertGLSL);

	// Only NlSkeleton UBO at skeleton binding: bones
	CUniformBufferFormat *skelFmt = new CUniformBufferFormat();
	skelFmt->Name = "NlSkeleton";
	skelFmt->push("bones", CUniformBufferFormat::FloatVec4, NL3D_GPU_SKIN_MAX_BONES * 3);
	src->UniformBufferFormats[UBBindingSkeleton] = skelFmt;

	vp->addSource(src);

	s_GPUSkinSimpleInsertVP = vp;
	return vp;
}

// Singleton bone UBO
static NLMISC::CSmartPtr<CUniformBuffer> s_BoneUB;

CUniformBuffer *getGPUSkinBoneUBO()
{
	if (!s_BoneUB)
	{
		s_BoneUB = new CUniformBuffer();
		s_BoneUB->Format.Name = "NlSkeleton";
		s_BoneUB->Format.push("bones", CUniformBufferFormat::FloatVec4, NL3D_GPU_SKIN_MAX_BONES * 3);
		s_BoneUB->UsageHint = CUniformBuffer::StreamDraw;
	}
	return s_BoneUB;
}

void fillGPUSkinBoneUBO(CUniformBuffer *ub, CSkeletonModel *skeleton)
{
	enum { EntryBones = 0 };

	uint numBones = (uint)skeleton->Bones.size();
	if (numBones > NL3D_GPU_SKIN_MAX_BONES)
		numBones = NL3D_GPU_SKIN_MAX_BONES;

	ub->lock();
	for (uint boneId = 0; boneId < numBones; boneId++)
	{
		const CMatrix &boneMat = skeleton->getActiveBoneSkinMatrix(boneId);
		const float *m = boneMat.get(); // column-major float[16]

		// Row 0: (m[0], m[4], m[8], m[12]) = (Xx, Xy, Xz, Tx)
		sint rowBase = ub->Format.offset(EntryBones, boneId * 3);
		ub->set(rowBase, m[0], m[4], m[8], m[12]);

		// Row 1: (m[1], m[5], m[9], m[13]) = (Yx, Yy, Yz, Ty)
		rowBase = ub->Format.offset(EntryBones, boneId * 3 + 1);
		ub->set(rowBase, m[1], m[5], m[9], m[13]);

		// Row 2: (m[2], m[6], m[10], m[14]) = (Zx, Zy, Zz, Tz)
		rowBase = ub->Format.offset(EntryBones, boneId * 3 + 2);
		ub->set(rowBase, m[2], m[6], m[10], m[14]);
	}
	ub->unlock();
}

// ***************************************************************************
void setGPUSkinMorphScales(CUniformBuffer *ub, const float scales[4])
{
	ub->set(ub->Format.offset(GPUSkinPositionScale), scales[0]);
	ub->set(ub->Format.offset(GPUSkinUVScale), scales[1]);
	ub->set(ub->Format.offset(GPUSkinMorphNormalScale), scales[2]);
	ub->set(ub->Format.offset(GPUSkinMorphWeightScale), scales[3]);
}

// ***************************************************************************
CGPUGeomorphLayout::CGPUGeomorphLayout()
    : m_NumWedges(0)
    , m_MorphStart(0)
    , m_Bad(false)
    , m_BadIndex(0)
{
}

void CGPUGeomorphLayout::init(uint32 numWedges, uint numLevels)
{
	m_NumWedges = numWedges;
	m_Geomorphs.clear();
	m_LevelGeomorphs.assign(numLevels, 0);
	m_FirstGeomorph.assign(numLevels, 0);
	m_DirectVertex.assign(numWedges, 0);
	m_DirectWedges.clear();
	m_MorphStart = 0;
	m_Bad = false;
	m_BadIndex = 0;
}

void CGPUGeomorphLayout::addGeomorphs(uint level, const std::vector<CMRMWedgeGeom> &geomorphs)
{
	m_FirstGeomorph[level] = (uint32)m_Geomorphs.size();
	m_LevelGeomorphs[level] = (uint32)geomorphs.size();
	for (uint g = 0; g < geomorphs.size(); g++)
	{
		if (!m_Bad && (geomorphs[g].Start >= m_NumWedges || geomorphs[g].End >= m_NumWedges))
		{
			m_Bad = true;
			m_BadIndex = std::max(geomorphs[g].Start, geomorphs[g].End);
		}
		m_Geomorphs.push_back(geomorphs[g]);
	}
}

void CGPUGeomorphLayout::addIndex(uint level, uint32 index)
{
	// a geomorph of the level, else a wedge read directly
	if (index < m_LevelGeomorphs[level])
		return;
	if (index >= m_NumWedges)
	{
		if (!m_Bad)
		{
			m_Bad = true;
			m_BadIndex = index;
		}
		return;
	}
	m_DirectVertex[index] = 1;
}

bool CGPUGeomorphLayout::finish(uint32 &badIndex)
{
	if (m_Bad)
	{
		badIndex = m_BadIndex;
		return false;
	}
	m_DirectWedges.clear();
	for (uint32 w = 0; w < m_NumWedges; w++)
	{
		if (m_DirectVertex[w])
		{
			m_DirectVertex[w] = (sint32)m_DirectWedges.size();
			m_DirectWedges.push_back(w);
		}
		else
		{
			m_DirectVertex[w] = -1;
		}
	}
	m_MorphStart = (uint32)m_DirectWedges.size();
	return true;
}

// Singleton morph UBO
static NLMISC::CSmartPtr<CUniformBuffer> s_MorphUB;

CUniformBuffer *getGPUSkinMorphUBO()
{
	if (!s_MorphUB)
	{
		s_MorphUB = new CUniformBuffer();
		s_MorphUB->Format.Name = "NlMorph";
		s_MorphUB->Format.push("morphThreshold", CUniformBufferFormat::SInt, 1);
		s_MorphUB->Format.push("morphAlpha", CUniformBufferFormat::Float, 1);
		s_MorphUB->Format.push("useSkeleton", CUniformBufferFormat::SInt, 1);
		s_MorphUB->Format.push("positionScale", CUniformBufferFormat::Float, 1);
		s_MorphUB->Format.push("uvScale", CUniformBufferFormat::Float, 1);
		s_MorphUB->Format.push("morphNormalScale", CUniformBufferFormat::Float, 1);
		s_MorphUB->Format.push("morphWeightScale", CUniformBufferFormat::Float, 1);
		s_MorphUB->UsageHint = CUniformBuffer::StreamDraw;
	}
	return s_MorphUB;
}

} // NL3D

/* end of file */
