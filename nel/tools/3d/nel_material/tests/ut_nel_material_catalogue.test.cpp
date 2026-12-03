/**
 * \file ut_nel_material_catalogue.test.cpp
 * \brief The parameter catalogue against the NeL Material script text: every parameter the script
 * declares appears once with its block, type and default, the positional ids of v14 and v15, the
 * drop-down items, labels and ranges of the controls; generic access by catalogue id.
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

#include <cstdlib>
#include <fstream>
#include <map>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

#include <nel/misc/app_context.h>

#include "../material_catalogue.h"
#include "../material_params.h"

using namespace NLMTL;

// One NeL context for the whole test executable (nlassert, nlwarning).
static NLMISC::CApplicationContext s_Context;

namespace {

struct CScriptParam
{
	std::string Name;
	std::string Block;
	std::string Type;
	bool HasDefault = false;
	std::string Default;
};

std::vector<std::string> readLines(const std::string &path)
{
	std::ifstream f(path.c_str());
	std::vector<std::string> lines;
	std::string line;
	while (std::getline(f, line))
	{
		if (!line.empty() && line.back() == '\r') line.pop_back();
		lines.push_back(line);
	}
	return lines;
}

// The parameter block declarations of a NeL Material script, in declaration order.
std::vector<CScriptParam> parseParams(const std::vector<std::string> &lines)
{
	std::vector<CScriptParam> res;
	static const std::regex blockRe("^\\s*parameters\\s+(\\w+)");
	static const std::regex paramRe("^\\s*(\\w+)\\s+type:#(\\w+)(.*)$");
	std::string block;
	int depth = 0;
	bool inBlock = false;
	for (const std::string &line : lines)
	{
		std::smatch m;
		if (!inBlock)
		{
			if (std::regex_search(line, m, blockRe))
			{
				block = m[1];
				inBlock = true;
				depth = 0;
			}
			continue;
		}
		std::string trimmed = std::regex_replace(line, std::regex("^\\s+|\\s+$"), "");
		if (trimmed.compare(0, 2, "--") == 0) continue;
		if (trimmed == "(")
		{
			++depth;
			continue;
		}
		if (trimmed == ")")
		{
			if (--depth <= 0) inBlock = false;
			continue;
		}
		if (std::regex_search(line, m, paramRe))
		{
			CScriptParam p;
			p.Name = m[1];
			p.Block = block;
			p.Type = m[2];
			std::string rest = m[3];
			size_t d = rest.find("default:");
			if (d != std::string::npos)
			{
				p.HasDefault = true;
				size_t s = d + 8;
				while (s < rest.size() && rest[s] == ' ') ++s;
				size_t e = s;
				if (s < rest.size() && rest[s] == '[')
					e = rest.find(']', s) + 1;
				else
					while (e < rest.size() && rest[e] != ' ' && rest[e] != '\t') ++e;
				p.Default = rest.substr(s, e - s);
			}
			res.push_back(p);
		}
	}
	return res;
}

std::string lower(std::string s)
{
	for (char &c : s) c = (char)tolower((unsigned char)c);
	return s;
}

CParamValue parseDefault(const CScriptParam &p)
{
	std::string t = lower(p.Type);
	if (t == "boolean") return CParamValue::fromBool(p.Default == "true");
	if (t == "integer") return CParamValue::fromInt(atoi(p.Default.c_str()));
	if (t == "float" || t == "percent") return CParamValue::fromFloat((float)strtod(p.Default.c_str(), nullptr));
	if (t == "color")
	{
		int r = 0, g = 0, b = 0;
		sscanf(p.Default.c_str(), "[%d,%d,%d]", &r, &g, &b);
		return CParamValue::fromColor(CColorF((float)r / 255.f, (float)g / 255.f, (float)b / 255.f));
	}
	return CParamValue();
}

// Line range of a rollout of the script: from "rollout <name>" to the next rollout, or to the next
// function or handler of the plugin itself (one tab deep; a rollout's own are two tabs deep).
void rolloutRange(const std::vector<std::string> &lines, const std::string &name, size_t &begin, size_t &end)
{
	begin = end = lines.size();
	std::regex start("^\\s*rollout\\s+" + name + "\\b");
	std::regex next("^(\\s*rollout\\s|\\t(fn|on)\\s)");
	for (size_t i = 0; i < lines.size(); ++i)
	{
		if (begin == lines.size())
		{
			if (std::regex_search(lines[i], start)) begin = i;
		}
		else if (std::regex_search(lines[i], next))
		{
			end = i;
			return;
		}
	}
}

// The declaration line of a control in a rollout: kind, caption and the rest of the line.
bool findControl(const std::vector<std::string> &lines, const std::string &rollout, const std::string &control,
    std::string &kind, std::string &caption, std::string &rest)
{
	size_t b, e;
	rolloutRange(lines, rollout, b, e);
	std::regex re("^\\s*(\\w+)\\s+" + control + "\\s+\"([^\"]*)\"(.*)$");
	for (size_t i = b; i < e; ++i)
	{
		std::smatch m;
		if (std::regex_search(lines[i], m, re))
		{
			kind = m[1];
			caption = m[2];
			rest = m[3];
			// An item list may continue on the next lines (dlShaderType)
			if (rest.find("items:#(") != std::string::npos)
				for (size_t k = i + 1; k < e && k < i + 8; ++k)
					rest += " " + lines[k];
			return true;
		}
	}
	return false;
}

// The strings of an items:#( ... ) list; parentheses inside the strings do not end it.
std::vector<std::string> parseItems(const std::string &rest)
{
	std::vector<std::string> items;
	size_t s = rest.find("items:#(");
	if (s == std::string::npos) return items;
	bool inString = false;
	std::string cur;
	for (size_t k = s + 8; k < rest.size(); ++k)
	{
		char c = rest[k];
		if (inString)
		{
			if (c == '"')
			{
				items.push_back(cur);
				cur.clear();
				inString = false;
			}
			else
				cur += c;
		}
		else if (c == '"')
			inString = true;
		else if (c == ')')
			break;
	}
	return items;
}

const char *rolloutVariable(TRollout r)
{
	switch (r)
	{
	case RolloutBasic: return "nelBasicParameters";
	case RolloutMaterial: return "NelParams";
	case RolloutTextures: return "NelTexture";
	case RolloutSlot1: return "NelMultitextureSlot1";
	case RolloutSlot2: return "NelMultitextureSlot2";
	case RolloutSlot3: return "NelMultitextureSlot3";
	case RolloutSlot4: return "NelMultitextureSlot4";
	default: break;
	}
	return "";
}

std::string scriptPath(const char *file)
{
	return std::string(NEL_MATERIAL_SCRIPT_DIR) + file;
}

} // namespace

TEST(NelMaterialCatalogue, EveryScriptParameterOnceWithTypeAndDefault)
{
	std::vector<std::string> lines = readLines(scriptPath("nel_material.ms"));
	ASSERT_FALSE(lines.empty()) << "cannot read " << scriptPath("nel_material.ms");
	std::vector<CScriptParam> declared = parseParams(lines);
	ASSERT_EQ(declared.size(), (size_t)ParamCount) << "the script declares a different number of parameters than the catalogue lists";

	std::map<std::string, int> seen;
	std::map<std::string, uint> perBlock;
	for (const CScriptParam &p : declared)
	{
		SCOPED_TRACE(p.Name);
		TParamId id;
		ASSERT_TRUE(findParam(p.Name, id)) << "not in the catalogue";
		EXPECT_EQ(++seen[p.Name], 1) << "declared twice";
		const CParamInfo &r = paramInfo(id);
		EXPECT_EQ(r.Name, p.Name);
		EXPECT_EQ(blockName(r.Block), p.Block);
		EXPECT_EQ(paramTypeName(r.Type), lower(p.Type));
		if (p.HasDefault)
		{
			EXPECT_EQ((r.Flags & FlagNoDeclaredDefault), 0u) << "the script declares a default";
			EXPECT_EQ(r.Default, parseDefault(p)) << "catalogue default " << r.Default.toString() << ", script " << p.Default;
		}
		else
		{
			EXPECT_NE((r.Flags & FlagNoDeclaredDefault), 0u) << "the script declares no default";
		}
		// Declaration order within the block is the v15 positional id
		EXPECT_EQ(scriptParamId(id, 15), (sint)perBlock[p.Block]++);
		EXPECT_LE(r.Since, 15u);
	}
	for (uint b = 0; b < NumBlocks; ++b)
		EXPECT_EQ(scriptBlockParamCount((TBlock)b, 15), perBlock[blockName((TBlock)b)]);
	EXPECT_EQ(paramCatalogue().size(), (size_t)ParamCount);
	// The script's version line
	bool versionLine = false;
	for (const std::string &l : lines)
		versionLine = versionLine || l.find("version:15.0") != std::string::npos;
	EXPECT_TRUE(versionLine) << "the current script is no longer version 15: the catalogue needs the new version's table";
}

TEST(NelMaterialCatalogue, Version14IdsFollowTheV14Script)
{
	std::vector<std::string> lines = readLines(scriptPath("nel_material.ms.v14"));
	ASSERT_FALSE(lines.empty()) << "cannot read " << scriptPath("nel_material.ms.v14");
	std::vector<CScriptParam> declared = parseParams(lines);
	std::map<std::string, uint> perBlock;
	std::map<std::string, bool> inV14;
	for (const CScriptParam &p : declared)
	{
		SCOPED_TRACE(p.Name);
		TParamId id;
		ASSERT_TRUE(findParam(p.Name, id)) << "a v14 parameter is not in the catalogue";
		EXPECT_EQ(blockName(paramInfo(id).Block), p.Block);
		EXPECT_EQ(scriptParamId(id, 14), (sint)perBlock[p.Block]++);
		inV14[p.Name] = true;
	}
	// The parameters v15 added have no v14 id; everything else has one
	for (const CParamInfo &r : paramCatalogue())
	{
		SCOPED_TRACE(r.Name);
		if (inV14[r.Name])
			EXPECT_LE(r.Since, 14u);
		else
		{
			EXPECT_EQ(r.Since, 15u);
			EXPECT_EQ(scriptParamId(r.Id, 14), -1);
		}
	}
	for (uint b = 0; b < NumBlocks; ++b)
		EXPECT_EQ(scriptBlockParamCount((TBlock)b, 14), perBlock[blockName((TBlock)b)]);

	// The ids the headless exporter used for v14 (analysis 01 section 11.2)
	EXPECT_EQ(scriptParamId(P_bColorVertex, 14), 0x15);
	EXPECT_EQ(scriptParamId(P_bAlphaBlend, 14), 0x18);
	EXPECT_EQ(scriptParamId(P_iShaderType, 14), 0x1e);
	EXPECT_EQ(scriptParamId(P_cUserColor, 14), 0x23);
	EXPECT_EQ(scriptParamId(P_bExportTextureMatrix, 14), 0x24);
	EXPECT_EQ(scriptParamId(P_bEnableWaterSplash, 14), 0x14);
	EXPECT_EQ(scriptParamId(P_bWaterUseSceneEnvMapAbove, 14), 0x07);
	EXPECT_EQ(scriptParamId(P_bWaterUseSceneEnvMapUnder, 14), 0x08);
	// v15 inserted five parameters after bEnableWaterSplash
	EXPECT_EQ(scriptParamId(P_bWaterRealtimeReflection, 15), 21);
	EXPECT_EQ(scriptParamId(P_fWaterFresnelPower, 15), 25);
	EXPECT_EQ(scriptParamId(P_bColorVertex, 15), 26);
	EXPECT_EQ(scriptParamId(P_iShaderType, 15), 35);
	EXPECT_EQ(scriptParamId(P_bExportTextureMatrix, 15), 41);
	// No table for other versions
	EXPECT_EQ(scriptParamId(P_bTwoSided, 13), -1);
	EXPECT_EQ(scriptParamId(P_bTwoSided, 16), -1);
	EXPECT_FALSE(hasParamTable(0));
	EXPECT_TRUE(hasParamTable(14));
	EXPECT_TRUE(hasParamTable(15));
}

TEST(NelMaterialCatalogue, MultiBitmapFilesMatchTheScript)
{
	std::vector<std::string> lines = readLines(scriptPath("nel_multi_set.ms"));
	ASSERT_FALSE(lines.empty());
	std::vector<CScriptParam> declared = parseParams(lines);
	ASSERT_EQ(declared.size(), (size_t)NumMultiBitmapFiles);
	for (uint k = 0; k < NumMultiBitmapFiles; ++k)
	{
		char name[32];
		snprintf(name, sizeof(name), "bitmap%uFileName", k + 1);
		EXPECT_EQ(declared[k].Name, name);
		EXPECT_EQ(lower(declared[k].Type), "string");
	}
}

TEST(NelMaterialCatalogue, ControlsMatchTheScript)
{
	std::vector<std::string> lines = readLines(scriptPath("nel_material.ms"));
	ASSERT_FALSE(lines.empty());
	for (const CParamInfo &r : paramCatalogue())
	{
		if (r.Control.empty()) continue;
		SCOPED_TRACE(r.Name + " / " + r.Control);
		std::string kind, caption, rest;
		ASSERT_TRUE(findControl(lines, rolloutVariable(r.Rollout), r.Control, kind, caption, rest)) << "control not found in rollout " << rolloutVariable(r.Rollout);
		// Caption (the enable check boxes pad theirs with dots)
		std::string trimmed = std::regex_replace(caption, std::regex("\\.+$"), "");
		if (!trimmed.empty())
			EXPECT_EQ(r.Label, trimmed);
		if (lower(kind) == "dropdownlist")
		{
			std::vector<std::string> items = parseItems(rest);
			ASSERT_TRUE(r.isDropDown());
			if (r.Id == P_iBlendSrcFunc || r.Id == P_iBlendDestFunc)
			{
				// Items 7 to 10 are relabelled after what the exporter writes (constant colour
				// factors); the script names destination factors there.
				ASSERT_EQ(items.size(), r.Items.size());
				for (uint i = 0; i < 6; ++i)
					EXPECT_EQ(r.Items[i], items[i]);
				EXPECT_EQ(items[6], "Destination Alpha");
				EXPECT_EQ(r.Items[6], "Constant Color");
				EXPECT_EQ(items[9], "Inverse Destination RGB");
				EXPECT_EQ(r.Items[9], "Inverse Constant Alpha");
			}
			else
			{
				EXPECT_EQ(r.Items, items);
			}
		}
		if (lower(kind) == "spinner")
		{
			std::smatch m;
			std::regex rangeRe("range:\\[\\s*([-0-9.]+)\\s*,\\s*([-0-9.]+)\\s*,\\s*([-0-9.]+)\\s*\\]");
			ASSERT_TRUE(std::regex_search(rest, m, rangeRe));
			float scale = r.Type == ParamPercent ? 0.01f : 1.f;
			ASSERT_TRUE(r.HasRange);
			EXPECT_FLOAT_EQ(r.RangeMin, (float)strtod(m[1].str().c_str(), nullptr) * scale);
			EXPECT_FLOAT_EQ(r.RangeMax, (float)strtod(m[2].str().c_str(), nullptr) * scale);
		}
	}
}

TEST(NelMaterialCatalogue, NamesAndGenericAccess)
{
	for (const CParamInfo &r : paramCatalogue())
	{
		SCOPED_TRACE(r.Name);
		TParamId id;
		ASSERT_TRUE(findParam(r.Name, id));
		EXPECT_EQ(id, r.Id);
		CMaterialParams p;
		if (r.Type == ParamTexMap)
		{
			EXPECT_EQ(getParam(p, r.Id).type(), CParamValue::TypeNone);
			EXPECT_FALSE(setParam(p, r.Id, CParamValue::fromInt(1)));
			continue;
		}
		EXPECT_EQ(getParam(p, r.Id), r.Default);
		CParamValue v;
		switch (r.Type)
		{
		case ParamBool: v = CParamValue::fromBool(!r.Default.asBool()); break;
		case ParamInt: v = CParamValue::fromInt(r.Default.asInt() + 7); break;
		case ParamFloat:
		case ParamPercent: v = CParamValue::fromFloat(r.Default.asFloat() + 0.25f); break;
		case ParamColor: v = CParamValue::fromColor(CColorF(0.25f, 0.5f, 0.75f)); break;
		default: break;
		}
		ASSERT_TRUE(setParam(p, r.Id, v));
		EXPECT_EQ(getParam(p, r.Id), v);
		EXPECT_FALSE(p == CMaterialParams());
		// Only that parameter changed
		for (const CParamInfo &o : paramCatalogue())
			if (o.Id != r.Id && o.Type != ParamTexMap)
				EXPECT_EQ(getParam(p, o.Id), o.Default) << o.Name;
		// A value of another type is refused and changes nothing
		std::string err;
		EXPECT_FALSE(setParam(p, r.Id, CParamValue::fromString("x"), &err));
		EXPECT_FALSE(err.empty());
		EXPECT_EQ(getParam(p, r.Id), v);
	}
}

TEST(NelMaterialCatalogue, TexMapFields)
{
	CTextureSlot slot;
	for (const CTexFieldInfo &f : texFieldCatalogue())
	{
		SCOPED_TRACE(f.Name);
		TTexField id;
		ASSERT_TRUE(findTexField(f.Name, id));
		EXPECT_EQ(id, f.Id);
		EXPECT_EQ(getTexField(slot, f.Id), f.Default);
	}
	EXPECT_EQ(slot.Kind, TexMapNone);
	EXPECT_EQ(slot.UTiling, 1.f);
	EXPECT_EQ(slot.MapChannel, 1);
	EXPECT_TRUE(slot.WrapU);
	EXPECT_EQ(slot.CropW, 1.f);

	CMaterialParams p;
	CParamKey key(textureParam(2), (TTexField)(TexFieldMultiFile1 + 3));
	ASSERT_TRUE(setValue(p, key, CParamValue::fromString("a.tga")));
	EXPECT_EQ(p.Slots[2].MultiFiles[3], "a.tga");
	EXPECT_EQ(getValue(p, key).asString(), "a.tga");
	ASSERT_TRUE(setValue(p, CParamKey(textureParam(5), TexFieldCubeFile1), CParamValue::fromString("px.tga")));
	EXPECT_EQ(p.Slots[5].CubeFiles[0], "px.tga");
	ASSERT_TRUE(setValue(p, CParamKey(textureParam(0), TexFieldKind), CParamValue::fromInt(TexMapCube)));
	EXPECT_EQ(p.Slots[0].Kind, TexMapCube);
	EXPECT_FALSE(setValue(p, CParamKey(textureParam(0), TexFieldKind), CParamValue::fromInt(99)));
	EXPECT_FALSE(setValue(p, CParamKey(P_bTwoSided, TexFieldName), CParamValue::fromString("x")));
	for (uint c = 0; c < NumTexMatCoords; ++c)
		EXPECT_EQ(texFieldInfo(texMatCoordField((TTexMatCoord)c)).TrackCoord, (sint)c);
}

// A value of a material that is no NeL Material has a key of its own kind: it is no row of the catalogue, and the
// three kinds of key are named, found and typed in one place
TEST(NelMaterialCatalogue, TheKeyOfAStandardFieldIsNoParameterOfTheScript)
{
	const CParamKey opacity(StandardOpacityMapEnabled);
	EXPECT_TRUE(opacity.isStandardField());
	EXPECT_FALSE(opacity.isTexField());
	EXPECT_FALSE(opacity.isParam());
	// (no id of a parameter: what takes the key for one refuses it instead of reading another parameter)
	EXPECT_EQ((int)ParamCount, (int)opacity.Param);
	EXPECT_TRUE(CParamKey(P_bAlphaTest).isParam());
	EXPECT_FALSE(CParamKey(textureParam(0), TexFieldFile).isParam());
	EXPECT_FALSE(opacity == CParamKey(P_bTwoSided));
	EXPECT_TRUE(CParamKey(P_bTwoSided) < opacity || opacity < CParamKey(P_bTwoSided));

	EXPECT_EQ("standard.opacityMapEnabled", paramKeyName(opacity));
	EXPECT_EQ("bAlphaTest", paramKeyName(CParamKey(P_bAlphaTest)));
	EXPECT_EQ("tTexture_1.file", paramKeyName(CParamKey(textureParam(0), TexFieldFile)));
	CParamKey found;
	ASSERT_TRUE(findParamKey("standard.opacityMapEnabled", found));
	EXPECT_TRUE(found == opacity);
	ASSERT_TRUE(findParamKey("tTexture_2.uTiling", found));
	EXPECT_TRUE(found == CParamKey(textureParam(1), TexFieldUTiling));
	ASSERT_TRUE(findParamKey("pOpacity", found));
	EXPECT_TRUE(found == CParamKey(P_pOpacity));
	EXPECT_FALSE(findParamKey("standard.noSuchField", found));
	EXPECT_FALSE(findParamKey("pOpacity.file", found)) << "a field of a parameter that is no texmap";
	EXPECT_FALSE(findParamKey("tTexture_1.noSuchField", found));
	EXPECT_EQ(CParamValue::TypeBool, paramKeyValueType(opacity));
	EXPECT_EQ(CParamValue::TypeFloat, paramKeyValueType(CParamKey(P_pOpacity)));
	EXPECT_EQ(CParamValue::TypeString, paramKeyValueType(CParamKey(textureParam(0), TexFieldFile)));
	// no name of the catalogue is taken for it
	TParamId id;
	EXPECT_FALSE(findParam("standard.opacityMapEnabled", id));

	// the value: the enable of the Opacity map slot of the parameters, which their comparison counts
	CMaterialParams p, q;
	EXPECT_FALSE(p.OpacityMap.Present);
	EXPECT_FALSE(getValue(p, opacity).asBool());
	ASSERT_TRUE(setValue(p, opacity, CParamValue::fromBool(true)));
	EXPECT_TRUE(p.OpacityMap.Enabled);
	EXPECT_TRUE(getValue(p, opacity).asBool());
	EXPECT_FALSE(p == q);
	ASSERT_TRUE(setValue(p, opacity, CParamValue::fromInt(0)));
	EXPECT_TRUE(p == q);
	std::string err;
	EXPECT_FALSE(setValue(p, opacity, CParamValue::fromFloat(1.f), &err));
	EXPECT_NE(std::string::npos, err.find("standard.opacityMapEnabled")) << err;
	q.OpacityMap.Present = true;
	q.OpacityMap.ClassName = "Falloff";
	EXPECT_FALSE(p == q);

	// a place that takes the key apart as the key of a parameter of the script gets an answer that names none, and the
	// program goes on: the row of no parameter, no value, and a refusal to set one
	const CParamInfo &none = paramInfo(opacity.Param);
	EXPECT_EQ("Unknown parameter", none.Label);
	EXPECT_EQ(-1, none.Slot);
	EXPECT_EQ(CParamValue::TypeNone, getParam(p, opacity.Param).type());
	const CMaterialParams kept = p;
	EXPECT_FALSE(setParam(p, opacity.Param, CParamValue::fromBool(true), &err));
	EXPECT_NE(std::string::npos, err.find("no parameter of the NeL Material script")) << err;
	EXPECT_TRUE(p == kept);
	// a field of a texmap taken for one of that key: no value either, and refused
	const CParamKey field(opacity.Param, TexFieldFile);
	EXPECT_EQ(CParamValue::TypeNone, getValue(p, field).type());
	EXPECT_FALSE(setValue(p, field, CParamValue::fromString("a.tga"), &err));
	EXPECT_TRUE(p == kept);
	// the other way: a key of the catalogue taken for one of a value of a Standard material
	EXPECT_EQ("Unknown value", standardFieldInfo(CParamKey(P_bAlphaTest).Standard).Label);
	EXPECT_EQ(CParamValue::TypeNone, standardFieldInfo(CParamKey(P_bAlphaTest).Standard).Type);
}

TEST(NelMaterialCatalogue, StageAndSlotHelpers)
{
	EXPECT_EQ(paramInfo(enableSlotParam(7)).Name, "bEnableSlot_8");
	EXPECT_EQ(paramInfo(texGenParam(0)).Name, "bTexGen_1");
	EXPECT_EQ(paramInfo(textureParam(3)).Name, "tTexture_4");
	EXPECT_EQ(paramInfo(stageParam(0, StageConstant)).Name, "cConstant_1");
	EXPECT_EQ(paramInfo(stageParam(3, StageConstantAlpha)).Name, "iConstantAlpha_4");
	EXPECT_EQ(paramInfo(stageParam(2, StageAlphaArg2Operand)).Name, "iAlphaArg2Operand_3");
	EXPECT_EQ(paramInfo(stageParam(1, StageTextureShader)).Slot, 1);
	EXPECT_EQ(paramInfo(stageParam(1, StageTextureShader)).Rollout, RolloutSlot2);
	EXPECT_STREQ(rolloutTitle(RolloutSlot3), "NeL Slot 3");
	EXPECT_EQ(paramInfo(P_iShader).Rollout, RolloutTextures);
}
