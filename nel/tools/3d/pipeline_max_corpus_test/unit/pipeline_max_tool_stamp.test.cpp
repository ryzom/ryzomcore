/**
 * \file pipeline_max_tool_stamp.test.cpp
 * \brief What a tool writes into a .max file as the one who saved it last (tool_stamp.h)
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * Records and summaries made up here (invented names, entries of arbitrary bytes) and the test scene of the
 * library's test folder: the saver record names the tool and no licence, a creator record that names no
 * licence and every other byte stay, a creator record that names a licence is written as the generic record,
 * the summary lines name the tool, a second stamp gives the same bytes, a record of another layout or version
 * is kept, the state --check reports, a save of a document writes no times, and reading a file and writing
 * its streams back does not stamp it.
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

#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "../../pipeline_max/max_document.h"
#include "../../pipeline_max/storage_ole.h"
#include "../../pipeline_max/tool_stamp.h"

using namespace PIPELINE::MAX;

namespace {

typedef std::vector<uint8> TBytes;
typedef std::vector<std::pair<std::string, TBytes> > TStreams;

void put16(TBytes &b, uint16 v)
{
	b.push_back((uint8)v);
	b.push_back((uint8)(v >> 8));
}

void put32(TBytes &b, uint32 v)
{
	for (int i = 0; i < 4; ++i)
		b.push_back((uint8)(v >> (8 * i)));
}

void put64(TBytes &b, uint64 v)
{
	for (int i = 0; i < 8; ++i)
		b.push_back((uint8)(v >> (8 * i)));
}

uint32 get32(const TBytes &b, size_t at)
{
	return (uint32)b[at] | ((uint32)b[at + 1] << 8) | ((uint32)b[at + 2] << 16) | ((uint32)b[at + 3] << 24);
}

// A chunk: its id, a short or long header, a leaf of the bytes given or a container of the chunks given
TBytes chunk(uint16 id, const TBytes &content, bool container, bool longHeader = false)
{
	TBytes b;
	put16(b, id);
	if (longHeader)
	{
		put32(b, 0);
		put64(b, (uint64)(content.size() + 14) | (container ? ((uint64)1 << 63) : 0));
	}
	else
	{
		put32(b, (uint32)(content.size() + 6) | (container ? 0x80000000u : 0));
	}
	b.insert(b.end(), content.begin(), content.end());
	return b;
}

TBytes cat(const std::vector<TBytes> &parts)
{
	TBytes b;
	for (size_t i = 0; i < parts.size(); ++i)
		b.insert(b.end(), parts[i].begin(), parts[i].end());
	return b;
}

TBytes bytes(const std::string &s)
{
	return TBytes(s.begin(), s.end());
}

// An entry of a record: made-up bytes, not the form the program gives a name
TBytes madeUpEntry(const std::string &s)
{
	TBytes b;
	put32(b, (uint32)s.size());
	TBytes t = bytes(s);
	b.insert(b.end(), t.begin(), t.end());
	return b;
}

struct SConfig
{
	TBytes Stream;
	std::vector<TBytes> Creator; // entries 0x0100 to 0x0130
	std::vector<TBytes> Saver;   // entries 0x0140 to 0x0170
};

// A Config stream with a chunk before and after the stamp, the stamp holding made-up records; the creator's licence
// entries made up too (creatorLicence), or those of the generic record (no licence)
SConfig madeUpConfig(bool longHeaders, bool creatorLicence = false)
{
	SConfig c;
	const char *creator[] = { "Someone", "SOMEBOX", "a licence", "another entry" };
	const char *saver[] = { "Somebody Else", "OTHERBOX", "some licence", "an entry more" };
	std::vector<TBytes> tool;
	toolSaverEntries(tool);
	std::vector<TBytes> leaves;
	for (int i = 0; i < 4; ++i)
	{
		c.Creator.push_back(i < 2 || creatorLicence ? madeUpEntry(creator[i]) : tool[i]);
		leaves.push_back(chunk((uint16)(0x0100 + 0x10 * i), c.Creator.back(), false));
	}
	for (int i = 0; i < 4; ++i)
	{
		c.Saver.push_back(madeUpEntry(saver[i]));
		leaves.push_back(chunk((uint16)(0x0140 + 0x10 * i), c.Saver.back(), false));
	}
	TBytes u32;
	put32(u32, 7);
	const TBytes record = chunk(0x0110,
	    cat({ chunk(0x0100, u32, false), chunk(0x0200, u32, false), chunk(0x0400, u32, false), chunk(0x0300, cat(leaves), true, longHeaders) }),
	    true, longHeaders);
	const TBytes stamp = chunk(0x2130, cat({ chunk(0x0100, TBytes(), false), chunk(0x0120, TBytes(), false), record }), true, longHeaders);
	c.Stream = cat({ chunk(0x2020, bytes("before the stamp"), false), stamp, chunk(0x2180, chunk(0x0040, bytes("after the stamp"), false), true) });
	return c;
}

struct SChunkAt
{
	uint16 Id;
	bool Container;
	size_t Pos, Header, Size;
};

bool chunksIn(const TBytes &d, size_t begin, size_t end, std::vector<SChunkAt> &out)
{
	out.clear();
	size_t pos = begin;
	while (pos + 6 <= end)
	{
		SChunkAt c;
		c.Id = (uint16)(d[pos] | (d[pos + 1] << 8));
		c.Pos = pos;
		uint32 s = get32(d, pos + 2);
		uint64 size = s & 0x7FFFFFFFu;
		c.Container = (s >> 31) != 0;
		c.Header = 6;
		if (s == 0)
		{
			const uint64 s64 = (uint64)get32(d, pos + 6) | ((uint64)get32(d, pos + 10) << 32);
			c.Header = 14;
			c.Container = (s64 >> 63) != 0;
			size = s64 & ~((uint64)1 << 63);
		}
		if (size < c.Header || pos + size > end) return false;
		c.Size = (size_t)size;
		out.push_back(c);
		pos += c.Size;
	}
	return pos == end;
}

TBytes contentOf(const TBytes &d, const SChunkAt &c)
{
	return TBytes(d.begin() + c.Pos + c.Header, d.begin() + c.Pos + c.Size);
}

TBytes wholeOf(const TBytes &d, const SChunkAt &c)
{
	return TBytes(d.begin() + c.Pos, d.begin() + c.Pos + c.Size);
}

// The eight entries of the record of a Config stream (empty when it has not that layout)
std::vector<TBytes> recordOf(const TBytes &config)
{
	std::vector<TBytes> r;
	std::vector<SChunkAt> top, s, rec, who;
	if (!chunksIn(config, 0, config.size(), top)) return r;
	for (size_t i = 0; i < top.size(); ++i)
	{
		if (top[i].Id != 0x2130) continue;
		if (!chunksIn(config, top[i].Pos + top[i].Header, top[i].Pos + top[i].Size, s) || s.size() != 3) return r;
		if (!chunksIn(config, s[2].Pos + s[2].Header, s[2].Pos + s[2].Size, rec) || rec.size() != 4) return r;
		if (!chunksIn(config, rec[3].Pos + rec[3].Header, rec[3].Pos + rec[3].Size, who)) return r;
		for (size_t k = 0; k < who.size(); ++k)
			r.push_back(contentOf(config, who[k]));
	}
	return r;
}

// --- property sets ----------------------------------------------------------------------------

const uint8 s_FmtDoc[16] = { 0x02, 0xd5, 0xcd, 0xd5, 0x9c, 0x2e, 0x1b, 0x10, 0x93, 0x97, 0x08, 0x00, 0x2b, 0x2c, 0xf9, 0xae };
const uint8 s_FmtUser[16] = { 0x05, 0xd5, 0xcd, 0xd5, 0x9c, 0x2e, 0x1b, 0x10, 0x93, 0x97, 0x08, 0x00, 0x2b, 0x2c, 0xf9, 0xae };

void putString(TBytes &b, const std::string &s, bool wide)
{
	const size_t at = b.size();
	put32(b, (uint32)((s.size() + 1) * (wide ? 2 : 1)));
	for (size_t i = 0; i < s.size(); ++i)
	{
		b.push_back((uint8)s[i]);
		if (wide) b.push_back(0);
	}
	b.push_back(0);
	if (wide) b.push_back(0);
	while ((b.size() - at - 4) % 4)
		b.push_back(0);
}

// A section: the code page, a locale, the heading pairs (a made-up value), the contents list
TBytes docSection(const std::vector<std::string> &lines, uint16 codePage)
{
	std::vector<std::pair<uint32, TBytes> > props;
	TBytes cp;
	put16(cp, 2);
	put16(cp, 0);
	put16(cp, codePage);
	put16(cp, 0);
	props.push_back(std::make_pair(1u, cp));
	TBytes locale;
	put32(locale, 19);
	put32(locale, 1033);
	props.push_back(std::make_pair(0x80000000u, locale));
	TBytes heads;
	put32(heads, 0x100C);
	put32(heads, 0);
	props.push_back(std::make_pair(12u, heads));
	TBytes contents;
	put16(contents, 0x101E);
	put16(contents, 0);
	put32(contents, (uint32)lines.size());
	for (size_t i = 0; i < lines.size(); ++i)
		putString(contents, lines[i], codePage == 1200);
	props.push_back(std::make_pair(13u, contents));
	TBytes table, values;
	uint32 at = 8 + 8 * (uint32)props.size();
	for (size_t i = 0; i < props.size(); ++i)
	{
		put32(table, props[i].first);
		put32(table, at + (uint32)values.size());
		values.insert(values.end(), props[i].second.begin(), props[i].second.end());
	}
	TBytes s;
	put32(s, (uint32)(8 + table.size() + values.size()));
	put32(s, (uint32)props.size());
	s.insert(s.end(), table.begin(), table.end());
	s.insert(s.end(), values.begin(), values.end());
	return s;
}

TBytes userSection()
{
	TBytes s;
	put32(s, 24);
	put32(s, 1);
	put32(s, 1);
	put32(s, 16);
	put16(s, 2);
	put16(s, 0);
	put16(s, 1200);
	put16(s, 0);
	return s;
}

TBytes propertySet(const TBytes &doc, const TBytes &user)
{
	TBytes b;
	put16(b, 0xFFFE);
	put16(b, 0);
	put32(b, 0x00020105);
	b.insert(b.end(), 16, 0);
	put32(b, 2);
	b.insert(b.end(), s_FmtDoc, s_FmtDoc + 16);
	put32(b, 68);
	b.insert(b.end(), s_FmtUser, s_FmtUser + 16);
	put32(b, (uint32)(68 + doc.size()));
	b.insert(b.end(), doc.begin(), doc.end());
	b.insert(b.end(), user.begin(), user.end());
	return b;
}

std::vector<std::string> madeUpLines()
{
	std::vector<std::string> l;
	l.push_back("3ds max Version: 9.0");
	l.push_back("Objects: 3");
	l.push_back("a_map.png");
	l.push_back("User Name=Somebody Else");
	l.push_back("Computer Name=OTHERBOX");
	l.push_back("Render Width=640");
	return l;
}

TStreams readAll(const std::string &path)
{
	TStreams s;
	CStorageOleIn in;
	EXPECT_TRUE(in.open(path)) << path;
	for (size_t i = 0; i < in.streamNames().size(); ++i)
	{
		s.push_back(std::make_pair(in.streamNames()[i], TBytes()));
		EXPECT_TRUE(in.readStream(in.streamNames()[i], s.back().second));
	}
	return s;
}

const TBytes *streamNamed(const TStreams &s, const std::string &name)
{
	for (size_t i = 0; i < s.size(); ++i)
		if (s[i].first == name) return &s[i].second;
	return NULL;
}

std::string scratch(const std::string &name)
{
	const std::string dir = std::string(PIPELINE_MAX_TEST_SCRATCH) + "/tool_stamp/";
	NLMISC::CFile::createDirectoryTree(dir);
	const std::string path = dir + name;
	if (NLMISC::CFile::fileExists(path)) NLMISC::CFile::deleteFile(path);
	return path;
}

} /* anonymous namespace */

TEST(ToolStamp, TheSaverRecordNamesTheToolAndACreatorWithoutALicenceStays)
{
	for (int longHeaders = 0; longHeaders < 2; ++longHeaders)
	{
		const SConfig c = madeUpConfig(longHeaders != 0);
		TBytes config = c.Stream;
		TSaverRecord record = SaverRecordNone;
		bool creator = true;
		std::string note, err;
		ASSERT_TRUE(stampConfigSaver(config, record, creator, note, err)) << err;
		EXPECT_EQ(record, SaverRecordWritten);
		EXPECT_FALSE(creator);
		EXPECT_TRUE(note.empty()) << note;
		const std::vector<TBytes> entries = recordOf(config);
		ASSERT_EQ(entries.size(), 8u);
		std::vector<TBytes> tool;
		toolSaverEntries(tool);
		ASSERT_EQ(tool.size(), 4u);
		for (int i = 0; i < 4; ++i)
		{
			EXPECT_TRUE(entries[i] == c.Creator[i]) << "creator entry " << i;
			EXPECT_TRUE(entries[4 + i] == tool[i]) << "saver entry " << i;
			EXPECT_FALSE(entries[4 + i] == c.Saver[i]) << "saver entry " << i;
		}
		// every other chunk as it was, the containers with the header form they had
		std::vector<SChunkAt> was, now;
		ASSERT_TRUE(chunksIn(c.Stream, 0, c.Stream.size(), was));
		ASSERT_TRUE(chunksIn(config, 0, config.size(), now));
		ASSERT_EQ(was.size(), 3u);
		ASSERT_EQ(now.size(), 3u);
		EXPECT_TRUE(wholeOf(config, now[0]) == wholeOf(c.Stream, was[0]));
		EXPECT_TRUE(wholeOf(config, now[2]) == wholeOf(c.Stream, was[2]));
		EXPECT_EQ(now[1].Header, was[1].Header);
		std::vector<SChunkAt> s, rec;
		ASSERT_TRUE(chunksIn(config, now[1].Pos + now[1].Header, now[1].Pos + now[1].Size, s));
		ASSERT_EQ(s.size(), 3u);
		ASSERT_TRUE(chunksIn(config, s[2].Pos + s[2].Header, s[2].Pos + s[2].Size, rec));
		ASSERT_EQ(rec.size(), 4u);
		EXPECT_EQ(s[2].Header, longHeaders ? 14u : 6u);
		EXPECT_EQ(rec[3].Header, longHeaders ? 14u : 6u);

		// a second stamp: the same bytes
		TBytes again = config;
		ASSERT_TRUE(stampConfigSaver(again, record, creator, note, err)) << err;
		EXPECT_EQ(record, SaverRecordWritten);
		EXPECT_FALSE(creator);
		EXPECT_TRUE(again == config);
	}
}

// A creator record that names a licence is written as the generic record, as the saver record is; every other chunk
// stays; a second stamp gives the same bytes and writes no creator
TEST(ToolStamp, ACreatorThatNamesALicenceIsWrittenAsTheGenericRecord)
{
	std::vector<TBytes> tool;
	toolSaverEntries(tool);
	for (int longHeaders = 0; longHeaders < 2; ++longHeaders)
	{
		const SConfig c = madeUpConfig(longHeaders != 0, true);
		TBytes config = c.Stream;
		TSaverRecord record = SaverRecordNone;
		bool creator = false;
		std::string note, err;
		ASSERT_TRUE(stampConfigSaver(config, record, creator, note, err)) << err;
		EXPECT_EQ(record, SaverRecordWritten);
		EXPECT_TRUE(creator);
		const std::vector<TBytes> entries = recordOf(config);
		ASSERT_EQ(entries.size(), 8u);
		for (int i = 0; i < 8; ++i)
			EXPECT_TRUE(entries[i] == tool[i % 4]) << "entry " << i;
		std::vector<SChunkAt> was, now;
		ASSERT_TRUE(chunksIn(c.Stream, 0, c.Stream.size(), was));
		ASSERT_TRUE(chunksIn(config, 0, config.size(), now));
		ASSERT_EQ(now.size(), 3u);
		EXPECT_TRUE(wholeOf(config, now[0]) == wholeOf(c.Stream, was[0]));
		EXPECT_TRUE(wholeOf(config, now[2]) == wholeOf(c.Stream, was[2]));
		TBytes again = config;
		ASSERT_TRUE(stampConfigSaver(again, record, creator, note, err)) << err;
		EXPECT_FALSE(creator);
		EXPECT_TRUE(again == config);
	}
	// the step of a save reports it
	TBytes scene;
	put16(scene, 0x200E);
	put32(scene, 6 | 0x80000000u);
	TStreams streams;
	streams.push_back(std::make_pair(std::string("Scene"), scene));
	streams.push_back(std::make_pair(std::string("Config"), madeUpConfig(false, true).Stream));
	SToolStampReport report;
	std::string err;
	ASSERT_TRUE(stampToolSave(streams, report, err)) << err;
	EXPECT_EQ(report.SaverRecord, SaverRecordWritten);
	EXPECT_TRUE(report.CreatorWritten);
}

// The state --check reports: a creator that names a licence; another saver (or times in the directory) with a
// creator that names none; a file as a tool writes it
TEST(ToolStamp, TheStateOfAFile)
{
	TBytes scene;
	put16(scene, 0x200E);
	put32(scene, 6 | 0x80000000u);
	for (int licence = 0; licence < 2; ++licence)
	{
		TStreams streams;
		streams.push_back(std::make_pair(std::string("Scene"), scene));
		streams.push_back(std::make_pair(std::string("Config"), madeUpConfig(false, licence != 0).Stream));
		TStreams stamped = streams;
		SToolStampReport report;
		std::string err;
		ASSERT_TRUE(stampToolSave(stamped, report, err)) << err;
		EXPECT_EQ(toolStampState(streams, stamped, report, false), licence ? ToolStampNamesALicence : ToolStampNamesAnotherSaver);
		// the file as a tool writes it
		TStreams again = stamped;
		ASSERT_TRUE(stampToolSave(again, report, err)) << err;
		EXPECT_EQ(toolStampState(stamped, again, report, false), ToolStampClean);
		EXPECT_EQ(toolStampState(stamped, again, report, true), ToolStampNamesAnotherSaver);
	}
}

TEST(ToolStamp, AConfigWithoutARecordOrWithAnotherLayoutIsLeftAsItIs)
{
	std::string note, err;
	TSaverRecord record = SaverRecordWritten;
	bool creator = false;
	// no stamp chunk
	TBytes none = cat({ chunk(0x2020, bytes("no stamp"), false), chunk(0x2180, chunk(0x0040, bytes("x"), false), true) });
	TBytes config = none;
	ASSERT_TRUE(stampConfigSaver(config, record, creator, note, err)) << err;
	EXPECT_EQ(record, SaverRecordNone);
	EXPECT_TRUE(config == none);
	// one record only (the layout of an older version of the program)
	std::vector<TBytes> leaves;
	for (int i = 0; i < 4; ++i)
		leaves.push_back(chunk((uint16)(0x0100 + 0x10 * i), madeUpEntry("entry"), false));
	TBytes u32;
	put32(u32, 1);
	const TBytes older = cat({ chunk(0x2130,
	    cat({ chunk(0x0100, TBytes(), false), chunk(0x0120, TBytes(), false),
	        chunk(0x0110, cat({ chunk(0x0100, u32, false), chunk(0x0200, u32, false), chunk(0x0400, u32, false), chunk(0x0300, cat(leaves), true) }), true) }),
	    true) });
	config = older;
	ASSERT_TRUE(stampConfigSaver(config, record, creator, note, err)) << err;
	EXPECT_EQ(record, SaverRecordOther);
	EXPECT_FALSE(creator);
	EXPECT_NE(note.find("0x2130/0x0110/0x0300"), std::string::npos) << note;
	EXPECT_TRUE(config == older);
	// not a list of chunks: refused with the reason, unchanged
	TBytes broken = older;
	broken.resize(broken.size() - 3);
	config = broken;
	EXPECT_FALSE(stampConfigSaver(config, record, creator, note, err));
	EXPECT_NE(err.find("not a list of chunks"), std::string::npos) << err;
	EXPECT_TRUE(config == broken);
	// the stamp chunk twice
	const TBytes twice = cat({ madeUpConfig(false).Stream, madeUpConfig(false).Stream });
	config = twice;
	EXPECT_FALSE(stampConfigSaver(config, record, creator, note, err));
	EXPECT_NE(err.find("twice"), std::string::npos) << err;
	EXPECT_TRUE(config == twice);
}

TEST(ToolStamp, TheSummaryLinesNameTheTool)
{
	for (int wide = 0; wide < 2; ++wide)
	{
		const uint16 codePage = wide ? 1200 : 1252;
		const TBytes user = userSection();
		const TBytes stream = propertySet(docSection(madeUpLines(), codePage), user);
		TBytes summary = stream;
		uint lines = 0;
		std::string err;
		ASSERT_TRUE(stampSummaryNames(summary, lines, err)) << err;
		EXPECT_EQ(lines, 2u);
		std::vector<std::string> expected = madeUpLines();
		expected[3] = std::string("User Name=") + ToolSaverUserName;
		expected[4] = std::string("Computer Name=") + ToolSaverComputerName;
		const TBytes wanted = propertySet(docSection(expected, codePage), user);
		EXPECT_TRUE(summary == wanted) << "code page " << codePage;
		// the section after the document summary moved with it, byte for byte
		const uint32 userAt = get32(summary, 64);
		ASSERT_LE(userAt + user.size(), summary.size());
		EXPECT_TRUE(TBytes(summary.begin() + userAt, summary.begin() + userAt + user.size()) == user);
		// a second stamp: the same bytes
		TBytes again = summary;
		ASSERT_TRUE(stampSummaryNames(again, lines, err)) << err;
		EXPECT_TRUE(again == summary);
	}
}

TEST(ToolStamp, ASummaryWithoutTheLinesIsLeftAsItIsAndABrokenOneIsRefused)
{
	std::vector<std::string> l;
	l.push_back("3ds max Version: 9.0");
	l.push_back("Objects: 3");
	const TBytes stream = propertySet(docSection(l, 1200), userSection());
	TBytes summary = stream;
	uint lines = 7;
	std::string err;
	ASSERT_TRUE(stampSummaryNames(summary, lines, err)) << err;
	EXPECT_EQ(lines, 0u);
	EXPECT_TRUE(summary == stream);
	// a contents list that runs past its section
	TBytes broken = propertySet(docSection(madeUpLines(), 1200), userSection());
	const uint32 docSize = get32(broken, 68);
	broken[68] = (uint8)(docSize - 16);
	broken[69] = (uint8)((docSize - 16) >> 8);
	summary = broken;
	EXPECT_FALSE(stampSummaryNames(summary, lines, err));
	EXPECT_NE(err.find("past its section"), std::string::npos) << err;
	EXPECT_TRUE(summary == broken);
	// not a property set
	TBytes junk(40, 0x11);
	summary = junk;
	EXPECT_FALSE(stampSummaryNames(summary, lines, err));
	EXPECT_TRUE(summary == junk);
}

TEST(ToolStamp, AFileOfAnotherSceneVersionKeepsItsRecord)
{
	const SConfig c = madeUpConfig(false);
	TBytes scene;
	put16(scene, 0x2004);
	put32(scene, 6 | 0x80000000u);
	TStreams streams;
	streams.push_back(std::make_pair(std::string("Scene"), scene));
	streams.push_back(std::make_pair(std::string("Config"), c.Stream));
	SToolStampReport report;
	std::string err;
	ASSERT_TRUE(stampToolSave(streams, report, err)) << err;
	EXPECT_EQ(report.SaverRecord, SaverRecordOther);
	EXPECT_NE(report.Note.find("0x2004"), std::string::npos) << report.Note;
	EXPECT_TRUE(streams[1].second == c.Stream);
	// version 9: written
	streams[0].second[0] = 0x0E;
	streams[0].second[1] = 0x20;
	ASSERT_TRUE(stampToolSave(streams, report, err)) << err;
	EXPECT_EQ(report.SaverRecord, SaverRecordWritten);
	EXPECT_FALSE(streams[1].second == c.Stream);
}

// The test scene is a file a tool saved: no times in its directory, the generic saver and creator records and summary
// lines, so stamping it changes nothing and --check finds it clean; a document's save writes those streams, without
// times, and a second save gives the same bytes
TEST(ToolStamp, TheTestSceneSavedByATool)
{
	const TStreams original = readAll(PIPELINE_MAX_TEST_SCENE);
	{
		CStorageOleIn in;
		ASSERT_TRUE(in.open(PIPELINE_MAX_TEST_SCENE));
		ASSERT_FALSE(in.hasEntryTimes()) << "the test scene's directory holds no times";
	}
	TStreams stamped = original;
	SToolStampReport report;
	std::string err;
	ASSERT_TRUE(stampToolSave(stamped, report, err)) << err;
	EXPECT_EQ(report.SaverRecord, SaverRecordWritten);
	EXPECT_FALSE(report.CreatorWritten);
	EXPECT_EQ(report.SummaryLines, 2u);
	EXPECT_TRUE(stamped == original) << "the test scene holds the records and lines a tool writes";
	EXPECT_EQ(toolStampState(original, stamped, report, false), ToolStampClean);
	const std::vector<TBytes> now = recordOf(*streamNamed(stamped, "Config"));
	ASSERT_EQ(now.size(), 8u);
	std::vector<TBytes> tool;
	toolSaverEntries(tool);
	for (int i = 0; i < 8; ++i)
		EXPECT_TRUE(now[i] == tool[i % 4]) << (i < 4 ? "creator" : "saver") << " entry " << (i % 4);
	TStreams twice = stamped;
	ASSERT_TRUE(stampToolSave(twice, report, err)) << err;
	EXPECT_TRUE(twice == stamped);

	// a document saved by a tool: those streams, no times
	const std::string a = scratch("saved_a.max");
	const std::string b = scratch("saved_b.max");
	{
		CMaxDocument doc;
		ASSERT_TRUE(doc.load(PIPELINE_MAX_TEST_SCENE, err)) << err;
		ASSERT_TRUE(doc.saveCopy(a, err)) << err;
		EXPECT_TRUE(doc.lastSaveReport().SaverWritten);
		EXPECT_EQ(doc.lastSaveReport().SummaryLines, 2u);
		EXPECT_FALSE(doc.lastSaveReport().Assembled) << "a file a tool saved, saved again without a change, is written as loaded";
	}
	EXPECT_TRUE(readAll(a) == stamped);
	{
		CStorageOleIn in;
		ASSERT_TRUE(in.open(a));
		EXPECT_FALSE(in.hasEntryTimes());
	}
	// the saved file saved again by a tool: the same bytes
	{
		CMaxDocument doc;
		ASSERT_TRUE(doc.load(a, err)) << err;
		ASSERT_TRUE(doc.saveCopy(b, err)) << err;
	}
	TBytes bytesA, bytesB;
	ASSERT_TRUE(readFileBytes(a, bytesA, err)) << err;
	ASSERT_TRUE(readFileBytes(b, bytesB, err)) << err;
	EXPECT_TRUE(bytesA == bytesB);
	NLMISC::CFile::deleteFile(a);
	NLMISC::CFile::deleteFile(b);
}

// Reading a file and writing its streams back is not a tool's save: the streams stay as they are
TEST(ToolStamp, APlainReadThenWriteKeepsTheStreams)
{
	const TStreams original = readAll(PIPELINE_MAX_TEST_SCENE);
	CStorageOleIn in;
	ASSERT_TRUE(in.open(PIPELINE_MAX_TEST_SCENE));
	uint8 classId[16];
	const bool haveClassId = in.getClassId(classId);
	CStorageOleOut out;
	for (size_t i = 0; i < original.size(); ++i)
		out.addStream(original[i].first, original[i].second);
	if (haveClassId) out.setClassId(classId);
	const std::string path = scratch("plain.max");
	ASSERT_TRUE(out.write(path));
	EXPECT_TRUE(readAll(path) == original);
	NLMISC::CFile::deleteFile(path);
}
