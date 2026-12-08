/**
 * \file ut_nel_material_logic.test.cpp
 * \brief The NeL Material script's behaviour: derived flags per shader type, the presets' exact
 * values, a new material's parameters, the enable rules of the rollouts.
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

#include <string>
#include <vector>

#include "../material_catalogue.h"
#include "../material_logic.h"
#include "../material_params.h"

using namespace NLMTL;

namespace {

// Every combiner field of every stage set to a value no preset writes, every slot enabled.
CMaterialParams poisoned()
{
	CMaterialParams p;
	for (uint s = 0; s < NumStages; ++s)
	{
		for (uint f = 0; f < NumStageFields; ++f)
		{
			TParamId id = stageParam(s, (TStageField)f);
			if (f == StageConstant)
				setParam(p, id, CParamValue::fromColor(CColorF(0.5f, 0.5f, 0.5f)));
			else
				setParam(p, id, CParamValue::fromInt(9));
		}
	}
	for (uint i = 0; i < NumTextureSlots; ++i)
		p.Slots[i].Enabled = true;
	return p;
}

struct CExpect
{
	uint Stage;
	TStageField Field;
	sint32 Value;
};

void expectStage(const CMaterialParams &p, const std::vector<CExpect> &expected)
{
	// The listed fields have their values, every other combiner integer keeps the poison value 9
	for (uint s = 0; s < NumStages; ++s)
	{
		for (uint f = 1; f < NumStageFields; ++f)
		{
			sint32 want = 9;
			for (const CExpect &e : expected)
				if (e.Stage == s && e.Field == (TStageField)f) want = e.Value;
			EXPECT_EQ(getParam(p, stageParam(s, (TStageField)f)).asInt(), want) << paramInfo(stageParam(s, (TStageField)f)).Name;
		}
		EXPECT_EQ(p.Stages[s].cConstant, CColorF(0.5f, 0.5f, 0.5f));
	}
}

void expectSlots(const CMaterialParams &p, uint enabledCount)
{
	for (uint i = 0; i < NumTextureSlots; ++i)
		EXPECT_EQ(p.Slots[i].Enabled, i < enabledCount) << "slot " << i + 1;
}

// The "slot 1 modulate" set M1 of presets 1 to 4
std::vector<CExpect> m1()
{
	return {
		{ 0, StageRgbOperation, 2 }, { 0, StageRgbArg0, 1 }, { 0, StageRgbArg1, 2 }, { 0, StageRgbArg0Operand, 1 }, { 0, StageRgbArg1Operand, 1 },
		{ 0, StageAlphaOperation, 2 }, { 0, StageAlphaArg0, 1 }, { 0, StageAlphaArg1, 2 }, { 0, StageAlphaArg0Operand, 3 }, { 0, StageAlphaArg1Operand, 3 },
		{ 0, StageTextureShader, 1 }
	};
}

std::vector<CExpect> join(std::vector<CExpect> a, const std::vector<CExpect> &b)
{
	a.insert(a.end(), b.begin(), b.end());
	return a;
}

} // namespace

TEST(NelMaterialLogic, DerivedFlagsPerShaderType)
{
	struct CRow
	{
		sint32 Type;
		bool L, W, U, S, N, P;
	};
	const CRow rows[] = {
		{ 1, false, false, false, false, true, false },
		{ 2, false, false, false, false, false, false },
		{ 3, false, false, true, false, false, false },
		{ 4, true, false, false, false, false, false },
		{ 5, false, false, false, true, false, false },
		{ 6, false, true, false, false, false, false },
		{ 7, false, false, false, false, false, true },
		// The script declared "no specular" as 7 too and set no flag for 8; the flag is set
		{ 8, false, false, false, false, false, true },
		{ 0, false, false, false, false, false, false },
		{ 9, false, false, false, false, false, false },
	};
	for (const CRow &r : rows)
	{
		SCOPED_TRACE(r.Type);
		CDerivedFlags f = derivedFlags(r.Type);
		EXPECT_EQ(f.bLightMap, r.L);
		EXPECT_EQ(f.bWater, r.W);
		EXPECT_EQ(f.bUserColor, r.U);
		EXPECT_EQ(f.bSpecular, r.S);
		EXPECT_EQ(f.bNormalShader, r.N);
		EXPECT_EQ(f.bPerPixelLightingShader, r.P);

		CMaterialParams p;
		p.bLightMap = p.bWater = p.bUserColor = p.bSpecular = p.bNormalShader = p.bPerPixelLightingShader = true;
		applyShaderType(p, r.Type);
		EXPECT_EQ(p.iShaderType, r.Type);
		EXPECT_EQ(p.bLightMap, r.L);
		EXPECT_EQ(p.bWater, r.W);
		EXPECT_EQ(p.bUserColor, r.U);
		EXPECT_EQ(p.bSpecular, r.S);
		EXPECT_EQ(p.bNormalShader, r.N);
		EXPECT_EQ(p.bPerPixelLightingShader, r.P);
		EXPECT_TRUE(shaderTypeChanges(p, r.Type).empty()) << "applying the same shader again changes nothing";
	}
	EXPECT_EQ(materialStageCount(ShaderUserColor), 1u);
	EXPECT_EQ(materialStageCount(ShaderLightMap), 1u);
	EXPECT_EQ(materialStageCount(ShaderSpecular), 2u);
	EXPECT_EQ(materialStageCount(ShaderNormal), 4u);
	EXPECT_EQ(materialStageCount(ShaderWater), 4u);
}

TEST(NelMaterialLogic, ShaderTypeChangeListsOnlyChanges)
{
	CMaterialParams p = newMaterialParams("m");
	std::vector<CParamChange> c = shaderTypeChanges(p, ShaderWater);
	ASSERT_EQ(c.size(), 3u);
	EXPECT_EQ(c[0], CParamChange(CParamKey(P_iShaderType), CParamValue::fromInt(ShaderWater)));
	EXPECT_EQ(c[1], CParamChange(CParamKey(P_bNormalShader), CParamValue::fromBool(false)));
	EXPECT_EQ(c[2], CParamChange(CParamKey(P_bWater), CParamValue::fromBool(true)));
	// The water shader clears the Unlighted, stained glass, Alpha Test and Force ZWrite flags in the
	// same change; the other shaders leave them
	p.bAlphaTest = true;
	p.bUnlighted = true;
	p.bStainedGlassWindow = true;
	p.bForceZWrite = true;
	p.bForceNoZWrite = true;
	p.bAlphaBlend = true;
	applyShaderType(p, ShaderSpecular);
	EXPECT_TRUE(p.bAlphaTest && p.bUnlighted && p.bStainedGlassWindow && p.bForceZWrite && p.bForceNoZWrite);
	c = shaderTypeChanges(p, ShaderWater);
	EXPECT_EQ(c.size(), 8u);
	applyShaderType(p, ShaderWater);
	EXPECT_FALSE(p.bAlphaTest);
	EXPECT_FALSE(p.bUnlighted);
	EXPECT_FALSE(p.bStainedGlassWindow);
	EXPECT_FALSE(p.bForceZWrite);
	EXPECT_FALSE(p.bForceNoZWrite);
	EXPECT_TRUE(p.bAlphaBlend) << "the blend flag is not one of them";
	EXPECT_TRUE(shaderTypeChanges(p, ShaderWater).empty());
	// a flag a controller drives keeps its value
	p.bUnlighted = true;
	p.addNote(P_bUnlighted, "an On/Off controller drives it");
	applyShaderType(p, ShaderNormal);
	applyShaderType(p, ShaderWater);
	EXPECT_TRUE(p.bUnlighted);
}

TEST(NelMaterialLogic, AlphaPresets)
{
	CMaterialParams p;
	applyAlphaPreset(p, AlphaPresetBlend);
	EXPECT_EQ(p.iBlendSrcFunc, 3);
	EXPECT_EQ(p.iBlendDestFunc, 4);
	applyAlphaPreset(p, AlphaPresetAdditive);
	EXPECT_EQ(p.iBlendSrcFunc, 1);
	EXPECT_EQ(p.iBlendDestFunc, 1);
	applyAlphaPreset(p, AlphaPresetAlphaAdditive);
	EXPECT_EQ(p.iBlendSrcFunc, 3);
	EXPECT_EQ(p.iBlendDestFunc, 1);
	EXPECT_FALSE(p.bAlphaBlend) << "the presets do not touch Alpha Blend";
	std::vector<CParamChange> c = alphaPresetChanges(p, AlphaPresetBlend);
	ASSERT_EQ(c.size(), 1u) << "only the destination changes";
	EXPECT_EQ(c[0].Key, CParamKey(P_iBlendDestFunc));
	EXPECT_EQ(c[0].Value, CParamValue::fromInt(4));
}

TEST(NelMaterialLogic, StagePresetSingleTexture)
{
	CMaterialParams p = poisoned();
	applyStagePreset(p, StagePresetSingleTexture);
	expectSlots(p, 1);
	expectStage(p, m1());
}

TEST(NelMaterialLogic, StagePresetAddAndMultiply)
{
	for (int preset = StagePresetAddTwoTextures; preset <= StagePresetMulTwoTextures; ++preset)
	{
		SCOPED_TRACE(preset);
		CMaterialParams p = poisoned();
		applyStagePreset(p, preset);
		expectSlots(p, 2);
		expectStage(p, join(m1(), { { 1, StageRgbOperation, preset == StagePresetAddTwoTextures ? 3 : 2 }, { 1, StageRgbArg0, 1 }, { 1, StageRgbArg1, 1 }, { 1, StageRgbArg0Operand, 1 }, { 1, StageRgbArg1Operand, 1 }, { 1, StageAlphaOperation, 2 }, { 1, StageAlphaArg0, 1 }, { 1, StageAlphaArg1, 2 }, { 1, StageAlphaArg0Operand, 3 }, { 1, StageAlphaArg1Operand, 3 }, { 1, StageTextureShader, 1 } }));
	}
}

TEST(NelMaterialLogic, StagePresetBlendTwoTextures)
{
	CMaterialParams p = poisoned();
	applyStagePreset(p, StagePresetBlendTwoTextures);
	expectSlots(p, 2);
	expectStage(p, join(m1(), { { 1, StageRgbOperation, 5 }, { 1, StageRgbBlendSource, 2 }, { 1, StageRgbArg0, 1 }, { 1, StageRgbArg1, 1 }, { 1, StageRgbArg0Operand, 1 }, { 1, StageRgbArg1Operand, 1 }, { 1, StageAlphaOperation, 1 }, { 1, StageAlphaArg0, 1 }, { 1, StageAlphaArg1, 2 }, { 1, StageAlphaArg0Operand, 3 }, { 1, StageAlphaArg1Operand, 3 }, { 1, StageTextureShader, 1 } }));
}

TEST(NelMaterialLogic, StagePresetBlendMask)
{
	CMaterialParams p = poisoned();
	applyStagePreset(p, StagePresetBlendMask);
	expectSlots(p, 2);
	// Slot 1 alpha Arg1 and its operand, slot 2 RGB Arg1 and its operand keep their values
	expectStage(p, { { 0, StageRgbOperation, 2 }, { 0, StageRgbArg0, 1 }, { 0, StageRgbArg1, 2 }, { 0, StageRgbArg0Operand, 1 }, { 0, StageRgbArg1Operand, 1 }, { 0, StageAlphaOperation, 1 }, { 0, StageAlphaArg0, 1 }, { 0, StageAlphaArg0Operand, 3 }, { 0, StageTextureShader, 1 }, { 1, StageRgbOperation, 1 }, { 1, StageRgbArg0, 2 }, { 1, StageRgbArg0Operand, 1 }, { 1, StageAlphaOperation, 2 }, { 1, StageAlphaArg0, 1 }, { 1, StageAlphaArg1, 2 }, { 1, StageAlphaArg0Operand, 3 }, { 1, StageAlphaArg1Operand, 3 }, { 1, StageTextureShader, 1 } });
}

TEST(NelMaterialLogic, StagePresetMixWritesTheIntendedField)
{
	CMaterialParams p = poisoned();
	applyStagePreset(p, StagePresetMixTwoTextures);
	expectSlots(p, 2);
	// The script wrote iAlphaArg0_2 = 2 instead of iAlphaArg1_1 = 2; here slot 1's alpha Arg1 is
	// Diffuse. Slot 2's RGB Arg1 operand keeps its value, its constant alpha is 127.
	expectStage(p, { { 0, StageRgbOperation, 2 }, { 0, StageRgbArg0, 1 }, { 0, StageRgbArg1, 2 }, { 0, StageRgbArg0Operand, 1 }, { 0, StageRgbArg1Operand, 1 }, { 0, StageAlphaOperation, 2 }, { 0, StageAlphaArg0, 1 }, { 0, StageAlphaArg1, 2 }, { 0, StageAlphaArg0Operand, 3 }, { 0, StageAlphaArg1Operand, 3 }, { 0, StageTextureShader, 1 }, { 1, StageRgbOperation, 5 }, { 1, StageRgbBlendSource, 4 }, { 1, StageRgbArg0, 1 }, { 1, StageRgbArg1, 1 }, { 1, StageRgbArg0Operand, 1 }, { 1, StageAlphaOperation, 5 }, { 1, StageAlphaBlendSource, 4 }, { 1, StageAlphaArg0, 1 }, { 1, StageAlphaArg1, 1 }, { 1, StageAlphaArg0Operand, 3 }, { 1, StageAlphaArg1Operand, 3 }, { 1, StageTextureShader, 1 }, { 1, StageConstantAlpha, 127 } });
}

TEST(NelMaterialLogic, StagePresetUnknownOnlyDisablesSlots)
{
	CMaterialParams p = poisoned();
	applyStagePreset(p, 7);
	expectSlots(p, 0);
	expectStage(p, {});
	EXPECT_TRUE(stagePresetChanges(p, 7).empty());
}

TEST(NelMaterialLogic, NewMaterial)
{
	CMaterialParams p = newMaterialParams("Wood");
	EXPECT_EQ(p.Name, "Wood");
	EXPECT_EQ(p.Kind, MaterialNel);
	EXPECT_EQ(p.Version, 15u);
	EXPECT_EQ(p.cAmbient, CColorF(63.f / 255.f, 63.f / 255.f, 63.f / 255.f));
	EXPECT_EQ(p.cDiffuse, CColorF(127.f / 255.f, 127.f / 255.f, 127.f / 255.f));
	EXPECT_EQ(p.cSpecular, CColorF(1.f, 1.f, 1.f));
	EXPECT_EQ(p.pOpacity, 1.f);
	EXPECT_EQ(p.pGlossiness, 0.1f);
	EXPECT_EQ(p.pSpecularLevel, 0.f);
	EXPECT_EQ(p.iShaderType, ShaderNormal);
	EXPECT_TRUE(p.bNormalShader);
	EXPECT_FALSE(p.bWater);
	EXPECT_TRUE(p.Slots[0].Enabled);
	EXPECT_FALSE(p.Slots[1].Enabled);
	EXPECT_EQ(p.Stages[0].iRgbOperation, 2);
	EXPECT_EQ(p.Stages[0].iRgbArg1, 2);
	EXPECT_EQ(p.Stages[0].iAlphaArg1, 2);
	EXPECT_EQ(p.Stages[1].iRgbOperation, 1);
	EXPECT_EQ(p.cUserColor, CColorF(1.f, 0.f, 1.f));
	EXPECT_EQ(p.iLightMapChannel, 2);
	EXPECT_TRUE(p.bEnableWaterSplash);
	EXPECT_EQ(p.fWaterFresnelScale, 0.85f);
	EXPECT_TRUE(p.Notes.empty());
}

namespace {

// A Standard material as the editor holds one that is edited in place: its values, its Diffuse map in the first
// texture slot, nothing of a NeL Material
CMaterialParams standardParams()
{
	CMaterialParams s = newMaterialParams("Wall");
	s.Kind = MaterialOther;
	for (uint i = 0; i < NumTextureSlots; ++i)
	{
		s.Slots[i].Enabled = false;
		s.Slots[i].resetTexMap();
	}
	s.bTwoSided = true;
	s.cDiffuse = CColorF(0.25f, 0.5f, 0.75f);
	s.cAmbient = CColorF(0.1f, 0.2f, 0.3f);
	s.pSpecularLevel = 1.93f;
	s.pGlossiness = 0.4f;
	s.pSelfIllumAmount = 0.6f;
	s.Slots[0].Kind = TexMapBitmap;
	s.Slots[0].File = "wall.tga";
	s.Slots[0].Name = "Map #1";
	s.Slots[0].UTiling = 2.0f;
	s.Slots[0].Enabled = true;
	return s;
}

} // namespace

TEST(NelMaterialLogic, AStandardMaterialMadeANelMaterialKeepsWhatItsExportHad)
{
	const CMaterialParams s = standardParams();
	const CMaterialParams p = standardToNelParams(s, 0, ScriptVersion14);
	EXPECT_EQ(p.Kind, MaterialNel);
	EXPECT_EQ(p.Version, ScriptVersion14);
	EXPECT_EQ(p.Name, "Wall");
	// the ten values
	EXPECT_TRUE(p.bTwoSided);
	EXPECT_EQ(p.cDiffuse, s.cDiffuse);
	EXPECT_EQ(p.cAmbient, s.cAmbient);
	EXPECT_EQ(p.cSpecular, s.cSpecular);
	EXPECT_EQ(p.pOpacity, s.pOpacity);
	EXPECT_EQ(p.pSpecularLevel, 1.93f);
	EXPECT_EQ(p.pGlossiness, 0.4f);
	EXPECT_EQ(p.cSelfIllumColor, s.cSelfIllumColor);
	EXPECT_EQ(p.pSelfIllumAmount, 0.6f);
	EXPECT_EQ(p.bUseSelfIllumColor, s.bUseSelfIllumColor);
	// the Diffuse map is the first texture, switched as its map slot is; no second texture; the Normal shader with
	// the single texture preset, opaque
	EXPECT_EQ(p.Slots[0], s.Slots[0]);
	EXPECT_EQ(p.Slots[1].Kind, TexMapNone);
	EXPECT_FALSE(p.Slots[1].Enabled);
	EXPECT_EQ(p.iShaderType, ShaderNormal);
	EXPECT_TRUE(p.bNormalShader);
	EXPECT_FALSE(p.bAlphaBlend);
	EXPECT_FALSE(p.bAlphaTest);
	EXPECT_FALSE(p.OpacityMap.Present);
	// every other parameter is a new material's
	CMaterialParams fresh = newMaterialParams("Wall");
	fresh.Version = ScriptVersion14;
	fresh.bTwoSided = p.bTwoSided;
	fresh.cDiffuse = p.cDiffuse;
	fresh.cAmbient = p.cAmbient;
	fresh.pSpecularLevel = p.pSpecularLevel;
	fresh.pGlossiness = p.pGlossiness;
	fresh.pSelfIllumAmount = p.pSelfIllumAmount;
	fresh.Slots[0] = p.Slots[0];
	fresh.iBlendSrcFunc = p.iBlendSrcFunc;
	fresh.iBlendDestFunc = p.iBlendDestFunc;
	EXPECT_TRUE(fresh == p);
	// the opacity type gives the blend functions: filter is source alpha and inverse source alpha
	EXPECT_EQ(p.iBlendSrcFunc, 3);
	EXPECT_EQ(p.iBlendDestFunc, 4);
}

TEST(NelMaterialLogic, AStandardMaterialMadeANelMaterialByTheRulesOfTheScript)
{
	// a Diffuse map that is switched off stays off; a material without one has the first slot of a new material
	{
		CMaterialParams s = standardParams();
		s.Slots[0].Enabled = false;
		EXPECT_FALSE(standardToNelParams(s, 0, ScriptVersion14).Slots[0].Enabled);
		s.Slots[0].resetTexMap();
		const CMaterialParams p = standardToNelParams(s, 0, ScriptVersion14);
		EXPECT_EQ(p.Slots[0].Kind, TexMapNone);
		EXPECT_TRUE(p.Slots[0].Enabled);
	}
	// a Specular map that is there and switched on: the Specular shader with the map as its second texture; one
	// that is switched off: the Normal shader, no second texture
	{
		CMaterialParams s = standardParams();
		s.Slots[1].Kind = TexMapBitmap;
		s.Slots[1].File = "gloss.tga";
		s.Slots[1].Enabled = true;
		CMaterialParams p = standardToNelParams(s, 0, ScriptVersion14);
		EXPECT_EQ(p.iShaderType, ShaderSpecular);
		EXPECT_TRUE(p.bSpecular);
		EXPECT_FALSE(p.bNormalShader);
		EXPECT_EQ(p.Slots[1].File, "gloss.tga");
		EXPECT_TRUE(p.Slots[1].Enabled);
		EXPECT_EQ(p.Slots[0], s.Slots[0]);
		s.Slots[1].Enabled = false;
		p = standardToNelParams(s, 0, ScriptVersion14);
		EXPECT_EQ(p.iShaderType, ShaderNormal);
		EXPECT_EQ(p.Slots[1].Kind, TexMapNone);
	}
	// an opacity below 100 %, or an Opacity map whether it is switched on or not: alpha blended
	{
		CMaterialParams s = standardParams();
		s.pOpacity = 0.5f;
		EXPECT_TRUE(standardToNelParams(s, 0, ScriptVersion14).bAlphaBlend);
		s.pOpacity = 1.0f;
		s.OpacityMap.Present = true;
		s.OpacityMap.Enabled = false;
		const CMaterialParams p = standardToNelParams(s, 2, ScriptVersion14);
		EXPECT_TRUE(p.bAlphaBlend);
		EXPECT_FALSE(p.bAlphaTest);
		EXPECT_FALSE(p.OpacityMap.Present);
		// additive: one and one; subtractive keeps the functions of a new material
		EXPECT_EQ(p.iBlendSrcFunc, 1);
		EXPECT_EQ(p.iBlendDestFunc, 1);
		const CMaterialParams fresh = newMaterialParams("Wall");
		const CMaterialParams sub = standardToNelParams(s, 1, ScriptVersion14);
		EXPECT_EQ(sub.iBlendSrcFunc, fresh.iBlendSrcFunc);
		EXPECT_EQ(sub.iBlendDestFunc, fresh.iBlendDestFunc);
	}
	// the note of a value a controller drives goes with the value; a note of another parameter does not
	{
		CMaterialParams s = standardParams();
		s.addNote(P_cDiffuse, "driven by a controller");
		s.addNote(P_bAlphaTest, "of the Standard path");
		const CMaterialParams p = standardToNelParams(s, 0, ScriptVersionCurrent);
		EXPECT_EQ(p.Version, ScriptVersionCurrent);
		ASSERT_EQ(p.Notes.size(), 1u);
		EXPECT_EQ(p.Notes[0].Param, P_cDiffuse);
		EXPECT_EQ(p.Notes[0].Text, "driven by a controller");
	}
}

TEST(NelMaterialLogic, EnableStateNormal)
{
	CMaterialParams p = newMaterialParams("m");
	CEnableState e = enableState(p);
	EXPECT_TRUE(e.Enabled[P_iShaderType]);
	EXPECT_TRUE(e.Enabled[P_bUnlighted]);
	EXPECT_FALSE(e.Enabled[P_iLightMapChannel]);
	EXPECT_TRUE(e.Enabled[P_bAlphaBlend]);
	EXPECT_TRUE(e.Enabled[P_bAlphaTest]);
	EXPECT_FALSE(e.Enabled[P_iBlendSrcFunc]) << "needs Alpha Blend";
	EXPECT_FALSE(e.AlphaPresets);
	EXPECT_FALSE(e.Enabled[P_bForceZWrite]);
	EXPECT_TRUE(e.Enabled[P_bForceNoZWrite]);
	EXPECT_FALSE(e.Enabled[P_iAlphaVertexChannel]) << "needs Alpha Vertex";
	EXPECT_FALSE(e.Enabled[P_fBumpUScale]) << "water only";
	EXPECT_FALSE(e.Enabled[P_bCalcWaterLightmap]) << "not used by the exporter";
	EXPECT_TRUE(e.Visible[P_bCalcWaterLightmap]);
	EXPECT_TRUE(e.Enabled[P_bEnableWaterSplash]) << "the script has no rule for it";
	EXPECT_FALSE(e.Visible[P_bWater]) << "derived flags have no control";
	EXPECT_FALSE(e.Enabled[P_bNormalShader]);
	EXPECT_TRUE(e.StagePresets);
	EXPECT_TRUE(e.Enabled[P_iShader]);
	EXPECT_TRUE(e.VertexProgram);
	// Self illumination: colour or amount
	EXPECT_TRUE(e.Visible[P_pSelfIllumAmount]);
	EXPECT_FALSE(e.Visible[P_cSelfIllumColor]);
	// Textures under Normal: slots 1 to 4, texgen on enabled slots 1 to 4, never 5 to 8
	for (uint i = 0; i < NumTextureSlots; ++i)
	{
		SCOPED_TRACE(i);
		EXPECT_EQ(e.Enabled[enableSlotParam(i)], i < 4);
		EXPECT_EQ(e.Enabled[textureParam(i)], i == 0);
		EXPECT_EQ(e.Enabled[texGenParam(i)], i == 0);
	}
	EXPECT_EQ(e.SlotCaption[0], "Texture 1....................");
	// Stage 1 enabled: everything but the blend sources and Arg2 (they need Alpha Blend and Mad)
	EXPECT_TRUE(e.Enabled[stageParam(0, StageRgbOperation)]);
	EXPECT_FALSE(e.Enabled[stageParam(0, StageRgbBlendSource)]);
	EXPECT_FALSE(e.Enabled[stageParam(0, StageRgbArg2)]);
	EXPECT_FALSE(e.Enabled[stageParam(1, StageRgbOperation)]) << "slot 2 is disabled";
	p.Stages[0].iRgbOperation = 5;
	p.Stages[0].iAlphaOperation = 6;
	e = enableState(p);
	EXPECT_TRUE(e.Enabled[stageParam(0, StageRgbBlendSource)]);
	EXPECT_FALSE(e.Enabled[stageParam(0, StageRgbArg2)]);
	EXPECT_TRUE(e.Enabled[stageParam(0, StageAlphaArg2)]);
	EXPECT_TRUE(e.Enabled[stageParam(0, StageAlphaArg2Operand)]);
	EXPECT_FALSE(e.Enabled[stageParam(0, StageAlphaBlendSource)]);
}

TEST(NelMaterialLogic, EnableStateAlphaAndSelfIllum)
{
	CMaterialParams p = newMaterialParams("m");
	p.bAlphaBlend = true;
	p.bAlphaVertex = true;
	p.bUseSelfIllumColor = true;
	CEnableState e = enableState(p);
	EXPECT_TRUE(e.Enabled[P_iBlendSrcFunc]);
	EXPECT_TRUE(e.AlphaPresets);
	EXPECT_FALSE(e.Enabled[P_bAlphaTest]);
	EXPECT_TRUE(e.Enabled[P_bForceZWrite]);
	EXPECT_FALSE(e.Enabled[P_bForceNoZWrite]);
	EXPECT_TRUE(e.Enabled[P_iAlphaVertexChannel]);
	EXPECT_TRUE(e.Visible[P_cSelfIllumColor]);
	EXPECT_FALSE(e.Visible[P_pSelfIllumAmount]);
	p.bAlphaTest = true;
	e = enableState(p);
	EXPECT_FALSE(e.Enabled[P_bAlphaBlend]);
	EXPECT_FALSE(e.Enabled[P_iBlendSrcFunc]);
}

TEST(NelMaterialLogic, EnableStatePerShader)
{
	CMaterialParams p = newMaterialParams("m");
	for (uint i = 0; i < NumTextureSlots; ++i)
		p.Slots[i].Enabled = true;

	applyShaderType(p, ShaderWater);
	CEnableState e = enableState(p);
	EXPECT_FALSE(e.Enabled[P_bUnlighted]);
	EXPECT_FALSE(e.Enabled[P_bStainedGlassWindow]);
	EXPECT_FALSE(e.Enabled[P_bAlphaBlend]);
	EXPECT_FALSE(e.Enabled[P_bColorVertex]);
	EXPECT_TRUE(e.Enabled[P_fBumpUScale]);
	EXPECT_TRUE(e.Enabled[P_iWaterPoolID]);
	EXPECT_TRUE(e.Enabled[P_fWaterFresnelPower]);
	EXPECT_FALSE(e.VertexProgram);
	EXPECT_FALSE(e.StagePresets);
	for (uint i = 0; i < NumTextureSlots; ++i)
	{
		EXPECT_EQ(e.Enabled[enableSlotParam(i)], i < 7) << i;
		EXPECT_EQ(e.Enabled[textureParam(i)], i < 7) << i;
		EXPECT_FALSE(e.Enabled[texGenParam(i)]) << i;
	}
	EXPECT_EQ(e.SlotCaption[0], "EnvDay.......................");
	EXPECT_EQ(e.SlotCaption[6], "ColorAlpha (opt).............");
	EXPECT_FALSE(e.Enabled[stageParam(0, StageRgbOperation)]) << "the combiner is Normal only";

	applyShaderType(p, ShaderLightMap);
	e = enableState(p);
	EXPECT_FALSE(e.Enabled[P_bUnlighted]);
	EXPECT_TRUE(e.Enabled[P_iLightMapChannel]);
	EXPECT_FALSE(e.Enabled[P_bAlphaVertex]);
	EXPECT_TRUE(e.Enabled[P_bAlphaBlend]);
	EXPECT_FALSE(e.Enabled[P_iBlendSrcFunc]) << "LightMap forces the blend functions";
	for (uint i = 0; i < NumTextureSlots; ++i)
		EXPECT_EQ(e.Enabled[enableSlotParam(i)], i == 0) << i;
	EXPECT_EQ(e.SlotCaption[1], "Unused.......................");

	applyShaderType(p, ShaderUserColor);
	e = enableState(p);
	EXPECT_TRUE(e.Enabled[enableSlotParam(1)]);
	EXPECT_FALSE(e.Enabled[textureParam(1)]) << "the mask comes from the file naming";
	EXPECT_FALSE(e.Enabled[enableSlotParam(2)]);
	EXPECT_EQ(e.SlotCaption[1], "UsercolorMask................");

	applyShaderType(p, ShaderSpecular);
	e = enableState(p);
	EXPECT_TRUE(e.Enabled[textureParam(1)]);
	EXPECT_FALSE(e.Enabled[enableSlotParam(2)]);
	EXPECT_EQ(e.SlotCaption[1], "SpecularMap..................");

	applyShaderType(p, ShaderBump);
	e = enableState(p);
	for (uint i = 0; i < NumTextureSlots; ++i)
		EXPECT_TRUE(e.Enabled[enableSlotParam(i)]) << i;

	// Both per pixel lighting shaders: one slot
	for (sint32 t = ShaderPerPixelLighting; t <= ShaderPerPixelLightingNoSpec; ++t)
	{
		applyShaderType(p, t);
		e = enableState(p);
		for (uint i = 0; i < NumTextureSlots; ++i)
			EXPECT_EQ(e.Enabled[enableSlotParam(i)], i == 0) << t << " " << i;
	}
}

TEST(NelMaterialLogic, EnableStateVersionAndNotes)
{
	CMaterialParams p = newMaterialParams("m");
	applyShaderType(p, ShaderWater);
	p.Version = 14;
	CEnableState e = enableState(p);
	EXPECT_FALSE(e.Enabled[P_bWaterRealtimeReflection]) << "a v14 material has no v15 parameters";
	EXPECT_FALSE(e.Enabled[P_fWaterFresnelBias]);
	EXPECT_TRUE(e.Enabled[P_fBumpUScale]);
	p.addNote(P_fBumpUScale, "controller-backed");
	e = enableState(p);
	EXPECT_FALSE(e.Enabled[P_fBumpUScale]);
	EXPECT_FALSE(p.isConstant(P_fBumpUScale));
	EXPECT_TRUE(p.isConstant(P_fBumpVScale));
}
