/**
 * \file gltf_json_patch.cpp
 * \brief See gltf_json_patch.h.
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
#include "gltf_json_patch.h"

#include <algorithm>
#include <cstring>

#include <nel/misc/common.h>
#include <nel/misc/debug.h>

#include "json_value.h"

using NLMISC::toString;

namespace NLGLTF {

namespace {

const uint32 s_GlbMagic = 0x46546C67; // "glTF"
const uint32 s_ChunkJson = 0x4E4F534A; // "JSON"
const size_t s_GlbHeader = 12;
const size_t s_ChunkHeader = 8;
const int s_MaxDepth = 128;

uint32 readU32(const std::string &bytes, size_t at)
{
	return (uint32)(uint8)bytes[at] | ((uint32)(uint8)bytes[at + 1] << 8) | ((uint32)(uint8)bytes[at + 2] << 16) | ((uint32)(uint8)bytes[at + 3] << 24);
}

void writeU32(std::string &bytes, size_t at, uint32 value)
{
	bytes[at] = (char)(value & 0xff);
	bytes[at + 1] = (char)((value >> 8) & 0xff);
	bytes[at + 2] = (char)((value >> 16) & 0xff);
	bytes[at + 3] = (char)((value >> 24) & 0xff);
}

bool isWs(char c)
{
	return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

bool isNelKey(const std::string &key)
{
	return key.compare(0, 4, "nel_") == 0;
}

/// Line and column (from 1) of a position, for messages.
std::string placeOf(const std::string &text, size_t pos)
{
	uint line = 1;
	size_t lineStart = 0;
	for (size_t i = 0; i < pos && i < text.size(); ++i)
	{
		if (text[i] == '\n')
		{
			++line;
			lineStart = i + 1;
		}
	}
	return toString("line %u, column %u (byte %u)", line, (uint)(pos - lineStart + 1), (uint)pos);
}

// ---------------------------------------------------------------------------------------------
// The tokenizer: positions in one text, the grammar of CJsonValue::parse

class CScanner
{
public:
	CScanner(const std::string &text)
	    : m_Text(text)
	    , m_End(text.size())
	{
	}

	size_t skipWs(size_t pos) const
	{
		while (pos < m_End && isWs(m_Text[pos]))
			++pos;
		return pos;
	}

	/// A string at pos ('"'): its end, the decoded text in decoded when given.
	bool scanString(size_t pos, size_t &end, std::string *decoded, std::string &error) const
	{
		if (pos >= m_End || m_Text[pos] != '"')
			return fail(pos, "a string was expected", error);
		size_t p = pos + 1;
		if (decoded)
			decoded->clear();
		while (p < m_End)
		{
			const char c = m_Text[p];
			if (c == '"')
			{
				end = p + 1;
				return true;
			}
			if ((uint8)c < 0x20)
				return fail(p, "a control character stands unescaped in a string", error);
			if (c != '\\')
			{
				if (decoded)
					*decoded += c;
				++p;
				continue;
			}
			if (p + 1 >= m_End)
				break;
			const char e = m_Text[p + 1];
			p += 2;
			switch (e)
			{
			case '"':
				if (decoded) *decoded += '"';
				break;
			case '\\':
				if (decoded) *decoded += '\\';
				break;
			case '/':
				if (decoded) *decoded += '/';
				break;
			case 'b':
				if (decoded) *decoded += '\b';
				break;
			case 'f':
				if (decoded) *decoded += '\f';
				break;
			case 'n':
				if (decoded) *decoded += '\n';
				break;
			case 'r':
				if (decoded) *decoded += '\r';
				break;
			case 't':
				if (decoded) *decoded += '\t';
				break;
			case 'u': {
				uint32 cp = 0;
				if (!hex4(p, cp))
					return fail(p - 2, "a \\u escape without four hex digits", error);
				p += 4;
				if (cp >= 0xD800 && cp <= 0xDBFF && p + 6 <= m_End && m_Text[p] == '\\' && m_Text[p + 1] == 'u')
				{
					uint32 lo = 0;
					if (hex4(p + 2, lo) && lo >= 0xDC00 && lo <= 0xDFFF)
					{
						cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
						p += 6;
					}
				}
				if (decoded)
					appendUtf8(*decoded, cp);
				break;
			}
			default:
				return fail(p - 2, "an unknown escape in a string", error);
			}
		}
		return fail(pos, "a string does not end", error);
	}

	/// Any value at pos (whitespace skipped before it): its end.
	bool skipValue(size_t pos, size_t &begin, size_t &end, int depth, std::string &error) const
	{
		if (depth > s_MaxDepth)
			return fail(pos, "the values nest too deep", error);
		pos = skipWs(pos);
		begin = pos;
		if (pos >= m_End)
			return fail(pos, "a value was expected", error);
		const char c = m_Text[pos];
		if (c == '{')
		{
			SJsonObjectSpan dummy;
			if (!scanObject(pos, dummy, depth, false, error))
				return false;
			end = dummy.End;
			return true;
		}
		if (c == '[')
		{
			size_t p = skipWs(pos + 1);
			if (p < m_End && m_Text[p] == ']')
			{
				end = p + 1;
				return true;
			}
			for (;;)
			{
				size_t b = 0, e = 0;
				if (!skipValue(p, b, e, depth + 1, error))
					return false;
				p = skipWs(e);
				if (p < m_End && m_Text[p] == ',')
				{
					++p;
					continue;
				}
				if (p < m_End && m_Text[p] == ']')
				{
					end = p + 1;
					return true;
				}
				return fail(p, "',' or ']' was expected", error);
			}
		}
		if (c == '"')
			return scanString(pos, end, NULL, error);
		if (literal(pos, "true") || literal(pos, "null"))
		{
			end = pos + 4;
			return true;
		}
		if (literal(pos, "false"))
		{
			end = pos + 5;
			return true;
		}
		if (c == '-' || (c >= '0' && c <= '9'))
		{
			const char *p = m_Text.c_str() + pos;
			bool isInt = false;
			sint64 i = 0;
			double d = 0.0;
			std::string why;
			if (!parseJsonNumber(p, m_Text.c_str() + m_End, isInt, i, d, &why))
				return fail(pos, why, error);
			end = (size_t)(p - m_Text.c_str());
			return true;
		}
		return fail(pos, "an unexpected character", error);
	}

	/// An object at pos ('{'): its members, their values skipped when record is false only for the
	/// records (the values are always checked).
	bool scanObject(size_t pos, SJsonObjectSpan &object, int depth, bool record, std::string &error) const
	{
		if (depth > s_MaxDepth)
			return fail(pos, "the values nest too deep", error);
		object = SJsonObjectSpan();
		object.Begin = pos;
		size_t p = skipWs(pos + 1);
		if (p < m_End && m_Text[p] == '}')
		{
			object.End = p + 1;
			return true;
		}
		for (;;)
		{
			p = skipWs(p);
			SJsonMemberSpan member;
			member.KeyBegin = p;
			size_t keyEnd = 0;
			if (!scanString(p, keyEnd, record ? &member.Key : NULL, error))
				return false;
			p = skipWs(keyEnd);
			if (p >= m_End || m_Text[p] != ':')
				return fail(p, "':' was expected", error);
			if (!skipValue(p + 1, member.ValueBegin, member.ValueEnd, depth + 1, error))
				return false;
			member.ValueKind = m_Text[member.ValueBegin];
			if (record)
				object.Members.push_back(member);
			p = skipWs(member.ValueEnd);
			if (p < m_End && m_Text[p] == ',')
			{
				++p;
				continue;
			}
			if (p < m_End && m_Text[p] == '}')
			{
				object.End = p + 1;
				return true;
			}
			return fail(p, "',' or '}' was expected", error);
		}
	}

	/// The elements of an array at pos ('['): their ranges.
	bool scanArray(size_t pos, std::vector<std::pair<size_t, size_t> > &elements, int depth, std::string &error) const
	{
		elements.clear();
		size_t p = skipWs(pos + 1);
		if (p < m_End && m_Text[p] == ']')
			return true;
		for (;;)
		{
			size_t b = 0, e = 0;
			if (!skipValue(p, b, e, depth + 1, error))
				return false;
			elements.push_back(std::make_pair(b, e));
			p = skipWs(e);
			if (p < m_End && m_Text[p] == ',')
			{
				++p;
				continue;
			}
			if (p < m_End && m_Text[p] == ']')
				return true;
			return fail(p, "',' or ']' was expected", error);
		}
	}

private:
	bool literal(size_t pos, const char *word) const
	{
		const size_t n = strlen(word);
		return pos + n <= m_End && m_Text.compare(pos, n, word) == 0;
	}

	bool hex4(size_t p, uint32 &out) const
	{
		if (p + 4 > m_End)
			return false;
		out = 0;
		for (size_t k = 0; k < 4; ++k)
		{
			const char h = m_Text[p + k];
			out <<= 4;
			if (h >= '0' && h <= '9')
				out |= (uint32)(h - '0');
			else if (h >= 'a' && h <= 'f')
				out |= (uint32)(h - 'a' + 10);
			else if (h >= 'A' && h <= 'F')
				out |= (uint32)(h - 'A' + 10);
			else
				return false;
		}
		return true;
	}

	static void appendUtf8(std::string &out, uint32 cp)
	{
		if (cp < 0x80)
		{
			out += (char)cp;
		}
		else if (cp < 0x800)
		{
			out += (char)(0xC0 | (cp >> 6));
			out += (char)(0x80 | (cp & 0x3F));
		}
		else if (cp < 0x10000)
		{
			out += (char)(0xE0 | (cp >> 12));
			out += (char)(0x80 | ((cp >> 6) & 0x3F));
			out += (char)(0x80 | (cp & 0x3F));
		}
		else
		{
			out += (char)(0xF0 | (cp >> 18));
			out += (char)(0x80 | ((cp >> 12) & 0x3F));
			out += (char)(0x80 | ((cp >> 6) & 0x3F));
			out += (char)(0x80 | (cp & 0x3F));
		}
	}

	bool fail(size_t pos, const std::string &what, std::string &error) const
	{
		error = what + " at " + placeOf(m_Text, pos);
		return false;
	}

	const std::string &m_Text;
	size_t m_End;
};

bool editLess(const CGltfExtrasPatch::SEdit &a, const CGltfExtrasPatch::SEdit &b)
{
	if (a.Begin != b.Begin)
		return a.Begin < b.Begin;
	return a.End < b.End;
}

std::string quoted(const std::string &key)
{
	CJsonValue v;
	v.setString(key);
	std::string out;
	v.write(out);
	return out;
}

} // namespace

// ---------------------------------------------------------------------------------------------
// Containers

bool splitGltfBytes(const std::string &bytes, SGltfContainer &container, std::string &error)
{
	container = SGltfContainer();
	if (bytes.size() >= 4 && readU32(bytes, 0) == s_GlbMagic)
	{
		container.Binary = true;
		if (bytes.size() < s_GlbHeader + s_ChunkHeader)
		{
			error = toString("The .glb has %u bytes, fewer than its header and a chunk header", (uint)bytes.size());
			return false;
		}
		const uint32 version = readU32(bytes, 4);
		const uint32 length = readU32(bytes, 8);
		if (version != 2)
		{
			error = toString("The .glb is of version %u; only version 2 is read", version);
			return false;
		}
		if (length != bytes.size())
		{
			error = toString("The .glb header gives a length of %u bytes, the file has %u", length, (uint)bytes.size());
			return false;
		}
		const uint32 chunkLength = readU32(bytes, s_GlbHeader);
		const uint32 chunkType = readU32(bytes, s_GlbHeader + 4);
		if (chunkType != s_ChunkJson)
		{
			error = toString("The first chunk of the .glb is of type 0x%08x, not JSON", chunkType);
			return false;
		}
		if ((size_t)chunkLength > bytes.size() - s_GlbHeader - s_ChunkHeader)
		{
			error = toString("The JSON chunk of the .glb gives %u bytes, past the end of the file", chunkLength);
			return false;
		}
		container.JsonBegin = s_GlbHeader + s_ChunkHeader;
		container.JsonEnd = container.JsonBegin + chunkLength;
	}
	else
	{
		container.JsonBegin = 0;
		container.JsonEnd = bytes.size();
	}
	if (container.JsonEnd - container.JsonBegin >= 3 && (uint8)bytes[container.JsonBegin] == 0xef && (uint8)bytes[container.JsonBegin + 1] == 0xbb
	    && (uint8)bytes[container.JsonBegin + 2] == 0xbf)
	{
		error = "The glTF text starts with a UTF-8 byte order mark, which the glTF importer refuses: save the file as UTF-8 without one";
		return false;
	}
	return true;
}

bool gltfJsonText(const std::string &bytes, std::string &json, std::string &error)
{
	SGltfContainer container;
	if (!splitGltfBytes(bytes, container, error))
		return false;
	json = bytes.substr(container.JsonBegin, container.JsonEnd - container.JsonBegin);
	return true;
}

bool joinGltfBytes(const std::string &bytes, const SGltfContainer &container, const std::string &json, std::string &out, std::string &error)
{
	if (!container.Binary)
	{
		out = json;
		return true;
	}
	if (container.JsonBegin != s_GlbHeader + s_ChunkHeader || container.JsonEnd > bytes.size())
	{
		error = "The .glb layout given does not belong to the bytes";
		return false;
	}
	// The padding of the chunk is spaces: the text's own trailing spaces go, the padding is made again
	std::string text = json;
	while (!text.empty() && text[text.size() - 1] == ' ')
		text.erase(text.size() - 1);
	while (text.size() % 4)
		text += ' ';
	const size_t rest = bytes.size() - container.JsonEnd;
	const uint64 total = (uint64)s_GlbHeader + s_ChunkHeader + text.size() + rest;
	if (total > 0xffffffffu)
	{
		error = "The edited .glb would be larger than 4 GB, which the format cannot hold";
		return false;
	}
	out.clear();
	out.reserve((size_t)total);
	out.append(bytes, 0, s_GlbHeader + s_ChunkHeader);
	writeU32(out, 8, (uint32)total);
	writeU32(out, s_GlbHeader, (uint32)text.size());
	out += text;
	out.append(bytes, container.JsonEnd, rest);
	return true;
}

// ---------------------------------------------------------------------------------------------
// Spans

sint SJsonObjectSpan::find(const std::string &key) const
{
	for (size_t i = 0; i < Members.size(); ++i)
		if (Members[i].Key == key)
			return (sint)i;
	return -1;
}

uint SJsonObjectSpan::count(const std::string &key) const
{
	uint n = 0;
	for (size_t i = 0; i < Members.size(); ++i)
		if (Members[i].Key == key)
			++n;
	return n;
}

// ---------------------------------------------------------------------------------------------
// The patch

CGltfExtrasPatch::CGltfExtrasPatch()
    : m_HasMaterials(false)
    , m_MaterialsMember(-1)
    , m_MeshesMember(-1)
{
}

bool CGltfExtrasPatch::init(const std::string &bytes, std::string &error)
{
	m_Bytes = bytes;
	m_Json.clear();
	m_Style = SJsonStyle();
	m_Root = SJsonObjectSpan();
	m_HasMaterials = false;
	m_MaterialsMember = -1;
	m_Materials.clear();
	m_Edits.clear();
	m_Edited.clear();
	m_MeshesMember = -1;
	m_Meshes.clear();
	m_Primitives.clear();
	m_PrimitiveEdited.clear();
	m_MeshesProblem.clear();
	if (!splitGltfBytes(m_Bytes, m_Container, error))
		return false;
	m_Json = m_Bytes.substr(m_Container.JsonBegin, m_Container.JsonEnd - m_Container.JsonBegin);

	CScanner scanner(m_Json);
	const size_t start = scanner.skipWs(0);
	if (start >= m_Json.size() || m_Json[start] != '{')
	{
		error = "The glTF JSON is not an object at " + placeOf(m_Json, start);
		return false;
	}
	if (!scanner.scanObject(start, m_Root, 0, true, error))
		return false;
	const size_t trailing = scanner.skipWs(m_Root.End);
	if (trailing != m_Json.size())
	{
		error = "Data follows the glTF JSON object at " + placeOf(m_Json, trailing);
		return false;
	}

	// The layout, from the root object
	std::string rootIndent;
	m_Style.Pretty = objectIsPretty(m_Root, rootIndent);
	if (!m_Root.Members.empty())
	{
		const SJsonMemberSpan &first = m_Root.Members[0];
		size_t keyEnd = 0;
		std::string ignored;
		scanner.scanString(first.KeyBegin, keyEnd, NULL, ignored);
		m_Style.KeySeparator = m_Json.substr(keyEnd, first.ValueBegin - keyEnd);
		const std::string between = m_Json.substr(m_Root.Begin + 1, first.KeyBegin - m_Root.Begin - 1);
		m_Style.LineEnd = between.find("\r\n") != std::string::npos ? "\r\n" : "\n";
		if (m_Style.Pretty)
		{
			const std::string base = lineIndentAt(m_Root.Begin);
			if (rootIndent.size() > base.size() && rootIndent.compare(0, base.size(), base) == 0)
				m_Style.Indent = rootIndent.substr(base.size());
			else if (!rootIndent.empty())
				m_Style.Indent = rootIndent;
		}
		else if (m_Root.Members.size() >= 2)
		{
			const std::string between = m_Json.substr(first.ValueEnd, m_Root.Members[1].KeyBegin - first.ValueEnd);
			if (between.find('\n') == std::string::npos)
				m_Style.ItemSeparator = between;
		}
	}

	// The primitives of the meshes: a member of another type than the glTF gives is data the patch does not
	// edit (the materials are edited all the same)
	if (m_Root.count("meshes") > 1)
		m_MeshesProblem = "the glTF root has the member \"meshes\" more than once";
	m_MeshesMember = m_MeshesProblem.empty() ? m_Root.find("meshes") : -1;
	if (m_MeshesMember >= 0 && m_Root.Members[m_MeshesMember].ValueKind != '[')
	{
		m_MeshesProblem = "the glTF \"meshes\" member is not an array at " + placeOf(m_Json, m_Root.Members[m_MeshesMember].ValueBegin);
	}
	else if (m_MeshesMember >= 0)
	{
		std::vector<std::pair<size_t, size_t> > meshes;
		if (!scanner.scanArray(m_Root.Members[m_MeshesMember].ValueBegin, meshes, 1, error))
			return false;
		m_Meshes.resize(meshes.size());
		m_Primitives.resize(meshes.size());
		m_PrimitiveEdited.resize(meshes.size());
		for (size_t i = 0; i < meshes.size(); ++i)
		{
			if (m_Json[meshes[i].first] != '{')
			{
				m_MeshesProblem = toString("mesh %u of the glTF is not an object at %s", (uint)i, placeOf(m_Json, meshes[i].first).c_str());
				continue;
			}
			SJsonObjectSpan &mesh = m_Meshes[i];
			if (!scanner.scanObject(meshes[i].first, mesh, 2, true, error))
				return false;
			const sint primitives = mesh.find("primitives");
			if (primitives < 0)
				continue;
			if (mesh.count("primitives") > 1 || mesh.Members[primitives].ValueKind != '[')
			{
				m_MeshesProblem = toString("the primitives of mesh %u of the glTF are not one array at %s", (uint)i,
				    placeOf(m_Json, mesh.Members[primitives].ValueBegin).c_str());
				continue;
			}
			std::vector<std::pair<size_t, size_t> > elements;
			if (!scanner.scanArray(mesh.Members[primitives].ValueBegin, elements, 3, error))
				return false;
			m_Primitives[i].resize(elements.size());
			m_PrimitiveEdited[i].resize(elements.size(), false);
			for (size_t p = 0; p < elements.size(); ++p)
			{
				SGltfPrimitiveSpan &s = m_Primitives[i][p];
				s.IsObject = m_Json[elements[p].first] == '{';
				if (!s.IsObject)
					continue;
				if (!scanner.scanObject(elements[p].first, s.Object, 4, true, error))
					return false;
				s.Material = s.Object.find("material");
				s.DuplicateMaterial = s.Object.count("material") > 1;
			}
		}
	}

	// The materials
	const uint materialsCount = m_Root.count("materials");
	if (materialsCount > 1)
	{
		error = "The glTF root has the member \"materials\" more than once";
		return false;
	}
	m_MaterialsMember = m_Root.find("materials");
	if (m_MaterialsMember < 0)
		return true;
	const SJsonMemberSpan &materials = m_Root.Members[m_MaterialsMember];
	if (materials.ValueKind != '[')
	{
		error = "The glTF \"materials\" member is not an array at " + placeOf(m_Json, materials.ValueBegin);
		return false;
	}
	m_HasMaterials = true;
	std::vector<std::pair<size_t, size_t> > elements;
	if (!scanner.scanArray(materials.ValueBegin, elements, 1, error))
		return false;
	m_Materials.resize(elements.size());
	m_Edited.resize(elements.size(), false);
	for (size_t i = 0; i < elements.size(); ++i)
	{
		SGltfMaterialSpan &m = m_Materials[i];
		m.Begin = elements[i].first;
		m.End = elements[i].second;
		m.IsObject = m_Json[m.Begin] == '{';
		if (!m.IsObject)
			continue;
		if (!scanner.scanObject(m.Begin, m.Object, 2, true, error))
			return false;
		m.Extras = m.Object.find("extras");
		m.DuplicateExtras = m.Object.count("extras") > 1;
		if (m.Extras >= 0 && m.Object.Members[m.Extras].ValueKind == '{')
		{
			m.ExtrasIsObject = true;
			if (!scanner.scanObject(m.Object.Members[m.Extras].ValueBegin, m.ExtrasObject, 3, true, error))
				return false;
		}
	}
	return true;
}

std::string CGltfExtrasPatch::lineIndentAt(size_t pos) const
{
	size_t lineStart = pos;
	while (lineStart > 0 && m_Json[lineStart - 1] != '\n')
		--lineStart;
	size_t p = lineStart;
	while (p < pos && (m_Json[p] == ' ' || m_Json[p] == '\t'))
		++p;
	return m_Json.substr(lineStart, p - lineStart);
}

bool CGltfExtrasPatch::objectIsPretty(const SJsonObjectSpan &object, std::string &memberIndent) const
{
	memberIndent.clear();
	if (object.Members.empty())
		return m_Style.Pretty;
	const SJsonMemberSpan &first = object.Members[0];
	const std::string between = m_Json.substr(object.Begin + 1, first.KeyBegin - object.Begin - 1);
	if (between.find('\n') == std::string::npos)
		return false;
	memberIndent = lineIndentAt(first.KeyBegin);
	return true;
}

std::string CGltfExtrasPatch::itemSeparatorOf(const SJsonObjectSpan &object) const
{
	// The file's separator (of its root object), not the one between two members of this object: which
	// members an object has changes with the edit, and the same edit made again must give the same bytes
	(void)object;
	return m_Style.ItemSeparator;
}

std::string CGltfExtrasPatch::formatValue(const CJsonValue &value, bool pretty, const std::string &indent) const
{
	std::string out;
	if (value.isObject())
	{
		const std::vector<std::pair<std::string, CJsonValue *> > &members = value.members();
		if (members.empty())
			return "{}";
		out += '{';
		for (size_t i = 0; i < members.size(); ++i)
		{
			if (pretty)
			{
				out += i ? "," + m_Style.LineEnd : m_Style.LineEnd;
				out += indent + m_Style.Indent;
			}
			else if (i)
			{
				out += m_Style.ItemSeparator;
			}
			out += quoted(members[i].first) + m_Style.KeySeparator + formatValue(*members[i].second, pretty, indent + m_Style.Indent);
		}
		if (pretty)
			out += m_Style.LineEnd + indent;
		out += '}';
		return out;
	}
	if (value.isArray())
	{
		if (!value.size())
			return "[]";
		bool scalars = true;
		for (size_t i = 0; i < value.size() && scalars; ++i)
			scalars = !value.at(i)->isArray() && !value.at(i)->isObject();
		const bool lines = pretty && !scalars;
		out += '[';
		for (size_t i = 0; i < value.size(); ++i)
		{
			if (lines)
			{
				out += i ? "," + m_Style.LineEnd : m_Style.LineEnd;
				out += indent + m_Style.Indent;
			}
			else if (i)
			{
				out += pretty ? std::string(", ") : m_Style.ItemSeparator;
			}
			out += formatValue(*value.at(i), pretty, indent + m_Style.Indent);
		}
		if (lines)
			out += m_Style.LineEnd + indent;
		out += ']';
		return out;
	}
	value.write(out);
	return out;
}

std::string CGltfExtrasPatch::memberText(const std::string &key, const CJsonValue &value, bool pretty, const std::string &memberIndent) const
{
	return quoted(key) + m_Style.KeySeparator + formatValue(value, pretty, memberIndent);
}

bool CGltfExtrasPatch::editable(uint material, std::string &error) const
{
	if (material >= m_Materials.size())
	{
		error = toString("The glTF has %u materials, there is no material %u", (uint)m_Materials.size(), material);
		return false;
	}
	if (m_Edited[material])
	{
		error = toString("Material %u is edited twice in one patch", material);
		return false;
	}
	const SGltfMaterialSpan &m = m_Materials[material];
	if (!m.IsObject)
	{
		error = toString("Material %u of the glTF is not an object at %s", material, placeOf(m_Json, m.Begin).c_str());
		return false;
	}
	if (m.DuplicateExtras)
	{
		error = toString("Material %u of the glTF has the member \"extras\" more than once: remove one of them", material);
		return false;
	}
	if (m.Extras >= 0 && !m.ExtrasIsObject)
	{
		error = toString("The \"extras\" of material %u of the glTF is not an object at %s", material,
		    placeOf(m_Json, m.Object.Members[m.Extras].ValueBegin).c_str());
		return false;
	}
	return true;
}

void CGltfExtrasPatch::removeAndAppend(const SJsonObjectSpan &object, const std::vector<bool> &remove, const std::string &append, uint material,
    std::vector<SEdit> &edits) const
{
	const std::vector<SJsonMemberSpan> &m = object.Members;
	size_t firstKept = m.size();
	size_t lastKept = 0;
	for (size_t i = 0; i < m.size(); ++i)
	{
		if (!remove[i])
		{
			if (firstKept == m.size())
				firstKept = i;
			lastKept = i;
		}
	}
	nlassert(firstKept < m.size());
	SEdit edit;
	edit.Material = material;
	// the leading run of removed members, up to the first kept key
	if (firstKept > 0)
	{
		edit.Begin = m[0].KeyBegin;
		edit.End = m[firstKept].KeyBegin;
		edits.push_back(edit);
	}
	// a removed member after a kept one: from the end of the member before it
	for (size_t i = firstKept + 1; i < m.size(); ++i)
	{
		if (!remove[i])
			continue;
		edit.Begin = m[i - 1].ValueEnd;
		edit.End = m[i].ValueEnd;
		edits.push_back(edit);
	}
	if (!append.empty())
	{
		edit.Begin = m[lastKept].ValueEnd;
		edit.End = m[lastKept].ValueEnd;
		edit.Text = append;
		edits.push_back(edit);
	}
}

void CGltfExtrasPatch::addEdits(std::vector<SEdit> &edits)
{
	// one edit per place: touching edits of the material join
	std::sort(edits.begin(), edits.end(), editLess);
	std::vector<SEdit> joined;
	for (size_t i = 0; i < edits.size(); ++i)
	{
		if (!joined.empty() && joined.back().End == edits[i].Begin)
		{
			joined.back().End = edits[i].End;
			joined.back().Text += edits[i].Text;
		}
		else
		{
			joined.push_back(edits[i]);
		}
	}
	m_Edits.insert(m_Edits.end(), joined.begin(), joined.end());
	std::sort(m_Edits.begin(), m_Edits.end(), editLess);
}

bool CGltfExtrasPatch::setExtras(uint material, const CJsonValue &extras, std::string &error)
{
	if (!editable(material, error))
		return false;
	if (!extras.isObject())
	{
		error = toString("The extras given for material %u are not an object", material);
		return false;
	}
	const SGltfMaterialSpan &m = m_Materials[material];
	std::vector<SEdit> edits;
	SEdit edit;
	edit.Material = material;
	std::string memberIndent;
	const bool pretty = objectIsPretty(m.Object, memberIndent);
	if (m.Extras >= 0)
	{
		// the value of the member, at the indentation of its key
		const SJsonMemberSpan &member = m.Object.Members[m.Extras];
		edit.Begin = member.ValueBegin;
		edit.End = member.ValueEnd;
		std::string extrasIndent;
		const bool extrasPretty = m.ExtrasObject.Members.empty() ? pretty : objectIsPretty(m.ExtrasObject, extrasIndent);
		edit.Text = formatValue(extras, extrasPretty, lineIndentAt(member.KeyBegin));
		edits.push_back(edit);
	}
	else if (m.Object.Members.empty())
	{
		// the whole (empty) material
		CJsonValue object(CJsonValue::Object);
		std::string text;
		extras.write(text);
		object.set("extras")->parse(text);
		edit.Begin = m.Object.Begin;
		edit.End = m.Object.End;
		edit.Text = formatValue(object, m_Style.Pretty, lineIndentAt(m.Object.Begin));
		edits.push_back(edit);
	}
	else
	{
		const std::string separator = pretty ? "," + m_Style.LineEnd + memberIndent : itemSeparatorOf(m.Object);
		removeAndAppend(m.Object, std::vector<bool>(m.Object.Members.size(), false), separator + memberText("extras", extras, pretty, memberIndent),
		    material, edits);
	}
	addEdits(edits);
	m_Edited[material] = true;
	return true;
}

bool CGltfExtrasPatch::setNelKeys(uint material, const CJsonValue &nelMembers, std::string &error)
{
	if (!editable(material, error))
		return false;
	if (!nelMembers.isObject())
	{
		error = toString("The NeL keys given for material %u are not an object", material);
		return false;
	}
	for (size_t i = 0; i < nelMembers.members().size(); ++i)
	{
		if (!isNelKey(nelMembers.members()[i].first))
		{
			error = toString("The key '%s' given for material %u does not start with nel_", nelMembers.members()[i].first.c_str(), material);
			return false;
		}
	}
	const SGltfMaterialSpan &m = m_Materials[material];
	const bool adding = !nelMembers.members().empty();
	std::vector<SEdit> edits;
	if (m.Extras < 0)
	{
		if (!adding)
		{
			m_Edited[material] = true;
			return true;
		}
		return setExtras(material, nelMembers, error);
	}

	const SJsonObjectSpan &extras = m.ExtrasObject;
	std::vector<bool> remove(extras.Members.size(), false);
	bool anyRemoved = false, anyKept = false;
	for (size_t i = 0; i < extras.Members.size(); ++i)
	{
		remove[i] = isNelKey(extras.Members[i].Key);
		anyRemoved = anyRemoved || remove[i];
		anyKept = anyKept || !remove[i];
	}
	if (!anyRemoved && !adding)
	{
		m_Edited[material] = true;
		return true;
	}
	if (anyKept)
	{
		std::string memberIndent;
		const bool pretty = objectIsPretty(extras, memberIndent);
		std::string append;
		for (size_t i = 0; i < nelMembers.members().size(); ++i)
		{
			append += pretty ? "," + m_Style.LineEnd + memberIndent : itemSeparatorOf(extras);
			append += memberText(nelMembers.members()[i].first, *nelMembers.members()[i].second, pretty, memberIndent);
		}
		removeAndAppend(extras, remove, append, material, edits);
	}
	else if (adding)
	{
		// every member is the editor's: the object is written again
		SEdit edit;
		edit.Material = material;
		const SJsonMemberSpan &member = m.Object.Members[m.Extras];
		edit.Begin = member.ValueBegin;
		edit.End = member.ValueEnd;
		std::string extrasIndent;
		std::string materialIndent;
		const bool pretty = extras.Members.empty() ? objectIsPretty(m.Object, materialIndent) : objectIsPretty(extras, extrasIndent);
		edit.Text = formatValue(nelMembers, pretty, lineIndentAt(member.KeyBegin));
		edits.push_back(edit);
	}
	else
	{
		// nothing is left in the extras: the member goes
		std::vector<bool> removeExtras(m.Object.Members.size(), false);
		removeExtras[m.Extras] = true;
		if (m.Object.Members.size() == 1)
		{
			SEdit edit;
			edit.Material = material;
			edit.Begin = m.Object.Begin + 1;
			edit.End = m.Object.End - 1;
			edits.push_back(edit);
		}
		else
		{
			removeAndAppend(m.Object, removeExtras, std::string(), material, edits);
		}
	}
	addEdits(edits);
	m_Edited[material] = true;
	return true;
}

bool CGltfExtrasPatch::primitiveMaterial(uint mesh, uint index, sint &material, std::string &error) const
{
	if (mesh >= m_Primitives.size() || index >= m_Primitives[mesh].size())
	{
		error = toString("the glTF has no primitive %u of mesh %u", index, mesh);
		return false;
	}
	const SGltfPrimitiveSpan &p = m_Primitives[mesh][index];
	if (!p.IsObject)
	{
		error = toString("primitive %u of mesh %u of the glTF is not an object", index, mesh);
		return false;
	}
	if (p.DuplicateMaterial)
	{
		error = toString("primitive %u of mesh %u of the glTF has the member \"material\" more than once", index, mesh);
		return false;
	}
	material = -1;
	if (p.Material < 0)
		return true;
	const SJsonMemberSpan &member = p.Object.Members[p.Material];
	const std::string text = m_Json.substr(member.ValueBegin, member.ValueEnd - member.ValueBegin);
	uint32 value = 0;
	if (text.empty() || text.find_first_not_of("0123456789") != std::string::npos || !NLMISC::fromString(text, value))
	{
		error = toString("the material of primitive %u of mesh %u of the glTF is not a material index at %s", index, mesh, placeOf(m_Json, member.ValueBegin).c_str());
		return false;
	}
	material = (sint)value;
	return true;
}

bool CGltfExtrasPatch::setPrimitiveMaterial(uint mesh, uint index, sint material, std::string &error)
{
	if (!m_MeshesProblem.empty())
	{
		error = "The primitives of the glTF cannot be edited: " + m_MeshesProblem;
		return false;
	}
	sint current;
	if (!primitiveMaterial(mesh, index, current, error))
		return false;
	if (m_PrimitiveEdited[mesh][index])
	{
		error = toString("Primitive %u of mesh %u is edited twice in one patch", index, mesh);
		return false;
	}
	if (material >= (sint)m_Materials.size() || material < -1)
	{
		error = toString("The glTF has %u materials, there is no material %d", (uint)m_Materials.size(), material);
		return false;
	}
	const SGltfPrimitiveSpan &p = m_Primitives[mesh][index];
	CJsonValue value;
	value.setInt((sint64)material);
	std::vector<SEdit> edits;
	SEdit edit;
	edit.Material = material >= 0 ? (uint)material : 0;
	if (material < 0)
	{
		// the member goes (a primitive without it stays as it is)
		if (p.Material < 0)
		{
			m_PrimitiveEdited[mesh][index] = true;
			return true;
		}
		if (p.Object.Members.size() == 1)
		{
			edit.Begin = p.Object.Begin + 1;
			edit.End = p.Object.End - 1;
			edits.push_back(edit);
		}
		else
		{
			std::vector<bool> remove(p.Object.Members.size(), false);
			remove[p.Material] = true;
			removeAndAppend(p.Object, remove, std::string(), edit.Material, edits);
		}
	}
	else if (p.Material >= 0)
	{
		// the integer of the member
		const SJsonMemberSpan &member = p.Object.Members[p.Material];
		edit.Begin = member.ValueBegin;
		edit.End = member.ValueEnd;
		edit.Text = toString("%d", material);
		edits.push_back(edit);
	}
	else if (p.Object.Members.empty())
	{
		// the whole (empty) primitive
		CJsonValue object(CJsonValue::Object);
		object.set("material")->setInt((sint64)material);
		edit.Begin = p.Object.Begin;
		edit.End = p.Object.End;
		edit.Text = formatValue(object, m_Style.Pretty, lineIndentAt(p.Object.Begin));
		edits.push_back(edit);
	}
	else
	{
		std::string memberIndent;
		const bool pretty = objectIsPretty(p.Object, memberIndent);
		const std::string separator = pretty ? "," + m_Style.LineEnd + memberIndent : itemSeparatorOf(p.Object);
		removeAndAppend(p.Object, std::vector<bool>(p.Object.Members.size(), false), separator + memberText("material", value, pretty, memberIndent),
		    edit.Material, edits);
	}
	addEdits(edits);
	m_PrimitiveEdited[mesh][index] = true;
	return true;
}

void CGltfExtrasPatch::clearEdits()
{
	m_Edits.clear();
	m_Edited.assign(m_Materials.size(), false);
	for (size_t i = 0; i < m_PrimitiveEdited.size(); ++i)
		m_PrimitiveEdited[i].assign(m_PrimitiveEdited[i].size(), false);
}

bool CGltfExtrasPatch::applyText(std::string &text, std::string &error) const
{
	text.clear();
	size_t at = 0;
	for (size_t i = 0; i < m_Edits.size(); ++i)
	{
		const SEdit &e = m_Edits[i];
		if (e.Begin < at || e.End < e.Begin || e.End > m_Json.size())
		{
			error = toString("The edits of the glTF overlap at %s", placeOf(m_Json, e.Begin).c_str());
			return false;
		}
		text.append(m_Json, at, e.Begin - at);
		text += e.Text;
		at = e.End;
	}
	text.append(m_Json, at, m_Json.size() - at);
	return true;
}

bool CGltfExtrasPatch::apply(std::string &bytes, std::string &error) const
{
	std::string text;
	if (!applyText(text, error))
		return false;
	return joinGltfBytes(m_Bytes, m_Container, text, bytes, error);
}

} /* namespace NLGLTF */

/* end of file */
