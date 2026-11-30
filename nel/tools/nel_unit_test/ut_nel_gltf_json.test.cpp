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
#include <string>
#include <vector>

#include <nel/3d/shape.h>

#include "../3d/mesh_utils/mesh_utils.h"
#include "../3d/nel_gltf/gltf_json_patch.h"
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

/* end of file */
