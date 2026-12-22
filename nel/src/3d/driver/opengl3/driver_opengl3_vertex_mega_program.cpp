// NeL - MMORPG Framework <https://wiki.ryzom.dev/>
// Copyright (C) 2025  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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

/**
 * Megashader Vertex Program
 *
 * Split vs Fold Design:
 *
 *   SPLITS (separate shader variants — correspond to separate rendering passes):
 *   - fogOrPpl (on/off): Controls ecPos varying output needed by PP fog/PPL.
 *     fogOrPpl=0 for UI/sky (no fog, no PPL). fogOrPpl=1 for world geometry
 *     where fog and PPL are runtime-gated. Always separate passes. Free split.
 *   - Clip plane (none vs active): Requires static gl_ClipDistance[6] array,
 *     forces rasterizer to interpolate 6 extra floats per fragment. Only used
 *     during water reflection and R2 editor — always a separate pass. Free split.
 *   - tableUBO (on/off): When on, lights are read from a UBO with per-object
 *     indices and factors. When off, lights use individual pre-multiplied uniforms.
 *     Different uniform sets, so a separate variant avoids dead declarations.
 *
 *   Result: 8 VP variants — m_MegaVP[fogOrPpl][hwClip][tableUBO]
 *
 *   FOLDS (uniform-controlled branching — zero GPU cost):
 *   - VertexFormat: All 16 in attributes declared; unbound ones read GL default
 *     (0,0,0,1). nlVertexFormat bitmask uniform guards attribute usage.
 *   - Lighting on/off: Uniform bool, skip entire light block.
 *   - LightMode[8]: Uniform int per light slot; directional/point/spot/disabled.
 *     (non-table variant only)
 *   - TexGenMode[4]: Uniform int per stage; reflection/sphere/object/eye-linear.
 *   - Specular: Folded into lighting block.
 *   - VertexColorLighted: Uniform bool controlling vertex color * lighting.
 *   - Normalize: Always normalize — normalize() on unit vector is essentially
 *     free (rsqrt+mul).
 */

#include "stdopengl3.h"

#include <sstream>

#include "nel/3d/vertex_program.h"
#include "nel/3d/light.h"

#include "driver_opengl3.h"
#include "driver_opengl3_program.h"
#include "driver_opengl3_vertex_buffer.h"
#include "driver_opengl3_uniform_buffer.h"

namespace NL3D {
namespace NLDRIVERGL3 {

namespace /* anonymous */ {

// Packed accessors for light indices/factors in object UBO
static const char *s_LightIdxAccess[8] = {
	"nlLightIndices01.x", "nlLightIndices01.y", "nlLightIndices01.z", "nlLightIndices01.w",
	"nlLightIndices45.x", "nlLightIndices45.y", "nlLightIndices45.z", "nlLightIndices45.w"
};
static const char *s_LightFacAccess[8] = {
	"nlLightFactors01.x", "nlLightFactors01.y", "nlLightFactors01.z", "nlLightFactors01.w",
	"nlLightFactors45.x", "nlLightFactors45.y", "nlLightFactors45.z", "nlLightFactors45.w"
};
static const char *s_TexGenAccess[4] = {
	"nlTexGenMode.x", "nlTexGenMode.y", "nlTexGenMode.z", "nlTexGenMode.w"
};

} /* anonymous namespace */

void megaVPGenerate(std::string &result, bool fogOrPpl, bool hwClip, bool tableUBO, bool cameraUBO, bool objectUBO, bool materialUBO, bool linked, const char *insertSource)
{
	// Object UBO implies tableUBO and camera UBO
	if (objectUBO) { tableUBO = true; cameraUBO = true; }

	std::stringstream ss;
	if (linked)
	{
		ss << "#version 300 es" << std::endl;
		if (hwClip)
			ss << "#extension GL_EXT_clip_cull_distance : enable" << std::endl;
		ss << "precision highp float;" << std::endl;
		ss << "precision highp int;" << std::endl;
		ss << "// Megashader Vertex Program";
		ss << " (fogOrPpl=" << (int)fogOrPpl << ", hwClip=" << (int)hwClip << ", tableUBO=" << (int)tableUBO
		   << ", cameraUBO=" << (int)cameraUBO << ", objectUBO=" << (int)objectUBO
		   << ", materialUBO=" << (int)materialUBO << ", linked=" << (int)linked << ")" << std::endl;
	}
	else
	{
		ss << "// Megashader Vertex Program";
		ss << " (fogOrPpl=" << (int)fogOrPpl << ", hwClip=" << (int)hwClip << ", tableUBO=" << (int)tableUBO
		   << ", cameraUBO=" << (int)cameraUBO << ", objectUBO=" << (int)objectUBO
		   << ", materialUBO=" << (int)materialUBO << ", linked=" << (int)linked << ")" << std::endl;
		ss << std::endl;
		ss << "#version 330" << std::endl;
		ss << "#extension GL_ARB_separate_shader_objects : enable" << std::endl;
	}
	ss << std::endl;

	// gl_PerVertex output block (SSO-specific; 300 es has implicit gl_Position)
	if (!linked)
	{
		ss << "out gl_PerVertex" << std::endl;
		ss << "{" << std::endl;
		ss << "  vec4 gl_Position;" << std::endl;
		if (hwClip)
			ss << "  float gl_ClipDistance[6];" << std::endl;
		ss << "};" << std::endl;
		ss << std::endl;
	}

	// NlCamera UBO block is provided by GLSLCameraHeader
	// NlModel UBO block is provided by GLSLObjectHeader
	// NlMaterial UBO block is provided by GLSLMaterialHeader
	// (all prepended automatically by compileVertexProgram when respective flags are set).

	// Matrix uniforms (skip when object UBO provides them)
	if (!objectUBO)
	{
		ss << "uniform mat4 modelViewProjection;" << std::endl;
		ss << "uniform mat4 modelView;" << std::endl;
		ss << "uniform mat3 normalMatrix;" << std::endl;
	}
	if (!cameraUBO)
		ss << "uniform mat4 viewMatrix;" << std::endl;
	ss << std::endl;

	if (tableUBO)
	{
		// NlLightInfo struct and NlLightTable UBO block are provided by GLSLBuiltinHeader

		if (!objectUBO)
		{
			// Per-object light table uniforms
			for (int i = 0; i < NL_OPENGL3_MAX_LIGHT; ++i)
			{
				ss << "uniform int nlLightIndex" << i << ";" << std::endl;
				ss << "uniform float nlLightFactor" << i << ";" << std::endl;
			}
			ss << "uniform int nlAttenuationInFactors;" << std::endl;
		}
		if (!materialUBO)
		{
			ss << "uniform vec4 nlMaterialDiffuse;" << std::endl;
			ss << "uniform vec4 nlMaterialSpecular;" << std::endl;
			ss << "uniform float nlMaterialShininess;" << std::endl;
			if (objectUBO)
				ss << "uniform vec4 nlMaterialAmbient;" << std::endl;
		}
		if (!cameraUBO)
			ss << "uniform vec3 pzbCameraPos;" << std::endl;
		ss << std::endl;
	}
	else
	{
		// Per-light uniforms (all 8 lights, superset of all modes)
		// the diffuse of the material is in the colours of the lights, and its alpha here (see diffuseVertex.a)
		if (!materialUBO)
			ss << "uniform vec4 nlMaterialDiffuse;" << std::endl;
		for (int i = 0; i < NL_OPENGL3_MAX_LIGHT; ++i)
		{
			ss << "uniform vec3 light" << i << "DirOrPos;" << std::endl;
			ss << "uniform vec4 light" << i << "ColDiff;" << std::endl;
			ss << "uniform vec4 light" << i << "ColSpec;" << std::endl;
			ss << "uniform float light" << i << "Shininess;" << std::endl;
			ss << "uniform float light" << i << "ConstAttn;" << std::endl;
			ss << "uniform float light" << i << "LinAttn;" << std::endl;
			ss << "uniform float light" << i << "QuadAttn;" << std::endl;
			ss << "uniform vec3 light" << i << "SpotDir;" << std::endl;
			ss << "uniform float light" << i << "SpotCutoff;" << std::endl;
			ss << "uniform float light" << i << "SpotExp;" << std::endl;
		}
		ss << std::endl;
	}

	if (!objectUBO)
		ss << "uniform vec4 selfIllumination;" << std::endl;
	if (!materialUBO)
		ss << "uniform vec4 materialColor;" << std::endl;
	ss << std::endl;

	// TexGen uniforms (individual when no material UBO, otherwise in NlMaterial block)
	if (!materialUBO)
	{
		for (int i = 0; i < IDRV_MAT_MAXTEXTURES; ++i)
			ss << "uniform mat4 texMatrix" << i << ";" << std::endl;
	}
	// Specular texture matrix: from camera UBO when available, otherwise individual uniform
	if (!cameraUBO)
		ss << "uniform mat4 specularTexMtx;" << std::endl;
	ss << std::endl;

	// Clip plane uniforms (individual uniforms only when no camera UBO)
	if (hwClip && !cameraUBO)
	{
		for (int i = 0; i < 6; ++i)
			ss << "uniform vec4 clipPlane" << i << ";" << std::endl;
		ss << std::endl;
	}

	// Megashader control uniforms (skip those in object/material UBO)
	if (!objectUBO)
	{
		ss << "uniform int nlLighting;" << std::endl;
		for (int i = 0; i < IDRV_MAT_MAXTEXTURES; ++i)
			ss << "uniform int nlTexGenMode" << i << ";" << std::endl;
		ss << "uniform int nlVertexColorLighted;" << std::endl;
		ss << "uniform int nlVertexFormat;" << std::endl;
	}
	if (!tableUBO && !objectUBO)
	{
		for (int i = 0; i < NL_OPENGL3_MAX_LIGHT; ++i)
			ss << "uniform int nlLightMode" << i << ";" << std::endl;
	}
	if (hwClip && !cameraUBO)
		ss << "uniform int nlClipPlaneMask;" << std::endl;
	if (!objectUBO)
	{
		ss << "uniform int nlWorldSpaceNormal;" << std::endl;
		if (fogOrPpl)
		{
			ss << "uniform int nlWorldSpacePosition;" << std::endl;
			// VP light upload is shifted to slot 0, but we still need the count
			// to decide whether to split vertexColor for PPL vertex color correctness
			ss << "uniform int nlNumPerPixelLights;" << std::endl;
		}
		ss << "uniform ivec4 nlUVRouting;" << std::endl;
	}
	ss << std::endl;

	// Vertex format flag constants (matching g_VertexFlags / CVertexBuffer flags)
	ss << "const int NL_VP_NORMAL_FLAG       = " << CVertexBuffer::NormalFlag << ";" << std::endl;
	ss << "const int NL_VP_PRIMARY_COLOR_FLAG = " << CVertexBuffer::PrimaryColorFlag << ";" << std::endl;
	ss << "const int NL_VP_SECONDARY_COLOR_FLAG = " << CVertexBuffer::SecondaryColorFlag << ";" << std::endl;
	for (int i = 0; i < IDRV_MAT_MAXTEXTURES; ++i)
		ss << "const int NL_VP_TEXCOORD" << i << "_FLAG = " << (int)g_VertexFlags[TexCoord0 + i] << ";" << std::endl;
	ss << std::endl;

	// All 16 vertex inputs (unbound → GL default (0,0,0,1))
	for (int i = Position; i < NumOffsets; ++i)
		ss << "layout(location = " << i << ") in vec4 v" << g_AttribNames[i] << ";" << std::endl;
	ss << std::endl;

	// All varyings output unconditionally
	// layout(location) qualifiers required for SSO (glsl330v), not allowed for linked (glsl300esv)
	for (int i = Weight; i < NumOffsets; ++i)
	{
		if (i == PrimaryColor || i == SecondaryColor)
			continue;
		if (fogOrPpl && i == VaryingLocationVertexColor)
			continue; // Slot used by vertexColor
		if (fogOrPpl && i == VaryingLocationWorldPos)
			continue; // Slot used by worldPos
		if (!linked)
			ss << "layout(location = " << i << ") ";
		ss << "smooth out vec4 " << g_AttribNames[i] << ";" << std::endl;
	}
	if (fogOrPpl)
	{
		if (!linked)
			ss << "layout(location = " << VaryingLocationEcPos << ") ";
		ss << "smooth out vec4 ecPos;" << std::endl;
		if (!linked)
			ss << "layout(location = " << VaryingLocationVertexColor << ") ";
		ss << "smooth out vec4 vertexColor;" << std::endl;
		if (!linked)
			ss << "layout(location = " << VaryingLocationWorldPos << ") ";
		ss << "smooth out vec4 worldPos;" << std::endl;
	}
	if (!linked)
		ss << "layout(location = " << VaryingLocationDiffuseColor << ") ";
	ss << "smooth out vec4 diffuseColor;" << std::endl;
	if (!linked)
		ss << "layout(location = " << VaryingLocationSpecularColor << ") ";
	ss << "smooth out vec4 specularColor;" << std::endl;
	ss << std::endl;

	// VP insert source: UBO declaration + nlPreTransform function
	if (insertSource)
	{
		ss << "// --- VP Insert ---" << std::endl;
		ss << insertSource << std::endl;
		ss << "// --- End VP Insert ---" << std::endl;
		ss << std::endl;
	}

	// Light computation function (handles all modes via switch). The ambient of the light (colAmb) is attenuated
	// with it by distance and cone, as the fixed function lighting does, not by the angle
	ss << "void computeLight(int lightMode, vec3 dirOrPos, vec4 colDiff, vec4 colSpec, vec3 colAmb, float shininess," << std::endl;
	ss << "                   float constAttn, float linAttn, float quadAttn," << std::endl;
	ss << "                   vec3 spotDir, float spotCutoff, float spotExp," << std::endl;
	ss << "                   vec3 normal3, vec3 ecPos3, vec3 eyeDir," << std::endl;
	ss << "                   inout vec4 lightDiffuse, inout vec4 lightSpecular, inout vec3 lightAmbient)" << std::endl;
	ss << "{" << std::endl;
	ss << "  if (lightMode < 0) return;" << std::endl;
	ss << std::endl;
	ss << "  vec3 lightDir;" << std::endl;
	ss << "  float attnFactor = 1.0;" << std::endl;
	ss << std::endl;
	ss << "  if (lightMode == " << (int)CLight::DirectionalLight << ") {" << std::endl;
	ss << "    lightDir = normalize(mat3(viewMatrix) * dirOrPos);" << std::endl;
	ss << "  } else {" << std::endl;
	ss << "    // Point or spot light" << std::endl;
	ss << "    vec4 lightPos4 = viewMatrix * vec4(dirOrPos, 1.0);" << std::endl;
	ss << "    vec3 lightPos = lightPos4.xyz / lightPos4.w;" << std::endl;
	ss << "    vec3 lightVec = lightPos - ecPos3;" << std::endl;
	ss << "    float lightDistance = length(lightVec);" << std::endl;
	ss << "    lightDir = lightVec / lightDistance;" << std::endl;
	ss << "    float attenuation = constAttn + linAttn * lightDistance + quadAttn * lightDistance * lightDistance;" << std::endl;
	ss << "    attnFactor = 1.0 / attenuation;" << std::endl;
	ss << "    if (lightMode == " << (int)CLight::SpotLight << ") {" << std::endl;
	ss << "      vec3 spotDirView = normalize(mat3(viewMatrix) * spotDir);" << std::endl;
	ss << "      float spotDot = dot(-lightDir, spotDirView);" << std::endl;
	// the spot factor of fixed-function OpenGL, max(dot, 0) ^ exponent: a cone wider than a half space has
	// cosines below zero, which pow is undefined for, and pow(0, 0) is undefined too: an exponent of 0 is no
	// falloff, 1 in the cone
	ss << "      attnFactor *= (spotDot >= spotCutoff) ? (spotExp > 0.0 ? pow(max(spotDot, 0.0), spotExp) : 1.0) : 0.0;" << std::endl;
	ss << "    }" << std::endl;
	ss << "  }" << std::endl;
	ss << std::endl;
	ss << "  lightAmbient += attnFactor * colAmb;" << std::endl;
	ss << "  float diffAngle = max(0.0, dot(lightDir, normal3));" << std::endl;
	ss << "  lightDiffuse += diffAngle * attnFactor * colDiff;" << std::endl;
	ss << std::endl;
	ss << "  vec3 halfVector = normalize(lightDir + eyeDir);" << std::endl;
	ss << "  float specAngle = max(0.0, dot(normal3, halfVector));" << std::endl;
	ss << "  float specPow = diffAngle > 0.0 ? pow(specAngle, shininess) : 0.0; // GL1.x LIT: no specular when surface faces away from light" << std::endl;
	ss << "  lightSpecular += specPow * attnFactor * colSpec;" << std::endl;
	ss << "}" << std::endl;
	ss << std::endl;

	// Main function
	ss << "void main(void)" << std::endl;
	ss << "{" << std::endl;

	// Local variables for insert pre-transform hook
	ss << "  vec4 nlPos = v" << g_AttribNames[Position] << ";" << std::endl;
	ss << "  vec3 nlNorm = v" << g_AttribNames[Normal] << ".xyz;" << std::endl;
	ss << "  vec4 nlTC0 = v" << g_AttribNames[TexCoord0] << ";" << std::endl;
	ss << "  vec4 nlTangent = v" << g_AttribNames[Tangent] << ";" << std::endl;
	if (insertSource)
		ss << "  nlPreTransform(nlPos, nlNorm, nlTC0, nlTangent);" << std::endl;
	ss << std::endl;

	ss << "  gl_Position = modelViewProjection * nlPos;" << std::endl;
	// OpenGL ES takes the size of a point from the vertex program alone, undefined when it writes none (ANGLE then draws
	// no point, and the one-point occlusion test of a flare passed no sample). A desktop context takes it from its state,
	// 1, unless GL_PROGRAM_POINT_SIZE is on, which the driver never turns on: the same size.
	if (linked)
		ss << "  gl_PointSize = 1.0;" << std::endl;
	ss << std::endl;

	// Eye-space position (always needed: lighting, texgen, clip, fog)
	ss << "  vec4 ecPos4 = modelView * nlPos;" << std::endl;
	if (fogOrPpl)
	{
		ss << "  ecPos = ecPos4;" << std::endl;
		ss << "  if (nlWorldSpacePosition != 0)" << std::endl;
		ss << "    worldPos = vec4(transpose(mat3(viewMatrix)) * (ecPos4.xyz - viewMatrix[3].xyz * ecPos4.w), ecPos4.w);" << std::endl;
		ss << "  else" << std::endl;
		ss << "    worldPos = vec4(0.0);" << std::endl;
		// Default vertexColor to identity; overwritten when VertexColorLighted + PPL
		ss << "  vertexColor = vec4(1.0);" << std::endl;
	}
	ss << std::endl;

	// UV routing: build local array of VB texcoord inputs for indexed access
	ss << "  vec4 vtc[" << IDRV_MAT_MAXTEXTURES << "];" << std::endl;
	ss << "  vtc[0] = nlTC0;" << std::endl;
	for (int i = 1; i < IDRV_MAT_MAXTEXTURES; ++i)
		ss << "  vtc[" << i << "] = v" << g_AttribNames[TexCoord0 + i] << ";" << std::endl;
	ss << std::endl;

	// Pass through all varyings (always normalize normals, output world-space normal)
	for (int i = Weight; i < NumOffsets; ++i)
	{
		if (i == PrimaryColor || i == SecondaryColor)
			continue;
		if (fogOrPpl && i == VaryingLocationVertexColor)
			continue; // Slot used by vertexColor
		if (fogOrPpl && i == VaryingLocationWorldPos)
			continue; // Slot used by worldPos
		if (i == Normal)
		{
			ss << "  if ((nlVertexFormat & NL_VP_NORMAL_FLAG) != 0) {" << std::endl;
			ss << "    if (nlWorldSpaceNormal != 0)" << std::endl;
			// World-space normal: eye-space via normalMatrix, then undo view rotation
			ss << "      " << g_AttribNames[i] << " = vec4(transpose(mat3(viewMatrix)) * normalize(normalMatrix * nlNorm), 0.0);" << std::endl;
			ss << "    else" << std::endl;
			ss << "      " << g_AttribNames[i] << " = vec4(normalize(nlNorm), 0.0);" << std::endl;
			ss << "  } else" << std::endl;
			ss << "    " << g_AttribNames[i] << " = vec4(0.0, 0.0, 0.0, 0.0);" << std::endl;
		}
		else if (i == Tangent)
			ss << "  " << g_AttribNames[i] << " = nlTangent;" << std::endl;
		else if (i >= TexCoord0 && i <= TexCoord3)
			ss << "  " << g_AttribNames[i] << " = texMatrix" << (i - TexCoord0) << " * vtc[nlUVRouting[" << (i - TexCoord0) << "]];" << std::endl;
		else
			ss << "  " << g_AttribNames[i] << " = v" << g_AttribNames[i] << ";" << std::endl;
	}
	ss << std::endl;

	// Lighting
	ss << "  vec4 diffuseVertex;" << std::endl;
	ss << "  vec4 specularVertex = vec4(0.0);" << std::endl;
	// A lit vertex is lit whether it has a normal or not: without one its normal is zero, and only the emissive and
	// ambient terms remain, as Direct3D does (legacy OpenGL lights it with its current normal, (0, 0, 1)). The passes of
	// the LightMap shader are lit this way, with the lightmap's ambient as emissive: lighting the vertices without
	// normals as unlit ones added the material colour to the lightmaps.
	ss << "  bool doLighting = (nlLighting != 0);" << std::endl;
	ss << std::endl;

	ss << "  if (doLighting) {" << std::endl;
	ss << "    vec3 normal3 = ((nlVertexFormat & NL_VP_NORMAL_FLAG) != 0) ? normalize(normalMatrix * nlNorm) : vec3(0.0);" << std::endl;
	ss << "    vec3 ecPos3 = ecPos4.xyz / ecPos4.w;" << std::endl;
	ss << "    vec3 eyeDir = normalize(-ecPos3);" << std::endl;
	ss << "    diffuseVertex = vec4(0.0);" << std::endl;
	ss << "    specularVertex = vec4(0.0);" << std::endl;
	ss << "    vec3 ambientVertex = vec3(0.0);" << std::endl;

	// When materialUBO is active, compute effective diffuse from UBO members
	if (materialUBO)
	{
		ss << "    vec4 effectiveDiffuse = (nlVertexColorLighted != 0) ? vec4(1.0) : materialDiffuse;" << std::endl;
	}

	if (tableUBO)
	{
		// Material properties: from UBO or individual uniforms
		const char *matDiffStr = materialUBO ? "effectiveDiffuse" : "nlMaterialDiffuse";
		const char *matSpecStr = materialUBO ? "materialSpecular" : "nlMaterialSpecular";
		const char *matShinStr = materialUBO ? "materialShininess" : "nlMaterialShininess";

		// The factors may hold the attenuation of the point and spot lights by distance and cone
		// (models without local attenuation): then they are lit as point lights without attenuation
		ss << "    bool attInFactors = nlAttenuationInFactors != 0;" << std::endl;

		// Unrolled light table lookups
		// objectUBO: VP and PP share UBO slots, guard with nlNumPerPixelLights
		// !objectUBO: upload path shifts VP lights to slot 0, no guard needed
		for (int i = 0; i < NL_OPENGL3_MAX_LIGHT; ++i)
		{
			// Light index/factor accessor: packed from UBO or individual uniforms
			const char *idxAccess = objectUBO ? s_LightIdxAccess[i] : nullptr;
			const char *facAccess = objectUBO ? s_LightFacAccess[i] : nullptr;

			if (objectUBO)
				ss << "    if (" << i << " >= nlNumPerPixelLights) {" << std::endl;
			ss << "    {" << std::endl;
			if (objectUBO)
				ss << "      int idx = " << idxAccess << ";" << std::endl;
			else
				ss << "      int idx = nlLightIndex" << i << ";" << std::endl;
			ss << "      if (idx >= 0) {" << std::endl;
			ss << "        NlLightInfo li = nlLights[idx];" << std::endl;
			if (objectUBO)
				ss << "        float factor = " << facAccess << ";" << std::endl;
			else
				ss << "        float factor = nlLightFactor" << i << ";" << std::endl;
			ss << "        vec3 adjDirOrPos;" << std::endl;
			ss << "        if (li.mode == " << (int)CLight::DirectionalLight << ")" << std::endl;
			ss << "          adjDirOrPos = -li.dirOrPos;" << std::endl;
			ss << "        else" << std::endl;
			ss << "          adjDirOrPos = li.dirOrPos - pzbCameraPos;" << std::endl;
			ss << "        int mode = li.mode;" << std::endl;
			ss << "        vec3 attn = vec3(li.constAttn, li.linAttn, li.quadAttn);" << std::endl;
			ss << "        if (attInFactors && mode != " << (int)CLight::DirectionalLight << ") {" << std::endl;
			ss << "          mode = " << (int)CLight::PointLight << ";" << std::endl;
			ss << "          attn = vec3(1.0, 0.0, 0.0);" << std::endl;
			ss << "        }" << std::endl;
			// The ambient of a point or spot light after the first slot, which the object block leaves out of the
			// self illumination (uploadObjectUBO)
			if (objectUBO && i > 0)
				ss << "        vec3 ambient = (mode != " << (int)CLight::DirectionalLight << ") ? li.ambient.rgb * factor : vec3(0.0);" << std::endl;
			else
				ss << "        vec3 ambient = vec3(0.0);" << std::endl;
			ss << "        computeLight(mode, adjDirOrPos," << std::endl;
			ss << "          li.diffuse * factor * " << matDiffStr << "," << std::endl;
			ss << "          li.specular * factor * " << matSpecStr << "," << std::endl;
			ss << "          ambient," << std::endl;
			ss << "          " << matShinStr << "," << std::endl;
			ss << "          attn.x, attn.y, attn.z," << std::endl;
			ss << "          li.spotDir, li.spotCutoff, li.spotExp," << std::endl;
			ss << "          normal3, ecPos3, eyeDir, diffuseVertex, specularVertex, ambientVertex);" << std::endl;
			ss << "      }" << std::endl;
			ss << "    }" << std::endl;
			if (objectUBO)
				ss << "    }" << std::endl;
		}
	}
	else
	{
		// Unrolled 8-light calls with individual uniforms
		// Upload path shifts VP lights to slot 0, no guard needed
		for (int i = 0; i < NL_OPENGL3_MAX_LIGHT; ++i)
		{
			// clang-format off
			ss << "    computeLight(nlLightMode" << i
				<< ", light" << i << "DirOrPos"
				<< ", light" << i << "ColDiff"
				<< ", light" << i << "ColSpec"
				<< ", vec3(0.0)"
				<< ", light" << i << "Shininess"
				<< ", light" << i << "ConstAttn"
				<< ", light" << i << "LinAttn"
				<< ", light" << i << "QuadAttn"
				<< ", light" << i << "SpotDir"
				<< ", light" << i << "SpotCutoff"
				<< ", light" << i << "SpotExp"
				<< ", normal3, ecPos3, eyeDir, diffuseVertex, specularVertex, ambientVertex);" << std::endl;
			// clang-format on
		}
	}

	// The alpha of a lit vertex is the alpha of the diffuse of its material, its opacity (CMaterial::setOpacity), as the
	// fixed function lighting of legacy OpenGL and Direct3D gives it. With VertexColorLighted the diffuse of the material
	// is the vertex colour, its alpha included (below), and the diffuse here is white (effectiveDiffuse, and the
	// uniform the CPU sets white then). The passes of a lightmap have a white diffuse of alpha 1.
	ss << "    diffuseVertex.a = " << (materialUBO ? "effectiveDiffuse.a" : "nlMaterialDiffuse.a") << ";" << std::endl;
	ss << "    specularVertex.a = 1.0;" << std::endl;
	ss << std::endl;

	// A lit vertex with its colour (VertexColorLighted) has that colour as the diffuse of its material, and only as
	// that: the diffuse of the lights is multiplied by it, the ambient, emissive and specular terms keep the colours
	// of the material, as the fixed function lighting with glColorMaterial(GL_FRONT_AND_BACK, GL_DIFFUSE) of legacy
	// OpenGL and D3DRS_DIFFUSEMATERIALSOURCE = D3DMCS_COLOR1 of Direct3D (its other sources stay D3DMCS_MATERIAL) do.
	// Its alpha is the one of the vertex colour. With per-pixel lights, the pixel program multiplies their diffuse
	// by the vertex colour too (vertexColor). The secondary colour of a lit vertex is not used.
	if (fogOrPpl)
	{
		ss << "    if ((nlVertexFormat & NL_VP_PRIMARY_COLOR_FLAG) != 0 && nlVertexColorLighted != 0) {" << std::endl;
		ss << "      diffuseVertex = diffuseVertex * vprimaryColor;" << std::endl;
		ss << "      if (nlNumPerPixelLights > 0)" << std::endl;
		ss << "        vertexColor = vprimaryColor;" << std::endl;
		ss << "    }" << std::endl;
	}
	else
	{
		ss << "    if ((nlVertexFormat & NL_VP_PRIMARY_COLOR_FLAG) != 0 && nlVertexColorLighted != 0)" << std::endl;
		ss << "      diffuseVertex = diffuseVertex * vprimaryColor;" << std::endl;
	}
	// When lighting && !VertexColorLighted: vprimaryColor is ignored (matDiffuse pre-multiplied on CPU)

	// The ambient of the point and spot lights, times the ambient of the material (selfIllumination.w is 0 in the
	// passes of a lightmap, which have a self illumination of their own)
	if (objectUBO)
	{
		ss << "    diffuseVertex.rgb += ambientVertex * " << (materialUBO ? "materialAmbient" : "nlMaterialAmbient") << ".rgb * selfIllumination.w;"
		   << std::endl;
	}

	// The emissive and the ambient summed on the CPU, times the ambient of the material
	ss << "    diffuseVertex.rgb = diffuseVertex.rgb + selfIllumination.rgb;" << std::endl;
	ss << std::endl;

	// Unlit: the vertex color replaces the material color; the secondary color of the vertices is not added (legacy
	// OpenGL never enables the color sum, Direct3D leaves the specular of unlit materials off)
	ss << "  } else {" << std::endl;
	ss << "    if ((nlVertexFormat & NL_VP_PRIMARY_COLOR_FLAG) != 0)" << std::endl;
	ss << "      diffuseVertex = vprimaryColor;" << std::endl;
	ss << "    else" << std::endl;
	ss << "      diffuseVertex = materialColor;" << std::endl;
	ss << "  }" << std::endl;
	ss << std::endl;

	// Combine diffuse (clamp before texture), specular passed separately (added post-texture in PP)
	ss << "  diffuseColor = clamp(diffuseVertex, 0.0, 1.0);" << std::endl;
	ss << "  specularColor = clamp(vec4(specularVertex.rgb * specularVertex.a, 0.0), 0.0, 1.0);" << std::endl;
	ss << std::endl;

	// The eye space of the texture coordinate generation is OpenGL's (x right, y up, z towards the viewer), in which
	// the fixed-function texgen of legacy OpenGL works and for which the cube maps are made (their faces are uploaded in
	// that basis): ecPos4 and normalMatrix are in the view space of NeL (z up), which _ChangeBasis takes to it.
	ss << "  vec4 ecPosGL = vec4(ecPos4.x, ecPos4.z, -ecPos4.y, ecPos4.w);" << std::endl;
	// Compute reflection vector for texgen (shared by reflection/sphere stages)
	ss << "  vec3 refl_r;" << std::endl;
	ss << "  if ((nlVertexFormat & NL_VP_NORMAL_FLAG) != 0) {" << std::endl;
	ss << "    vec3 refl_n = normalize(normalMatrix * nlNorm);" << std::endl;
	ss << "    vec3 refl_u = normalize(ecPos4.xyz);" << std::endl;
	ss << "    refl_r = reflect(refl_u, refl_n);" << std::endl;
	ss << "    refl_r = vec3(refl_r.x, refl_r.z, -refl_r.y);" << std::endl;
	ss << "  } else {" << std::endl;
	ss << "    refl_r = vec3(0.0, 0.0, -1.0);" << std::endl;
	ss << "  }" << std::endl;
	ss << std::endl;

	// TexGen (unrolled per stage, uniform-switched)
	for (int i = 0; i < IDRV_MAT_MAXTEXTURES; ++i)
	{
		// TexGen mode accessor: packed from UBO or individual uniforms
		const char *tgmAccess = objectUBO ? s_TexGenAccess[i] : nullptr;

		if (objectUBO)
			ss << "  if (" << tgmAccess << " == " << TexGenObjectLinear << ")" << std::endl;
		else
			ss << "  if (nlTexGenMode" << i << " == " << TexGenObjectLinear << ")" << std::endl;
		ss << "    texCoord" << i << " = texMatrix" << i << " * nlPos;" << std::endl;
		if (objectUBO)
			ss << "  else if (" << tgmAccess << " == " << TexGenEyeLinear << ")" << std::endl;
		else
			ss << "  else if (nlTexGenMode" << i << " == " << TexGenEyeLinear << ")" << std::endl;
		ss << "    texCoord" << i << " = texMatrix" << i << " * ecPosGL;" << std::endl;
		if (objectUBO)
			ss << "  else if (" << tgmAccess << " == " << TexGenReflectionMap << ")" << std::endl;
		else
			ss << "  else if (nlTexGenMode" << i << " == " << TexGenReflectionMap << ")" << std::endl;
		// from the eye space to the world, then the texture matrix of the stage (Direct3D's order; identity unless a
		// Normal material has a user matrix on the stage), with w = 1 as the fixed-function texgen
		ss << "    texCoord" << i << " = texMatrix" << i << " * (specularTexMtx * vec4(refl_r, 1.0));" << std::endl;
		if (objectUBO)
			ss << "  else if (" << tgmAccess << " == " << TexGenSphereMap << ") {" << std::endl;
		else
			ss << "  else if (nlTexGenMode" << i << " == " << TexGenSphereMap << ") {" << std::endl;
		ss << "    float refl_m = 2.0 * sqrt(refl_r.x * refl_r.x + refl_r.y * refl_r.y + (refl_r.z + 1.0) * (refl_r.z + 1.0));" << std::endl;
		ss << "    texCoord" << i << " = texMatrix" << i << " * vec4(refl_r.x / refl_m + 0.5, refl_r.y / refl_m + 0.5, 0.0, 1.0);" << std::endl;
		ss << "  }" << std::endl;
		ss << "  // else: texCoord" << i << " already set from vertex attribute passthrough" << std::endl;
		ss << std::endl;
	}

	// HW clip planes (gl_ClipDistance)
	if (hwClip)
	{
		for (int i = 0; i < 6; ++i)
		{
			ss << "  if ((nlClipPlaneMask & " << (1 << i) << ") != 0)" << std::endl;
			ss << "    gl_ClipDistance[" << i << "] = dot(clipPlane" << i << ", ecPos4);" << std::endl;
			ss << "  else" << std::endl;
			ss << "    gl_ClipDistance[" << i << "] = 1.0;" << std::endl;
		}
	}

	ss << "}" << std::endl;

	result = ss.str();
}

bool CDriverGL3::initMegaVertexPrograms()
{
	// Determine which UBO/ppClip splits are active at init time
	int activeTableUBO = (m_UseMegaLightTableUBO || m_UseMegaObjectUBO) ? 1 : 0;
	int activeCameraUBO = (m_UseMegaCameraUBO || m_UseMegaObjectUBO) ? 1 : 0;
	int activeObjectUBO = m_UseMegaObjectUBO ? 1 : 0;
	int activeMaterialUBO = m_UseMegaMaterialUBO ? 1 : 0;

#ifdef __EMSCRIPTEN__
	{
		int vpCount = 0;
		for (int linked = 0; linked < 2; ++linked)
		{
			if (!linked && !m_SupportSSO) continue;
			if (linked && !m_LinkedMegaShaders) continue;
			for (int fogOrPpl = 0; fogOrPpl < 2; ++fogOrPpl)
			for (int hwClip = 0; hwClip < 2; ++hwClip)
			for (int tableUBO = 0; tableUBO < 2; ++tableUBO)
			for (int cameraUBO = 0; cameraUBO < 2; ++cameraUBO)
			for (int objectUBO = 0; objectUBO < 2; ++objectUBO)
			for (int materialUBO = 0; materialUBO < 2; ++materialUBO)
			{
				if (objectUBO && (!tableUBO || !cameraUBO)) continue;
				if (linked && (!tableUBO || !cameraUBO || !objectUBO || !materialUBO)) continue;
				if (linked && hwClip && m_PPClipPlanes) continue;
				if (!m_BuildUnusedPrograms)
				{
					if (hwClip && m_PPClipPlanes) continue;
					if (!linked && (tableUBO != activeTableUBO || cameraUBO != activeCameraUBO || objectUBO != activeObjectUBO || materialUBO != activeMaterialUBO)) continue;
				}
				vpCount++;
			}
		}
		EM_ASM({ window.nlBeginTask('Compiling vertex shaders', $0); }, vpCount);
	}
#endif

	for (int linked = 0; linked < 2; ++linked)
	{
		if (!linked && !m_SupportSSO) continue; // Skip unlinked if no SSO support

		// Skip linked variants if linked mega shaders are not enabled
		if (linked && !m_LinkedMegaShaders) continue;

		for (int fogOrPpl = 0; fogOrPpl < 2; ++fogOrPpl)
		{
			for (int hwClip = 0; hwClip < 2; ++hwClip)
			{
				for (int tableUBO = 0; tableUBO < 2; ++tableUBO)
				{
					for (int cameraUBO = 0; cameraUBO < 2; ++cameraUBO)
					{
						for (int objectUBO = 0; objectUBO < 2; ++objectUBO)
						{
							for (int materialUBO = 0; materialUBO < 2; ++materialUBO)
							{
								// objectUBO implies tableUBO and cameraUBO
								if (objectUBO && (!tableUBO || !cameraUBO))
									continue;

								// Linked programs are always fully UBO-backed: a variant with other
								// uniforms cannot be one (compileProgram refuses it)
								if (linked && (!tableUBO || !cameraUBO || !objectUBO || !materialUBO))
									continue;
								// An OpenGL ES 3.00 shader has no clip distances on a context that
								// clips in the pixel programs (see setupDisplay)
								if (linked && hwClip && m_PPClipPlanes)
									continue;

								// Skip variants that won't be selected at runtime, unless all are
								// built (IDriver::DiagnosticAllPrograms)
								// m_PPClipPlanes zeroes ClipPlaneMask on VP, so hwClip=1 is never selected
								const bool used = !(hwClip && m_PPClipPlanes)
								    && (linked || (tableUBO == activeTableUBO && cameraUBO == activeCameraUBO && objectUBO == activeObjectUBO && materialUBO == activeMaterialUBO));
								if (!used && !m_BuildUnusedPrograms)
									continue;

								std::string result;
								megaVPGenerate(result, fogOrPpl != 0, hwClip != 0, tableUBO != 0, cameraUBO != 0, objectUBO != 0, materialUBO != 0, linked != 0);

								CVertexProgram *vp = new CVertexProgram();
								IProgram::CSource *src = new IProgram::CSource();
								src->Profile = linked ? IProgram::glsl300esv : IProgram::glsl330v;
								src->DisplayName = NLMISC::toString("Mega VP (linked=%d, fogOrPpl=%d, hwClip=%d, tableUBO=%d, cam=%d, obj=%d, mat=%d)", linked, fogOrPpl, hwClip, tableUBO, cameraUBO, objectUBO, materialUBO);
								src->Features.UsesLightTableUBO = (tableUBO != 0);
								src->Features.UsesCameraUBO = (cameraUBO != 0);
								src->Features.UsesObjectUBO = (objectUBO != 0);
								src->Features.UsesMaterialUBO = (materialUBO != 0);
								src->setSource(result);
								vp->addSource(src);

								nldebug("GL3: Compile '%s'", src->DisplayName.c_str());

								m_LastProgramError.clear();
								// IDriver::DiagnosticFailCombinedVertexProgram: the first variant this context
								// selects fails, as if its compiler refused it
								const bool madeToFail = used && (m_Diagnostics & DiagnosticFailCombinedVertexProgram) != 0;
								if (madeToFail)
									m_LastProgramError = "made to fail by the diagnostics of the driver (IDriver::DiagnosticFailCombinedVertexProgram)";
								if (madeToFail || !compileVertexProgram(vp, true))
								{
									if (!used)
									{
										nlwarning("GL3: Mega VP compilation failed (%s), a variant this context never selects: left out", src->DisplayName.c_str());
										delete vp;
										continue;
									}
									m_CombinedProgramName = src->DisplayName;
									m_CombinedProgramError = m_LastProgramError.empty() ? (src->DisplayName + " was refused before it was compiled (see the log above)") : m_LastProgramError;
									delete vp;
									return false;
								}
#ifdef __EMSCRIPTEN__
								EM_ASM({ window.nlStepTask('Compiling vertex shaders'); });
								emscripten_sleep(0); // Yield to browser to prevent WebGL context timeout
#endif

								m_MegaVP[linked][fogOrPpl][hwClip][tableUBO][cameraUBO][objectUBO][materialUBO] = vp;
							}
						}
					}
				}
			}
		}
	}
	return true;
}

bool CDriverGL3::setupMegaVertexProgram()
{
	// Note: touchVertexFormatVP() already called by setupBuiltinVertexProgram()

	nlassert(!m_UserVertexProgram); // See setupBuiltinVertexProgram

	m_VPSpecularOutput = true; // Mega VP always outputs specularColor

	// Mega VP outputs world-space normal when requested by PP
	m_VPNormalOutput = false;
	if (m_UserPixelProgram)
		m_VPNormalOutput = m_UserPixelProgram->features().InputsWorldSpaceNormal;

	// Mega VP outputs world-space position when requested by PP
	m_VPWorldSpacePositionOutput = false;
	if (m_UserPixelProgram)
		m_VPWorldSpacePositionOutput = m_UserPixelProgram->features().InputsWorldSpacePosition;

	// Activate PPL only if the paired PP supports it
	// (m_VPBuiltinCurrent.NumPerPixelLights is the canonical value, set in setupBuiltinVertexProgram)
	bool pplActive = false;
	if (m_VPBuiltinCurrent.NumPerPixelLights > 0)
	{
		if (m_UserPixelProgram)
		{
			// User PP with object UBO: supports PPL dynamically
			if (m_UserPixelProgram->features().UsesObjectUBO)
				pplActive = true;
			// User PP without UBO: only if it statically requests world-space inputs
			else if (m_UserPixelProgram->features().InputsWorldSpacePosition
			      && m_UserPixelProgram->features().InputsWorldSpaceNormal)
				pplActive = true;
		}
		else
		{
			// Mega PP always supports PPL
			pplActive = true;
		}
	}
	if (pplActive)
	{
		m_VPWorldSpacePositionOutput = true;
		m_VPNormalOutput = true;
	}

	int fogOrPpl = (m_VPBuiltinCurrent.Fog || pplActive || m_VPBuiltinCurrent.PPClipPlane) ? 1 : 0;
	int hwClip = (m_VPBuiltinCurrent.ClipPlaneMask != 0) ? 1 : 0;
	int tableUBO = (m_UseMegaLightTableUBO || m_UseMegaObjectUBO) ? 1 : 0;
	int cameraUBO = (m_UseMegaCameraUBO || m_UseMegaObjectUBO) ? 1 : 0;
	int objectUBO = m_UseMegaObjectUBO ? 1 : 0;
	int materialUBO = m_UseMegaMaterialUBO ? 1 : 0;

	m_ProgramNoUniforms[VertexProgram] = false; // Mega VP always has uniforms
	m_ProgramNoBuiltinUniforms[VertexProgram] = false;
	m_ProgramOnlyUBOs[VertexProgram] = objectUBO && materialUBO;
	m_ProgramUsesLightTableUBO[VertexProgram] = tableUBO;
	m_ProgramUsesCameraUBO[VertexProgram] = cameraUBO;
	m_ProgramUsesObjectUBO[VertexProgram] = objectUBO;
	m_ProgramUsesMaterialUBO[VertexProgram] = materialUBO;

	// The separable variant: setupDisplay built every one the context selects, or refused the display
	CVertexProgram *vp = m_MegaVP[0][fogOrPpl][hwClip][tableUBO][cameraUBO][objectUBO][materialUBO];
	if (!vp)
	{
		warnMissingMegaProgram(NLMISC::toString("Mega VP (linked=0, fogOrPpl=%d, hwClip=%d, tableUBO=%d, cam=%d, obj=%d, mat=%d)",
		    fogOrPpl, hwClip, tableUBO, cameraUBO, objectUBO, materialUBO));
		return false;
	}

	if (!activeVertexProgram(vp, true))
		return false;

	setupMegaVPUniforms();
	return true;
}

void CDriverGL3::setupMegaVPUniforms()
{
	// All mega VP uniforms are uploaded by setupUniforms(VertexProgram).
}

} // NLDRIVERGL3
} // NL3D

/* end of file */
