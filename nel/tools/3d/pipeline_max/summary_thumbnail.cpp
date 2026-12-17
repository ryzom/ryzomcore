/**
 * \file summary_thumbnail.cpp
 * \brief The thumbnail of a .max file, in the form the modelling program writes it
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
#include "summary_thumbnail.h"

// STL includes
#include <algorithm>
#include <cstring>

// NeL includes
#include <nel/misc/common.h>

namespace PIPELINE {
namespace MAX {

const uint DefaultThumbnailWidth = 128;
const uint DefaultThumbnailHeight = 115;

namespace {

// The format id of the section of the summary information, as stored
const uint8 s_FmtIdSummary[16] = { 0xe0, 0x85, 0x9f, 0xf2, 0xf9, 0x4f, 0x68, 0x10, 0xab, 0x91, 0x08, 0x00, 0x2b, 0x27, 0xb3, 0xd9 };
const uint32 s_PidThumbnail = 17;
const uint16 s_VtClipboard = 71;
const uint32 s_ClipMetafilePict = 3;
const uint16 s_MetaStretchDib = 0x0F43;
const uint32 s_SrcCopy = 0x00CC0020;
const sint32 s_PixelsPerMetre = 2834;
const uint32 s_SystemIdOfTheProgram = 0x00020105;
const uint16 s_CodePageUtf16 = 1200;

inline uint16 rd16(const uint8 *p) { return (uint16)(p[0] | (p[1] << 8)); }
inline uint32 rd32(const uint8 *p) { return (uint32)p[0] | ((uint32)p[1] << 8) | ((uint32)p[2] << 16) | ((uint32)p[3] << 24); }
inline void wr32(uint8 *p, uint32 v) { p[0] = (uint8)v; p[1] = (uint8)(v >> 8); p[2] = (uint8)(v >> 16); p[3] = (uint8)(v >> 24); }
inline void put16(std::vector<uint8> &b, uint16 v) { b.push_back((uint8)v); b.push_back((uint8)(v >> 8)); }
inline void put32(std::vector<uint8> &b, uint32 v) { for (int i = 0; i < 4; ++i) b.push_back((uint8)(v >> (8 * i))); }

inline uint32 rowBytes(uint width) { return (width * 3 + 3) & ~3u; }

// The value of the property: VT_CF, the size, the clipboard format, the METAFILEPICT, the metafile
void thumbnailValue(uint width, uint height, const std::vector<uint8> &rgb, std::vector<uint8> &v)
{
	const uint32 stride = rowBytes(width);
	const uint32 image = stride * height;
	const uint32 recordWords = (6 + 22 + 40 + image) / 2;
	const uint32 metaWords = 9 + recordWords + 3;
	v.clear();
	put16(v, s_VtClipboard);
	put16(v, 0);
	put32(v, 8 + 8 + metaWords * 2);
	put32(v, 0xFFFFFFFF);
	put32(v, s_ClipMetafilePict);
	// METAFILEPICT: MM_TEXT, the extent, no handle
	put16(v, 1);
	put16(v, (uint16)width);
	put16(v, (uint16)height);
	put16(v, 0);
	// the header of the metafile: in memory, 9 words, version 3.0, its size, no objects, its largest record
	put16(v, 1);
	put16(v, 9);
	put16(v, 0x0300);
	put32(v, metaWords);
	put16(v, 0);
	put32(v, recordWords);
	put16(v, 0);
	// META_STRETCHDIB: the picture copied at its own size
	put32(v, recordWords);
	put16(v, s_MetaStretchDib);
	put32(v, s_SrcCopy);
	put16(v, 0);
	put16(v, (uint16)height);
	put16(v, (uint16)width);
	put16(v, 0);
	put16(v, 0);
	put16(v, (uint16)height);
	put16(v, (uint16)width);
	put16(v, 0);
	put16(v, 0);
	// BITMAPINFOHEADER
	put32(v, 40);
	put32(v, width);
	put32(v, height);
	put16(v, 1);
	put16(v, 24);
	put32(v, 0);
	put32(v, image);
	put32(v, (uint32)s_PixelsPerMetre);
	put32(v, (uint32)s_PixelsPerMetre);
	put32(v, 0);
	put32(v, 0);
	// the rows, from the bottom, blue green red
	for (uint y = 0; y < height; ++y)
	{
		const uint8 *row = &rgb[(size_t)(height - 1 - y) * width * 3];
		for (uint x = 0; x < width; ++x)
		{
			v.push_back(row[x * 3 + 2]);
			v.push_back(row[x * 3 + 1]);
			v.push_back(row[x * 3]);
		}
		for (uint32 p = width * 3; p < stride; ++p)
			v.push_back(0);
	}
	// the end record
	put32(v, 3);
	put16(v, 0);
	while (v.size() % 4)
		v.push_back(0);
}

struct SSummary
{
	uint32 SectionOffset;
	uint32 SectionSize;
	uint32 PropCount;
	sint32 ThumbnailIndex;   // in the table, -1: none
	uint32 ThumbnailOffset;  // in the section
	uint32 ThumbnailLength;  // with its padding
	uint32 ThumbnailSize;    // of the value after its type and its size
	std::vector<uint32> SectionOffsets; // of every section of the stream
	uint32 SectionIndex;
};

bool readSummary(const std::vector<uint8> &d, SSummary &s, std::string &why)
{
	if (d.size() < 28 || rd16(&d[0]) != 0xFFFE)
	{
		why = "the summary information stream is not a property set";
		return false;
	}
	const uint32 n = rd32(&d[24]);
	if (n > 64 || 28 + (size_t)n * 20 > d.size())
	{
		why = "the summary information stream holds more sections than it has room for";
		return false;
	}
	s.SectionOffsets.resize(n);
	bool found = false;
	for (uint32 i = 0; i < n; ++i)
	{
		s.SectionOffsets[i] = rd32(&d[28 + i * 20 + 16]);
		if (memcmp(&d[28 + i * 20], s_FmtIdSummary, 16) == 0 && !found)
		{
			found = true;
			s.SectionIndex = i;
			s.SectionOffset = s.SectionOffsets[i];
		}
	}
	if (!found)
	{
		why = "the summary information stream has no section of the summary information";
		return false;
	}
	if ((size_t)s.SectionOffset + 8 > d.size())
	{
		why = "the section of the summary information starts past the end of its stream";
		return false;
	}
	s.SectionSize = rd32(&d[s.SectionOffset]);
	s.PropCount = rd32(&d[s.SectionOffset + 4]);
	if (s.SectionSize < 8 || s.SectionSize > d.size() - s.SectionOffset || s.PropCount > (s.SectionSize - 8) / 8)
	{
		why = "the section of the summary information does not fit its stream";
		return false;
	}
	s.ThumbnailIndex = -1;
	for (uint32 i = 0; i < s.PropCount; ++i)
	{
		const uint32 id = rd32(&d[s.SectionOffset + 8 + i * 8]);
		const uint32 at = rd32(&d[s.SectionOffset + 12 + i * 8]);
		if (at < 8 + s.PropCount * 8 || at + 8 > s.SectionSize)
		{
			why = "a property of the summary information lies outside its section";
			return false;
		}
		if (id != s_PidThumbnail) continue;
		const uint8 *p = &d[s.SectionOffset + at];
		if (rd16(p) != s_VtClipboard)
		{
			why = "the thumbnail of the summary information is not a clipboard value";
			return false;
		}
		// the size of the value after its type and its size; most files of the graphics repository (saved under Wine)
		// count those 8 bytes in it too, which the size of the metafile tells
		uint32 cb = rd32(p + 4);
		if (at + 8 + 16 + 18 <= s.SectionSize && rd32(p + 8) == 0xFFFFFFFF && rd32(p + 12) == s_ClipMetafilePict && cb == 8 + 16 + rd32(p + 24 + 6) * 2)
			cb -= 8;
		const uint32 length = (8 + cb + 3) & ~3u;
		if (cb > s.SectionSize - at - 8)
		{
			why = "the thumbnail of the summary information runs past its section";
			return false;
		}
		s.ThumbnailIndex = (sint32)i;
		s.ThumbnailOffset = at;
		s.ThumbnailSize = cb;
		s.ThumbnailLength = std::min(length, s.SectionSize - at);
	}
	return true;
}

// The picture of the thumbnail value (from its VT_CF on): its size and where its rows start
bool readPicture(const std::vector<uint8> &d, const SSummary &s, uint &width, uint &height, size_t &pixels, std::string &why)
{
	if (s.ThumbnailIndex < 0)
	{
		why = "the summary information has no thumbnail";
		return false;
	}
	const uint8 *p = &d[s.SectionOffset + s.ThumbnailOffset];
	const uint32 cb = s.ThumbnailSize;
	if (cb < 8 + 8 + 18 + 6 + 22 + 40 || rd32(p + 8) != 0xFFFFFFFF || rd32(p + 12) != s_ClipMetafilePict)
	{
		why = "the thumbnail is not a metafile picture";
		return false;
	}
	const uint8 *meta = p + 16 + 8;
	if (rd16(meta) != 1 || rd16(meta + 2) != 9)
	{
		why = "the thumbnail's metafile has another header";
		return false;
	}
	const uint8 *rec = meta + 18;
	if (rd16(rec + 4) != s_MetaStretchDib)
	{
		why = "the thumbnail's metafile does not start with a stretched picture";
		return false;
	}
	const uint8 *bi = rec + 6 + 22;
	const sint32 w = (sint32)rd32(bi + 4);
	const sint32 h = (sint32)rd32(bi + 8);
	if (rd32(bi) != 40 || w <= 0 || h <= 0 || rd16(bi + 12) != 1 || rd16(bi + 14) != 24 || rd32(bi + 16) != 0)
	{
		why = "the thumbnail's picture is not of 24 bits, rows from the bottom";
		return false;
	}
	const size_t start = (size_t)(bi + 40 - &d[0]);
	if (start + (size_t)rowBytes((uint)w) * (uint)h > s.SectionOffset + s.ThumbnailOffset + 8 + cb)
	{
		why = "the thumbnail's rows run past its value";
		return false;
	}
	width = (uint)w;
	height = (uint)h;
	pixels = start;
	return true;
}

} /* anonymous namespace */

bool summaryThumbnailSize(const std::vector<uint8> &summary, uint &width, uint &height, std::string &why)
{
	SSummary s;
	size_t pixels = 0;
	return readSummary(summary, s, why) && readPicture(summary, s, width, height, pixels, why);
}

bool summaryThumbnailPixels(const std::vector<uint8> &summary, uint &width, uint &height, std::vector<uint8> &rgb, std::string &why)
{
	SSummary s;
	size_t pixels = 0;
	if (!readSummary(summary, s, why) || !readPicture(summary, s, width, height, pixels, why)) return false;
	rgb.resize((size_t)width * height * 3);
	const uint32 stride = rowBytes(width);
	for (uint y = 0; y < height; ++y)
	{
		const uint8 *row = &summary[pixels + (size_t)(height - 1 - y) * stride];
		for (uint x = 0; x < width; ++x)
		{
			rgb[((size_t)y * width + x) * 3] = row[x * 3 + 2];
			rgb[((size_t)y * width + x) * 3 + 1] = row[x * 3 + 1];
			rgb[((size_t)y * width + x) * 3 + 2] = row[x * 3];
		}
	}
	return true;
}

bool setSummaryThumbnail(std::vector<uint8> &summary, uint width, uint height, const std::vector<uint8> &rgb, std::string &err)
{
	if (width == 0 || height == 0 || width > 0x7FFF || height > 0x7FFF || rgb.size() != (size_t)width * height * 3)
	{
		err = NLMISC::toString("a thumbnail of %ux%u pixels was given %u bytes", width, height, (uint32)rgb.size());
		return false;
	}
	std::vector<uint8> value;
	thumbnailValue(width, height, rgb, value);

	if (summary.empty())
	{
		// A stream of its own: the code page and the thumbnail, as the program writes one
		std::vector<uint8> out;
		put16(out, 0xFFFE);
		put16(out, 0);
		put32(out, s_SystemIdOfTheProgram);
		out.insert(out.end(), 16, 0);
		put32(out, 1);
		out.insert(out.end(), s_FmtIdSummary, s_FmtIdSummary + 16);
		put32(out, 48);
		put32(out, (uint32)(8 + 16 + 8 + value.size()));
		put32(out, 2);
		put32(out, 1);
		put32(out, 24);
		put32(out, s_PidThumbnail);
		put32(out, 32);
		put16(out, 2);
		put16(out, 0);
		put16(out, s_CodePageUtf16);
		put16(out, 0);
		out.insert(out.end(), value.begin(), value.end());
		summary.swap(out);
		return true;
	}

	SSummary s;
	if (!readSummary(summary, s, err)) return false;
	const std::vector<uint8> &d = summary;
	std::vector<uint8> out;
	sint64 delta = 0;
	const uint32 secAt = s.SectionOffset;
	if (s.ThumbnailIndex >= 0)
	{
		// In place of the one it has
		const size_t vBegin = secAt + s.ThumbnailOffset;
		const size_t vEnd = vBegin + s.ThumbnailLength;
		for (uint32 i = 0; i < s.PropCount; ++i)
		{
			const uint32 at = rd32(&d[secAt + 12 + i * 8]);
			if (secAt + at > vBegin && secAt + at < vEnd)
			{
				err = "a property of the summary information lies inside its thumbnail";
				return false;
			}
		}
		delta = (sint64)value.size() - (sint64)(vEnd - vBegin);
		out.insert(out.end(), d.begin(), d.begin() + vBegin);
		out.insert(out.end(), value.begin(), value.end());
		out.insert(out.end(), d.begin() + vEnd, d.end());
		for (uint32 i = 0; i < s.PropCount; ++i)
		{
			const uint32 at = rd32(&d[secAt + 12 + i * 8]);
			if (at > s.ThumbnailOffset) wr32(&out[secAt + 12 + i * 8], (uint32)((sint64)at + delta));
		}
	}
	else
	{
		// A property added: an entry at the end of the table (the values after it move by its size),
		// the value at the end of the section
		const size_t tableEnd = secAt + 8 + (size_t)s.PropCount * 8;
		const size_t sectionEnd = secAt + s.SectionSize;
		out.insert(out.end(), d.begin(), d.begin() + tableEnd);
		put32(out, s_PidThumbnail);
		put32(out, s.SectionSize + 8);
		out.insert(out.end(), d.begin() + tableEnd, d.begin() + sectionEnd);
		out.insert(out.end(), value.begin(), value.end());
		out.insert(out.end(), d.begin() + sectionEnd, d.end());
		for (uint32 i = 0; i < s.PropCount; ++i)
			wr32(&out[secAt + 12 + i * 8], rd32(&d[secAt + 12 + i * 8]) + 8);
		wr32(&out[secAt + 4], s.PropCount + 1);
		delta = 8 + (sint64)value.size();
	}
	wr32(&out[secAt], (uint32)((sint64)s.SectionSize + delta));
	for (uint32 i = 0; i < s.SectionOffsets.size(); ++i)
		if (s.SectionOffsets[i] > secAt) wr32(&out[28 + i * 20 + 16], (uint32)((sint64)s.SectionOffsets[i] + delta));

	// The stream written reads again with the picture given
	SSummary check;
	uint w = 0, h = 0;
	size_t pixels = 0;
	if (!readSummary(out, check, err) || !readPicture(out, check, w, h, pixels, err) || w != width || h != height)
	{
		err = "the summary information written does not read back: " + err;
		return false;
	}
	summary.swap(out);
	return true;
}

} /* namespace MAX */
} /* namespace PIPELINE */

/* end of file */
