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
#include <random>
#include <string>
#include <vector>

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

void expectImportRebuildsTheSameMaterial(const CMaterialParams &p)
{
	CMaterial m;
	SMaterialInfo info;
	ASSERT_TRUE(buildMaterial(p, CBaseNameResolver(), CBuildOptions(), m, info));
	CMaterialParams q;
	std::vector<std::string> undetermined;
	importFromBuiltMaterial(m, p.Name, q, undetermined);
	EXPECT_FALSE(undetermined.empty());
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
	expectImportRebuildsTheSameMaterial(p);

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
	expectImportRebuildsTheSameMaterial(u);

	CMaterialParams s = newMaterialParams("s");
	applyShaderType(s, ShaderSpecular);
	s.Slots[0].Kind = TexMapBitmap;
	s.Slots[0].File = "d.tga";
	s.Slots[1].Enabled = true;
	s.Slots[1].Kind = TexMapBitmap;
	s.Slots[1].File = "spec.tga";
	expectImportRebuildsTheSameMaterial(s);

	CMaterialParams l = newMaterialParams("l");
	applyShaderType(l, ShaderLightMap);
	l.Slots[0].Kind = TexMapBitmap;
	l.Slots[0].File = "lm.tga";
	expectImportRebuildsTheSameMaterial(l);

	CMaterialParams b = newMaterialParams("b");
	applyShaderType(b, ShaderPerPixelLightingNoSpec);
	b.bUnlighted = true;
	b.Slots[0].Kind = TexMapBitmap;
	b.Slots[0].File = "n.tga";
	expectImportRebuildsTheSameMaterial(b);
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
}
