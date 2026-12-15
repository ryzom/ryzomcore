/**
 * \file ut_mesh_utils_glb.test.cpp
 * \brief The route of a glTF of the .max converter in mesh_utils whatever its container: the one check that tells a
 * marked file (checkNelGltfBytes), .glb twins of converter files that export what their .gltf exports, the buffers
 * the exact route reads (files, base64 data URIs, the binary chunk of a .glb, further buffers), the files it
 * refuses with the reason, and a name that does not fit the bytes.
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
#include <nel/misc/base64.h>
#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/mem_stream.h>
#include <nel/misc/o_xml.h>
#include <nel/misc/path.h>
// (mesh_utils.h holds smart pointers of shapes)
#include <nel/3d/shape.h>
#include <nel/3d/animation.h>
#include <nel/3d/bone.h>
#include <nel/3d/flare_shape.h>
#include <nel/3d/lod_character_shape.h>
#include <nel/3d/mesh_base.h>
#include <nel/3d/mesh_multi_lod.h>
#include <nel/3d/register_3d.h>
#include <nel/3d/scene_group.h>
#include <nel/3d/skeleton_shape.h>
#include <nel/3d/skeleton_weight.h>
#include <nel/3d/track.h>
#include <nel/3d/vegetable_shape.h>
#include <nel/3d/zone.h>
#include <nel/ligo/zone_bank.h>
#include <nel/pacs/collision_mesh_build.h>
#include <nel/pacs/primitive_block.h>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <map>
#include <memory>
#include <new>
#include <regex>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "../3d/mesh_utils/gltf_nel_scene.h"
#include "../3d/mesh_utils/mesh_utils.h"
#include "../3d/nel_gltf/gltf_json_patch.h"
#include "../3d/nel_gltf/hex_blob.h"
#include "../3d/nel_gltf/json_value.h"
#include "../3d/nel_gltf/shape_export_bytes.h"
#include "ut_glb_pack.h"
#include "ut_pipeline_scratch.h"

using NLUTPIPELINE::CScratchDir;

// ---------------------------------------------------------------------------------------------
// The memory the program holds, for the tests of what the exact route reads: the global allocation functions are
// replaced for the whole test program. They hand out what malloc gives, count the bytes held and the most held at once,
// and refuse an allocation from a size on while a test asks for that (s_RefuseFrom, 0: none).

namespace {

std::atomic<size_t> s_Held(0);
std::atomic<size_t> s_MostHeld(0);
std::atomic<size_t> s_RefuseFrom(0);

// (the size before the block, in a header that keeps the alignment malloc gives)
const size_t s_Header = 16;

} // namespace

void *operator new(size_t size)
{
	const size_t refuse = s_RefuseFrom.load();
	if (refuse && size >= refuse)
		throw std::bad_alloc();
	void *block = malloc(size + s_Header);
	if (!block)
		throw std::bad_alloc();
	*(size_t *)block = size;
	const size_t held = s_Held.fetch_add(size) + size;
	size_t most = s_MostHeld.load();
	while (held > most && !s_MostHeld.compare_exchange_weak(most, held))
	{
	}
	return (char *)block + s_Header;
}

void operator delete(void *p) noexcept
{
	if (!p)
		return;
	void *block = (char *)p - s_Header;
	s_Held.fetch_sub(*(size_t *)block);
	free(block);
}

void *operator new[](size_t size)
{
	return operator new(size);
}

void operator delete[](void *p) noexcept
{
	operator delete(p);
}

void operator delete(void *p, size_t) noexcept
{
	operator delete(p);
}

void operator delete[](void *p, size_t) noexcept
{
	operator delete(p);
}

void *operator new(size_t size, const std::nothrow_t &) noexcept
{
	try
	{
		return operator new(size);
	}
	catch (const std::bad_alloc &)
	{
		return nullptr;
	}
}

void *operator new[](size_t size, const std::nothrow_t &) noexcept
{
	try
	{
		return operator new(size);
	}
	catch (const std::bad_alloc &)
	{
		return nullptr;
	}
}

void operator delete(void *p, const std::nothrow_t &) noexcept
{
	operator delete(p);
}

void operator delete[](void *p, const std::nothrow_t &) noexcept
{
	operator delete(p);
}

namespace {

// One triangle: positions, normals, indices (uint16, padded): 80 bytes
const char *const s_Triangle = "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAAAAAAAAAAAAAAAIA/AAAAAAAAAAAAAIA/AAAAAAAAAAAAAIA/AAABAAIAAAA=";

/// A glTF of one triangle node; assetExtras: the members of asset.extras ("" for none), buffers: the "buffers" array,
/// moreViews: bufferViews after the three of the triangle (each with a comma before it)
std::string triangleGltf(const std::string &assetExtras, const std::string &buffers, const std::string &moreViews = std::string())
{
	return "{\"asset\":{\"version\":\"2.0\"" + (assetExtras.empty() ? std::string() : ",\"extras\":{" + assetExtras + "}")
	    + "},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],\"nodes\":[{\"name\":\"Tri\",\"mesh\":0}],"
	      "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"NORMAL\":1},\"indices\":2}]}],"
	      "\"buffers\":"
	    + buffers
	    + ",\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":36},{\"buffer\":0,\"byteOffset\":36,\"byteLength\":36},"
	      "{\"buffer\":0,\"byteOffset\":72,\"byteLength\":6}"
	    + moreViews
	    + "],"
	      "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\",\"min\":[0,0,0],\"max\":[1,1,0]},"
	      "{\"bufferView\":1,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"},"
	      "{\"bufferView\":2,\"componentType\":5123,\"count\":3,\"type\":\"SCALAR\"}]}";
}

std::string dataUri(const std::string &base64)
{
	return "{\"byteLength\":80,\"uri\":\"data:application/octet-stream;base64," + base64 + "\"}";
}

const char *const s_Marked = "\"nel_source\":\"a.max\"";

/// The files under a folder, by their path relative to it, with their bytes
std::map<std::string, std::string> filesUnder(const std::string &dir)
{
	std::map<std::string, std::string> out;
	std::vector<std::string> files;
	if (NLMISC::CFile::isDirectory(dir))
		NLMISC::CPath::getPathContent(dir, true, false, true, files, nullptr, true);
	for (const std::string &f : files)
	{
		std::string bytes;
		NLUTGLB::readFileBytes(f, bytes);
		out[f.substr(dir.size())] = bytes;
	}
	return out;
}

/// Settings that write every output of the exact route into folders of their own under out
CMeshUtilsSettings exportSettings(const std::string &source, const std::string &out)
{
	CMeshUtilsSettings s;
	s.SourceFilePath = source;
	s.DestinationDirectoryPath = out + "shape/";
	s.ShapeCoarseDirectoryPath = out + "coarse/";
	s.IGDirectoryPath = out + "ig/";
	s.AnimDirectoryPath = out + "anim/";
	s.ShapeAnimDirectoryPath = out + "shape_anim/";
	s.ZoneDirectoryPath = out + "zone/";
	return s;
}

/// exportScene with its stderr
int exportCaptured(const CMeshUtilsSettings &settings, std::string &err)
{
	testing::internal::CaptureStderr();
	const int ret = exportScene(settings);
	err = testing::internal::GetCapturedStderr();
	return ret;
}

/// The lines of a text that start with prefix
std::vector<std::string> linesStartingWith(const std::string &text, const std::string &prefix)
{
	std::vector<std::string> lines, out;
	NLMISC::explode(text, std::string("\n"), lines, true);
	for (const std::string &l : lines)
		if (l.compare(0, prefix.size(), prefix) == 0)
			out.push_back(l);
	return out;
}

/// The glTF files of the .max converter in NEL_GLTF_SAMPLE_DIR with their sizes, smallest first; empty without it
std::vector<std::pair<size_t, std::string>> converterSamples()
{
	std::vector<std::pair<size_t, std::string>> out;
	const char *dir = getenv("NEL_GLTF_SAMPLE_DIR");
	if (!dir || !*dir)
		return out;
	std::vector<std::string> files;
	NLMISC::CPath::getPathContent(dir, true, false, true, files, nullptr, true);
	for (const std::string &f : files)
		if (NLMISC::toLowerAscii(NLMISC::CFile::getExtension(f)) == "gltf")
			out.push_back(std::make_pair((size_t)NLMISC::CFile::getFileSize(f), f));
	std::sort(out.begin(), out.end());
	return out;
}

/// Copies a converter glTF and the .bin it names into a folder; the copy's path
std::string copyConverterFile(const std::string &gltf, const std::string &folder)
{
	NLMISC::CFile::createDirectoryTree(folder);
	const std::string copy = folder + NLMISC::CFile::getFilename(gltf);
	NLMISC::CFile::copyFile(copy, gltf);
	std::string text, uri, without, error;
	NLUTGLB::readFileBytes(gltf, text);
	if (NLUTGLB::gltfTextWithoutBufferUri(text, uri, without, error))
		NLMISC::CFile::copyFile(folder + uri, NLMISC::CFile::getPath(gltf) + uri);
	return copy;
}

/// The text of a converter glTF with its "buffers" array replaced, and when allToSecond every bufferView on the second
/// buffer (the converter writes them all on the first). False with the reason for a text not laid out so.
bool withBuffers(const std::string &gltfText, const std::string &buffers, bool allToSecond, std::string &out, std::string &error)
{
	std::string uri, without;
	if (!NLUTGLB::gltfTextWithoutBufferUri(gltfText, uri, without, error))
		return false;
	const std::string::size_type begin = gltfText.find("\"buffers\":[");
	const std::string::size_type end = begin == std::string::npos ? begin : gltfText.find(']', begin);
	if (end == std::string::npos || gltfText.find("\"buffers\":[", begin + 1) != std::string::npos)
	{
		error = "the text has not one \"buffers\" array";
		return false;
	}
	out = gltfText.substr(0, begin) + "\"buffers\":" + buffers + gltfText.substr(end + 1);
	if (!allToSecond)
		return true;
	// (a bufferView holds no array: the first ']' ends the array of them)
	const std::string::size_type views = out.find("\"bufferViews\":[");
	const std::string::size_type viewsEnd = views == std::string::npos ? views : out.find(']', views);
	if (viewsEnd == std::string::npos)
	{
		error = "the text has no \"bufferViews\" array";
		return false;
	}
	std::string array = out.substr(views, viewsEnd - views);
	for (std::string::size_type at = array.find("\"buffer\":0"); at != std::string::npos; at = array.find("\"buffer\":0", at))
		array.replace(at, 10, "\"buffer\":1");
	out = out.substr(0, views) + array + out.substr(viewsEnd);
	NLGLTF::CJsonValue root;
	if (!root.parse(out, &error))
		return false;
	const NLGLTF::CJsonValue *list = root.get("bufferViews");
	for (size_t i = 0; list && i < list->size(); ++i)
	{
		if (list->at(i)->getInt("buffer", -1) != 1)
		{
			error = NLMISC::toString("bufferView %u is not on the second buffer", (uint)i);
			return false;
		}
	}
	return true;
}

class CUTMeshUtilsGlb : public testing::Test
{
protected:
	CUTMeshUtilsGlb()
	    : m_Scratch("mesh_utils_glb")
	{
	}

	CScratchDir m_Scratch;
};

} // namespace

TEST_F(CUTMeshUtilsGlb, TheCheckTellsTheMarkByTheJsonAlone)
{
	const std::string bin = NLMISC::base64::decode(s_Triangle);
	ASSERT_EQ(80u, bin.size());
	const std::string marked = triangleGltf(s_Marked, "[" + dataUri(s_Triangle) + "]");
	const std::string glbJson = triangleGltf(s_Marked, "[{\"byteLength\":80}]");
	const std::string glbRemedy = "Make the .glb again from the .gltf and the .bin the converter wrote (the .bin as its binary chunk, the buffer without a \"uri\"), "
	                              "or export those";
	struct SCase
	{
		const char *Name;
		std::string Bytes;
		TNelGltfMark Mark;
		std::string Problem; // "" for none
		const char *Mismatch; // "" for none
		std::string Warning; // "" for none
	};
	const SCase cases[] = {
		{ "plain.gltf", triangleGltf("", "[" + dataUri(s_Triangle) + "]"), NelGltfNotMarked, "", "", "" },
		{ "plain.glb", NLUTGLB::glbOf(triangleGltf("", "[{\"byteLength\":80}]"), bin), NelGltfNotMarked, "", "", "" },
		{ "marked.gltf", marked, NelGltfMarked, "", "", "" },
		{ "marked.glb", NLUTGLB::glbOf(glbJson, bin), NelGltfMarked, "", "", "" },
		// the name admits the file, the bytes say what it is
		{ "marked.obj", marked, NelGltfNotMarked, "", "", "" },
		{ "MARKED.GLB", NLUTGLB::glbOf(glbJson, bin), NelGltfMarked, "", "", "" },
		{ "binary.gltf", NLUTGLB::glbOf(glbJson, bin), NelGltfMarked, "", "it is a binary glTF (a .glb) named .gltf: it is read as the .glb it is. Rename it to .glb", "" },
		{ "text.glb", marked, NelGltfMarked, "", "it is a glTF text named .glb: it is read as the .gltf it is, with the buffers it names. Rename it to .gltf", "" },
		// what cannot be read once the mark is read is the problem of a marked file
		{ "nobin.gltf", triangleGltf(s_Marked, "[{\"byteLength\":80,\"uri\":\"nobin.bin\"}]"), NelGltfMarked,
		    "buffer 0 is the file '" + m_Scratch.dir() + "nobin.bin', which is not there: put the .bin the converter wrote beside the file", "", "" },
		// a file with the mark is the converter's whatever its buffers hold: the reader refuses it with its message
		{ "bufferobject.gltf", triangleGltf(s_Marked, "{\"byteLength\":80}"), NelGltfMarked,
		    "its \"buffers\" member is not an array. Write the file again with the converter", "", "" },
		{ "bufferobject.glb", NLUTGLB::glbOf(triangleGltf(s_Marked, "{\"byteLength\":80}"), bin), NelGltfMarked,
		    "its \"buffers\" member is not an array. Make the .glb again from the .gltf and the .bin the converter wrote (the .bin as its binary chunk, the buffer without a \"uri\"), or export those", "", "" },
		{ "buffersnull.gltf", triangleGltf(s_Marked, "null"), NelGltfMarked,
		    "its \"buffers\" member is not an array. Write the file again with the converter", "", "" },
		{ "bufferstext.gltf", triangleGltf(s_Marked, "\"x\""), NelGltfMarked,
		    "its \"buffers\" member is not an array. Write the file again with the converter", "", "" },
		// a buffer no view names is not looked at
		{ "unnamed.gltf", triangleGltf(s_Marked, "[" + dataUri(s_Triangle) + ",{\"byteLength\":80,\"uri\":\"nobin.bin\"},4]"), NelGltfMarked, "", "", "" },
		// what is read in a way the format does not quite give: read, with a warning
		{ "longchunk.glb", NLUTGLB::glbOfChunks(NLUTGLB::glbChunk(0x4E4F534A, glbJson + std::string((4 - glbJson.size() % 4) % 4, ' ')) + NLUTGLB::glbChunk(0x004E4942, bin + std::string(8, '\0'))),
		    NelGltfMarked, "", "", "the binary chunk of the .glb has 88 bytes and buffer 0 80: the first 80 are read (the chunk is the buffer, padded to four bytes). " + glbRemedy },
		{ "uri_and_chunk.glb", NLUTGLB::glbOf(triangleGltf(s_Marked, "[" + dataUri(s_Triangle) + "]"), bin), NelGltfMarked, "", "",
		    "the first buffer of the .glb names a data URI, so its binary chunk is not read: the binary chunk is the first buffer when that has no \"uri\". " + glbRemedy },
		// the JSON cannot be read: nobody can tell
		{ "broken.gltf", "{\"asset\":{\"extras\":{\"nel_source\":\"a.max\"}", NelGltfUnknown, "", "", "" },
		{ "broken.glb", NLUTGLB::glbOf("{\"asset\":{\"extras\":{\"nel_source\":", bin), NelGltfUnknown, "", "", "" },
		{ "cut.glb", NLUTGLB::glbOf(glbJson, bin).substr(0, 40), NelGltfUnknown, "", "", "" },
	};
	for (const SCase &c : cases)
	{
		SCOPED_TRACE(c.Name);
		SNelGltfCheck check;
		checkNelGltfBytes(m_Scratch.dir() + c.Name, c.Bytes, check);
		EXPECT_EQ(c.Mark, check.Mark) << check.Problem;
		if (c.Mark == NelGltfUnknown)
			EXPECT_FALSE(check.Problem.empty()) << "the reason it cannot be told";
		else
			EXPECT_EQ(c.Problem, check.Problem);
		EXPECT_EQ(std::string(c.Mismatch), check.NameMismatch);
		EXPECT_EQ(c.Warning.empty() ? std::vector<std::string>() : std::vector<std::string>(1, c.Warning), check.Warnings);
		// the file on disk is told the same
		m_Scratch.write(c.Name, c.Bytes);
		SNelGltfCheck onDisk;
		checkNelGltfFile(m_Scratch.dir() + c.Name, onDisk);
		EXPECT_EQ(check.Mark, onDisk.Mark);
		EXPECT_EQ(check.Problem, onDisk.Problem);
		EXPECT_EQ(c.Mark == NelGltfMarked, isNelGltfFile(m_Scratch.dir() + c.Name));
	}
	// a file that cannot be read cannot be told
	SNelGltfCheck missing;
	checkNelGltfFile(m_Scratch.dir() + "missing.glb", missing);
	EXPECT_EQ(NelGltfUnknown, missing.Mark);
	EXPECT_EQ("the file cannot be opened for reading", missing.Problem);
}

namespace {

/// A rule that refuses every file
class CRefuseAll : public IMeshUtilsFileAccess
{
public:
	bool allowFile(const std::string &path, std::string &reason) const override
	{
		m_Asked.push_back(path);
		reason = "refused";
		return false;
	}
	mutable std::vector<std::string> m_Asked;
};

} // namespace

TEST_F(CUTMeshUtilsGlb, TheCheckLooksAtNoFileTheRuleRefuses)
{
	// the buffer a .gltf names is looked for through the rule of the caller (the editor's), and only through it
	const std::string text = triangleGltf(s_Marked, "[{\"byteLength\":80,\"uri\":\"elsewhere.bin\"}]");
	CRefuseAll rule;
	SNelGltfCheck check;
	checkNelGltfBytes(m_Scratch.dir() + "a.gltf", text, check, &rule);
	EXPECT_EQ(NelGltfMarked, check.Mark);
	EXPECT_EQ("", check.Problem) << "a file the rule refuses is not looked at: the import says why";
	ASSERT_EQ(1u, rule.m_Asked.size());
	EXPECT_EQ(m_Scratch.dir() + "elsewhere.bin", rule.m_Asked[0]);
	checkNelGltfBytes(m_Scratch.dir() + "a.gltf", text, check);
	EXPECT_NE(std::string::npos, check.Problem.find("which is not there")) << check.Problem;
}

TEST_F(CUTMeshUtilsGlb, AGlbTwinOfConverterFilesExportsWhatTheGltfExports)
{
	const std::vector<std::pair<size_t, std::string>> samples = converterSamples();
	if (samples.empty())
		GTEST_SKIP() << "NEL_GLTF_SAMPLE_DIR is not set (the glTF files of the .max converter)";
	// the smallest files, and the smallest under 3 MB that holds each kind of output the file keeps as bytes
	std::vector<std::string> chosen;
	for (size_t i = 0; i < samples.size() && i < 6; ++i)
		chosen.push_back(samples[i].second);
	const char *kinds[] = { "nel_vertices", "nel_igs", "nel_cmbs", "nel_skel", "nel_anim", "nel_lmscene", "nel_zones", "nel_vegets", "nel_clods",
		"nel_pacs_prim", "nel_shape_anims" };
	std::vector<std::string> byKind;
	for (const char *kind : kinds)
	{
		const std::string key = std::string("\"") + kind + "\":";
		for (const std::pair<size_t, std::string> &s : samples)
		{
			if (s.first > 3000000)
				break;
			std::string text;
			if (!NLUTGLB::readFileBytes(s.second, text) || text.find(key) == std::string::npos)
				continue;
			if (std::find(chosen.begin(), chosen.end(), s.second) == chosen.end())
				chosen.push_back(s.second);
			byKind.push_back(s.second);
			break;
		}
	}
	uint shapes = 0, files = 0;
	for (size_t i = 0; i < chosen.size(); ++i)
	{
		SCOPED_TRACE(chosen[i]);
		const std::string folder = m_Scratch.mkdir(NLMISC::toString("twin%u", (uint)i));
		const std::string gltf = copyConverterFile(chosen[i], folder);
		const std::string glb = folder + NLMISC::CFile::getFilenameWithoutExtension(gltf) + "_twin.glb";
		std::string error;
		ASSERT_TRUE(NLUTGLB::packGltfFile(gltf, glb, error)) << error;
		// the container holds the .bin as its binary chunk, byte for byte
		{
			std::string bytes, text, uri, without, bin;
			ASSERT_TRUE(NLUTGLB::readFileBytes(glb, bytes));
			NLGLTF::SGlbChunks chunks;
			ASSERT_TRUE(NLGLTF::readGlbChunks(bytes, chunks, error)) << error;
			ASSERT_TRUE(NLUTGLB::readFileBytes(gltf, text));
			ASSERT_TRUE(NLUTGLB::gltfTextWithoutBufferUri(text, uri, without, error)) << error;
			ASSERT_TRUE(NLUTGLB::readFileBytes(folder + uri, bin));
			ASSERT_TRUE(chunks.HasBin);
			EXPECT_EQ(bin, bytes.substr(chunks.BinBegin, bin.size()));
		}
		ASSERT_TRUE(isNelGltfFile(glb));
		std::string errGltf, errGlb;
		const int retGltf = exportCaptured(exportSettings(gltf, folder + "out_gltf/"), errGltf);
		const int retGlb = exportCaptured(exportSettings(glb, folder + "out_glb/"), errGlb);
		EXPECT_EQ(retGltf, retGlb) << errGltf << "\n----\n"
		                           << errGlb;
		const std::map<std::string, std::string> a = filesUnder(folder + "out_gltf/");
		const std::map<std::string, std::string> b = filesUnder(folder + "out_glb/");
		// (a file chosen for an output it holds writes some: the comparison is of something)
		if (std::find(byKind.begin(), byKind.end(), chosen[i]) != byKind.end())
			EXPECT_FALSE(a.empty()) << errGltf;
		EXPECT_EQ(a.size(), b.size());
		for (const std::pair<const std::string, std::string> &f : a)
		{
			std::map<std::string, std::string>::const_iterator other = b.find(f.first);
			if (other == b.end())
			{
				ADD_FAILURE() << f.first << " is not written from the .glb";
				continue;
			}
			EXPECT_TRUE(f.second == other->second) << f.first << " differs";
			++files;
			if (NLMISC::toLowerAscii(NLMISC::CFile::getExtension(f.first)) == "shape")
				++shapes;
		}
		// the errors the route tells are those of the file, with its own path
		std::string expected = errGltf;
		for (std::string::size_type at = expected.find(gltf); at != std::string::npos; at = expected.find(gltf, at + glb.size()))
			expected.replace(at, gltf.size(), glb);
		EXPECT_EQ(linesStartingWith(expected, "ERROR:"), linesStartingWith(errGlb, "ERROR:"));
		NLUTPIPELINE::removeTree(folder);
	}
	EXPECT_LE(10u, chosen.size());
	EXPECT_LT(10u, files);
	EXPECT_LT(0u, shapes);
	RecordProperty("twins", (int)chosen.size());
	RecordProperty("files", (int)files);
}

// The build in memory of the shapes of a file of the converter (buildNelGltfShapes, what the material editor shows of such a file)
// gives the shapes the export writes, by the same code: each shape serialized as the export serializes it is the file the export
// wrote, the nodes of the levels of a multi-LOD shape are those of its LOD list, and every material of a mesh is a material of the
// file; the lines it says of the nodes are those the export prints of them
TEST_F(CUTMeshUtilsGlb, TheBuildInMemoryGivesTheShapesTheExportWrites)
{
	const std::vector<std::pair<size_t, std::string>> samples = converterSamples();
	if (samples.empty())
		GTEST_SKIP() << "NEL_GLTF_SAMPLE_DIR is not set (the glTF files of the .max converter)";
	// the smallest files with the data of a shape, and the smallest under 3 MB with a multi-LOD shape, a water, a remanence, a flare,
	// an MRM, a vertex program
	std::vector<std::string> chosen;
	for (size_t i = 0; i < samples.size() && chosen.size() < 12; ++i)
	{
		std::string text;
		if (NLUTGLB::readFileBytes(samples[i].second, text) && text.find("\"nel_shape_name\":") != std::string::npos)
			chosen.push_back(samples[i].second);
	}
	const char *kinds[] = { "\"nel_lod_count\":", "\"nel_shape_class\":\"water\"", "\"nel_shape_class\":\"remanence\"", "\"nel_shape_class\":\"flare\"",
		"\"nel_lod_mrm\":true", "\"vertex_program.type\":1" };
	for (const char *kind : kinds)
	{
		for (const std::pair<size_t, std::string> &s : samples)
		{
			if (s.first > 3000000)
				break;
			std::string text;
			if (!NLUTGLB::readFileBytes(s.second, text) || text.find(kind) == std::string::npos)
				continue;
			if (std::find(chosen.begin(), chosen.end(), s.second) == chosen.end())
				chosen.push_back(s.second);
			break;
		}
	}
	uint compared = 0, multiLod = 0, special = 0;
	for (size_t i = 0; i < chosen.size(); ++i)
	{
		SCOPED_TRACE(chosen[i]);
		const std::string out = m_Scratch.mkdir(NLMISC::toString("memory%u", (uint)i));
		std::string err;
		exportCaptured(exportSettings(chosen[i], out), err);
		SNelGltfBuild build;
		build.Path = chosen[i];
		std::vector<SNelGltfShape> shapes;
		std::vector<std::string> lines;
		std::string error;
		ASSERT_TRUE(buildNelGltfShapes(build, shapes, lines, error)) << error;
		// each shape is the file the export wrote, and the export wrote no other shape
		std::map<std::string, std::string> written = filesUnder(out + "shape/");
		const std::map<std::string, std::string> coarse = filesUnder(out + "coarse/");
		written.insert(coarse.begin(), coarse.end());
		size_t writtenShapes = 0;
		for (const std::pair<const std::string, std::string> &f : written)
			writtenShapes += NLMISC::toLowerAscii(NLMISC::CFile::getExtension(f.first)) == "shape" ? 1 : 0;
		EXPECT_EQ(writtenShapes, shapes.size()) << err;
		NLGLTF::CJsonValue root;
		{
			std::string text;
			ASSERT_TRUE(NLUTGLB::readFileBytes(chosen[i], text));
			ASSERT_TRUE(root.parse(text, &error)) << error;
		}
		const NLGLTF::CJsonValue *nodes = root.get("nodes");
		const NLGLTF::CJsonValue *materials = root.get("materials");
		for (const SNelGltfShape &shape : shapes)
		{
			SCOPED_TRACE(shape.ShapeName);
			ASSERT_TRUE(shape.Shape) << shape.Unread;
			EXPECT_EQ(NLSCENEPROPS::NodeGivesShape, shape.Switch);
			std::map<std::string, std::string>::const_iterator file = written.find(shape.ShapeName + ".shape");
			ASSERT_NE(written.end(), file) << "the export wrote no file of the shape";
			std::vector<uint8> bytes;
			ASSERT_TRUE(NLGLTF::shapeToExportFileBytes(shape.Shape, bytes, &error)) << error;
			EXPECT_TRUE(std::string(bytes.begin(), bytes.end()) == file->second) << "the shape built in memory is not the file the export wrote";
			++compared;
			const NLGLTF::CJsonValue *extras = nodes->at(shape.Node)->get("extras");
			ASSERT_TRUE(extras);
			EXPECT_EQ(extras->getString("nel_shape_name", ""), shape.ShapeName);
			if (NL3D::CMeshMultiLod *multi = dynamic_cast<NL3D::CMeshMultiLod *>(shape.Shape.getPtr()))
			{
				++multiLod;
				ASSERT_EQ(multi->getNumSlotMesh(), shape.Levels.size());
				// (the first level the node itself when its own mesh is a slot, the others nodes its LOD list names)
				std::set<std::string> listed;
				for (uint l = 0; l < 10; ++l)
					listed.insert(NLMISC::toLowerAscii(extras->getString(NLMISC::toString("nel_lod_name_%u", l).c_str(), "")));
				for (size_t l = 0; l < shape.Levels.size(); ++l)
				{
					const NLGLTF::CJsonValue *level = nodes->at(shape.Levels[l]);
					const NLGLTF::CJsonValue *levelExtras = level->get("extras");
					const std::string name = NLMISC::toLowerAscii(levelExtras ? levelExtras->getString("nel_name", level->getString("name", "")) : level->getString("name", ""));
					EXPECT_TRUE(shape.Levels[l] == shape.Node || listed.count(name)) << "level " << l << " is the node " << shape.Levels[l];
				}
			}
			else
			{
				EXPECT_TRUE(shape.Levels.empty());
			}
			if (NL3D::CMeshBase *mesh = dynamic_cast<NL3D::CMeshBase *>(shape.Shape.getPtr()))
			{
				ASSERT_EQ(mesh->getNbMaterial(), shape.Materials.size());
				for (size_t m = 0; m < shape.Materials.size(); ++m)
					EXPECT_TRUE(shape.Materials[m] >= 0 && materials && (size_t)shape.Materials[m] < materials->size()) << "material " << m;
			}
			else
			{
				++special;
				EXPECT_TRUE(shape.Materials.empty());
			}
		}
		// what it says of the nodes is what the export prints of them
		for (const std::string &line : lines)
			EXPECT_NE(std::string::npos, err.find(line + "\n")) << line;
		NLUTPIPELINE::removeTree(out);
	}
	EXPECT_LT(10u, compared);
	EXPECT_LT(0u, multiLod) << "no file of the sample under 3 MB has a multi-LOD shape";
	EXPECT_LT(0u, special) << "no file of the sample under 3 MB has a water, a remanence or a flare";
	RecordProperty("shapes", (int)compared);
}

// A node whose own switches keep it out of the export gives a shape of the build in memory only when the view asks for it, built as
// the export would build it without them, with the switch that keeps it out; the export says nothing of it
TEST_F(CUTMeshUtilsGlb, TheBuildInMemoryGivesTheShapeOfANodeKeptOutWhenAsked)
{
	const std::vector<std::pair<size_t, std::string>> samples = converterSamples();
	if (samples.empty())
		GTEST_SKIP() << "NEL_GLTF_SAMPLE_DIR is not set (the glTF files of the .max converter)";
	// the smallest file under 3 MB with a collision mesh of its own switch
	std::string chosen;
	for (const std::pair<size_t, std::string> &s : samples)
	{
		std::string text;
		if (s.first > 3000000)
			break;
		if (NLUTGLB::readFileBytes(s.second, text) && text.find("\"collision.mesh\":true") != std::string::npos)
		{
			chosen = s.second;
			break;
		}
	}
	if (chosen.empty())
		GTEST_SKIP() << "no file of the sample under 3 MB has a collision mesh";
	SNelGltfBuild build;
	build.Path = chosen;
	std::vector<SNelGltfShape> exported, all;
	std::vector<std::string> linesExported, linesAll;
	std::string error;
	ASSERT_TRUE(buildNelGltfShapes(build, exported, linesExported, error)) << error;
	build.UnexportedShapes = true;
	ASSERT_TRUE(buildNelGltfShapes(build, all, linesAll, error)) << error;
	EXPECT_EQ(linesExported, linesAll);
	ASSERT_LT(exported.size(), all.size());
	uint collision = 0;
	for (const SNelGltfShape &shape : all)
	{
		if (shape.Switch == NLSCENEPROPS::NodeGivesShape)
			continue;
		EXPECT_TRUE(shape.Shape) << shape.ShapeName;
		collision += shape.Switch == NLSCENEPROPS::NodeCollisionMesh || shape.Switch == NLSCENEPROPS::NodeCollisionMeshExterior ? 1 : 0;
		for (const SNelGltfShape &e : exported)
			EXPECT_NE(e.Node, shape.Node) << shape.ShapeName;
	}
	EXPECT_LT(0u, collision);
}

// A shape a file of the converter holds as the bytes of its file (nel_shape_blob, which the converter writes for a water, a remanence or
// a flare whose parameters do not give it back), here that of such a node of the smallest file under 3 MB with one, put in the extras of
// the node as its bytes: the build in memory takes it when the bytes hold the shape and nothing after it, and gives the node no shape,
// with why, when they hold more or are cut; the export writes the bytes then, and else no file of the node, with an error that names
// the file, the node, the member and why, and fails, the other outputs of the file written
TEST_F(CUTMeshUtilsGlb, TheBuildInMemoryTakesAShapeHeldAsItsBytesWhenTheyHoldItAlone)
{
	const std::vector<std::pair<size_t, std::string>> samples = converterSamples();
	if (samples.empty())
		GTEST_SKIP() << "NEL_GLTF_SAMPLE_DIR is not set (the glTF files of the .max converter)";
	std::string chosen, text;
	for (const std::pair<size_t, std::string> &s : samples)
	{
		if (s.first > 3000000)
			break;
		if (NLUTGLB::readFileBytes(s.second, text)
		    && (text.find("\"nel_shape_class\":\"water\"") != std::string::npos || text.find("\"nel_shape_class\":\"remanence\"") != std::string::npos
		        || text.find("\"nel_shape_class\":\"flare\"") != std::string::npos))
		{
			chosen = s.second;
			break;
		}
	}
	if (chosen.empty())
		GTEST_SKIP() << "no file of the sample under 3 MB has a water, a remanence or a flare";
	SNelGltfBuild build;
	build.Path = chosen;
	std::vector<SNelGltfShape> shapes;
	std::vector<std::string> lines;
	std::string error;
	ASSERT_TRUE(buildNelGltfShapes(build, shapes, lines, error)) << error;
	// the bytes of the file of the first such shape, as the export writes it
	uint node = 0;
	std::string shapeName;
	std::vector<uint8> bytes;
	for (const SNelGltfShape &shape : shapes)
	{
		if (!bytes.empty() || !shape.Shape || dynamic_cast<NL3D::CMeshBase *>(shape.Shape.getPtr()))
			continue;
		node = shape.Node;
		shapeName = shape.ShapeName;
		ASSERT_TRUE(NLGLTF::shapeToExportFileBytes(shape.Shape, bytes, &error)) << error;
	}
	ASSERT_FALSE(bytes.empty()) << "no water, remanence or flare is built";
	std::string nodeName;
	{
		NLGLTF::CJsonValue root;
		ASSERT_TRUE(root.parse(text, &error)) << error;
		nodeName = root.get("nodes")->at(node)->getString("name", "");
	}
	std::vector<uint8> followed(bytes), cut(bytes.begin(), bytes.begin() + bytes.size() / 2);
	followed.insert(followed.end(), 4, 0);
	// the outputs of the file with the bytes whole
	std::map<std::string, std::string> wholeOutputs;
	const struct
	{
		const char *Name;
		const std::vector<uint8> *Bytes;
		/// why the node has no shape, nullptr where it has one, empty for any reason
		const char *Why;
	} cases[] = { { "whole", &bytes, nullptr }, { "followed", &followed, "4 bytes follow the shape" }, { "cut", &cut, "" } };
	for (const auto &c : cases)
	{
		SCOPED_TRACE(c.Name);
		// the file with the bytes of the case in the extras of the node
		NLGLTF::CGltfExtrasPatch patch;
		ASSERT_TRUE(patch.init(text, error)) << error;
		NLGLTF::CJsonValue blob;
		blob.setString(NLGLTF::bytesToHex(*c.Bytes));
		const std::vector<std::pair<std::string, const NLGLTF::CJsonValue *>> members(1, std::make_pair(std::string("nel_shape_blob"), &blob));
		ASSERT_TRUE(patch.setNodeExtrasMembers(node, members, error)) << error;
		std::string patched = text;
		ASSERT_TRUE(patch.apply(patched, error)) << error;
		build.Bytes = &patched;
		ASSERT_TRUE(buildNelGltfShapes(build, shapes, lines, error)) << error;
		const SNelGltfShape *built = nullptr;
		for (const SNelGltfShape &shape : shapes)
			if (shape.Node == node)
				built = &shape;
		ASSERT_TRUE(built) << "the node gives no shape of the build in memory";
		if (!c.Why)
		{
			ASSERT_TRUE(built->Shape) << built->Unread;
			std::vector<uint8> again;
			ASSERT_TRUE(NLGLTF::shapeToExportFileBytes(built->Shape, again, &error)) << error;
			EXPECT_TRUE(again == bytes) << "the shape read is not the one of the bytes";
		}
		else
		{
			EXPECT_FALSE(built->Shape) << "a shape is taken from bytes that do not hold it alone";
			EXPECT_FALSE(built->Unread.empty());
			if (*c.Why)
				EXPECT_EQ(std::string(c.Why), built->Unread);
		}
		// the export writes the bytes that hold the shape alone as they are, and no file of the others
		const std::string rel = std::string("blob_") + c.Name + "/";
		const std::string folder = m_Scratch.mkdir(rel);
		copyConverterFile(chosen, folder);
		const std::string copy = m_Scratch.write(rel + NLMISC::CFile::getFilename(chosen), patched);
		std::string err;
		const int ret = exportCaptured(exportSettings(copy, folder + "out/"), err);
		std::map<std::string, std::string> outputs = filesUnder(folder + "out/");
		const std::string shapeFile = "shape/" + shapeName + ".shape";
		if (!c.Why)
		{
			EXPECT_EQ(EXIT_SUCCESS, ret) << err;
			ASSERT_TRUE(outputs.count(shapeFile)) << err;
			EXPECT_TRUE(outputs[shapeFile] == std::string(c.Bytes->begin(), c.Bytes->end())) << "the export does not write the bytes as they are";
			wholeOutputs = outputs;
			continue;
		}
		EXPECT_EQ(EXIT_FAILURE, ret) << err;
		EXPECT_FALSE(outputs.count(shapeFile)) << "a shape file is written of bytes that do not hold the shape alone";
		const std::vector<std::string> errors = linesStartingWith(err, "ERROR: ");
		ASSERT_EQ(1u, errors.size()) << err;
		EXPECT_NE(std::string::npos, errors[0].find(copy)) << errors[0];
		EXPECT_NE(std::string::npos, errors[0].find("node '" + nodeName + "'")) << errors[0];
		EXPECT_NE(std::string::npos, errors[0].find(NLMISC::toString("nodes[%u].extras.nel_shape_blob", node))) << errors[0];
		EXPECT_NE(std::string::npos, errors[0].find("does not read (" + (*c.Why ? std::string(c.Why) : built->Unread) + ")")) << errors[0];
		EXPECT_NE(std::string::npos, errors[0].find("Write the file again with the converter")) << errors[0];
		// the other outputs of the file are written
		ASSERT_FALSE(wholeOutputs.empty());
		std::map<std::string, std::string> others = wholeOutputs;
		others.erase(shapeFile);
		EXPECT_TRUE(outputs == others) << "the file without the shape of the node does not export whole";
	}
}

/// The bytes of an animation of one track of a default value, named name, as NeL writes the file
std::vector<uint8> animationBytes(const std::string &name)
{
	NL3D::CAnimation animation;
	NL3D::CTrackDefaultVector *track = new NL3D::CTrackDefaultVector();
	track->setDefaultValue(NLMISC::CVector(1.f, 2.f, 3.f));
	animation.addTrack(name, track);
	NLMISC::CMemStream stream(false);
	animation.serial(stream);
	return std::vector<uint8>(stream.buffer(), stream.buffer() + stream.length());
}

/// The bytes of a skeleton weight template of one node, as NeL writes the file
std::vector<uint8> skeletonWeightBytes()
{
	NL3D::CSkeletonWeight weight;
	NL3D::CSkeletonWeight::TNodeArray nodes(1);
	nodes[0].Name = "Bip01.rotquat";
	nodes[0].Weight = 1.f;
	weight.build(nodes);
	NLMISC::CMemStream stream(false);
	weight.serial(stream);
	return std::vector<uint8>(stream.buffer(), stream.buffer() + stream.length());
}

// The default animations of the shapes a file of the converter holds (nel_shape_anims): the export writes each whose bytes hold the
// animation alone, as the load of the material editor reads them, and no file of one cut short or whose name of a track names a track
// the animation does not have, with an error for each that names the file, the node, the entry and why, and fails; the other outputs
// of the file are written
TEST_F(CUTMeshUtilsGlb, TheExportWritesADefaultAnimationOnlyWhenItsBytesHoldItAlone)
{
	const std::vector<uint8> whole = animationBytes("pos");
	const std::vector<uint8> cut(whole.begin(), whole.begin() + whole.size() / 2);
	// the name of the track and the number of its track after it: the third track of an animation of one
	std::vector<uint8> far = whole;
	{
		const std::string bytes(far.begin(), far.end());
		const std::string::size_type at = bytes.find("pos");
		ASSERT_NE(std::string::npos, at);
		ASSERT_EQ(std::string::npos, bytes.find("pos", at + 1));
		ASSERT_LE(at + 3 + 4, far.size());
		far[at + 3] = 2;
	}
	std::vector<uint8> followed = whole;
	followed.insert(followed.end(), 3, 0);
	// what the readers say of each, as the load of the editor reads them
	std::string why;
	NL3D::CAnimation *read = readNelGltfShapeAnimationBytes(whole, why);
	ASSERT_TRUE(read) << why;
	delete read;
	EXPECT_FALSE(readNelGltfShapeAnimationBytes(cut, why));
	EXPECT_FALSE(why.empty());
	const std::string cutWhy = why;
	EXPECT_FALSE(readNelGltfShapeAnimationBytes(far, why));
	EXPECT_NE(std::string::npos, why.find("the track 'pos' is number 2 of 1 tracks")) << why;
	const std::string farWhy = why;
	EXPECT_FALSE(readNelGltfShapeAnimationBytes(followed, why));
	EXPECT_EQ("3 bytes follow the animation", why);
	// a file with the four, and another output of the file (its skeleton weight template, written as it is)
	const std::vector<uint8> swt = skeletonWeightBytes();
	const std::string anims = "\"nel_shape_anims\":[{\"name\":\"tri\",\"data\":\"" + NLGLTF::bytesToHex(whole) + "\"},{\"name\":\"cut\",\"data\":\""
	    + NLGLTF::bytesToHex(cut) + "\"},{\"name\":\"far\",\"data\":\"" + NLGLTF::bytesToHex(far) + "\"},{\"name\":\"followed\",\"data\":\""
	    + NLGLTF::bytesToHex(followed) + "\"}],\"nel_swt\":{\"name\":\"tri\",\"data\":\"" + NLGLTF::bytesToHex(swt) + "\"}";
	const std::string path = m_Scratch.write("anims/tri.gltf", triangleGltf(std::string(s_Marked) + "," + anims, "[" + dataUri(s_Triangle) + "]"));
	const std::string out = m_Scratch.dir() + "anims/out/";
	std::string err;
	EXPECT_EQ(EXIT_FAILURE, exportCaptured(exportSettings(path, out), err)) << err;
	const std::vector<std::string> errors = linesStartingWith(err, "ERROR: ");
	ASSERT_EQ(3u, errors.size()) << err;
	const struct
	{
		const char *Node;
		uint Entry;
		std::string Why;
	} refused[] = { { "cut", 1, cutWhy }, { "far", 2, farWhy }, { "followed", 3, "3 bytes follow the animation" } };
	for (size_t i = 0; i < 3; ++i)
	{
		SCOPED_TRACE(refused[i].Node);
		EXPECT_NE(std::string::npos, errors[i].find(path)) << errors[i];
		EXPECT_NE(std::string::npos, errors[i].find(std::string("node '") + refused[i].Node + "'")) << errors[i];
		EXPECT_NE(std::string::npos, errors[i].find(NLMISC::toString("asset.extras.nel_shape_anims[%u]", refused[i].Entry))) << errors[i];
		EXPECT_NE(std::string::npos, errors[i].find("does not read (" + refused[i].Why + ")")) << errors[i];
		EXPECT_NE(std::string::npos, errors[i].find("Write the file again with the converter")) << errors[i];
	}
	// the animation that reads, as it is, and the other output of the file
	std::map<std::string, std::string> outputs = filesUnder(out);
	ASSERT_EQ(2u, outputs.size()) << err;
	EXPECT_TRUE(outputs["shape_anim/tri.anim"] == std::string(whole.begin(), whole.end()));
	EXPECT_TRUE(outputs["shape/tri.swt"] == std::string(swt.begin(), swt.end()));
}

namespace {

/// An output of another process a file of the converter holds as the bytes of its file: the member of the asset extras,
/// whether it is a list of entries, the folder of exportSettings it is written to, the extension of its file, the words of
/// the error line, and the bytes NeL writes of one
struct SOtherOutput
{
	const char *Member;
	bool List;
	const char *Folder;
	const char *Ext;
	const char *What;
	std::vector<uint8> Bytes;
	/// whether the bytes are XML, which a reader parses (no count of bytes after the object)
	bool Xml;
};

/// The bytes of each kind as NeL writes the file: its serial into memory (through COXml for the two the exports write as XML)
std::vector<SOtherOutput> otherOutputs()
{
	NL3D::registerSerial3d();
	std::vector<SOtherOutput> out;
	const auto binary = [](auto &object) {
		NLMISC::CMemStream stream(false);
		object.serial(stream);
		return std::vector<uint8>(stream.buffer(), stream.buffer() + stream.length());
	};
	const auto xml = [](auto &object) {
		NLMISC::CMemStream stream(false);
		NLMISC::COXml text;
		text.init(&stream, "1.0");
		object.serial(text);
		text.flush();
		return std::vector<uint8>(stream.buffer(), stream.buffer() + stream.length());
	};
	{
		NL3D::CInstanceGroup ig;
		NL3D::CInstanceGroup::TInstanceArray instances(1);
		instances[0].Name = "tri";
		instances[0].InstanceName = "tri";
		ig.build(NLMISC::CVector::Null, instances, std::vector<NL3D::CCluster>(), std::vector<NL3D::CPortal>());
		out.push_back({ "nel_igs", true, "ig/", ".ig", "instance group", binary(ig), false });
	}
	out.push_back({ "nel_anim", false, "anim/", ".anim", "animation", animationBytes("pos"), false });
	{
		NL3D::CVegetableShape veget;
		out.push_back({ "nel_vegets", true, "shape/", ".veget", "vegetable", binary(veget), false });
	}
	{
		NL3D::CLodCharacterShapeBuild clod;
		out.push_back({ "nel_clods", true, "shape/", ".clod", "character LOD", binary(clod), false });
	}
	{
		NLPACS::CCollisionMeshBuild cmb;
		cmb.Vertices.push_back(NLMISC::CVector(0.f, 0.f, 0.f));
		cmb.Vertices.push_back(NLMISC::CVector(1.f, 0.f, 0.f));
		cmb.Vertices.push_back(NLMISC::CVector(0.f, 1.f, 0.f));
		NLPACS::CCollisionFace face;
		face.V[0] = 0;
		face.V[1] = 1;
		face.V[2] = 2;
		face.Visibility[0] = face.Visibility[1] = face.Visibility[2] = true;
		face.Surface = NLPACS::CCollisionFace::ExteriorSurface;
		face.Material = 0;
		cmb.Faces.push_back(face);
		out.push_back({ "nel_cmbs", true, "shape/", ".cmb", "collision mesh", binary(cmb), false });
	}
	out.push_back({ "nel_swt", false, "shape/", ".swt", "skeleton weight template", skeletonWeightBytes(), false });
	{
		NLPACS::CPrimitiveBlock block;
		block.Primitives.resize(1);
		out.push_back({ "nel_pacs_prim", false, "shape/", ".pacs_prim", "PACS primitives", xml(block), true });
	}
	{
		std::vector<NL3D::CBoneBase> bones(1);
		bones[0].Name = "Bip01";
		NL3D::CSkeletonShape *skeleton = new NL3D::CSkeletonShape();
		skeleton->build(bones);
		NL3D::CShapeStream shape(skeleton);
		NLMISC::CMemStream stream(false);
		shape.serial(stream);
		out.push_back({ "nel_skel", false, "shape/", ".skel", "skeleton", std::vector<uint8>(stream.buffer(), stream.buffer() + stream.length()), false });
		delete skeleton;
	}
	{
		NL3D::CZone zone;
		zone.build(1, std::vector<NL3D::CPatchInfo>(), std::vector<NL3D::CBorderVertex>());
		out.push_back({ "nel_zones", true, "zone/zones/", ".zone", "zone", binary(zone), false });
	}
	{
		NLLIGO::CZoneBankElement brick;
		brick.setMask(std::vector<bool>(1, true), 1, 1);
		brick.addCategory("zone", "tri");
		out.push_back({ "nel_zones", true, "zone/zoneligos/", ".ligozone", "zone", xml(brick), true });
	}
	return out;
}

/// The name of an entry of a kind: zones/<name>.zone and zoneligos/<name>.ligozone carry their folder
std::string entryName(const SOtherOutput &o, const std::string &name)
{
	if (std::string(o.Ext) == ".zone")
		return "zones/" + name + ".zone";
	if (std::string(o.Ext) == ".ligozone")
		return "zoneligos/" + name + ".ligozone";
	return name;
}

/// The file an entry of a kind is written to, relative to the output folder of exportSettings
std::string entryFile(const SOtherOutput &o, const std::string &name)
{
	return std::string(o.Folder) + name + o.Ext;
}

} // namespace

// The outputs of other processes a file of the converter holds as the bytes of their files (instance groups, the animation,
// vegetables, character LODs, collision meshes, the skeleton weight template, the PACS primitives, the skeleton, zones and their
// ligo descriptions): each is read by the reader of the engine for its class before it is written, as a reader of the file takes
// it. The export writes the bytes that read as they are, and no file of bytes cut short or followed by more, with an error for each
// that names the file, the entry, its place and why, and fails; the other outputs of the file are written. The lightmap scene, a
// file of the tools no reader of the engine reads, is written as the file holds it.
TEST_F(CUTMeshUtilsGlb, TheExportWritesTheOutputsOfOtherProcessesOnlyWhenTheirBytesRead)
{
	const std::vector<SOtherOutput> kinds = otherOutputs();
	// what the reader says of each kind: the whole bytes read, cut short or followed by more they do not
	for (const SOtherOutput &o : kinds)
	{
		SCOPED_TRACE(o.Ext);
		std::string why;
		EXPECT_TRUE(readNelGltfOutputBytes(o.Ext, o.Bytes, why)) << why;
		const std::vector<uint8> cut(o.Bytes.begin(), o.Bytes.begin() + o.Bytes.size() / 2);
		EXPECT_FALSE(readNelGltfOutputBytes(o.Ext, cut, why));
		EXPECT_FALSE(why.empty());
		std::vector<uint8> followed = o.Bytes;
		followed.insert(followed.end(), 4, 'x');
		EXPECT_FALSE(readNelGltfOutputBytes(o.Ext, followed, why));
		if (!o.Xml && std::string(o.Ext) != ".skel" && std::string(o.Ext) != ".anim")
			EXPECT_EQ(std::string("4 bytes follow the ") + o.What, why);
		EXPECT_FALSE(why.empty());
	}
	// a skeleton file that holds another shape, and an extension no reader of the engine reads
	{
		std::string why;
		NL3D::CShapeStream shape(new NL3D::CFlareShape());
		NLMISC::CMemStream stream(false);
		shape.serial(stream);
		delete shape.getShapePointer();
		EXPECT_FALSE(readNelGltfOutputBytes(".skel", std::vector<uint8>(stream.buffer(), stream.buffer() + stream.length()), why));
		EXPECT_EQ("it holds a shape that is no skeleton", why);
		EXPECT_FALSE(readNelGltfOutputBytes(".lmscene", kinds[0].Bytes, why));
		EXPECT_EQ("no reader of the engine reads a .lmscene file", why);
	}

	// a file with each kind whole, and one with each damaged (a list keeping a whole entry beside the damaged one); the lightmap
	// scene of the second holds bytes no reader would take
	for (int damaged = 0; damaged < 2; ++damaged)
	{
		SCOPED_TRACE(damaged ? "damaged" : "whole");
		std::map<std::string, std::string> members;
		std::vector<std::pair<std::string, std::string>> refused; // the member with its index, the name of the entry
		std::map<std::string, uint> counts;
		std::map<std::string, std::string> expected; // the file -> its bytes
		for (const SOtherOutput &o : kinds)
		{
			std::vector<uint8> bytes = o.Bytes;
			const std::string name = NLMISC::toString("%s%s", damaged ? "bad_" : "ok_", o.Ext + 1);
			if (damaged)
				bytes.resize(bytes.size() / 2);
			const std::string entry = "{\"name\":\"" + entryName(o, name) + "\",\"data\":\"" + NLGLTF::bytesToHex(bytes) + "\"}";
			std::string &member = members[o.Member];
			if (o.List)
			{
				member += (member.empty() ? "" : ",") + entry;
				const uint index = counts[o.Member]++;
				if (damaged)
				{
					refused.push_back(std::make_pair(NLMISC::toString("asset.extras.%s[%u]", o.Member, index), entryName(o, name)));
					// a whole one beside it
					const std::string whole = NLMISC::toString("whole_%s", o.Ext + 1);
					member += ",{\"name\":\"" + entryName(o, whole) + "\",\"data\":\"" + NLGLTF::bytesToHex(o.Bytes) + "\"}";
					counts[o.Member]++;
					expected[entryFile(o, whole)] = std::string(o.Bytes.begin(), o.Bytes.end());
				}
			}
			else
			{
				member = entry;
				if (damaged)
					refused.push_back(std::make_pair(std::string("asset.extras.") + o.Member, name));
			}
			if (!damaged)
				expected[entryFile(o, name)] = std::string(bytes.begin(), bytes.end());
		}
		const std::string lmscene = damaged ? std::string("\x01\x02\x03", 3) : std::string("LMSC", 4);
		expected["shape/tri.lmscene"] = lmscene;
		std::string extras = std::string(s_Marked) + ",\"nel_lmscene\":{\"name\":\"tri\",\"data\":\""
		    + NLGLTF::bytesToHex(std::vector<uint8>(lmscene.begin(), lmscene.end())) + "\"}";
		for (const std::pair<const std::string, std::string> &m : members)
		{
			const bool list = m.first == "nel_igs" || m.first == "nel_vegets" || m.first == "nel_clods" || m.first == "nel_cmbs" || m.first == "nel_zones";
			extras += ",\"" + m.first + "\":" + (list ? "[" + m.second + "]" : m.second);
		}
		const std::string rel = damaged ? "outputs_damaged/" : "outputs_whole/";
		const std::string path = m_Scratch.write(rel + "tri.gltf", triangleGltf(extras, "[" + dataUri(s_Triangle) + "]"));
		const std::string out = m_Scratch.dir() + rel + "out/";
		std::string err;
		const int ret = exportCaptured(exportSettings(path, out), err);
		EXPECT_EQ(damaged ? EXIT_FAILURE : EXIT_SUCCESS, ret) << err;
		std::map<std::string, std::string> outputs = filesUnder(out);
		outputs.erase("shape/tri.shape"); // the triangle's own shape
		outputs.erase("shape/depend.log");
		outputs.erase("shape/error.log");
		EXPECT_EQ(expected.size(), outputs.size()) << err;
		for (const std::pair<const std::string, std::string> &e : expected)
		{
			std::map<std::string, std::string>::const_iterator file = outputs.find(e.first);
			if (file == outputs.end())
			{
				ADD_FAILURE() << e.first << " is not written\n"
				              << err;
				continue;
			}
			EXPECT_TRUE(file->second == e.second) << e.first << ": the export does not write the bytes as they are";
		}
		const std::vector<std::string> errors = linesStartingWith(err, "ERROR: ");
		ASSERT_EQ(refused.size(), errors.size()) << err;
		for (size_t i = 0; i < refused.size(); ++i)
		{
			SCOPED_TRACE(refused[i].first);
			EXPECT_NE(std::string::npos, errors[i].find(path)) << errors[i];
			EXPECT_NE(std::string::npos, errors[i].find("'" + refused[i].second + "': the bytes of its file (" + refused[i].first + ") do not read (")) << errors[i];
			EXPECT_NE(std::string::npos, errors[i].find("): it is not written. Write the file again with the converter")) << errors[i];
		}
	}
}

/// The bytes of an animation of one track, named name, as NeL writes the file; the animation deletes the track
std::vector<uint8> animationBytesOf(const std::string &name, NL3D::ITrack *track)
{
	NL3D::CAnimation animation;
	animation.addTrack(name, track);
	NLMISC::CMemStream stream(false);
	animation.serial(stream);
	return std::vector<uint8>(stream.buffer(), stream.buffer() + stream.length());
}

// A default animation a file of the converter holds (nel_shape_anims) whose track gives a value of another type than the channel an
// instance of the shape binds it to by its name (of its transform, of an animated material, of a morph target) is refused by the check
// the load of the material editor takes it with: the export writes no file of it, with an error that names the file, the node, the
// entry, the track and the remedy, and fails; an animation whose tracks are of the types of their channels, or of a name of no
// channel, is written as it is, and the other outputs of the file are written
TEST_F(CUTMeshUtilsGlb, TheExportWritesNoDefaultAnimationWhoseTrackIsOfAnotherTypeThanItsChannel)
{
	const std::vector<uint8> whole = animationBytes("pos");
	const std::vector<uint8> unbound = animationBytes("not_a_channel");
	const std::vector<uint8> transform = animationBytesOf("pos", new NL3D::CTrackDefaultFloat());
	const std::vector<uint8> material = animationBytesOf("skin.shininess", new NL3D::CTrackDefaultVector());
	const std::vector<uint8> morph = animationBytesOf("smileMorphFactor", new NL3D::CTrackDefaultVector());
	// what the check says of each, as the load of the editor reads them
	const struct
	{
		const char *Node;
		const std::vector<uint8> *Bytes;
		const char *Track;
	} cases[] = {
		{ "tri", &whole, NULL },
		{ "unbound", &unbound, NULL },
		{ "transform", &transform, "pos" },
		{ "material", &material, "skin.shininess" },
		{ "morph", &morph, "smileMorphFactor" },
	};
	std::string anims = "\"nel_shape_anims\":[";
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
	{
		SCOPED_TRACE(cases[i].Node);
		std::string why;
		std::unique_ptr<NL3D::CAnimation> read(readNelGltfShapeAnimationBytes(*cases[i].Bytes, why));
		ASSERT_TRUE(read) << why;
		EXPECT_EQ(!cases[i].Track, checkNelGltfShapeAnimationChannels(*read, why));
		if (cases[i].Track)
			EXPECT_EQ(std::string("its track '") + cases[i].Track + "' gives a value of another type than the channel of its name", why);
		anims += std::string(i ? "," : "") + "{\"name\":\"" + cases[i].Node + "\",\"data\":\"" + NLGLTF::bytesToHex(*cases[i].Bytes) + "\"}";
	}
	const std::vector<uint8> swt = skeletonWeightBytes();
	anims += "],\"nel_swt\":{\"name\":\"tri\",\"data\":\"" + NLGLTF::bytesToHex(swt) + "\"}";
	const std::string path = m_Scratch.write("anim_types/tri.gltf", triangleGltf(std::string(s_Marked) + "," + anims, "[" + dataUri(s_Triangle) + "]"));
	const std::string out = m_Scratch.dir() + "anim_types/out/";
	std::string err;
	EXPECT_EQ(EXIT_FAILURE, exportCaptured(exportSettings(path, out), err)) << err;
	const std::vector<std::string> errors = linesStartingWith(err, "ERROR: ");
	ASSERT_EQ(3u, errors.size()) << err;
	for (size_t i = 2; i < sizeof(cases) / sizeof(cases[0]); ++i)
	{
		SCOPED_TRACE(cases[i].Node);
		const std::string &error = errors[i - 2];
		EXPECT_NE(std::string::npos, error.find(path)) << error;
		EXPECT_NE(std::string::npos, error.find(std::string("node '") + cases[i].Node + "'")) << error;
		EXPECT_NE(std::string::npos, error.find(NLMISC::toString("asset.extras.nel_shape_anims[%u]", (uint)i))) << error;
		EXPECT_NE(std::string::npos, error.find(std::string("is refused (its track '") + cases[i].Track + "' gives a value of another type than the channel of its name)"))
		    << error;
		EXPECT_NE(std::string::npos, error.find("it is not written. Write the file again with the converter")) << error;
	}
	// the animations whose tracks play, as they are, and the other output of the file
	std::map<std::string, std::string> outputs = filesUnder(out);
	ASSERT_EQ(3u, outputs.size()) << err;
	EXPECT_TRUE(outputs["shape_anim/tri.anim"] == std::string(whole.begin(), whole.end()));
	EXPECT_TRUE(outputs["shape_anim/unbound.anim"] == std::string(unbound.begin(), unbound.end()));
	EXPECT_TRUE(outputs["shape/tri.swt"] == std::string(swt.begin(), swt.end()));
}

// The bytes of a default animation whose track list names its first track again and then holds a track of a class no program has:
// the read refuses them at the second name, and deletes what it read (each track once), as the export and the load of the editor
// read them
TEST_F(CUTMeshUtilsGlb, ADefaultAnimationThatNamesATrackAgainIsRefusedAndDeletedOnce)
{
	NLMISC::CMemStream f(false);
	f.serialCheck(NELID("_LEN"));
	f.serialCheck(NELID("MINA"));
	f.serialVersion(2);
	std::string name("damaged");
	f.serial(name);
	std::map<std::string, uint32> ids { { "a", 0 }, { "b", 1 }, { "c", 2 } };
	f.serialCont(ids);
	sint32 count = 3;
	f.serial(count);
	NL3D::CTrackDefaultFloat first;
	NLMISC::IStreamable *object = &first;
	f.serialPolyPtr(object);
	f.serialPolyPtr(object);
	uint64 id = 7;
	f.serial(id);
	std::string unknown("CNoSuchTrackClass");
	f.serial(unknown);
	const std::vector<uint8> bytes(f.buffer(), f.buffer() + f.length());
	std::string why;
	EXPECT_FALSE(readNelGltfShapeAnimationBytes(bytes, why));
	EXPECT_NE(std::string::npos, why.find("is held by the reader of its first place")) << why;
}

TEST_F(CUTMeshUtilsGlb, TheExactRouteReadsEveryLayoutOfTheBuffers)
{
	const std::vector<std::pair<size_t, std::string>> samples = converterSamples();
	if (samples.empty())
		GTEST_SKIP() << "NEL_GLTF_SAMPLE_DIR is not set (the glTF files of the .max converter)";
	// the smallest file whose meshes the route builds from its buffer
	std::string source;
	for (const std::pair<size_t, std::string> &s : samples)
	{
		std::string text;
		if (s.first < 200000 && NLUTGLB::readFileBytes(s.second, text) && text.find("\"nel_vertices\":") != std::string::npos)
		{
			source = s.second;
			break;
		}
	}
	ASSERT_FALSE(source.empty()) << "no file of the sample under 200 KB has meshes";
	const std::string folder = m_Scratch.mkdir("layouts");
	const std::string gltf = copyConverterFile(source, folder);
	std::string text, uri, without, bin, error;
	ASSERT_TRUE(NLUTGLB::readFileBytes(gltf, text));
	ASSERT_TRUE(NLUTGLB::gltfTextWithoutBufferUri(text, uri, without, error)) << error;
	ASSERT_TRUE(NLUTGLB::readFileBytes(folder + uri, bin));
	NLMISC::CFile::copyFile(folder + "second.bin", folder + uri);
	const std::string length = NLMISC::toString((uint)bin.size());
	const std::string small = "{\"byteLength\":4,\"uri\":\"data:application/octet-stream;base64,AAAAAA==\"}";
	const std::string dataBuffer = "{\"byteLength\":" + length + ",\"uri\":\"data:application/gltf-buffer;base64," + NLMISC::base64::encode(bin) + "\"}";
	const std::string glbRemedy = "Make the .glb again from the .gltf and the .bin the converter wrote (the .bin as its binary chunk, the buffer without a \"uri\"), "
	                              "or export those";
	struct SLayout
	{
		const char *Name;
		std::string Bytes;
		std::string Warning; // the WARNING line of the file after its path, "" for none
	};
	std::vector<SLayout> layouts;
	std::string variant;
	// the buffer as a data URI
	ASSERT_TRUE(withBuffers(text, "[" + dataBuffer + "]", false, variant, error)) << error;
	layouts.push_back({ "data_uri.gltf", variant, "" });
	// a second buffer that every bufferView reads, a file, beside a first one the export would read wrongly
	ASSERT_TRUE(withBuffers(text, "[" + small + ",{\"byteLength\":" + length + ",\"uri\":\"second.bin\"}]", true, variant, error)) << error;
	layouts.push_back({ "second_file.gltf", variant, "" });
	// the same in a .glb: its binary chunk of four bytes the first buffer, the file the second
	ASSERT_TRUE(withBuffers(text, "[{\"byteLength\":4},{\"byteLength\":" + length + ",\"uri\":\"second.bin\"}]", true, variant, error)) << error;
	layouts.push_back({ "chunk_and_file.glb", NLUTGLB::glbOf(variant, std::string(4, '\0')), "" });
	// a .glb whose first buffer has a "uri": the file or the data it names, and the binary chunk is not read
	ASSERT_TRUE(withBuffers(text, "[{\"byteLength\":" + length + ",\"uri\":\"second.bin\"}]", false, variant, error)) << error;
	layouts.push_back({ "uri_and_chunk.glb", NLUTGLB::glbOf(variant, std::string(8, '\0')),
	    "the first buffer of the .glb names 'second.bin', so its binary chunk is not read: the binary chunk is the first buffer when that has no \"uri\". "
	        + glbRemedy });
	ASSERT_TRUE(withBuffers(text, "[" + dataBuffer + "]", false, variant, error)) << error;
	layouts.push_back({ "data_uri_and_chunk.glb", NLUTGLB::glbOf(variant, bin),
	    "the first buffer of the .glb names a data URI, so its binary chunk is not read: the binary chunk is the first buffer when that has no \"uri\". "
	        + glbRemedy });
	// the packed twin, and the same under the names of the other kind
	std::string twin;
	ASSERT_TRUE(NLUTGLB::packGltfBytes(gltf, twin, error)) << error;
	layouts.push_back({ "twin.glb", twin, "" });
	layouts.push_back({ "twin_binary.gltf", twin, "it is a binary glTF (a .glb) named .gltf: it is read as the .glb it is. Rename it to .glb" });
	layouts.push_back({ "text.glb", text, "it is a glTF text named .glb: it is read as the .gltf it is, with the buffers it names. Rename it to .gltf" });
	// a binary chunk, and a buffer file, longer than the buffer by more than the padding of a chunk: the bytes of the
	// buffer, as the glTF readers take them, with a warning
	{
		std::string json, chunkBin;
		NLGLTF::SGlbChunks chunks;
		ASSERT_TRUE(NLGLTF::readGlbChunks(twin, chunks, error)) << error;
		json = twin.substr(chunks.JsonBegin, chunks.JsonEnd - chunks.JsonBegin);
		chunkBin = twin.substr(chunks.BinBegin, chunks.BinEnd - chunks.BinBegin);
		const std::string longer = chunkBin + std::string(8, '\0');
		layouts.push_back({ "long_chunk.glb", NLUTGLB::glbOfChunks(NLUTGLB::glbChunk(0x4E4F534A, json) + NLUTGLB::glbChunk(0x004E4942, longer)),
		    NLMISC::toString("the binary chunk of the .glb has %u bytes and buffer 0 %u: the first %u are read (the chunk is the buffer, padded to four bytes). ",
		        (uint)longer.size(), (uint)bin.size(), (uint)bin.size())
		        + glbRemedy });
	}
	m_Scratch.write("layouts/long.bin", bin + std::string(8, 'x'));
	ASSERT_TRUE(withBuffers(text, "[{\"byteLength\":" + length + ",\"uri\":\"long.bin\"}]", false, variant, error)) << error;
	layouts.push_back({ "long_file.gltf", variant,
	    NLMISC::toString("buffer 0 is the file '%slong.bin', which has %u bytes, and the buffer %u: the first %u are read. Put the .bin the converter wrote with "
	                     "the file beside it",
	        folder.c_str(), (uint)bin.size() + 8, (uint)bin.size(), (uint)bin.size()) });
	std::string errGltf;
	ASSERT_EQ(EXIT_SUCCESS, exportCaptured(exportSettings(gltf, folder + "out_gltf/"), errGltf)) << errGltf;
	const std::map<std::string, std::string> expected = filesUnder(folder + "out_gltf/");
	ASSERT_FALSE(expected.empty());
	for (const SLayout &l : layouts)
	{
		SCOPED_TRACE(l.Name);
		const std::string path = m_Scratch.write("layouts/" + std::string(l.Name), l.Bytes);
		const std::string out = folder + "out_" + NLMISC::CFile::getFilenameWithoutExtension(l.Name) + "/";
		std::string err;
		EXPECT_EQ(EXIT_SUCCESS, exportCaptured(exportSettings(path, out), err)) << err;
		const std::map<std::string, std::string> got = filesUnder(out);
		EXPECT_TRUE(got == expected) << "the outputs differ from those of the .gltf as the converter wrote it\n"
		                             << err;
		const std::vector<std::string> warnings = linesStartingWith(err, "WARNING: " + path + ": ");
		EXPECT_EQ(l.Warning.empty() ? std::vector<std::string>() : std::vector<std::string>(1, "WARNING: " + path + ": " + l.Warning), warnings) << err;
	}
}

TEST_F(CUTMeshUtilsGlb, AMarkedFileTheRouteCannotReadIsRefusedWithTheReason)
{
	const std::string bin = NLMISC::base64::decode(s_Triangle);
	const std::string glbJson = triangleGltf(s_Marked, "[{\"byteLength\":80}]");
	const std::string glbText = glbJson + std::string((4 - glbJson.size() % 4) % 4, ' ');
	const std::string json = NLUTGLB::glbChunk(0x4E4F534A, glbText);
	const std::string binChunk = NLUTGLB::glbChunk(0x004E4942, bin);
	// (a fault the finder of the JSON text does not look for)
	const std::string binPast = NLUTGLB::glbU32(84) + NLUTGLB::glbU32(0x004E4942) + bin;
	// a header that does not give the length of the file (bytes after it), a JSON chunk padded with zeros: the mark is
	// read from the first chunk, and the container refused
	const std::string longer = NLUTGLB::glbOf(glbJson, bin) + std::string(4, '\0');
	const std::string zeroText = glbJson + std::string(glbJson.size() % 4 ? 4 - glbJson.size() % 4 : 4, '\0');
	const std::string zeroPadded = NLUTGLB::glbOfChunks(NLUTGLB::glbChunk(0x4E4F534A, zeroText) + binChunk);
	// (the reason of the JSON reader, with the place in the text, as the route quotes it)
	std::string zeroWhy;
	{
		NLGLTF::CJsonValue root;
		ASSERT_FALSE(root.parse(zeroText, &zeroWhy));
	}
	// another version of the container: the mark is read from the first chunk, and the container refused
	std::string version = NLUTGLB::glbOf(glbJson, bin);
	version[4] = 3;
	m_Scratch.write("short.bin", bin.substr(0, 40));
	m_Scratch.write("zero.bin", std::string());
	const std::string dir = m_Scratch.dir();
	const std::string glbRemedy = "Make the .glb again from the .gltf and the .bin the converter wrote (the .bin as its binary chunk, the buffer without a \"uri\"), "
	                              "or export those";
	const std::string gltfRemedy = "Write the file again with the converter";
	const uint binAt = (uint)(12 + json.size());
	struct SCase
	{
		const char *Name;
		std::string Bytes;
		std::string Reason; // the whole of it, with its remedy
	};
	const SCase cases[] = {
		{ "binpast.glb", NLUTGLB::glbOfChunks(json + binPast),
		    NLMISC::toString("the .glb container cannot be read: Chunk 2 of the .glb (type 0x004e4942, at byte %u) gives 84 bytes of data, past the end of the file. ", binAt)
		        + glbRemedy },
		{ "longer.glb", longer,
		    NLMISC::toString("the .glb container cannot be read: The .glb header gives a length of %u bytes, the file has %u. ", (uint)longer.size() - 4, (uint)longer.size())
		        + glbRemedy },
		{ "zeropadded.glb", zeroPadded, "the JSON chunk of the .glb cannot be read (" + zeroWhy + "). " + glbRemedy },
		{ "version.glb", version, "the .glb container cannot be read: The .glb is of version 3; only version 2 is read. " + glbRemedy },
		// only a file is read: a folder or a device is said as what it is
		{ "folder.gltf", triangleGltf(s_Marked, "[{\"byteLength\":80,\"uri\":\".\"}]"), "buffer 0 names '" + dir + ".', which is a folder, not a file. " + gltfRemedy },
#ifdef NL_OS_WINDOWS
		{ "device.gltf", triangleGltf(s_Marked, "[{\"byteLength\":80,\"uri\":\"nul\"}]"), "buffer 0 names '" + dir + "nul', which is a device or a pipe, not a file. " + gltfRemedy },
#endif
		// (text of the file in the line as it is printable: no line of its own)
		{ "newline.gltf", triangleGltf(s_Marked, "[{\"byteLength\":80,\"uri\":\"x\\nERROR: forged\"}]"),
		    "buffer 0 is the file '" + dir + "x\\x0AERROR: forged', which is not there: put the .bin the converter wrote beside the file" },
		{ "twobins.glb", NLUTGLB::glbOfChunks(json + binChunk + binChunk),
		    NLMISC::toString("the .glb container cannot be read: Chunk 3 of the .glb (at byte %u) is a second binary chunk: the format has one. ", binAt + (uint)binChunk.size())
		        + glbRemedy },
		{ "odd.glb", NLUTGLB::glbOfChunks(json + NLUTGLB::glbChunk(0x004E4942, bin.substr(0, 78))),
		    NLMISC::toString("the .glb container cannot be read: Chunk 2 of the .glb (type 0x004e4942, at byte %u) has 78 bytes of data, which is no multiple of four: "
		                     "the format pads every chunk to four bytes. ",
		        binAt)
		        + glbRemedy },
		{ "nochunk.glb", NLUTGLB::glbOfChunks(json), "buffer 0 has 80 bytes and no \"uri\", and the .glb has no binary chunk that holds it. " + glbRemedy },
		{ "shortchunk.glb", NLUTGLB::glbOfChunks(json + NLUTGLB::glbChunk(0x004E4942, bin.substr(0, 76))),
		    "the binary chunk of the .glb has 76 bytes and buffer 0 80: the chunk is the buffer, padded to four bytes. " + glbRemedy },
		{ "second_nouri.glb", NLUTGLB::glbOf(triangleGltf(s_Marked, "[{\"byteLength\":80},{\"byteLength\":80}]", ",{\"buffer\":1,\"byteLength\":4}"), bin),
		    "buffer 1 has 80 bytes and no \"uri\": only the first buffer of a .glb is its binary chunk. " + glbRemedy },
		{ "nouri.gltf", triangleGltf(s_Marked, "[{\"byteLength\":80}]"),
		    "buffer 0 has 80 bytes and no \"uri\": a buffer of a .gltf is a file or a data URI (a buffer without one is the binary chunk of a .glb). " + gltfRemedy },
		{ "notbase64.gltf", triangleGltf(s_Marked, "[{\"byteLength\":80,\"uri\":\"data:application/octet-stream,AAAA\"}]"),
		    "buffer 0 is a data URI whose data is not in base64 (\"data:<type>;base64,<data>\"): the export reads the data of a data URI in base64. " + gltfRemedy },
		{ "badchar.gltf", triangleGltf(s_Marked, "[" + dataUri("AAAA*AAA") + "]"),
		    "the base64 data of buffer 0 has a character base64 does not use, or ends inside a byte. " + gltfRemedy },
		{ "datalength.gltf", triangleGltf(s_Marked, "[{\"byteLength\":84,\"uri\":\"data:application/octet-stream;base64," + std::string(s_Triangle) + "\"}]"),
		    "the data URI of buffer 0 holds 80 bytes, and its \"byteLength\" says 84: the two are the same in a glTF. " + gltfRemedy },
		{ "missing.gltf", triangleGltf(s_Marked, "[{\"byteLength\":80,\"uri\":\"missing.bin\"}]"),
		    "buffer 0 is the file '" + dir + "missing.bin', which is not there: put the .bin the converter wrote beside the file" },
		{ "shortfile.gltf", triangleGltf(s_Marked, "[{\"byteLength\":80,\"uri\":\"short.bin\"}]"),
		    "buffer 0 is the file '" + dir + "short.bin', which has 40 bytes, and the buffer 80: put the .bin the converter wrote with the file beside it" },
		{ "zero.gltf", triangleGltf(s_Marked, "[{\"byteLength\":80,\"uri\":\"zero.bin\"}]"),
		    "buffer 0 is the file '" + dir + "zero.bin', which cannot be opened for reading: check that it is not locked and not empty" },
		{ "notarray.gltf", triangleGltf(s_Marked, "{\"byteLength\":80}"), "its \"buffers\" member is not an array. " + gltfRemedy },
		{ "urinumber.gltf", triangleGltf(s_Marked, "[{\"byteLength\":80,\"uri\":3}]"), "the \"uri\" of buffer 0 is not a text. " + gltfRemedy },
		// (a buffer a view names)
		{ "notobject.gltf", triangleGltf(s_Marked, "[" + dataUri(s_Triangle) + ",3]", ",{\"buffer\":1,\"byteLength\":4}"), "buffer 1 is not an object. " + gltfRemedy },
	};
	for (const SCase &c : cases)
	{
		SCOPED_TRACE(c.Name);
		const std::string path = m_Scratch.write(c.Name, c.Bytes);
		const std::string out = m_Scratch.dir() + "out_" + NLMISC::CFile::getFilenameWithoutExtension(c.Name) + "/";
		std::string err;
		EXPECT_EQ(EXIT_FAILURE, exportCaptured(exportSettings(path, out), err));
		// one error, the route's, with the path, the reason and the remedy; nothing of another route, nothing written
		EXPECT_EQ(std::vector<std::string>(1, "ERROR: " + path + ": " + c.Reason), linesStartingWith(err, "ERROR:")) << err;
		EXPECT_TRUE(filesUnder(out).empty());
	}
}

TEST_F(CUTMeshUtilsGlb, AFileWhoseJsonCannotBeReadGoesOnAsBefore)
{
	// whether it is the converter's cannot be told: said, and the route of another tool's model refuses it in its words
	const std::string bin = NLMISC::base64::decode(s_Triangle);
	// (and one whose JSON has a key twice, a key with a line break in it: the reasons quote it on one line)
	const char *names[] = { "broken.gltf", "broken.glb", "twice.gltf" };
	const std::string bytes[] = { "{\"asset\":{\"extras\":{\"nel_source\":\"a.max\"}", NLUTGLB::glbOf("{\"asset\":{\"extras\":{\"nel_source\":", bin),
		"{\"asset\":{\"version\":\"2.0\",\"extras\":{\"nel_source\":\"a.max\"}},\"x\\nERROR: forged\":1,\"x\\nERROR: forged\":2}" };
	for (size_t i = 0; i < 3; ++i)
	{
		SCOPED_TRACE(names[i]);
		const std::string path = m_Scratch.write(names[i], bytes[i]);
		std::string err;
		EXPECT_EQ(EXIT_FAILURE, exportCaptured(exportSettings(path, m_Scratch.dir() + "out/"), err));
		const std::vector<std::string> warnings = linesStartingWith(err, "WARNING: " + path + ": whether it is a glTF of the .max converter cannot be told (");
		EXPECT_EQ(1u, warnings.size()) << err;
		EXPECT_NE(std::string::npos, err.find("ERROR: ")) << err;
		EXPECT_TRUE(linesStartingWith(err, "ERROR: forged").empty()) << err;
	}
	SNelGltfCheck check;
	checkNelGltfFile(m_Scratch.dir() + "twice.gltf", check);
	EXPECT_EQ(NelGltfUnknown, check.Mark);
	EXPECT_EQ(0u, check.Problem.find("the key \"x\\nERROR: forged\" stands twice in one object at line 1, column ")) << check.Problem;
}

TEST_F(CUTMeshUtilsGlb, AGlbWithoutTheMarkTakesTheRouteOfAnotherToolsModel)
{
	// unchanged: assimp reads it, and the build writes the shape of its node
	const std::string bin = NLMISC::base64::decode(s_Triangle);
	const std::string path = m_Scratch.write("plain.glb", NLUTGLB::glbOf(triangleGltf("", "[{\"byteLength\":80}]"), bin));
	CMeshUtilsSettings settings;
	settings.SourceFilePath = path;
	settings.DestinationDirectoryPath = m_Scratch.mkdir("out");
	std::string err;
	EXPECT_EQ(EXIT_SUCCESS, exportCaptured(settings, err)) << err;
	EXPECT_TRUE(NLMISC::CFile::fileExists(settings.DestinationDirectoryPath + "Tri.shape")) << err;
	EXPECT_TRUE(linesStartingWith(err, "WARNING: " + path).empty()) << err;
	EXPECT_TRUE(linesStartingWith(err, "ERROR:").empty()) << err;
	// and so is a marked one when the caller asks for that route (--no-nel-extras)
	const std::string marked = m_Scratch.write("marked.glb", NLUTGLB::glbOf(triangleGltf(s_Marked, "[{\"byteLength\":80}]"), bin));
	settings.SourceFilePath = marked;
	settings.IgnoreNelExtras = true;
	settings.DestinationDirectoryPath = m_Scratch.mkdir("out_marked");
	EXPECT_EQ(EXIT_SUCCESS, exportCaptured(settings, err)) << err;
	EXPECT_TRUE(NLMISC::CFile::fileExists(settings.DestinationDirectoryPath + "Tri.shape")) << err;
}

namespace {

/// The smallest converter file of the sample whose meshes the route builds, copied into a folder of the scratch; its
/// text in text. Empty without the sample.
std::string meshSample(const CScratchDir &scratch, const std::string &folder, std::string &text)
{
	for (const std::pair<size_t, std::string> &s : converterSamples())
	{
		if (s.first < 200000 && NLUTGLB::readFileBytes(s.second, text) && text.find("\"nel_vertices\":") != std::string::npos)
			return copyConverterFile(s.second, scratch.mkdir(folder));
	}
	return std::string();
}

/// The "buffers" entry a converter glTF has (its one buffer), as {"byteLength":N,"uri":"..."} with another uri;
/// empty for a text not laid out so
std::string bufferEntry(const std::string &gltfText, const std::string &uri)
{
	NLGLTF::CJsonValue root;
	if (!root.parse(gltfText))
		return std::string();
	const NLGLTF::CJsonValue *buffers = root.get("buffers");
	if (!buffers || !buffers->isArray() || buffers->size() != 1)
		return std::string();
	return NLMISC::toString("{\"byteLength\":%u,\"uri\":\"", (uint)buffers->at(0)->getInt("byteLength", 0)) + uri + "\"}";
}

/// The text of a converter glTF whose bufferViews (all on the first buffer, as the converter writes them) are spread
/// over count buffers in turn: view v on buffer v % count
std::string spreadViews(const std::string &gltfText, uint count)
{
	const std::string::size_type views = gltfText.find("\"bufferViews\":[");
	// (a bufferView holds no array: the first ']' ends the array of them)
	const std::string::size_type end = views == std::string::npos ? views : gltfText.find(']', views);
	if (end == std::string::npos)
		return std::string();
	std::string array = gltfText.substr(views, end - views);
	uint v = 0;
	for (std::string::size_type at = array.find("\"buffer\":0"); at != std::string::npos; at = array.find("\"buffer\":0", at + 1), ++v)
		array.replace(at, 10, NLMISC::toString("\"buffer\":%u", v % count));
	return gltfText.substr(0, views) + array + gltfText.substr(end);
}

} // namespace

TEST_F(CUTMeshUtilsGlb, ABufferNoViewNamesIsNotRead)
{
	// a buffer no bufferView names is not read, whatever it holds: the file exports what it exports without it
	std::string text;
	const std::string gltf = meshSample(m_Scratch, "unnamed", text);
	if (gltf.empty())
		GTEST_SKIP() << "NEL_GLTF_SAMPLE_DIR is not set (the glTF files of the .max converter)";
	std::string uri, without, error, errPlain;
	ASSERT_TRUE(NLUTGLB::gltfTextWithoutBufferUri(text, uri, without, error)) << error;
	const std::string converted = bufferEntry(text, uri);
	ASSERT_FALSE(converted.empty());
	ASSERT_EQ(EXIT_SUCCESS, exportCaptured(exportSettings(gltf, m_Scratch.dir() + "out_plain/"), errPlain)) << errPlain;
	const std::map<std::string, std::string> expected = filesUnder(m_Scratch.dir() + "out_plain/");
	ASSERT_FALSE(expected.empty());
	const std::pair<const char *, const char *> unnamed[] = {
		{ "missing", "{\"byteLength\":80,\"uri\":\"missing.bin\"}" },
		{ "number", "3" },
		{ "badbase64", "{\"byteLength\":80,\"uri\":\"data:application/octet-stream;base64,AA*A\"}" },
		{ "nouri", "{\"byteLength\":80}" },
		{ "folder", "{\"byteLength\":80,\"uri\":\".\"}" },
	};
	for (const std::pair<const char *, const char *> &u : unnamed)
	{
		SCOPED_TRACE(u.first);
		std::string variant;
		ASSERT_TRUE(withBuffers(text, "[" + converted + "," + u.second + "]", false, variant, error)) << error;
		const std::string path = m_Scratch.write("unnamed/" + std::string(u.first) + ".gltf", variant);
		const std::string out = m_Scratch.dir() + "out_" + u.first + "/";
		std::string err;
		EXPECT_EQ(EXIT_SUCCESS, exportCaptured(exportSettings(path, out), err)) << err;
		EXPECT_TRUE(filesUnder(out) == expected) << err;
		EXPECT_TRUE(linesStartingWith(err, "ERROR:").empty()) << err;
		EXPECT_TRUE(linesStartingWith(err, "WARNING: " + path).empty()) << err;
	}
}

TEST_F(CUTMeshUtilsGlb, AFileNamedByManyBuffersIsReadOnce)
{
	// buffers that name one file, in any spelling of its name, share its bytes, held once
	std::string text;
	const std::string gltf = meshSample(m_Scratch, "shared", text);
	if (gltf.empty())
		GTEST_SKIP() << "NEL_GLTF_SAMPLE_DIR is not set (the glTF files of the .max converter)";
	std::string uri, without, error, errPlain;
	ASSERT_TRUE(NLUTGLB::gltfTextWithoutBufferUri(text, uri, without, error)) << error;
	ASSERT_EQ(EXIT_SUCCESS, exportCaptured(exportSettings(gltf, m_Scratch.dir() + "out_plain/"), errPlain)) << errPlain;
	const std::map<std::string, std::string> expected = filesUnder(m_Scratch.dir() + "out_plain/");
	ASSERT_FALSE(expected.empty());
	m_Scratch.mkdir("shared/sub");
	std::vector<std::string> names = { uri, "./" + uri, "sub/../" + uri, "././" + uri };
#ifdef NL_OS_WINDOWS
	// (a system that ignores the case of the letters)
	names.push_back(NLMISC::toUpperAscii(uri));
#endif
	std::string buffers = "[";
	for (size_t i = 0; i < names.size(); ++i)
		buffers += (i ? "," : "") + bufferEntry(text, names[i]);
	std::string variant;
	ASSERT_TRUE(withBuffers(text, buffers + "]", false, variant, error)) << error;
	variant = spreadViews(variant, (uint)names.size());
	ASSERT_FALSE(variant.empty());
	const std::string path = m_Scratch.write("shared/spelled.gltf", variant);
	std::string err;
	EXPECT_EQ(EXIT_SUCCESS, exportCaptured(exportSettings(path, m_Scratch.dir() + "out_spelled/"), err)) << err;
	EXPECT_TRUE(filesUnder(m_Scratch.dir() + "out_spelled/") == expected) << err;
	EXPECT_TRUE(linesStartingWith(err, "ERROR:").empty()) << err;
	// a file of 4 MB that 64 buffers name, each in another spelling and each named by a view: its bytes held once
	const size_t size = 4 << 20;
	std::string big = NLMISC::base64::decode(s_Triangle);
	big.resize(size, '\0');
	m_Scratch.write("shared/big.bin", big);
	std::string many = "[", views;
	std::string name = "big.bin";
	for (uint i = 0; i < 64; ++i, name = "./" + name)
	{
		many += NLMISC::toString("%s{\"byteLength\":%u,\"uri\":\"", i ? "," : "", (uint)size) + name + "\"}";
		if (i)
			views += NLMISC::toString(",{\"buffer\":%u,\"byteLength\":4}", i);
	}
	const std::string manyPath = m_Scratch.write("shared/many.gltf", triangleGltf(s_Marked, many + "]", views));
	const size_t before = s_Held.load();
	s_MostHeld.store(before);
	err.clear();
	exportCaptured(exportSettings(manyPath, m_Scratch.dir() + "out_many/"), err);
	const size_t most = s_MostHeld.load() - before;
	EXPECT_LT(most, 2 * size) << most << " bytes held at once\n"
	                          << err;
	EXPECT_TRUE(linesStartingWith(err, "ERROR:").empty()) << err;
	RecordProperty("most_held", (int)most);
}

TEST_F(CUTMeshUtilsGlb, AFileWhoseBytesCannotBeHeldInMemoryIsRefused)
{
	// an allocation that fails refuses the file, with the path and the size asked: the export goes on to its end
	std::string big = NLMISC::base64::decode(s_Triangle);
	big.resize(4 << 20, '\0');
	m_Scratch.write("memory/big.bin", big);
	const std::string path = m_Scratch.write("memory/big.gltf", triangleGltf(s_Marked, "[{\"byteLength\":4194304,\"uri\":\"big.bin\"}]"));
	std::string err;
	s_RefuseFrom.store(1 << 20);
	const int ret = exportCaptured(exportSettings(path, m_Scratch.dir() + "out_memory/"), err);
	s_RefuseFrom.store(0);
	EXPECT_EQ(EXIT_FAILURE, ret);
	EXPECT_EQ(std::vector<std::string>(1, "ERROR: " + path + ": buffer 0 is the file '" + m_Scratch.dir() + "memory/big.bin', whose 4194304 bytes cannot be held in memory: free memory (close other programs), then export again"),
	    linesStartingWith(err, "ERROR:"))
	    << err;
}

TEST_F(CUTMeshUtilsGlb, AFolderWithAnAtSignInItsName)
{
	// a '@' in a name is a file in a package to some functions of the files: the buffer is the file beside the glTF
	std::string text;
	const std::string gltf = meshSample(m_Scratch, "plain", text);
	if (gltf.empty())
		GTEST_SKIP() << "NEL_GLTF_SAMPLE_DIR is not set (the glTF files of the .max converter)";
	const std::string at = copyConverterFile(gltf, m_Scratch.mkdir("export@v2"));
	std::string errPlain, errAt;
	ASSERT_EQ(EXIT_SUCCESS, exportCaptured(exportSettings(gltf, m_Scratch.dir() + "out_plain/"), errPlain)) << errPlain;
	EXPECT_EQ(EXIT_SUCCESS, exportCaptured(exportSettings(at, m_Scratch.dir() + "out_at/"), errAt)) << errAt;
	const std::map<std::string, std::string> plain = filesUnder(m_Scratch.dir() + "out_plain/");
	EXPECT_FALSE(plain.empty());
	EXPECT_TRUE(plain == filesUnder(m_Scratch.dir() + "out_at/")) << errAt;
	SNelGltfCheck check;
	checkNelGltfFile(at, check);
	EXPECT_EQ(NelGltfMarked, check.Mark);
	EXPECT_EQ("", check.Problem);
}

TEST_F(CUTMeshUtilsGlb, AViewThatStartsAtAnyByteIsRead)
{
	// the floats and 32-bit integers of a view are read wherever in its buffer the view starts
	std::string text;
	const std::string gltf = meshSample(m_Scratch, "unaligned", text);
	if (gltf.empty())
		GTEST_SKIP() << "NEL_GLTF_SAMPLE_DIR is not set (the glTF files of the .max converter)";
	std::string uri, without, error, bin, errPlain;
	ASSERT_TRUE(NLUTGLB::gltfTextWithoutBufferUri(text, uri, without, error)) << error;
	ASSERT_TRUE(NLUTGLB::readFileBytes(m_Scratch.dir() + "unaligned/" + uri, bin));
	ASSERT_EQ(EXIT_SUCCESS, exportCaptured(exportSettings(gltf, m_Scratch.dir() + "out_plain/"), errPlain)) << errPlain;
	const std::map<std::string, std::string> expected = filesUnder(m_Scratch.dir() + "out_plain/");
	ASSERT_FALSE(expected.empty());
	// the buffer with one byte before its bytes, and every view one byte further on
	m_Scratch.write("unaligned/shifted.bin", std::string(1, 'x') + bin);
	std::string variant;
	ASSERT_TRUE(withBuffers(text, NLMISC::toString("[{\"byteLength\":%u,\"uri\":\"shifted.bin\"}]", (uint)bin.size() + 1), false, variant, error)) << error;
	const std::string::size_type views = variant.find("\"bufferViews\":[");
	ASSERT_NE(std::string::npos, views);
	const std::string::size_type end = variant.find(']', views);
	const std::string array = variant.substr(views, end - views);
	std::string shifted;
	std::string::size_type done = 0;
	uint moved = 0;
	const std::regex view("\\{[^{}]*\\}"), offset("\"byteOffset\":([0-9]+)");
	for (std::sregex_iterator it(array.begin(), array.end(), view); it != std::sregex_iterator(); ++it, ++moved)
	{
		std::string one = it->str();
		std::smatch number;
		if (std::regex_search(one, number, offset))
			one = number.prefix().str() + NLMISC::toString("\"byteOffset\":%u", (uint)std::stoul(number[1].str()) + 1) + number.suffix().str();
		else
			one = "{\"byteOffset\":1," + one.substr(1);
		shifted += array.substr(done, (size_t)it->position() - done) + one;
		done = (size_t)(it->position() + it->length());
	}
	ASSERT_LT(0u, moved);
	shifted += array.substr(done);
	const std::string path = m_Scratch.write("unaligned/shifted.gltf", variant.substr(0, views) + shifted + variant.substr(end));
	std::string err;
	EXPECT_EQ(EXIT_SUCCESS, exportCaptured(exportSettings(path, m_Scratch.dir() + "out_shifted/"), err)) << err;
	EXPECT_TRUE(filesUnder(m_Scratch.dir() + "out_shifted/") == expected) << err;
	EXPECT_TRUE(linesStartingWith(err, "ERROR:").empty()) << err;
}

TEST_F(CUTMeshUtilsGlb, AViewOutsideItsBufferIsRefused)
{
	// a view is held to the bytes of its buffer: one that does not lie in them, or names a buffer the file has not, is
	// refused by the accessor, never read
	std::string text;
	const std::string gltf = meshSample(m_Scratch, "views", text);
	if (gltf.empty())
		GTEST_SKIP() << "NEL_GLTF_SAMPLE_DIR is not set (the glTF files of the .max converter)";
	const std::string::size_type views = text.find("\"bufferViews\":[");
	ASSERT_NE(std::string::npos, views);
	const std::string::size_type end = text.find(']', views);
	const std::string edited = text.substr(0, views)
	    + std::regex_replace(text.substr(views, end - views), std::regex("\"byteOffset\":[0-9]+"), std::string("\"byteOffset\":-8")) + text.substr(end);
	ASSERT_NE(text, edited);
	m_Scratch.write("views/" + NLMISC::CFile::getFilename(gltf), edited);
	std::string err;
	EXPECT_EQ(EXIT_FAILURE, exportCaptured(exportSettings(gltf, m_Scratch.dir() + "out_views/"), err));
	EXPECT_NE(std::string::npos, err.find("byteOffset is -8, and a view lies inside its buffer")) << err;
	const std::string otherBuffer = text.substr(0, views)
	    + std::regex_replace(text.substr(views, end - views), std::regex("\"buffer\":0"), std::string("\"buffer\":7")) + text.substr(end);
	ASSERT_NE(text, otherBuffer);
	m_Scratch.write("views/" + NLMISC::CFile::getFilename(gltf), otherBuffer);
	EXPECT_EQ(EXIT_FAILURE, exportCaptured(exportSettings(gltf, m_Scratch.dir() + "out_other/"), err));
	EXPECT_NE(std::string::npos, err.find("buffer is 7, and the buffers of the file are 1")) << err;
}

TEST_F(CUTMeshUtilsGlb, AnAccessorOfMoreElementsThanItsViewHoldsIsRefused)
{
	// an accessor is held to the elements its view holds: one of more is refused by the accessor, never read
	std::string text;
	const std::string gltf = meshSample(m_Scratch, "count", text);
	if (gltf.empty())
		GTEST_SKIP() << "NEL_GLTF_SAMPLE_DIR is not set (the glTF files of the .max converter)";
	// (the most a count can be, far beyond what a view of the file holds)
	const std::string edited = std::regex_replace(text, std::regex("\"count\":[0-9]+"), std::string("\"count\":4294967295"));
	ASSERT_NE(text, edited);
	m_Scratch.write("count/" + NLMISC::CFile::getFilename(gltf), edited);
	std::string err;
	EXPECT_EQ(EXIT_FAILURE, exportCaptured(exportSettings(gltf, m_Scratch.dir() + "out_count/"), err));
	EXPECT_NE(std::string::npos, err.find("count is 4294967295, and the ")) << err;
	EXPECT_NE(std::string::npos, err.find("bytes at most")) << err;
}

/* end of file */
