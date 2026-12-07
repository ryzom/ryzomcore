/**
 * \file ut_nel_material_json.test.cpp
 * \brief The sidecar's nel_material_script object: seeded random round trips, key order, missing,
 * unknown and malformed keys; the reverse mapping from built materials.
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

#include <algorithm>
#include <clocale>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include <nel/misc/common.h>
#include <nel/misc/mem_stream.h>
#include <nel/3d/material.h>
#include <nel/3d/register_3d.h>

#include "../../nel_gltf/json_value.h"
#include "../material_build.h"
#include "../material_catalogue.h"
#include "../material_logic.h"
#include "../material_params.h"
#include "../material_script_json.h"

using namespace NLMTL;
using NL3D::CMaterial;
using NLGLTF::CJsonValue;

namespace {

void ensureSerial3d()
{
	static bool s_Done = false;
	if (!s_Done)
	{
		NL3D::registerSerial3d();
		s_Done = true;
	}
}

std::string randomString(std::mt19937 &rng)
{
	static const char *pieces[] = { "a", "B", "_", ".tga", "\\", "\"", "/", "R:", " ", "\xc3\xa9", "\t", "\n", "0" };
	std::uniform_int_distribution<int> len(0, 6), piece(0, (int)(sizeof(pieces) / sizeof(pieces[0])) - 1);
	std::string s;
	int n = len(rng);
	for (int i = 0; i < n; ++i)
		s += pieces[piece(rng)];
	return s;
}

CParamTrack randomTrack(std::mt19937 &rng)
{
	CParamTrack t;
	std::uniform_int_distribution<int> kind(0, 3), count(0, 4), tick(-9600, 96000), coin(0, 1);
	std::uniform_real_distribution<float> val(-10.f, 10.f);
	int k = kind(rng);
	if (k == 3) return t; // no track
	t.Interpolation = (CParamTrack::TInterpolation)k;
	int n = count(rng);
	for (int i = 0; i < n; ++i)
		t.Keys.push_back(CTrackKey(tick(rng), val(rng)));
	if (coin(rng))
	{
		t.HasRange = true;
		t.RangeBegin = tick(rng);
		t.RangeEnd = tick(rng);
	}
	if (t.Interpolation == CParamTrack::Other)
		t.ControllerClass = "(0x2011, 0x0) 'Bezier Color'";
	return t;
}

CMaterialParams randomParams(std::mt19937 &rng)
{
	CMaterialParams p;
	std::uniform_int_distribution<int> coin(0, 1), ival(-5, 300), byte(0, 255), kind(0, NumTexMapKinds - 1);
	std::uniform_real_distribution<float> fval(-1000.f, 1000.f);
	p.Version = coin(rng) ? 15 : 14;
	for (const CParamInfo &r : paramCatalogue())
	{
		switch (r.Type)
		{
		case ParamBool: setParam(p, r.Id, CParamValue::fromBool(coin(rng) != 0)); break;
		case ParamInt: setParam(p, r.Id, CParamValue::fromInt(ival(rng))); break;
		case ParamFloat:
		case ParamPercent: setParam(p, r.Id, CParamValue::fromFloat(fval(rng))); break;
		case ParamColor:
			setParam(p, r.Id, CParamValue::fromColor(CColorF((float)byte(rng) / 255.f, (float)byte(rng) / 255.f, (float)byte(rng) / 255.f)));
			break;
		case ParamTexMap: {
			CTextureSlot &s = p.Slots[r.Slot];
			for (const CTexFieldInfo &f : texFieldCatalogue())
			{
				switch (f.Type)
				{
				case CParamValue::TypeBool: setTexField(s, f.Id, CParamValue::fromBool(coin(rng) != 0)); break;
				case CParamValue::TypeInt: setTexField(s, f.Id, CParamValue::fromInt(f.Id == TexFieldKind ? kind(rng) : ival(rng))); break;
				case CParamValue::TypeFloat: setTexField(s, f.Id, CParamValue::fromFloat(fval(rng) / 100.f)); break;
				case CParamValue::TypeString: setTexField(s, f.Id, CParamValue::fromString(randomString(rng))); break;
				default: break;
				}
			}
			for (uint c = 0; c < NumTexMatCoords; ++c)
				s.Tracks[c] = randomTrack(rng);
			break;
		}
		}
	}
	return p;
}

bool roundTrip(const CMaterialParams &p, CMaterialParams &q, CScriptJsonReport &report, std::string &text)
{
	CJsonValue obj;
	scriptParamsToJson(p, obj);
	text.clear();
	obj.write(text);
	CJsonValue back;
	std::string err;
	if (!back.parse(text, &err))
	{
		report.Errors.push_back("parse: " + err);
		return false;
	}
	return scriptParamsFromJson(back, q, report);
}

std::vector<uint8> serialBytes(const NL3D::CMaterial &m)
{
	ensureSerial3d();
	NLMISC::CMemStream ms(false);
	const_cast<NL3D::CMaterial &>(m).serial(ms);
	return std::vector<uint8>(ms.buffer(), ms.buffer() + ms.length());
}

bool contains(const std::vector<std::string> &v, const std::string &s)
{
	return std::find(v.begin(), v.end(), s) != v.end();
}

} // namespace

TEST(NelMaterialJson, RandomRoundTrip)
{
	std::mt19937 rng(20261129);
	for (int i = 0; i < 300; ++i)
	{
		SCOPED_TRACE(i);
		CMaterialParams p = randomParams(rng);
		CMaterialParams q;
		CScriptJsonReport report;
		std::string text;
		ASSERT_TRUE(roundTrip(p, q, report, text)) << (report.Errors.empty() ? std::string() : report.Errors[0]);
		EXPECT_TRUE(report.UnknownKeys.empty());
		EXPECT_TRUE(report.MissingKeys.empty()) << report.MissingKeys[0];
		ASSERT_TRUE(q == p) << text;
	}
}

TEST(NelMaterialJson, NewMaterialLayout)
{
	CMaterialParams p = newMaterialParams("m");
	CJsonValue obj;
	std::vector<std::string> warnings;
	scriptParamsToJson(p, obj, &warnings);
	EXPECT_TRUE(warnings.empty()) << "the new material's colours are 8-bit";
	ASSERT_TRUE(obj.isObject());
	ASSERT_EQ(obj.members().size(), (size_t)ParamCount + 1);
	EXPECT_EQ(obj.members()[0].first, "version");
	for (uint i = 0; i < (uint)ParamCount; ++i)
		EXPECT_EQ(obj.members()[i + 1].first, paramInfo((TParamId)i).Name);
	EXPECT_EQ(obj.getInt("version", 0), 15);
	EXPECT_EQ(obj.getString("cAmbient", ""), "3f3f3f");
	EXPECT_EQ(obj.getString("cUserColor", ""), "ff00ff");
	EXPECT_EQ(obj.getBool("bEnableSlot_1", false), true);
	EXPECT_EQ(obj.getInt("iShaderType", 0), 1);
	const CJsonValue *slot = obj.get("tTexture_1");
	ASSERT_NE(slot, nullptr);
	EXPECT_EQ(slot->getString("kind", ""), "none");
	EXPECT_EQ(slot->get("tracks"), nullptr);
	std::string text;
	obj.write(text);
	EXPECT_NE(text.find("\"pGlossiness\":0.100000001"), std::string::npos) << "%.9g floats";
	EXPECT_NE(text.find("\"pOpacity\":1.0,"), std::string::npos) << "forced decimal marker";
	EXPECT_NE(text.find("\"uTiling\":1.0"), std::string::npos);
}

TEST(NelMaterialJson, ColourPrecisionWarning)
{
	CMaterialParams p;
	p.cDiffuse = CColorF(0.5f, 0.f, 0.f);
	CJsonValue obj;
	std::vector<std::string> warnings;
	scriptParamsToJson(p, obj, &warnings);
	ASSERT_EQ(warnings.size(), 1u);
	EXPECT_EQ(warnings[0].compare(0, 9, "cDiffuse "), 0) << warnings[0];
	EXPECT_EQ(obj.getString("cDiffuse", ""), "800000");
}

TEST(NelMaterialJson, MissingAndUnknownKeys)
{
	CJsonValue obj;
	ASSERT_TRUE(obj.parse("{\"version\":15,\"bTwoSided\":true,\"foo\":1,\"tTexture_2\":{\"kind\":\"bitmap\",\"file\":\"a.tga\",\"bar\":2,"
	                      "\"tracks\":{\"uOffset\":{\"interpolation\":\"linear\",\"keys\":[[0,0.0],[4800,1.0]]},\"cropU\":{}}}}"));
	CMaterialParams p;
	CScriptJsonReport report;
	EXPECT_TRUE(scriptParamsFromJson(obj, p, report)) << (report.Errors.empty() ? "" : report.Errors[0]);
	EXPECT_TRUE(p.bTwoSided);
	EXPECT_EQ(p.Slots[1].Kind, TexMapBitmap);
	EXPECT_EQ(p.Slots[1].File, "a.tga");
	ASSERT_EQ(p.Slots[1].Tracks[TexMatUOffset].Keys.size(), 2u);
	EXPECT_EQ(p.Slots[1].Tracks[TexMatUOffset].Keys[1], CTrackKey(4800, 1.f));
	EXPECT_TRUE(contains(report.UnknownKeys, "foo"));
	EXPECT_TRUE(contains(report.UnknownKeys, "tTexture_2.bar"));
	EXPECT_TRUE(contains(report.UnknownKeys, "tTexture_2.tracks.cropU")) << "only placement coordinates animate";
	EXPECT_TRUE(contains(report.MissingKeys, "cAmbient"));
	EXPECT_TRUE(contains(report.MissingKeys, "tTexture_1"));
	EXPECT_TRUE(contains(report.MissingKeys, "tTexture_2.uTiling"));
	EXPECT_FALSE(contains(report.MissingKeys, "bTwoSided"));
	EXPECT_FALSE(contains(report.MissingKeys, "version"));
	// Missing keys take the catalogue default
	EXPECT_EQ(p.cAmbient, CMaterialParams().cAmbient);
	EXPECT_EQ(p.Slots[1].UTiling, 1.f);
	EXPECT_EQ(p.Version, 15u);
}

TEST(NelMaterialJson, MalformedValues)
{
	const char *cases[] = {
		"{\"version\":15,\"bTwoSided\":1}",
		"{\"version\":15,\"cAmbient\":\"zz0000\"}",
		"{\"version\":15,\"cAmbient\":\"fff\"}",
		"{\"version\":16}",
		"{\"version\":15,\"iShaderType\":1.5}",
		"{\"version\":15,\"pOpacity\":\"1\"}",
		"{\"version\":15,\"tTexture_1\":{\"kind\":\"photo\"}}",
		"{\"version\":15,\"tTexture_1\":3}",
		"{\"version\":15,\"tTexture_1\":{\"tracks\":{\"uOffset\":{\"keys\":[[0]]}}}}",
	};
	for (const char *c : cases)
	{
		SCOPED_TRACE(c);
		CJsonValue obj;
		ASSERT_TRUE(obj.parse(c));
		CMaterialParams p;
		CScriptJsonReport report;
		EXPECT_FALSE(scriptParamsFromJson(obj, p, report));
		EXPECT_FALSE(report.Errors.empty());
	}
	// An integer is accepted for a float, null for an empty slot
	CJsonValue obj;
	ASSERT_TRUE(obj.parse("{\"version\":14,\"pOpacity\":1,\"tTexture_3\":null}"));
	CMaterialParams p;
	CScriptJsonReport report;
	EXPECT_TRUE(scriptParamsFromJson(obj, p, report));
	EXPECT_EQ(p.pOpacity, 1.f);
	EXPECT_EQ(p.Version, 14u);
	EXPECT_EQ(p.Slots[2].Kind, TexMapNone);
	// Not an object
	CJsonValue arr;
	ASSERT_TRUE(arr.parse("[1]"));
	EXPECT_FALSE(scriptParamsFromJson(arr, p, report));
}

namespace {

// A material whose every built value the reverse mapping determines
CMaterialParams importableNormal()
{
	CMaterialParams p = newMaterialParams("Imported");
	p.cDiffuse = CColorF(10.f / 255.f, 20.f / 255.f, 30.f / 255.f);
	p.pOpacity = 200.f / 255.f;
	p.cAmbient = CColorF(1.f / 255.f, 2.f / 255.f, 3.f / 255.f);
	p.cSpecular = CColorF(1.f, 0.f, 1.f);
	p.pSpecularLevel = 1.f;
	p.pGlossiness = 0.5f;
	p.bUseSelfIllumColor = true;
	p.cSelfIllumColor = CColorF(0.f, 1.f, 0.f);
	p.bTwoSided = true;
	p.bAlphaBlend = true;
	p.iBlendSrcFunc = 3;
	p.iBlendDestFunc = 2;
	p.bForceZWrite = true;
	p.fZBias = -0.5f;
	p.bColorVertex = true;
	p.bStainedGlassWindow = true;
	applyStagePreset(p, StagePresetMixTwoTextures);
	p.Slots[0].Kind = TexMapBitmap;
	p.Slots[0].File = "wood.tga";
	p.Slots[1].Kind = TexMapMultiBitmap;
	p.Slots[1].MultiFiles[0] = "a.tga";
	p.Slots[1].MultiFiles[1] = "b.tga";
	p.Slots[1].WrapV = false;
	p.Slots[2].Enabled = true;
	p.Slots[2].TexGen = true;
	p.Slots[2].Kind = TexMapBitmap;
	p.Slots[2].File = "env.tga";
	p.Stages[2].iRgbOperation = 6;
	p.Stages[2].iRgbArg2 = 4;
	p.Stages[3].iTextureShader = 5;
	p.Stages[3].iRgbArg0 = 5; // the fifth "Texture" item of some Arg0 lists
	return p;
}

/// Whether one line of the list starts with the text.
bool hasLine(const std::vector<std::string> &lines, const std::string &start)
{
	for (size_t i = 0; i < lines.size(); ++i)
	{
		if (lines[i].compare(0, start.size(), start) == 0)
			return true;
	}
	return false;
}

/// The whole line of the list that starts with the text, empty when there is none.
std::string lineStarting(const std::vector<std::string> &lines, const std::string &start)
{
	for (size_t i = 0; i < lines.size(); ++i)
	{
		if (lines[i].compare(0, start.size(), start) == 0)
			return lines[i];
	}
	return std::string();
}

/// The material is imported back from its build to the same build; the lines of what the build
/// does not determine name the parameters given in present (by the start of the line) and none of
/// those in absent.
void expectImportRebuildsTheSameMaterial(const CMaterialParams &p, const std::vector<std::string> &present, const std::vector<std::string> &absent)
{
	CMaterial m;
	SMaterialInfo info;
	ASSERT_TRUE(buildMaterial(p, CBaseNameResolver(), CBuildOptions(), m, info));
	CMaterialParams q;
	std::vector<std::string> undetermined;
	importFromBuiltMaterial(m, p.Name, q, undetermined);
	std::string all;
	for (size_t i = 0; i < undetermined.size(); ++i)
		all += "\n  " + undetermined[i];
	for (size_t i = 0; i < present.size(); ++i)
		EXPECT_TRUE(hasLine(undetermined, present[i])) << "no line for " << present[i] << " in:" << all;
	for (size_t i = 0; i < absent.size(); ++i)
		EXPECT_FALSE(hasLine(undetermined, absent[i])) << "a line for " << absent[i] << " in:" << all;
	EXPECT_EQ(q.Name, p.Name);
	CMaterial n;
	SMaterialInfo ninfo;
	CBuildReport report;
	ASSERT_TRUE(buildMaterial(q, CBaseNameResolver(), CBuildOptions(), n, ninfo, &report)) << (report.Errors.empty() ? "" : report.Errors[0]);
	EXPECT_EQ(serialBytes(n), serialBytes(m));
	EXPECT_EQ(n.getStainedGlassWindow(), m.getStainedGlassWindow());
}

} // namespace

TEST(NelMaterialJson, ImportFromBuiltNormal)
{
	CMaterialParams p = importableNormal();
	expectImportRebuildsTheSameMaterial(p,
	    { "Shaders Type:", "Force No ZWrite:", "Alpha Vertex, Alpha Vertex Channel:", "Self Illum:", "Specular, Level:",
	        "User Color:", "Texture 1 placement", "Texture 3 placement", "Blend Source of the NeL Slots:", "Texture Shader:",
	        "Lightmap Texture Channel:", "Setup Stage:" },
	    { "Force ZWrite:", "Unlighted:", "Color Vertex:", "Blend Source, Blend Destination:", "NeL Slot 1 to 4", "Texture 4 placement" });

	CMaterial m;
	SMaterialInfo info;
	ASSERT_TRUE(buildMaterial(p, CBaseNameResolver(), CBuildOptions(), m, info));
	CMaterialParams q;
	std::vector<std::string> undetermined;
	importFromBuiltMaterial(m, "Imported", q, undetermined);
	EXPECT_EQ(q.iShaderType, ShaderNormal);
	EXPECT_TRUE(q.bNormalShader);
	EXPECT_EQ(q.cDiffuse, p.cDiffuse);
	EXPECT_EQ(q.pOpacity, p.pOpacity);
	EXPECT_EQ(q.iBlendSrcFunc, 3);
	EXPECT_EQ(q.iBlendDestFunc, 2);
	EXPECT_TRUE(q.bForceZWrite);
	EXPECT_EQ(q.Slots[0].File, "wood.tga");
	EXPECT_EQ(q.Slots[1].Kind, TexMapMultiBitmap);
	EXPECT_EQ(q.Slots[1].MultiFiles[1], "b.tga");
	EXPECT_FALSE(q.Slots[1].WrapV);
	EXPECT_TRUE(q.Slots[2].TexGen);
	EXPECT_FALSE(q.Slots[3].Enabled);
	EXPECT_EQ(q.Stages[1].iRgbOperation, 5);
	EXPECT_EQ(q.Stages[1].iRgbBlendSource, 4);
	EXPECT_EQ(q.Stages[1].iConstantAlpha, 127);
	EXPECT_EQ(q.Stages[2].iRgbOperation, 6);
	EXPECT_EQ(q.Stages[3].iTextureShader, 5);
	EXPECT_EQ(q.Stages[2].iTextureShader, 2) << "Disable next to a texture shader builds as TextureOff";
	EXPECT_EQ(q.Stages[3].iRgbArg0, 1) << "the fifth Texture item wraps to Texture";
	EXPECT_EQ(q.pGlossiness, 0.5f);
	EXPECT_TRUE(q.bUseSelfIllumColor);
	EXPECT_EQ(q.cSelfIllumColor, CColorF(0.f, 1.f, 0.f));
}

TEST(NelMaterialJson, ImportFromBuiltOtherShaders)
{
	CMaterialParams u = newMaterialParams("u");
	applyShaderType(u, ShaderUserColor);
	u.cUserColor = CColorF(1.f, 0.f, 0.f);
	u.Slots[0].Kind = TexMapBitmap;
	u.Slots[0].File = "skin.tga";
	expectImportRebuildsTheSameMaterial(u, { "NeL Slot 1 to 4", "Force ZWrite:", "Texture 1 placement" },
	    { "User Color:", "Shaders Type:", "Force No ZWrite:", "Blend Source of the NeL Slots:" });

	CMaterialParams s = newMaterialParams("s");
	applyShaderType(s, ShaderSpecular);
	s.Slots[0].Kind = TexMapBitmap;
	s.Slots[0].File = "d.tga";
	s.Slots[1].Enabled = true;
	s.Slots[1].Kind = TexMapBitmap;
	s.Slots[1].File = "spec.tga";
	expectImportRebuildsTheSameMaterial(s, { "NeL Slot 1 to 4", "User Color:", "Texture 1 placement", "Texture 2 placement" },
	    { "Shaders Type:", "Texture 3 placement" });

	CMaterialParams l = newMaterialParams("l");
	applyShaderType(l, ShaderLightMap);
	l.Slots[0].Kind = TexMapBitmap;
	l.Slots[0].File = "lm.tga";
	// the light map shader builds unlit: the colour vertex flag is not kept either
	expectImportRebuildsTheSameMaterial(l, { "Unlighted:", "Color Vertex:", "Blend Source, Blend Destination:", "NeL Slot 1 to 4" },
	    { "Shaders Type:", "Force No ZWrite:" });

	CMaterialParams b = newMaterialParams("b");
	applyShaderType(b, ShaderPerPixelLightingNoSpec);
	b.bUnlighted = true;
	b.Slots[0].Kind = TexMapBitmap;
	b.Slots[0].File = "n.tga";
	expectImportRebuildsTheSameMaterial(b, { "Color Vertex:", "NeL Slot 1 to 4" }, { "Unlighted:", "Blend Source, Blend Destination:" });
}

TEST(NelMaterialJson, ImportTextureMatrix)
{
	CMaterialParams p = newMaterialParams("t");
	p.Slots[0].Kind = TexMapBitmap;
	p.Slots[0].File = "w.tga";
	p.bExportTextureMatrix = true;
	p.Slots[0].UOffset = 0.25f;
	p.Slots[0].VOffset = -0.5f;
	p.Slots[0].UTiling = 2.f;
	p.Slots[0].VTiling = 3.f;
	p.Slots[0].WAngle = 0.5f;
	CMaterial m;
	SMaterialInfo info;
	ASSERT_TRUE(buildMaterial(p, CBaseNameResolver(), CBuildOptions(), m, info));
	CMaterialParams q;
	std::vector<std::string> undetermined;
	importFromBuiltMaterial(m, "t", q, undetermined);
	EXPECT_TRUE(q.bExportTextureMatrix);
	EXPECT_NEAR(q.Slots[0].UTiling, 2.f, 1e-5f);
	EXPECT_NEAR(q.Slots[0].VTiling, 3.f, 1e-5f);
	EXPECT_NEAR(q.Slots[0].WAngle, 0.5f, 1e-5f);
	EXPECT_NEAR(q.Slots[0].UOffset, 0.25f, 1e-5f);
	EXPECT_NEAR(q.Slots[0].VOffset, -0.5f, 1e-5f);
	// Rebuilt, the matrix is the same within float precision
	CMaterial n;
	SMaterialInfo ninfo;
	ASSERT_TRUE(buildMaterial(q, CBaseNameResolver(), CBuildOptions(), n, ninfo));
	const float *a = m.getUserTexMat(0).get();
	const float *b = n.getUserTexMat(0).get();
	for (uint k = 0; k < 16; ++k)
		EXPECT_NEAR(a[k], b[k], 1e-5f) << k;
	EXPECT_FALSE(hasLine(undetermined, "Texture 1 placement: the stored texture matrix has no inverse"));
}

// A texture matrix that cannot be inverted (a tiling of 0, or U and V along one line) gives no offset: the import says
// so, where it used to show an offset of 0 without a word, and names a tiling only where one is 0
TEST(NelMaterialJson, ImportOfATextureMatrixThatFlattensTheMapIsSaid)
{
	CMaterialParams p = newMaterialParams("t");
	p.Slots[0].Kind = TexMapBitmap;
	p.Slots[0].File = "w.tga";
	p.bExportTextureMatrix = true;
	p.Slots[0].UOffset = 0.25f;
	p.Slots[0].VOffset = -0.5f;
	p.Slots[0].UTiling = 0.f;
	p.Slots[0].VTiling = 3.f;
	CMaterial m;
	SMaterialInfo info;
	ASSERT_TRUE(buildMaterial(p, CBaseNameResolver(), CBuildOptions(), m, info));
	CMaterialParams q;
	std::vector<std::string> undetermined;
	importFromBuiltMaterial(m, "t", q, undetermined);
	EXPECT_EQ(lineStarting(undetermined, "Texture 1 placement: the stored texture matrix"),
	    "Texture 1 placement: the stored texture matrix has no inverse (its U tiling is 0): its offset and W angle cannot be read from it and are shown as 0, so "
	    "the material built from these values has another texture matrix");
	EXPECT_EQ(q.Slots[0].UOffset, 0.f);
	EXPECT_EQ(q.Slots[0].VOffset, 0.f);
	EXPECT_EQ(q.Slots[0].UTiling, 0.f);
	EXPECT_NEAR(q.Slots[0].VTiling, 3.f, 1e-5f);

	// U and V along one line with both lengths kept: the angle is read, the offset is not
	NLMISC::CMatrix line;
	line.setRot(NLMISC::CVector(1.f, 1.f, 0.f), NLMISC::CVector(2.f, 2.f, 0.f), NLMISC::CVector::K);
	m.setUserTexMat(0, line);
	CMaterialParams r;
	std::vector<std::string> said;
	importFromBuiltMaterial(m, "t", r, said);
	EXPECT_EQ(lineStarting(said, "Texture 1 placement: the stored texture matrix"),
	    "Texture 1 placement: the stored texture matrix has no inverse: its offset cannot be read from it and is shown as 0, so the material built from these "
	    "values has another texture matrix");
}

// ---------------------------------------------------------------------------------------------
// Numbers

namespace {

/// A numeric locale whose decimal separator is a comma, for the life of the object (the names of
/// the Windows runtime first, then those of the C libraries of other systems).
class CCommaDecimalLocale
{
public:
	CCommaDecimalLocale()
	{
		const char *previous = setlocale(LC_NUMERIC, nullptr);
		m_Previous = previous ? previous : "C";
		static const char *s_Names[] = { "de-DE", "fr-FR", "nl-BE", "German_Germany.1252", "French_France.1252", "de_DE.UTF-8", "de_DE.utf8",
			"fr_FR.UTF-8", "fr_FR.utf8", "nl_NL.UTF-8", "de_DE", "fr_FR" };
		for (const char *name : s_Names)
		{
			m_Tried += std::string(m_Tried.empty() ? "" : ", ") + name;
			if (!setlocale(LC_NUMERIC, name))
				continue;
			char buf[16];
			snprintf(buf, sizeof(buf), "%.1f", 0.5);
			if (std::string(buf) == "0,5")
			{
				m_Name = name;
				return;
			}
		}
		setlocale(LC_NUMERIC, m_Previous.c_str());
	}
	~CCommaDecimalLocale() { setlocale(LC_NUMERIC, m_Previous.c_str()); }

	bool active() const { return !m_Name.empty(); }
	const std::string &name() const { return m_Name; }
	const std::string &tried() const { return m_Tried; }

private:
	std::string m_Previous;
	std::string m_Name;
	std::string m_Tried;
};

/// The bits of a double, to compare two of them exactly (-0.0 and 0.0 differ).
uint64 bitsOf(double d)
{
	uint64 bits;
	memcpy(&bits, &d, sizeof(bits));
	return bits;
}

/// Floats over the whole range of exponents, the small integers and the values the editor writes.
std::vector<float> sampleFloats()
{
	std::vector<float> values = { 0.f, -0.f, 0.5f, 0.1f, 0.100000001f, 1.f, 3.f, -1.25e-7f, 1e-38f, 1e-45f, 3.4e38f, 123456789.f, 0.01f, 63.f / 255.f };
	std::mt19937 rng(20261129);
	std::uniform_int_distribution<uint32> bits;
	while (values.size() < 4000)
	{
		const uint32 b = bits(rng);
		float f;
		memcpy(&f, &b, sizeof(f));
		if (f == f && f - f == 0.f)
			values.push_back(f);
	}
	return values;
}

} // namespace

TEST(NelMaterialJson, NumbersReadAsTheCRuntimeReadsThemInTheCLocale)
{
	// The parser hands strtod the number without its radix: the same decimal value gives the same
	// double, for every float as written and for doubles of 17 digits
	std::mt19937_64 rng(20261129);
	for (int i = 0; i < 20000; ++i)
	{
		const uint64 b = rng();
		double d;
		memcpy(&d, &b, sizeof(d));
		if (d != d || d - d != 0.0)
			continue;
		const int digits = i % 2 ? 17 : 9;
		char text[64];
		snprintf(text, sizeof(text), "%.*g", digits, d);
		CJsonValue v;
		std::string err;
		ASSERT_TRUE(v.parse(text, &err)) << text << ": " << err;
		ASSERT_EQ(bitsOf(v.asDouble()), bitsOf(strtod(text, nullptr))) << text;
	}
	for (float f : sampleFloats())
	{
		const std::string text = NLGLTF::formatJsonFloat(f);
		CJsonValue v;
		ASSERT_TRUE(v.parse(text)) << text;
		ASSERT_TRUE(v.type() == CJsonValue::Double) << text << ": a float is written so that it reads back as a number with a fraction";
		ASSERT_EQ(bitsOf(v.asDouble()), bitsOf(strtod(text.c_str(), nullptr))) << text;
		ASSERT_EQ(v.asFloat(), f) << text;
	}
	// integers stay integers while they fit in 64 bits
	CJsonValue v;
	ASSERT_TRUE(v.parse("9223372036854775807"));
	EXPECT_TRUE(v.isInt());
	EXPECT_EQ(v.asInt(), SINT64_CONSTANT(9223372036854775807));
	ASSERT_TRUE(v.parse("-9223372036854775808"));
	EXPECT_TRUE(v.isInt());
	EXPECT_EQ(v.asInt(), SINT64_CONSTANT(-9223372036854775807) - 1);
	ASSERT_TRUE(v.parse("9223372036854775808"));
	EXPECT_EQ(v.type(), CJsonValue::Double);
	EXPECT_EQ(v.asDouble(), 9223372036854775808.0);
	ASSERT_TRUE(v.parse("-0"));
	EXPECT_TRUE(v.isInt());
	EXPECT_EQ(v.asInt(), 0);
	ASSERT_TRUE(v.parse("-0.0"));
	EXPECT_EQ(bitsOf(v.asDouble()), bitsOf(-0.0));
	ASSERT_TRUE(v.parse("1E+2"));
	EXPECT_EQ(v.asDouble(), 100.0);
}

TEST(NelMaterialJson, MalformedNumbersAreRefused)
{
	const char *cases[] = { "01", "-01", "1.", ".5", "+1", "1e", "1e+", "--1", "-", "1.2.3", "0x10", "1,5", "[1.e3]", "{\"a\":-.5}" };
	for (const char *c : cases)
	{
		SCOPED_TRACE(c);
		CJsonValue v;
		std::string err;
		EXPECT_FALSE(v.parse(c, &err));
		EXPECT_FALSE(err.empty());
	}
	CJsonValue v;
	std::string err;
	ASSERT_FALSE(v.parse("[1, 2.5e, 3]", &err));
	EXPECT_EQ(err, "bad number '2.5e' at line 1, column 5 (byte 4)");
}

TEST(NelMaterialJson, NumbersDoNotFollowTheNumericLocale)
{
	// what the C locale writes and reads, then the same under a locale with a decimal comma
	const std::vector<float> values = sampleFloats();
	std::vector<std::string> written;
	for (float f : values)
		written.push_back(NLGLTF::formatJsonFloat(f));
	std::mt19937 rng(20261129);
	std::vector<CMaterialParams> materials;
	std::vector<std::string> texts;
	for (int i = 0; i < 40; ++i)
	{
		materials.push_back(randomParams(rng));
		CJsonValue obj;
		scriptParamsToJson(materials.back(), obj);
		std::string text;
		obj.write(text);
		texts.push_back(text);
	}

	CCommaDecimalLocale locale;
	if (!locale.active())
		GTEST_SKIP() << "no numeric locale with a decimal comma on this machine (tried " << locale.tried() << ")";
	SCOPED_TRACE(locale.name());
	char probe[16];
	snprintf(probe, sizeof(probe), "%.1f", 0.5);
	ASSERT_EQ(std::string(probe), "0,5") << "the C runtime writes the comma of the locale";

	for (size_t i = 0; i < values.size(); ++i)
	{
		ASSERT_EQ(NLGLTF::formatJsonFloat(values[i]), written[i]);
		CJsonValue v;
		std::string err;
		ASSERT_TRUE(v.parse(written[i], &err)) << written[i] << ": " << err;
		ASSERT_EQ(v.asFloat(), values[i]) << written[i];
	}
	EXPECT_EQ(NLGLTF::formatJsonFloat(0.5f), "0.5");
	EXPECT_EQ(NLGLTF::formatJsonFloat(3.f), "3.0");
	EXPECT_EQ(NLGLTF::formatJsonDouble(0.25), "0.25");
	CJsonValue v;
	ASSERT_TRUE(v.parse("[0.100000001, -12.5e3, 1e-3]"));
	EXPECT_EQ(v.at(0)->asFloat(), 0.100000001f);
	EXPECT_EQ(v.at(1)->asDouble(), -12500.0);
	EXPECT_EQ(v.at(2)->asDouble(), 1e-3);

	// the codec: the same text, and the same parameters back
	for (size_t i = 0; i < materials.size(); ++i)
	{
		SCOPED_TRACE(i);
		CMaterialParams q;
		CScriptJsonReport report;
		std::string text;
		ASSERT_TRUE(roundTrip(materials[i], q, report, text)) << (report.Errors.empty() ? std::string() : report.Errors[0]);
		EXPECT_EQ(text, texts[i]);
		ASSERT_TRUE(q == materials[i]);
	}
}

// ---------------------------------------------------------------------------------------------
// What the reader reports

TEST(NelMaterialJson, AKeyGivenTwiceIsAnError)
{
	const char *cases[] = {
		"{\"version\":15,\"bTwoSided\":true,\"bTwoSided\":false}",
		"{\"version\":15,\"version\":14}",
		"{\"version\":15,\"tTexture_1\":{\"kind\":\"bitmap\",\"file\":\"a.tga\",\"file\":\"b.tga\"}}",
		"{\"version\":15,\"tTexture_1\":{\"tracks\":{\"uOffset\":{\"keys\":[]},\"uOffset\":{\"keys\":[]}}}}",
		"{\"version\":15,\"tTexture_1\":{\"tracks\":{\"uOffset\":{\"keys\":[],\"keys\":[[0,1.0]]}}}}",
		"{\"version\":15,\"tTexture_1\":{\"tracks\":{}},\"tTexture_1\":null}",
	};
	// the JSON reader refuses them before the script reader sees them, with the key and its place
	const char *keys[] = { "bTwoSided", "version", "file", "uOffset", "keys", "tTexture_1" };
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
	{
		SCOPED_TRACE(cases[i]);
		CJsonValue obj;
		std::string err;
		EXPECT_FALSE(obj.parse(cases[i], &err));
		EXPECT_EQ(err.find(std::string("the key \"") + keys[i] + "\" stands twice in one object at line 1, column "), 0u) << err;
	}
}

TEST(NelMaterialJson, ValuesBeyondTheirTypeAreErrors)
{
	struct SCase
	{
		const char *Json;
		const char *Error;
	};
	const SCase cases[] = {
		{ "{\"version\":4294967310}", "version is 4294967310, not 14 or 15, the script versions this tool knows" },
		{ "{\"version\":-1}", "version is -1, not 14 or 15, the script versions this tool knows" },
		{ "{\"version\":15,\"iWaterPoolID\":4294967297}", "iWaterPoolID is 4294967297, not an integer of 32 bits" },
		{ "{\"version\":15,\"fZBias\":1e39}", "fZBias is 1e+39, beyond what a float holds" },
		{ "{\"version\":15,\"tTexture_1\":{\"tracks\":{\"uOffset\":{\"keys\":[[4294967301,1.0]]}}}}",
		    "tTexture_1.tracks.uOffset.keys[0]: a value is 4294967301, beyond 32 bits" },
		{ "{\"version\":15,\"tTexture_1\":{\"tracks\":{\"uOffset\":{\"keys\":[[0,1e40]]}}}}",
		    "tTexture_1.tracks.uOffset.keys[0]: a value is 1e+40, beyond what a float holds" },
		{ "{\"version\":15,\"tTexture_1\":{\"tracks\":{\"uOffset\":{\"range\":[0,4294967296],\"keys\":[]}}}}",
		    "tTexture_1.tracks.uOffset.range [begin, end] in ticks: a value is 4294967296, beyond 32 bits" },
	};
	for (const SCase &c : cases)
	{
		SCOPED_TRACE(c.Json);
		CJsonValue obj;
		ASSERT_TRUE(obj.parse(c.Json));
		CMaterialParams p;
		CScriptJsonReport report;
		EXPECT_FALSE(scriptParamsFromJson(obj, p, report));
		ASSERT_EQ(report.Errors.size(), 1u);
		EXPECT_EQ(report.Errors[0], c.Error);
	}
}

TEST(NelMaterialJson, ValuesOutsideTheCatalogueAreListedAndKept)
{
	CJsonValue obj;
	ASSERT_TRUE(obj.parse("{\"version\":15,\"iWaterPoolID\":9,\"pOpacity\":5,\"iBlendSrcFunc\":40,\"fZBias\":-0.25,"
	                      "\"tTexture_1\":{\"kind\":\"bitmap\",\"file\":\"a.tga\",\"mapChannel\":0}}"));
	CMaterialParams p;
	CScriptJsonReport report;
	ASSERT_TRUE(scriptParamsFromJson(obj, p, report)) << (report.Errors.empty() ? "" : report.Errors[0]);
	const CParamInfo &blend = paramInfo(P_iBlendSrcFunc);
	const std::vector<std::string> expected = { "iWaterPoolID is 9, outside 0 to 3", "pOpacity is 5.0, outside 0.0 to 1.0",
		"iBlendSrcFunc is 40, outside its list (1 to " + NLMISC::toString((uint)blend.Items.size()) + ")", "tTexture_1.mapChannel is 0, outside 1 to 99" };
	EXPECT_EQ(report.OutOfRange, expected);
	// read as written: a save gives them back
	EXPECT_EQ(p.iWaterPoolID, 9);
	EXPECT_EQ(p.pOpacity, 5.f);
	EXPECT_EQ(p.iBlendSrcFunc, 40);
	EXPECT_EQ(p.Slots[0].MapChannel, 0);
	EXPECT_EQ(p.fZBias, -0.25f);
}

TEST(NelMaterialJson, TheDefaultsAreInsideTheCatalogue)
{
	// what the editor writes for a new material and for the parameters a file leaves out reads back
	// without a line
	const CMaterialParams materials[] = { newMaterialParams("m"), CMaterialParams() };
	for (const CMaterialParams &p : materials)
	{
		CMaterialParams q;
		CScriptJsonReport report;
		std::string text;
		ASSERT_TRUE(roundTrip(p, q, report, text));
		EXPECT_TRUE(report.OutOfRange.empty()) << report.OutOfRange[0];
	}
}
