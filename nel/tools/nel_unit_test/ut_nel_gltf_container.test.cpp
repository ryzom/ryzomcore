/**
 * \file ut_nel_gltf_container.test.cpp
 * \brief The .glb container of the NeL glTF tools: the reader that holds the whole container to the format
 * (NLGLTF::readGlbChunks: what it reads, and every malformed container it refuses with the reason), and the
 * saver (NLGLTF::joinGltfBytes, CGltfExtrasPatch::apply: the JSON chunk written again, padded with spaces to
 * four bytes, the lengths right, every byte after it as it was; from a JSON chunk whose length does not count its
 * padding, a container held to the format).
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

#include <gtest/gtest.h>

#include <nel/misc/types_nl.h>
#include <nel/misc/common.h>

#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "../3d/nel_gltf/gltf_json_patch.h"
#include "../3d/nel_gltf/json_value.h"
#include "ut_glb_pack.h"

using NLGLTF::CJsonValue;
using NLGLTF::SGlbChunks;
using NLUTGLB::glbChunk;
using NLUTGLB::glbOfChunks;
using NLUTGLB::glbU32;

namespace {

const uint32 s_Json = 0x4E4F534A;
const uint32 s_Bin = 0x004E4942;
const uint32 s_Other = 0x52485443;

const char *const s_Text = "{\"asset\":{\"version\":\"2.0\"}} ";
const std::string s_Buffer = std::string("\x01\x02\x03\x04\x05\x06\x07\x00", 8);

/// A .glb of the JSON text, the buffer and a chunk of another type after them
std::string wellFormed()
{
	return glbOfChunks(glbChunk(s_Json, s_Text) + glbChunk(s_Bin, s_Buffer) + glbChunk(s_Other, "abcd"));
}

/// The reason the chunks of the bytes are refused, empty when they read
std::string refusal(const std::string &bytes)
{
	SGlbChunks chunks;
	std::string error;
	if (NLGLTF::readGlbChunks(bytes, chunks, error))
		return std::string();
	EXPECT_FALSE(error.empty());
	return error;
}

bool has(const std::string &text, const char *part)
{
	return text.find(part) != std::string::npos;
}

void putU32(std::string &bytes, size_t at, uint32 value)
{
	bytes.replace(at, 4, glbU32(value));
}

uint32 u32At(const std::string &bytes, size_t at)
{
	return (uint32)(uint8)bytes[at] | ((uint32)(uint8)bytes[at + 1] << 8) | ((uint32)(uint8)bytes[at + 2] << 16) | ((uint32)(uint8)bytes[at + 3] << 24);
}

} // namespace

TEST(CUTNelGltfContainer, AWellFormedGlbReads)
{
	const std::string bytes = wellFormed();
	EXPECT_TRUE(NLGLTF::isGlbBytes(bytes));
	SGlbChunks chunks;
	std::string error;
	ASSERT_TRUE(NLGLTF::readGlbChunks(bytes, chunks, error)) << error;
	EXPECT_EQ(20u, chunks.JsonBegin);
	EXPECT_EQ(std::string(s_Text), bytes.substr(chunks.JsonBegin, chunks.JsonEnd - chunks.JsonBegin));
	ASSERT_TRUE(chunks.HasBin);
	EXPECT_EQ(chunks.JsonEnd + 8, chunks.BinBegin);
	EXPECT_EQ(s_Buffer, bytes.substr(chunks.BinBegin, chunks.BinEnd - chunks.BinBegin));
	// the JSON text is the one every reader of the file finds
	std::string json;
	ASSERT_TRUE(NLGLTF::gltfJsonText(bytes, json, error)) << error;
	EXPECT_EQ(std::string(s_Text), json);
	CJsonValue root;
	EXPECT_TRUE(root.parse(json, &error)) << error;

	// the JSON chunk alone; an empty binary chunk; a chunk of another type right after the JSON
	ASSERT_TRUE(NLGLTF::readGlbChunks(glbOfChunks(glbChunk(s_Json, s_Text)), chunks, error)) << error;
	EXPECT_FALSE(chunks.HasBin);
	ASSERT_TRUE(NLGLTF::readGlbChunks(glbOfChunks(glbChunk(s_Json, s_Text) + glbChunk(s_Bin, "")), chunks, error)) << error;
	EXPECT_TRUE(chunks.HasBin);
	EXPECT_EQ(chunks.BinBegin, chunks.BinEnd);
	ASSERT_TRUE(NLGLTF::readGlbChunks(glbOfChunks(glbChunk(s_Json, s_Text) + glbChunk(s_Other, "abcd")), chunks, error)) << error;
	EXPECT_FALSE(chunks.HasBin);

	// the text of a .gltf is no container
	EXPECT_FALSE(NLGLTF::isGlbBytes(s_Text));
	EXPECT_FALSE(NLGLTF::isGlbBytes("glT"));
}

TEST(CUTNelGltfContainer, AMalformedGlbIsRefusedWithTheReason)
{
	const std::string good = wellFormed();
	const std::string json = glbChunk(s_Json, s_Text), bin = glbChunk(s_Bin, s_Buffer), other = glbChunk(s_Other, "abcd");
	ASSERT_EQ("", refusal(good));

	// the magic
	EXPECT_TRUE(has(refusal(s_Text), "does not start with the four bytes \"glTF\""));
	EXPECT_TRUE(has(refusal("glTX" + good.substr(4)), "does not start with the four bytes \"glTF\""));
	// cut inside the header
	EXPECT_TRUE(has(refusal(good.substr(0, 10)), "has 10 bytes, fewer than the 12 of its header"));
	// the version
	{
		std::string bytes = good;
		putU32(bytes, 4, 1);
		EXPECT_TRUE(has(refusal(bytes), "is of version 1; only version 2 is read"));
		putU32(bytes, 4, 3);
		EXPECT_TRUE(has(refusal(bytes), "is of version 3; only version 2 is read"));
	}
	// the total length: larger than the file, smaller than it (bytes after the end the header gives)
	{
		std::string bytes = good;
		putU32(bytes, 8, (uint32)good.size() + 4);
		EXPECT_TRUE(has(refusal(bytes), NLMISC::toString("gives a length of %u bytes, the file has %u", (uint)good.size() + 4, (uint)good.size()).c_str()));
		EXPECT_TRUE(has(refusal(good + "abcd"), NLMISC::toString("gives a length of %u bytes, the file has %u", (uint)good.size(), (uint)good.size() + 4).c_str()));
	}
	// no chunk at all
	EXPECT_TRUE(has(refusal(glbOfChunks("")), "has no chunk after its header: its JSON chunk is missing"));
	// a chunk header cut short
	EXPECT_TRUE(has(refusal(glbOfChunks(json + "abcd")), "Chunk 2 of the .glb starts at byte"));
	EXPECT_TRUE(has(refusal(glbOfChunks(json + "abcd")), "where 4 bytes are left: fewer than the 8 of a chunk header"));
	// a chunk length past the end: of the JSON chunk, of the binary chunk
	{
		std::string bytes = glbOfChunks(json);
		putU32(bytes, 12, (uint32)strlen(s_Text) + 4);
		EXPECT_TRUE(has(refusal(bytes), "Chunk 1 of the .glb (type 0x4e4f534a, at byte 12) gives 32 bytes of data, past the end of the file")) << refusal(bytes);
		bytes = glbOfChunks(json + bin);
		putU32(bytes, 12 + json.size(), 12);
		EXPECT_TRUE(has(refusal(bytes), "Chunk 2 of the .glb (type 0x004e4942, at byte 48) gives 12 bytes of data, past the end of the file")) << refusal(bytes);
	}
	// the padding: a chunk whose length is no multiple of four, the JSON chunk and the binary chunk
	EXPECT_TRUE(has(refusal(glbOfChunks(glbChunk(s_Json, "{\"a\":1}") + bin)), "Chunk 1 of the .glb (type 0x4e4f534a, at byte 12) has 7 bytes of data, which is no multiple of four"));
	EXPECT_TRUE(has(refusal(glbOfChunks(json + glbChunk(s_Bin, "abcde"))), "Chunk 2 of the .glb (type 0x004e4942, at byte 48) has 5 bytes of data, which is no multiple of four"));
	// the order of the chunks: the binary chunk first; a chunk of another type first; the binary chunk after another
	EXPECT_TRUE(has(refusal(glbOfChunks(bin + json)), "The first chunk of the .glb is of type 0x004e4942, not JSON"));
	EXPECT_TRUE(has(refusal(glbOfChunks(other + json + bin)), "The first chunk of the .glb is of type 0x52485443, not JSON"));
	EXPECT_TRUE(has(refusal(glbOfChunks(json + other + bin)), "The binary chunk of the .glb is its chunk 3 (at byte 60): the format has it as the second chunk"));
	// no JSON chunk
	EXPECT_TRUE(has(refusal(glbOfChunks(bin)), "the JSON chunk is missing, or is not the first"));
	// a second JSON chunk, a second binary chunk
	EXPECT_TRUE(has(refusal(glbOfChunks(json + json)), "Chunk 2 of the .glb (at byte 48) is a second JSON chunk"));
	EXPECT_TRUE(has(refusal(glbOfChunks(json + bin + json)), "Chunk 3 of the .glb (at byte 64) is a second JSON chunk"));
	EXPECT_TRUE(has(refusal(glbOfChunks(json + bin + bin)), "Chunk 3 of the .glb (at byte 64) is a second binary chunk: the format has one"));
	EXPECT_TRUE(has(refusal(glbOfChunks(json + bin + other + bin)), "Chunk 4 of the .glb (at byte 76) is a second binary chunk"));
}

// The JSON chunk is read by the JSON reader of the tools: a chunk whose text does not parse is refused by it with the
// place, and so is one padded with anything but white space (the format pads the JSON chunk with spaces)
TEST(CUTNelGltfContainer, AJsonChunkThatDoesNotParse)
{
	const char *const texts[] = { "{\"asset\":{\"version\":\"2.0\"}", "{\"a\":1,\"a\":2}", "\xEF\xBB\xBF{}" };
	const char *const reasons[] = { "", "stands twice", "byte order mark" };
	for (size_t i = 0; i < sizeof(texts) / sizeof(texts[0]); ++i)
	{
		// (the text padded with spaces, as the format has it)
		const std::string bytes = NLUTGLB::glbOf(texts[i], s_Buffer);
		SGlbChunks chunks;
		std::string error;
		ASSERT_TRUE(NLGLTF::readGlbChunks(bytes, chunks, error)) << i << ": " << error;
		CJsonValue root;
		EXPECT_FALSE(root.parse(bytes.substr(chunks.JsonBegin, chunks.JsonEnd - chunks.JsonBegin), &error)) << i;
		EXPECT_TRUE(has(error, reasons[i])) << i << ": " << error;
	}
	// padded with zeros
	const std::string zeros = glbOfChunks(glbChunk(s_Json, std::string("{\"a\":1}\0", 8)));
	SGlbChunks chunks;
	std::string error;
	ASSERT_TRUE(NLGLTF::readGlbChunks(zeros, chunks, error)) << error;
	CJsonValue root;
	EXPECT_FALSE(root.parse(zeros.substr(chunks.JsonBegin, chunks.JsonEnd - chunks.JsonBegin), &error));
	EXPECT_FALSE(error.empty());
}

// The saver: the JSON chunk written again with another text, padded with spaces to four bytes, its length and the
// length of the header right, the binary chunk and what follows it byte for byte as they were
TEST(CUTNelGltfContainer, TheSaverWritesTheJsonChunkAgainAndKeepsTheRest)
{
	const std::string bytes = wellFormed();
	NLGLTF::SGltfContainer container;
	std::string error;
	ASSERT_TRUE(NLGLTF::splitGltfBytes(bytes, container, error)) << error;
	ASSERT_TRUE(container.Binary);
	const std::string rest = bytes.substr(container.JsonEnd);
	// texts of every length modulo four, shorter and longer than the one of the file; one with spaces of its own at its end
	const char *const texts[] = { "{\"a\":1}", "{\"a\":12}", "{\"a\":123}", "{\"a\":1234}", "{\"asset\":{\"version\":\"2.0\"},\"extras\":{\"more\":[1,2,3]}}", "{\"a\":1}      " };
	for (size_t i = 0; i < sizeof(texts) / sizeof(texts[0]); ++i)
	{
		SCOPED_TRACE(texts[i]);
		std::string out;
		ASSERT_TRUE(NLGLTF::joinGltfBytes(bytes, container, texts[i], out, error)) << error;
		// the container reads, held to the format
		SGlbChunks chunks;
		ASSERT_TRUE(NLGLTF::readGlbChunks(out, chunks, error)) << error;
		EXPECT_EQ(out.size(), (size_t)u32At(out, 8)) << "the length of the header";
		EXPECT_EQ(chunks.JsonEnd - chunks.JsonBegin, (size_t)u32At(out, 12)) << "the length of the JSON chunk";
		EXPECT_EQ(0u, (chunks.JsonEnd - chunks.JsonBegin) % 4);
		// the text, then spaces, fewer than four
		std::string text = texts[i];
		while (!text.empty() && text[text.size() - 1] == ' ')
			text.erase(text.size() - 1);
		const std::string chunk = out.substr(chunks.JsonBegin, chunks.JsonEnd - chunks.JsonBegin);
		ASSERT_GE(chunk.size(), text.size());
		EXPECT_EQ(text, chunk.substr(0, text.size()));
		EXPECT_LT(chunk.size() - text.size(), 4u);
		EXPECT_EQ(std::string(chunk.size() - text.size(), ' '), chunk.substr(text.size()));
		// the binary chunk with its header, and the chunk after it
		EXPECT_EQ(rest, out.substr(chunks.JsonEnd));
		ASSERT_TRUE(chunks.HasBin);
		EXPECT_EQ(s_Buffer, out.substr(chunks.BinBegin, chunks.BinEnd - chunks.BinBegin));
	}
	// a layout that is not of the bytes is refused
	NLGLTF::SGltfContainer other = container;
	other.JsonEnd = bytes.size() + 4;
	std::string out;
	EXPECT_FALSE(NLGLTF::joinGltfBytes(bytes, other, "{}", out, error));
	// a .gltf: the text itself
	NLGLTF::SGltfContainer textContainer;
	ASSERT_TRUE(NLGLTF::splitGltfBytes(s_Text, textContainer, error)) << error;
	EXPECT_FALSE(textContainer.Binary);
	ASSERT_TRUE(NLGLTF::joinGltfBytes(s_Text, textContainer, "{\"a\":1} ", out, error)) << error;
	EXPECT_EQ("{\"a\":1} ", out);
}

// The edits of the extras work on the JSON chunk of a .glb: the extras of a node and of a material edited, the chunk
// written again, the binary chunk as it was
TEST(CUTNelGltfContainer, TheExtrasOfAGlbAreEditedInItsJsonChunk)
{
	const std::string text = "{\"asset\":{\"version\":\"2.0\"},\"nodes\":[{\"name\":\"A\",\"extras\":{\"other\":1}},{\"name\":\"B\"}],"
	                         "\"materials\":[{\"name\":\"M\"}],\"buffers\":[{\"byteLength\":7}]}";
	const std::string bytes = NLUTGLB::glbOf(text, s_Buffer.substr(0, 7));
	SGlbChunks before;
	std::string error;
	ASSERT_TRUE(NLGLTF::readGlbChunks(bytes, before, error)) << error;
	NLGLTF::CGltfExtrasPatch patch;
	ASSERT_TRUE(patch.init(bytes, error)) << error;
	EXPECT_TRUE(patch.binary());
	ASSERT_EQ(2u, patch.numNodes());
	CJsonValue props, keys;
	ASSERT_TRUE(props.parse("{\"instance.dont_export\":true}"));
	ASSERT_TRUE(keys.parse("{\"nel_flags\":4}"));
	typedef std::vector<std::pair<std::string, const CJsonValue *>> TMembers;
	ASSERT_TRUE(patch.setNodeExtrasMembers(0, TMembers(1, std::make_pair(std::string("nel_props"), (const CJsonValue *)&props)), error)) << error;
	ASSERT_TRUE(patch.setNodeExtrasMembers(1, TMembers(1, std::make_pair(std::string("nel_props"), (const CJsonValue *)&props)), error)) << error;
	ASSERT_TRUE(patch.setNelKeys(0, keys, error)) << error;
	std::string out;
	ASSERT_TRUE(patch.apply(out, error)) << error;
	SGlbChunks after;
	ASSERT_TRUE(NLGLTF::readGlbChunks(out, after, error)) << error;
	std::string json = out.substr(after.JsonBegin, after.JsonEnd - after.JsonBegin);
	while (!json.empty() && json[json.size() - 1] == ' ')
		json.erase(json.size() - 1);
	EXPECT_EQ("{\"asset\":{\"version\":\"2.0\"},\"nodes\":[{\"name\":\"A\",\"extras\":{\"other\":1,\"nel_props\":{\"instance.dont_export\":true}}},"
	          "{\"name\":\"B\",\"extras\":{\"nel_props\":{\"instance.dont_export\":true}}}],"
	          "\"materials\":[{\"name\":\"M\",\"extras\":{\"nel_flags\":4}}],\"buffers\":[{\"byteLength\":7}]}",
	    json);
	// the binary chunk, its header included, byte for byte
	ASSERT_TRUE(after.HasBin);
	EXPECT_EQ(bytes.substr(before.JsonEnd), out.substr(after.JsonEnd));
	// the edits taken back: the file as it was, every byte
	NLGLTF::CGltfExtrasPatch back;
	ASSERT_TRUE(back.init(out, error)) << error;
	ASSERT_TRUE(back.setNodeExtrasMembers(0, TMembers(1, std::make_pair(std::string("nel_props"), (const CJsonValue *)NULL)), error)) << error;
	ASSERT_TRUE(back.setNodeExtrasMembers(1, TMembers(1, std::make_pair(std::string("nel_props"), (const CJsonValue *)NULL)), error)) << error;
	ASSERT_TRUE(back.setNelKeys(0, CJsonValue(CJsonValue::Object), error)) << error;
	std::string again;
	ASSERT_TRUE(back.apply(again, error)) << error;
	EXPECT_EQ(bytes, again);
}

// A JSON chunk whose length does not count the padding of the chunk: the saver writes a container held to the format,
// with the chunks after it from where they start (after the padding, or right after the text), byte for byte
TEST(CUTNelGltfContainer, TheSaverWritesARightContainerFromAJsonChunkWhoseLengthIsNotPadded)
{
	// (a text of a length that is no multiple of four)
	const std::string text = "{\"asset\":{\"version\":\"2.0\"},\"buffers\":[{\"byteLength\":8}],\"x\":1}";
	ASSERT_NE(0u, text.size() % 4);
	const std::string padding((4 - text.size() % 4) % 4, ' ');
	const std::string after = glbChunk(s_Bin, s_Buffer) + glbChunk(s_Other, "abcd");
	const std::string notCounted = glbU32((uint32)text.size()) + glbU32(s_Json) + text;
	struct SCase
	{
		const char *Name;
		std::string Bytes;
		std::string Chunks; // what follows the JSON chunk once written again
	};
	const SCase cases[] = {
		{ "the padding after the text", glbOfChunks(notCounted + padding + after), after },
		{ "the chunks right after the text", glbOfChunks(notCounted + after), after },
		{ "the padding and no chunk", glbOfChunks(notCounted + padding), "" },
		{ "nothing after the text", glbOfChunks(notCounted), "" },
	};
	for (const SCase &c : cases)
	{
		SCOPED_TRACE(c.Name);
		EXPECT_TRUE(has(refusal(c.Bytes), "which is no multiple of four")) << "a container the format does not allow, as written";
		NLGLTF::SGltfContainer container;
		std::string error, out;
		ASSERT_TRUE(NLGLTF::splitGltfBytes(c.Bytes, container, error)) << error;
		ASSERT_TRUE(NLGLTF::joinGltfBytes(c.Bytes, container, text, out, error)) << error;
		SGlbChunks chunks;
		ASSERT_TRUE(NLGLTF::readGlbChunks(out, chunks, error)) << error;
		EXPECT_EQ(text + padding, out.substr(chunks.JsonBegin, chunks.JsonEnd - chunks.JsonBegin));
		EXPECT_EQ(c.Chunks, out.substr(chunks.JsonEnd));
		EXPECT_EQ(!c.Chunks.empty(), chunks.HasBin);
		// and through the edit of the extras
		NLGLTF::CGltfExtrasPatch patch;
		ASSERT_TRUE(patch.init(c.Bytes, error)) << error;
		ASSERT_TRUE(patch.apply(out, error)) << error;
		ASSERT_TRUE(NLGLTF::readGlbChunks(out, chunks, error)) << error;
		EXPECT_EQ(c.Chunks, out.substr(chunks.JsonEnd));
	}
	// where the chunks after it start cannot be told (from neither place do they run whole to the end of the file): the
	// saver writes nothing, and says why
	const std::string neither = glbOfChunks(notCounted + padding + std::string(5, 'x'));
	NLGLTF::SGltfContainer container;
	std::string error, out;
	ASSERT_TRUE(NLGLTF::splitGltfBytes(neither, container, error)) << error;
	EXPECT_FALSE(NLGLTF::joinGltfBytes(neither, container, text, out, error));
	EXPECT_EQ(NLMISC::toString("The JSON chunk of the .glb gives %u bytes, which is no multiple of four, and where the chunk after it starts cannot be told "
	                           "from the bytes: write the .glb again with each chunk padded to four bytes, as the format asks",
	              (uint)text.size()),
	    error);
}

/* end of file */
