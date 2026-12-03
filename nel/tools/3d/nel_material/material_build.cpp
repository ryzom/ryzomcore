/**
 * \file material_build.cpp
 * \brief See material_build.h.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 */

/*
 * Copyright (C) 2026 by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE. If not, see
 * <http://www.gnu.org/licenses/>.
 */

#include <nel/misc/types_nl.h>

#if defined(_MSC_VER) && _MSC_VER < 1900
#define snprintf _snprintf
#endif
#include "material_build.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include <nel/misc/common.h>
#include <nel/misc/path.h>
#include <nel/misc/rgba.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/texture_multi_file.h>
#include <nel/3d/texture_cube.h>

#include "material_catalogue.h"
#include "material_logic.h"

using namespace NLMISC;
using namespace NL3D;

namespace NLMTL {

// ---------------------------------------------------------------------------------------------
// UV matrices. The operations follow the modelling program's Matrix3 one for one (row vectors,
// post-multiplied transforms), in float, so that the exported texture matrices keep their bits.

CUVMatrix CUVMatrix::identity()
{
	CUVMatrix r;
	memset(r.m, 0, sizeof(r.m));
	r.m[0][0] = r.m[1][1] = r.m[2][2] = 1.0f;
	return r;
}

bool CUVMatrix::operator==(const CUVMatrix &o) const
{
	for (uint i = 0; i < 4; ++i)
		for (uint j = 0; j < 3; ++j)
			if (m[i][j] != o.m[i][j]) return false;
	return true;
}

static CUVMatrix mul(const CUVMatrix &a, const CUVMatrix &b)
{
	CUVMatrix r;
	for (int i = 0; i < 4; ++i)
	{
		for (int j = 0; j < 3; ++j)
		{
			r.m[i][j] = a.m[i][0] * b.m[0][j] + a.m[i][1] * b.m[1][j] + a.m[i][2] * b.m[2][j];
		}
	}
	r.m[3][0] += b.m[3][0];
	r.m[3][1] += b.m[3][1];
	r.m[3][2] += b.m[3][2];
	return r;
}

static CUVMatrix scaleMatrix(float sx, float sy, float sz)
{
	CUVMatrix r = CUVMatrix::identity();
	r.m[0][0] = sx;
	r.m[1][1] = sy;
	r.m[2][2] = sz;
	return r;
}

static CUVMatrix rotateXMatrix(float a)
{
	CUVMatrix r = CUVMatrix::identity();
	float c = cosf(a), s = sinf(a);
	r.m[1][1] = c;
	r.m[1][2] = s;
	r.m[2][1] = -s;
	r.m[2][2] = c;
	return r;
}

static CUVMatrix rotateYMatrix(float a)
{
	CUVMatrix r = CUVMatrix::identity();
	float c = cosf(a), s = sinf(a);
	r.m[0][0] = c;
	r.m[0][2] = -s;
	r.m[2][0] = s;
	r.m[2][2] = c;
	return r;
}

static CUVMatrix rotateZMatrix(float a)
{
	CUVMatrix r = CUVMatrix::identity();
	float c = cosf(a), s = sinf(a);
	r.m[0][0] = c;
	r.m[0][1] = s;
	r.m[1][0] = -s;
	r.m[1][1] = c;
	return r;
}

static CUVMatrix translateMatrix(float tx, float ty, float tz)
{
	CUVMatrix r = CUVMatrix::identity();
	r.m[3][0] = tx;
	r.m[3][1] = ty;
	r.m[3][2] = tz;
	return r;
}

CUVMatrix placementMatrix(const CTextureSlot &slot)
{
	// The W offset and W tiling of the placement are not read (0 and 1).
	CUVMatrix tm = CUVMatrix::identity();
	tm = mul(tm, scaleMatrix(slot.UTiling, slot.VTiling, 1.f));
	tm = mul(tm, rotateXMatrix(slot.UAngle));
	tm = mul(tm, rotateYMatrix(slot.VAngle));
	tm = mul(tm, rotateZMatrix(slot.WAngle));
	tm = mul(tm, translateMatrix(slot.UOffset, slot.VOffset, 0.f));
	return tm;
}

NLMISC::CMatrix uvMatrixToNel(const CUVMatrix &m)
{
	// The reference exporter's uvMatrix2NelUVMatrix: the rows as the NeL basis and translation,
	// then dest = C * dest * C with C.rot = (I, -J, K) and C.pos = J, the V flip between the two
	// UV conventions.
	NLMISC::CVector I(m.m[0][0], m.m[0][1], m.m[0][2]);
	NLMISC::CVector J(m.m[1][0], m.m[1][1], m.m[1][2]);
	NLMISC::CVector K(m.m[2][0], m.m[2][1], m.m[2][2]);
	NLMISC::CVector P(m.m[3][0], m.m[3][1], m.m[3][2]);
	NLMISC::CMatrix dest;
	dest.identity();
	dest.setRot(I, J, K);
	dest.setPos(P);
	NLMISC::CMatrix convert;
	convert.setRot(NLMISC::CVector::I, -NLMISC::CVector::J, NLMISC::CVector::K);
	convert.setPos(NLMISC::CVector::J);
	dest = convert * dest * convert;
	return dest;
}

// ---------------------------------------------------------------------------------------------

SMaterialDesc::SMaterialDesc()
    : IndexInMaxMaterial(UVGenMissing)
    , IndexInMaxMaterialAlternative(UVGenMissing)
    , UVMatrix(CUVMatrix::identity())
    , CropU(0.f)
    , CropV(0.f)
    , CropW(1.f)
    , CropH(1.f)
{
}

SMaterialInfo::SMaterialInfo()
    : AlphaVertex(false)
    , ColorVertex(false)
    , AlphaVertexChannel(0)
    , TextureMatrixEnabled(false)
{
	for (uint i = 0; i < NumUVRoutings; i++)
		UVRouting[i] = 0xff;
}

std::string CBaseNameResolver::textureFileName(const std::string &authored) const
{
	return NLMISC::CFile::getFilename(authored);
}

// ---------------------------------------------------------------------------------------------
// Checks

static void checkItem(const CMaterialParams &params, TParamId id, std::vector<std::string> &errors)
{
	const CParamInfo &r = paramInfo(id);
	sint32 v = getParam(params, id).asInt();
	if (v < 1 || v > (sint32)r.Items.size())
	{
		char buf[512];
		snprintf(buf, sizeof(buf), "%s is %d, outside its list (1 to %u): choose one of the items of \"%s\"",
		    r.Name.c_str(), (int)v, (uint)r.Items.size(), r.Label.c_str());
		errors.push_back(buf);
	}
}

void checkBuildValues(const CMaterialParams &params, const CBuildOptions &options, std::vector<std::string> &errors)
{
	sint32 shaderType = params.iShaderType;
	if (shaderType < ShaderNormal || shaderType > ShaderPerPixelLightingNoSpec)
		errors.push_back(NLMISC::toString("%s is %d, not a shader type: choose a shader type", paramInfo(P_iShaderType).Name.c_str(), (int)shaderType));
	if (shaderType == ShaderLightMap && !options.ExportLighting)
		shaderType = ShaderNormal;
	checkItem(params, P_iBlendSrcFunc, errors);
	checkItem(params, P_iBlendDestFunc, errors);
	if (shaderType != ShaderNormal)
		return;
	// The combiner of all four stages is built under the Normal shader, enabled or not.
	for (uint s = 0; s < NumStages; ++s)
	{
		for (uint f = 0; f < NumStageFields; ++f)
		{
			TParamId id = stageParam(s, (TStageField)f);
			if (paramInfo(id).isDropDown())
				checkItem(params, id, errors);
		}
		const TStageField alphaOperands[] = { StageAlphaArg0Operand, StageAlphaArg1Operand, StageAlphaArg2Operand };
		for (uint k = 0; k < 3; ++k)
		{
			TParamId id = stageParam(s, alphaOperands[k]);
			sint32 v = getParam(params, id).asInt();
			if (v >= 1 && v <= 2)
				errors.push_back(NLMISC::toString("%s is %d (RGB or Inv RGB): an alpha argument takes Alpha or Inv Alpha, NeL stops on this material; "
				                                  "choose Alpha or Inv Alpha",
				    paramInfo(id).Name.c_str(), (int)v));
		}
		TParamId ca = stageParam(s, StageConstantAlpha);
		sint32 a = getParam(params, ca).asInt();
		if (a < 0 || a > 255)
			errors.push_back(NLMISC::toString("%s is %d, outside 0 to 255: set a value in that range", paramInfo(ca).Name.c_str(), (int)a));
	}
}

// ---------------------------------------------------------------------------------------------
// Build

// float 0..1 -> uint8 with +0.5 rounding (the reference exporter's convertColor)
static CRGBA convertColor(const CColorF &c)
{
	float fR = c.R * 255.f + 0.5f;
	float fG = c.G * 255.f + 0.5f;
	float fB = c.B * 255.f + 0.5f;
	clamp(fR, 0.f, 255.f);
	clamp(fG, 0.f, 255.f);
	clamp(fB, 0.f, 255.f);
	return CRGBA((uint8)fR, (uint8)fG, (uint8)fB);
}

static void warn(CBuildReport *report, const std::string &text)
{
	if (report)
		report->Warnings.push_back(text);
}

// buildATexture: the texture of a slot, and its UV channel description.
ITexture *buildSlotTexture(const CTextureSlot &slot, SMaterialDesc &remap, bool forceCubic, const ITextureResolver &resolver, CBuildReport *report)
{
	ITexture *pTexture = nullptr;
	if (slot.Kind == TexMapNone)
		return nullptr;
	if (slot.Kind == TexMapBitmap || slot.Kind == TexMapMultiBitmap)
	{
		if (slot.CropApply)
		{
			remap.CropU = slot.CropU;
			remap.CropV = slot.CropV;
			remap.CropW = slot.CropW;
			remap.CropH = slot.CropH;
		}

		if (slot.Kind == TexMapMultiBitmap)
		{
			// Texture set: one file per set. The reference exporter meant to build a CTextureFile
			// for a single file, but its test can never hold: a multi bitmap always gives a
			// CTextureMultiFile, sized up to the last file that is set (empty ones in between stay).
			uint numUsedSlots = 0;
			for (uint l = 0; l < NumMultiBitmapFiles; ++l)
				if (!slot.MultiFiles[l].empty()) numUsedSlots = l + 1;
			if (numUsedSlots == 0)
				warn(report, "multi bitmap texture without file names");
			CTextureMultiFile *multi = new CTextureMultiFile(numUsedSlots);
			for (uint k = 0; k < numUsedSlots; ++k)
				if (!slot.MultiFiles[k].empty())
					multi->setFileName(k, resolver.textureFileName(slot.MultiFiles[k]).c_str());
			pTexture = multi;
		}
		else
		{
			if (slot.File.empty())
				warn(report, "bitmap texture without file name");
			CTextureFile *tf = new CTextureFile;
			tf->setFileName(resolver.textureFileName(slot.File));
			pTexture = tf;
		}

		if (forceCubic)
		{
			// The specular shader's stage 1: the 2D texture copied onto the six faces of a cube.
			const static CTextureCube::TFace tfNewOrder[6] = {
				CTextureCube::positive_z, CTextureCube::negative_z,
				CTextureCube::negative_x, CTextureCube::positive_x,
				CTextureCube::positive_y, CTextureCube::negative_y
			};
			CTextureCube *cube = new CTextureCube;
			for (uint side = 0; side < 6; side++)
			{
				if (dynamic_cast<CTextureMultiFile *>(pTexture))
					cube->setTexture(tfNewOrder[side], new CTextureMultiFile(*static_cast<CTextureMultiFile *>(pTexture)));
				else
					cube->setTexture(tfNewOrder[side], new CTextureFile(*static_cast<CTextureFile *>(pTexture)));
			}
			delete pTexture;
			pTexture = cube;
		}
	}
	else if (slot.Kind == TexMapCube)
	{
		// The reference exporter's cube maps from six bitmaps (Reflect/Refract, Composite).
		CTextureCube *cube = new CTextureCube;
		cube->setWrapS(ITexture::Clamp);
		cube->setWrapT(ITexture::Clamp);
		cube->setFilterMode(ITexture::Linear, ITexture::LinearMipMapOff);
		uint emptyFaces = 0;
		for (uint face = 0; face < NumCubeFaces; ++face)
			emptyFaces += slot.CubeFiles[face].empty() ? 1 : 0;
		if (emptyFaces == NumCubeFaces)
			warn(report, "cube texture without file names");
		else if (emptyFaces != 0)
			warn(report, NLMISC::toString("cube texture with %u of its %u faces without a file name", emptyFaces, (uint)NumCubeFaces));
		for (uint face = 0; face < NumCubeFaces; ++face)
		{
			if (slot.CubeFiles[face].empty()) continue;
			CTextureFile *tf = new CTextureFile;
			tf->setFileName(resolver.textureFileName(slot.CubeFiles[face]));
			cube->setTexture((CTextureCube::TFace)face, tf);
		}
		pTexture = cube;
	}
	else
	{
		warn(report, "texmap class " + slot.ClassName + " not supported");
		return nullptr;
	}

	remap.IndexInMaxMaterial = slot.MapChannel;
	remap.UVMatrix = placementMatrix(slot);

	if (pTexture)
	{
		if (!slot.WrapU) pTexture->setWrapS(ITexture::Clamp);
		if (!slot.WrapV) pTexture->setWrapT(ITexture::Clamp);
	}
	return pTexture;
}

bool buildMaterial(const CMaterialParams &p, const ITextureResolver &resolver, const CBuildOptions &options,
    CMaterial &material, SMaterialInfo &materialInfo, CBuildReport *report)
{
	if (options.CheckValues)
	{
		std::vector<std::string> errors;
		checkBuildValues(p, options, errors);
		if (!errors.empty())
		{
			if (report)
				report->Errors.insert(report->Errors.end(), errors.begin(), errors.end());
			return false;
		}
	}

	// Shader type
	sint32 iShaderType = p.iShaderType;
	if (iShaderType == ShaderLightMap && !options.ExportLighting)
		iShaderType = ShaderNormal;
	bool isWaterOrLightmap = iShaderType == ShaderWater || iShaderType == ShaderLightMap;
	bool isLightmap = iShaderType == ShaderLightMap;

	// Lighted?
	bool bUnlighted = p.bUnlighted;
	if (isLightmap)
		bUnlighted = true;
	if (bUnlighted)
		material.initUnlit();
	else
		material.initLighted();

	// Shader
	switch (iShaderType)
	{
	case ShaderNormal:
	case ShaderBump:
	case ShaderUserColor:
	case ShaderLightMap:
	case ShaderSpecular:
	case ShaderPerPixelLighting:
	case ShaderPerPixelLightingNoSpec:
		material.setShader((CMaterial::TShader)(iShaderType - 1));
		break;
	case ShaderWater:
		// A water material as a sub-material (a single one makes a water shape instead)
		material.setShader(CMaterial::Normal);
		break;
	default: {
		char buf[64];
		snprintf(buf, sizeof(buf), "unknown iShaderType %d", (int)iShaderType);
		warn(report, buf);
		material.setShader(CMaterial::Normal);
		break;
	}
	}

	// Stained glass window flag
	material.setStainedGlassWindow(p.bStainedGlassWindow);

	// Alpha
	bool bAlphaBlend = p.bAlphaBlend;
	material.setBlend(bAlphaBlend);
	material.setSrcBlend((CMaterial::TBlend)(p.iBlendSrcFunc - 1));
	material.setDstBlend((CMaterial::TBlend)(p.iBlendDestFunc - 1));
	if (isWaterOrLightmap)
		material.setBlendFunc(CMaterial::srcalpha, CMaterial::invsrcalpha);

	bool bAlphaTest = p.bAlphaTest;
	material.setAlphaTest(bAlphaTest);

	bool bAlphaVertex = p.bAlphaVertex;
	if (isWaterOrLightmap)
		bAlphaVertex = false;
	materialInfo.AlphaVertex = (bAlphaBlend || bAlphaTest) && bAlphaVertex;
	materialInfo.AlphaVertexChannel = (uint)p.iAlphaVertexChannel;

	// ZBuffer
	material.setZBias(p.fZBias);
	if (bAlphaBlend)
		material.setZWrite(p.bForceZWrite);
	else
		material.setZWrite(!p.bForceNoZWrite);

	// Colors
	material.setLightedVertexColor(material.isLighted() && p.bColorVertex);
	materialInfo.ColorVertex = p.bColorVertex;

	// Diffuse + opacity
	CRGBA nelDiffuse = convertColor(p.cDiffuse);
	{
		float fA = p.pOpacity * 255.f + 0.5f;
		clamp(fA, 0.f, 255.f);
		nelDiffuse.A = (uint8)fA;
	}
	if (bUnlighted)
	{
		material.setColor(nelDiffuse);
		material.setDiffuse(nelDiffuse);
	}
	else
	{
		material.setDiffuse(nelDiffuse);
		material.setOpacity(nelDiffuse.A);
	}

	// Self illum
	{
		CRGBA nelEmissive;
		if (p.bUseSelfIllumColor)
		{
			nelEmissive = convertColor(p.cSelfIllumColor);
		}
		else
		{
			float amount = p.pSelfIllumAmount;
			// The exporter reads the diffuse for this product with a black fallback, while the
			// diffuse itself falls back to white: a diffuse that is not a stored constant gives a
			// black emissive.
			CColorF c = p.isConstant(P_cDiffuse) ? p.cDiffuse : CColorF(0.f, 0.f, 0.f);
			float fR = c.R * amount * 255.f + 0.5f;
			float fG = c.G * amount * 255.f + 0.5f;
			float fB = c.B * amount * 255.f + 0.5f;
			clamp(fR, 0.f, 255.f);
			clamp(fG, 0.f, 255.f);
			clamp(fB, 0.f, 255.f);
			nelEmissive = CRGBA((uint8)fR, (uint8)fG, (uint8)fB);
		}
		material.setEmissive(nelEmissive);
	}

	// Ambient
	material.setAmbient(convertColor(p.cAmbient));

	// Specular
	{
		CRGBA nelSpecular = convertColor(p.cSpecular);
		float shininess = p.pSpecularLevel;
		clamp(shininess, 0.f, 1.f);
		CRGBAF fColor = nelSpecular;
		fColor *= shininess;
		nelSpecular = fColor;
		material.setSpecular(nelSpecular);

		shininess = p.pGlossiness;
		shininess = (float)pow(2.0, shininess * 10.0) * 4.f;
		material.setShininess(shininess);
	}

	// User color
	if (iShaderType == ShaderUserColor)
		material.setUserColor(convertColor(p.cUserColor));

	// Double sided
	material.setDoubleSided(p.bTwoSided);

	// Textures
	bool bExportTexMatAnim = p.bExportTextureMatrix;
	materialInfo.TextureMatrixEnabled = bExportTexMatAnim;
	materialInfo.RemapChannel.clear();

	uint stageCount = materialStageCount(iShaderType);
	for (uint i = 0; i < IDRV_MAT_MAXTEXTURES; i++)
	{
		if (i >= stageCount) break;

		const CTextureSlot &slot = p.Slots[i];
		if (!slot.Enabled) continue;
		if (slot.Kind == TexMapNone) continue;

		SMaterialDesc materialDesc;
		bool specularCube = (i == 1) && (iShaderType == ShaderSpecular);
		ITexture *pTexture = buildSlotTexture(slot, materialDesc, specularCube, resolver, report);

		if (specularCube || slot.TexGen)
			materialDesc.IndexInMaxMaterial = UVGenReflexion;

		materialInfo.RemapChannel.push_back(materialDesc);

		// UV routing: a stage reuses the UV set of an earlier entry with the same channel. The
		// index runs over the RemapChannel entries, which skip disabled slots, as in the
		// reference exporter.
		if (materialDesc.IndexInMaxMaterial >= 0)
		{
			uint j;
			for (j = 0; j < i; j++)
			{
				if (j < materialInfo.RemapChannel.size()
				    && materialInfo.RemapChannel[j].IndexInMaxMaterial == materialDesc.IndexInMaxMaterial)
					break;
			}
			materialInfo.UVRouting[i] = (uint8)((j == i) ? i : j);
		}

		material.setTexture((uint8)i, pTexture);
		// An unsupported texmap has no UV channel: the stage gets the texgen flag (as always).
		material.setTexCoordGen(i, materialDesc.IndexInMaxMaterial < 0);

		if (bExportTexMatAnim)
		{
			material.enableUserTexMat(i);
			material.setUserTexMat(i, uvMatrixToNel(materialDesc.UVMatrix));
		}
	}

	// Lightmap channel
	if (iShaderType == ShaderLightMap)
	{
		uint size = (uint)materialInfo.RemapChannel.size();
		materialInfo.RemapChannel.resize(size + 1);
		if (materialInfo.RemapChannel.size() > 1)
			materialInfo.RemapChannel[size] = materialInfo.RemapChannel[0];
		materialInfo.RemapChannel[size].IndexInMaxMaterial = p.iLightMapChannel;
		materialInfo.RemapChannel[size].IndexInMaxMaterialAlternative = materialInfo.RemapChannel[0].IndexInMaxMaterial;
	}

	// Multitexture stage environments (Normal shader only)
	for (uint stage = 0; stage < NumStages && stage < IDRV_MAT_MAXTEXTURES; stage++)
	{
		if (iShaderType != ShaderNormal) continue;
		const CStageParams &st = p.Stages[stage];

		sint32 opRGB = st.iRgbOperation;
		if (opRGB < 5)
			material.texEnvOpRGB(stage, (CMaterial::TTexOperator)(opRGB - 1));
		else if (opRGB == 6)
			material.texEnvOpRGB(stage, CMaterial::Mad);
		else
			material.texEnvOpRGB(stage, (CMaterial::TTexOperator)(st.iRgbBlendSource + 3));
		material.texEnvArg0RGB(stage, (CMaterial::TTexSource)(st.iRgbArg0 - 1), (CMaterial::TTexOperand)(st.iRgbArg0Operand - 1));
		// Arg1 and Arg2 lists start with Previous: 1..3 are Previous, Diffuse, Constant; 4 Texture
		if (st.iRgbArg1 == 4)
			material.texEnvArg1RGB(stage, CMaterial::Texture, (CMaterial::TTexOperand)(st.iRgbArg1Operand - 1));
		else
			material.texEnvArg1RGB(stage, (CMaterial::TTexSource)(st.iRgbArg1), (CMaterial::TTexOperand)(st.iRgbArg1Operand - 1));
		if (st.iRgbArg2 == 4)
			material.texEnvArg2RGB(stage, CMaterial::Texture, (CMaterial::TTexOperand)(st.iRgbArg2Operand - 1));
		else
			material.texEnvArg2RGB(stage, (CMaterial::TTexSource)(st.iRgbArg2), (CMaterial::TTexOperand)(st.iRgbArg2Operand - 1));

		sint32 opAlpha = st.iAlphaOperation;
		if (opAlpha < 5)
			material.texEnvOpAlpha(stage, (CMaterial::TTexOperator)(opAlpha - 1));
		else if (opAlpha == 6)
			material.texEnvOpAlpha(stage, CMaterial::Mad);
		else
			material.texEnvOpAlpha(stage, (CMaterial::TTexOperator)(st.iAlphaBlendSource + 3));
		material.texEnvArg0Alpha(stage, (CMaterial::TTexSource)(st.iAlphaArg0 - 1), (CMaterial::TTexOperand)(st.iAlphaArg0Operand - 1));
		if (st.iAlphaArg1 == 4)
			material.texEnvArg1Alpha(stage, CMaterial::Texture, (CMaterial::TTexOperand)(st.iAlphaArg1Operand - 1));
		else
			material.texEnvArg1Alpha(stage, (CMaterial::TTexSource)(st.iAlphaArg1), (CMaterial::TTexOperand)(st.iAlphaArg1Operand - 1));
		if (st.iAlphaArg2 == 4)
			material.texEnvArg2Alpha(stage, CMaterial::Texture, (CMaterial::TTexOperand)(st.iAlphaArg2Operand - 1));
		else
			material.texEnvArg2Alpha(stage, (CMaterial::TTexSource)(st.iAlphaArg2), (CMaterial::TTexOperand)(st.iAlphaArg2Operand - 1));

		// Constant color + alpha
		CRGBA nelConstantColor = convertColor(st.cConstant);
		nelConstantColor.A = (uint8)st.iConstantAlpha;
		material.texConstantColor(stage, nelConstantColor);

		// Texture addressing mode. The first stage with a texture shader turns every stage's mode
		// to TextureOff, so stages left on "Disable" become TextureOff.
		sint32 texEnvMode = st.iTextureShader;
		if (texEnvMode > 1)
		{
			material.enableTexAddrMode();
			material.setTexAddressingMode((uint8)stage, (CMaterial::TTexAddressingMode)(texEnvMode - 2));
		}
	}

	materialInfo.MaterialName = p.Name;
	return true;
}

} /* namespace NLMTL */

/* end of file */
