/**
 * \file ut_nel_gltf_patch.test.cpp
 * \brief Surgical edits of the material extras of a glTF (NLGLTF::CGltfExtrasPatch): generated
 * documents of random layout, .glb containers, files written by the .max converter.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The property tests generate glTF-shaped JSON with random formatting (pretty with several indent
 * units and line ends, compact with several separators, whitespace anywhere between tokens), strings
 * with every escape, numbers in every form, then edit the extras of some materials. The result must
 * parse with the real JSON parser, equal the original everywhere outside the edited extras, keep
 * every byte outside the replaced spans and the foreign members of an edited extras byte for byte,
 * and give the same bytes when the same edit is made again on it.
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
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>
#include <vector>

#include <nel/misc/common.h>
#include <nel/misc/mem_stream.h>
#include <nel/misc/path.h>
#include <nel/3d/material.h>
#include <nel/3d/register_3d.h>

#include "../../nel_gltf/gltf_json_patch.h"
#include "../../nel_gltf/gltf_material.h"
#include "../../nel_gltf/json_value.h"

using NLGLTF::CGltfExtrasPatch;
using NLGLTF::CJsonValue;

namespace {

std::string written(const CJsonValue &v)
{
	std::string out;
	v.write(out);
	return out;
}

/// The members of an object as (key, compact value) pairs, in order.
std::vector<std::pair<std::string, std::string>> membersOf(const CJsonValue *object, bool nel, bool foreign)
{
	std::vector<std::pair<std::string, std::string>> out;
	if (!object || !object->isObject())
		return out;
	for (size_t i = 0; i < object->members().size(); ++i)
	{
		const std::string &key = object->members()[i].first;
		const bool isNel = key.compare(0, 4, "nel_") == 0;
		if ((isNel && nel) || (!isNel && foreign))
			out.push_back(std::make_pair(key, written(*object->members()[i].second)));
	}
	return out;
}

// ---------------------------------------------------------------------------------------------
// A random glTF-shaped document, written with a random layout

class CGenerator
{
public:
	explicit CGenerator(uint32 seed)
	    : m_Rng(seed)
	{
		const int layout = pick(5);
		m_Pretty = layout < 3;
		m_Messy = layout == 4;
		static const char *s_Indents[] = { "  ", "    ", "\t", " " };
		m_Indent = s_Indents[pick(4)];
		m_LineEnd = pick(2) ? "\r\n" : "\n";
		static const char *s_KeySeps[] = { ":", ": ", " : " };
		static const char *s_ItemSeps[] = { ",", ", " };
		m_KeySep = s_KeySeps[pick(3)];
		m_ItemSep = s_ItemSeps[pick(2)];
	}

	int pick(int n) { return (int)(m_Rng() % (uint32)n); }
	bool chance(int percent) { return pick(100) < percent; }

	/// Whitespace a messy layout puts between tokens.
	std::string ws()
	{
		if (!m_Messy || chance(50))
			return std::string();
		static const char *s_Ws[] = { " ", "\t", "\n", "\r\n", "  \n\t", "\r" };
		return s_Ws[pick(6)];
	}

	std::string randomKey()
	{
		static const char *s_Keys[] = { "alpha", "beta", "x", "name2", "custom", "blender_prop", "\\u0041ttr", "k\\\"q", "uni\xc3\xa9", "\\ud83d\\ude00" };
		return s_Keys[pick(10)];
	}

	std::string randomString()
	{
		static const char *s_Parts[] = { "a", "B", "\\n", "\\t", "\\\"", "\\\\", "\\/", "\\u00e9", "\\uD83D\\uDE00", "\xc3\xa9", " ", "0", "\\b\\f\\r" };
		std::string s = "\"";
		const int n = pick(6);
		for (int i = 0; i < n; ++i)
			s += s_Parts[pick(13)];
		return s + "\"";
	}

	std::string randomNumber()
	{
		static const char *s_Numbers[] = { "0", "-0", "1", "-17", "3.5", "-0.25", "1e3", "1E+2", "2.5e-3", "123456789012", "0.100000001", "1.0", "-1.5E-7",
			"9007199254740993", "18446744073709551616" };
		return s_Numbers[pick(15)];
	}

	std::string randomScalar()
	{
		switch (pick(5))
		{
		case 0: return randomNumber();
		case 1: return randomString();
		case 2: return chance(50) ? "true" : "false";
		case 3: return "null";
		default: return randomNumber();
		}
	}

	std::string randomValue(int depth, const std::string &indent)
	{
		if (depth > 2 || chance(55))
			return randomScalar();
		if (chance(50))
		{
			std::vector<std::string> elements;
			const int n = pick(4);
			for (int i = 0; i < n; ++i)
				elements.push_back(randomValue(depth + 1, indent + m_Indent));
			return array(elements, indent);
		}
		std::vector<std::pair<std::string, std::string>> members;
		const int n = pick(4);
		for (int i = 0; i < n; ++i)
			members.push_back(std::make_pair(randomKey() + NLMISC::toString("%d", i), randomValue(depth + 1, indent + m_Indent)));
		return object(members, indent);
	}

	std::string object(const std::vector<std::pair<std::string, std::string>> &members, const std::string &indent)
	{
		if (members.empty())
			return "{" + ws() + "}";
		std::string out = "{";
		for (size_t i = 0; i < members.size(); ++i)
		{
			if (i)
				out += ws() + (m_Pretty ? std::string(",") : m_ItemSep);
			if (m_Pretty)
				out += m_LineEnd + indent + m_Indent;
			out += ws() + "\"" + members[i].first + "\"" + ws() + m_KeySep + ws() + members[i].second;
		}
		if (m_Pretty)
			out += m_LineEnd + indent;
		return out + ws() + "}";
	}

	std::string array(const std::vector<std::string> &elements, const std::string &indent)
	{
		if (elements.empty())
			return "[" + ws() + "]";
		std::string out = "[";
		for (size_t i = 0; i < elements.size(); ++i)
		{
			if (i)
				out += ws() + (m_Pretty ? std::string(",") : m_ItemSep);
			if (m_Pretty)
				out += m_LineEnd + indent + m_Indent;
			out += ws() + elements[i];
		}
		if (m_Pretty)
			out += m_LineEnd + indent;
		return out + ws() + "]";
	}

	std::string extras(const std::string &indent)
	{
		std::vector<std::pair<std::string, std::string>> members;
		const int n = pick(6);
		for (int i = 0; i < n; ++i)
		{
			if (chance(50))
				members.push_back(std::make_pair(NLMISC::toString("nel_key%d", i), randomValue(1, indent + m_Indent)));
			else
				members.push_back(std::make_pair(randomKey() + NLMISC::toString("%d", i), randomValue(1, indent + m_Indent)));
		}
		return object(members, indent);
	}

	std::string material(const std::string &indent)
	{
		if (chance(4))
			return randomScalar(); // not an object: refused by the patch
		std::vector<std::pair<std::string, std::string>> members;
		const std::string inner = indent + m_Indent;
		if (chance(80))
			members.push_back(std::make_pair("name", randomString()));
		if (chance(50))
		{
			std::vector<std::pair<std::string, std::string>> pbr;
			std::vector<std::string> factor;
			for (int i = 0; i < 4; ++i)
				factor.push_back(randomNumber());
			pbr.push_back(std::make_pair("baseColorFactor", array(factor, inner + m_Indent)));
			pbr.push_back(std::make_pair("metallicFactor", randomNumber()));
			members.push_back(std::make_pair("pbrMetallicRoughness", object(pbr, inner)));
		}
		if (chance(60))
			members.push_back(std::make_pair("extras", extras(inner)));
		if (chance(40))
			members.push_back(std::make_pair("doubleSided", "true"));
		if (chance(30))
			members.push_back(std::make_pair(randomKey(), randomValue(1, inner)));
		// the members in a random order
		for (size_t i = members.size(); i > 1; --i)
			std::swap(members[i - 1], members[(size_t)pick((int)i)]);
		return object(members, indent);
	}

	std::string document()
	{
		std::vector<std::pair<std::string, std::string>> root;
		const std::string inner = m_Indent;
		root.push_back(std::make_pair("asset", object(std::vector<std::pair<std::string, std::string>>(1, std::make_pair("version", "\"2.0\"")), inner)));
		if (chance(70))
		{
			std::vector<std::string> materials;
			const int n = pick(7);
			for (int i = 0; i < n; ++i)
				materials.push_back(material(inner + m_Indent));
			root.push_back(std::make_pair("materials", array(materials, inner)));
		}
		const int foreign = pick(4);
		for (int i = 0; i < foreign; ++i)
			root.push_back(std::make_pair(randomKey() + NLMISC::toString("r%d", i), randomValue(0, inner)));
		for (size_t i = root.size(); i > 1; --i)
			std::swap(root[i - 1], root[(size_t)pick((int)i)]);
		return ws() + object(root, std::string()) + ws() + (chance(30) ? m_LineEnd : std::string());
	}

	/// NeL members to write: a few keys of every kind of value.
	void nelMembers(CJsonValue &out)
	{
		out.parse("{}");
		const int n = pick(5);
		for (int i = 0; i < n; ++i)
		{
			const std::string key = NLMISC::toString("nel_new%d", i);
			switch (pick(6))
			{
			case 0: out.setInt(key.c_str(), (sint64)pick(100000) - 500); break;
			case 1: out.setDouble(key.c_str(), (double)pick(1000) / 7.0); break;
			case 2: out.setString(key.c_str(), "f\xc3\xa9\"\\/\n"); break;
			case 3: out.setBool(key.c_str(), chance(50)); break;
			case 4: {
				CJsonValue *a = out.setArray(key.c_str());
				a->pushInt(1);
				a->pushDouble(0.5);
				a->pushString("x");
				break;
			}
			default: {
				CJsonValue *o = out.setObject(key.c_str());
				o->setInt("version", 15);
				o->setObject("tTexture_1")->setString("kind", "bitmap");
				o->setArray("empty");
				break;
			}
			}
		}
	}

private:
	std::mt19937 m_Rng;
	bool m_Pretty;
	bool m_Messy;
	std::string m_Indent;
	std::string m_LineEnd;
	std::string m_KeySep;
	std::string m_ItemSep;
};

/// What the edits may change for one material: the bytes of its extras value, or of the whole material
/// object when its extras member is added or removed.
void expectEditsConfined(const CGltfExtrasPatch &patch, const std::vector<int> &operation, const std::string &context)
{
	for (size_t i = 0; i < patch.edits().size(); ++i)
	{
		const CGltfExtrasPatch::SEdit &e = patch.edits()[i];
		ASSERT_LT(e.Material, patch.numMaterials()) << context;
		ASSERT_NE(0, operation[e.Material]) << context << ": an edit of a material that was not edited";
		const NLGLTF::SGltfMaterialSpan &m = patch.material(e.Material);
		EXPECT_GE(e.Begin, m.Object.Begin) << context;
		EXPECT_LE(e.End, m.Object.End) << context;
		if (m.Extras >= 0 && e.Begin >= m.Object.Members[m.Extras].ValueBegin)
			EXPECT_LE(e.End, m.Object.Members[m.Extras].ValueEnd) << context;
	}
}

/// The bytes outside the edits are the original ones, in order.
void expectBytesOutsideEdits(const CGltfExtrasPatch &patch, const std::string &result, const std::string &context)
{
	const std::string &original = patch.json();
	size_t inOriginal = 0, inResult = 0;
	for (size_t i = 0; i < patch.edits().size(); ++i)
	{
		const CGltfExtrasPatch::SEdit &e = patch.edits()[i];
		const size_t length = e.Begin - inOriginal;
		ASSERT_LE(inResult + length, result.size()) << context;
		ASSERT_EQ(original.substr(inOriginal, length), result.substr(inResult, length)) << context << " before edit " << i;
		inResult += length;
		ASSERT_EQ(e.Text, result.substr(inResult, e.Text.size())) << context;
		inResult += e.Text.size();
		inOriginal = e.End;
	}
	ASSERT_EQ(original.substr(inOriginal), result.substr(inResult)) << context << " after the last edit";
}

std::vector<uint8> serialBytes(const NL3D::CMaterial &material)
{
	static bool s_Registered = false;
	if (!s_Registered)
	{
		NL3D::registerSerial3d();
		s_Registered = true;
	}
	NLMISC::CMemStream ms(false);
	NL3D::CMaterial copy = material;
	copy.serial(ms);
	return std::vector<uint8>(ms.buffer(), ms.buffer() + ms.length());
}

std::string fileBytes(const std::string &path)
{
	std::string out;
	FILE *f = NLMISC::nlfopen(path, "rb");
	if (!f)
		return out;
	char buffer[65536];
	size_t n;
	while ((n = fread(buffer, 1, sizeof(buffer), f)) > 0)
		out.append(buffer, n);
	fclose(f);
	return out;
}

void putU32(std::string &s, uint32 v)
{
	for (int i = 0; i < 4; ++i)
		s += (char)((v >> (8 * i)) & 0xff);
}

uint32 getU32(const std::string &s, size_t at)
{
	return (uint32)(uint8)s[at] | ((uint32)(uint8)s[at + 1] << 8) | ((uint32)(uint8)s[at + 2] << 16) | ((uint32)(uint8)s[at + 3] << 24);
}

/// A .glb of a JSON text and chunks after it (type, data; data padded with zeros).
std::string glb(const std::string &json, const std::vector<std::pair<uint32, std::string>> &chunks)
{
	std::string text = json;
	while (text.size() % 4)
		text += ' ';
	std::string body;
	putU32(body, (uint32)text.size());
	putU32(body, 0x4E4F534A);
	body += text;
	for (size_t i = 0; i < chunks.size(); ++i)
	{
		std::string data = chunks[i].second;
		while (data.size() % 4)
			data += '\0';
		putU32(body, (uint32)data.size());
		putU32(body, chunks[i].first);
		body += data;
	}
	std::string out = "glTF";
	putU32(out, 2);
	putU32(out, (uint32)(12 + body.size()));
	return out + body;
}

} // namespace

TEST(NelGltfPatch, GeneratedDocuments)
{
	uint documents = 0, edited = 0, refused = 0;
	for (uint32 seed = 1; seed <= 4000; ++seed)
	{
		CGenerator gen(seed);
		const std::string text = gen.document();
		const std::string context = NLMISC::toString("seed %u", seed);
		CJsonValue original;
		std::string err;
		ASSERT_TRUE(original.parse(text, &err)) << context << ": the generator wrote invalid JSON: " << err << "\n"
		                                        << text;

		CGltfExtrasPatch patch;
		ASSERT_TRUE(patch.init(text, err)) << context << ": " << err << "\n"
		                                   << text;
		++documents;
		const CJsonValue *originalMaterials = original.get("materials");
		ASSERT_EQ(originalMaterials ? originalMaterials->size() : 0u, (size_t)patch.numMaterials()) << context;

		// 0: not edited, 1: setExtras, 2: setNelKeys
		std::vector<int> operation(patch.numMaterials(), 0);
		std::vector<CJsonValue *> given(patch.numMaterials(), (CJsonValue *)nullptr);
		for (uint i = 0; i < patch.numMaterials(); ++i)
		{
			if (gen.chance(40))
				continue;
			const int op = gen.chance(30) ? 1 : 2;
			CJsonValue *value = new CJsonValue();
			gen.nelMembers(*value);
			if (op == 1 && gen.chance(50))
				value->setString("foreign_given", "kept");
			const bool ok = op == 1 ? patch.setExtras(i, *value, err) : patch.setNelKeys(i, *value, err);
			if (!ok)
			{
				// only a material that is not an object is refused here
				EXPECT_FALSE(patch.material(i).IsObject) << context << ": " << err;
				++refused;
				delete value;
				continue;
			}
			operation[i] = op;
			given[i] = value;
			++edited;
		}
		std::string result;
		ASSERT_TRUE(patch.applyText(result, err)) << context << ": " << err;
		expectBytesOutsideEdits(patch, result, context);
		expectEditsConfined(patch, operation, context);

		CJsonValue after;
		ASSERT_TRUE(after.parse(result, &err)) << context << ": " << err << "\n"
		                                       << result;
		// everything outside the materials is as it was
		ASSERT_EQ(original.members().size(), after.members().size()) << context;
		for (size_t r = 0; r < original.members().size(); ++r)
		{
			EXPECT_EQ(original.members()[r].first, after.members()[r].first) << context;
			if (original.members()[r].first != "materials")
				EXPECT_EQ(written(*original.members()[r].second), written(*after.members()[r].second)) << context;
		}
		const CJsonValue *afterMaterials = after.get("materials");
		for (uint i = 0; i < patch.numMaterials(); ++i)
		{
			const CJsonValue *was = originalMaterials->at(i);
			const CJsonValue *now = afterMaterials->at(i);
			if (!operation[i])
			{
				EXPECT_EQ(written(*was), written(*now)) << context << " material " << i;
				continue;
			}
			// the members other than extras, as they were
			std::vector<std::pair<std::string, std::string>> wasOther, nowOther;
			for (size_t k = 0; k < was->members().size(); ++k)
				if (was->members()[k].first != "extras")
					wasOther.push_back(std::make_pair(was->members()[k].first, written(*was->members()[k].second)));
			for (size_t k = 0; k < now->members().size(); ++k)
				if (now->members()[k].first != "extras")
					nowOther.push_back(std::make_pair(now->members()[k].first, written(*now->members()[k].second)));
			EXPECT_EQ(wasOther, nowOther) << context << " material " << i;
			const CJsonValue *extras = now->get("extras");
			if (operation[i] == 1)
			{
				ASSERT_TRUE(extras) << context;
				EXPECT_EQ(written(*given[i]), written(*extras)) << context << " material " << i;
				continue;
			}
			// the foreign members stay in their order, the NeL ones are the given ones
			const std::vector<std::pair<std::string, std::string>> foreign = membersOf(was->get("extras"), false, true);
			const std::vector<std::pair<std::string, std::string>> nel = membersOf(given[i], true, false);
			if (foreign.empty() && nel.empty())
			{
				// extras that held NeL keys only go; an extras without any stays as it was
				if (membersOf(was->get("extras"), true, false).empty())
					EXPECT_EQ(was->get("extras") ? written(*was->get("extras")) : std::string(), extras ? written(*extras) : std::string()) << context;
				else
					EXPECT_FALSE(extras) << context << " material " << i << ": an extras with nothing left goes";
				continue;
			}
			ASSERT_TRUE(extras) << context;
			EXPECT_EQ(foreign, membersOf(extras, false, true)) << context << " material " << i;
			EXPECT_EQ(nel, membersOf(extras, true, false)) << context << " material " << i;
			// the foreign members byte for byte
			const NLGLTF::SGltfMaterialSpan &span = patch.material(i);
			for (size_t k = 0; span.ExtrasIsObject && k < span.ExtrasObject.Members.size(); ++k)
			{
				const NLGLTF::SJsonMemberSpan &member = span.ExtrasObject.Members[k];
				if (member.Key.compare(0, 4, "nel_") == 0)
					continue;
				const std::string bytes = text.substr(member.KeyBegin, member.ValueEnd - member.KeyBegin);
				EXPECT_NE(std::string::npos, result.find(bytes)) << context << " material " << i << ": " << bytes;
			}
		}

		// the result reads again, and the same NeL keys written again give the same bytes
		CGltfExtrasPatch again;
		ASSERT_TRUE(again.init(result, err)) << context << ": " << err << "\n"
		                                     << result;
		ASSERT_EQ(patch.numMaterials(), again.numMaterials());
		for (uint i = 0; i < again.numMaterials(); ++i)
			if (operation[i] == 2)
				ASSERT_TRUE(again.setNelKeys(i, *given[i], err)) << context << ": " << err;
		std::string twice;
		ASSERT_TRUE(again.applyText(twice, err)) << context << ": " << err;
		EXPECT_EQ(result, twice) << context;

		for (size_t i = 0; i < given.size(); ++i)
			delete given[i];
	}
	EXPECT_EQ(4000u, documents);
	EXPECT_GT(edited, 3000u);
	EXPECT_GT(refused, 0u);
}

TEST(NelGltfPatch, LayoutOfWhatIsInserted)
{
	CJsonValue keys(CJsonValue::Object);
	keys.setInt("nel_mtl", 1);
	keys.setDouble("nel_zbias", 0.0);
	std::string err, out;

	// pretty, two spaces, CRLF: the inserted extras member and its members follow
	const std::string pretty = "{\r\n  \"asset\": {\r\n    \"version\": \"2.0\"\r\n  },\r\n  \"materials\": [\r\n    {\r\n      \"name\": \"A\"\r\n    }\r\n  ]\r\n}\r\n";
	CGltfExtrasPatch a;
	ASSERT_TRUE(a.init(pretty, err)) << err;
	EXPECT_TRUE(a.style().Pretty);
	EXPECT_EQ("\r\n", a.style().LineEnd);
	EXPECT_EQ("  ", a.style().Indent);
	EXPECT_EQ(": ", a.style().KeySeparator);
	ASSERT_TRUE(a.setNelKeys(0, keys, err)) << err;
	ASSERT_TRUE(a.apply(out, err)) << err;
	EXPECT_EQ("{\r\n  \"asset\": {\r\n    \"version\": \"2.0\"\r\n  },\r\n  \"materials\": [\r\n    {\r\n      \"name\": \"A\",\r\n      \"extras\": {\r\n"
	          "        \"nel_mtl\": 1,\r\n        \"nel_zbias\": 0.0\r\n      }\r\n    }\r\n  ]\r\n}\r\n",
	    out);

	// compact with the separators of the .max converter
	const std::string compact = "{\"asset\": {\"version\": \"2.0\"}, \"materials\": [{\"name\": \"A\", \"extras\": {\"nel_mtl\": 1, \"nel_flags\": 4}}, {}]}";
	CGltfExtrasPatch b;
	ASSERT_TRUE(b.init(compact, err)) << err;
	EXPECT_FALSE(b.style().Pretty);
	EXPECT_EQ(", ", b.style().ItemSeparator);
	ASSERT_TRUE(b.setNelKeys(0, keys, err)) << err;
	ASSERT_TRUE(b.setNelKeys(1, keys, err)) << err;
	ASSERT_TRUE(b.apply(out, err)) << err;
	EXPECT_EQ("{\"asset\": {\"version\": \"2.0\"}, \"materials\": [{\"name\": \"A\", \"extras\": {\"nel_mtl\": 1, \"nel_zbias\": 0.0}}, "
	          "{\"extras\": {\"nel_mtl\": 1, \"nel_zbias\": 0.0}}]}",
	    out);

	// the NeL keys go, the foreign ones stay byte for byte; nothing left: the extras member goes
	const std::string mixed = "{\"materials\":[{\"extras\":{\"nel_a\":1,\"blender\" :  1.50,\"nel_b\":[2]}},{\"name\":\"B\",\"extras\":{\"nel_a\":1}}]}";
	CGltfExtrasPatch c;
	ASSERT_TRUE(c.init(mixed, err)) << err;
	ASSERT_TRUE(c.setNelKeys(0, CJsonValue(CJsonValue::Object), err)) << err;
	ASSERT_TRUE(c.setNelKeys(1, CJsonValue(CJsonValue::Object), err)) << err;
	ASSERT_TRUE(c.apply(out, err)) << err;
	EXPECT_EQ("{\"materials\":[{\"extras\":{\"blender\" :  1.50}},{\"name\":\"B\"}]}", out);
	// and back: the keys are added after the foreign ones
	CGltfExtrasPatch d;
	ASSERT_TRUE(d.init(out, err)) << err;
	ASSERT_TRUE(d.setNelKeys(0, keys, err)) << err;
	ASSERT_TRUE(d.apply(out, err)) << err;
	EXPECT_EQ("{\"materials\":[{\"extras\":{\"blender\" :  1.50,\"nel_mtl\":1,\"nel_zbias\":0.0}},{\"name\":\"B\"}]}", out);

	// the only member of a material goes: an empty object stays
	CGltfExtrasPatch e;
	ASSERT_TRUE(e.init("{\"materials\":[{ \"extras\" : {\"nel_a\":1} }]}", err)) << err;
	ASSERT_TRUE(e.setNelKeys(0, CJsonValue(CJsonValue::Object), err)) << err;
	ASSERT_TRUE(e.apply(out, err)) << err;
	EXPECT_EQ("{\"materials\":[{}]}", out);
}

TEST(NelGltfPatch, RefusedInput)
{
	CGltfExtrasPatch patch;
	std::string err;
	struct SCase
	{
		const char *Text;
		const char *Reason;
	};
	const SCase cases[] = {
		{ "\xef\xbb\xbf{\"asset\":{}}", "byte order mark" },
		{ "[1]", "is not an object" },
		{ "{\"a\":1} x", "Data follows" },
		{ "{\"a\":\"x\ty\"}", "control character" },
		{ "{\"a\":\"\\q\"}", "unknown escape" },
		{ "{\"a\":01}", "bad number" },
		{ "{\"a\":[1,]}", "unexpected character" },
		{ "{\"materials\":{}}", "not an array" },
		{ "{\"materials\":[],\"materials\":[]}", "more than once" },
		{ "{\"a\":\"\\u12\"}", "four hex digits" },
	};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
	{
		EXPECT_FALSE(patch.init(cases[i].Text, err)) << cases[i].Text;
		EXPECT_NE(std::string::npos, err.find(cases[i].Reason)) << cases[i].Text << ": " << err;
	}
	// where: line and column
	EXPECT_FALSE(patch.init("{\n  \"a\": tru\n}", err));
	EXPECT_NE(std::string::npos, err.find("line 2, column 8")) << err;

	// materials that cannot be edited, each with its reason
	ASSERT_TRUE(patch.init("{\"materials\":[5,{\"extras\":1},{\"extras\":{},\"extras\":{}}]}", err)) << err;
	CJsonValue keys(CJsonValue::Object);
	keys.setInt("nel_mtl", 1);
	EXPECT_FALSE(patch.setNelKeys(0, keys, err));
	EXPECT_NE(std::string::npos, err.find("is not an object")) << err;
	EXPECT_FALSE(patch.setNelKeys(1, keys, err));
	EXPECT_NE(std::string::npos, err.find("\"extras\" of material 1 of the glTF is not an object")) << err;
	EXPECT_FALSE(patch.setNelKeys(2, keys, err));
	EXPECT_NE(std::string::npos, err.find("more than once")) << err;
	EXPECT_FALSE(patch.setNelKeys(3, keys, err));
	EXPECT_NE(std::string::npos, err.find("there is no material 3")) << err;
	CJsonValue foreign(CJsonValue::Object);
	foreign.setInt("other", 1);
	ASSERT_TRUE(patch.init("{\"materials\":[{}]}", err)) << err;
	EXPECT_FALSE(patch.setNelKeys(0, foreign, err));
	EXPECT_NE(std::string::npos, err.find("does not start with nel_")) << err;
	ASSERT_TRUE(patch.setNelKeys(0, keys, err)) << err;
	EXPECT_FALSE(patch.setNelKeys(0, keys, err));
	EXPECT_NE(std::string::npos, err.find("edited twice")) << err;
}

TEST(NelGltfPatch, BinaryContainer)
{
	const std::string json = "{\"asset\":{\"version\":\"2.0\"},\"buffers\":[{\"byteLength\":7}],\"materials\":[{\"name\":\"M\"},{\"name\":\"N\",\"extras\":{\"x\":2}}]}";
	std::vector<std::pair<uint32, std::string>> chunks;
	chunks.push_back(std::make_pair(0x004E4942u, std::string("\x01\x02\x03\x00\xff\x20\x0a", 7)));
	chunks.push_back(std::make_pair(0x12345678u, std::string("future chunk")));
	const std::string file = glb(json, chunks);
	const size_t afterJson = 20 + ((json.size() + 3) & ~(size_t)3);

	for (uint variant = 0; variant < 4; ++variant)
	{
		CGltfExtrasPatch patch;
		std::string err;
		ASSERT_TRUE(patch.init(file, err)) << err;
		EXPECT_TRUE(patch.binary());
		ASSERT_EQ(2u, patch.numMaterials());
		CJsonValue keys(CJsonValue::Object);
		for (uint k = 0; k < variant * 3; ++k)
			keys.setInt(NLMISC::toString("nel_k%u", k).c_str(), k);
		ASSERT_TRUE(patch.setNelKeys(0, keys, err)) << err;
		ASSERT_TRUE(patch.setNelKeys(1, keys, err)) << err;
		std::string out, text;
		ASSERT_TRUE(patch.apply(out, err)) << err;
		ASSERT_TRUE(patch.applyText(text, err)) << err;
		// header, chunk length and padding, the chunks after the JSON as they were
		ASSERT_GE(out.size(), 20u);
		EXPECT_EQ(file.substr(0, 8), out.substr(0, 8));
		EXPECT_EQ(out.size(), (size_t)getU32(out, 8));
		const uint32 chunkLength = getU32(out, 12);
		EXPECT_EQ(0u, chunkLength % 4);
		EXPECT_EQ(0x4E4F534Au, getU32(out, 16));
		std::string chunk = out.substr(20, chunkLength);
		std::string trimmed = chunk;
		while (!trimmed.empty() && trimmed[trimmed.size() - 1] == ' ')
			trimmed.erase(trimmed.size() - 1);
		std::string textTrimmed = text;
		while (!textTrimmed.empty() && textTrimmed[textTrimmed.size() - 1] == ' ')
			textTrimmed.erase(textTrimmed.size() - 1);
		EXPECT_EQ(textTrimmed, trimmed);
		EXPECT_EQ(file.substr(afterJson), out.substr(20 + chunkLength));
		// the result reads again
		CGltfExtrasPatch again;
		ASSERT_TRUE(again.init(out, err)) << err;
		CJsonValue parsed;
		ASSERT_TRUE(parsed.parse(again.json(), &err)) << err;
		EXPECT_EQ(variant ? (sint64)1 : (sint64)-1, parsed.get("materials")->at(0)->get("extras") ? parsed.get("materials")->at(0)->get("extras")->getInt("nel_k1", 1) : -1);
	}

	// a null edit gives the file back byte for byte
	CGltfExtrasPatch patch;
	std::string err, out;
	ASSERT_TRUE(patch.init(file, err)) << err;
	ASSERT_TRUE(patch.setNelKeys(1, CJsonValue(CJsonValue::Object), err)) << err;
	EXPECT_TRUE(patch.edits().empty());
	ASSERT_TRUE(patch.apply(out, err)) << err;
	EXPECT_EQ(file, out);

	// containers that are refused, each with its reason
	struct SCase
	{
		std::string Bytes;
		const char *Reason;
	};
	std::string badVersion = file;
	badVersion[4] = 1;
	std::string badLength = file + "xxxx";
	std::string notJson = file;
	notJson[16] = 'X';
	std::string longChunk = file;
	longChunk[12] = (char)0xf0;
	longChunk[13] = (char)0xff;
	const std::string bom = glb("\xef\xbb\xbf{}", std::vector<std::pair<uint32, std::string>>());
	const SCase cases[] = {
		{ badVersion, "version 1" },
		{ badLength, "gives a length of" },
		{ notJson, "not JSON" },
		{ longChunk, "past the end" },
		{ std::string("glTF\x02\0\0\0", 8), "fewer than its header" },
		{ bom, "byte order mark" },
	};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
	{
		EXPECT_FALSE(patch.init(cases[i].Bytes, err)) << i;
		EXPECT_NE(std::string::npos, err.find(cases[i].Reason)) << i << ": " << err;
	}
}

TEST(NelGltfPatch, FilesOfTheMaxConverter)
{
	const char *dir = getenv("NEL_GLTF_SAMPLE_DIR");
	if (!dir || !*dir)
		GTEST_SKIP() << "NEL_GLTF_SAMPLE_DIR is not set (a folder of glTF files written by the .max converter)";
	std::vector<std::string> files;
	NLMISC::CPath::getPathContent(dir, true, false, true, files, nullptr, true);
	std::vector<std::string> gltf;
	for (size_t i = 0; i < files.size(); ++i)
		if (NLMISC::toLowerAscii(NLMISC::CFile::getExtension(files[i])) == "gltf")
			gltf.push_back(files[i]);
	ASSERT_FALSE(gltf.empty()) << dir;
	uint checked = 0;
	for (size_t f = 0; f < gltf.size(); f += std::max<size_t>(1, gltf.size() / 25))
	{
		const std::string bytes = fileBytes(gltf[f]);
		CGltfExtrasPatch patch;
		std::string err;
		ASSERT_TRUE(patch.init(bytes, err)) << gltf[f] << ": " << err;
		if (!patch.numMaterials())
			continue;
		// the last material: its diffuse changes, the built keys are written again with a script object
		const uint index = patch.numMaterials() - 1;
		const NLGLTF::SGltfMaterialSpan &span = patch.material(index);
		ASSERT_TRUE(span.ExtrasIsObject) << gltf[f];
		CJsonValue extras;
		ASSERT_TRUE(extras.parse(patch.json().substr(span.Object.Members[span.Extras].ValueBegin,
		                             span.Object.Members[span.Extras].ValueEnd - span.Object.Members[span.Extras].ValueBegin),
		    &err))
		    << err;
		NL3D::CMaterial material;
		ASSERT_TRUE(NLGLTF::materialFromExtras(extras, material, &err)) << gltf[f] << ": " << err;
		material.setDiffuse(NLMISC::CRGBA(12, 34, 56));
		CJsonValue keys(CJsonValue::Object);
		ASSERT_TRUE(NLGLTF::materialToExtras(material, keys, &err)) << err;
		keys.setObject("nel_material_script")->setInt("version", 15);
		ASSERT_TRUE(patch.setNelKeys(index, keys, err)) << err;
		std::string out;
		ASSERT_TRUE(patch.apply(out, err)) << err;
		// every byte outside the extras of the material is the file's
		const size_t begin = span.Object.Members[span.Extras].ValueBegin;
		const size_t end = span.Object.Members[span.Extras].ValueEnd;
		ASSERT_GE(out.size(), begin + (bytes.size() - end));
		EXPECT_EQ(0, out.compare(0, begin, bytes, 0, begin)) << gltf[f];
		EXPECT_EQ(0, out.compare(out.size() - (bytes.size() - end), bytes.size() - end, bytes, end, bytes.size() - end)) << gltf[f];
		// the edited material reads back as written, the others as they were
		CJsonValue before, after;
		ASSERT_TRUE(before.parse(bytes, &err)) << err;
		ASSERT_TRUE(after.parse(out, &err)) << gltf[f] << ": " << err;
		NL3D::CMaterial back;
		ASSERT_TRUE(NLGLTF::materialFromExtras(*after.get("materials")->at(index)->get("extras"), back, &err)) << err;
		EXPECT_EQ(serialBytes(material), serialBytes(back)) << gltf[f];
		for (uint i = 0; i < index; ++i)
			EXPECT_EQ(written(*before.get("materials")->at(i)), written(*after.get("materials")->at(i))) << gltf[f];
		EXPECT_EQ(written(*before.get("asset")), written(*after.get("asset"))) << gltf[f];
		++checked;
	}
	EXPECT_GT(checked, 5u);
}

/* end of file */
