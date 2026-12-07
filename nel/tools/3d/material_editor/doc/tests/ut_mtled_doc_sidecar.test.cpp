/**
 * \file ut_mtled_doc_sidecar.test.cpp
 * \brief The sidecar writer and reader on their own, and the JSON writer over several lines: the
 * layout, determinism, what is refused, every problem a damaged sidecar has.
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

#include <nel/misc/common.h>
#include <nel/3d/material.h>

#include "doc/sidecar.h"

#include "../../../nel_gltf/json_value.h"
#include "../../../nel_material/material_build.h"
#include "../../../nel_material/material_logic.h"

#include "doc_test_util.h"

#include <cstring>

using namespace NLMTL;
using namespace NLMTLDOC;

namespace {

/// Appends a material built in place
void addMaterial(std::vector<SSidecarMaterial> &materials, const std::string &name, const CMaterialParams &params)
{
	materials.reserve(8);
	materials.push_back(SSidecarMaterial());
	SSidecarMaterial &m = materials.back();
	m.Name = name;
	m.Params = params;
	m.Params.Name = name;
	CBuildOptions options;
	options.ExportLighting = false;
	SMaterialInfo info;
	EXPECT_TRUE(buildMaterial(m.Params, CBaseNameResolver(), options, m.Built, info));
}

bool hasLineContaining(const std::vector<std::string> &lines, const char *text)
{
	for (size_t i = 0; i < lines.size(); ++i)
		if (lines[i].find(text) != std::string::npos)
			return true;
	return false;
}

} // namespace

TEST(CUTMtledDocJson, PrettyWriter)
{
	NLGLTF::CJsonValue root;
	ASSERT_TRUE(root.parse("{\"a\":1,\"b\":[1.5,\"x\",true,null],\"c\":{},\"d\":[],\"e\":[[1,2.0],{\"f\":\"g\"}]}"));
	std::string compact, pretty;
	root.write(compact);
	EXPECT_EQ("{\"a\":1,\"b\":[1.5,\"x\",true,null],\"c\":{},\"d\":[],\"e\":[[1,2.0],{\"f\":\"g\"}]}", compact);
	root.writePretty(pretty, "  ");
	EXPECT_EQ("{\n  \"a\": 1,\n  \"b\": [1.5, \"x\", true, null],\n  \"c\": {},\n  \"d\": [],\n  \"e\": [\n    [1, 2.0],\n    {\n      \"f\": \"g\"\n    }\n  ]\n}",
	    pretty);
	// It reads back to the same document
	NLGLTF::CJsonValue back;
	ASSERT_TRUE(back.parse(pretty));
	std::string again;
	back.write(again);
	EXPECT_EQ(compact, again);
}

TEST(CUTMtledDocSidecar, WritesADeterministicMaterialsOnlyGltf)
{
	CMaterialParams wood = newMaterialParams("Wood");
	wood.Slots[0].Kind = TexMapBitmap;
	wood.Slots[0].File = "textures/wood.png";
	wood.Slots[0].Tracks[TexMatUOffset].Keys.push_back(CTrackKey(0, 0.f));
	wood.Slots[0].Tracks[TexMatUOffset].Keys.push_back(CTrackKey(4800, 1.f));
	CMaterialParams glass = newMaterialParams("Glass");
	applyAlphaPreset(glass, AlphaPresetBlend);
	glass.bAlphaBlend = true;
	glass.bTwoSided = true;
	std::vector<SSidecarMaterial> materials;
	addMaterial(materials, "Wood", wood);
	addMaterial(materials, "Glass", glass);
	std::vector<std::string> kept(1, "{\"name\":\"Other\",\"extras\":{\"nel_mtl\":1,\"nel_flags\":20,\"nel_lighted\":true}}");
	std::string text, again, error;
	ASSERT_TRUE(writeSidecarText(materials, kept, text, error)) << error;
	ASSERT_TRUE(writeSidecarText(materials, kept, again, error)) << error;
	EXPECT_EQ(text, again);
	// LF only, no byte order mark, one key per line, a final line end
	EXPECT_EQ(std::string::npos, text.find('\r'));
	EXPECT_EQ('{', text[0]);
	EXPECT_EQ('\n', text[text.size() - 1]);
	EXPECT_EQ(0u, text.find("{\n  \"asset\": {\n    \"version\": \"2.0\""));
	EXPECT_NE(std::string::npos, text.find("\"alphaMode\": \"BLEND\""));
	EXPECT_NE(std::string::npos, text.find("\"doubleSided\": true"));
	EXPECT_NE(std::string::npos, text.find("\"nel_tex0_file\": \"wood.png\""));
	EXPECT_NE(std::string::npos, text.find("\"file\": \"textures/wood.png\""));
	EXPECT_NE(std::string::npos, text.find("\"tracks\": {"));
	EXPECT_EQ(std::string::npos, text.find("baseColorTexture"));
	// What the editor reads back
	SSidecarContent content;
	parseSidecarText(text, "test", content);
	EXPECT_TRUE(content.clean());
	ASSERT_EQ(3u, content.Entries.size());
	const SSidecarEntry *w = content.find(materials[0].Name);
	ASSERT_TRUE(w);
	// exactly as written
	EXPECT_FALSE(content.find(NLMISC::toUpperAscii(materials[0].Name)));
	EXPECT_TRUE(w->HasScript);
	EXPECT_TRUE(w->HasBuilt);
	ASSERT_TRUE(w->Built);
	EXPECT_EQ(materialBytes(materials[0].Built), materialBytes(*w->Built));
	EXPECT_EQ(materials[0].Params, w->ScriptParams);
	EXPECT_TRUE(w->ScriptReport.MissingKeys.empty());
	EXPECT_TRUE(w->ScriptReport.UnknownKeys.empty());
	const SSidecarEntry *other = content.find("Other");
	ASSERT_TRUE(other);
	EXPECT_FALSE(other->HasScript);
	EXPECT_TRUE(other->HasBuilt);
}

TEST(CUTMtledDocSidecar, RefusesWhatItCannotWrite)
{
	std::vector<SSidecarMaterial> materials;
	CMaterialParams p = newMaterialParams("A");
	addMaterial(materials, "A", p);
	addMaterial(materials, "a", p);
	std::string text, error;
	EXPECT_FALSE(writeSidecarText(materials, std::vector<std::string>(), text, error));
	EXPECT_NE(std::string::npos, error.find("case")) << error;
	materials.pop_back();
	materials[0].Params.cAmbient = CColorF(0.3f, 0.3f, 0.3f);
	EXPECT_FALSE(writeSidecarText(materials, std::vector<std::string>(), text, error));
	EXPECT_NE(std::string::npos, error.find("8 bits")) << error;
	materials[0].Params.cAmbient = CColorF(0.f, 0.f, 0.f);
	materials[0].Name.clear();
	EXPECT_FALSE(writeSidecarText(materials, std::vector<std::string>(), text, error));
}

TEST(CUTMtledDocSidecar, DamagedSidecars)
{
	SSidecarContent c;
	parseSidecarText("{ not json", "s", c);
	ASSERT_EQ(1u, c.Errors.size());
	EXPECT_NE(std::string::npos, c.Errors[0].find("not valid JSON"));
	parseSidecarText("\xef\xbb\xbf{\"materials\":[]}", "s", c);
	EXPECT_TRUE(hasLineContaining(c.Errors, "byte order mark"));
	// a sidecar may hold no material: only the nodes, or nothing yet
	parseSidecarText("{\"asset\":{},\"nodes\":[{\"name\":\"N\",\"extras\":{\"nel_shape\":false}}]}", "s", c);
	EXPECT_TRUE(c.clean());
	EXPECT_TRUE(c.Errors.empty());
	EXPECT_TRUE(c.Entries.empty());
	parseSidecarText("{\"materials\":[]}", "s", c);
	EXPECT_TRUE(c.clean());
	EXPECT_TRUE(c.Entries.empty());
	parseSidecarText("{\"materials\":5}", "s", c);
	EXPECT_TRUE(hasLineContaining(c.Errors, "not an array"));
	parseSidecarText("[{\"name\":\"A\"}]", "s", c);
	EXPECT_TRUE(hasLineContaining(c.Errors, "not a glTF object"));
	parseSidecarText("{\"materials\":[{\"name\":\"A\"},{\"name\":\"a\"}]}", "s", c);
	EXPECT_TRUE(hasLineContaining(c.Errors, "only by letter case"));
	parseSidecarText("{\"materials\":[{\"name\":\"A\"},{\"name\":\"A\"}]}", "s", c);
	EXPECT_TRUE(hasLineContaining(c.Errors, "earlier entry"));
	parseSidecarText("{\"materials\":[{\"extras\":{}},5]}", "s", c);
	EXPECT_TRUE(hasLineContaining(c.Warnings, "no name"));
	EXPECT_TRUE(hasLineContaining(c.Errors, "not an object"));
	// Built keys that do not decode: wrong flags, a missing version, flags that are not a number
	parseSidecarText("{\"materials\":[{\"name\":\"A\",\"extras\":{\"nel_mtl\":1,\"nel_flags\":999,\"nel_lighted\":true}}]}", "s", c);
	ASSERT_EQ(1u, c.Entries.size());
	EXPECT_FALSE(c.clean());
	EXPECT_TRUE(hasLineContaining(c.Entries[0].Errors, "do not decode"));
	parseSidecarText("{\"materials\":[{\"name\":\"A\",\"extras\":{\"nel_flags\":20}}]}", "s", c);
	EXPECT_FALSE(c.Entries[0].Errors.empty());
	parseSidecarText("{\"materials\":[{\"name\":\"A\",\"extras\":{\"nel_mtl\":1,\"nel_flags\":\"20\"}}]}", "s", c);
	EXPECT_TRUE(hasLineContaining(c.Entries[0].Errors, "not an integer"));
	// A script object with a wrong value, an unknown key, missing keys
	parseSidecarText("{\"materials\":[{\"name\":\"A\",\"extras\":{\"nel_material_script\":{\"version\":15,\"bTwoSided\":3,\"bogus\":1}}}]}", "s", c);
	ASSERT_EQ(1u, c.Entries.size());
	EXPECT_TRUE(c.Entries[0].HasScript);
	EXPECT_TRUE(hasLineContaining(c.Entries[0].Errors, "bTwoSided"));
	EXPECT_TRUE(hasLineContaining(c.Entries[0].Warnings, "bogus"));
	EXPECT_TRUE(hasLineContaining(c.Entries[0].Warnings, "no value for"));
	parseSidecarText("{\"materials\":[{\"name\":\"A\",\"extras\":{\"nel_material_script\":{\"version\":15}}}]}", "s", c);
	EXPECT_TRUE(c.clean());
	EXPECT_TRUE(hasLineContaining(c.Entries[0].Warnings, "the default is used"));
	parseSidecarText("{\"materials\":[{\"name\":\"A\",\"extras\":{\"nel_material_script\":{\"version\":9}}}]}", "s", c);
	EXPECT_FALSE(c.clean());
	// An entry without nel_* extras
	parseSidecarText("{\"materials\":[{\"name\":\"A\",\"extras\":{\"other\":1}}]}", "s", c);
	EXPECT_TRUE(c.clean());
	EXPECT_TRUE(hasLineContaining(c.Entries[0].Warnings, "no nel_* extras"));
}

TEST(CUTMtledDocSidecar, FileHelpers)
{
	MTLEDTEST::CScratchDir scratch("doc_sidecar_files");
	const std::string path = scratch.dir() + "a.obj.nel.gltf";
	std::string error;
	ASSERT_TRUE(writeFileReplacing(path, "one", error)) << error;
	ASSERT_TRUE(writeFileReplacing(path, "two", error)) << error;
	EXPECT_EQ("two", MTLEDTEST::fileText(path));
	std::vector<std::string> files;
	NLMISC::CPath::getPathContent(scratch.dir(), false, false, true, files);
	EXPECT_EQ(1u, files.size());
	EXPECT_FALSE(writeFileReplacing(scratch.dir() + "missing/x.gltf", "x", error));
	// the NeL sidecar of a model: its full name and '.nel.gltf', a glTF model without its '.gltf'
	EXPECT_TRUE(isSidecarFileName("C:/a/Tree.OBJ.NEL.GLTF"));
	EXPECT_TRUE(isSidecarFileName("C:/a/tree.nel.gltf"));
	EXPECT_FALSE(isSidecarFileName("C:/a/tree.gltf"));
	EXPECT_FALSE(isSidecarFileName("C:/a/tree.obj.materials.gltf"));
	EXPECT_EQ("C:/a/tree.obj.nel.gltf", sidecarPathOf("C:/a/tree.obj"));
	EXPECT_EQ("C:/a/tree.glb.nel.gltf", sidecarPathOf("C:/a/tree.glb"));
	EXPECT_EQ("C:/a/tree.nel.gltf", sidecarPathOf("C:/a/tree.gltf"));
	EXPECT_EQ("C:/a/Tree.nel.gltf", sidecarPathOf("C:/a/Tree.GLTF"));
	EXPECT_TRUE(isSidecarFileName(sidecarPathOf("C:/a/tree.gltf")));
	NL3D::CMaterial a, b;
	a.initLighted();
	b.initLighted();
	EXPECT_EQ(materialBytes(a), materialBytes(b));
	// The stained glass flag is in no serial; a copy of a material keeps it
	b.setStainedGlassWindow(true);
	EXPECT_EQ(materialBytes(a), materialBytes(b));
	NL3D::CMaterial c;
	c = b;
	EXPECT_TRUE(c.getStainedGlassWindow());
	NL3D::CMaterial d(a);
	EXPECT_FALSE(d.getStainedGlassWindow());
}

namespace {

/// A sidecar another tool extended: nodes and extensionsUsed at the top, extras in asset, an
/// extension and a foreign extras key in an entry, a texture in the PBR view.
const char *s_ExtendedSidecar = "{\"extensionsUsed\":[\"EXT_example\"],"
                                "\"asset\":{\"version\":\"2.0\",\"generator\":\"another tool\",\"copyright\":\"them\",\"extras\":{\"scene_fog\":0.25,\"layer\":\"day\"}},"
                                "\"nodes\":[{\"name\":\"Box\",\"extras\":{\"nel_collision\":true,\"nel_lod_dist_max\":120.5}}],"
                                "\"materials\":[{\"name\":\"Wood\",\"extensions\":{\"EXT_example\":{\"k\":1}},"
                                "\"pbrMetallicRoughness\":{\"baseColorFactor\":[1.0,1.0,1.0,1.0],\"baseColorTexture\":{\"index\":0}},"
                                "\"alphaMode\":\"OPAQUE\",\"extras\":{\"author_note\":\"keep me\",\"nel_mtl\":1}}],"
                                "\"textures\":[{\"source\":0}],\"images\":[{\"uri\":\"wood.png\"}]}";

std::string member(const NLGLTF::CJsonValue &object, const char *key)
{
	const NLGLTF::CJsonValue *value = object.get(key);
	std::string text;
	if (value)
		value->write(text);
	return text;
}

} // namespace

TEST(CUTMtledDocSidecar, KeepsWhatItDoesNotOwn)
{
	SSidecarContent before;
	parseSidecarText(s_ExtendedSidecar, "s", before);
	ASSERT_FALSE(before.RootJson.empty());
	std::vector<SSidecarMaterial> materials;
	CMaterialParams params = newMaterialParams("Wood");
	params.cDiffuse = CColorF(0.2f, 0.4f, 0.6f);
	addMaterial(materials, "Wood", params);
	materials[0].Previous = before.find("Wood")->Json;
	addMaterial(materials, "Stone", newMaterialParams("Stone"));
	std::string text, error;
	ASSERT_TRUE(writeSidecarText(materials, std::vector<std::string>(), text, error, before.RootJson)) << error;

	NLGLTF::CJsonValue original, written;
	ASSERT_TRUE(original.parse(s_ExtendedSidecar));
	ASSERT_TRUE(written.parse(text));
	// the members of the file the editor does not own, with their values and in their order
	const char *kept[] = { "extensionsUsed", "nodes", "textures", "images" };
	for (const char *key : kept)
		EXPECT_EQ(member(original, key), member(written, key)) << key;
	ASSERT_GE(written.members().size(), 6u);
	EXPECT_EQ("extensionsUsed", written.members()[0].first);
	EXPECT_EQ("asset", written.members()[1].first);
	EXPECT_EQ("nodes", written.members()[2].first);
	EXPECT_EQ("materials", written.members()[3].first);
	const NLGLTF::CJsonValue *asset = written.get("asset");
	ASSERT_TRUE(asset);
	EXPECT_EQ("NeL Material Editor", asset->getString("generator", ""));
	EXPECT_EQ("them", asset->getString("copyright", ""));
	EXPECT_EQ(member(*original.get("asset"), "extras"), member(*asset, "extras"));
	// the entry keeps its extension, its foreign extras key and the texture of its PBR view; the
	// editor's own keys are written again
	const NLGLTF::CJsonValue *wood = written.get("materials")->at(0);
	ASSERT_TRUE(wood);
	EXPECT_EQ(member(*original.get("materials")->at(0), "extensions"), member(*wood, "extensions"));
	EXPECT_EQ("keep me", wood->get("extras")->getString("author_note", ""));
	EXPECT_TRUE(wood->get("extras")->get(ScriptJsonKey));
	EXPECT_TRUE(wood->get("extras")->get("nel_flags"));
	EXPECT_EQ("{\"index\":0}", member(*wood->get("pbrMetallicRoughness"), "baseColorTexture"));
	EXPECT_FALSE(wood->get("alphaMode")) << "an opaque material writes no alpha mode";
	// a new entry is the editor's alone
	const NLGLTF::CJsonValue *stone = written.get("materials")->at(1);
	ASSERT_TRUE(stone);
	EXPECT_EQ("Stone", stone->getString("name", ""));
	EXPECT_FALSE(stone->get("extensions"));

	// what a save wrote is written again byte for byte
	SSidecarContent after;
	parseSidecarText(text, "s", after);
	ASSERT_TRUE(after.clean());
	materials[0].Previous = after.find("Wood")->Json;
	materials[1].Previous = after.find("Stone")->Json;
	std::string again;
	ASSERT_TRUE(writeSidecarText(materials, std::vector<std::string>(), again, error, after.RootJson)) << error;
	EXPECT_EQ(text, again);
}

namespace {

/// What a save replaces of an entry (the entry of a material as the editor wrote it, changed by the test)
struct SReplacedCase
{
	std::vector<SSidecarReplaced> Replaced;
	bool WithoutBuiltKeys = false;
	bool Compared = false;
	std::string Error;

	const SSidecarReplaced *find(const char *member) const
	{
		for (size_t i = 0; i < Replaced.size(); ++i)
			if (Replaced[i].Member == member)
				return &Replaced[i];
		return nullptr;
	}
};

/// (with digits as a hand writes them: the text from is written by the change, the text to is what the entry holds)
template <class TChange>
SReplacedCase replacedAfter(const SSidecarMaterial &material, const std::string &entry, TChange change, const char *from = nullptr, const char *to = nullptr)
{
	NLGLTF::CJsonValue json;
	EXPECT_TRUE(json.parse(entry));
	change(json);
	SSidecarMaterial changed = material;
	json.write(changed.Previous);
	if (from)
	{
		const std::string::size_type at = changed.Previous.find(from);
		EXPECT_NE(std::string::npos, at) << from << " is not in " << changed.Previous;
		if (at != std::string::npos)
			changed.Previous.replace(at, strlen(from), to);
	}
	SReplacedCase result;
	result.Compared = sidecarReplacedValues(changed, result.Replaced, result.WithoutBuiltKeys, result.Error);
	return result;
}

} // namespace

// What a save that writes an entry again from the record of its material replaces of the entry of the file: a member the
// file has with another value, by what it says and not by its digits; a member the save takes out, unless the file gives
// it the value glTF takes without it; the built keys by the material they build
TEST(CUTMtledDocSidecar, WhatASaveReplacesOfAnEntry)
{
	CMaterialParams params = newMaterialParams("Wood");
	params.cDiffuse = CColorF(0.2f, 0.4f, 0.6f);
	std::vector<SSidecarMaterial> materials;
	addMaterial(materials, "Wood", params);
	const SSidecarMaterial &wood = materials[0];
	std::string text, error;
	ASSERT_TRUE(writeSidecarText(materials, std::vector<std::string>(), text, error)) << error;
	SSidecarContent content;
	parseSidecarText(text, "s", content);
	ASSERT_TRUE(content.find("Wood"));
	const std::string entry = content.find("Wood")->Json;
	typedef NLGLTF::CJsonValue J;

	// the entry as a save wrote it, and a new entry: nothing
	SReplacedCase c = replacedAfter(wood, entry, [](J &) { });
	ASSERT_TRUE(c.Compared) << c.Error;
	EXPECT_TRUE(c.Replaced.empty());
	EXPECT_FALSE(c.WithoutBuiltKeys);
	{
		std::vector<SSidecarReplaced> replaced;
		bool without = true;
		ASSERT_TRUE(sidecarReplacedValues(wood, replaced, without, error)) << error;
		EXPECT_TRUE(replaced.empty());
		EXPECT_FALSE(without);
	}

	// precision alone: the numbers of the view as a hand writes them (the editor wrote 0.200000003, 0.0, 1.0)
	c = replacedAfter(
	    wood, entry, [](J &e) {
		    J *view = e.getMutable("pbrMetallicRoughness");
		    J *color = view->setArray("baseColorFactor");
		    color->pushDouble(0.125);
		    color->pushDouble(0.25);
		    color->pushDouble(0.375);
		    color->pushInt(1);
		    view->setInt("metallicFactor", 0);
		    view->setInt("roughnessFactor", 1);
	    },
	    "[0.125,0.25,0.375,1]", "[0.2,0.4,0.6,1]");
	ASSERT_TRUE(c.Compared) << c.Error;
	EXPECT_TRUE(c.Replaced.empty()) << (c.Replaced.empty() ? std::string() : c.Replaced[0].Member);

	// values that are others: each member with the value of the file and the value a save writes
	c = replacedAfter(
	    wood, entry, [](J &e) {
		    J *view = e.getMutable("pbrMetallicRoughness");
		    view->setDouble("metallicFactor", 0.5);
		    J *color = view->setArray("baseColorFactor");
		    color->pushDouble(0.125);
		    color->pushDouble(0.25);
		    color->pushDouble(0.375);
		    color->pushInt(1);
	    },
	    "[0.125,0.25,0.375,1]", "[0.2,0.41,0.6,1]");
	ASSERT_TRUE(c.Compared) << c.Error;
	ASSERT_EQ(2u, c.Replaced.size());
	ASSERT_TRUE(c.find("pbrMetallicRoughness.metallicFactor"));
	EXPECT_EQ(SSidecarReplaced::GroupView, c.find("pbrMetallicRoughness.metallicFactor")->Group);
	EXPECT_EQ("0.5", c.find("pbrMetallicRoughness.metallicFactor")->InFile);
	EXPECT_EQ("0.0", c.find("pbrMetallicRoughness.metallicFactor")->Written);
	ASSERT_TRUE(c.find("pbrMetallicRoughness.baseColorFactor[1]"));
	EXPECT_EQ("0.41", c.find("pbrMetallicRoughness.baseColorFactor[1]")->InFile);
	EXPECT_EQ("0.400000006", c.find("pbrMetallicRoughness.baseColorFactor[1]")->Written);

	// members the save does not write for this material (it is opaque and one sided): with the value glTF takes without
	// them they say nothing else and are no difference; with another they go
	c = replacedAfter(wood, entry, [](J &e) {
		e.setString("alphaMode", "OPAQUE");
		e.setDouble("alphaCutoff", 0.5);
		e.setBool("doubleSided", false);
	});
	ASSERT_TRUE(c.Compared) << c.Error;
	EXPECT_TRUE(c.Replaced.empty()) << (c.Replaced.empty() ? std::string() : c.Replaced[0].Member);
	c = replacedAfter(
	    wood, entry, [](J &e) {
		    e.setString("alphaMode", "BLEND");
		    e.setDouble("alphaCutoff", 0.75);
		    e.setBool("doubleSided", true);
	    },
	    "\"alphaCutoff\":0.75", "\"alphaCutoff\":0.33");
	ASSERT_TRUE(c.Compared) << c.Error;
	ASSERT_EQ(3u, c.Replaced.size());
	ASSERT_TRUE(c.find("alphaMode") && c.find("alphaCutoff") && c.find("doubleSided"));
	EXPECT_EQ("\"BLEND\"", c.find("alphaMode")->InFile);
	EXPECT_TRUE(c.find("alphaMode")->Written.empty()) << "taken out";
	EXPECT_EQ("0.33", c.find("alphaCutoff")->InFile);
	EXPECT_EQ("true", c.find("doubleSided")->InFile);

	// a view the file does not have replaces nothing
	c = replacedAfter(wood, entry, [](J &e) {
		J without(J::Object);
		for (size_t i = 0; i < e.members().size(); ++i)
		{
			if (e.members()[i].first == "pbrMetallicRoughness")
				continue;
			std::string value;
			e.members()[i].second->write(value);
			without.set(e.members()[i].first.c_str())->parse(value);
		}
		std::string all;
		without.write(all);
		e.parse(all);
	});
	ASSERT_TRUE(c.Compared) << c.Error;
	EXPECT_TRUE(c.Replaced.empty());

	// the built keys, by the material they build: a color in capital letters and a number with other digits build the
	// same material and are no difference
	c = replacedAfter(wood, entry, [](J &e) {
		J *extras = e.getMutable("extras");
		extras->setString("nel_diffuse", NLMISC::toUpperAscii(extras->getString("nel_diffuse", "")));
		extras->setInt("nel_shininess", (sint64)extras->getDouble("nel_shininess", 0.0));
	});
	ASSERT_TRUE(c.Compared) << c.Error;
	EXPECT_TRUE(c.Replaced.empty()) << (c.Replaced.empty() ? std::string() : c.Replaced[0].Member);
	// another shininess builds another material: that key, and no key that is only written otherwise
	c = replacedAfter(wood, entry, [](J &e) {
		J *extras = e.getMutable("extras");
		extras->setString("nel_diffuse", NLMISC::toUpperAscii(extras->getString("nel_diffuse", "")));
		extras->setDouble("nel_shininess", extras->getDouble("nel_shininess", 0.0) + 2.5);
	});
	ASSERT_TRUE(c.Compared) << c.Error;
	ASSERT_EQ(1u, c.Replaced.size()) << c.Replaced[0].Member;
	EXPECT_EQ("extras.nel_shininess", c.Replaced[0].Member);
	EXPECT_EQ(SSidecarReplaced::GroupBuilt, c.Replaced[0].Group);
	EXPECT_FALSE(c.Replaced[0].InFile.empty());
	EXPECT_FALSE(c.Replaced[0].Written.empty());
	EXPECT_NE(c.Replaced[0].InFile, c.Replaced[0].Written);
	EXPECT_FALSE(c.WithoutBuiltKeys);

	// a nel_* key that is none of the built material: the keys build the same material, and the save takes the key out
	c = replacedAfter(wood, entry, [](J &e) { e.getMutable("extras")->setString("nel_note", "by hand"); });
	ASSERT_TRUE(c.Compared) << c.Error;
	ASSERT_EQ(1u, c.Replaced.size());
	EXPECT_EQ("extras.nel_note", c.Replaced[0].Member);
	EXPECT_EQ(SSidecarReplaced::GroupUnread, c.Replaced[0].Group);
	EXPECT_EQ("\"by hand\"", c.Replaced[0].InFile);
	EXPECT_TRUE(c.Replaced[0].Written.empty());
	// (a key of another tool that does not start with nel_ is kept, and is no difference)
	c = replacedAfter(wood, entry, [](J &e) { e.getMutable("extras")->setString("author_note", "by hand"); });
	ASSERT_TRUE(c.Compared) << c.Error;
	EXPECT_TRUE(c.Replaced.empty());

	// the record is not compared: a key of it the reader does not know is told by the read of the entry
	c = replacedAfter(wood, entry, [](J &e) { e.getMutable("extras")->getMutable(ScriptJsonKey)->setInt("bogus", 1); });
	ASSERT_TRUE(c.Compared) << c.Error;
	EXPECT_TRUE(c.Replaced.empty());

	// an entry with the record alone: no built keys, which the save writes
	c = replacedAfter(wood, entry, [](J &e) {
		std::string script;
		e.get("extras")->get(ScriptJsonKey)->write(script);
		e.setObject("extras")->set(ScriptJsonKey)->parse(script);
	});
	ASSERT_TRUE(c.Compared) << c.Error;
	EXPECT_TRUE(c.WithoutBuiltKeys);
	EXPECT_TRUE(c.Replaced.empty());
	// (with a nel_* key the export does not read either, since it passes the entry by: the save writes it from the record)
	c = replacedAfter(wood, entry, [](J &e) {
		std::string script;
		e.get("extras")->get(ScriptJsonKey)->write(script);
		const double shininess = e.get("extras")->getDouble("nel_shininess", 0.0);
		J *extras = e.setObject("extras");
		extras->set(ScriptJsonKey)->parse(script);
		extras->setDouble("nel_shininess", shininess + 2.5);
	});
	ASSERT_TRUE(c.Compared) << c.Error;
	EXPECT_TRUE(c.WithoutBuiltKeys);
	ASSERT_EQ(1u, c.Replaced.size());
	EXPECT_EQ("extras.nel_shininess", c.Replaced[0].Member);
	EXPECT_EQ(SSidecarReplaced::GroupUnread, c.Replaced[0].Group);
	EXPECT_FALSE(c.Replaced[0].Written.empty());
}
