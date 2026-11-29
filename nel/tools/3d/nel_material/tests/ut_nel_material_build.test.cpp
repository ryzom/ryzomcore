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
#include <string>

#include <nel/3d/material.h>
#include <nel/3d/texture_cube.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/texture_multi_file.h>

#include "../material_build.h"
#include "../material_catalogue.h"
#include "../material_logic.h"
#include "../material_params.h"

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
	// Texture matrix on every built stage: u' = 2u + 0.25, v' = 2v - 1.5 in NeL's UV origin
	EXPECT_TRUE(info.TextureMatrixEnabled);
	ASSERT_TRUE(m.isUserTexMatEnabled(0));
	ASSERT_TRUE(m.isUserTexMatEnabled(1));
	EXPECT_FALSE(m.isUserTexMatEnabled(2));
	NLMISC::CVector a = m.getUserTexMat(0) * NLMISC::CVector(0.f, 0.f, 0.f);
	NLMISC::CVector b = m.getUserTexMat(0) * NLMISC::CVector(1.f, 1.f, 0.f);
	EXPECT_NEAR(a.x, 0.25f, 1e-6f);
	EXPECT_NEAR(a.y, -1.5f, 1e-6f);
	EXPECT_NEAR(b.x, 2.25f, 1e-6f);
	EXPECT_NEAR(b.y, 0.5f, 1e-6f);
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
	EXPECT_EQ(cube->getTexture(NL3D::CTextureCube::negative_x), nullptr);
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
	CTextureSlot s;
	EXPECT_TRUE(placementMatrix(s) == CUVMatrix::identity());
	s.WAngle = (float)(NLMISC::Pi / 2);
	CUVMatrix r = placementMatrix(s);
	EXPECT_NEAR(r.m[0][0], 0.f, 1e-6f);
	EXPECT_NEAR(r.m[0][1], 1.f, 1e-6f);
	EXPECT_NEAR(r.m[1][0], -1.f, 1e-6f);
	CBaseNameResolver res;
	EXPECT_EQ(res.textureFileName("R:\\graphics\\a\\b.tga"), "b.tga");
	EXPECT_EQ(res.textureFileName("b.tga"), "b.tga");
}
