/**
 * \file zone_painter_save.test.cpp
 * \brief Saves of the zone painter, run as a program over landscape files.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * Runs the zone_painter executable in its headless modes (no window, no 3D driver) and checks
 * the files it writes with the library's document class:
 * - --null-edit over every .max under landscape/ligo of the graphics folder (NEL_GRAPHICS_DIR):
 *   every stream comes back, and the file is the one the document class writes for it;
 * - a scripted paint: only the tiles painted change, an undo gives the null edit back, and the
 *   overwrite path keeps a .bak of the file it replaced;
 * - the paint targets of a transition file (--dump-zone-props) are the patches the export takes.
 * The tests are skipped when NEL_GRAPHICS_DIR is not set.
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
#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>

#include "../../pipeline_max/max_document.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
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

bool sameStreams(const TStreams &a, const TStreams &b, std::string &why)
{
	if (a.size() != b.size())
	{
		why = NLMISC::toString("%u streams instead of %u", (uint)b.size(), (uint)a.size());
		return false;
	}
	for (size_t i = 0; i < a.size(); ++i)
	{
		const std::vector<uint8> *found = nullptr;
		for (size_t k = 0; k < b.size() && !found; ++k)
			if (b[k].first == a[i].first)
				found = &b[k].second;
		if (!found || *found != a[i].second)
		{
			why = "stream '" + a[i].first + "' differs";
			return false;
		}
	}
	return true;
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

} // namespace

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
				bool ok = rc == 0 && logHas(log, "OK null-edit: 0 stream diffs");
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
				TStreams in, got;
				std::string err;
				if (ok && (!CMaxDocument::readFileStreams(file, in, err) || !CMaxDocument::readFileStreams(out, got, err)))
				{
					why = err;
					ok = false;
				}
				if (ok && !sameStreams(in, got, why))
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

/* end of file */
