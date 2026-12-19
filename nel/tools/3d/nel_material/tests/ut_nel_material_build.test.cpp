/**
 * \file ut_nel_material_build.test.cpp
 * \brief Hand-made parameter sets of every shader type built to NL3D::CMaterial and the mesh-side
 * record, against the state the exporter's rules give.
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

#include <gtest/gtest.h>

#include <cmath>
#include <cstring>
#include <string>

#include <nel/3d/material.h>
#include <nel/3d/texture_cube.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/texture_multi_file.h>

#include "../material_build.h"
#include "../material_catalogue.h"
#include "../material_logic.h"
#include "../material_params.h"
#include "../material_script_json.h"
#include "../../nel_gltf/json_value.h"

using namespace NLMTL;
using NL3D::CMaterial;
using NLMISC::CRGBA;

namespace {

CMaterialParams bitmapMaterial(sint32 shaderType)
{
	CMaterialParams p = newMaterialParams("m");
	applyShaderType(p, shaderType);
	p.Slots[0].Kind = TexMapBitmap;
	p.Slots[0].File = "R:\\graphics\\stuff\\wood.tga";
	p.Slots[0].MapChannel = 1;
	return p;
}

bool build(const CMaterialParams &p, CMaterial &m, SMaterialInfo &info, CBuildReport *report = nullptr, bool exportLighting = true)
{
	CBuildOptions o;
	o.ExportLighting = exportLighting;
	return buildMaterial(p, CBaseNameResolver(), o, m, info, report);
}

std::string fileOf(NL3D::ITexture *t)
{
	NL3D::CTextureFile *f = dynamic_cast<NL3D::CTextureFile *>(t);
	return f ? f->getFileName() : std::string("<not a file>");
}

} // namespace

TEST(NelMaterialBuild, NormalColoursAndFlags)
{
	CMaterialParams p = bitmapMaterial(ShaderNormal);
	p.cDiffuse = CColorF(0.5f, 0.25f, 1.f);
	p.pOpacity = 0.5f;
	p.cAmbient = CColorF(0.2f, 0.2f, 0.2f);
	p.cSpecular = CColorF(1.f, 0.5f, 0.f);
	p.pSpecularLevel = 0.5f;
	p.pGlossiness = 0.5f;
	p.pSelfIllumAmount = 0.5f;
	p.bTwoSided = true;
	p.bAlphaBlend = true;
	p.iBlendSrcFunc = 3;
	p.iBlendDestFunc = 4;
	p.bForceZWrite = true;
	p.fZBias = 0.125f;
	p.bColorVertex = true;
	p.bStainedGlassWindow = true;

	CMaterial m;
	SMaterialInfo info;
	ASSERT_TRUE(build(p, m, info));
	EXPECT_EQ(m.getShader(), CMaterial::Normal);
	EXPECT_TRUE(m.isLighted());
	EXPECT_EQ(m.getDiffuse(), CRGBA(128, 64, 255, 128));
	EXPECT_EQ(m.getOpacity(), 128);
	EXPECT_EQ(m.getAmbient(), CRGBA(51, 51, 51, 255));
	// specular = the 8-bit colour scaled by the level (NLMISC::CRGBAF truncates back to 8 bits)
	NLMISC::CRGBAF spec(CRGBA(255, 128, 0, 255));
	spec *= 0.5f;
	EXPECT_EQ(m.getSpecular(), (CRGBA)spec);
	EXPECT_EQ(m.getSpecular().R, 127);
	EXPECT_EQ(m.getShininess(), (float)pow(2.0, 0.5f * 10.0) * 4.f);
	// emissive = float diffuse x amount
	EXPECT_EQ(m.getEmissive(), CRGBA(64, 32, 128, 255));
	EXPECT_TRUE(m.getDoubleSided());
	EXPECT_TRUE(m.getBlend());
	EXPECT_EQ(m.getSrcBlend(), CMaterial::srcalpha);
	EXPECT_EQ(m.getDstBlend(), CMaterial::invsrcalpha);
	EXPECT_TRUE(m.getZWrite()) << "blending: Force ZWrite";
	EXPECT_EQ(m.getZBias(), 0.125f);
	EXPECT_TRUE(m.isLightedVertexColor());
	EXPECT_TRUE(m.getStainedGlassWindow());
	EXPECT_TRUE(info.ColorVertex);
	EXPECT_FALSE(info.AlphaVertex);
	EXPECT_EQ(info.MaterialName, "m");

	// texture: base name, channel 1, routing 0, no texgen
	EXPECT_EQ(fileOf(m.getTexture(0)), "wood.tga");
	ASSERT_EQ(info.RemapChannel.size(), 1u);
	EXPECT_EQ(info.RemapChannel[0].IndexInMaxMaterial, 1);
	EXPECT_EQ(info.UVRouting[0], 0);
	EXPECT_EQ(info.UVRouting[1], 0xff);
	EXPECT_FALSE(m.getTexCoordGen(0));
	EXPECT_FALSE(m.isUserTexMatEnabled(0));

	// stage 0 combiner of the Single Texture preset: Texture x Diffuse
	const CMaterial::CTexEnv &env = m._TexEnvs[0];
	EXPECT_EQ(env.Env.OpRGB, (uint32)CMaterial::Modulate);
	EXPECT_EQ(env.Env.SrcArg0RGB, (uint32)CMaterial::Texture);
	EXPECT_EQ(env.Env.SrcArg1RGB, (uint32)CMaterial::Diffuse);
	EXPECT_EQ(env.Env.OpArg0Alpha, (uint32)CMaterial::SrcAlpha);
	EXPECT_EQ(env.ConstantColor, CRGBA(255, 255, 255, 255));
	EXPECT_FALSE(m.getFlags() & NL3D::IDRV_MAT_TEX_ADDR);
}

TEST(NelMaterialBuild, UnlitAndZWrite)
{
	CMaterialParams p = bitmapMaterial(ShaderNormal);
	p.bUnlighted = true;
	p.cDiffuse = CColorF(1.f, 0.f, 0.f);
	p.pOpacity = 1.f;
	p.bForceNoZWrite = true;
	p.bColorVertex = true;
	CMaterial m;
	SMaterialInfo info;
	ASSERT_TRUE(build(p, m, info));
	EXPECT_FALSE(m.isLighted());
	EXPECT_EQ(m.getColor(), CRGBA(255, 0, 0, 255));
	EXPECT_FALSE(m.getZWrite()) << "no blending: Force No ZWrite";
	EXPECT_FALSE(m.isLightedVertexColor()) << "unlit";
	EXPECT_TRUE(info.ColorVertex);
}

TEST(NelMaterialBuild, CombinerTexAddrAndTextureMatrix)
{
	CMaterialParams p = bitmapMaterial(ShaderNormal);
	applyStagePreset(p, StagePresetBlendTwoTextures);
	p.Slots[1].Kind = TexMapBitmap;
	p.Slots[1].File = "detail.tga";
	p.Slots[1].MapChannel = 1; // same channel as slot 1: routed to UV set 0
	p.Slots[1].WrapU = false;
	p.Stages[1].iTextureShader = 3; // FetchTexture
	p.Stages[2].iRgbOperation = 6; // Mad
	p.Stages[2].iRgbArg2 = 4; // Texture
	p.Stages[3].cConstant = CColorF(0.f, 1.f, 0.f);
	p.Stages[3].iConstantAlpha = 10;
	p.bExportTextureMatrix = true;
	p.Slots[0].UOffset = 0.25f;
	p.Slots[0].VOffset = 0.5f;
	p.Slots[0].UTiling = 2.f;
	p.Slots[0].VTiling = 2.f;

	CMaterial m;
	SMaterialInfo info;
	ASSERT_TRUE(build(p, m, info));
	ASSERT_EQ(info.RemapChannel.size(), 2u);
	EXPECT_EQ(info.UVRouting[0], 0);
	EXPECT_EQ(info.UVRouting[1], 0);
	EXPECT_EQ(fileOf(m.getTexture(1)), "detail.tga");
	EXPECT_EQ(m.getTexture(1)->getWrapS(), NL3D::ITexture::Clamp);
	EXPECT_EQ(m.getTexture(1)->getWrapT(), NL3D::ITexture::Repeat);
	// Interpolate Previous on stage 1
	EXPECT_EQ(m._TexEnvs[1].Env.OpRGB, (uint32)CMaterial::InterpolatePrevious);
	EXPECT_EQ(m._TexEnvs[1].Env.OpAlpha, (uint32)CMaterial::Replace);
	EXPECT_EQ(m._TexEnvs[2].Env.OpRGB, (uint32)CMaterial::Mad);
	EXPECT_EQ(m._TexEnvs[2].Env.SrcArg2RGB, (uint32)CMaterial::Texture);
	EXPECT_EQ(m._TexEnvs[3].ConstantColor, CRGBA(0, 255, 0, 10));
	// One texture shader turns every other stage to TextureOff
	ASSERT_TRUE(m.getFlags() & NL3D::IDRV_MAT_TEX_ADDR);
	EXPECT_EQ(m.getTexAddressingMode(0), CMaterial::TextureOff);
	EXPECT_EQ(m.getTexAddressingMode(1), CMaterial::FetchTexture);
	EXPECT_EQ(m.getTexAddressingMode(2), CMaterial::TextureOff);
	// Texture matrix on every built stage. The placement: the offset taken off, then the tiling about the middle of the
	// map, u' = 2(u - 0.25 - 0.5) + 0.5 and v' = 2(v - 0.5 - 0.5) + 0.5 with V up; in NeL's UV origin (V down from the
	// top) that is u' = 2u - 1, v' = 2v + 0.5
	EXPECT_TRUE(info.TextureMatrixEnabled);
	ASSERT_TRUE(m.isUserTexMatEnabled(0));
	ASSERT_TRUE(m.isUserTexMatEnabled(1));
	EXPECT_FALSE(m.isUserTexMatEnabled(2));
	NLMISC::CVector a = m.getUserTexMat(0) * NLMISC::CVector(0.f, 0.f, 0.f);
	NLMISC::CVector b = m.getUserTexMat(0) * NLMISC::CVector(1.f, 1.f, 0.f);
	EXPECT_NEAR(a.x, -1.f, 1e-6f);
	EXPECT_NEAR(a.y, 0.5f, 1e-6f);
	EXPECT_NEAR(b.x, 1.f, 1e-6f);
	EXPECT_NEAR(b.y, 2.5f, 1e-6f);
	EXPECT_TRUE(m.getUserTexMat(1).getPos() == NLMISC::CVector(0.f, 0.f, 0.f)) << "identity placement";
}

TEST(NelMaterialBuild, SlotsAndTexGen)
{
	CMaterialParams p = bitmapMaterial(ShaderNormal);
	// slot 2 disabled, slot 3 on channel 2 with a reflection texgen, slot 4 on channel 2
	p.Slots[1].Kind = TexMapBitmap;
	p.Slots[1].File = "skipped.tga";
	p.Slots[2].Enabled = true;
	p.Slots[2].TexGen = true;
	p.Slots[2].Kind = TexMapBitmap;
	p.Slots[2].File = "env.tga";
	p.Slots[2].MapChannel = 2;
	p.Slots[3].Enabled = true;
	p.Slots[3].Kind = TexMapBitmap;
	p.Slots[3].File = "c.tga";
	p.Slots[3].MapChannel = 2;
	CMaterial m;
	SMaterialInfo info;
	ASSERT_TRUE(build(p, m, info));
	EXPECT_EQ(m.getTexture(1), nullptr);
	ASSERT_EQ(info.RemapChannel.size(), 3u);
	EXPECT_EQ(info.RemapChannel[1].IndexInMaxMaterial, UVGenReflexion);
	EXPECT_TRUE(m.getTexCoordGen(2));
	EXPECT_EQ(info.UVRouting[2], 0xff) << "a texgen stage takes no UV set";
	// The routing search compares against RemapChannel entries by stage index, as the reference
	// exporter does: entry 2 (stage 3) has channel 2, found at index 2, so stage 3 routes to itself
	EXPECT_EQ(info.UVRouting[3], 2);
	EXPECT_FALSE(m.getTexCoordGen(3));
}

TEST(NelMaterialBuild, MultiBitmapAndCrop)
{
	CMaterialParams p = bitmapMaterial(ShaderNormal);
	p.Slots[0].Kind = TexMapMultiBitmap;
	p.Slots[0].MultiFiles[0] = "W:\\database\\a_sp.tga";
	p.Slots[0].MultiFiles[2] = "a_au.tga";
	p.Slots[0].CropApply = true;
	p.Slots[0].CropU = 0.5f;
	p.Slots[0].CropW = 0.5f;
	CMaterial m;
	SMaterialInfo info;
	ASSERT_TRUE(build(p, m, info));
	NL3D::CTextureMultiFile *t = dynamic_cast<NL3D::CTextureMultiFile *>(m.getTexture(0));
	ASSERT_NE(t, nullptr);
	ASSERT_EQ(t->getNumFileName(), 3u);
	EXPECT_EQ(t->getFileName(0), "a_sp.tga");
	EXPECT_EQ(t->getFileName(1), "");
	EXPECT_EQ(t->getFileName(2), "a_au.tga");
	EXPECT_EQ(info.RemapChannel[0].CropU, 0.5f);
	EXPECT_EQ(info.RemapChannel[0].CropW, 0.5f);
	EXPECT_EQ(info.RemapChannel[0].CropH, 1.f);
	p.Slots[0].CropApply = false;
	CMaterial m2;
	SMaterialInfo info2;
	ASSERT_TRUE(build(p, m2, info2));
	EXPECT_EQ(info2.RemapChannel[0].CropU, 0.f) << "crop only with apply";
	EXPECT_EQ(info2.RemapChannel[0].CropW, 1.f);
}

TEST(NelMaterialBuild, Bump)
{
	CMaterialParams p = bitmapMaterial(ShaderBump);
	p.Slots[1].Enabled = true;
	p.Slots[1].Kind = TexMapBitmap;
	p.Slots[1].File = "b.tga";
	CMaterial m;
	SMaterialInfo info;
	ASSERT_TRUE(build(p, m, info));
	EXPECT_EQ(m.getShader(), CMaterial::Bump);
	EXPECT_EQ(fileOf(m.getTexture(1)), "b.tga") << "four stages";
	CMaterial::CTexEnv def;
	EXPECT_EQ(m._TexEnvs[0].EnvPacked, def.EnvPacked) << "no combiner outside Normal";
}

TEST(NelMaterialBuild, UserColor)
{
	CMaterialParams p = bitmapMaterial(ShaderUserColor);
	p.cUserColor = CColorF(1.f, 0.5f, 0.f);
	p.Slots[1].Enabled = true;
	p.Slots[1].Kind = TexMapBitmap;
	p.Slots[1].File = "mask.tga";
	CMaterial m;
	SMaterialInfo info;
	ASSERT_TRUE(build(p, m, info));
	EXPECT_EQ(m.getShader(), CMaterial::UserColor);
	EXPECT_EQ(m.getUserColor(), CRGBA(255, 128, 0, 255));
	EXPECT_EQ(fileOf(m.getTexture(0)), "wood.tga");
	EXPECT_EQ(m.getTexture(1), m.getTexture(0)) << "NL3D mirrors stage 0 into stage 1";
	EXPECT_EQ(info.RemapChannel.size(), 1u) << "one stage";
}

TEST(NelMaterialBuild, LightMap)
{
	CMaterialParams p = bitmapMaterial(ShaderLightMap);
	p.Slots[0].MapChannel = 3;
	p.iLightMapChannel = 2;
	p.bAlphaBlend = true;
	p.iBlendSrcFunc = 1;
	p.iBlendDestFunc = 1;
	p.bAlphaVertex = true;
	CMaterial m;
	SMaterialInfo info;
	ASSERT_TRUE(build(p, m, info));
	EXPECT_EQ(m.getShader(), CMaterial::LightMap);
	EXPECT_FALSE(m.isLighted());
	EXPECT_EQ(m.getSrcBlend(), CMaterial::srcalpha);
	EXPECT_EQ(m.getDstBlend(), CMaterial::invsrcalpha);
	EXPECT_FALSE(info.AlphaVertex);
	ASSERT_EQ(info.RemapChannel.size(), 2u);
	EXPECT_EQ(info.RemapChannel[1].IndexInMaxMaterial, 2);
	EXPECT_EQ(info.RemapChannel[1].IndexInMaxMaterialAlternative, 3);

	// Without lighting the material builds as Normal
	CMaterial n;
	SMaterialInfo ninfo;
	ASSERT_TRUE(build(p, n, ninfo, nullptr, false));
	EXPECT_EQ(n.getShader(), CMaterial::Normal);
	EXPECT_TRUE(n.isLighted());
	EXPECT_EQ(n.getSrcBlend(), CMaterial::one);
	EXPECT_EQ(ninfo.RemapChannel.size(), 1u);
}

TEST(NelMaterialBuild, Specular)
{
	CMaterialParams p = bitmapMaterial(ShaderSpecular);
	p.Slots[1].Enabled = true;
	p.Slots[1].Kind = TexMapBitmap;
	p.Slots[1].File = "spec.tga";
	p.Slots[2].Enabled = true;
	p.Slots[2].Kind = TexMapBitmap;
	p.Slots[2].File = "ignored.tga";
	CMaterial m;
	SMaterialInfo info;
	ASSERT_TRUE(build(p, m, info));
	EXPECT_EQ(m.getShader(), CMaterial::Specular);
	NL3D::CTextureCube *cube = dynamic_cast<NL3D::CTextureCube *>(m.getTexture(1));
	ASSERT_NE(cube, nullptr);
	for (uint f = 0; f < 6; ++f)
		EXPECT_EQ(fileOf(cube->getTexture((NL3D::CTextureCube::TFace)f)), "spec.tga");
	EXPECT_TRUE(m.getTexCoordGen(1));
	EXPECT_EQ(m.getTexture(2), nullptr) << "two stages";
	ASSERT_EQ(info.RemapChannel.size(), 2u);
	EXPECT_EQ(info.RemapChannel[1].IndexInMaxMaterial, UVGenReflexion);
}

TEST(NelMaterialBuild, WaterSubMaterial)
{
	CMaterialParams p = bitmapMaterial(ShaderWater);
	p.bAlphaBlend = true;
	p.bAlphaVertex = true;
	p.iBlendSrcFunc = 1;
	CMaterial m;
	SMaterialInfo info;
	ASSERT_TRUE(build(p, m, info));
	EXPECT_EQ(m.getShader(), CMaterial::Normal);
	EXPECT_EQ(m.getSrcBlend(), CMaterial::srcalpha);
	EXPECT_EQ(m.getDstBlend(), CMaterial::invsrcalpha);
	EXPECT_FALSE(info.AlphaVertex);
	EXPECT_TRUE(m.isLighted());
}

TEST(NelMaterialBuild, PerPixelLighting)
{
	CMaterial m;
	SMaterialInfo info;
	ASSERT_TRUE(build(bitmapMaterial(ShaderPerPixelLighting), m, info));
	EXPECT_EQ(m.getShader(), CMaterial::PerPixelLighting);
	CMaterial n;
	SMaterialInfo ninfo;
	ASSERT_TRUE(build(bitmapMaterial(ShaderPerPixelLightingNoSpec), n, ninfo));
	EXPECT_EQ(n.getShader(), CMaterial::PerPixelLightingNoSpec);
}

TEST(NelMaterialBuild, SelfIllumColorAndNonConstantDiffuse)
{
	CMaterialParams p = bitmapMaterial(ShaderNormal);
	p.bUseSelfIllumColor = true;
	p.cSelfIllumColor = CColorF(0.f, 0.f, 1.f);
	CMaterial m;
	SMaterialInfo info;
	ASSERT_TRUE(build(p, m, info));
	EXPECT_EQ(m.getEmissive(), CRGBA(0, 0, 255, 255));

	// A diffuse that was not a stored constant: the exporter's white diffuse, black emissive
	p.bUseSelfIllumColor = false;
	p.pSelfIllumAmount = 1.f;
	p.cDiffuse = CColorF(1.f, 1.f, 1.f);
	p.addNote(P_cDiffuse, "controller-backed");
	CMaterial n;
	SMaterialInfo ninfo;
	ASSERT_TRUE(build(p, n, ninfo));
	EXPECT_EQ(n.getDiffuse(), CRGBA(255, 255, 255, 255));
	EXPECT_EQ(n.getEmissive(), CRGBA(0, 0, 0, 255));
}

TEST(NelMaterialBuild, UnsupportedAndCubeTexMaps)
{
	CMaterialParams p = bitmapMaterial(ShaderNormal);
	p.Slots[0].Kind = TexMapUnsupported;
	p.Slots[0].ClassName = "(0x7, 0x0)";
	p.Slots[1].Enabled = true;
	p.Slots[1].Kind = TexMapCube;
	p.Slots[1].CubeFiles[0] = "px.tga";
	p.Slots[1].CubeFiles[5] = "R:\\graphics\\nz.tga";
	CMaterial m;
	SMaterialInfo info;
	CBuildReport report;
	ASSERT_TRUE(build(p, m, info, &report));
	EXPECT_EQ(m.getTexture(0), nullptr);
	ASSERT_EQ(report.Warnings.size(), 2u);
	EXPECT_EQ(report.Warnings[0], "texmap class (0x7, 0x0) not supported");
	EXPECT_EQ(report.Warnings[1], "cube texture with 4 of its 6 faces without a file name");
	// An unsupported texmap has no UV channel: texgen, as the exporter always did
	EXPECT_TRUE(m.getTexCoordGen(0));
	ASSERT_EQ(info.RemapChannel.size(), 2u);
	EXPECT_EQ(info.RemapChannel[0].IndexInMaxMaterial, UVGenMissing);
	NL3D::CTextureCube *cube = dynamic_cast<NL3D::CTextureCube *>(m.getTexture(1));
	ASSERT_NE(cube, nullptr);
	EXPECT_EQ(fileOf(cube->getTexture(NL3D::CTextureCube::positive_x)), "px.tga");
	EXPECT_EQ(fileOf(cube->getTexture(NL3D::CTextureCube::negative_z)), "nz.tga");
	// a face without a file name is a file texture without one, as a bitmap without a file name
	EXPECT_EQ(fileOf(cube->getTexture(NL3D::CTextureCube::negative_x)), "");
	EXPECT_EQ(cube->getWrapS(), NL3D::ITexture::Clamp);
	EXPECT_EQ(cube->getMinFilter(), NL3D::ITexture::LinearMipMapOff);
}

TEST(NelMaterialBuild, TexMapsWithoutFilesWarn)
{
	// a bitmap, a multi bitmap and a cube without a file each say so, as the one texmap of a slot
	const NLMTL::TTexMapKind kinds[] = { TexMapBitmap, TexMapMultiBitmap, TexMapCube };
	const char *warnings[] = { "bitmap texture without file name", "multi bitmap texture without file names", "cube texture without file names" };
	for (uint k = 0; k < 3; ++k)
	{
		SCOPED_TRACE(warnings[k]);
		CMaterialParams p = bitmapMaterial(ShaderNormal);
		p.Slots[0].resetTexMap();
		p.Slots[0].Kind = kinds[k];
		CMaterial m;
		SMaterialInfo info;
		CBuildReport report;
		ASSERT_TRUE(build(p, m, info, &report));
		ASSERT_EQ(report.Warnings.size(), 1u);
		EXPECT_EQ(report.Warnings[0], warnings[k]);
	}
	// a multi bitmap with one file set builds without a word
	CMaterialParams p = bitmapMaterial(ShaderNormal);
	p.Slots[0].resetTexMap();
	p.Slots[0].Kind = TexMapMultiBitmap;
	p.Slots[0].MultiFiles[2] = "c.tga";
	CMaterial m;
	SMaterialInfo info;
	CBuildReport report;
	ASSERT_TRUE(build(p, m, info, &report));
	EXPECT_TRUE(report.Warnings.empty()) << report.Warnings[0];
}

TEST(NelMaterialBuild, CheckValues)
{
	CMaterialParams p = bitmapMaterial(ShaderNormal);
	p.Stages[2].iAlphaArg1Operand = 1; // RGB: NL3D asserts on it
	p.Stages[0].iTextureShader = 17;
	p.iBlendSrcFunc = 11;
	CMaterial m;
	SMaterialInfo info;
	CBuildReport report;
	EXPECT_FALSE(build(p, m, info, &report));
	ASSERT_EQ(report.Errors.size(), 3u);
	EXPECT_NE(report.Errors[0].find("iBlendSrcFunc is 11"), std::string::npos) << report.Errors[0];
	EXPECT_NE(report.Errors[1].find("iTextureShader_1 is 17"), std::string::npos) << report.Errors[1];
	EXPECT_NE(report.Errors[2].find("iAlphaArg1Operand_3 is 1"), std::string::npos) << report.Errors[2];

	// The combiner is only checked under the Normal shader; the shader type always
	applyShaderType(p, ShaderSpecular);
	p.iBlendSrcFunc = 1;
	p.iShaderType = 0;
	std::vector<std::string> errors;
	checkBuildValues(p, CBuildOptions(), errors);
	ASSERT_EQ(errors.size(), 1u);
	EXPECT_NE(errors[0].find("iShaderType is 0"), std::string::npos);

	// Without the check an unknown shader type builds as Normal with a warning (the exporters)
	p.Stages[2].iAlphaArg1Operand = 3;
	p.Stages[0].iTextureShader = 1;
	CBuildOptions o;
	o.CheckValues = false;
	CMaterial n;
	SMaterialInfo ninfo;
	CBuildReport nreport;
	ASSERT_TRUE(buildMaterial(p, CBaseNameResolver(), o, n, ninfo, &nreport));
	EXPECT_EQ(n.getShader(), CMaterial::Normal);
	ASSERT_EQ(nreport.Warnings.size(), 1u);
	EXPECT_EQ(nreport.Warnings[0], "unknown iShaderType 0");
}

TEST(NelMaterialBuild, PlacementMatrix)
{
	// uv' = uv * matrix, the rows of the matrix being what U, V and W give and the last row what is added; the values
	// are worked out by hand from the rule (the offset taken off, then about the middle of the map the turns, then the
	// tiling), and the cases are those the shapes of the reference exporter plugin show
	CTextureSlot s;
	EXPECT_TRUE(placementMatrix(s) == CUVMatrix::identity());
	// a quarter turn about W turns the map about its middle: (u, v) goes to (1 - v, u)
	s.WAngle = (float)(NLMISC::Pi / 2);
	CUVMatrix r = placementMatrix(s);
	EXPECT_NEAR(r.m[0][0], 0.f, 1e-6f);
	EXPECT_NEAR(r.m[0][1], 1.f, 1e-6f);
	EXPECT_NEAR(r.m[1][0], -1.f, 1e-6f);
	EXPECT_NEAR(r.m[1][1], 0.f, 1e-6f);
	EXPECT_NEAR(r.m[3][0], 1.f, 1e-6f);
	EXPECT_NEAR(r.m[3][1], 0.f, 1e-6f);
	// a tiling keeps the middle of the map where it is: u' = 2u - 0.5, v' = 3v - 1
	CTextureSlot tiled;
	tiled.UTiling = 2.f;
	tiled.VTiling = 3.f;
	r = placementMatrix(tiled);
	EXPECT_EQ(r.m[0][0], 2.f);
	EXPECT_EQ(r.m[1][1], 3.f);
	EXPECT_EQ(r.m[0][1], 0.f);
	EXPECT_EQ(r.m[1][0], 0.f);
	EXPECT_EQ(r.m[3][0], -0.5f);
	EXPECT_EQ(r.m[3][1], -1.f);
	// an offset is taken off: the map moves along U by 0.09 of its width, so u' = u - 0.09
	CTextureSlot moved;
	moved.UOffset = 0.09f;
	moved.VOffset = -0.25f;
	r = placementMatrix(moved);
	EXPECT_EQ(r.m[0][0], 1.f);
	EXPECT_EQ(r.m[1][1], 1.f);
	EXPECT_NEAR(r.m[3][0], -0.09f, 1e-6f);
	EXPECT_NEAR(r.m[3][1], 0.25f, 1e-6f);
	// a half turn about U turns V over about the middle: v' = 1 - v
	CTextureSlot over;
	over.UAngle = (float)NLMISC::Pi;
	r = placementMatrix(over);
	EXPECT_NEAR(r.m[0][0], 1.f, 1e-6f);
	EXPECT_NEAR(r.m[1][1], -1.f, 1e-6f);
	EXPECT_NEAR(r.m[3][0], 0.f, 1e-6f);
	EXPECT_NEAR(r.m[3][1], 1.f, 1e-6f);
	// all three: an offset of 0.25 and 0.5, a quarter turn about W, a tiling of 2 by 3. With x = u - 0.25 - 0.5 and
	// y = v - 0.5 - 0.5: turned to (-y, x), tiled to (-2y, 3x), then the middle back: u' = -2v + 2.5, v' = 3u - 1.75
	CTextureSlot all;
	all.UTiling = 2.f;
	all.VTiling = 3.f;
	all.WAngle = (float)(NLMISC::Pi / 2);
	all.UOffset = 0.25f;
	all.VOffset = 0.5f;
	r = placementMatrix(all);
	EXPECT_NEAR(r.m[0][0], 0.f, 1e-6f);
	EXPECT_NEAR(r.m[0][1], 3.f, 1e-6f);
	EXPECT_NEAR(r.m[1][0], -2.f, 1e-6f);
	EXPECT_NEAR(r.m[1][1], 0.f, 1e-6f);
	EXPECT_NEAR(r.m[3][0], 2.5f, 1e-6f);
	EXPECT_NEAR(r.m[3][1], -1.75f, 1e-6f);
	CBaseNameResolver res;
	EXPECT_EQ(res.textureFileName("R:\\graphics\\a\\b.tga"), "b.tga");
	EXPECT_EQ(res.textureFileName("b.tga"), "b.tga");
}

TEST(NelMaterialBuild, ATurnAboutUOrVGoesThroughTheThirdCoordinate)
{
	// The UVs the reference exporter plugin writes for a plane (third coordinate 0) whose map has a U tiling of 2 and
	// one angle, as measured: the numbers below are those of the exported planes, to three decimals
	const auto at = [](const CUVMatrix &m, float u, float v, float w, float &outU, float &outV) {
		outU = u * m.m[0][0] + v * m.m[1][0] + w * m.m[2][0] + m.m[3][0];
		outV = u * m.m[0][1] + v * m.m[1][1] + w * m.m[2][1] + m.m[3][1];
	};
	const float corners[4][2] = { { 0.f, 0.f }, { 1.f, 0.f }, { 0.f, 1.f }, { 1.f, 1.f } };
	const float degree = (float)(NLMISC::Pi / 180.0);
	CTextureSlot uTurn;
	uTurn.UTiling = 2.f;
	uTurn.UAngle = 30.f * degree;
	CTextureSlot vTurn;
	vTurn.UTiling = 2.f;
	vTurn.VAngle = 40.f * degree;
	CTextureSlot wTurn;
	wTurn.UTiling = 2.f;
	wTurn.WAngle = 30.f * degree;
	for (uint c = 0; c < 4; ++c)
	{
		const float u = corners[c][0], v = corners[c][1];
		float pu, pv;
		// a U angle of 30 degrees: u' = 2u - 0.5, v' = 0.866v + 0.317
		at(placementMatrix(uTurn), u, v, 0.f, pu, pv);
		EXPECT_NEAR(pu, 2.f * u - 0.5f, 1e-3f) << c;
		EXPECT_NEAR(pv, 0.866f * v + 0.317f, 1e-3f) << c;
		// a V angle of 40 degrees: u' = 1.532u - 0.909, v' = v
		at(placementMatrix(vTurn), u, v, 0.f, pu, pv);
		EXPECT_NEAR(pu, 1.532f * u - 0.909f, 1e-3f) << c;
		EXPECT_NEAR(pv, v, 1e-3f) << c;
		// a W angle of 30 degrees: u' = 1.732u - v + 0.134, v' = 0.5u + 0.866v - 0.183
		at(placementMatrix(wTurn), u, v, 0.f, pu, pv);
		EXPECT_NEAR(pu, 1.732f * u - v + 0.134f, 1e-3f) << c;
		EXPECT_NEAR(pv, 0.5f * u + 0.866f * v - 0.183f, 1e-3f) << c;
	}
	// the third coordinate at its middle stays out of a turn about U: v' = cos a (v - 1/2) + 1/2
	float pu, pv;
	at(placementMatrix(uTurn), 0.25f, 1.f, 0.5f, pu, pv);
	EXPECT_NEAR(pv, 0.866f * 0.5f + 0.5f, 1e-3f);
	// a map without a turn about U or V takes nothing from the third coordinate, and gives it back as it is
	const CUVMatrix flat = placementMatrix(wTurn);
	EXPECT_EQ(flat.m[2][0], 0.f);
	EXPECT_EQ(flat.m[2][1], 0.f);
	EXPECT_EQ(flat.m[2][2], 1.f);
	EXPECT_EQ(flat.m[3][2], 0.f);
}

TEST(NelMaterialBuild, ThePlacementOfAMapTheSlotAloneHoldsIsExportedAsTheFileHasIt)
{
	// Who holds the map decides nothing: the placement is in the UV matrix of the stage (which the mesh build bakes,
	// or the texture matrix of a material that exports it) for a map the slot alone holds as for any other, and
	// nothing is said of it
	CMaterialParams p = bitmapMaterial(ShaderNormal);
	p.Slots[0].Name = "Map #83";
	p.Slots[0].File = "R:\\graphics\\tr-os.png";
	p.Slots[0].WAngle = (float)NLMISC::Pi;
	const CUVMatrix halfTurn = placementMatrix(p.Slots[0]);
	ASSERT_FALSE(halfTurn == CUVMatrix::identity());
	for (int holder = 0; holder < 3; ++holder)
	{
		p.Slots[0].Facts.MapHolder = (TMapHolder)holder;
		for (int matrix = 0; matrix < 2; ++matrix)
		{
			SCOPED_TRACE(testing::Message() << "holder " << holder << ", texture matrix " << matrix);
			p.bExportTextureMatrix = matrix != 0;
			CMaterial m;
			SMaterialInfo info;
			CBuildReport report;
			ASSERT_TRUE(build(p, m, info, &report));
			ASSERT_EQ(info.RemapChannel.size(), 1u);
			EXPECT_TRUE(info.RemapChannel[0].UVMatrix == halfTurn);
			if (matrix)
			{
				ASSERT_TRUE(m.isUserTexMatEnabled(0));
				float has[16], want[16];
				m.getUserTexMat(0).get(has);
				uvMatrixToNel(halfTurn).get(want);
				EXPECT_EQ(0, memcmp(has, want, sizeof(has)));
			}
			EXPECT_TRUE(report.Warnings.empty()) << report.Warnings[0];
			EXPECT_TRUE(placementFate(p, 0).Used);
			EXPECT_EQ(placementFate(p, 0).ReadsSlot, -1);
		}
	}
}

TEST(NelMaterialBuild, WhatTheMeshCarriesAsATextureMatrix)
{
	// NeL's coordinates (V from the top) of an object without placement and crop, through the matrix: what the mesh
	// build gives the same corner. A tiling of 2 by 4 about the middle, an offset of 0.25 along V and a crop to the
	// right half, upper three quarters
	CTextureSlot slot;
	slot.UTiling = 2.f;
	slot.VTiling = 4.f;
	slot.VOffset = 0.25f;
	SMaterialDesc entry;
	entry.UVMatrix = placementMatrix(slot);
	entry.CropU = 0.5f;
	entry.CropV = 0.f;
	entry.CropW = 0.5f;
	entry.CropH = 0.75f;
	const float corners[3][2] = { { 0.f, 0.f }, { 1.f, 0.25f }, { 0.3f, 1.f } };
	for (uint c = 0; c < 3; ++c)
	{
		SCOPED_TRACE(c);
		const float u = corners[c][0], nelV = corners[c][1];
		// as the mesh build has it: the coordinate of the map channel (v from the bottom) placed, then cropped
		const float v = 1.f - nelV;
		const float placedU = 2.f * (u - 0.5f) + 0.5f, placedV = 4.f * (v - 0.25f - 0.5f) + 0.5f;
		const float meshU = placedU * 0.5f + 0.5f, meshV = (1.f - placedV) * 0.75f + 0.f;
		const NLMISC::CVector both = meshSideMatrix(entry, true, true) * NLMISC::CVector(u, nelV, 0.f);
		EXPECT_NEAR(both.x, meshU, 1e-5f);
		EXPECT_NEAR(both.y, meshV, 1e-5f);
		// the placement alone, the crop alone, neither
		const NLMISC::CVector placedOnly = meshSideMatrix(entry, false, true) * NLMISC::CVector(u, nelV, 0.f);
		EXPECT_NEAR(placedOnly.x, placedU, 1e-5f);
		EXPECT_NEAR(placedOnly.y, 1.f - placedV, 1e-5f);
		const NLMISC::CVector croppedOnly = meshSideMatrix(entry, true, false) * NLMISC::CVector(u, nelV, 0.f);
		EXPECT_NEAR(croppedOnly.x, u * 0.5f + 0.5f, 1e-5f);
		EXPECT_NEAR(croppedOnly.y, nelV * 0.75f, 1e-5f);
		const NLMISC::CVector plain = meshSideMatrix(entry, false, false) * NLMISC::CVector(u, nelV, 0.f);
		EXPECT_EQ(plain.x, u);
		EXPECT_EQ(plain.y, nelV);
	}
}

TEST(NelMaterialBuild, AnAnimatedCoordinateOfAFileSavedAtAnotherTimeIsTheSlotsValue)
{
	// A file saved at another time than frame 0: the reader put the value there into the slot and marked the track, whose
	// keys do not give it
	CMaterialParams p = bitmapMaterial(ShaderNormal);
	p.Slots[0].VOffset = 0.5f;
	CParamTrack &track = p.Slots[0].Tracks[TexMatVOffset];
	track.Keys.push_back(CTrackKey(0, 0.25f));
	track.Keys.push_back(CTrackKey(1600, 1.25f));
	float v = 99.f;
	ASSERT_TRUE(trackValueAtFileTime(track, v));
	EXPECT_EQ(v, 0.25f);
	track.AtTime = true;
	EXPECT_FALSE(trackValueAtFileTime(track, v));
	EXPECT_EQ(placementAtFileTime(p.Slots[0]).VOffset, 0.5f);
	EXPECT_EQ(animatedPlacementText(p.Slots[0]), "");
	EXPECT_FALSE(track.empty());
	CParamTrack unmarked = track;
	unmarked.AtTime = false;
	EXPECT_TRUE(unmarked != track);
	// the mark goes with the material script of a converted file, and comes back
	NLGLTF::CJsonValue obj;
	scriptParamsToJson(p, obj);
	CMaterialParams back;
	CScriptJsonReport report;
	ASSERT_TRUE(scriptParamsFromJson(obj, back, report));
	EXPECT_TRUE(back.Slots[0].Tracks[TexMatVOffset].AtTime);
	EXPECT_TRUE(back.Slots[0].Tracks[TexMatVOffset] == track);
	EXPECT_FALSE(back.Slots[0].Tracks[TexMatUOffset].AtTime);
}

TEST(NelMaterialBuild, AnAnimatedCoordinateIsTakenAtFrameZero)
{
	// the value of a track at frame 0, as the .max library reads the controller there
	CParamTrack track;
	float v = 99.f;
	EXPECT_FALSE(trackValueAtFileTime(track, v));
	track.Keys.push_back(CTrackKey(-800, 1.f));
	track.Keys.push_back(CTrackKey(800, 3.f));
	track.Keys.push_back(CTrackKey(1600, 7.f));
	ASSERT_TRUE(trackValueAtFileTime(track, v));
	EXPECT_EQ(v, 2.f); // a Linear track, between two keys
	track.Interpolation = CParamTrack::Bezier;
	ASSERT_TRUE(trackValueAtFileTime(track, v));
	EXPECT_EQ(v, 1.f); // a Bezier track: the earlier key
	track.Interpolation = CParamTrack::Other;
	EXPECT_FALSE(trackValueAtFileTime(track, v));
	track.Interpolation = CParamTrack::Linear;
	track.Keys[1].Time = 0;
	ASSERT_TRUE(trackValueAtFileTime(track, v));
	EXPECT_EQ(v, 3.f); // a key at frame 0
	track.Keys.clear();
	track.Keys.push_back(CTrackKey(160, 0.25f));
	track.Keys.push_back(CTrackKey(320, 0.75f));
	ASSERT_TRUE(trackValueAtFileTime(track, v));
	EXPECT_EQ(v, 0.25f); // every key after frame 0: the first
	track.Keys[0].Time = -320;
	track.Keys[1].Time = -160;
	ASSERT_TRUE(trackValueAtFileTime(track, v));
	EXPECT_EQ(v, 0.75f); // every key before it: the last

	// the placement of the export has that value, the slot keeps the one it stores, and the build says it per map
	CMaterialParams p = bitmapMaterial(ShaderNormal);
	p.Slots[0].Name = "Map #7";
	p.Slots[0].File = "wave.png";
	p.Slots[0].Tracks[TexMatVOffset].Keys.push_back(CTrackKey(0, 0.25f));
	p.Slots[0].Tracks[TexMatVOffset].Keys.push_back(CTrackKey(1600, 1.25f));
	EXPECT_EQ(p.Slots[0].VOffset, 0.f);
	EXPECT_EQ(placementAtFileTime(p.Slots[0]).VOffset, 0.25f);
	EXPECT_EQ(placementMatrix(p.Slots[0]).m[3][1], -0.25f);
	EXPECT_EQ(animatedPlacementText(p.Slots[0]), "V offset (Linear Float, 0.25 at frame 0)");
	CMaterial m;
	SMaterialInfo info;
	CBuildReport report;
	ASSERT_TRUE(build(p, m, info, &report));
	ASSERT_EQ(info.RemapChannel.size(), 1u);
	EXPECT_EQ(info.RemapChannel[0].UVMatrix.m[3][1], -0.25f);
	ASSERT_EQ(report.Warnings.size(), 1u);
	EXPECT_EQ(report.Warnings[0], "texture slot 1 'Map #7' (wave.png): V offset (Linear Float, 0.25 at frame 0) is animated in the file and the material does not "
	                              "export its texture matrix: the value at frame 0 is baked into the texture coordinates of the mesh, the animation is not exported");
	// with the texture matrix exported, the matrix starts there and the track plays: nothing to say
	p.bExportTextureMatrix = true;
	CMaterial m2;
	SMaterialInfo info2;
	CBuildReport report2;
	ASSERT_TRUE(build(p, m2, info2, &report2));
	EXPECT_TRUE(report2.Warnings.empty());
	float has[16], want[16];
	m2.getUserTexMat(0).get(has);
	CTextureSlot started;
	started.VOffset = 0.25f;
	uvMatrixToNel(placementMatrix(started)).get(want);
	EXPECT_EQ(0, memcmp(has, want, sizeof(has)));
}

TEST(NelMaterialBuild, TheFactsOfTheFileAboutAPlacementAreSaidPerMap)
{
	CMaterialParams p = bitmapMaterial(ShaderNormal);
	p.Slots[0].Name = "Map #100";
	p.Slots[0].File = "ecume01.png";
	p.Slots[0].UTiling = 300.f;
	p.Slots[0].Facts.AnimatedRead = "V angle (Bezier Float, 0.25 at frame 0)";
	p.Slots[0].Facts.AnimatedNotRead = "U angle (TCB Float)";
	p.Slots[0].Facts.UnreadPlacement = "U mirror, Environ mapping (screen)";
	p.Slots[0].Facts.UnreadUnlikeReference = "real-world scale";
	p.Slots[0].Facts.UnreadNotKnown = "noise";
	CMaterial m;
	SMaterialInfo info;
	CBuildReport report;
	ASSERT_TRUE(build(p, m, info, &report));
	// where the export differs from what the file says: warnings
	ASSERT_EQ(report.Warnings.size(), 4u);
	EXPECT_EQ(report.Warnings[0], "texture slot 1 'Map #100' (ecume01.png): V angle (Bezier Float, 0.25 at frame 0) is animated in the file and the material does not "
	                              "export its texture matrix: the value at frame 0 is baked into the texture coordinates of the mesh, the animation is not exported");
	EXPECT_EQ(report.Warnings[1], "texture slot 1 'Map #100' (ecume01.png): U angle (TCB Float) is driven by a controller the export does not evaluate: the default (0 "
	                              "for an offset or an angle, 1 for a tiling) goes into the texture coordinates of the mesh instead. A Linear Float or Bezier Float "
	                              "controller, or a constant, is read");
	const std::string alone = ": in the texture coordinates of the mesh the map is on its map channel with its offset, its tiling and its angles alone (offset 0 0, "
	                          "tiling 300 1, angles 0 0 0)";
	EXPECT_EQ(report.Warnings[2], "texture slot 1 'Map #100' (ecume01.png): its placement stores real-world scale, which this export leaves out and the reference "
	                              "exporter plugin puts into the texture coordinates of a mesh"
	        + alone);
	EXPECT_EQ(report.Warnings[3], "texture slot 1 'Map #100' (ecume01.png): its placement stores noise, which is not exported (what the reference exporter plugin makes "
	                              "of it is not measured)"
	        + alone);
	// a setting left out as the reference exporter plugin leaves it out: a note, the export gives what the plugin gives
	ASSERT_EQ(report.Notes.size(), 1u);
	EXPECT_EQ(report.Notes[0], "texture slot 1 'Map #100' (ecume01.png): its placement stores U mirror, Environ mapping (screen), which is not exported, as in the "
	                           "shapes written by the reference exporter plugin"
	        + alone);
	// a material that exports its texture matrix plays the animation: nothing is said of a coordinate that is read
	p.bExportTextureMatrix = true;
	CMaterial m2;
	SMaterialInfo info2;
	CBuildReport report2;
	ASSERT_TRUE(build(p, m2, info2, &report2));
	ASSERT_EQ(report2.Warnings.size(), 3u);
	ASSERT_EQ(report2.Notes.size(), 1u);
	EXPECT_NE(report2.Warnings[0].find("U angle (TCB Float) is driven by a controller the export does not evaluate"), std::string::npos);
	EXPECT_NE(report2.Warnings[0].find("goes into the texture matrix of the material instead"), std::string::npos);
	// a slot whose coordinates are generated takes none from the mesh: nothing of its placement is said
	p.bExportTextureMatrix = false;
	p.Slots[0].TexGen = true;
	CMaterial m3;
	SMaterialInfo info3;
	CBuildReport report3;
	ASSERT_TRUE(build(p, m3, info3, &report3));
	EXPECT_TRUE(report3.Warnings.empty());
	EXPECT_TRUE(report3.Notes.empty());
	EXPECT_FALSE(placementFate(p, 0).Used);
	// the facts are no parameters: two slots that differ in them alone are the same slot
	CTextureSlot a, b;
	b.Facts.MapHolder = MapHolderSlotAlone;
	b.Facts.StandardMapOff = true;
	b.Facts.UnreadPlacement = "Environ mapping (spherical)";
	b.Facts.UnreadUnlikeReference = "UVW axes VW";
	b.Facts.UnreadNotKnown = "flags bit 29";
	EXPECT_TRUE(a == b);
	b.resetTexMap();
	EXPECT_EQ(b.Facts.MapHolder, MapHolderNotKnown);
	EXPECT_FALSE(b.Facts.StandardMapOff);
	EXPECT_TRUE(b.Facts.UnreadPlacement.empty());
	EXPECT_TRUE(b.Facts.UnreadUnlikeReference.empty());
	EXPECT_TRUE(b.Facts.UnreadNotKnown.empty());
}

TEST(NelMaterialBuild, AMapOnTheMapChannelOfAnEarlierTextureIsNotedWithItsPlacement)
{
	// the two beam shapes of the corpus: texture 2 on the map channel of texture 1, with a tiling of its own
	CMaterialParams p = bitmapMaterial(ShaderNormal);
	p.Slots[1].Enabled = true;
	p.Slots[1].Kind = TexMapBitmap;
	p.Slots[1].Name = "Map #2";
	p.Slots[1].File = "noiseb.png";
	p.Slots[1].UTiling = 0.2f;
	{
		CMaterial m;
		SMaterialInfo info;
		ASSERT_TRUE(build(p, m, info));
		EXPECT_EQ(info.UVRouting[1], 0);
		ASSERT_EQ(info.RoutedPlacementStages.size(), 1u);
		EXPECT_EQ(info.RoutedPlacementStages[0], 1);
		ASSERT_EQ(info.RoutedPlacementNotes.size(), 1u);
		EXPECT_EQ(info.RoutedPlacementNotes[0], "texture slot 2 'Map #2' (noiseb.png): it has the map channel of an earlier texture (map channel 1), so the mesh stores those "
		                                        "texture coordinates once, with the placement and crop of that texture; its own placement (offset 0 0, tiling 0.2 1, angles 0 "
		                                        "0 0) and crop are not exported. Give the map a map channel of its own, or have the material export its texture matrix");
		EXPECT_EQ(placementFate(p, 1).ReadsSlot, 0);
		EXPECT_EQ(placementFate(p, 0).ReadsSlot, -1);
	}
	// the same placement as the earlier texture: nothing is lost
	p.Slots[0].UTiling = 0.2f;
	{
		CMaterial m;
		SMaterialInfo info;
		ASSERT_TRUE(build(p, m, info));
		EXPECT_EQ(info.UVRouting[1], 0);
		EXPECT_TRUE(info.RoutedPlacementStages.empty());
		EXPECT_EQ(placementFate(p, 1).ReadsSlot, -1);
	}
	p.Slots[0].UTiling = 1.f;
	// a material that exports its texture matrix gives each stage its matrix: nothing is lost
	p.bExportTextureMatrix = true;
	{
		CMaterial m;
		SMaterialInfo info;
		ASSERT_TRUE(build(p, m, info));
		EXPECT_TRUE(info.RoutedPlacementStages.empty());
		EXPECT_EQ(placementFate(p, 1).ReadsSlot, -1);
		EXPECT_TRUE(placementFate(p, 1).InTextureMatrix);
	}
	p.bExportTextureMatrix = false;
	// a map channel of its own: its own UV set
	p.Slots[1].MapChannel = 2;
	{
		CMaterial m;
		SMaterialInfo info;
		ASSERT_TRUE(build(p, m, info));
		EXPECT_EQ(info.UVRouting[1], 1);
		EXPECT_TRUE(info.RoutedPlacementStages.empty());
		EXPECT_EQ(placementFate(p, 1).ReadsSlot, -1);
	}
}
