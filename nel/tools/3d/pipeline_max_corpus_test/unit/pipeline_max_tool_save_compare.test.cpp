/**
 * \file pipeline_max_tool_save_compare.test.cpp
 * \brief The comparison of a tool's save with its input (pipeline_max/tool_save_compare.h)
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * A save of the document class writes the saver records a tool writes, so a null save is compared with
 * the input with that step applied in memory. On the test scene of the library's test folder, and on
 * the same scene with a last saver other than the tool (one letter of the saver's user name and of the
 * summary's "User Name=" line changed): a null save is identical to its input with the tool's saver
 * records, not to the input as read; a difference made up in any stream of the saved file fails and
 * names that stream, and so do a stream left out or added, another order and another class id. The times
 * of a directory are held against those of what the file must be: none in a tool's save, those of the
 * input in the backup a save keeps of it.
 */

/*
 * Copyright (C) 2026  by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE.  If not, see
 * <http://www.gnu.org/licenses/>.
 */

#include <gtest/gtest.h>

#include <nel/misc/types_nl.h>
#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "../../pipeline_max/max_document.h"
#include "../../pipeline_max/storage_ole.h"
#include "../../pipeline_max/tool_stamp.h"
#include "../../pipeline_max/tool_save_compare.h"

namespace TOOLSAVE = PIPELINE::MAX::TOOLSAVE;

using namespace PIPELINE::MAX;
using TOOLSAVE::SFileStreams;

namespace {

typedef std::vector<uint8> TBytes;

const char *const s_Summary = "\05DocumentSummaryInformation";

std::string scratch(const std::string &name)
{
	const std::string dir = std::string(PIPELINE_MAX_TEST_SCRATCH) + "/tool_save_compare/";
	NLMISC::CFile::createDirectoryTree(dir);
	const std::string path = dir + name;
	if (NLMISC::CFile::fileExists(path)) NLMISC::CFile::deleteFile(path);
	return path;
}

TBytes *streamOf(SFileStreams &f, const std::string &name)
{
	for (size_t i = 0; i < f.Streams.size(); ++i)
		if (f.Streams[i].first == name) return &f.Streams[i].second;
	return nullptr;
}

// The streams and the class id written as they are, with the container writer (no step of a save)
void writeFile(const SFileStreams &f, const std::string &path)
{
	CStorageOleOut out;
	for (size_t i = 0; i < f.Streams.size(); ++i)
		out.addStream(f.Streams[i].first, f.Streams[i].second);
	if (f.HaveClassId) out.setClassId(f.ClassId);
	ASSERT_TRUE(out.write(path)) << path;
}

SFileStreams readOrFail(const std::string &path)
{
	SFileStreams f;
	std::string err;
	EXPECT_TRUE(TOOLSAVE::readFile(path, f, err)) << err;
	return f;
}

// A save of a file through the document class without an edit
void nullSave(const std::string &input, const std::string &output)
{
	CMaxDocument doc;
	std::string err;
	ASSERT_TRUE(doc.load(input, err)) << err;
	ASSERT_TRUE(doc.saveCopy(output, err)) << err;
}

// The bytes of a file written to path with a modification time in the root entry of the directory, its first entry (a
// file the document class writes has none)
void writeWithARootTime(const TBytes &file, const std::string &path)
{
	TBytes bytes = file;
	ASSERT_GE(bytes.size(), 512u);
	uint16 shift;
	uint32 firstDirectory;
	memcpy(&shift, &bytes[30], 2);
	memcpy(&firstDirectory, &bytes[48], 4);
	const size_t root = ((size_t)firstDirectory + 1) << shift;
	ASSERT_LT(root + 128, bytes.size());
	ASSERT_EQ(5, bytes[root + 66]) << "the first entry of the directory is the root";
	bytes[root + 108] = 1;
	NLMISC::COFile f;
	ASSERT_TRUE(f.open(path));
	f.serialBuffer(&bytes[0], (uint)bytes.size());
}

// One letter of text changed where the bytes hold it, as 8-bit characters or as UTF-16; false when they do not
bool changeLetter(TBytes &b, const std::string &text, size_t letter)
{
	TBytes narrow(text.begin(), text.end()), wide;
	for (size_t i = 0; i < text.size(); ++i)
	{
		wide.push_back((uint8)text[i]);
		wide.push_back(0);
	}
	TBytes::iterator at = std::search(b.begin(), b.end(), narrow.begin(), narrow.end());
	if (at != b.end())
	{
		at[letter] ^= 0x01;
		return true;
	}
	at = std::search(b.begin(), b.end(), wide.begin(), wide.end());
	if (at != b.end())
	{
		at[2 * letter] ^= 0x01;
		return true;
	}
	return false;
}

// The test scene with a last saver other than the tool: one letter of the user name of its saver record (the second of
// the two records that hold the tool's user entry) and of the summary's "User Name=" line changed, every length kept
SFileStreams withAnotherSaver(const SFileStreams &scene)
{
	SFileStreams f = scene;
	std::vector<TBytes> tool;
	toolSaverEntries(tool);
	TBytes *config = streamOf(f, "Config");
	TBytes *summary = streamOf(f, s_Summary);
	EXPECT_TRUE(config && summary);
	if (!config || !summary) return f;
	TBytes::iterator at = std::find_end(config->begin(), config->end(), tool[0].begin(), tool[0].end());
	EXPECT_TRUE(at != config->end()) << "the Config holds the tool's user entry";
	if (at != config->end()) at[4] ^= 0x01;
	const std::string line = std::string("User Name=") + ToolSaverUserName;
	EXPECT_TRUE(changeLetter(*summary, line, line.size() - 1)) << "the summary holds the line " << line;
	return f;
}

} /* anonymous namespace */

// The test scene saved by a tool without an edit is identical to its input with the tool's saver records, every stream
// byte for byte, in order, and the class id
TEST(ToolSaveCompare, ANullSaveOfTheTestSceneIsIdenticalToItsInputWithTheToolsSaverRecords)
{
	const std::string saved = scratch("null_save.max");
	nullSave(PIPELINE_MAX_TEST_SCENE, saved);
	const SFileStreams in = readOrFail(PIPELINE_MAX_TEST_SCENE);
	const SFileStreams written = readOrFail(saved);
	ASSERT_FALSE(in.Streams.empty());
	SFileStreams expected;
	std::string err;
	ASSERT_TRUE(TOOLSAVE::asAToolSavesIt(in, expected, err)) << err;
	EXPECT_TRUE(TOOLSAVE::compare(expected, written, true, TOOLSAVE::AgainstToolSave, err)) << err;
	NLMISC::CFile::deleteFile(saved);
}

// A null save of a file another saver saved writes the tool's saver records: it differs from the input as read in the
// Config and the document summary, and is identical to the input with the tool's saver records
TEST(ToolSaveCompare, ANullSaveOfAFileAnotherSaverSavedHasTheToolsSaverRecords)
{
	const SFileStreams scene = readOrFail(PIPELINE_MAX_TEST_SCENE);
	const std::string input = scratch("another_saver.max");
	writeFile(withAnotherSaver(scene), input);
	const std::string saved = scratch("another_saver_saved.max");
	nullSave(input, saved);
	const SFileStreams in = readOrFail(input);
	const SFileStreams written = readOrFail(saved);

	// against the input as read: the two streams of the saver records differ, and only they
	std::string err;
	EXPECT_FALSE(TOOLSAVE::compare(in, written, true, "the input", err));
	EXPECT_NE(err.find("stream Config differs from the input ("), std::string::npos) << err;
	EXPECT_NE(err.find("stream DocumentSummaryInformation differs from the input ("), std::string::npos) << err;
	EXPECT_EQ(err.find("Scene"), std::string::npos) << err;

	// against the input with the tool's saver records: identical; those are the streams of the test scene, which a tool saved
	SFileStreams expected;
	ASSERT_TRUE(TOOLSAVE::asAToolSavesIt(in, expected, err)) << err;
	EXPECT_TRUE(expected.Streams == scene.Streams);
	EXPECT_TRUE(TOOLSAVE::compare(expected, written, true, TOOLSAVE::AgainstToolSave, err)) << err;
	NLMISC::CFile::deleteFile(input);
	NLMISC::CFile::deleteFile(saved);
}

// A difference made up in any stream of the saved file (one byte, written to a file and read back) fails, and the message
// names that stream and no other; without the Scene compared, only a difference in the Scene passes
TEST(ToolSaveCompare, ADifferenceInAStreamFailsAndNamesIt)
{
	const std::string saved = scratch("saved.max");
	nullSave(PIPELINE_MAX_TEST_SCENE, saved);
	const SFileStreams written = readOrFail(saved);
	SFileStreams expected;
	std::string err;
	ASSERT_TRUE(TOOLSAVE::asAToolSavesIt(readOrFail(PIPELINE_MAX_TEST_SCENE), expected, err)) << err;
	ASSERT_TRUE(TOOLSAVE::compare(expected, written, true, TOOLSAVE::AgainstToolSave, err)) << err;
	const std::string changed = scratch("changed.max");
	uint tried = 0;
	for (size_t i = 0; i < written.Streams.size(); ++i)
	{
		const std::string &name = written.Streams[i].first;
		if (written.Streams[i].second.empty()) continue;
		SFileStreams f = written;
		TBytes &b = f.Streams[i].second;
		b[b.size() / 2] ^= 0x20;
		writeFile(f, changed);
		const SFileStreams back = readOrFail(changed);
		const std::string label = TOOLSAVE::streamLabel(name);
		const std::string wanted = NLMISC::toString("stream %s differs from the input with the tool's saver records (%u -> %u bytes)", label.c_str(),
		    (uint32)b.size(), (uint32)b.size());
		err.clear();
		EXPECT_FALSE(TOOLSAVE::compare(expected, back, true, TOOLSAVE::AgainstToolSave, err)) << label;
		EXPECT_EQ(err, wanted);
		err.clear();
		EXPECT_EQ(TOOLSAVE::compare(expected, back, false, TOOLSAVE::AgainstToolSave, err), name == "Scene") << label << ": " << err;
		++tried;
	}
	EXPECT_GE(tried, 6u) << "the test scene's streams";
	EXPECT_TRUE(TOOLSAVE::findStream(written, "Config") && TOOLSAVE::findStream(written, s_Summary) && TOOLSAVE::findStream(written, "Scene"));
	NLMISC::CFile::deleteFile(changed);
	NLMISC::CFile::deleteFile(saved);
}

// A stream left out, a stream added, the streams in another order and another class id each fail with what differs
TEST(ToolSaveCompare, AStreamLeftOutOrAddedAnotherOrderAndAnotherClassIdFail)
{
	const SFileStreams scene = readOrFail(PIPELINE_MAX_TEST_SCENE);
	ASSERT_GE(scene.Streams.size(), 2u);
	ASSERT_TRUE(scene.HaveClassId);
	std::string err;
	{
		SFileStreams f = scene;
		const std::string left = TOOLSAVE::streamLabel(f.Streams.back().first);
		f.Streams.pop_back();
		EXPECT_FALSE(TOOLSAVE::compare(scene, f, true, TOOLSAVE::AgainstToolSave, err));
		EXPECT_EQ(err, "stream " + left + " is not written");
	}
	{
		SFileStreams f = scene;
		f.Streams.push_back(std::make_pair(std::string("Extra"), TBytes(4, 1)));
		EXPECT_FALSE(TOOLSAVE::compare(scene, f, true, TOOLSAVE::AgainstToolSave, err));
		EXPECT_EQ(err, "stream Extra is written for none read");
	}
	{
		SFileStreams f = scene;
		std::swap(f.Streams[0], f.Streams[1]);
		EXPECT_FALSE(TOOLSAVE::compare(scene, f, true, TOOLSAVE::AgainstToolSave, err));
		EXPECT_EQ(err.find("the streams are written in another order (stream 0 is " + TOOLSAVE::streamLabel(scene.Streams[1].first)), 0u) << err;
	}
	{
		SFileStreams f = scene;
		f.ClassId[3] ^= 0x10;
		EXPECT_FALSE(TOOLSAVE::compare(scene, f, true, TOOLSAVE::AgainstToolSave, err));
		EXPECT_EQ(err, "the class id of the file differs from that of the input with the tool's saver records");
	}
	EXPECT_TRUE(TOOLSAVE::compare(scene, scene, true, TOOLSAVE::AgainstToolSave, err)) << err;
}

// A saved file whose directory holds a time is not what a tool's save writes: the comparison says it, naming the file read,
// and nothing else; the input of a save may hold times (the modelling program writes them), what a tool writes of it not.
// An image in memory reads as the file it is the bytes of.
TEST(ToolSaveCompare, ADirectoryWithATimeIsNotWhatAToolsSaveWrites)
{
	const std::string saved = scratch("timed_saved.max"), timed = scratch("timed.max");
	nullSave(PIPELINE_MAX_TEST_SCENE, saved);
	TBytes bytes;
	std::string err;
	ASSERT_TRUE(readFileBytes(saved, bytes, err)) << err;
	SFileStreams image;
	ASSERT_TRUE(TOOLSAVE::readImage(bytes, image, err)) << err;
	const SFileStreams written = readOrFail(saved);
	EXPECT_TRUE(image.Streams == written.Streams && image.Other == written.Other && !written.HasTimes);
	EXPECT_TRUE(image.Path.empty());
	EXPECT_EQ(written.Path, saved);
	ASSERT_NO_FATAL_FAILURE(writeWithARootTime(bytes, timed));
	const SFileStreams withTime = readOrFail(timed);
	EXPECT_TRUE(withTime.HasTimes);
	SFileStreams expected;
	ASSERT_TRUE(TOOLSAVE::asAToolSavesIt(readOrFail(PIPELINE_MAX_TEST_SCENE), expected, err)) << err;
	EXPECT_TRUE(TOOLSAVE::compare(expected, written, true, TOOLSAVE::AgainstToolSave, err)) << err;
	EXPECT_FALSE(TOOLSAVE::compare(expected, withTime, true, TOOLSAVE::AgainstToolSave, err));
	EXPECT_EQ(err, "the directory of '" + timed + "' holds times, and that of the input with the tool's saver records none");
	std::vector<std::string> diffs;
	TOOLSAVE::differences(expected, withTime, true, TOOLSAVE::AgainstToolSave, diffs);
	EXPECT_EQ(diffs.size(), 1u);
	// a save of a file whose directory holds times writes none
	ASSERT_TRUE(TOOLSAVE::asAToolSavesIt(withTime, expected, err)) << err;
	EXPECT_FALSE(expected.HasTimes);
	NLMISC::CFile::deleteFile(saved);
	NLMISC::CFile::deleteFile(timed);
}

// The times of a directory are held against those of what a file must be: a tool's save writes none, and a copy of its
// input has the input's. A save in place keeping a backup, as the material write gate's null save makes it, of a file
// whose directory holds a time: the file saved has none and is what a tool's save writes of the input; the backup is the
// input byte for byte, its time kept, and is the input as read. Each against the other fails, by its times alone.
TEST(ToolSaveCompare, ABackupKeepsTheTimeOfItsInputAndTheSaveWritesNone)
{
	const std::string saved = scratch("backup_saved.max"), input = scratch("backup_input.max");
	if (NLMISC::CFile::fileExists(input + ".bak")) NLMISC::CFile::deleteFile(input + ".bak");
	nullSave(PIPELINE_MAX_TEST_SCENE, saved);
	TBytes bytes, timed;
	std::string err;
	ASSERT_TRUE(readFileBytes(saved, bytes, err)) << err;
	ASSERT_NO_FATAL_FAILURE(writeWithARootTime(bytes, input));
	ASSERT_TRUE(readFileBytes(input, timed, err)) << err;
	const SFileStreams in = readOrFail(input);
	ASSERT_TRUE(in.HasTimes);
	{
		CMaxDocument doc;
		ASSERT_TRUE(doc.load(input, err)) << err;
		CMaxDocument::SSaveOptions opt;
		opt.KeepBackup = true;
		ASSERT_TRUE(doc.save(err, opt)) << err;
	}
	const SFileStreams now = readOrFail(input), bak = readOrFail(input + ".bak");
	EXPECT_FALSE(now.HasTimes);
	TBytes backup;
	ASSERT_TRUE(readFileBytes(input + ".bak", backup, err)) << err;
	EXPECT_TRUE(backup == timed) << "the backup is the file as it was";
	SFileStreams expected;
	ASSERT_TRUE(TOOLSAVE::asAToolSavesIt(in, expected, err)) << err;
	EXPECT_TRUE(TOOLSAVE::compare(expected, now, true, TOOLSAVE::AgainstToolSave, err)) << err;
	EXPECT_TRUE(TOOLSAVE::compare(in, bak, true, "the input", err)) << err;
	// (the test scene was saved by a tool: its streams are those a tool's save writes of it)
	EXPECT_FALSE(TOOLSAVE::compare(in, now, true, "the input", err));
	EXPECT_EQ(err, "the directory of '" + input + "' holds no times, and that of the input does");
	EXPECT_FALSE(TOOLSAVE::compare(expected, bak, true, TOOLSAVE::AgainstToolSave, err));
	EXPECT_EQ(err, "the directory of '" + input + ".bak' holds times, and that of the input with the tool's saver records none");
	NLMISC::CFile::deleteFile(saved);
	NLMISC::CFile::deleteFile(input);
	NLMISC::CFile::deleteFile(input + ".bak");
}
