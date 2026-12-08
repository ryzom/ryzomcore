/**
 * \file ut_glb_pack.h
 * \brief The bytes of .glb files for the tests: a container of chunks given as they are (for the malformed ones), a
 * well-formed .glb of a JSON text and a buffer, and the .gltf of the .max converter with its .bin packed into a
 * .glb (no tool writes such a file: the tests of the route that reads it make their own).
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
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

#ifndef NL_UT_GLB_PACK_H
#define NL_UT_GLB_PACK_H

#include <nel/misc/types_nl.h>
#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>

#include <cstdio>
#include <string>

#include "../3d/nel_gltf/json_value.h"

namespace NLUTGLB {

/// A 32-bit value as a .glb stores it
inline std::string glbU32(uint32 value)
{
	std::string out;
	for (int b = 0; b < 4; ++b)
		out += (char)((value >> (8 * b)) & 0xff);
	return out;
}

/// A chunk of a .glb: its length, its type and its data, as given (no padding is added)
inline std::string glbChunk(uint32 type, const std::string &data)
{
	return glbU32((uint32)data.size()) + glbU32(type) + data;
}

/// A .glb of chunks as they are given: the header (the magic, version 2, the length of the whole) before them
inline std::string glbOfChunks(const std::string &chunks)
{
	return "glTF" + glbU32(2) + glbU32((uint32)(12 + chunks.size())) + chunks;
}

/// A well-formed .glb of a JSON text and a buffer: the JSON chunk padded with spaces, the binary chunk with zeros
inline std::string glbOf(const std::string &json, const std::string &bin)
{
	std::string text = json, buffer = bin;
	while (text.size() % 4)
		text += ' ';
	while (buffer.size() % 4)
		buffer += '\0';
	return glbOfChunks(glbChunk(0x4E4F534A, text) + glbChunk(0x004E4942, buffer));
}

/// The bytes of a file; false when it cannot be read
inline bool readFileBytes(const std::string &path, std::string &bytes)
{
	bytes.clear();
	FILE *f = NLMISC::nlfopen(path, "rb");
	if (!f)
		return false;
	char buffer[65536];
	size_t n;
	while ((n = fread(buffer, 1, sizeof(buffer), f)) > 0)
		bytes.append(buffer, n);
	const bool ok = ferror(f) == 0;
	fclose(f);
	return ok;
}

/// The JSON text of a .gltf of the .max converter without the "uri" of its buffer, every other byte as it is: the
/// JSON of the .glb that holds the buffer as its binary chunk. uri receives the name of the buffer file. False, with
/// the reason, for a text that is not laid out as the converter writes it (one buffer, named by a "uri" written
/// without white space).
inline bool gltfTextWithoutBufferUri(const std::string &gltfText, std::string &uri, std::string &text, std::string &error)
{
	NLGLTF::CJsonValue root;
	if (!root.parse(gltfText, &error))
		return false;
	const NLGLTF::CJsonValue *buffers = root.get("buffers");
	const NLGLTF::CJsonValue *name = buffers && buffers->isArray() && buffers->size() == 1 ? buffers->at(0)->get("uri") : nullptr;
	if (!name || !name->isString())
	{
		error = "the glTF does not have one buffer with a uri";
		return false;
	}
	uri = name->asString();
	// the member as the converter's writer writes it
	NLGLTF::CJsonValue value;
	value.setString(uri);
	std::string literal;
	value.write(literal);
	const std::string member = "\"uri\":" + literal;
	const std::string::size_type at = gltfText.find(member);
	if (at == std::string::npos || gltfText.find(member, at + 1) != std::string::npos)
	{
		error = "the text of the glTF does not hold " + member + " once";
		return false;
	}
	// with the comma before it, or the one after it
	std::string::size_type begin = at, end = at + member.size();
	if (begin > 0 && gltfText[begin - 1] == ',')
		--begin;
	else if (end < gltfText.size() && gltfText[end] == ',')
		++end;
	text = gltfText.substr(0, begin) + gltfText.substr(end);
	// what was taken out is the uri of the buffer, and the text is still a glTF
	NLGLTF::CJsonValue again;
	if (!again.parse(text, &error))
		return false;
	const NLGLTF::CJsonValue *buffersNow = again.get("buffers");
	if (!buffersNow || buffersNow->size() != 1 || buffersNow->at(0)->get("uri"))
	{
		error = "the uri taken out of the text is not the one of the buffer";
		return false;
	}
	return true;
}

/// Packs a .gltf of the .max converter and the .bin beside it into the bytes of a .glb: the JSON without the "uri"
/// of the buffer, the buffer as the binary chunk
inline bool packGltfBytes(const std::string &gltfPath, std::string &glb, std::string &error)
{
	std::string gltfText, uri, text, bin;
	if (!readFileBytes(gltfPath, gltfText))
	{
		error = "'" + gltfPath + "' cannot be read";
		return false;
	}
	if (!gltfTextWithoutBufferUri(gltfText, uri, text, error))
	{
		error = "'" + gltfPath + "': " + error;
		return false;
	}
	if (!readFileBytes(NLMISC::CFile::getPath(gltfPath) + uri, bin))
	{
		error = "'" + NLMISC::CFile::getPath(gltfPath) + uri + "' cannot be read";
		return false;
	}
	glb = glbOf(text, bin);
	return true;
}

/// The same, written at glbPath
inline bool packGltfFile(const std::string &gltfPath, const std::string &glbPath, std::string &error)
{
	std::string glb;
	if (!packGltfBytes(gltfPath, glb, error))
		return false;
	FILE *f = NLMISC::nlfopen(glbPath, "wb");
	if (!f)
	{
		error = "'" + glbPath + "' cannot be written";
		return false;
	}
	const bool ok = fwrite(glb.data(), 1, glb.size(), f) == glb.size();
	if (fclose(f) != 0 || !ok)
	{
		error = "'" + glbPath + "' cannot be written";
		return false;
	}
	return true;
}

} /* namespace NLUTGLB */

#endif /* NL_UT_GLB_PACK_H */

/* end of file */
