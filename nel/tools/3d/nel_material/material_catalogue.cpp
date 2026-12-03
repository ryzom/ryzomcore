/**
 * \file material_catalogue.cpp
 * \brief See material_catalogue.h.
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
#include "material_catalogue.h"

#include <cstdio>
#include <map>
#include <set>

#include <nel/misc/common.h>
#include <nel/misc/debug.h>
#include <nel/misc/mutex.h>

namespace NLMTL {

// ---------------------------------------------------------------------------------------------
// CParamValue

CParamValue CParamValue::fromBool(bool b)
{
	CParamValue v;
	v.m_Type = TypeBool;
	v.m_Bool = b;
	return v;
}

CParamValue CParamValue::fromInt(sint32 i)
{
	CParamValue v;
	v.m_Type = TypeInt;
	v.m_Int = i;
	return v;
}

CParamValue CParamValue::fromFloat(float f)
{
	CParamValue v;
	v.m_Type = TypeFloat;
	v.m_Float = f;
	return v;
}

CParamValue CParamValue::fromColor(const CColorF &c)
{
	CParamValue v;
	v.m_Type = TypeColor;
	v.m_Color = c;
	return v;
}

CParamValue CParamValue::fromString(const std::string &s)
{
	CParamValue v;
	v.m_Type = TypeString;
	v.m_String = s;
	return v;
}

bool CParamValue::operator==(const CParamValue &o) const
{
	if (m_Type != o.m_Type) return false;
	switch (m_Type)
	{
	case TypeNone: return true;
	case TypeBool: return m_Bool == o.m_Bool;
	case TypeInt: return m_Int == o.m_Int;
	case TypeFloat: return m_Float == o.m_Float;
	case TypeColor: return m_Color == o.m_Color;
	case TypeString: return m_String == o.m_String;
	}
	return false;
}

std::string CParamValue::toString() const
{
	char buf[64];
	switch (m_Type)
	{
	case TypeNone: return "none";
	case TypeBool: return m_Bool ? "true" : "false";
	case TypeInt:
		snprintf(buf, sizeof(buf), "%d", (int)m_Int);
		return buf;
	case TypeFloat:
		snprintf(buf, sizeof(buf), "%.9g", (double)m_Float);
		return buf;
	case TypeColor:
		snprintf(buf, sizeof(buf), "(%.9g, %.9g, %.9g)", (double)m_Color.R, (double)m_Color.G, (double)m_Color.B);
		return buf;
	case TypeString: return "\"" + m_String + "\"";
	}
	return std::string();
}

// ---------------------------------------------------------------------------------------------
// Field access of the rows

struct CParamAccess
{
	enum TOwner
	{
		OwnerMaterial,
		OwnerSlot,
		OwnerStage
	};

	TOwner Owner;
	uint Index; // slot or stage index
	CParamValue::TType ValueType;
	bool CMaterialParams::*MBool;
	sint32 CMaterialParams::*MInt;
	float CMaterialParams::*MFloat;
	CColorF CMaterialParams::*MColor;
	bool CTextureSlot::*SBool;
	sint32 CStageParams::*TInt;
	CColorF CStageParams::*TColor;

	CParamAccess()
	    : Owner(OwnerMaterial)
	    , Index(0)
	    , ValueType(CParamValue::TypeNone)
	    , MBool(nullptr)
	    , MInt(nullptr)
	    , MFloat(nullptr)
	    , MColor(nullptr)
	    , SBool(nullptr)
	    , TInt(nullptr)
	    , TColor(nullptr)
	{
	}
};

struct CTexFieldAccess
{
	TTexMapKind CTextureSlot::*Kind;
	std::string CTextureSlot::*Str;
	std::string (CTextureSlot::*Multi)[NumMultiBitmapFiles];
	std::string (CTextureSlot::*Cube)[NumCubeFaces];
	uint Index;
	float CTextureSlot::*Float;
	bool CTextureSlot::*Bool;
	sint32 CTextureSlot::*Int;

	CTexFieldAccess()
	    : Kind(nullptr)
	    , Str(nullptr)
	    , Multi(nullptr)
	    , Cube(nullptr)
	    , Index(0)
	    , Float(nullptr)
	    , Bool(nullptr)
	    , Int(nullptr)
	{
	}
};

// ---------------------------------------------------------------------------------------------
// The table

namespace {

// Drop-down item lists, verbatim from nel_material.ms unless a comment says otherwise.
const char *s_ShaderTypeItems[] = {
	"Normal (simple multitexture material)",
	"Not Implemented (do not use, bump material not implemented)",
	"UserColor (display user color on texture inverse alpha)",
	"LightMap (material used for lightmapping)",
	"Specular (material with specular reflection cubemap)",
	"Water (shiny water shader)",
	"Per pixel lighting, require one texmap applied",
	"Per pixel lighting, no specular, require one texmap applied",
};

// Items 7 to 10: the script labels them "Destination Alpha", "Inverse Destination Alpha",
// "Destination RGB" and "Inverse Destination RGB", but the exporter writes TBlend(v - 1), which for
// these values is blendConstantColor, blendConstantInvColor, blendConstantAlpha and
// blendConstantInvAlpha. The labels here say what the exporter does.
const char *s_BlendItems[] = {
	"One",
	"Zero",
	"Source Alpha",
	"Inverse Source Alpha",
	"Source RGBA",
	"Inverse Source RGB",
	"Constant Color",
	"Inverse Constant Color",
	"Constant Alpha",
	"Inverse Constant Alpha",
};

const char *s_SetupStageItems[] = {
	"Single Texture (RGBA1) (A1)",
	"Addition Two Textures (RGB1+RGB2) (A2)",
	"Multiply Two Textures (RGB1*RGB2) (A2)",
	"Blend Two Textures (RGB1*(1-A1)+RGB2*A1) (A2)",
	"Blend Texture (RGB1)(A2)",
	"Mix Two Textures (RGB1*0.5+RGB2*0.5) (A1*0.5+A2*0.5)",
};

const char *s_OperationItems[] = { "Arg0", "Arg0*Arg1", "Arg0+Arg1", "Arg0+Arg1-0.5", "Alpha Blend", "Arg0*Arg1+Arg2" };
const char *s_BlendSourceItems[] = { "Texture", "Previous", "Diffuse", "Constant" };
// Some Arg0 lists of the script carry a fifth "Texture" item (slot 1 alpha, slot 2 RGB, slot 3
// alpha, slot 4 RGB and alpha); the exporter writes TTexSource(4) for it, which the 2-bit field
// of the stage environment wraps to Texture.
const char *s_Arg0Items[] = { "Texture", "Previous", "Diffuse", "Constant", "Texture" };
const char *s_Arg12Items[] = { "Previous", "Diffuse", "Constant", "Texture" };
const char *s_OperandItems[] = { "RGB", "Inv RGB", "Alpha", "Inv Alpha" };
const char *s_TextureShaderItems[] = {
	"Disable", "TextureOff", "FetchTexture", "PassThrough", "CullFragment", "OffsetTexture", "OffsetTextureScale",
	"DependentARTexture", "DependentGBTexture", "DP3", "DP3Texture2D", "DP3CubeMap", "DP3ReflectCubeMap",
	"DP3ConstEyeReflectCubeMap", "DP3DiffuseCubeMap", "DP3DepthReplace"
};

const char *s_TexMapKindKeywords[] = { "none", "bitmap", "multi_bitmap", "cube", "unsupported" };

std::vector<std::string> items(const char **list, uint count)
{
	std::vector<std::string> res;
	for (uint i = 0; i < count; ++i)
		res.push_back(list[i]);
	return res;
}

#define NLMTL_ITEMS(list) items(list, (uint)(sizeof(list) / sizeof(list[0])))

std::string formatName(const char *base, uint number)
{
	char buf[64];
	snprintf(buf, sizeof(buf), "%s_%u", base, number);
	return buf;
}

CColorF color255(int r, int g, int b)
{
	return CColorF((float)r / 255.f, (float)g / 255.f, (float)b / 255.f);
}

class CCatalogue
{
public:
	std::vector<CParamInfo> Params;
	CParamAccess Access[ParamCount];
	std::vector<CTexFieldInfo> TexFields;
	CTexFieldAccess TexAccess[NumTexFields];
	std::map<std::string, TParamId> ByName;
	std::map<std::string, TTexField> TexByName;
	sint Ids14[ParamCount];
	sint Ids15[ParamCount];
	uint Count14[NumBlocks];
	uint Count15[NumBlocks];
	CStandardFieldInfo StandardFields[NumStandardFields];
	/// The row paramInfo answers for an id that names no parameter of the script (the Param of a key of another kind
	/// taken for one): it names no parameter, and its value has no type, so getParam and setParam take nothing
	CParamInfo NoParam;
	CParamAccess NoParamAccess;
	/// The row standardFieldInfo answers for an id that names no value of a Standard material
	CStandardFieldInfo NoStandardField;

	CCatalogue()
	{
		Params.reserve(ParamCount);
		TexFields.reserve(NumTexFields);
		buildParams();
		buildTexFields();
		buildIds();
		buildStandardFields();
		buildNoRows();
	}

private:
	CParamInfo &add(TParamId id, const std::string &name, TBlock block, TParamType type, uint32 since)
	{
		nlassert((uint)id == Params.size());
		Params.push_back(CParamInfo());
		CParamInfo &r = Params.back();
		r.Id = id;
		r.Name = name;
		r.Block = block;
		r.Type = type;
		r.HasRange = false;
		r.RangeMin = r.RangeMax = r.Step = 0.f;
		r.Rollout = block >= BlockSlot1 ? (TRollout)(RolloutSlot1 + (block - BlockSlot1)) : (block == BlockTextures ? RolloutTextures : (block == BlockMain ? RolloutMaterial : RolloutBasic));
		r.Since = since;
		r.Flags = 0;
		r.Slot = -1;
		r.Access = &Access[id];
		Access[id].ValueType = valueTypeOf(type);
		ByName[name] = id;
		return r;
	}

	// Material level rows
	CParamInfo &addBool(TParamId id, const char *name, TBlock block, uint32 since, bool def, bool CMaterialParams::*m)
	{
		CParamInfo &r = add(id, name, block, ParamBool, since);
		r.Default = CParamValue::fromBool(def);
		r.ExportFallback = r.Default;
		Access[id].MBool = m;
		return r;
	}
	CParamInfo &addInt(TParamId id, const char *name, TBlock block, uint32 since, sint32 def, sint32 CMaterialParams::*m)
	{
		CParamInfo &r = add(id, name, block, ParamInt, since);
		r.Default = CParamValue::fromInt(def);
		r.ExportFallback = r.Default;
		Access[id].MInt = m;
		return r;
	}
	CParamInfo &addFloat(TParamId id, const char *name, TBlock block, TParamType type, uint32 since, float def, float CMaterialParams::*m)
	{
		CParamInfo &r = add(id, name, block, type, since);
		r.Default = CParamValue::fromFloat(def);
		r.ExportFallback = r.Default;
		Access[id].MFloat = m;
		return r;
	}
	CParamInfo &addColor(TParamId id, const char *name, TBlock block, uint32 since, const CColorF &def, CColorF CMaterialParams::*m)
	{
		CParamInfo &r = add(id, name, block, ParamColor, since);
		r.Default = CParamValue::fromColor(def);
		r.ExportFallback = r.Default;
		Access[id].MColor = m;
		return r;
	}

	static void ui(CParamInfo &r, const char *label, const char *group, const char *control)
	{
		r.Label = label;
		r.Group = group;
		r.Control = control;
	}
	static void range(CParamInfo &r, float lo, float hi, float step)
	{
		r.HasRange = true;
		r.RangeMin = lo;
		r.RangeMax = hi;
		r.Step = step;
	}
	static void dropDown(CParamInfo &r, const std::vector<std::string> &list)
	{
		r.Items = list;
		r.Flags |= FlagDropDown;
	}

	void buildParams()
	{
		const TBlock N = BlockNlbp;
		const TBlock M = BlockMain;
		CParamInfo *r;

		// nlbp (rollout "NeL Basic Parameters"). The block declares no defaults: the script copies
		// the values from the new Standard delegate on create. The catalogue defaults are the
		// initial values of the controls. The rollout's spinners show percent.
		r = &addBool(P_bTwoSided, "bTwoSided", N, 12, false, &CMaterialParams::bTwoSided);
		ui(*r, "2-Sided", "", "cbTwoSided");
		r = &addColor(P_cAmbient, "cAmbient", N, 12, color255(63, 63, 63), &CMaterialParams::cAmbient);
		ui(*r, "Ambient", "Standard Lighting", "cpAmbient");
		r->ExportFallback = CParamValue::fromColor(CColorF(0.f, 0.f, 0.f));
		r = &addColor(P_cDiffuse, "cDiffuse", N, 12, color255(127, 127, 127), &CMaterialParams::cDiffuse);
		ui(*r, "Diffuse", "Standard Lighting", "cpDiffuse");
		r->ExportFallback = CParamValue::fromColor(CColorF(1.f, 1.f, 1.f));
		r = &addFloat(P_pOpacity, "pOpacity", N, ParamPercent, 12, 1.f, &CMaterialParams::pOpacity);
		ui(*r, "Opacity", "Standard Lighting", "spOpacity");
		range(*r, 0.f, 1.f, 0.01f);
		r->ExportFallback = CParamValue::fromFloat(0.f);
		r = &addColor(P_cSpecular, "cSpecular", N, 12, color255(255, 255, 255), &CMaterialParams::cSpecular);
		ui(*r, "Specular", "Specular", "cpSpecular");
		r->ExportFallback = CParamValue::fromColor(CColorF(0.f, 0.f, 0.f));
		r = &addFloat(P_pSpecularLevel, "pSpecularLevel", N, ParamPercent, 12, 0.f, &CMaterialParams::pSpecularLevel);
		ui(*r, "Level", "Specular", "spSpecularLevel");
		range(*r, 0.f, 1.f, 0.01f);
		// The spinner stops at 80 % although the parameter and the delegate allow 100 %.
		r = &addFloat(P_pGlossiness, "pGlossiness", N, ParamPercent, 12, 0.1f, &CMaterialParams::pGlossiness);
		ui(*r, "Glossiness", "Specular", "spGlossiness");
		range(*r, 0.f, 0.8f, 0.01f);
		r->ExportFallback = CParamValue::fromFloat(0.f);
		r = &addColor(P_cSelfIllumColor, "cSelfIllumColor", N, 12, CColorF(0.f, 0.f, 0.f), &CMaterialParams::cSelfIllumColor);
		ui(*r, "Self Illum", "Self Illumination", "cpSelfIllumColor");
		r = &addFloat(P_pSelfIllumAmount, "pSelfIllumAmount", N, ParamPercent, 12, 0.f, &CMaterialParams::pSelfIllumAmount);
		ui(*r, "Self Illum", "Self Illumination", "spSelfIllumAmount");
		range(*r, 0.f, 1.f, 0.01f);
		r = &addBool(P_bUseSelfIllumColor, "bUseSelfIllumColor", N, 12, false, &CMaterialParams::bUseSelfIllumColor);
		ui(*r, "Use Color", "Self Illumination", "cbUseSelfIllumColor");
		for (uint i = P_bTwoSided; i <= (uint)P_bUseSelfIllumColor; ++i)
			Params[i].Flags |= FlagNoDeclaredDefault;

		// main (rollout "NeL Material")
		r = &addBool(P_bLightMap, "bLightMap", M, 1, false, &CMaterialParams::bLightMap);
		r->Flags |= FlagDerived;
		r = &addBool(P_bUnlighted, "bUnlighted", M, 2, false, &CMaterialParams::bUnlighted);
		ui(*r, "Unlighted", "Light", "cbUnlighted");
		r = &addBool(P_bStainedGlassWindow, "bStainedGlassWindow", M, 2, false, &CMaterialParams::bStainedGlassWindow);
		ui(*r, "Lightmap stained glass window", "Light", "cbStainedGlassWindow");
		r = &addBool(P_bAlphaTest, "bAlphaTest", M, 2, false, &CMaterialParams::bAlphaTest);
		ui(*r, "Alpha Test", "Alpha", "cbAlphaTest");
		r = &addBool(P_bForceZWrite, "bForceZWrite", M, 2, false, &CMaterialParams::bForceZWrite);
		ui(*r, "Force ZWrite", "Z buffer", "cbForceZWrite");
		r = &addBool(P_bForceNoZWrite, "bForceNoZWrite", M, 2, false, &CMaterialParams::bForceNoZWrite);
		ui(*r, "Force No ZWrite", "Z buffer", "cbForceNoZWrite");
		r = &addBool(P_bWater, "bWater", M, 2, false, &CMaterialParams::bWater);
		r->Flags |= FlagDerived;
		// First seen in the v11 backup; absent from the schema of the oldest scripts (v7 to v9, the files of Scene 0x2004).
		r = &addBool(P_bWaterUseSceneEnvMapAbove, "bWaterUseSceneEnvMapAbove", M, 11, false, &CMaterialParams::bWaterUseSceneEnvMapAbove);
		ui(*r, "Use scene envmap above water", "Water", "cbWaterUseSceneEnvMapAbove");
		r = &addBool(P_bWaterUseSceneEnvMapUnder, "bWaterUseSceneEnvMapUnder", M, 11, false, &CMaterialParams::bWaterUseSceneEnvMapUnder);
		ui(*r, "under water", "Water", "cbWaterUseSceneEnvMapUnder");
		r = &addFloat(P_fBumpUScale, "fBumpUScale", M, ParamFloat, 2, 0.01f, &CMaterialParams::fBumpUScale);
		ui(*r, "U", "Water", "cfBumpUScale");
		r->RowLabel = "BumpMap Scale";
		range(*r, -10.f, 10.f, 0.001f);
		r = &addFloat(P_fBumpVScale, "fBumpVScale", M, ParamFloat, 2, 0.01f, &CMaterialParams::fBumpVScale);
		ui(*r, "V", "Water", "cfBumpVScale");
		r->RowLabel = "BumpMap Scale";
		range(*r, -10.f, 10.f, 0.001f);
		r = &addFloat(P_fBumpUSpeed, "fBumpUSpeed", M, ParamFloat, 2, 0.01f, &CMaterialParams::fBumpUSpeed);
		ui(*r, "U", "Water", "cfBumpUSpeed");
		r->RowLabel = "BumpMap Speed";
		range(*r, -10.f, 10.f, 0.001f);
		r = &addFloat(P_fBumpVSpeed, "fBumpVSpeed", M, ParamFloat, 2, 0.01f, &CMaterialParams::fBumpVSpeed);
		ui(*r, "V", "Water", "cfBumpVSpeed");
		r->RowLabel = "BumpMap Speed";
		range(*r, -10.f, 10.f, 0.001f);
		r = &addFloat(P_fDisplaceMapUScale, "fDisplaceMapUScale", M, ParamFloat, 2, 0.005f, &CMaterialParams::fDisplaceMapUScale);
		ui(*r, "U", "Water", "cfDisplaceMapUScale");
		r->RowLabel = "DisplaceMap Scale";
		range(*r, -10.f, 10.f, 0.001f);
		r = &addFloat(P_fDisplaceMapVScale, "fDisplaceMapVScale", M, ParamFloat, 2, 0.005f, &CMaterialParams::fDisplaceMapVScale);
		ui(*r, "V", "Water", "cfDisplaceMapVScale");
		r->RowLabel = "DisplaceMap Scale";
		range(*r, -10.f, 10.f, 0.001f);
		r = &addFloat(P_fDisplaceMapUSpeed, "fDisplaceMapUSpeed", M, ParamFloat, 2, 0.005f, &CMaterialParams::fDisplaceMapUSpeed);
		ui(*r, "U", "Water", "cfDisplaceMapUSpeed");
		r->RowLabel = "DisplaceMap Speed";
		range(*r, -10.f, 10.f, 0.001f);
		r = &addFloat(P_fDisplaceMapVSpeed, "fDisplaceMapVSpeed", M, ParamFloat, 2, 0.005f, &CMaterialParams::fDisplaceMapVSpeed);
		ui(*r, "V", "Water", "cfDisplaceMapVSpeed");
		r->RowLabel = "DisplaceMap Speed";
		range(*r, -10.f, 10.f, 0.001f);
		// First seen in the v5 backup (absent in v3). The script edits this float with an integer
		// spinner.
		r = &addFloat(P_fWaterHeightFactor, "fWaterHeightFactor", M, ParamFloat, 5, 1.f, &CMaterialParams::fWaterHeightFactor);
		ui(*r, "Water height factor", "Water", "cfWaterHeightFactor");
		range(*r, 0.f, 1000.f, 1.f);
		r->Flags |= FlagIntegerSpinner;
		r = &addInt(P_iWaterPoolID, "iWaterPoolID", M, 5, 0, &CMaterialParams::iWaterPoolID);
		ui(*r, "Water pool ID", "Water", "ciWaterPoolID");
		range(*r, 0.f, 3.f, 1.f);
		r = &addBool(P_bCalcWaterLightmap, "bCalcWaterLightmap", M, 7, false, &CMaterialParams::bCalcWaterLightmap);
		ui(*r, "Compute water lightmap", "Water", "cbCalcWaterLightmap");
		r->Flags |= FlagNotExported;
		r->Tooltip = "not used by the exporter";
		r = &addBool(P_bEnableWaterSplash, "bEnableWaterSplash", M, 10, true, &CMaterialParams::bEnableWaterSplash);
		ui(*r, "Enable water splash", "Water", "cbEnableWaterSplash");
		r = &addBool(P_bWaterRealtimeReflection, "bWaterRealtimeReflection", M, 15, false, &CMaterialParams::bWaterRealtimeReflection);
		ui(*r, "Realtime planar reflection", "Water", "cbWaterRealtimeReflection");
		r = &addBool(P_bWaterEnvMapCalcReflectivity, "bWaterEnvMapCalcReflectivity", M, 15, false, &CMaterialParams::bWaterEnvMapCalcReflectivity);
		ui(*r, "Calc reflectivity on envmap", "Water", "cbWaterEnvMapCalcReflectivity");
		r = &addFloat(P_fWaterFresnelBias, "fWaterFresnelBias", M, ParamFloat, 15, 0.15f, &CMaterialParams::fWaterFresnelBias);
		ui(*r, "", "Water", "cfWaterFresnelBias");
		r->RowLabel = "Reflectivity fresnel (bias/scale/power)";
		range(*r, 0.f, 1.f, 0.01f);
		r = &addFloat(P_fWaterFresnelScale, "fWaterFresnelScale", M, ParamFloat, 15, 0.85f, &CMaterialParams::fWaterFresnelScale);
		ui(*r, "", "Water", "cfWaterFresnelScale");
		r->RowLabel = "Reflectivity fresnel (bias/scale/power)";
		range(*r, 0.f, 2.f, 0.01f);
		r = &addFloat(P_fWaterFresnelPower, "fWaterFresnelPower", M, ParamFloat, 15, 2.f, &CMaterialParams::fWaterFresnelPower);
		ui(*r, "", "Water", "cfWaterFresnelPower");
		r->RowLabel = "Reflectivity fresnel (bias/scale/power)";
		range(*r, 0.1f, 8.f, 0.1f);
		r = &addBool(P_bColorVertex, "bColorVertex", M, 3, false, &CMaterialParams::bColorVertex);
		ui(*r, "Color Vertex", "Light", "cbColorVertex");
		r = &addBool(P_bAlphaVertex, "bAlphaVertex", M, 3, false, &CMaterialParams::bAlphaVertex);
		ui(*r, "Alpha Vertex", "Alpha", "cbAlphaVertex");
		r = &addInt(P_iAlphaVertexChannel, "iAlphaVertexChannel", M, 3, 0, &CMaterialParams::iAlphaVertexChannel);
		ui(*r, "Alpha Vertex Channel", "Alpha", "ciAlphaVertexChannel");
		range(*r, 0.f, 99.f, 1.f);
		r = &addBool(P_bAlphaBlend, "bAlphaBlend", M, 4, false, &CMaterialParams::bAlphaBlend);
		ui(*r, "Alpha Blend", "Alpha", "cbAlphaBlend");
		r = &addInt(P_iBlendSrcFunc, "iBlendSrcFunc", M, 4, 1, &CMaterialParams::iBlendSrcFunc);
		ui(*r, "Blend Source", "Alpha", "dlBlendSrcFunc");
		dropDown(*r, NLMTL_ITEMS(s_BlendItems));
		r = &addInt(P_iBlendDestFunc, "iBlendDestFunc", M, 4, 1, &CMaterialParams::iBlendDestFunc);
		ui(*r, "Blend Destination", "Alpha", "dlBlendDestFunc");
		dropDown(*r, NLMTL_ITEMS(s_BlendItems));
		// The Setup Stage drop-down of the NeL Textures rollout remembers its choice here.
		r = &addInt(P_iShader, "iShader", M, 4, 1, &CMaterialParams::iShader);
		ui(*r, "", "Setup Stage", "dlShader");
		r->RowLabel = "Automatic configuration of the texture slots with simple material.";
		r->Rollout = RolloutTextures;
		r->Flags |= FlagNotExported;
		dropDown(*r, NLMTL_ITEMS(s_SetupStageItems));
		r = &addFloat(P_fZBias, "fZBias", M, ParamFloat, 4, 0.f, &CMaterialParams::fZBias);
		ui(*r, "ZBias :", "Z buffer", "cfZBias");
		range(*r, -100.f, 100.f, 0.001f);
		r = &addInt(P_iLightMapChannel, "iLightMapChannel", M, 4, 2, &CMaterialParams::iLightMapChannel);
		ui(*r, "Lightmap Texture Channel", "Light", "ciLightMapChannel");
		range(*r, 0.f, 99.f, 1.f);
		r->ExportFallback = CParamValue::fromInt(0);
		r = &addInt(P_iShaderType, "iShaderType", M, 4, ShaderNormal, &CMaterialParams::iShaderType);
		ui(*r, "Shaders Type", "", "dlShaderType");
		dropDown(*r, NLMTL_ITEMS(s_ShaderTypeItems));
		r->ExportFallback = CParamValue::fromInt(0);
		r = &addBool(P_bUserColor, "bUserColor", M, 4, false, &CMaterialParams::bUserColor);
		r->Flags |= FlagDerived | FlagNoDeclaredDefault;
		r = &addBool(P_bSpecular, "bSpecular", M, 4, false, &CMaterialParams::bSpecular);
		r->Flags |= FlagDerived | FlagNoDeclaredDefault;
		r = &addBool(P_bNormalShader, "bNormalShader", M, 4, false, &CMaterialParams::bNormalShader);
		r->Flags |= FlagDerived | FlagNoDeclaredDefault;
		// First seen in the v11 backup (absent in v5).
		r = &addBool(P_bPerPixelLightingShader, "bPerPixelLightingShader", M, 11, false, &CMaterialParams::bPerPixelLightingShader);
		r->Flags |= FlagDerived | FlagNoDeclaredDefault;
		// The script's colour picker starts at [255,0,0]; the declared default (what a new material
		// stores) is [255,0,255].
		r = &addColor(P_cUserColor, "cUserColor", M, 4, color255(255, 0, 255), &CMaterialParams::cUserColor);
		ui(*r, "User Color", "Extended", "cpUserColor");
		r->ExportFallback = CParamValue::fromColor(CColorF(0.f, 0.f, 0.f));
		r = &addBool(P_bExportTextureMatrix, "bExportTextureMatrix", M, 5, false, &CMaterialParams::bExportTextureMatrix);
		ui(*r, "Export texture matrix", "Extended", "cbExportTextureMatrix");

		// textures (rollout "NeL Textures")
		for (uint i = 0; i < NumTextureSlots; ++i)
		{
			CParamInfo &e = add(enableSlotParam(i), formatName("bEnableSlot", i + 1), BlockTextures, ParamBool, 4);
			e.Default = CParamValue::fromBool(false);
			e.ExportFallback = e.Default;
			e.Label = NLMISC::toString("Texture %u", i + 1);
			e.Group = "Textures";
			e.Control = formatName("cbEnableSlot", i + 1);
			e.Slot = (sint)i;
			Access[e.Id].Owner = CParamAccess::OwnerSlot;
			Access[e.Id].Index = i;
			Access[e.Id].SBool = &CTextureSlot::Enabled;
		}
		for (uint i = 0; i < NumTextureSlots; ++i)
		{
			CParamInfo &e = add(texGenParam(i), formatName("bTexGen", i + 1), BlockTextures, ParamBool, 4);
			e.Default = CParamValue::fromBool(false);
			e.ExportFallback = e.Default;
			e.Label = "EnvMap";
			e.Group = "Textures";
			e.Control = formatName("cbTexGen", i + 1);
			e.Slot = (sint)i;
			Access[e.Id].Owner = CParamAccess::OwnerSlot;
			Access[e.Id].Index = i;
			Access[e.Id].SBool = &CTextureSlot::TexGen;
		}
		for (uint i = 0; i < NumTextureSlots; ++i)
		{
			CParamInfo &e = add(textureParam(i), formatName("tTexture", i + 1), BlockTextures, ParamTexMap, 4);
			e.Group = "Textures";
			e.Control = formatName("mbTexture", i + 1);
			e.Tooltip = NLMISC::toString("Select the texture %u", i + 1);
			e.Flags |= FlagNoDeclaredDefault;
			e.Slot = (sint)i;
			Access[e.Id].Owner = CParamAccess::OwnerSlot;
			Access[e.Id].Index = i;
		}

		// slot1..slot4 (rollouts "NeL Slot 1".."NeL Slot 4"). Slot 3 and 4 are "new in version 7"
		// by the script's comment; the Arg2 parameters (Mad operator) first appear in the v11 backup.
		// The script's NeL Slot 4 rollout shows iRgbArg1_4, iRgbArg1Operand_4, iAlphaArg1_4 and
		// iAlphaArg1Operand_4 in its Arg2 drop-downs and writes those values to the Arg2 parameters
		// on the next change of the rollout; here the Arg2 controls edit the Arg2 parameters.
		for (uint s = 0; s < NumStages; ++s)
		{
			TBlock block = (TBlock)(BlockSlot1 + s);
			uint32 since = s < 2 ? 4 : 7;
			// Fifth "Texture" item in the Arg0 lists: slot 1 alpha, slot 2 RGB, slot 3 alpha, slot 4 both
			bool rgbArg0Five = s == 1 || s == 3;
			bool alphaArg0Five = s == 0 || s == 2 || s == 3;
			addStageColor(s, StageConstant, "cConstant", block, since, color255(255, 255, 255), &CStageParams::cConstant, "Constant Color", "Extended", "cpConstant");
			addStageInt(s, StageRgbOperation, "iRgbOperation", block, since, 1, &CStageParams::iRgbOperation, "Operation", "RGB", "dlRgbOperation", NLMTL_ITEMS(s_OperationItems));
			addStageInt(s, StageRgbBlendSource, "iRgbBlendSource", block, since, 1, &CStageParams::iRgbBlendSource, "Blend Source", "RGB", "dlRgbBlendSource", NLMTL_ITEMS(s_BlendSourceItems));
			addStageInt(s, StageRgbArg0, "iRgbArg0", block, since, 1, &CStageParams::iRgbArg0, "Arg0", "RGB", "dlRgbArg0", items(s_Arg0Items, rgbArg0Five ? 5 : 4));
			addStageInt(s, StageRgbArg1, "iRgbArg1", block, since, 1, &CStageParams::iRgbArg1, "Arg1", "RGB", "dlRgbArg1", NLMTL_ITEMS(s_Arg12Items));
			addStageInt(s, StageRgbArg2, "iRgbArg2", block, 11, 1, &CStageParams::iRgbArg2, "Arg2", "RGB", "dlRgbArg2", NLMTL_ITEMS(s_Arg12Items));
			addStageInt(s, StageRgbArg0Operand, "iRgbArg0Operand", block, since, 1, &CStageParams::iRgbArg0Operand, "Oper0", "RGB", "dlRgbArg0Operand", NLMTL_ITEMS(s_OperandItems));
			addStageInt(s, StageRgbArg1Operand, "iRgbArg1Operand", block, since, 1, &CStageParams::iRgbArg1Operand, s == 0 ? "Oper1 Operand" : "Oper1", "RGB", "dlRgbArg1Operand", NLMTL_ITEMS(s_OperandItems));
			addStageInt(s, StageRgbArg2Operand, "iRgbArg2Operand", block, 11, 1, &CStageParams::iRgbArg2Operand, "Oper2", "RGB", "dlRgbArg2Operand", NLMTL_ITEMS(s_OperandItems));
			addStageInt(s, StageAlphaOperation, "iAlphaOperation", block, since, 1, &CStageParams::iAlphaOperation, "Operation", "Alpha", "dlAlphaOperation", NLMTL_ITEMS(s_OperationItems));
			addStageInt(s, StageAlphaBlendSource, "iAlphaBlendSource", block, since, 1, &CStageParams::iAlphaBlendSource, "Blend Source", "Alpha", "dlAlphaBlendSource", NLMTL_ITEMS(s_BlendSourceItems));
			addStageInt(s, StageAlphaArg0, "iAlphaArg0", block, since, 1, &CStageParams::iAlphaArg0, "Arg0", "Alpha", "dlAlphaArg0", items(s_Arg0Items, alphaArg0Five ? 5 : 4));
			addStageInt(s, StageAlphaArg1, "iAlphaArg1", block, since, 1, &CStageParams::iAlphaArg1, "Arg1", "Alpha", "dlAlphaArg1", NLMTL_ITEMS(s_Arg12Items));
			addStageInt(s, StageAlphaArg2, "iAlphaArg2", block, 11, 1, &CStageParams::iAlphaArg2, "Arg2", "Alpha", "dlAlphaArg2", NLMTL_ITEMS(s_Arg12Items));
			addStageInt(s, StageAlphaArg0Operand, "iAlphaArg0Operand", block, since, 3, &CStageParams::iAlphaArg0Operand, "Oper0", "Alpha", "dlAlphaArg0Operand", NLMTL_ITEMS(s_OperandItems));
			addStageInt(s, StageAlphaArg1Operand, "iAlphaArg1Operand", block, since, 3, &CStageParams::iAlphaArg1Operand, "Oper1", "Alpha", "dlAlphaArg1Operand", NLMTL_ITEMS(s_OperandItems));
			addStageInt(s, StageAlphaArg2Operand, "iAlphaArg2Operand", block, 11, 3, &CStageParams::iAlphaArg2Operand, "Oper2", "Alpha", "dlAlphaArg2Operand", NLMTL_ITEMS(s_OperandItems));
			addStageInt(s, StageTextureShader, "iTextureShader", block, since, 1, &CStageParams::iTextureShader, "Texture Shader", "Extended", "dlTextureShader", NLMTL_ITEMS(s_TextureShaderItems));
			CParamInfo &ca = addStageInt(s, StageConstantAlpha, "iConstantAlpha", block, since, 255, &CStageParams::iConstantAlpha, "Constant Alpha", "Extended", "sdConstantAlpha", std::vector<std::string>());
			range(ca, 0.f, 255.f, 1.f);
			ca.ExportFallback = CParamValue::fromInt(255);
		}
		nlassert(Params.size() == (size_t)ParamCount);
	}

	CParamInfo &addStageInt(uint stage, TStageField field, const char *base, TBlock block, uint32 since, sint32 def, sint32 CStageParams::*m,
	    const char *label, const char *group, const char *control, const std::vector<std::string> &list)
	{
		TParamId id = stageParam(stage, field);
		CParamInfo &r = add(id, formatName(base, stage + 1), block, ParamInt, since);
		r.Default = CParamValue::fromInt(def);
		// The material builder read the combiner integers with a fallback of 0 (the constant alpha
		// with 255).
		r.ExportFallback = CParamValue::fromInt(0);
		ui(r, label, group, control);
		if (!list.empty())
			dropDown(r, list);
		r.Slot = (sint)stage;
		Access[id].Owner = CParamAccess::OwnerStage;
		Access[id].Index = stage;
		Access[id].TInt = m;
		return r;
	}

	CParamInfo &addStageColor(uint stage, TStageField field, const char *base, TBlock block, uint32 since, const CColorF &def, CColorF CStageParams::*m,
	    const char *label, const char *group, const char *control)
	{
		TParamId id = stageParam(stage, field);
		CParamInfo &r = add(id, formatName(base, stage + 1), block, ParamColor, since);
		r.Default = CParamValue::fromColor(def);
		r.ExportFallback = CParamValue::fromColor(CColorF(1.f, 1.f, 1.f));
		ui(r, label, group, control);
		r.Slot = (sint)stage;
		Access[id].Owner = CParamAccess::OwnerStage;
		Access[id].Index = stage;
		Access[id].TColor = m;
		return r;
	}

	CTexFieldInfo &addField(TTexField id, const std::string &name, const std::string &label, const CParamValue &def)
	{
		nlassert((uint)id == TexFields.size());
		TexFields.push_back(CTexFieldInfo());
		CTexFieldInfo &r = TexFields.back();
		r.Id = id;
		r.Name = name;
		r.Type = def.type();
		r.Default = def;
		r.HasRange = false;
		r.RangeMin = r.RangeMax = r.Step = 0.f;
		r.Label = label;
		r.TrackCoord = -1;
		r.ReadOnly = false;
		r.Access = &TexAccess[id];
		TexByName[name] = id;
		return r;
	}

	void buildTexFields()
	{
		CTexFieldInfo *r;
		r = &addField(TexFieldKind, "kind", "Kind", CParamValue::fromInt(TexMapNone));
		r->Keywords = NLMTL_ITEMS(s_TexMapKindKeywords);
		nlassert(r->Keywords.size() == (size_t)NumTexMapKinds);
		TexAccess[TexFieldKind].Kind = &CTextureSlot::Kind;
		r = &addField(TexFieldClassName, "className", "Class", CParamValue::fromString(""));
		r->ReadOnly = true;
		TexAccess[TexFieldClassName].Str = &CTextureSlot::ClassName;
		addField(TexFieldName, "name", "Name", CParamValue::fromString(""));
		TexAccess[TexFieldName].Str = &CTextureSlot::Name;
		addField(TexFieldFile, "file", "Bitmap", CParamValue::fromString(""));
		TexAccess[TexFieldFile].Str = &CTextureSlot::File;
		for (uint k = 0; k < NumMultiBitmapFiles; ++k)
		{
			TTexField id = (TTexField)(TexFieldMultiFile1 + k);
			addField(id, NLMISC::toString("multiFile%u", k + 1), NLMISC::toString("ID %u:", k + 1), CParamValue::fromString(""));
			TexAccess[id].Multi = &CTextureSlot::MultiFiles;
			TexAccess[id].Index = k;
		}
		static const char *faceNames[NumCubeFaces] = { "cubeFilePosX", "cubeFileNegX", "cubeFilePosY", "cubeFileNegY", "cubeFilePosZ", "cubeFileNegZ" };
		static const char *faceLabels[NumCubeFaces] = { "+X", "-X", "+Y", "-Y", "+Z", "-Z" };
		for (uint k = 0; k < NumCubeFaces; ++k)
		{
			TTexField id = (TTexField)(TexFieldCubeFile1 + k);
			addField(id, faceNames[k], faceLabels[k], CParamValue::fromString(""));
			TexAccess[id].Cube = &CTextureSlot::CubeFiles;
			TexAccess[id].Index = k;
		}
		r = &addField(TexFieldUOffset, "uOffset", "U Offset", CParamValue::fromFloat(0.f));
		r->TrackCoord = TexMatUOffset;
		TexAccess[TexFieldUOffset].Float = &CTextureSlot::UOffset;
		r = &addField(TexFieldVOffset, "vOffset", "V Offset", CParamValue::fromFloat(0.f));
		r->TrackCoord = TexMatVOffset;
		TexAccess[TexFieldVOffset].Float = &CTextureSlot::VOffset;
		r = &addField(TexFieldUTiling, "uTiling", "U Tiling", CParamValue::fromFloat(1.f));
		r->TrackCoord = TexMatUTiling;
		TexAccess[TexFieldUTiling].Float = &CTextureSlot::UTiling;
		r = &addField(TexFieldVTiling, "vTiling", "V Tiling", CParamValue::fromFloat(1.f));
		r->TrackCoord = TexMatVTiling;
		TexAccess[TexFieldVTiling].Float = &CTextureSlot::VTiling;
		addField(TexFieldUAngle, "uAngle", "U Angle", CParamValue::fromFloat(0.f));
		TexAccess[TexFieldUAngle].Float = &CTextureSlot::UAngle;
		addField(TexFieldVAngle, "vAngle", "V Angle", CParamValue::fromFloat(0.f));
		TexAccess[TexFieldVAngle].Float = &CTextureSlot::VAngle;
		r = &addField(TexFieldWAngle, "wAngle", "W Angle", CParamValue::fromFloat(0.f));
		r->TrackCoord = TexMatWAngle;
		TexAccess[TexFieldWAngle].Float = &CTextureSlot::WAngle;
		addField(TexFieldWrapU, "wrapU", "U Tile", CParamValue::fromBool(true));
		TexAccess[TexFieldWrapU].Bool = &CTextureSlot::WrapU;
		addField(TexFieldWrapV, "wrapV", "V Tile", CParamValue::fromBool(true));
		TexAccess[TexFieldWrapV].Bool = &CTextureSlot::WrapV;
		r = &addField(TexFieldMapChannel, "mapChannel", "Map Channel", CParamValue::fromInt(1));
		r->HasRange = true;
		r->RangeMin = 1.f;
		r->RangeMax = 99.f;
		r->Step = 1.f;
		TexAccess[TexFieldMapChannel].Int = &CTextureSlot::MapChannel;
		addField(TexFieldCropApply, "cropApply", "Apply", CParamValue::fromBool(false));
		TexAccess[TexFieldCropApply].Bool = &CTextureSlot::CropApply;
		addField(TexFieldCropU, "cropU", "U", CParamValue::fromFloat(0.f));
		TexAccess[TexFieldCropU].Float = &CTextureSlot::CropU;
		addField(TexFieldCropV, "cropV", "V", CParamValue::fromFloat(0.f));
		TexAccess[TexFieldCropV].Float = &CTextureSlot::CropV;
		addField(TexFieldCropW, "cropW", "W", CParamValue::fromFloat(1.f));
		TexAccess[TexFieldCropW].Float = &CTextureSlot::CropW;
		addField(TexFieldCropH, "cropH", "H", CParamValue::fromFloat(1.f));
		TexAccess[TexFieldCropH].Float = &CTextureSlot::CropH;
		nlassert(TexFields.size() == (size_t)NumTexFields);
	}

	void buildIds()
	{
		for (uint b = 0; b < NumBlocks; ++b)
			Count14[b] = Count15[b] = 0;
		for (uint i = 0; i < Params.size(); ++i)
		{
			const CParamInfo &r = Params[i];
			Ids14[i] = r.Since <= 14 ? (sint)Count14[r.Block]++ : -1;
			Ids15[i] = r.Since <= 15 ? (sint)Count15[r.Block]++ : -1;
		}
	}

	void buildStandardFields()
	{
		CStandardFieldInfo &opacity = StandardFields[StandardOpacityMapEnabled];
		opacity.Id = StandardOpacityMapEnabled;
		opacity.Name = "standard.opacityMapEnabled";
		opacity.Type = CParamValue::TypeBool;
		opacity.Label = "Opacity map";
	}

	void buildNoRows()
	{
		NoParam.Id = ParamCount;
		NoParam.Name = "Unknown parameter";
		NoParam.Block = NumBlocks;
		NoParam.Type = ParamBool;
		NoParam.HasRange = false;
		NoParam.RangeMin = NoParam.RangeMax = NoParam.Step = 0.f;
		NoParam.Label = "Unknown parameter";
		NoParam.Rollout = NumRollouts;
		NoParam.Since = 0;
		NoParam.Flags = 0;
		NoParam.Slot = -1;
		NoParam.Access = &NoParamAccess;
		NoStandardField.Id = NumStandardFields;
		NoStandardField.Name = "Unknown value";
		NoStandardField.Type = CParamValue::TypeNone;
		NoStandardField.Label = "Unknown value";
	}
};

// Built on the first use, which may come from two threads at once: a function-local static is not
// initialised safely by a C++03 compiler, so the catalogue is built under the lock and published only
// when it is complete. The mutex is a namespace-scope object, constructed before main.
NLMISC::CMutex s_CatalogueMutex;

// The ids that named no row, each told once: code that takes a key apart wrongly may do so at every refresh
std::set<uint> s_MissedParams;
std::set<uint> s_MissedFields;

bool firstMiss(std::set<uint> &missed, uint id)
{
	NLMISC::CAutoMutex<NLMISC::CMutex> lock(s_CatalogueMutex);
	return missed.insert(id).second;
}
const CCatalogue *s_Catalogue = nullptr;

const CCatalogue &catalogue()
{
	NLMISC::CAutoMutex<NLMISC::CMutex> lock(s_CatalogueMutex);
	if (!s_Catalogue)
		s_Catalogue = new CCatalogue();
	return *s_Catalogue;
}

} /* anonymous namespace */

// Checked here rather than in the header: the parameter enum counts NumStageParams per stage.
typedef char TCheckStageParams[(NumStageParams == (uint)NumStageFields) ? 1 : -1];

// ---------------------------------------------------------------------------------------------

const std::vector<CParamInfo> &paramCatalogue()
{
	return catalogue().Params;
}

const CParamInfo &paramInfo(TParamId id)
{
	const CCatalogue &c = catalogue();
	if ((uint)id < (uint)ParamCount) return c.Params[id];
	// a key of another kind taken apart as the key of a parameter (the Param of a key of a TStandardField is
	// ParamCount): an answer that names no parameter, not the end of the program
	if (firstMiss(s_MissedParams, (uint)id))
		nlwarning("NeL Material catalogue: no parameter of the script has the id %u: a key of another kind was taken apart as the key of a parameter; "
		          "the code that takes a key apart has to ask its kind first (CParamKey::isParam, isStandardField)",
		    (uint)id);
	return c.NoParam;
}

bool findParam(const std::string &name, TParamId &out)
{
	const std::map<std::string, TParamId> &m = catalogue().ByName;
	std::map<std::string, TParamId>::const_iterator it = m.find(name);
	if (it == m.end()) return false;
	out = it->second;
	return true;
}

const char *rolloutTitle(TRollout rollout)
{
	switch (rollout)
	{
	case RolloutBasic: return "NeL Basic Parameters";
	case RolloutMaterial: return "NeL Material";
	case RolloutTextures: return "NeL Textures";
	case RolloutSlot1: return "NeL Slot 1";
	case RolloutSlot2: return "NeL Slot 2";
	case RolloutSlot3: return "NeL Slot 3";
	case RolloutSlot4: return "NeL Slot 4";
	default: break;
	}
	return "";
}

const char *blockName(TBlock block)
{
	switch (block)
	{
	case BlockNlbp: return "nlbp";
	case BlockMain: return "main";
	case BlockTextures: return "textures";
	case BlockSlot1: return "slot1";
	case BlockSlot2: return "slot2";
	case BlockSlot3: return "slot3";
	case BlockSlot4: return "slot4";
	default: break;
	}
	return "";
}

const char *paramTypeName(TParamType type)
{
	switch (type)
	{
	case ParamBool: return "boolean";
	case ParamInt: return "integer";
	case ParamFloat: return "float";
	case ParamPercent: return "percent";
	case ParamColor: return "color";
	case ParamTexMap: return "texturemap";
	}
	return "";
}

CParamValue::TType valueTypeOf(TParamType type)
{
	switch (type)
	{
	case ParamBool: return CParamValue::TypeBool;
	case ParamInt: return CParamValue::TypeInt;
	case ParamFloat:
	case ParamPercent: return CParamValue::TypeFloat;
	case ParamColor: return CParamValue::TypeColor;
	case ParamTexMap: return CParamValue::TypeNone;
	}
	return CParamValue::TypeNone;
}

bool hasParamTable(uint32 scriptVersion)
{
	return scriptVersion == 14 || scriptVersion == 15;
}

sint scriptParamId(TParamId id, uint32 scriptVersion)
{
	if ((uint)id >= (uint)ParamCount) return -1;
	if (scriptVersion == 14) return catalogue().Ids14[id];
	if (scriptVersion == 15) return catalogue().Ids15[id];
	return -1;
}

uint scriptBlockParamCount(TBlock block, uint32 scriptVersion)
{
	if ((uint)block >= (uint)NumBlocks) return 0;
	if (scriptVersion == 14) return catalogue().Count14[block];
	if (scriptVersion == 15) return catalogue().Count15[block];
	return 0;
}

// ---------------------------------------------------------------------------------------------
// Generic access

static const char *valueTypeName(CParamValue::TType t)
{
	switch (t)
	{
	case CParamValue::TypeNone: return "none";
	case CParamValue::TypeBool: return "bool";
	case CParamValue::TypeInt: return "int";
	case CParamValue::TypeFloat: return "float";
	case CParamValue::TypeColor: return "color";
	case CParamValue::TypeString: return "string";
	}
	return "";
}

CParamValue getParam(const CMaterialParams &params, TParamId id)
{
	const CParamInfo &r = paramInfo(id);
	const CParamAccess &a = *r.Access;
	switch (a.Owner)
	{
	case CParamAccess::OwnerMaterial:
		if (a.MBool) return CParamValue::fromBool(params.*a.MBool);
		if (a.MInt) return CParamValue::fromInt(params.*a.MInt);
		if (a.MFloat) return CParamValue::fromFloat(params.*a.MFloat);
		if (a.MColor) return CParamValue::fromColor(params.*a.MColor);
		break;
	case CParamAccess::OwnerSlot:
		if (a.SBool) return CParamValue::fromBool(params.Slots[a.Index].*a.SBool);
		break;
	case CParamAccess::OwnerStage:
		if (a.TInt) return CParamValue::fromInt(params.Stages[a.Index].*a.TInt);
		if (a.TColor) return CParamValue::fromColor(params.Stages[a.Index].*a.TColor);
		break;
	}
	return CParamValue();
}

bool setParam(CMaterialParams &params, TParamId id, const CParamValue &value, std::string *err)
{
	if ((uint)id >= (uint)ParamCount)
	{
		if (err) *err = NLMISC::toString("no parameter of the NeL Material script has the id %u", (uint)id);
		return false;
	}
	const CParamInfo &r = paramInfo(id);
	const CParamAccess &a = *r.Access;
	CParamValue v = value;
	if (a.ValueType == CParamValue::TypeBool && v.type() == CParamValue::TypeInt)
		v = CParamValue::fromBool(v.asInt() != 0);
	if (a.ValueType == CParamValue::TypeNone || v.type() != a.ValueType)
	{
		if (err)
			*err = "parameter " + r.Name + " is of type " + paramTypeName(r.Type) + ", the value is of type " + valueTypeName(value.type());
		return false;
	}
	switch (a.Owner)
	{
	case CParamAccess::OwnerMaterial:
		if (a.MBool) params.*a.MBool = v.asBool();
		else if (a.MInt) params.*a.MInt = v.asInt();
		else if (a.MFloat) params.*a.MFloat = v.asFloat();
		else if (a.MColor) params.*a.MColor = v.asColor();
		break;
	case CParamAccess::OwnerSlot:
		if (a.SBool) params.Slots[a.Index].*a.SBool = v.asBool();
		break;
	case CParamAccess::OwnerStage:
		if (a.TInt) params.Stages[a.Index].*a.TInt = v.asInt();
		else if (a.TColor) params.Stages[a.Index].*a.TColor = v.asColor();
		break;
	}
	return true;
}

const std::vector<CTexFieldInfo> &texFieldCatalogue()
{
	return catalogue().TexFields;
}

const CTexFieldInfo &texFieldInfo(TTexField id)
{
	nlassert((uint)id < (uint)NumTexFields);
	return catalogue().TexFields[id];
}

bool findTexField(const std::string &name, TTexField &out)
{
	const std::map<std::string, TTexField> &m = catalogue().TexByName;
	std::map<std::string, TTexField>::const_iterator it = m.find(name);
	if (it == m.end()) return false;
	out = it->second;
	return true;
}

TTexField texMatCoordField(TTexMatCoord coord)
{
	switch (coord)
	{
	case TexMatUOffset: return TexFieldUOffset;
	case TexMatVOffset: return TexFieldVOffset;
	case TexMatUTiling: return TexFieldUTiling;
	case TexMatVTiling: return TexFieldVTiling;
	case TexMatWAngle: return TexFieldWAngle;
	default: break;
	}
	return NumTexFields;
}

CParamValue getTexField(const CTextureSlot &slot, TTexField id)
{
	const CTexFieldAccess &a = *texFieldInfo(id).Access;
	if (a.Kind) return CParamValue::fromInt((sint32)(slot.*a.Kind));
	if (a.Str) return CParamValue::fromString(slot.*a.Str);
	if (a.Multi) return CParamValue::fromString((slot.*a.Multi)[a.Index]);
	if (a.Cube) return CParamValue::fromString((slot.*a.Cube)[a.Index]);
	if (a.Float) return CParamValue::fromFloat(slot.*a.Float);
	if (a.Bool) return CParamValue::fromBool(slot.*a.Bool);
	if (a.Int) return CParamValue::fromInt(slot.*a.Int);
	return CParamValue();
}

bool setTexField(CTextureSlot &slot, TTexField id, const CParamValue &value, std::string *err)
{
	const CTexFieldInfo &r = texFieldInfo(id);
	const CTexFieldAccess &a = *r.Access;
	CParamValue v = value;
	if (r.Type == CParamValue::TypeBool && v.type() == CParamValue::TypeInt)
		v = CParamValue::fromBool(v.asInt() != 0);
	if (v.type() != r.Type)
	{
		if (err)
			*err = "texmap field " + r.Name + " is of type " + valueTypeName(r.Type) + ", the value is of type " + valueTypeName(value.type());
		return false;
	}
	if (a.Kind)
	{
		if (v.asInt() < 0 || v.asInt() >= (sint32)NumTexMapKinds)
		{
			if (err) *err = "texmap kind " + v.toString() + " is out of range";
			return false;
		}
		slot.*a.Kind = (TTexMapKind)v.asInt();
	}
	else if (a.Str) slot.*a.Str = v.asString();
	else if (a.Multi) (slot.*a.Multi)[a.Index] = v.asString();
	else if (a.Cube) (slot.*a.Cube)[a.Index] = v.asString();
	else if (a.Float) slot.*a.Float = v.asFloat();
	else if (a.Bool) slot.*a.Bool = v.asBool();
	else if (a.Int) slot.*a.Int = v.asInt();
	return true;
}

const CStandardFieldInfo &standardFieldInfo(TStandardField id)
{
	const CCatalogue &c = catalogue();
	if ((uint)id < (uint)NumStandardFields) return c.StandardFields[id];
	// a key of another kind taken for one of a value of a Standard material: an answer that names none
	if (firstMiss(s_MissedFields, (uint)id))
		nlwarning("NeL Material catalogue: no value of a Standard material has the id %u: a key of another kind was taken apart as the key of one; "
		          "the code that takes a key apart has to ask its kind first (CParamKey::isStandardField)",
		    (uint)id);
	return c.NoStandardField;
}

bool findStandardField(const std::string &name, TStandardField &out)
{
	const CCatalogue &c = catalogue();
	for (uint i = 0; i < (uint)NumStandardFields; ++i)
	{
		if (c.StandardFields[i].Name != name) continue;
		out = (TStandardField)i;
		return true;
	}
	return false;
}

CParamValue getStandardField(const CMaterialParams &params, TStandardField id)
{
	switch (id)
	{
	case StandardOpacityMapEnabled: return CParamValue::fromBool(params.OpacityMap.Enabled);
	default: return CParamValue();
	}
}

bool setStandardField(CMaterialParams &params, TStandardField id, const CParamValue &value, std::string *err)
{
	if ((uint)id >= (uint)NumStandardFields)
	{
		if (err) *err = "no such value of a Standard material";
		return false;
	}
	const CStandardFieldInfo &r = standardFieldInfo(id);
	if (value.type() != r.Type && !(r.Type == CParamValue::TypeBool && value.type() == CParamValue::TypeInt))
	{
		if (err) *err = r.Name + " takes another kind of value than " + value.toString();
		return false;
	}
	switch (id)
	{
	case StandardOpacityMapEnabled:
		params.OpacityMap.Enabled = value.type() == CParamValue::TypeInt ? value.asInt() != 0 : value.asBool();
		return true;
	default:
		return false;
	}
}

std::string paramKeyName(const CParamKey &key)
{
	if (key.isStandardField()) return standardFieldInfo(key.Standard).Name;
	std::string name = paramInfo(key.Param).Name;
	if (key.isTexField()) name += "." + texFieldInfo(key.Field).Name;
	return name;
}

bool findParamKey(const std::string &name, CParamKey &out)
{
	TStandardField standard;
	if (findStandardField(name, standard))
	{
		out = CParamKey(standard);
		return true;
	}
	const std::string::size_type dot = name.find('.');
	TParamId param;
	if (!findParam(name.substr(0, dot), param)) return false;
	if (dot == std::string::npos)
	{
		out = CParamKey(param);
		return true;
	}
	if (paramInfo(param).Type != ParamTexMap) return false;
	TTexField field;
	if (!findTexField(name.substr(dot + 1), field)) return false;
	out = CParamKey(param, field);
	return true;
}

CParamValue::TType paramKeyValueType(const CParamKey &key)
{
	if (key.isStandardField()) return standardFieldInfo(key.Standard).Type;
	if (key.isTexField()) return texFieldInfo(key.Field).Type;
	return valueTypeOf(paramInfo(key.Param).Type);
}

CParamValue getValue(const CMaterialParams &params, const CParamKey &key)
{
	if (key.isStandardField())
		return getStandardField(params, key.Standard);
	if (!key.isTexField())
		return getParam(params, key.Param);
	const CParamInfo &r = paramInfo(key.Param);
	if (r.Type != ParamTexMap) return CParamValue();
	return getTexField(params.Slots[r.Slot], key.Field);
}

bool setValue(CMaterialParams &params, const CParamKey &key, const CParamValue &value, std::string *err)
{
	if (key.isStandardField())
		return setStandardField(params, key.Standard, value, err);
	if (!key.isTexField())
		return setParam(params, key.Param, value, err);
	const CParamInfo &r = paramInfo(key.Param);
	if (r.Type != ParamTexMap)
	{
		if (err) *err = "parameter " + r.Name + " has no texmap fields";
		return false;
	}
	return setTexField(params.Slots[r.Slot], key.Field, value, err);
}

bool applyChanges(CMaterialParams &params, const std::vector<CParamChange> &changes, std::string *err)
{
	for (uint i = 0; i < changes.size(); ++i)
		if (!setValue(params, changes[i].Key, changes[i].Value, err))
			return false;
	return true;
}

// ---------------------------------------------------------------------------------------------
// Defaults

void applyCatalogueDefaults(CMaterialParams &params)
{
	const std::vector<CParamInfo> &rows = paramCatalogue();
	for (uint i = 0; i < rows.size(); ++i)
		if (rows[i].Type != ParamTexMap)
			setParam(params, rows[i].Id, rows[i].Default);
	for (uint s = 0; s < NumTextureSlots; ++s)
		applyTexMapDefaults(params.Slots[s]);
}

void applyTexMapDefaults(CTextureSlot &slot)
{
	const std::vector<CTexFieldInfo> &rows = texFieldCatalogue();
	for (uint i = 0; i < rows.size(); ++i)
		setTexField(slot, rows[i].Id, rows[i].Default);
	for (uint c = 0; c < NumTexMatCoords; ++c)
		slot.Tracks[c] = CParamTrack();
}

void applyStageDefaults(CStageParams &stage)
{
	const std::vector<CParamInfo> &rows = paramCatalogue();
	for (uint f = 0; f < NumStageFields; ++f)
	{
		const CParamInfo &r = rows[stageParam(0, (TStageField)f)];
		const CParamAccess &a = *r.Access;
		if (a.TInt) stage.*a.TInt = r.Default.asInt();
		else if (a.TColor) stage.*a.TColor = r.Default.asColor();
	}
}

} /* namespace NLMTL */

/* end of file */
