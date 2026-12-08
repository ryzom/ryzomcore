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
#include "../3d/mesh_utils/nel_sidecar.h"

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
	// the key quoted as JSON writes it: a reason on one line whatever characters the key holds
	const std::string escaped = refusal("{\"a\\nb\\u0001\\\"\": 1, \"a\\nb\\u0001\\\"\": 2}");
	EXPECT_EQ(0u, escaped.find("the key \"a\\nb\\u0001\\\"\" stands twice in one object at line 1, column ")) << escaped;
	EXPECT_EQ(std::string::npos, escaped.find('\n')) << escaped;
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

// A writer of edits writes what a node stores now in the order of the table, and keeps of the member the node had what
// is no value of a row: a key no row has, a text that is no value of its row's type while nothing is stored for the row
TEST(CUTNelGltfNodeProps, AWriterOfEditsKeepsWhatItDoesNotKnow)
{
	using namespace NLSCENEPROPS;
	CJsonValue before;
	ASSERT_TRUE(before.parse("{\"nel_props\": {\"later.row\": [1, 2], \"lod.dist_max\": \"far\", \"mrm.steps\": \"many\", \"instance.dont_export\": true, "
	                         "\"lod.blend_in\": false}, \"nel_class\": \"mesh\"}"));
	// what the node stores after the edits: Don't export taken out, Blend in kept, MRM steps given a value, a new row
	class CSource : public INodePropSource
	{
	public:
		virtual bool stored(TNodeProp prop, CPropValue &value) const
		{
			if (prop == LodBlendIn)
				value = CPropValue::fromBool(false);
			else if (prop == MrmSteps)
				value = CPropValue::fromInt(7);
			else if (prop == InstanceGroup)
				value = CPropValue::fromString("street");
			else
				return false;
			return true;
		}
	} source;
	CJsonValue after(CJsonValue::Object);
	EXPECT_EQ(5u, NLGLTF::writeEditedNodeProps(source, &before, after));
	std::string text;
	after.write(text);
	EXPECT_EQ("{\"nel_props\":{\"lod.blend_in\":false,\"mrm.steps\":7,\"instance.group\":\"street\",\"later.row\":[1,2],\"lod.dist_max\":\"far\"}}", text);
	// a node that stores nothing and had nothing but values of rows: no member
	class CNothing : public INodePropSource
	{
	public:
		virtual bool stored(TNodeProp, CPropValue &) const { return false; }
	} nothing;
	CJsonValue had, none(CJsonValue::Object);
	ASSERT_TRUE(had.parse("{\"nel_props\": {\"instance.dont_export\": true}}"));
	EXPECT_EQ(0u, NLGLTF::writeEditedNodeProps(nothing, &had, none));
	EXPECT_FALSE(none.get(NLGLTF::NodePropsMember));
	EXPECT_EQ(0u, NLGLTF::writeEditedNodeProps(nothing, NULL, none));
}

// The older keys of a node are the rows of their meaning in a place that is no file of a converter, where nel_props has
// no entry of the row; the reader of a place takes the rows the import reads from either
TEST(CUTNelGltfNodeProps, TheOlderKeysOfAPlaceAreTheRowsOfTheirMeaning)
{
	using namespace NLSCENEPROPS;
	CJsonValue extras;
	ASSERT_TRUE(extras.parse("{\"nel_shape\": false, \"nel_instance_name\": \"old\", \"nel_lodDisableDistance\": 12.5, \"nel_unheritScale\": true, "
	                         "\"nel_props\": {\"instance.name\": \"new\", \"skeleton.root\": true, \"lod.dist_max\": 80.0}}"));
	{
		const CPlaceNodeProps place(&extras, true);
		CPropValue value;
		ASSERT_TRUE(place.stored(DontExport, value));
		EXPECT_TRUE(value.asBool()) << "nel_shape false is Don't export on";
		EXPECT_TRUE(place.underOlderKey(DontExport));
		ASSERT_TRUE(place.stored(InstanceName, value));
		EXPECT_EQ("new", value.asString()) << "the member over the older key";
		EXPECT_FALSE(place.underOlderKey(InstanceName));
		ASSERT_TRUE(place.stored(BoneLodDistance, value));
		EXPECT_EQ(12.5f, value.asFloat());
		ASSERT_TRUE(place.stored(BoneUnheritScale, value));
		EXPECT_TRUE(value.asBool());
		ASSERT_TRUE(place.stored(SkeletonRoot, value));
		EXPECT_TRUE(value.asBool());
		ASSERT_TRUE(place.stored(LodDistMax, value));
		EXPECT_FALSE(place.hasEntry(LodBlendIn));
	}
	{
		// in a file of a converter nel_shape is the converter's mark, no property
		const CPlaceNodeProps place(&extras, false);
		CPropValue value;
		EXPECT_FALSE(place.stored(DontExport, value));
		EXPECT_FALSE(place.hasEntry(BoneLodDistance));
		ASSERT_TRUE(place.stored(InstanceName, value));
		EXPECT_EQ("new", value.asString());
	}
	// the reader of a place
	CNodeProperties properties;
	std::set<std::string> notRead;
	std::string key, expected;
	ASSERT_TRUE(readNodeKeys(extras, properties, notRead, key, expected)) << key << " " << expected;
	EXPECT_TRUE(properties.HasShape);
	EXPECT_FALSE(properties.Shape);
	EXPECT_EQ(CNodeProperties::FlaggedOff, properties.NotExported);
	EXPECT_TRUE(properties.HasInstanceName);
	EXPECT_EQ("new", properties.InstanceName);
	EXPECT_TRUE(properties.HasSkeletonRoot && properties.SkeletonRoot);
	EXPECT_TRUE(properties.HasUnheritScale && properties.UnheritScale);
	EXPECT_TRUE(properties.HasLodDisableDistance);
	EXPECT_EQ(12.5f, properties.LodDisableDistance);
	// a row the import does not read is told by its member
	EXPECT_EQ(1u, notRead.size());
	EXPECT_EQ(1u, notRead.count("nel_props.lod.dist_max"));
	// a member of a row the import reads that is no value of the row is refused, as the older key of another type is,
	// whatever the older key says; in a file of a converter the import reads no such member
	CJsonValue wrong;
	ASSERT_TRUE(wrong.parse("{\"nel_instance_name\": \"old\", \"nel_props\": {\"instance.name\": 3}}"));
	CNodeProperties other;
	EXPECT_FALSE(readNodeKeys(wrong, other, notRead, key, expected));
	EXPECT_EQ("nel_props.instance.name", key);
	EXPECT_EQ("a string", expected);
	EXPECT_TRUE(readNodeKeys(wrong, other, notRead, key, expected, 3)) << key << " " << expected;
	EXPECT_EQ(1u, notRead.size());
	// the rows a caller holds itself replace what the place gave
	class CSource : public INodePropSource
	{
	public:
		virtual bool stored(TNodeProp prop, CPropValue &value) const
		{
			if (prop != Collision)
				return false;
			value = CPropValue::fromBool(true);
			return true;
		}
	} source;
	applyNodeProps(source, -1, properties);
	EXPECT_FALSE(properties.Shape);
	EXPECT_EQ(CNodeProperties::CollisionMesh, properties.NotExported);
	EXPECT_FALSE(properties.HasInstanceName);
	EXPECT_TRUE(properties.InstanceName.empty());
	EXPECT_FALSE(properties.SkeletonRoot);
	// the rows the import of a model reads
	uint read = 0;
	for (uint p = 0; p < (uint)NodePropCount; ++p)
		read += importReadsNodeProp((TNodeProp)p) ? 1 : 0;
	EXPECT_EQ(8u, read);
}

// The extras of the nodes of a glTF are edited member by member: a member replaced, added or taken out, every other
// byte kept, and a member taken out again gives the bytes from before
TEST(CUTNelGltfNodeProps, TheExtrasOfANodeAreEditedMemberByMember)
{
	const std::string compact = "{\"asset\":{\"version\":\"2.0\"},\"nodes\":[{\"name\":\"A\",\"mesh\":0},{\"name\":\"B\",\"extras\":{\"other\":1,\"nel_shape\":false}},"
	                            "{\"name\":\"C\",\"extras\":{\"nel_props\":{\"lod.dist_max\":80.0}}},{},7]}";
	CJsonValue props, number;
	ASSERT_TRUE(props.parse("{\"instance.dont_export\":true}"));
	number.setInt(3);
	typedef std::vector<std::pair<std::string, const CJsonValue *>> TMembers;
	std::string err, out;
	NLGLTF::CGltfExtrasPatch patch;
	ASSERT_TRUE(patch.init(compact, err)) << err;
	ASSERT_EQ(5u, patch.numNodes());
	EXPECT_TRUE(patch.nodesProblem().empty());
	EXPECT_TRUE(patch.nodeProblem(0).empty());
	EXPECT_FALSE(patch.nodeProblem(4).empty()) << "a node that is no object";
	EXPECT_FALSE(patch.nodeProblem(5).empty());
	// A: no extras, gets one; B: a member added, one taken out; C: its only member taken out, the extras go; the empty
	// node gets an extras
	ASSERT_TRUE(patch.setNodeExtrasMembers(0, TMembers(1, std::make_pair(std::string("nel_props"), (const CJsonValue *)&props)), err)) << err;
	TMembers ofB;
	ofB.push_back(std::make_pair(std::string("nel_props"), (const CJsonValue *)&props));
	ofB.push_back(std::make_pair(std::string("nel_shape"), (const CJsonValue *)NULL));
	ofB.push_back(std::make_pair(std::string("nel_absent"), (const CJsonValue *)NULL));
	ASSERT_TRUE(patch.setNodeExtrasMembers(1, ofB, err)) << err;
	ASSERT_TRUE(patch.setNodeExtrasMembers(2, TMembers(1, std::make_pair(std::string("nel_props"), (const CJsonValue *)NULL)), err)) << err;
	ASSERT_TRUE(patch.setNodeExtrasMembers(3, TMembers(1, std::make_pair(std::string("n"), (const CJsonValue *)&number)), err)) << err;
	EXPECT_FALSE(patch.setNodeExtrasMembers(0, TMembers(), err)) << "a node is edited once in a patch";
	EXPECT_FALSE(patch.setNodeExtrasMembers(4, TMembers(), err));
	ASSERT_TRUE(patch.apply(out, err)) << err;
	EXPECT_EQ("{\"asset\":{\"version\":\"2.0\"},\"nodes\":[{\"name\":\"A\",\"mesh\":0,\"extras\":{\"nel_props\":{\"instance.dont_export\":true}}},"
	          "{\"name\":\"B\",\"extras\":{\"other\":1,\"nel_props\":{\"instance.dont_export\":true}}},{\"name\":\"C\"},{\"extras\":{\"n\":3}},7]}",
	    out);
	// the way back: the bytes from before for A and C's neighbours, the value replaced in place
	NLGLTF::CGltfExtrasPatch back;
	ASSERT_TRUE(back.init(out, err)) << err;
	ASSERT_TRUE(back.setNodeExtrasMembers(0, TMembers(1, std::make_pair(std::string("nel_props"), (const CJsonValue *)NULL)), err)) << err;
	ASSERT_TRUE(back.setNodeExtrasMembers(1, TMembers(1, std::make_pair(std::string("nel_props"), (const CJsonValue *)&number)), err)) << err;
	ASSERT_TRUE(back.setNodeExtrasMembers(3, TMembers(1, std::make_pair(std::string("n"), (const CJsonValue *)NULL)), err)) << err;
	std::string again;
	ASSERT_TRUE(back.apply(again, err)) << err;
	EXPECT_EQ("{\"asset\":{\"version\":\"2.0\"},\"nodes\":[{\"name\":\"A\",\"mesh\":0},{\"name\":\"B\",\"extras\":{\"other\":1,\"nel_props\":3}},{\"name\":\"C\"},{},7]}", again);

	// a file laid out over lines: what is added follows its layout
	const std::string pretty = "{\r\n  \"nodes\": [\r\n    {\r\n      \"name\": \"A\",\r\n      \"extras\": {\r\n        \"other\": 1\r\n      }\r\n    }\r\n  ]\r\n}\r\n";
	NLGLTF::CGltfExtrasPatch lines;
	ASSERT_TRUE(lines.init(pretty, err)) << err;
	ASSERT_TRUE(lines.setNodeExtrasMembers(0, TMembers(1, std::make_pair(std::string("nel_props"), (const CJsonValue *)&props)), err)) << err;
	ASSERT_TRUE(lines.apply(out, err)) << err;
	EXPECT_EQ("{\r\n  \"nodes\": [\r\n    {\r\n      \"name\": \"A\",\r\n      \"extras\": {\r\n        \"other\": 1,\r\n        \"nel_props\": {\r\n          "
	          "\"instance.dont_export\": true\r\n        }\r\n      }\r\n    }\r\n  ]\r\n}\r\n",
	    out);
	NLGLTF::CGltfExtrasPatch undone;
	ASSERT_TRUE(undone.init(out, err)) << err;
	ASSERT_TRUE(undone.setNodeExtrasMembers(0, TMembers(1, std::make_pair(std::string("nel_props"), (const CJsonValue *)NULL)), err)) << err;
	ASSERT_TRUE(undone.apply(again, err)) << err;
	EXPECT_EQ(pretty, again);

	// what cannot be edited is said: the nodes of another type, an extras of another tool, a member given twice
	NLGLTF::CGltfExtrasPatch odd;
	ASSERT_TRUE(odd.init("{\"nodes\":[{\"extras\":5},{\"extras\":{\"a\":1,\"a\":2}}]}", err)) << err;
	EXPECT_FALSE(odd.nodeProblem(0).empty());
	EXPECT_FALSE(odd.setNodeExtrasMembers(0, TMembers(1, std::make_pair(std::string("a"), (const CJsonValue *)&number)), err));
	EXPECT_FALSE(odd.setNodeExtrasMembers(1, TMembers(1, std::make_pair(std::string("a"), (const CJsonValue *)&number)), err));
	EXPECT_NE(std::string::npos, err.find("more than once")) << err;
	NLGLTF::CGltfExtrasPatch noArray;
	ASSERT_TRUE(noArray.init("{\"nodes\":{}}", err)) << err;
	EXPECT_FALSE(noArray.nodesProblem().empty());
	EXPECT_FALSE(noArray.setNodeExtrasMembers(0, TMembers(), err));
}

// A writer of edits into a file keeps the members of the properties it does not know as they are written, every byte: a
// number a float does not hold and one beyond the range of a float stay as they are, where the writer of values gives
// them at the precision of a float
TEST(CUTNelGltfNodeProps, AWriterIntoAFileKeepsTheTextOfWhatItDoesNotKnow)
{
	using namespace NLSCENEPROPS;
	// what the node stores after the edits: Dist Max 150, MRM steps 7 (in the place of a text that is no value of the row),
	// Don't export taken out
	class CSource : public INodePropSource
	{
	public:
		virtual bool stored(TNodeProp prop, CPropValue &value) const
		{
			if (prop == LodDistMax)
				value = CPropValue::fromFloat(150.f);
			else if (prop == MrmSteps)
				value = CPropValue::fromInt(7);
			else
				return false;
			return true;
		}
	} source;
	class CNothing : public INodePropSource
	{
	public:
		virtual bool stored(TNodeProp, CPropValue &) const { return false; }
	} nothing;
	typedef std::vector<std::pair<std::string, const CJsonValue *>> TMembers;
	const std::string compact = "{\"nodes\":[{\"name\":\"A\",\"extras\":{\"nel_props\":{\"later.row\": 0.1,\"lod.dist_max\":80.0,\"big\" :1e39,"
	                            "\"mrm.steps\":\"many\",\"instance.dont_export\":true},\"other\":1}}]}";
	CJsonValue root;
	ASSERT_TRUE(root.parse(compact));
	const CJsonValue *extras = root.get("nodes")->at(0)->get("extras");
	std::vector<std::string> kept;
	NLGLTF::keptNodePropsMembers(source, extras, kept);
	ASSERT_EQ(2u, kept.size());
	EXPECT_EQ("later.row", kept[0]);
	EXPECT_EQ("big", kept[1]);
	// the writer of values
	CJsonValue values(CJsonValue::Object);
	EXPECT_EQ(4u, NLGLTF::writeEditedNodeProps(source, extras, values));
	std::string text;
	values.write(text);
	EXPECT_EQ("{\"nel_props\":{\"lod.dist_max\":150.0,\"mrm.steps\":7,\"later.row\":0.100000001,\"big\":0.0}}", text);
	// the patch: the properties stored, then the members kept by their text
	CJsonValue props(CJsonValue::Object);
	NLGLTF::writeNodeProps(source, props, NLGLTF::NodePropsMember);
	std::string err, out;
	NLGLTF::CGltfExtrasPatch patch;
	ASSERT_TRUE(patch.init(compact, err)) << err;
	ASSERT_TRUE(patch.setNodeExtrasMembers(0, TMembers(1, std::make_pair(std::string(NLGLTF::NodePropsMember), props.get(NLGLTF::NodePropsMember))),
	    NLGLTF::NodePropsMember, kept, err))
	    << err;
	ASSERT_TRUE(patch.apply(out, err)) << err;
	EXPECT_EQ("{\"nodes\":[{\"name\":\"A\",\"extras\":{\"nel_props\":{\"lod.dist_max\":150.0,\"mrm.steps\":7,\"later.row\": 0.1,\"big\" :1e39},\"other\":1}}]}", out);
	// a node that stores no row: the members kept are its properties (the text of no value of its row among them)
	std::vector<std::string> alone;
	NLGLTF::keptNodePropsMembers(nothing, extras, alone);
	ASSERT_EQ(3u, alone.size());
	EXPECT_EQ("mrm.steps", alone[2]);
	CJsonValue none(CJsonValue::Object);
	NLGLTF::CGltfExtrasPatch empty;
	ASSERT_TRUE(empty.init(compact, err)) << err;
	ASSERT_TRUE(empty.setNodeExtrasMembers(0, TMembers(1, std::make_pair(std::string(NLGLTF::NodePropsMember), (const CJsonValue *)&none)), NLGLTF::NodePropsMember, alone, err))
	    << err;
	ASSERT_TRUE(empty.apply(out, err)) << err;
	EXPECT_EQ("{\"nodes\":[{\"name\":\"A\",\"extras\":{\"nel_props\":{\"later.row\": 0.1,\"big\" :1e39,\"mrm.steps\":\"many\"},\"other\":1}}]}", out);

	// a file laid out over lines: the members kept on lines of their own after the others
	const std::string pretty = "{\r\n  \"nodes\": [\r\n    {\r\n      \"name\": \"A\",\r\n      \"extras\": {\r\n        \"nel_props\": {\r\n          \"later.row\": "
	                           "0.1,\r\n          \"lod.dist_max\": 80.0\r\n        }\r\n      }\r\n    }\r\n  ]\r\n}\r\n";
	ASSERT_TRUE(root.parse(pretty));
	NLGLTF::keptNodePropsMembers(source, root.get("nodes")->at(0)->get("extras"), kept);
	ASSERT_EQ(1u, kept.size());
	NLGLTF::CGltfExtrasPatch lines;
	ASSERT_TRUE(lines.init(pretty, err)) << err;
	ASSERT_TRUE(lines.setNodeExtrasMembers(0, TMembers(1, std::make_pair(std::string(NLGLTF::NodePropsMember), props.get(NLGLTF::NodePropsMember))),
	    NLGLTF::NodePropsMember, kept, err))
	    << err;
	ASSERT_TRUE(lines.apply(out, err)) << err;
	EXPECT_EQ("{\r\n  \"nodes\": [\r\n    {\r\n      \"name\": \"A\",\r\n      \"extras\": {\r\n        \"nel_props\": {\r\n          \"lod.dist_max\": 150.0,\r\n"
	          "          \"mrm.steps\": 7,\r\n          \"later.row\": 0.1\r\n        }\r\n      }\r\n    }\r\n  ]\r\n}\r\n",
	    out);

	// what cannot be kept is said, and nothing is edited: a member the object has not, one the new value has too, an object
	// the extras have not
	NLGLTF::CGltfExtrasPatch refused;
	ASSERT_TRUE(refused.init(compact, err)) << err;
	const TMembers members(1, std::make_pair(std::string(NLGLTF::NodePropsMember), props.get(NLGLTF::NodePropsMember)));
	EXPECT_FALSE(refused.setNodeExtrasMembers(0, members, NLGLTF::NodePropsMember, std::vector<std::string>(1, "absent"), err));
	EXPECT_NE(std::string::npos, err.find("the object has no such member")) << err;
	EXPECT_FALSE(refused.setNodeExtrasMembers(0, members, NLGLTF::NodePropsMember, std::vector<std::string>(1, "lod.dist_max"), err));
	EXPECT_NE(std::string::npos, err.find("the new value has it too")) << err;
	EXPECT_FALSE(refused.setNodeExtrasMembers(0, members, "nel_absent", std::vector<std::string>(1, "later.row"), err));
	EXPECT_TRUE(refused.edits().empty());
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
