/**
 * \file stored_text.cpp
 * \brief The text of the strings a .max file stores as 8-bit characters.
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

#include <nel/misc/types_nl.h>
#include "stored_text.h"

// NeL includes
#include <nel/misc/utf_string_view.h>

namespace PIPELINE {
namespace MAX {

namespace {

// The characters of the bytes 0x80 to 0x9F in Windows-1252; 0 for the five bytes it leaves
// undefined.
const uint32 s_Windows1252High[32] = {
	0x20AC, 0x0000, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
	0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x0000, 0x017D, 0x0000,
	0x0000, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
	0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x0000, 0x017E, 0x0178
};

// The character of a byte; false for a byte Windows-1252 does not define.
inline bool windows1252ToUnicode(uint8 b, uint32 &c)
{
	if (b < 0x80 || b >= 0xA0)
	{
		c = b;
		return true;
	}
	c = s_Windows1252High[b - 0x80];
	return c != 0;
}

// The byte of a character; false when Windows-1252 has no such character.
bool unicodeToWindows1252(uint32 c, uint8 &b)
{
	if (c < 0x80 || (c >= 0xA0 && c <= 0xFF))
	{
		b = (uint8)c;
		return true;
	}
	for (uint i = 0; i < 32; ++i)
	{
		if (s_Windows1252High[i] == c)
		{
			b = (uint8)(0x80 + i);
			return true;
		}
	}
	return false;
}

// One character of a UTF-8 text, strictly: no overlong form, no surrogate, nothing above
// U+10FFFF. False at a byte that starts no well-formed sequence (i is not moved then).
bool nextUtf8(const std::string &s, size_t &i, uint32 &c)
{
	const uint8 b0 = (uint8)s[i];
	uint len;
	uint32 min;
	if (b0 < 0x80)
	{
		c = b0;
		++i;
		return true;
	}
	else if (b0 >= 0xC2 && b0 <= 0xDF)
	{
		len = 2;
		min = 0x80;
		c = b0 & 0x1F;
	}
	else if (b0 >= 0xE0 && b0 <= 0xEF)
	{
		len = 3;
		min = 0x800;
		c = b0 & 0x0F;
	}
	else if (b0 >= 0xF0 && b0 <= 0xF4)
	{
		len = 4;
		min = 0x10000;
		c = b0 & 0x07;
	}
	else
	{
		return false;
	}
	if (i + len > s.size()) return false;
	for (uint k = 1; k < len; ++k)
	{
		const uint8 b = (uint8)s[i + k];
		if ((b & 0xC0) != 0x80) return false;
		c = (c << 6) | (b & 0x3F);
	}
	if (c < min || c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF)) return false;
	i += len;
	return true;
}

} /* anonymous namespace */

std::string storedTextToUtf8(const std::string &bytes, uint *replaced)
{
	if (replaced) *replaced = 0;
	if (storedTextIsAscii(bytes)) return bytes;
	std::string res;
	res.reserve(bytes.size() + 8);
	for (size_t i = 0; i < bytes.size(); ++i)
	{
		uint32 c;
		if (windows1252ToUnicode((uint8)bytes[i], c))
		{
			NLMISC::CUtfStringView::append(res, (u32char)c);
		}
		else
		{
			res += StoredTextReplacement;
			if (replaced) ++*replaced;
		}
	}
	return res;
}

bool storedTextIsAscii(const std::string &bytes)
{
	for (size_t i = 0; i < bytes.size(); ++i)
		if ((uint8)bytes[i] >= 0x80) return false;
	return true;
}

std::string utf8ToStoredText(const std::string &utf8, uint *replaced)
{
	if (replaced) *replaced = 0;
	std::string res;
	res.reserve(utf8.size());
	size_t i = 0;
	while (i < utf8.size())
	{
		uint32 c;
		uint8 b;
		if (!nextUtf8(utf8, i, c))
		{
			// a byte that is no text: one replacement for it
			++i;
			res += StoredTextReplacement;
			if (replaced) ++*replaced;
		}
		else if (unicodeToWindows1252(c, b))
		{
			res += (char)b;
		}
		else
		{
			res += StoredTextReplacement;
			if (replaced) ++*replaced;
		}
	}
	return res;
}

} /* namespace MAX */
} /* namespace PIPELINE */

/* end of file */
