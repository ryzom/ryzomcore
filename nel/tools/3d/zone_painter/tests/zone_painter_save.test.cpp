/**
 * \file zone_painter_save.test.cpp
 * \brief Saves of the zone painter, run as a program over landscape files.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * Runs the zone_painter executable in its headless modes (no window, no 3D driver) and checks
 * the files it writes with the library's document class:
 * - --null-edit over every .max under landscape/ligo of the graphics folder (NEL_GRAPHICS_DIR):
 *   every stream comes back as a tool's save writes it (the input with the saver records a tool
 *   writes, PIPELINE::MAX::stampToolSave), and the file is the one the document class writes for it;
 * - a scripted paint: only the tiles painted change, an undo gives the null edit back, and the
 *   overwrite path keeps a .bak of the file it replaced; a null edit that holds them is not
 *   identical, and --verify-identical names the stream;
 * - the paint targets of a transition file (--dump-zone-props) are the patches the export takes;
 * - a save with a thumbnail (made of a picture given in place of the view, --thumbnail-picture) writes it in the
 *   form of the modelling program, read back by the library (summaryThumbnailPixels); a thumbnail an earlier save
 *   of the painter wrote (a bare bitmap) is refused by --thumb-extract with the library's reason, and written
 *   again in the program's form by the next save with one.
 * The tests are skipped when NEL_GRAPHICS_DIR is not set.
 *
 * And the values of a file the painter does not read at the time it was saved at: copies of the test scene
 * of the repository (pipeline_max/test_scene/test_scene.max), made here and never kept, whose stored time
 * says frame 25, where its controllers with keys, put out of the order of their times, hold no value the tools read, and in
 * which a node of the case is linked under the keyed box anim_box.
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
#include <nel/misc/app_context.h>
#include <nel/misc/bitmap.h>
#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>

#include "../../pipeline_max/max_document.h"
#include "../../pipeline_max/summary_thumbnail.h"
#include "../../pipeline_max/tool_save_compare.h"
#include "../../pipeline_max/tool_stamp.h"
#include "../../pipeline_max/scene.h"
#include "../../pipeline_max/builtin/node_impl.h"
#include "../../pipeline_max/test_scene/unordered_keys.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifndef NL_OS_WINDOWS
#include <sys/wait.h>
#endif

using PIPELINE::MAX::CMaxDocument;

namespace {

NLMISC::CApplicationContext s_AppContext;

typedef std::vector<CMaxDocument::TStream> TStreams;

std::string graphicsDir()
{
	const char *v = getenv("NEL_GRAPHICS_DIR");
	if (!v || !*v)
		return std::string();
	return NLMISC::CPath::standardizePath(v, true);
}

std::string scratchDir(const std::string &name)
{
	const std::string dir = NLMISC::CPath::standardizePath(ZONE_PAINTER_TEST_SCRATCH, true) + name + "/";
	std::vector<std::string> old;
	NLMISC::CPath::getPathContent(dir, true, false, true, old);
	for (size_t i = 0; i < old.size(); ++i)
		NLMISC::CFile::deleteFile(old[i]);
	NLMISC::CFile::createDirectoryTree(dir);
	return dir;
}

std::string quoted(const std::string &s)
{
	return "\"" + s + "\"";
}

/// Run the painter with its output in log; the exit code, -1 when it did not exit
int runPainter(const std::vector<std::string> &args, const std::string &log)
{
	std::string cmd = quoted(ZONE_PAINTER_EXE);
	for (size_t i = 0; i < args.size(); ++i)
		cmd += " " + quoted(args[i]);
	cmd += " > " + quoted(log) + " 2>&1";
#ifdef NL_OS_WINDOWS
	// the command interpreter takes the outer quotes off
	return std::system(quoted(cmd).c_str());
#else
	const int rc = std::system(cmd.c_str());
	return WIFEXITED(rc) ? WEXITSTATUS(rc) : -1;
#endif
}

std::string tail(const std::string &log, size_t lines)
{
	std::ifstream f(log.c_str());
	std::vector<std::string> all;
	std::string line;
	while (std::getline(f, line))
		all.push_back(line);
	std::string out;
	for (size_t i = all.size() > lines ? all.size() - lines : 0; i < all.size(); ++i)
		out += "    " + all[i] + "\n";
	return out;
}

bool logHas(const std::string &log, const std::string &text)
{
	std::ifstream f(log.c_str());
	std::string line;
	while (std::getline(f, line))
		if (line.find(text) != std::string::npos)
			return true;
	return false;
}

std::vector<uint8> bytesOf(const std::string &path)
{
	std::vector<uint8> b;
	std::string err;
	PIPELINE::MAX::readFileBytes(path, b, err);
	return b;
}

uint differingBytes(const std::vector<uint8> &a, const std::vector<uint8> &b)
{
	uint n = 0;
	for (size_t i = 0; i < std::min(a.size(), b.size()); ++i)
		if (a[i] != b[i])
			++n;
	return n + (uint)(std::max(a.size(), b.size()) - std::min(a.size(), b.size()));
}

/// What the document class writes for the file untouched (assembled, as every painter save)
bool libraryNullSave(const std::string &file, const std::string &out, std::string &err)
{
	CMaxDocument doc;
	if (!doc.load(file, err, false))
		return false;
	CMaxDocument::SSaveOptions opt;
	opt.Assemble = true;
	return doc.saveCopy(out, err, opt);
}

PIPELINE::MAX::BUILTIN::CNodeImpl *nodeNamed(PIPELINE::MAX::CScene *scene, const std::string &name)
{
	PIPELINE::MAX::CSceneClassContainer *container = scene->container();
	for (uint32 i = 0; i < container->storageObjectCount(); ++i)
	{
		PIPELINE::MAX::BUILTIN::CNodeImpl *node = dynamic_cast<PIPELINE::MAX::BUILTIN::CNodeImpl *>(container->getByStorageIndex(i));
		if (node && ucstring(node->userName()).toUtf8() == name)
			return node;
	}
	return nullptr;
}

/// A copy of the test scene whose stored time says the given ticks (the leaf 0x0070 of the time configuration of its Config
/// stream, 4 bytes, stored 0) and in which the nodes named are linked under the keyed box anim_box (its position has keys at
/// frames 0, 5 and 10, the value the file stores of it holds at frame 0 only). At another time than 0 the keys of the scene are
/// put out of the order of their times, which leaves its keyed controllers without a value the tools read there
bool testSceneCopy(const std::string &target, sint32 ticks, const std::vector<std::string> &underKeyedBox, std::string &err)
{
	CMaxDocument doc;
	if (!doc.load(PIPELINE_MAX_TEST_SCENE, err, false))
		return false;
	PIPELINE::MAX::BUILTIN::CNodeImpl *box = nodeNamed(doc.scene(), "anim_box");
	if (!box)
	{
		err = "no node anim_box in the test scene";
		return false;
	}
	for (size_t i = 0; i < underKeyedBox.size(); ++i)
	{
		PIPELINE::MAX::BUILTIN::CNodeImpl *node = nodeNamed(doc.scene(), underKeyedBox[i]);
		if (!node)
		{
			err = "no node " + underKeyedBox[i] + " in the test scene";
			return false;
		}
		node->setParent(box);
	}
	CMaxDocument::SSaveOptions options;
	if (ticks != 0)
	{
		PIPELINE_TEST::unorderKeys(doc.scene());
		const std::vector<uint8> *stored = doc.stream("Config");
		if (!stored)
		{
			err = "no Config stream";
			return false;
		}
		std::vector<uint8> config = *stored;
		const uint8 leaf[10] = { 0x70, 0x00, 0x0a, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };
		size_t found = std::string::npos, count = 0;
		for (size_t i = 0; i + sizeof(leaf) <= config.size(); ++i)
		{
			if (memcmp(&config[i], leaf, sizeof(leaf)) == 0)
			{
				found = i;
				++count;
			}
		}
		if (count != 1)
		{
			err = NLMISC::toString("the time leaf is found %u times in the Config stream", (uint)count);
			return false;
		}
		memcpy(&config[found + 6], &ticks, 4);
		options.ReplaceStreams.push_back(CMaxDocument::TStream("Config", config));
	}
	return doc.saveCopy(target, err, options);
}

/// The error the readers give for the position of anim_box at frame 25, as the painter says it of a node linked under it
const char *const s_BoxNotAt25 = "(node 'anim_box': its Bezier Position controller (0x00002008, 0x00000000) has no value at frame 25 that the tools read: "
                                 "it has 3 keys, from frame 5 to frame 10, and its keys are not in the order of their times";

/// The lines of a log that hold a text
std::string linesWith(const std::string &log, const std::string &text)
{
	std::ifstream f(log.c_str());
	std::string line, out;
	while (std::getline(f, line))
		if (line.find(text) != std::string::npos)
			out += line + "\n";
	return out;
}

/// The stream of a file, or empty
std::vector<uint8> streamOf(const TStreams &streams, const std::string &name)
{
	for (size_t i = 0; i < streams.size(); ++i)
		if (streams[i].first == name)
			return streams[i].second;
	return std::vector<uint8>();
}

const char *const s_Summary = "\05SummaryInformation";

/// A picture whose pixels differ from their neighbours, red green blue, rows from the top
std::vector<uint8> patternRgb(uint width, uint height)
{
	std::vector<uint8> rgb((size_t)width * height * 3);
	for (size_t i = 0; i < rgb.size(); ++i)
		rgb[i] = (uint8)(i * 7 + i / 384);
	return rgb;
}

/// The picture written as a 32-bit .tga
bool writePicture(const std::string &path, uint width, uint height, const std::vector<uint8> &rgb)
{
	NLMISC::CBitmap bmp;
	bmp.resize(width, height, NLMISC::CBitmap::RGBA);
	NLMISC::CObjectVector<uint8> &px = bmp.getPixels();
	for (size_t i = 0; i < (size_t)width * height; ++i)
	{
		px[i * 4] = rgb[i * 3];
		px[i * 4 + 1] = rgb[i * 3 + 1];
		px[i * 4 + 2] = rgb[i * 3 + 2];
		px[i * 4 + 3] = 255;
	}
	NLMISC::COFile f;
	return f.open(path) && bmp.writeTGA(f, 32, false);
}

void put32(std::vector<uint8> &b, uint32 v)
{
	for (int i = 0; i < 4; ++i)
		b.push_back((uint8)(v >> (8 * i)));
}

/// A summary information stream as earlier saves of the painter wrote one for a file without: the code page and the
/// thumbnail as a clipboard value of a bare bitmap (format 8: its header, then the rows from the bottom), not the
/// metafile picture of the modelling program
std::vector<uint8> earlierPainterSummary(uint width, uint height)
{
	std::vector<uint8> dib;
	const uint32 stride = (width * 3 + 3) & ~3u;
	put32(dib, 40);
	put32(dib, width);
	put32(dib, height);
	put32(dib, 1 | (24 << 16));
	put32(dib, 0);
	put32(dib, stride * height);
	put32(dib, 2834);
	put32(dib, 2834);
	put32(dib, 0);
	put32(dib, 0);
	dib.resize(dib.size() + stride * height, 0x40);
	std::vector<uint8> value;
	put32(value, 71); // VT_CF
	put32(value, 4 + 4 + (uint32)dib.size());
	put32(value, 0xFFFFFFFF);
	put32(value, 8); // a bitmap
	value.insert(value.end(), dib.begin(), dib.end());
	while (value.size() % 4)
		value.push_back(0);
	const uint8 fmtid[16] = { 0xe0, 0x85, 0x9f, 0xf2, 0xf9, 0x4f, 0x68, 0x10, 0xab, 0x91, 0x08, 0x00, 0x2b, 0x27, 0xb3, 0xd9 };
	std::vector<uint8> s;
	put32(s, 0xFFFE);
	put32(s, 0x00020105);
	s.insert(s.end(), 16, 0);
	put32(s, 1);
	s.insert(s.end(), fmtid, fmtid + 16);
	put32(s, 48);
	put32(s, 8 + 16 + 8 + (uint32)value.size());
	put32(s, 2);
	put32(s, 1);
	put32(s, 24);
	put32(s, 17);
	put32(s, 32);
	put32(s, 2); // VT_I2: the code page 1252
	put32(s, 1252);
	s.insert(s.end(), value.begin(), value.end());
	return s;
}

} // namespace

// A save with a thumbnail writes it as the modelling program does, 128 pixels wide in the proportions of the picture, and
// changes no other stream than the summary information: read back by the library, it is the picture given
TEST(ZonePainterSave, AThumbnailIsWrittenInTheFormOfTheModellingProgram)
{
	const std::string graphics = graphicsDir();
	const std::string source = graphics + "landscape/ligo/lacustre/max/zonematerial-bassin-ilot_croix.max";
	const std::string bank = graphics + "landscape/_texture_tiles/lacustre/lacustre.bank";
	if (graphics.empty() || !NLMISC::CFile::fileExists(source) || !NLMISC::CFile::fileExists(bank))
		GTEST_SKIP() << "NEL_GRAPHICS_DIR does not hold the lacustre fixture and its bank";
	const std::string dir = scratchDir("thumbnail");
	const std::string src = dir + "src.max";
	ASSERT_TRUE(NLMISC::CFile::copyFile(src, source));
	{
		std::ofstream f((dir + "paint.script").c_str());
		f << "tile 0 0 0 0 1\n";
	}
	const std::vector<uint8> rgb = patternRgb(128, 64);
	ASSERT_TRUE(writePicture(dir + "picture.tga", 128, 64, rgb));
	ASSERT_EQ(0, runPainter({ src, "--bank", bank, "--paint-script", dir + "paint.script", "--save", dir + "plain.max" }, dir + "plain.log"))
	    << tail(dir + "plain.log", 6);
	ASSERT_EQ(0, runPainter({ src, "--bank", bank, "--paint-script", dir + "paint.script", "--save", dir + "thumb.max", "--thumbnail",
	                          "--thumbnail-picture", dir + "picture.tga" }, dir + "thumb.log"))
	    << tail(dir + "thumb.log", 6);
	EXPECT_TRUE(logHas(dir + "thumb.log", "OK thumbnail: 128x64 -> SummaryInformation")) << tail(dir + "thumb.log", 6);

	TStreams plain, thumb;
	std::string err;
	ASSERT_TRUE(CMaxDocument::readFileStreams(dir + "plain.max", plain, err)) << err;
	ASSERT_TRUE(CMaxDocument::readFileStreams(dir + "thumb.max", thumb, err)) << err;
	ASSERT_EQ(plain.size(), thumb.size());
	for (size_t i = 0; i < plain.size(); ++i)
	{
		if (plain[i].first == s_Summary)
			EXPECT_NE(plain[i].second, thumb[i].second);
		else
			EXPECT_EQ(plain[i].second, thumb[i].second) << plain[i].first;
	}
	uint width = 0, height = 0;
	std::vector<uint8> back;
	ASSERT_TRUE(PIPELINE::MAX::summaryThumbnailPixels(streamOf(thumb, s_Summary), width, height, back, err)) << err;
	EXPECT_EQ(128u, width);
	EXPECT_EQ(64u, height);
	EXPECT_TRUE(back == rgb);

	// a larger picture is made 128 pixels wide, in its proportions
	ASSERT_TRUE(writePicture(dir + "large.tga", 300, 100, patternRgb(300, 100)));
	ASSERT_EQ(0, runPainter({ src, "--bank", bank, "--paint-script", dir + "paint.script", "--save", dir + "large.max", "--thumbnail",
	                          "--thumbnail-picture", dir + "large.tga" }, dir + "large.log"))
	    << tail(dir + "large.log", 6);
	TStreams large;
	ASSERT_TRUE(CMaxDocument::readFileStreams(dir + "large.max", large, err)) << err;
	ASSERT_TRUE(PIPELINE::MAX::summaryThumbnailSize(streamOf(large, s_Summary), width, height, err)) << err;
	EXPECT_EQ(128u, width);
	EXPECT_EQ(43u, height);
}

// A thumbnail an earlier save of the painter wrote (a bare bitmap) is not the program's form: --thumb-extract refuses it
// with the library's reason, and the next save with a thumbnail writes the program's form in its place
TEST(ZonePainterSave, AThumbnailOfAnEarlierSaveIsRefusedAndWrittenAgain)
{
	const std::string graphics = graphicsDir();
	const std::string source = graphics + "landscape/ligo/lacustre/max/zonematerial-bassin-ilot_croix.max";
	const std::string bank = graphics + "landscape/_texture_tiles/lacustre/lacustre.bank";
	if (graphics.empty() || !NLMISC::CFile::fileExists(source) || !NLMISC::CFile::fileExists(bank))
		GTEST_SKIP() << "NEL_GRAPHICS_DIR does not hold the lacustre fixture and its bank";
	const std::string dir = scratchDir("thumbnail_earlier");
	const std::string earlier = dir + "earlier.max";
	{
		CMaxDocument doc;
		std::string err;
		ASSERT_TRUE(doc.load(source, err, false)) << err;
		CMaxDocument::SSaveOptions options;
		options.ReplaceStreams.push_back(CMaxDocument::TStream(s_Summary, earlierPainterSummary(128, 64)));
		ASSERT_TRUE(doc.saveCopy(earlier, err, options)) << err;
	}
	const std::string log = dir + "extract.log";
	EXPECT_EQ(1, runPainter({ earlier, "--thumb-extract", dir + "out.tga" }, log)) << tail(log, 6);
	EXPECT_TRUE(logHas(log, "FAIL thumb-extract: " + earlier + ": the thumbnail is not a metafile picture")) << tail(log, 6);
	EXPECT_FALSE(NLMISC::CFile::fileExists(dir + "out.tga"));

	{
		std::ofstream f((dir + "paint.script").c_str());
		f << "tile 0 0 0 0 1\n";
	}
	const std::vector<uint8> rgb = patternRgb(128, 64);
	ASSERT_TRUE(writePicture(dir + "picture.tga", 128, 64, rgb));
	ASSERT_EQ(0, runPainter({ earlier, "--bank", bank, "--paint-script", dir + "paint.script", "--save", dir + "again.max", "--thumbnail",
	                          "--thumbnail-picture", dir + "picture.tga" }, dir + "again.log"))
	    << tail(dir + "again.log", 6);
	TStreams again;
	std::string err;
	ASSERT_TRUE(CMaxDocument::readFileStreams(dir + "again.max", again, err)) << err;
	uint width = 0, height = 0;
	std::vector<uint8> back;
	ASSERT_TRUE(PIPELINE::MAX::summaryThumbnailPixels(streamOf(again, s_Summary), width, height, back, err)) << err;
	EXPECT_EQ(128u, width);
	EXPECT_EQ(64u, height);
	EXPECT_TRUE(back == rgb);
}

TEST(ZonePainterSave, NullEditOverTheLigoFilesIsIdentical)
{
	const std::string graphics = graphicsDir();
	if (graphics.empty() || !NLMISC::CFile::isDirectory(graphics + "landscape/ligo"))
		GTEST_SKIP() << "NEL_GRAPHICS_DIR does not hold landscape/ligo";
	std::vector<std::string> all, files;
	NLMISC::CPath::getPathContent(graphics + "landscape/ligo", true, false, true, all);
	for (size_t i = 0; i < all.size(); ++i)
		if (NLMISC::toLowerAscii(NLMISC::CFile::getExtension(all[i])) == "max")
			files.push_back(all[i]);
	std::sort(files.begin(), files.end());
	ASSERT_FALSE(files.empty());
	const std::string dir = scratchDir("null_edit");

	std::atomic<size_t> next(0);
	std::atomic<uint> identical(0), notWritable(0);
	std::mutex failMutex;
	std::vector<std::string> failures;
	const uint threads = std::max(1u, std::min(8u, std::thread::hardware_concurrency()));
	std::vector<std::thread> pool;
	for (uint t = 0; t < threads; ++t)
	{
		pool.push_back(std::thread([&, t]() {
			for (size_t i = next++; i < files.size(); i = next++)
			{
				const std::string &file = files[i];
				const std::string out = dir + NLMISC::toString("null_%u.max", (uint)i);
				const std::string ref = dir + NLMISC::toString("lib_%u.max", (uint)i);
				const std::string log = dir + NLMISC::toString("null_%u.log", (uint)i);
				std::string why;
				const int rc = runPainter({ file, "--null-edit", "--out", out, "--verify-identical" }, log);
				bool ok = rc == 0 && logHas(log, "OK null-edit: identical to the input with the tool's saver records");
				if (!ok)
				{
					why = NLMISC::toString("exit %d\n", rc) + tail(log, 4);
					// A file the library does not save is not saved by the painter either
					if (logHas(log, "cannot be saved"))
					{
						++notWritable;
						why = "not writable: " + why;
					}
				}
				// The input as a tool's save writes it: with the saver records a tool writes
				PIPELINE::MAX::TOOLSAVE::SFileStreams in, expected, got;
				std::string err;
				if (ok && (!PIPELINE::MAX::TOOLSAVE::readFile(file, in, err) || !PIPELINE::MAX::TOOLSAVE::readFile(out, got, err)
				        || !PIPELINE::MAX::TOOLSAVE::asAToolSavesIt(in, expected, err)))
				{
					why = err;
					ok = false;
				}
				if (ok && !PIPELINE::MAX::TOOLSAVE::compare(expected, got, true, PIPELINE::MAX::TOOLSAVE::AgainstToolSave, why))
					ok = false;
				if (ok && !libraryNullSave(file, ref, err))
				{
					why = "the document class does not save it: " + err;
					ok = false;
				}
				if (ok && bytesOf(out) != bytesOf(ref))
				{
					why = "not the file the document class writes";
					ok = false;
				}
				if (ok)
				{
					++identical;
					NLMISC::CFile::deleteFile(out);
					NLMISC::CFile::deleteFile(ref);
					NLMISC::CFile::deleteFile(log);
				}
				else
				{
					std::lock_guard<std::mutex> lock(failMutex);
					failures.push_back(file + ": " + why);
				}
			}
		}));
	}
	for (size_t t = 0; t < pool.size(); ++t)
		pool[t].join();
	std::sort(failures.begin(), failures.end());
	for (size_t i = 0; i < failures.size(); ++i)
		ADD_FAILURE() << failures[i];
	std::cout << "files=" << files.size() << " identical=" << identical << " failed=" << failures.size() << " not-writable=" << notWritable
	          << std::endl;
}

// The zones the painter writes (--dump-zones) are of the stream version the export tools write, that of the reference
// export: CZone of version 5, its first byte
TEST(ZonePainterSave, TheDumpedZonesAreOfTheVersionOfTheExport)
{
	const std::string graphics = graphicsDir();
	const std::string source = graphics + "landscape/ligo/lacustre/max/zonematerial-bassin-ilot_croix.max";
	if (graphics.empty() || !NLMISC::CFile::fileExists(source))
		GTEST_SKIP() << "NEL_GRAPHICS_DIR does not hold the lacustre fixture";
	const std::string dir = scratchDir("dump_zones");
	ASSERT_EQ(0, runPainter({ source, "--dump-zones", dir + "zones" }, dir + "dump.log")) << tail(dir + "dump.log", 6);
	std::vector<std::string> files;
	NLMISC::CPath::getPathContent(dir + "zones", false, false, true, files);
	ASSERT_FALSE(files.empty()) << tail(dir + "dump.log", 6);
	for (size_t i = 0; i < files.size(); ++i)
	{
		const std::vector<uint8> bytes = bytesOf(files[i]);
		ASSERT_FALSE(bytes.empty()) << files[i];
		EXPECT_EQ(5, (int)bytes[0]) << files[i];
	}
}

// The paint targets of a transition file are the patches the export places on the transition scheme, those the script
// selects: the brick zonematerial-converted-202_dy.max, copied under a transition name, has besides its patch 202_DY
// and frozen neighbours a copy 202_DY01 under an Edit Mesh, which the script does not select (--dump-zone-props)
TEST(ZonePainterSave, ThePaintTargetsOfATransitionAreThePatchesTheExportTakes)
{
	const std::string graphics = graphicsDir();
	const std::string source = graphics + "landscape/ligo/lacustre/max/zonematerial-converted-202_dy.max";
	if (graphics.empty() || !NLMISC::CFile::fileExists(source))
		GTEST_SKIP() << "NEL_GRAPHICS_DIR does not hold the lacustre brick with a patch under an Edit Mesh";
	const std::string dir = scratchDir("transition_targets");
	const std::string src = dir + "zonetransition-lacustre-converted-202.max";
	ASSERT_TRUE(NLMISC::CFile::copyFile(src, source));
	ASSERT_EQ(0, runPainter({ "--dump-zone-props", src }, dir + "props.log")) << tail(dir + "props.log", 12);
	EXPECT_TRUE(logHas(dir + "props.log", "zone '202_DY' frozen=0 eligible=1")) << tail(dir + "props.log", 12);
	EXPECT_TRUE(logHas(dir + "props.log", "zone '202_DY01' frozen=0 eligible=0")) << tail(dir + "props.log", 12);
	EXPECT_TRUE(logHas(dir + "props.log", "zone '201_DX' frozen=1 eligible=0")) << tail(dir + "props.log", 12);
}

TEST(ZonePainterSave, ScriptedPaintUndoAndOverwrite)
{
	const std::string graphics = graphicsDir();
	const std::string source = graphics + "landscape/ligo/lacustre/max/zonematerial-bassin-ilot_croix.max";
	const std::string bank = graphics + "landscape/_texture_tiles/lacustre/lacustre.bank";
	if (graphics.empty() || !NLMISC::CFile::fileExists(source) || !NLMISC::CFile::fileExists(bank))
		GTEST_SKIP() << "NEL_GRAPHICS_DIR does not hold the lacustre fixture and its bank";
	const std::string dir = scratchDir("scripted");
	const std::string src = dir + "src.max";
	ASSERT_TRUE(NLMISC::CFile::copyFile(src, source));
	{
		std::ofstream f((dir + "paint.script").c_str());
		f << "tile 0 0 0 0 1\n";
	}
	{
		std::ofstream f((dir + "undo.script").c_str());
		f << "tile 0 0 0 0 1\nundo\n";
	}

	ASSERT_EQ(0, runPainter({ src, "--null-edit", "--out", dir + "null.max", "--verify-identical" }, dir + "null.log")) << tail(dir + "null.log", 6);
	const std::vector<uint8> null = bytesOf(dir + "null.max");
	ASSERT_FALSE(null.empty());

	// A paint changes the bytes of the tiles it wrote and nothing else
	ASSERT_EQ(0, runPainter({ src, "--bank", bank, "--paint-script", dir + "paint.script", "--save", dir + "painted.max" }, dir + "paint.log"))
	    << tail(dir + "paint.log", 6);
	ASSERT_TRUE(logHas(dir + "paint.log", "OK line 1: tile (4 tile writes)")) << tail(dir + "paint.log", 6);
	const std::vector<uint8> painted = bytesOf(dir + "painted.max");
	EXPECT_EQ(painted.size(), null.size());
	EXPECT_EQ(8u, differingBytes(null, painted)) << "4 tile writes, 2 bytes each";
	TStreams nullStreams, paintedStreams;
	std::string err;
	ASSERT_TRUE(CMaxDocument::readFileStreams(dir + "null.max", nullStreams, err)) << err;
	ASSERT_TRUE(CMaxDocument::readFileStreams(dir + "painted.max", paintedStreams, err)) << err;
	ASSERT_EQ(nullStreams.size(), paintedStreams.size());
	for (size_t i = 0; i < nullStreams.size(); ++i)
	{
		if (nullStreams[i].first == "Scene")
			EXPECT_NE(nullStreams[i].second, paintedStreams[i].second);
		else
			EXPECT_EQ(nullStreams[i].second, paintedStreams[i].second) << nullStreams[i].first;
	}
	EXPECT_TRUE(bytesOf(src) == bytesOf(source)) << "a save to another file leaves the opened one";

	// Paint and undo: the null edit
	ASSERT_EQ(0, runPainter({ src, "--bank", bank, "--paint-script", dir + "undo.script", "--save", dir + "undone.max" }, dir + "undo.log"))
	    << tail(dir + "undo.log", 6);
	EXPECT_TRUE(bytesOf(dir + "undone.max") == null);

	// The overwrite path on a copy: a .bak of the file it replaced, the painted file in place
	const std::string ow = dir + "ow/";
	NLMISC::CFile::createDirectoryTree(ow);
	ASSERT_EQ(0, runPainter({ src, "--bank", bank, "--paint-script", dir + "paint.script", "--panel-save-test", "overwrite", "--out", ow + "x.max" }, dir + "ow.log"))
	    << tail(dir + "ow.log", 6);
	EXPECT_TRUE(logHas(dir + "ow.log", "OK backup -> ")) << tail(dir + "ow.log", 6);
	EXPECT_TRUE(logHas(dir + "ow.log", "OK save (overwrite) -> ")) << tail(dir + "ow.log", 6);
	EXPECT_TRUE(bytesOf(ow + "src.max") == painted);
	EXPECT_TRUE(bytesOf(ow + "src.max.bak") == bytesOf(source));
}

// --verify-identical compares with the input as a tool's save writes it, and a real difference still fails with the stream
// named: a null edit of the lacustre fixture after a scripted paint holds the painted tiles, so its Scene differs, and
// only its Scene (the saver records of its Config and document summary are those of the input stamped the same way)
TEST(ZonePainterSave, ANullEditThatDiffersFromItsInputNamesTheStream)
{
	const std::string graphics = graphicsDir();
	const std::string source = graphics + "landscape/ligo/lacustre/max/zonematerial-bassin-ilot_croix.max";
	const std::string bank = graphics + "landscape/_texture_tiles/lacustre/lacustre.bank";
	if (graphics.empty() || !NLMISC::CFile::fileExists(source) || !NLMISC::CFile::fileExists(bank))
		GTEST_SKIP() << "NEL_GRAPHICS_DIR does not hold the lacustre fixture and its bank";
	const std::string dir = scratchDir("verify_differs");
	{
		std::ofstream f((dir + "paint.script").c_str());
		f << "tile 0 0 0 0 1\n";
	}
	const std::string log = dir + "null.log";
	EXPECT_EQ(1, runPainter({ source, "--bank", bank, "--paint-script", dir + "paint.script", "--null-edit", "--out", dir + "null.max", "--verify-identical" }, log))
	    << tail(log, 6);
	EXPECT_TRUE(logHas(log, "ERROR: stream Scene differs from the input with the tool's saver records")) << linesWith(log, "ERROR");
	EXPECT_FALSE(logHas(log, "ERROR: stream Config")) << linesWith(log, "ERROR");
	EXPECT_FALSE(logHas(log, "ERROR: stream DocumentSummaryInformation")) << linesWith(log, "ERROR");
	EXPECT_TRUE(logHas(log, "FAIL null-edit: not identical to the input with the tool's saver records (1 difference)")) << tail(log, 6);
}

// --verify-identical also fails for a file whose directory holds a time, which a tool's save does not write: the null edit of
// a copy of the test scene is identical, and the same file with a time in its root entry is not, with a line that names it
// (a file of the document class has none, so the time is put there; --verify-only compares a file written earlier)
TEST(ZonePainterSave, ANullEditWhoseDirectoryHoldsATimeIsNotIdentical)
{
	const std::string dir = scratchDir("verify_times");
	const std::string src = dir + "src.max", saved = dir + "null.max", timed = dir + "timed.max";
	std::string err;
	ASSERT_TRUE(testSceneCopy(src, 0, {}, err)) << err;
	ASSERT_EQ(0, runPainter({ src, "--null-edit", "--out", saved, "--verify-identical" }, dir + "null.log")) << tail(dir + "null.log", 6);
	EXPECT_FALSE(logHas(dir + "null.log", "holds times")) << linesWith(dir + "null.log", "ERROR");

	std::vector<uint8> bytes = bytesOf(saved);
	ASSERT_GE(bytes.size(), 512u);
	uint16 shift;
	uint32 firstDirectory;
	memcpy(&shift, &bytes[30], 2);
	memcpy(&firstDirectory, &bytes[48], 4);
	const size_t root = ((size_t)firstDirectory + 1) << shift;
	ASSERT_LT(root + 128, bytes.size());
	ASSERT_EQ(5, bytes[root + 66]) << "the first entry of the directory is the root";
	bytes[root + 108] = 1; // the modification time of the root entry
	{
		std::ofstream f(timed.c_str(), std::ios::binary);
		f.write((const char *)&bytes[0], (std::streamsize)bytes.size());
	}
	const std::string log = dir + "timed.log";
	EXPECT_EQ(1, runPainter({ src, "--null-edit", "--out", timed, "--verify-identical", "--verify-only" }, log)) << tail(log, 6);
	EXPECT_TRUE(logHas(log, "ERROR: the directory of '" + timed + "' holds times")) << linesWith(log, "ERROR");
	EXPECT_FALSE(logHas(log, "ERROR: stream")) << "only the time differs: " << linesWith(log, "ERROR");
	EXPECT_EQ(0, runPainter({ src, "--null-edit", "--out", saved, "--verify-identical", "--verify-only" }, dir + "again.log")) << tail(dir + "again.log", 6);
}

// A zone whose place is not read at the time of its file refuses the open as a whole, in every mode that opens a file: the
// error names the file, the zone, the node and its controller, and the remedy; exit code 1, nothing written. The brick 1_AA
// linked under anim_box: at frame 25 it has no place, at frame 0 the same file opens
TEST(ZonePainterValueAtTime, AZoneWithoutAPlaceAtTheTimeOfItsFileRefusesTheOpen)
{
	const std::string dir = scratchDir("time_zone");
	const std::string at25 = dir + "brick_at_25.max", at0 = dir + "brick_at_0.max";
	std::string err;
	ASSERT_TRUE(testSceneCopy(at25, 4000, { "1_AA" }, err)) << err;
	ASSERT_TRUE(testSceneCopy(at0, 0, { "1_AA" }, err)) << err;
	const std::string said = "ERROR: " + at25 + ": the file is not opened: the place of its zone '1_AA' is not read at the time of the file " + s_BoxNotAt25;

	EXPECT_EQ(1, runPainter({ at25, "--null-edit", "--out", dir + "null.max" }, dir + "null.log")) << tail(dir + "null.log", 6);
	EXPECT_TRUE(logHas(dir + "null.log", said)) << tail(dir + "null.log", 6);
	EXPECT_TRUE(logHas(dir + "null.log", "Put a key there, or save the file with the time slider there, which stores its value)"))
	    << linesWith(dir + "null.log", "ERROR");
	EXPECT_FALSE(NLMISC::CFile::fileExists(dir + "null.max"));

	const std::string zonesDir = dir + "zones/";
	NLMISC::CFile::createDirectoryTree(zonesDir);
	EXPECT_EQ(1, runPainter({ at25, "--dump-zones", zonesDir }, dir + "zones.log")) << tail(dir + "zones.log", 6);
	EXPECT_TRUE(logHas(dir + "zones.log", said)) << tail(dir + "zones.log", 6);
	std::vector<std::string> written;
	NLMISC::CPath::getPathContent(zonesDir, false, false, true, written);
	EXPECT_TRUE(written.empty()) << written.size() << " zones written";

	// the file at frame 0: the zone has its place, the open goes on
	EXPECT_EQ(0, runPainter({ at0, "--dump-zones", dir + "zones0/" }, dir + "zones0.log")) << tail(dir + "zones0.log", 6);
	EXPECT_FALSE(logHas(dir + "zones0.log", "is not read at the time of the file")) << linesWith(dir + "zones0.log", "ERROR");
}

// No save is written from a file whose zone has no place at the time of the file: the scripted paint with --save, and the
// overwrite of the panel's save, write no file and no backup (the bank of the lacustre fixture, NEL_GRAPHICS_DIR)
TEST(ZonePainterValueAtTime, NoSaveIsWrittenFromAFileWhoseZoneHasNoPlace)
{
	const std::string graphics = graphicsDir();
	const std::string bank = graphics + "landscape/_texture_tiles/lacustre/lacustre.bank";
	if (graphics.empty() || !NLMISC::CFile::fileExists(bank))
		GTEST_SKIP() << "NEL_GRAPHICS_DIR does not hold the lacustre bank";
	const std::string dir = scratchDir("time_save");
	const std::string src = dir + "src.max";
	std::string err;
	ASSERT_TRUE(testSceneCopy(src, 4000, { "1_AA" }, err)) << err;
	{
		std::ofstream f((dir + "none.script").c_str());
		f << "# nothing painted\n";
	}
	const std::string said = "ERROR: " + src + ": the file is not opened: the place of its zone '1_AA' is not read at the time of the file " + s_BoxNotAt25;

	EXPECT_EQ(1, runPainter({ src, "--bank", bank, "--paint-script", dir + "none.script", "--save", dir + "saved.max" }, dir + "save.log"))
	    << tail(dir + "save.log", 6);
	EXPECT_TRUE(logHas(dir + "save.log", said)) << tail(dir + "save.log", 6);
	EXPECT_FALSE(NLMISC::CFile::fileExists(dir + "saved.max"));

	const std::string ow = dir + "ow/";
	NLMISC::CFile::createDirectoryTree(ow);
	EXPECT_EQ(1, runPainter({ src, "--bank", bank, "--paint-script", dir + "none.script", "--panel-save-test", "overwrite", "--out", ow + "x.max" }, dir + "ow.log"))
	    << tail(dir + "ow.log", 6);
	EXPECT_TRUE(logHas(dir + "ow.log", said)) << tail(dir + "ow.log", 6);
	std::vector<std::string> written;
	NLMISC::CPath::getPathContent(ow, false, false, true, written);
	EXPECT_TRUE(written.empty()) << written.size() << " files written, the first " << (written.empty() ? std::string() : written[0]);
}

// The neighbour hints the embedded copies of a file give (--dump-neighbor-hints) are not dumped where a copy has no place at
// the time of the file, which would place the neighbour of its name: the error and exit code 1. The frozen copy 2_AA linked
// under anim_box: at frame 25 it has no place, at frame 0 the hints are dumped
TEST(ZonePainterValueAtTime, TheNeighbourHintsOfAnEmbeddedCopyWithoutAPlaceAreNotDumped)
{
	const std::string dir = scratchDir("time_hints");
	const std::string at25 = dir + "copy_at_25.max", at0 = dir + "copy_at_0.max";
	std::string err;
	ASSERT_TRUE(testSceneCopy(at25, 4000, { "2_AA" }, err)) << err;
	ASSERT_TRUE(testSceneCopy(at0, 0, { "2_AA" }, err)) << err;

	const std::string said = "ERROR: " + at25 + ": no neighbour hint is dumped: the place of its zone '2_AA', which places the neighbour of that name, "
	    + "is not read at the time of the file " + s_BoxNotAt25;
	EXPECT_EQ(1, runPainter({ "--dump-neighbor-hints", at25 }, dir + "hints.log")) << tail(dir + "hints.log", 6);
	EXPECT_TRUE(logHas(dir + "hints.log", said)) << tail(dir + "hints.log", 6);
	EXPECT_FALSE(logHas(dir + "hints.log", "neighbor-hints dump")) << tail(dir + "hints.log", 6);

	EXPECT_EQ(0, runPainter({ "--dump-neighbor-hints", at0 }, dir + "hints0.log")) << tail(dir + "hints0.log", 6);
	EXPECT_TRUE(logHas(dir + "hints0.log", "neighbor-hints dump 'copy_at_0': source=embedded count=2")) << tail(dir + "hints0.log", 6);
}

// The seasons of the bank are those of the tiles in the graphics folder: that of the project the input is in, and the one
// given with --db instead, which the painter takes before it opens the bank
TEST(ZonePainterSave, TheSeasonsOfTheBankAreThoseOfTheGraphicsFolder)
{
	const std::string graphics = graphicsDir();
	const std::string source = graphics + "landscape/ligo/lacustre/max/zonematerial-bassin-ilot_croix.max";
	const std::string bank = graphics + "landscape/_texture_tiles/lacustre/lacustre.bank";
	if (graphics.empty() || !NLMISC::CFile::fileExists(source) || !NLMISC::CFile::fileExists(bank))
		GTEST_SKIP() << "NEL_GRAPHICS_DIR does not hold the lacustre fixture and its bank";
	const std::string dir = scratchDir("db_root");
	const std::string project = dir + "project/graphics/", given = dir + "given/";
	NLMISC::CFile::createDirectoryTree(dir + "project/.nel");
	NLMISC::CFile::createDirectoryTree(project + "landscape/_texture_tiles/lacustre_sp");
	NLMISC::CFile::createDirectoryTree(given + "landscape/_texture_tiles/lacustre_wi");
	NLMISC::CFile::createDirectoryTree(project + "sfx");
	const std::string src = project + "sfx/src.max";
	ASSERT_TRUE(NLMISC::CFile::copyFile(src, source));
	{
		std::ofstream f((dir + "none.script").c_str());
		f << "\n";
	}

	ASSERT_EQ(0, runPainter({ src, "--bank", bank, "--paint-script", dir + "none.script" }, dir + "project.log")) << tail(dir + "project.log", 6);
	EXPECT_TRUE(logHas(dir + "project.log", "season: available sp (")) << tail(dir + "project.log", 12);
	ASSERT_EQ(0, runPainter({ src, "--db", given, "--bank", bank, "--paint-script", dir + "none.script" }, dir + "given.log")) << tail(dir + "given.log", 6);
	EXPECT_TRUE(logHas(dir + "given.log", "season: available wi (")) << tail(dir + "given.log", 12);
}

// The objects the view shows around the zones, built without a view (--dump-context): the meshes of the test scene at their
// places (box_plain at (40, 0, 0), anim_box at (40, 80, 0), its keys' value at frame 0), its lights, no zone
TEST(ZonePainterSave, TheContextObjectsAreBuiltAsTheViewBuildsThem)
{
	const std::string dir = scratchDir("context");
	EXPECT_EQ(0, runPainter({ "--dump-context", PIPELINE_MAX_TEST_SCENE }, dir + "context.log")) << tail(dir + "context.log", 6);
	EXPECT_TRUE(logHas(dir + "context.log", "context mesh 'box_plain' at (40.000, 0.000, 0.000)")) << tail(dir + "context.log", 6);
	EXPECT_TRUE(logHas(dir + "context.log", "context mesh 'anim_box' at (40.000, 80.000, 0.000)")) << tail(dir + "context.log", 6);
	EXPECT_TRUE(logHas(dir + "context.log", "context light 'light_omni' point realtime")) << linesWith(dir + "context.log", "context light");
	EXPECT_FALSE(logHas(dir + "context.log", "context mesh '1_AA'")) << "a zone is no context object";
	EXPECT_TRUE(logHas(dir + "context.log", "OK dump-context: ")) << tail(dir + "context.log", 6);
}

// An object shown around the zones a value of which is not read at the time of its file is left out of the view with its
// error, and the rest of the scene is shown: the keyed box anim_box itself and the light light_omni linked under it, at
// frame 25; box_plain and the other lights stay (--dump-context builds them as the view does)
TEST(ZonePainterValueAtTime, AContextObjectWithoutAPlaceIsLeftOutOfTheView)
{
	const std::string dir = scratchDir("time_context");
	const std::string at25 = dir + "context_at_25.max";
	std::string err;
	ASSERT_TRUE(testSceneCopy(at25, 4000, { "light_omni" }, err)) << err;
	const std::string log = dir + "context.log";
	EXPECT_EQ(0, runPainter({ "--dump-context", at25 }, log)) << tail(log, 6);

	const std::string mesh = "ERROR: " + at25 + ": the mesh 'anim_box' is left out of the view: a value it is made of is not read at the time of "
	    + "the file (its Bezier Position controller (0x00002008, 0x00000000) has no value at frame 25 that the tools read";
	EXPECT_TRUE(logHas(log, mesh)) << linesWith(log, "ERROR");
	const std::string light = "ERROR: " + at25 + ": the light 'light_omni' is left out of the view: a value it is made of is not read at the time of "
	    + "the file " + s_BoxNotAt25;
	EXPECT_TRUE(logHas(log, light)) << linesWith(log, "ERROR");
	EXPECT_FALSE(logHas(log, "context mesh 'anim_box'")) << linesWith(log, "anim_box");
	EXPECT_FALSE(logHas(log, "context light 'light_omni'")) << linesWith(log, "light_omni");
	EXPECT_TRUE(logHas(log, "context mesh 'box_plain' at (40.000, 0.000, 0.000)")) << tail(log, 6);
	EXPECT_TRUE(logHas(log, "context light 'light_dir' directional realtime")) << linesWith(log, "context light");
	EXPECT_TRUE(logHas(log, "OK dump-context: ")) << tail(log, 6);
}

// The command line: an option the painter does not know and an argument past its input are usage errors (exit code 2, a
// line that names the argument), refused before anything is read; they were passed over, and the painter went on with the
// rest (here a headless dump). --help ends with exit code 0
TEST(ZonePainterCommandLine, AnArgumentThePainterDoesNotTakeIsAUsageError)
{
	const std::string dir = scratchDir("command_line");
	const std::string src = dir + "src.max";
	ASSERT_TRUE(NLMISC::CFile::copyFile(src, PIPELINE_MAX_TEST_SCENE));
	EXPECT_EQ(2, runPainter({ "--bogus-option", "--dump-zone-props", src }, dir + "unknown.log")) << tail(dir + "unknown.log", 6);
	EXPECT_TRUE(logHas(dir + "unknown.log", "ERROR: unknown option '--bogus-option' (zone_painter")) << tail(dir + "unknown.log", 6);
	EXPECT_FALSE(logHas(dir + "unknown.log", "1_AA")) << "the file is not read: " << tail(dir + "unknown.log", 6);
	EXPECT_EQ(2, runPainter({ "--dump-zone-props", src, src, src }, dir + "extra.log")) << tail(dir + "extra.log", 6);
	EXPECT_TRUE(logHas(dir + "extra.log", "ERROR: unexpected argument '" + src + "' (zone_painter")) << tail(dir + "extra.log", 6);
	EXPECT_EQ(0, runPainter({ "--help" }, dir + "help.log")) << tail(dir + "help.log", 6);
	EXPECT_TRUE(logHas(dir + "help.log", "Usage: zone_painter")) << tail(dir + "help.log", 6);
}

// An option given without its value is refused before it is read (a mode read the first value of none)
TEST(ZonePainterCommandLine, AnOptionWithoutItsValueIsAUsageError)
{
	const std::string dir = scratchDir("command_line_value");
	EXPECT_EQ(2, runPainter({ "--dump-zone-props" }, dir + "novalue.log")) << tail(dir + "novalue.log", 6);
	EXPECT_TRUE(logHas(dir + "novalue.log", "ERROR: the option '--dump-zone-props' is given without its value (zone_painter")) << tail(dir + "novalue.log", 6);
}

/* end of file */
