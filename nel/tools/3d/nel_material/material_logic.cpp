/**
 * \file material_logic.cpp
 * \brief See material_logic.h.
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
#include "material_logic.h"

#include <cstdio>

#include <nel/misc/debug.h>

namespace NLMTL {

// Script constants (nel_material.ms), 1-based drop-down indices
namespace {
const sint32 BlendOne = 1;
const sint32 BlendSrcAlpha = 3;
const sint32 BlendInvSrcAlpha = 4;

const sint32 OptorReplace = 1;
const sint32 OptorModulate = 2;
const sint32 OptorAdd = 3;
const sint32 OptorBlend = 5;

const sint32 SrcBlendPrevious = 2;
const sint32 SrcBlendConstant = 4;

const sint32 Src0Texture = 1;
const sint32 Src0Previous = 2;

const sint32 Src1Previous = 1;
const sint32 Src1Diffuse = 2;

const sint32 OprdRGB = 1;
const sint32 OprdAlpha = 3;

const sint32 TextureShaderDisable = 1;
}

// ---------------------------------------------------------------------------------------------
// Shader type

bool CDerivedFlags::operator==(const CDerivedFlags &o) const
{
	return bLightMap == o.bLightMap && bWater == o.bWater && bUserColor == o.bUserColor && bSpecular == o.bSpecular
	    && bNormalShader == o.bNormalShader && bPerPixelLightingShader == o.bPerPixelLightingShader;
}

CDerivedFlags derivedFlags(sint32 shaderType)
{
	CDerivedFlags f;
	switch (shaderType)
	{
	case ShaderNormal: f.bNormalShader = true; break;
	// The script declares ShaderPerPixelLightingNoSpec = 7, the same value as
	// ShaderPerPixelLighting, so a material with iShaderType 8 got no derived flag at all and its
	// user interface behaved as for the Bump shader. The value 8 is kept as stored (the exporter
	// reads it as per pixel lighting without specular); the flag is set as for per pixel lighting.
	case ShaderPerPixelLighting:
	case ShaderPerPixelLightingNoSpec: f.bPerPixelLightingShader = true; break;
	case ShaderUserColor: f.bUserColor = true; break;
	case ShaderLightMap: f.bLightMap = true; break;
	case ShaderSpecular: f.bSpecular = true; break;
	case ShaderWater: f.bWater = true; break;
	default: break;
	}
	return f;
}

static void addChange(std::vector<CParamChange> &changes, const CMaterialParams &params, const CParamKey &key, const CParamValue &value)
{
	if (getValue(params, key) != value)
		changes.push_back(CParamChange(key, value));
}

static void addChange(std::vector<CParamChange> &changes, const CMaterialParams &params, TParamId id, const CParamValue &value)
{
	addChange(changes, params, CParamKey(id), value);
}

// A derived flag that the file does not store as a constant (an On/Off controller drives it in
// many files, in states that do not follow the shader type) keeps the value the exporter reads for
// it; the writer of the file sets its controller from the shader type.
static void addDerivedChange(std::vector<CParamChange> &changes, const CMaterialParams &params, TParamId id, bool value)
{
	if (params.isConstant(id))
		addChange(changes, params, id, CParamValue::fromBool(value));
}

std::vector<CParamChange> shaderTypeChanges(const CMaterialParams &params, sint32 shaderType)
{
	std::vector<CParamChange> changes;
	CDerivedFlags f = derivedFlags(shaderType);
	addChange(changes, params, P_iShaderType, CParamValue::fromInt(shaderType));
	addDerivedChange(changes, params, P_bNormalShader, f.bNormalShader);
	addDerivedChange(changes, params, P_bPerPixelLightingShader, f.bPerPixelLightingShader);
	addDerivedChange(changes, params, P_bUserColor, f.bUserColor);
	addDerivedChange(changes, params, P_bLightMap, f.bLightMap);
	addDerivedChange(changes, params, P_bSpecular, f.bSpecular);
	addDerivedChange(changes, params, P_bWater, f.bWater);
	// The water shader also clears the Unlighted, stained glass, Alpha Test and both Force ZWrite
	// flags, as the script unchecks their boxes; their controls are disabled under it (enableState).
	// A flag an On/Off controller drives keeps what the exporter reads for it.
	if (shaderType == ShaderWater)
	{
		const TParamId cleared[] = { P_bUnlighted, P_bStainedGlassWindow, P_bAlphaTest, P_bForceZWrite, P_bForceNoZWrite };
		for (uint i = 0; i < sizeof(cleared) / sizeof(cleared[0]); ++i)
			addDerivedChange(changes, params, cleared[i], false);
	}
	return changes;
}

void applyShaderType(CMaterialParams &params, sint32 shaderType)
{
	applyChanges(params, shaderTypeChanges(params, shaderType));
}

uint materialStageCount(sint32 shaderType)
{
	switch (shaderType)
	{
	case ShaderUserColor:
	case ShaderLightMap: return 1;
	case ShaderSpecular: return 2;
	default: break;
	}
	return NumStages;
}

// ---------------------------------------------------------------------------------------------
// Presets

std::vector<CParamChange> alphaPresetChanges(const CMaterialParams &params, TAlphaPreset preset)
{
	std::vector<CParamChange> changes;
	sint32 src = BlendSrcAlpha, dst = BlendInvSrcAlpha;
	switch (preset)
	{
	case AlphaPresetBlend:
		src = BlendSrcAlpha;
		dst = BlendInvSrcAlpha;
		break;
	case AlphaPresetAdditive:
		src = BlendOne;
		dst = BlendOne;
		break;
	case AlphaPresetAlphaAdditive:
		src = BlendSrcAlpha;
		dst = BlendOne;
		break;
	}
	addChange(changes, params, P_iBlendSrcFunc, CParamValue::fromInt(src));
	addChange(changes, params, P_iBlendDestFunc, CParamValue::fromInt(dst));
	return changes;
}

void applyAlphaPreset(CMaterialParams &params, TAlphaPreset preset)
{
	applyChanges(params, alphaPresetChanges(params, preset));
}

namespace {

/// Accumulates the assignments of a preset on a working copy, so that a field assigned twice
/// ends with its last value and the change list holds only what differs from the start.
class CPresetWriter
{
public:
	explicit CPresetWriter(const CMaterialParams &params)
	    : m_Start(params)
	    , m_Work(params)
	{
	}

	void set(uint stage, TStageField field, sint32 value)
	{
		setValue(m_Work, CParamKey(stageParam(stage, field)), CParamValue::fromInt(value));
	}
	void enable(uint slot, bool on)
	{
		setValue(m_Work, CParamKey(enableSlotParam(slot)), CParamValue::fromBool(on));
	}

	std::vector<CParamChange> changes() const
	{
		std::vector<CParamChange> res;
		const std::vector<CParamInfo> &rows = paramCatalogue();
		for (uint i = 0; i < rows.size(); ++i)
		{
			if (rows[i].Type == ParamTexMap) continue;
			CParamValue v = getParam(m_Work, rows[i].Id);
			if (v != getParam(m_Start, rows[i].Id))
				res.push_back(CParamChange(CParamKey(rows[i].Id), v));
		}
		return res;
	}

private:
	const CMaterialParams &m_Start;
	CMaterialParams m_Work;
};

}

std::vector<CParamChange> stagePresetChanges(const CMaterialParams &params, sint32 preset)
{
	CPresetWriter w(params);
	for (uint i = 0; i < NumTextureSlots; ++i)
		w.enable(i, false);

	// Slot 1 modulated by the diffuse, the common first stage of presets 1 to 4 and 6
	const uint s1 = 0, s2 = 1;
	switch (preset)
	{
	case StagePresetSingleTexture:
	case StagePresetAddTwoTextures:
	case StagePresetMulTwoTextures:
	case StagePresetBlendTwoTextures:
		w.enable(s1, true);
		w.set(s1, StageRgbOperation, OptorModulate);
		w.set(s1, StageRgbArg0, Src0Texture);
		w.set(s1, StageRgbArg1, Src1Diffuse);
		w.set(s1, StageRgbArg0Operand, OprdRGB);
		w.set(s1, StageRgbArg1Operand, OprdRGB);
		w.set(s1, StageAlphaOperation, OptorModulate);
		w.set(s1, StageAlphaArg0, Src0Texture);
		w.set(s1, StageAlphaArg1, Src1Diffuse);
		w.set(s1, StageAlphaArg0Operand, OprdAlpha);
		w.set(s1, StageAlphaArg1Operand, OprdAlpha);
		w.set(s1, StageTextureShader, TextureShaderDisable);
		break;
	default:
		break;
	}

	switch (preset)
	{
	case StagePresetAddTwoTextures:
	case StagePresetMulTwoTextures:
		w.enable(s2, true);
		w.set(s2, StageRgbOperation, preset == StagePresetAddTwoTextures ? OptorAdd : OptorModulate);
		w.set(s2, StageRgbArg0, Src0Texture);
		w.set(s2, StageRgbArg1, Src1Previous);
		w.set(s2, StageRgbArg0Operand, OprdRGB);
		w.set(s2, StageRgbArg1Operand, OprdRGB);
		w.set(s2, StageAlphaOperation, OptorModulate);
		w.set(s2, StageAlphaArg0, Src0Texture);
		w.set(s2, StageAlphaArg1, Src1Diffuse);
		w.set(s2, StageAlphaArg0Operand, OprdAlpha);
		w.set(s2, StageAlphaArg1Operand, OprdAlpha);
		w.set(s2, StageTextureShader, TextureShaderDisable);
		break;
	case StagePresetBlendTwoTextures:
		w.enable(s2, true);
		w.set(s2, StageRgbOperation, OptorBlend);
		w.set(s2, StageRgbBlendSource, SrcBlendPrevious);
		w.set(s2, StageRgbArg0, Src0Texture);
		w.set(s2, StageRgbArg1, Src1Previous);
		w.set(s2, StageRgbArg0Operand, OprdRGB);
		w.set(s2, StageRgbArg1Operand, OprdRGB);
		w.set(s2, StageAlphaOperation, OptorReplace);
		w.set(s2, StageAlphaArg0, Src0Texture);
		w.set(s2, StageAlphaArg1, Src1Diffuse);
		w.set(s2, StageAlphaArg0Operand, OprdAlpha);
		w.set(s2, StageAlphaArg1Operand, OprdAlpha);
		w.set(s2, StageTextureShader, TextureShaderDisable);
		break;
	case StagePresetBlendMask:
		// Slot 1: colour from the texture, alpha replaced by the texture alpha (the alpha Arg1
		// fields stay as they are); slot 2: previous colour, alpha modulated.
		w.enable(s1, true);
		w.set(s1, StageRgbOperation, OptorModulate);
		w.set(s1, StageRgbArg0, Src0Texture);
		w.set(s1, StageRgbArg1, Src1Diffuse);
		w.set(s1, StageRgbArg0Operand, OprdRGB);
		w.set(s1, StageRgbArg1Operand, OprdRGB);
		w.set(s1, StageAlphaOperation, OptorReplace);
		w.set(s1, StageAlphaArg0, Src0Texture);
		w.set(s1, StageAlphaArg0Operand, OprdAlpha);
		w.set(s1, StageTextureShader, TextureShaderDisable);
		w.enable(s2, true);
		w.set(s2, StageRgbOperation, OptorReplace);
		w.set(s2, StageRgbArg0, Src0Previous);
		w.set(s2, StageRgbArg0Operand, OprdRGB);
		w.set(s2, StageAlphaOperation, OptorModulate);
		w.set(s2, StageAlphaArg0, Src0Texture);
		w.set(s2, StageAlphaArg1, Src1Diffuse);
		w.set(s2, StageAlphaArg0Operand, OprdAlpha);
		w.set(s2, StageAlphaArg1Operand, OprdAlpha);
		w.set(s2, StageTextureShader, TextureShaderDisable);
		break;
	case StagePresetMixTwoTextures:
		w.enable(s1, true);
		w.set(s1, StageRgbOperation, OptorModulate);
		w.set(s1, StageRgbArg0, Src0Texture);
		w.set(s1, StageRgbArg1, Src1Diffuse);
		w.set(s1, StageRgbArg0Operand, OprdRGB);
		w.set(s1, StageRgbArg1Operand, OprdRGB);
		w.set(s1, StageAlphaOperation, OptorModulate);
		w.set(s1, StageAlphaArg0, Src0Texture);
		// The script writes iAlphaArg0_2 = Src1Diffuse here (a value the slot 2 lines below
		// overwrite) and leaves iAlphaArg1_1 as it was; the intended field is slot 1's alpha Arg1.
		w.set(s1, StageAlphaArg1, Src1Diffuse);
		w.set(s1, StageAlphaArg0Operand, OprdAlpha);
		w.set(s1, StageAlphaArg1Operand, OprdAlpha);
		w.set(s1, StageTextureShader, TextureShaderDisable);
		w.enable(s2, true);
		w.set(s2, StageRgbOperation, OptorBlend);
		w.set(s2, StageRgbBlendSource, SrcBlendConstant);
		w.set(s2, StageRgbArg0, Src0Texture);
		w.set(s2, StageRgbArg1, Src1Previous);
		w.set(s2, StageRgbArg0Operand, OprdRGB);
		w.set(s2, StageAlphaOperation, OptorBlend);
		w.set(s2, StageAlphaBlendSource, SrcBlendConstant);
		w.set(s2, StageAlphaArg0, Src0Texture);
		w.set(s2, StageAlphaArg1, Src1Previous);
		w.set(s2, StageAlphaArg0Operand, OprdAlpha);
		w.set(s2, StageAlphaArg1Operand, OprdAlpha);
		w.set(s2, StageTextureShader, TextureShaderDisable);
		w.set(s2, StageConstantAlpha, 127);
		break;
	default:
		break;
	}
	return w.changes();
}

void applyStagePreset(CMaterialParams &params, sint32 preset)
{
	applyChanges(params, stagePresetChanges(params, preset));
}

// ---------------------------------------------------------------------------------------------
// New material

CMaterialParams newMaterialParams(const std::string &name)
{
	CMaterialParams p;
	p.Kind = MaterialNel;
	p.Version = ScriptVersionCurrent;
	p.Name = name;
	applyShaderType(p, ShaderNormal);
	// on create: loadShader ShaderSingleTexture
	applyStagePreset(p, StagePresetSingleTexture);
	return p;
}

CMaterialParams standardToNelParams(const CMaterialParams &standard, sint32 opacityType, uint32 scriptVersion)
{
	CMaterialParams p = newMaterialParams(standard.Name);
	p.Version = scriptVersion;
	// the ten values, as the script's "on create" takes them from the material under it
	static const TParamId basic[] = { P_bTwoSided, P_cAmbient, P_cDiffuse, P_pOpacity, P_cSpecular, P_pSpecularLevel, P_pGlossiness, P_cSelfIllumColor, P_pSelfIllumAmount,
		P_bUseSelfIllumColor };
	for (uint i = 0; i < sizeof(basic) / sizeof(basic[0]); ++i)
	{
		setValue(p, CParamKey(basic[i]), getParam(standard, basic[i]));
		for (size_t n = 0; n < standard.Notes.size(); ++n)
			if (standard.Notes[n].Param == basic[i]) p.Notes.push_back(standard.Notes[n]);
	}
	// texture slot 1: the Diffuse map, switched as its map slot is
	if (standard.Slots[0].Kind != TexMapNone) p.Slots[0] = standard.Slots[0];
	// a Specular map that is on: the Specular shader, the map as its second texture
	if (standard.Slots[1].Kind != TexMapNone && standard.Slots[1].Enabled)
	{
		applyShaderType(p, ShaderSpecular);
		p.Slots[1] = standard.Slots[1];
		p.Slots[1].Enabled = true;
	}
	// transparency, as updateToVersion4 derives it for a material that is not alpha tested
	p.bAlphaBlend = standard.pOpacity < 1.0f || standard.OpacityMap.Present;
	if (opacityType == 0)
	{
		p.iBlendSrcFunc = BlendSrcAlpha;
		p.iBlendDestFunc = BlendInvSrcAlpha;
	}
	else if (opacityType == 2)
	{
		p.iBlendSrcFunc = BlendOne;
		p.iBlendDestFunc = BlendOne;
	}
	return p;
}

// ---------------------------------------------------------------------------------------------
// Enable state

CEnableState::CEnableState()
    : AlphaPresets(false)
    , StagePresets(false)
    , VertexProgram(false)
{
	for (uint i = 0; i < (uint)ParamCount; ++i)
	{
		Enabled[i] = false;
		Visible[i] = false;
	}
}

std::string slotCaption(sint32 shaderType, uint slot)
{
	// Verbatim from the script; the dots pad the caption to the column of the map buttons.
	static const char *water[NumTextureSlots] = {
		"EnvDay.......................", "EnvNight (opt)...............", "EnvDayUnder (opt)............",
		"EnvNightUnder (opt)..........", "Bump.........................", "Displace.....................",
		"ColorAlpha (opt).............", "Unused......................."
	};
	static const char *unused = "Unused.......................";
	CDerivedFlags f = derivedFlags(shaderType);
	if (slot >= NumTextureSlots) return std::string();
	if (f.bWater) return water[slot];
	if (f.bLightMap) return slot == 0 ? "Diffuse......................" : unused;
	if (f.bUserColor) return slot == 0 ? "Diffuse......................" : (slot == 1 ? "UsercolorMask................" : unused);
	if (f.bSpecular) return slot == 0 ? "Diffuse......................" : (slot == 1 ? "SpecularMap.................." : unused);
	char buf[64];
	snprintf(buf, sizeof(buf), "Texture %u....................", slot + 1);
	return buf;
}

CEnableState enableState(const CMaterialParams &p)
{
	CEnableState e;
	CDerivedFlags f = derivedFlags(p.iShaderType);
	const bool W = f.bWater, L = f.bLightMap, U = f.bUserColor, S = f.bSpecular, N = f.bNormalShader, P = f.bPerPixelLightingShader;

	const std::vector<CParamInfo> &rows = paramCatalogue();
	for (uint i = 0; i < rows.size(); ++i)
	{
		// Every parameter with a control is shown and enabled unless a rule below says otherwise;
		// the derived flags have no control.
		bool hasControl = !rows[i].Control.empty();
		e.Visible[i] = hasControl;
		e.Enabled[i] = hasControl;
	}

	// NeL Basic Parameters
	e.Visible[P_cSelfIllumColor] = p.bUseSelfIllumColor;
	e.Visible[P_pSelfIllumAmount] = !p.bUseSelfIllumColor;
	e.Enabled[P_cSelfIllumColor] = e.Visible[P_cSelfIllumColor];
	e.Enabled[P_pSelfIllumAmount] = e.Visible[P_pSelfIllumAmount];

	// NeL Material (NelParams.updateUI)
	e.VertexProgram = !W && !L;
	e.Enabled[P_bUnlighted] = !W && !L;
	e.Enabled[P_iLightMapChannel] = !W && L;
	e.Enabled[P_bStainedGlassWindow] = !W;
	e.Enabled[P_bAlphaBlend] = !W && !p.bAlphaTest;
	bool blendFuncs = !W && !L && p.bAlphaBlend && !p.bAlphaTest;
	e.AlphaPresets = blendFuncs;
	e.Enabled[P_iBlendSrcFunc] = blendFuncs;
	e.Enabled[P_iBlendDestFunc] = blendFuncs;
	e.Enabled[P_bAlphaTest] = !W && !p.bAlphaBlend;
	e.Enabled[P_bForceZWrite] = !W && p.bAlphaBlend;
	e.Enabled[P_bForceNoZWrite] = !W && !p.bAlphaBlend;
	e.Enabled[P_bAlphaVertex] = !W && !L;
	e.Enabled[P_iAlphaVertexChannel] = !W && p.bAlphaVertex && !L;
	e.Enabled[P_bColorVertex] = !W;
	const TParamId waterParams[] = {
		P_fBumpUScale, P_fBumpVScale, P_fBumpUSpeed, P_fBumpVSpeed,
		P_fDisplaceMapUScale, P_fDisplaceMapVScale, P_fDisplaceMapUSpeed, P_fDisplaceMapVSpeed,
		P_iWaterPoolID, P_fWaterHeightFactor,
		P_bWaterRealtimeReflection, P_bWaterEnvMapCalcReflectivity,
		P_fWaterFresnelBias, P_fWaterFresnelScale, P_fWaterFresnelPower
	};
	for (uint i = 0; i < sizeof(waterParams) / sizeof(waterParams[0]); ++i)
		e.Enabled[waterParams[i]] = W && !L;
	// Shown as in the script, greyed: no exporter reads it.
	e.Enabled[P_bCalcWaterLightmap] = false;

	// NeL Textures (NelTexture.updateUI)
	for (uint i = 0; i < NumTextureSlots; ++i)
	{
		bool en = p.Slots[i].Enabled;
		bool slotOk, mapOk, texGenOk;
		if (i == 0)
		{
			slotOk = true;
			mapOk = en;
			texGenOk = N && en;
		}
		else if (i == 1)
		{
			slotOk = !L && !P;
			mapOk = en && !L && !U && !P;
			texGenOk = N && en && !L && !U && !P;
		}
		else if (i < 4)
		{
			slotOk = !L && !S && !U && !P;
			mapOk = en && !L && !S && !U && !P;
			texGenOk = N && en && !L && !S && !U && !P;
		}
		else
		{
			slotOk = !L && !S && !U && !N && !P && (i < 7 || !W);
			mapOk = en && slotOk;
			// The script's rule is "bNormalShader and ... and not bNormalShader": never.
			texGenOk = false;
		}
		e.Enabled[enableSlotParam(i)] = slotOk;
		e.Enabled[textureParam(i)] = mapOk;
		e.Enabled[texGenParam(i)] = texGenOk;
		e.SlotCaption[i] = slotCaption(p.iShaderType, i);
	}
	e.StagePresets = N;
	e.Enabled[P_iShader] = N;

	// NeL Slot 1..4 (NelMultitextureSlotN.updateUI)
	for (uint s = 0; s < NumStages; ++s)
	{
		const CStageParams &st = p.Stages[s];
		bool base = p.Slots[s].Enabled && N;
		for (uint fi = 0; fi < NumStageFields; ++fi)
			e.Enabled[stageParam(s, (TStageField)fi)] = base;
		e.Enabled[stageParam(s, StageRgbBlendSource)] = base && st.iRgbOperation == 5;
		e.Enabled[stageParam(s, StageRgbArg2)] = base && st.iRgbOperation == 6;
		e.Enabled[stageParam(s, StageRgbArg2Operand)] = base && st.iRgbOperation == 6;
		e.Enabled[stageParam(s, StageAlphaBlendSource)] = base && st.iAlphaOperation == 5;
		e.Enabled[stageParam(s, StageAlphaArg2)] = base && st.iAlphaOperation == 6;
		e.Enabled[stageParam(s, StageAlphaArg2Operand)] = base && st.iAlphaOperation == 6;
	}

	// Parameters a material's script version does not have are not editable (a file keeps its
	// version on save).
	for (uint i = 0; i < rows.size(); ++i)
		if (rows[i].Since > p.Version)
			e.Enabled[i] = false;

	// A parameter the file does not store as a constant (controller-backed) is shown read-only.
	for (uint i = 0; i < p.Notes.size(); ++i)
		e.Enabled[p.Notes[i].Param] = false;

	return e;
}

} /* namespace NLMTL */

/* end of file */
