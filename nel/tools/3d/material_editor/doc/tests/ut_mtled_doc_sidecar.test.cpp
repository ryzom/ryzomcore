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

#include <nel/3d/material.h>

#include "doc/sidecar.h"

#include "../../../nel_gltf/json_value.h"
#include "../../../nel_material/material_build.h"
#include "../../../nel_material/material_logic.h"

#include "doc_test_util.h"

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
