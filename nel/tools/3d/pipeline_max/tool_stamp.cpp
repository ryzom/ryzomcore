/**
 * \file tool_stamp.cpp
 * \brief What a tool writes into a .max file as the one who saved it last
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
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

#include <nel/misc/types_nl.h>
#include "tool_stamp.h"

// STL includes
#include <algorithm>
#include <cstring>

// NeL includes
#include <nel/misc/common.h>

namespace PIPELINE {
namespace MAX {

const char *const ToolSaverUserName = "Ryzom Core";
const char *const ToolSaverComputerName = "RYZOMCORE";

namespace {

// The four entries of the last saver record as the modelling program stores them for the user
// "Ryzom Core", the computer "RYZOMCORE" and no licence (the two licence entries are those of every
// file of the graphics repository that names no licence)
const uint8 s_SaverUser[] = { 0x0b, 0x00, 0x00, 0x00, 0xcf, 0xe4, 0xe7, 0xf2, 0xf0, 0xbd, 0xde, 0xf2, 0xef, 0xf8, 0x9d };
const uint8 s_SaverComputer[] = { 0x0a, 0x00, 0x00, 0x00, 0xcf, 0xc4, 0xc7, 0xd2, 0xd0, 0xde, 0xd2, 0xcf, 0xd8, 0x9d };
const uint8 s_SaverLicence[] = { 0x0d, 0x00, 0x00, 0x00, 0xad, 0xad, 0xad, 0xb0, 0xad, 0xad, 0xad, 0xad, 0xad, 0xad, 0xad, 0xad, 0x9d };
const uint8 s_SaverLicenceCode[] = { 0x92, 0xb1, 0x2c, 0x0f, 0x3a, 0xc4, 0x7b, 0x05, 0xed, 0xa4, 0x4b, 0xdd };

const uint16 s_VersionWithSaverRecord = 0x200E;

inline uint16 rd16(const uint8 *p) { return (uint16)(p[0] | (p[1] << 8)); }
inline uint32 rd32(const uint8 *p) { return (uint32)p[0] | ((uint32)p[1] << 8) | ((uint32)p[2] << 16) | ((uint32)p[3] << 24); }
inline uint64 rd64(const uint8 *p) { return (uint64)rd32(p) | ((uint64)rd32(p + 4) << 32); }
inline void wr16(uint8 *p, uint16 v) { p[0] = (uint8)v; p[1] = (uint8)(v >> 8); }
inline void wr32(uint8 *p, uint32 v) { p[0] = (uint8)v; p[1] = (uint8)(v >> 8); p[2] = (uint8)(v >> 16); p[3] = (uint8)(v >> 24); }
inline void wr64(uint8 *p, uint64 v) { wr32(p, (uint32)v); wr32(p + 4, (uint32)(v >> 32)); }

// A chunk of a chunk stream: id, whether it is a container, where it starts, its header and
// whole size
struct SChunk
{
	uint16 Id;
	bool Container;
	size_t Pos;
	size_t Header;
	size_t Size;
};

// The chunks between begin and end; false when they do not fill the range exactly
bool listChunks(const std::vector<uint8> &d, size_t begin, size_t end, std::vector<SChunk> &out)
{
	out.clear();
	size_t pos = begin;
	while (pos < end)
	{
		if (end - pos < 6) return false;
		SChunk c;
		c.Id = rd16(&d[pos]);
		c.Pos = pos;
		uint32 size32 = rd32(&d[pos + 2]);
		uint64 size;
		if (size32 == 0)
		{
			if (end - pos < 14) return false;
			const uint64 size64 = rd64(&d[pos + 6]);
			c.Header = 14;
			c.Container = (size64 >> 63) != 0;
			size = size64 & ~((uint64)1 << 63);
		}
		else
		{
			c.Header = 6;
			c.Container = (size32 >> 31) != 0;
			size = size32 & 0x7FFFFFFFu;
		}
		if (size < c.Header || size > end - pos) return false;
		c.Size = (size_t)size;
		out.push_back(c);
		pos += c.Size;
	}
	return pos == end;
}

// A chunk header of the given form (6 or 14 bytes) for a chunk of the given whole size
void chunkHeader(std::vector<uint8> &out, uint16 id, bool container, size_t header, size_t size)
{
	const size_t at = out.size();
	out.resize(at + header);
	wr16(&out[at], id);
	if (header == 6)
	{
		wr32(&out[at + 2], (uint32)size | (container ? 0x80000000u : 0));
	}
	else
	{
		wr32(&out[at + 2], 0);
		wr64(&out[at + 6], (uint64)size | (container ? ((uint64)1 << 63) : 0));
	}
}

std::string hex16(uint16 v)
{
	return NLMISC::toString("0x%04x", (uint32)v);
}

// Whether a list of chunks has the ids and kinds given (a leaf: 'l', a container: 'c')
bool sameLayout(const std::vector<SChunk> &chunks, const uint16 *ids, const char *kinds, size_t n)
{
	if (chunks.size() != n) return false;
	for (size_t i = 0; i < n; ++i)
		if (chunks[i].Id != ids[i] || chunks[i].Container != (kinds[i] == 'c')) return false;
	return true;
}

std::string describeLayout(const std::vector<SChunk> &chunks)
{
	std::string s;
	for (size_t i = 0; i < chunks.size(); ++i)
	{
		if (i) s += " ";
		s += hex16(chunks[i].Id) + (chunks[i].Container ? "(container)" : "");
	}
	return s.empty() ? std::string("nothing") : s;
}

// --- property sets --------------------------------------------------------------------------

// The format id of the section of the document summary, as stored
const uint8 s_FmtIdDocSummary[16] = { 0x02, 0xd5, 0xcd, 0xd5, 0x9c, 0x2e, 0x1b, 0x10, 0x93, 0x97, 0x08, 0x00, 0x2b, 0x2c, 0xf9, 0xae };
const uint32 s_PidCodePage = 1;
const uint32 s_PidContents = 13;
const uint16 s_VtI2 = 2;
const uint16 s_VtVectorLpstr = 0x101E;
const uint16 s_CodePageUtf16 = 1200;

void appendUtf16(std::vector<uint8> &out, const std::string &ascii)
{
	for (size_t i = 0; i < ascii.size(); ++i)
	{
		out.push_back((uint8)ascii[i]);
		out.push_back(0);
	}
}

bool startsWithUtf16(const uint8 *p, size_t n, const std::string &ascii)
{
	if (n < ascii.size() * 2) return false;
	for (size_t i = 0; i < ascii.size(); ++i)
		if (p[i * 2] != (uint8)ascii[i] || p[i * 2 + 1] != 0) return false;
	return true;
}

bool startsWithBytes(const uint8 *p, size_t n, const std::string &ascii)
{
	return n >= ascii.size() && memcmp(p, ascii.data(), ascii.size()) == 0;
}

// One string of the vector as stored: its size in bytes (the characters and the terminator: two
// bytes each when wide, one else), the characters, zeros up to a multiple of four
void appendLpstr(std::vector<uint8> &out, const std::string &ascii, bool wide)
{
	const size_t bytes = (ascii.size() + 1) * (wide ? 2 : 1);
	const size_t at = out.size();
	out.resize(at + 4);
	wr32(&out[at], (uint32)bytes);
	if (wide)
	{
		appendUtf16(out, ascii);
		out.push_back(0);
		out.push_back(0);
	}
	else
	{
		out.insert(out.end(), ascii.begin(), ascii.end());
		out.push_back(0);
	}
	while ((out.size() - at - 4) % 4) out.push_back(0);
}

struct SSection
{
	size_t Offset; // in the stream
	uint32 Size;
	std::vector<std::pair<uint32, uint32> > Props; // id, offset in the section
};

bool readSection(const std::vector<uint8> &d, size_t offset, SSection &s, std::string &err)
{
	if (offset + 8 > d.size())
	{
		err = "a section starts past the end of the stream";
		return false;
	}
	s.Offset = offset;
	s.Size = rd32(&d[offset]);
	const uint32 n = rd32(&d[offset + 4]);
	if (s.Size < 8 || s.Size > d.size() - offset || n > (s.Size - 8) / 8)
	{
		err = "a section's size or property count does not fit the stream";
		return false;
	}
	s.Props.clear();
	for (uint32 i = 0; i < n; ++i)
	{
		const uint32 id = rd32(&d[offset + 8 + i * 8]);
		const uint32 at = rd32(&d[offset + 12 + i * 8]);
		if (at < 8 + n * 8 || at + 4 > s.Size)
		{
			err = "a property of a section lies outside it";
			return false;
		}
		s.Props.push_back(std::make_pair(id, at));
	}
	return true;
}

} /* anonymous namespace */

void toolSaverEntries(std::vector<std::vector<uint8> > &entries)
{
	entries.clear();
	entries.push_back(std::vector<uint8>(s_SaverUser, s_SaverUser + sizeof(s_SaverUser)));
	entries.push_back(std::vector<uint8>(s_SaverComputer, s_SaverComputer + sizeof(s_SaverComputer)));
	entries.push_back(std::vector<uint8>(s_SaverLicence, s_SaverLicence + sizeof(s_SaverLicence)));
	entries.push_back(std::vector<uint8>(s_SaverLicenceCode, s_SaverLicenceCode + sizeof(s_SaverLicenceCode)));
}

bool stampConfigSaver(std::vector<uint8> &config, TSaverRecord &record, bool &creatorWritten, std::string &note, std::string &err)
{
	record = SaverRecordNone;
	creatorWritten = false;
	note.clear();
	std::vector<SChunk> top;
	if (!listChunks(config, 0, config.size(), top))
	{
		err = "the Config stream is not a list of chunks";
		return false;
	}
	size_t found = top.size();
	for (size_t i = 0; i < top.size(); ++i)
	{
		if (top[i].Id != 0x2130) continue;
		if (found != top.size())
		{
			err = "the Config stream holds the chunk 0x2130 twice";
			return false;
		}
		found = i;
	}
	if (found == top.size()) return true;
	const SChunk &stamp = top[found];
	std::vector<SChunk> c2130, c0110, c0300;
	static const uint16 ids2130[] = { 0x0100, 0x0120, 0x0110 };
	static const uint16 ids0110[] = { 0x0100, 0x0200, 0x0400, 0x0300 };
	static const uint16 ids0300[] = { 0x0100, 0x0110, 0x0120, 0x0130, 0x0140, 0x0150, 0x0160, 0x0170 };
	record = SaverRecordOther;
	if (!stamp.Container || !listChunks(config, stamp.Pos + stamp.Header, stamp.Pos + stamp.Size, c2130) || !sameLayout(c2130, ids2130, "llc", 3))
	{
		note = "the Config chunk 0x2130 holds " + (stamp.Container ? describeLayout(c2130) : std::string("no chunks")) + ", not the saver record this library writes";
		return true;
	}
	const SChunk &rec = c2130[2];
	if (!listChunks(config, rec.Pos + rec.Header, rec.Pos + rec.Size, c0110) || !sameLayout(c0110, ids0110, "lllc", 4))
	{
		note = "the Config chunk 0x2130/0x0110 holds " + describeLayout(c0110) + ", not the saver record this library writes";
		return true;
	}
	const SChunk &who = c0110[3];
	if (!listChunks(config, who.Pos + who.Header, who.Pos + who.Size, c0300) || !sameLayout(c0300, ids0300, "llllllll", 8))
	{
		note = "the Config chunk 0x2130/0x0110/0x0300 holds " + describeLayout(c0300) + ", not the saver record this library writes";
		return true;
	}

	// The record: the saver's four entries written; the creator's four as they are, or written too when its
	// licence entries are not those of no licence
	std::vector<std::vector<uint8> > saver;
	toolSaverEntries(saver);
	creatorWritten = false;
	for (size_t i = 2; i < 4 && !creatorWritten; ++i)
	{
		const SChunk &entry = c0300[i];
		creatorWritten = entry.Size - entry.Header != saver[i].size()
		    || !std::equal(saver[i].begin(), saver[i].end(), config.begin() + entry.Pos + entry.Header);
	}
	std::vector<uint8> body;
	for (size_t i = 0; i < 8; ++i)
	{
		if (i < 4 && !creatorWritten)
		{
			body.insert(body.end(), config.begin() + c0300[i].Pos, config.begin() + c0300[i].Pos + c0300[i].Size);
			continue;
		}
		const std::vector<uint8> &entry = saver[i % 4];
		chunkHeader(body, ids0300[i], false, c0300[i].Header, c0300[i].Header + entry.size());
		body.insert(body.end(), entry.begin(), entry.end());
	}
	// The containers around it, each with the header form it had
	std::vector<uint8> c300;
	chunkHeader(c300, who.Id, true, who.Header, who.Header + body.size());
	c300.insert(c300.end(), body.begin(), body.end());
	std::vector<uint8> c110;
	chunkHeader(c110, rec.Id, true, rec.Header, rec.Header + (who.Pos - (rec.Pos + rec.Header)) + c300.size());
	c110.insert(c110.end(), config.begin() + rec.Pos + rec.Header, config.begin() + who.Pos);
	c110.insert(c110.end(), c300.begin(), c300.end());
	std::vector<uint8> c2130n;
	chunkHeader(c2130n, stamp.Id, true, stamp.Header, stamp.Header + (rec.Pos - (stamp.Pos + stamp.Header)) + c110.size());
	c2130n.insert(c2130n.end(), config.begin() + stamp.Pos + stamp.Header, config.begin() + rec.Pos);
	c2130n.insert(c2130n.end(), c110.begin(), c110.end());
	if ((stamp.Header == 6 && c2130n.size() > 0x7FFFFFFFu) || (rec.Header == 6 && c110.size() > 0x7FFFFFFFu))
	{
		err = "the Config chunk 0x2130 would not fit its header";
		return false;
	}

	std::vector<uint8> out;
	out.reserve(config.size() + 64);
	out.insert(out.end(), config.begin(), config.begin() + stamp.Pos);
	out.insert(out.end(), c2130n.begin(), c2130n.end());
	out.insert(out.end(), config.begin() + stamp.Pos + stamp.Size, config.end());
	config.swap(out);
	record = SaverRecordWritten;
	return true;
}

bool stampSummaryNames(std::vector<uint8> &summary, uint &lines, std::string &err)
{
	lines = 0;
	const std::vector<uint8> &d = summary;
	if (d.size() < 28 || rd16(&d[0]) != 0xFFFE)
	{
		err = "the document summary stream is not a property set";
		return false;
	}
	const uint32 nSections = rd32(&d[24]);
	if (nSections > 64 || 28 + (size_t)nSections * 20 > d.size())
	{
		err = "the document summary stream holds more sections than it has room for";
		return false;
	}
	// Only the section of the document summary is read; the others are moved when it grows
	std::vector<uint32> offsets(nSections);
	size_t docSection = nSections;
	for (uint32 i = 0; i < nSections; ++i)
	{
		offsets[i] = rd32(&d[28 + i * 20 + 16]);
		if (memcmp(&d[28 + i * 20], s_FmtIdDocSummary, 16) == 0)
		{
			if (docSection != nSections)
			{
				err = "the document summary stream holds the section of the document summary twice";
				return false;
			}
			docSection = i;
		}
	}
	if (docSection == nSections) return true;
	SSection s;
	if (!readSection(d, offsets[docSection], s, err))
	{
		err = "the document summary stream: " + err;
		return false;
	}
	uint32 contentsAt = 0;
	bool haveContents = false;
	uint16 codePage = 0;
	for (size_t i = 0; i < s.Props.size(); ++i)
	{
		const uint8 *p = &d[s.Offset + s.Props[i].second];
		if (s.Props[i].first == s_PidCodePage && rd16(p) == s_VtI2 && s.Props[i].second + 6 <= s.Size) codePage = rd16(p + 4);
		if (s.Props[i].first == s_PidContents)
		{
			if (haveContents)
			{
				err = "the document summary holds its contents list twice";
				return false;
			}
			haveContents = true;
			contentsAt = s.Props[i].second;
		}
	}
	if (!haveContents) return true;
	// Strings of code page 1200 are UTF-16; of any other, bytes
	const bool wide = codePage == s_CodePageUtf16;

	// The contents list: its type, the number of strings, the strings
	const size_t vBegin = s.Offset + contentsAt;
	const size_t sEnd = s.Offset + s.Size;
	if (sEnd - vBegin < 8 || rd16(&d[vBegin]) != s_VtVectorLpstr)
	{
		err = "the contents list of the document summary is not a list of strings";
		return false;
	}
	const uint32 count = rd32(&d[vBegin + 4]);
	std::vector<std::pair<size_t, size_t> > items; // position of the size field, bytes of the characters
	size_t pos = vBegin + 8;
	for (uint32 i = 0; i < count; ++i)
	{
		if (sEnd - pos < 4)
		{
			err = "the contents list of the document summary runs past its section";
			return false;
		}
		const uint32 bytes = rd32(&d[pos]);
		const size_t padded = ((size_t)bytes + 3) & ~(size_t)3;
		if (padded > sEnd - pos - 4)
		{
			err = "the contents list of the document summary runs past its section";
			return false;
		}
		items.push_back(std::make_pair(pos, (size_t)bytes));
		pos += 4 + padded;
	}
	const size_t vEnd = pos;
	// Every other property of the section lies before the list or after its end
	for (size_t i = 0; i < s.Props.size(); ++i)
	{
		const size_t at = s.Offset + s.Props[i].second;
		if (at > vBegin && at < vEnd)
		{
			err = "a property of the document summary lies inside its contents list";
			return false;
		}
	}

	static const char *const s_Prefix[2] = { "User Name=", "Computer Name=" };
	const char *const names[2] = { ToolSaverUserName, ToolSaverComputerName };
	std::vector<uint8> value(d.begin() + vBegin, d.begin() + vBegin + 8);
	for (size_t i = 0; i < items.size(); ++i)
	{
		const uint8 *chars = &d[items[i].first + 4];
		const size_t bytes = items[i].second;
		int which = -1;
		for (int k = 0; k < 2 && which < 0; ++k)
			if (wide ? startsWithUtf16(chars, bytes, s_Prefix[k]) : startsWithBytes(chars, bytes, s_Prefix[k])) which = k;
		if (which < 0)
		{
			const size_t padded = (bytes + 3) & ~(size_t)3;
			value.insert(value.end(), d.begin() + items[i].first, d.begin() + items[i].first + 4 + padded);
			continue;
		}
		appendLpstr(value, std::string(s_Prefix[which]) + names[which], wide);
		++lines;
	}
	if (!lines) return true;
	const sint64 delta = (sint64)value.size() - (sint64)(vEnd - vBegin);
	if ((sint64)s.Size + delta > 0x7FFFFFFF)
	{
		err = "the document summary would not fit its section";
		return false;
	}

	std::vector<uint8> out;
	out.reserve(d.size() + 64);
	out.insert(out.end(), d.begin(), d.begin() + vBegin);
	out.insert(out.end(), value.begin(), value.end());
	out.insert(out.end(), d.begin() + vEnd, d.end());
	// The section's size, the offsets of its properties after the list, the offsets of the
	// sections after it
	wr32(&out[s.Offset], (uint32)((sint64)s.Size + delta));
	for (size_t i = 0; i < s.Props.size(); ++i)
		if (s.Props[i].second > contentsAt) wr32(&out[s.Offset + 12 + i * 8], (uint32)((sint64)s.Props[i].second + delta));
	for (uint32 i = 0; i < nSections; ++i)
		if (offsets[i] > s.Offset) wr32(&out[28 + i * 20 + 16], (uint32)((sint64)offsets[i] + delta));

	// The section written must read again with its properties
	SSection check;
	if (!readSection(out, s.Offset, check, err) || check.Props.size() != s.Props.size())
	{
		err = "the document summary written does not read back: " + err;
		return false;
	}
	summary.swap(out);
	return true;
}

bool stampToolSave(std::vector<std::pair<std::string, std::vector<uint8> > > &streams, SToolStampReport &report, std::string &err)
{
	report = SToolStampReport();
	std::vector<uint8> *config = nullptr;
	std::vector<uint8> *summary = nullptr;
	const std::vector<uint8> *scene = nullptr;
	for (size_t i = 0; i < streams.size(); ++i)
	{
		if (streams[i].first == "Config") config = &streams[i].second;
		else if (streams[i].first == "\05DocumentSummaryInformation") summary = &streams[i].second;
		else if (streams[i].first == "Scene") scene = &streams[i].second;
	}
	std::vector<uint8> newConfig, newSummary;
	if (config)
	{
		newConfig = *config;
		std::string note;
		if (!stampConfigSaver(newConfig, report.SaverRecord, report.CreatorWritten, note, err)) return false;
		const uint16 version = (scene && scene->size() >= 2) ? rd16(&(*scene)[0]) : 0;
		if (report.SaverRecord == SaverRecordWritten && version != s_VersionWithSaverRecord)
		{
			// The record of another version of the program: left as it is
			newConfig = *config;
			report.SaverRecord = SaverRecordOther;
			report.CreatorWritten = false;
			note = "the saver record of a file of scene version " + hex16(version) + " is not written by this library (only " + hex16(s_VersionWithSaverRecord) + ")";
		}
		if (report.SaverRecord == SaverRecordNone) note = "the Config stream holds no saver record";
		report.Note = note;
	}
	else
	{
		report.Note = "the file has no Config stream";
	}
	if (summary)
	{
		newSummary = *summary;
		std::string serr;
		if (!stampSummaryNames(newSummary, report.SummaryLines, serr))
		{
			err = serr;
			return false;
		}
	}
	if (config) config->swap(newConfig);
	if (summary) summary->swap(newSummary);
	return true;
}

TToolStampState toolStampState(const std::vector<std::pair<std::string, std::vector<uint8> > > &streams,
    const std::vector<std::pair<std::string, std::vector<uint8> > > &stamped, const SToolStampReport &report, bool hasTimes)
{
	if (report.CreatorWritten) return ToolStampNamesALicence;
	if (stamped != streams || hasTimes) return ToolStampNamesAnotherSaver;
	return ToolStampClean;
}

} /* namespace MAX */
} /* namespace PIPELINE */

/* end of file */
