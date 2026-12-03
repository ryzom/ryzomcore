/**
 * \file ut_nel_gltf_json.test.cpp
 * \brief The JSON reader of the NeL glTF tools (NLGLTF::CJsonValue::parse) strict to RFC 8259: what
 * it refuses (control characters, lone surrogates, bytes that are not UTF-8, numbers past a finite
 * double, a key twice in an object, nesting past its depth, a byte order mark), with the place, and what
 * it reads.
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

#include <nel/misc/types_nl.h>
#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

#include <nel/3d/shape.h>

#include "../3d/mesh_utils/mesh_utils.h"
#include "../3d/nel_gltf/gltf_json_patch.h"
#include "../3d/nel_gltf/gltf_node_props.h"
#include "../3d/nel_gltf/json_value.h"

using NLGLTF::CJsonValue;

namespace {

/// The reason a text is refused, empty when it is read
std::string refusal(const std::string &text)
{
	CJsonValue v;
	std::string err;
	if (v.parse(text, &err))
		return std::string();
	EXPECT_FALSE(err.empty());
	EXPECT_TRUE(v.isNull()) << "a refused text leaves the value empty";
	return err;
}

bool has(const std::string &text, const char *part)
{
	return text.find(part) != std::string::npos;
}

} // namespace

TEST(CUTNelGltfJson, ControlCharactersInStrings)
{
	EXPECT_TRUE(has(refusal(std::string("{\"a\": \"x\ty\"}")), "control character"));
	EXPECT_TRUE(has(refusal(std::string("{\"a\": \"x\ny\"}")), "control character"));
	EXPECT_TRUE(has(refusal(std::string("{\"a\x01\": 1}")), "control character"));
	// escaped they are text
	CJsonValue v;
	ASSERT_TRUE(v.parse("{\"a\": \"x\\ty\\u0001\"}"));
	EXPECT_EQ(std::string("x\ty\x01"), v.getString("a", ""));
}

TEST(CUTNelGltfJson, SurrogatesOnlyInPairs)
{
	// U+1F600 as its pair: four bytes of UTF-8
	CJsonValue v;
	ASSERT_TRUE(v.parse("[\"\\ud83d\\ude00\"]"));
	EXPECT_EQ(std::string("\xF0\x9F\x98\x80"), v.at(0)->asString());
	EXPECT_TRUE(has(refusal("[\"\\ud83d\"]"), "high surrogate"));
	EXPECT_TRUE(has(refusal("[\"\\ud83dx\"]"), "high surrogate"));
	EXPECT_TRUE(has(refusal("[\"\\ud83d\\u0041\"]"), "high surrogate"));
	EXPECT_TRUE(has(refusal("[\"\\ude00\"]"), "low surrogate"));
	EXPECT_TRUE(has(refusal("[\"\\ude00\\ud83d\"]"), "low surrogate"));
}

TEST(CUTNelGltfJson, StringsAreUtf8)
{
	CJsonValue v;
	// two, three and four bytes
	ASSERT_TRUE(v.parse("[\"\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80\"]"));
	EXPECT_EQ(std::string("\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80"), v.at(0)->asString());
	const char *bad[] = {
		"[\"\xC3\x28\"]", // a lead byte without its continuation
		"[\"\x80\"]", // a lone continuation byte
		"[\"\xC0\xAF\"]", // an overlong '/'
		"[\"\xE0\x80\xAF\"]", // another
		"[\"\xED\xA0\x80\"]", // an encoded surrogate
		"[\"\xF4\x90\x80\x80\"]", // past U+10FFFF
		"[\"\xFF\"]",
		"[\"\xE2\x82\"]" // cut short
	};
	for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i)
		EXPECT_TRUE(has(refusal(bad[i]), "not UTF-8")) << i;
	EXPECT_TRUE(NLGLTF::isValidUtf8("A\xC3\xA9"));
	EXPECT_FALSE(NLGLTF::isValidUtf8("A\xC3"));
}

TEST(CUTNelGltfJson, NumbersFitAFiniteDouble)
{
	EXPECT_TRUE(has(refusal("[1e999]"), "does not fit a finite double"));
	EXPECT_TRUE(has(refusal("[-1e999]"), "does not fit a finite double"));
	EXPECT_TRUE(has(refusal("[" + std::string(400, '9') + "]"), "does not fit a finite double"));
	CJsonValue v;
	// what underflows is zero, a finite number
	ASSERT_TRUE(v.parse("[1e-999, 1.7976931348623157e308]"));
	EXPECT_EQ(0.0, v.at(0)->asDouble());
	EXPECT_EQ(1.7976931348623157e308, v.at(1)->asDouble());
}

TEST(CUTNelGltfJson, NestingDepth)
{
	// the root at depth 0: MaxDepth + 1 arrays read, one more does not
	const size_t most = (size_t)CJsonValue::MaxDepth + 1;
	CJsonValue v;
	EXPECT_TRUE(v.parse(std::string(most, '[') + std::string(most, ']')));
	EXPECT_TRUE(has(refusal(std::string(most + 1, '[') + std::string(most + 1, ']')), "nest deeper"));
}

TEST(CUTNelGltfJson, AKeyOnceInAnObject)
{
	const std::string err = refusal("{\"a\": 1, \"b\": 2, \"a\": 3}");
	EXPECT_TRUE(has(err, "the key \"a\" stands twice in one object at line 1, column 18")) << err;
	// in an object of many members too
	std::string many = "{";
	for (int i = 0; i < 40; ++i)
		many += NLMISC::toString("\"k%d\": %d, ", i, i);
	EXPECT_TRUE(has(refusal(many + "\"k7\": 0}"), "the key \"k7\" stands twice"));
	EXPECT_TRUE(refusal(many + "\"k40\": 0}").empty());
	// one key in two objects, and keys that differ by letter case, are other keys
	CJsonValue v;
	ASSERT_TRUE(v.parse("{\"a\": {\"a\": 1}, \"A\": 2, \"b\": [{\"a\": 1}, {\"a\": 2}]}"));
	EXPECT_EQ(2, v.getInt("A", 0));
}

TEST(CUTNelGltfJson, ByteOrderMarkAndWhatFollows)
{
	EXPECT_TRUE(has(refusal("\xEF\xBB\xBF{}"), "byte order mark"));
	EXPECT_TRUE(has(refusal("{} x"), "data follows"));
	EXPECT_TRUE(refusal(" {}\r\n").empty());
}

namespace {

uint depthOf(const CJsonValue &v)
{
	uint deepest = 0;
	if (v.isArray())
	{
		for (size_t i = 0; i < v.size(); ++i)
			deepest = std::max(deepest, 1 + depthOf(*v.at(i)));
	}
	else if (v.isObject())
	{
		for (size_t i = 0; i < v.members().size(); ++i)
			deepest = std::max(deepest, 1 + depthOf(*v.members()[i].second));
	}
	return deepest;
}

} // namespace

/// Every glTF of the sample of the converter (NEL_GLTF_SAMPLE_DIR) reads; the deepest nesting is said
TEST(CUTNelGltfJson, TheSampleOfTheConverterReads)
{
	const char *dir = getenv("NEL_GLTF_SAMPLE_DIR");
	if (!dir || !dir[0])
		GTEST_SKIP() << "NEL_GLTF_SAMPLE_DIR is not set";
	std::vector<std::string> files;
	NLMISC::CPath::getPathContent(dir, true, false, true, files);
	uint read = 0, deepest = 0, nested = 0;
	std::string deepestFile;
	for (size_t i = 0; i < files.size(); ++i)
	{
		const std::string ext = NLMISC::toLowerAscii(NLMISC::CFile::getExtension(files[i]));
		if (ext != "gltf" && ext != "glb")
			continue;
		std::string bytes;
		{
			NLMISC::CIFile f;
			ASSERT_TRUE(f.open(files[i])) << files[i];
			bytes.resize(f.getFileSize());
			if (!bytes.empty())
				f.serialBuffer((uint8 *)&bytes[0], (uint)bytes.size());
		}
		std::string json, err;
		ASSERT_TRUE(NLGLTF::gltfJsonText(bytes, json, err)) << files[i] << ": " << err;
		CJsonValue v;
		EXPECT_TRUE(v.parse(json, &err)) << files[i] << ": " << err;
		const uint depth = depthOf(v);
		if (depth > deepest)
		{
			deepest = depth;
			deepestFile = files[i];
		}
		// as the import counts it before assimp reads the file
		nested = std::max(nested, NLGLTF::jsonNestingDepth(json));
		++read;
	}
	EXPECT_GT(read, 0u);
	EXPECT_LE(nested, (uint)MeshUtilsMaxGltfNesting);
	std::cout << read << " glTF files read, the deepest nesting " << deepest << " (" << deepestFile << "), " << nested << " arrays and objects open at most"
	          << std::endl;
}

TEST(CUTNelGltfJson, NestingCountedWithoutParsing)
{
	size_t at = 0;
	EXPECT_EQ(0u, NLGLTF::jsonNestingDepth("1"));
	EXPECT_EQ(2u, NLGLTF::jsonNestingDepth("[[1]]", &at));
	EXPECT_EQ(1u, at);
	// brackets in strings, escaped quotes included, are text
	EXPECT_EQ(1u, NLGLTF::jsonNestingDepth("{\"a\": \"[[{\\\"[\"}"));
	EXPECT_EQ(3u, NLGLTF::jsonNestingDepth("{\"a\": [1, {\"b\": 2}], \"c\": [[]]}", &at));
	EXPECT_EQ(10u, at);
}

TEST(CUTNelGltfJson, ThePlaceOfAFault)
{
	const std::string err = refusal("{\n  \"a\": 1,\n  \"b\": \"\\ud800\"\n}");
	EXPECT_TRUE(has(err, "line 3, column 9")) << err;
	const std::string number = refusal("[1,\n1e999]");
	EXPECT_TRUE(has(number, "line 2, column 1")) << number;
}

namespace {

/// A node that stores what a test puts there.
class CTestNodeProps : public NLSCENEPROPS::INodePropSource
{
public:
	std::vector<bool> Has;
	std::vector<NLSCENEPROPS::CPropValue> Values;
	CTestNodeProps()
	    : Has(NLSCENEPROPS::NodePropCount, false)
	    , Values(NLSCENEPROPS::NodePropCount)
	{
	}
	virtual bool stored(NLSCENEPROPS::TNodeProp prop, NLSCENEPROPS::CPropValue &value) const
	{
		if (!Has[prop])
			return false;
		value = Values[prop];
		return true;
	}
};

/// A value of the type of a row that is not its default (\a variant: another one of them).
NLSCENEPROPS::CPropValue otherValue(NLSCENEPROPS::TNodeProp prop, uint variant)
{
	using namespace NLSCENEPROPS;
	const SNodePropDesc &desc = nodePropDesc(prop);
	const CPropValue def = nodePropDefault(prop);
	switch (desc.Type)
	{
	case PropBool:
		return CPropValue::fromBool(!def.asBool());
	case PropInt: {
		sint32 v = def.asInt() + 1 + (sint32)variant;
		if (desc.Min != 0 || desc.Max != 0)
			v = v > (sint32)desc.Max ? (sint32)desc.Min : v;
		return CPropValue::fromInt(v);
	}
	case PropEnum: {
		std::vector<std::string> items;
		nodePropItems(prop, items);
		return CPropValue::fromInt(items.empty() ? def.asInt() + 1 : (def.asInt() + 1 + (sint32)variant) % (sint32)items.size());
	}
	case PropFloat: {
		// a value that is no short decimal, to see that the float survives as it is
		float v = def.asFloat() + 0.1f + 0.37f * (float)variant;
		if ((desc.Min != 0 || desc.Max != 0) && v > (float)desc.Max)
			v = (float)desc.Min + 0.1f;
		return CPropValue::fromFloat(v);
	}
	case PropString:
		// (every control character JSON escapes, a quote, a backslash, a letter outside ASCII)
		return CPropValue::fromString(variant ? "a \"name\" with\tsigns \xc3\xa9, a back\\slash\r\n\x01\x08\x0c\x1f and \x7f" : "name");
	case PropColor:
		return CPropValue::fromColor(NLMISC::CRGBA(12, 200, (uint8)(34 + variant), variant ? 128 : 255));
	case PropStringList: {
		std::vector<std::string> names;
		for (uint i = 0; i < variant * 2; ++i)
			names.push_back(NLMISC::toString("lod_%u", i));
		return CPropValue::fromStringList(names);
	}
	}
	return CPropValue();
}

} // namespace

// The NeL properties of a node in the NeL data of a glTF node, for every row of the property table (a row added to
// the table is covered here): what a node stores is written, comes back through the text of the file as the same
// value, and a property it does not store has the default, as in a .max file
TEST(CUTNelGltfNodeProps, EveryRowOfTheTableGoesThroughTheFile)
{
	using namespace NLSCENEPROPS;
	for (uint variant = 0; variant < 2; ++variant)
	{
		CTestNodeProps node;
		for (uint p = 0; p < (uint)NodePropCount; ++p)
		{
			node.Has[p] = true;
			node.Values[p] = otherValue((TNodeProp)p, variant);
			ASSERT_NE(CPropValue::TypeNone, node.Values[p].type()) << nodePropDesc((TNodeProp)p).Key << ": the test knows no value of its type";
		}
		CJsonValue root;
		CJsonValue *extras = root.setObject("extras");
		extras->setBool("nel_shape", true);
		EXPECT_EQ((uint)NodePropCount, NLGLTF::writeNodeProps(node, *extras));
		EXPECT_TRUE(extras->getBool("nel_shape", false)) << "the other members of the node's data stay";
		std::string text;
		root.write(text);
		CJsonValue read;
		std::string error;
		ASSERT_TRUE(read.parse(text, &error)) << error;
		const NLGLTF::CGltfNodeProps props(read.get("extras"));
		for (uint p = 0; p < (uint)NodePropCount; ++p)
		{
			const TNodeProp prop = (TNodeProp)p;
			SCOPED_TRACE(nodePropDesc(prop).Key);
			EXPECT_TRUE(props.hasEntry(prop));
			CPropValue value;
			ASSERT_TRUE(props.stored(prop, value));
			EXPECT_TRUE(value == node.Values[p]) << value.toString() << " for " << node.Values[p].toString();
			EXPECT_TRUE(nodePropValue(props, prop) == node.Values[p]);
		}
	}
	// a node that stores nothing: no member, and every property at its default
	CTestNodeProps empty;
	CJsonValue root;
	CJsonValue *extras = root.setObject("extras");
	EXPECT_EQ(0u, NLGLTF::writeNodeProps(empty, *extras));
	EXPECT_FALSE(extras->get(NLGLTF::NodePropsMember));
	const NLGLTF::CGltfNodeProps none(extras);
	const NLGLTF::CGltfNodeProps noData(NULL);
	for (uint p = 0; p < (uint)NodePropCount; ++p)
	{
		CPropValue value;
		EXPECT_FALSE(none.hasEntry((TNodeProp)p));
		EXPECT_FALSE(none.stored((TNodeProp)p, value));
		EXPECT_TRUE(nodePropValue(none, (TNodeProp)p) == nodePropDefault((TNodeProp)p)) << nodePropDesc((TNodeProp)p).Key;
		EXPECT_TRUE(nodePropValue(noData, (TNodeProp)p) == nodePropDefault((TNodeProp)p));
	}
}

// A member that is no value of the type of its row is no stored value: the default applies, as for an entry of a
// .max file that holds a text where a number is read; the member itself is seen
TEST(CUTNelGltfNodeProps, AMemberOfAnotherTypeGivesTheDefault)
{
	using namespace NLSCENEPROPS;
	CJsonValue extras;
	std::string error;
	ASSERT_TRUE(extras.parse("{\"nel_props\": {\"lod.dist_max\": \"far\", \"instance.dont_export\": 1, \"lod.names\": [\"a\", 2], "
	                         "\"lmc.ambient.sun\": [1, 2], \"mrm.steps\": 2.5, \"lod.blend_in\": false, \"not.a.property\": true}}",
	    &error))
	    << error;
	const NLGLTF::CGltfNodeProps props(&extras);
	const TNodeProp wrong[] = { LodDistMax, DontExport, LodNames, LmcAmbientSun, MrmSteps };
	for (size_t i = 0; i < sizeof(wrong) / sizeof(wrong[0]); ++i)
	{
		SCOPED_TRACE(nodePropDesc(wrong[i]).Key);
		CPropValue value;
		EXPECT_TRUE(props.hasEntry(wrong[i]));
		EXPECT_FALSE(props.stored(wrong[i], value));
		EXPECT_TRUE(nodePropValue(props, wrong[i]) == nodePropDefault(wrong[i]));
	}
	CPropValue value;
	ASSERT_TRUE(props.stored(LodBlendIn, value));
	EXPECT_FALSE(value.asBool());
	EXPECT_EQ(NodePropCount, findNodeProp("not.a.property"));
}

// A float a node stores that is no finite number (the text "1e39" of a .max entry reads as an infinite float) is
// carried by name, as JSON has no number for it, and comes back as it was; a number outside the range of an integer
// is no stored value of an integer row
TEST(CUTNelGltfNodeProps, FloatsThatAreNoFiniteNumbersAndNumbersOutOfRange)
{
	using namespace NLSCENEPROPS;
	const float specials[] = { std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN() };
	const char *names[] = { "inf", "-inf", "nan" };
	for (uint i = 0; i < 3; ++i)
	{
		CTestNodeProps node;
		node.Has[LodDistMax] = true;
		node.Values[LodDistMax] = CPropValue::fromFloat(specials[i]);
		CJsonValue root;
		CJsonValue *extras = root.setObject("extras");
		EXPECT_EQ(1u, NLGLTF::writeNodeProps(node, *extras));
		std::string text;
		root.write(text);
		EXPECT_NE(std::string::npos, text.find(std::string("\"lod.dist_max\":\"") + names[i] + "\"")) << text;
		CJsonValue read;
		ASSERT_TRUE(read.parse(text));
		CPropValue value;
		ASSERT_TRUE(NLGLTF::CGltfNodeProps(read.get("extras")).stored(LodDistMax, value));
		const float f = value.asFloat();
		if (i == 2)
			EXPECT_TRUE(f != f);
		else
			EXPECT_TRUE(f == specials[i]);
	}
	CJsonValue extras;
	ASSERT_TRUE(extras.parse("{\"nel_props\": {\"mrm.steps\": 1e300, \"mrm.divisor\": -3000000000, \"lod.dist_max\": \"far\"}}"));
	const NLGLTF::CGltfNodeProps props(&extras);
	CPropValue value;
	EXPECT_FALSE(props.stored(MrmSteps, value));
	EXPECT_FALSE(props.stored(MrmDivisor, value));
	EXPECT_FALSE(props.stored(LodDistMax, value)) << "another text than the three names is no float";
}

/* end of file */
