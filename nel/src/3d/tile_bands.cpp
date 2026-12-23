// NeL - MMORPG Framework <https://wiki.ryzom.dev/>
// Copyright (C) 2026  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as
// published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.

#include "std3d.h"
#include "nel/3d/tile_bands.h"

#include "nel/misc/bitmap.h"
#include "nel/misc/algo.h"

#include <vector>

using namespace NLMISC;

#ifdef DEBUG_NEW
#define new DEBUG_NEW
#endif

namespace NL3D {

// ***************************************************************************
bool CTileBands::getLayout(TKind kind, uint width, uint height, uint &scale, bool &withBands)
{
	if (width != height || width == 0)
		return false;
	const uint plainWith = kind == Tile256 ? 256 : 128;
	const uint plainWithout = kind == Tile256 ? 254 : 127;
	if (width % plainWith == 0)
	{
		scale = width / plainWith;
		withBands = true;
	}
	else if (width % plainWithout == 0)
	{
		scale = width / plainWithout;
		withBands = false;
	}
	else
	{
		return false;
	}
	return isPowerOf2(scale);
}

// ***************************************************************************
void CTileBands::addBands(NLMISC::CBitmap &bitmap, TKind kind, uint scale)
{
	nlassert(bitmap.getPixelFormat() == CBitmap::RGBA);
	const uint srcSize = getSizeWithoutBands(kind, scale);
	const uint dstSize = getSizeWithBands(kind, scale);
	nlassert(bitmap.getWidth() == srcSize && bitmap.getHeight() == srcSize);

	// the line of the authored picture that each line with bands shows
	std::vector<uint> srcLine(dstSize);
	for (uint i = 0; i < dstSize; ++i)
	{
		if (kind == Tile256)
		{
			// the band before the middle again after it, the first band again at the end
			if (i < 128 * scale)
				srcLine[i] = i;
			else if (i < 255 * scale)
				srcLine[i] = i - scale;
			else
				srcLine[i] = i - 255 * scale;
		}
		else
		{
			// the first band again at the end
			srcLine[i] = i < 127 * scale ? i : i - 127 * scale;
		}
	}

	CBitmap result;
	result.resize(dstSize, dstSize, CBitmap::RGBA);
	const CRGBA *src = (const CRGBA *)&bitmap.getPixels(0)[0];
	CRGBA *dst = (CRGBA *)&result.getPixels(0)[0];
	for (uint y = 0; y < dstSize; ++y)
	{
		const CRGBA *srcRow = src + srcLine[y] * srcSize;
		CRGBA *dstRow = dst + y * dstSize;
		for (uint x = 0; x < dstSize; ++x)
			dstRow[x] = srcRow[srcLine[x]];
	}
	bitmap.swap(result);
}

// ***************************************************************************
bool CTileBands::makePlain(NLMISC::CBitmap &bitmap, TKind kind)
{
	nlassert(bitmap.getPixelFormat() == CBitmap::RGBA);
	uint scale;
	bool withBands;
	if (!getLayout(kind, bitmap.getWidth(), bitmap.getHeight(), scale, withBands))
		return false;
	if (!withBands)
		addBands(bitmap, kind, scale);
	if (scale > 1)
	{
		const uint size = getSizeWithBands(kind, 1);
		CBitmap result;
		result.resize(size, size, CBitmap::RGBA);
		const CRGBA *src = (const CRGBA *)&bitmap.getPixels(0)[0];
		CRGBA *dst = (CRGBA *)&result.getPixels(0)[0];
		const uint count = scale * scale;
		for (uint y = 0; y < size; ++y)
		{
			for (uint x = 0; x < size; ++x)
			{
				uint sum[4] = { 0, 0, 0, 0 };
				for (uint sy = 0; sy < scale; ++sy)
				{
					const CRGBA *row = src + (y * scale + sy) * size * scale + x * scale;
					for (uint sx = 0; sx < scale; ++sx)
					{
						sum[0] += row[sx].R;
						sum[1] += row[sx].G;
						sum[2] += row[sx].B;
						sum[3] += row[sx].A;
					}
				}
				dst[y * size + x].set((uint8)((sum[0] + count / 2) / count), (uint8)((sum[1] + count / 2) / count),
				    (uint8)((sum[2] + count / 2) / count), (uint8)((sum[3] + count / 2) / count));
			}
		}
		bitmap.swap(result);
	}
	return true;
}

// ***************************************************************************
uint CTileBands::getFirstEqualLine(TKind kind, uint size, uint band, uint line)
{
	// the first band again at the end
	if (line + band >= size)
		return line + band - size;
	// in a 256, the band before the middle again after it
	if (kind == Tile256 && line >= size / 2 && line < size / 2 + band)
		return line - band;
	return line;
}

// ***************************************************************************
uint CTileBands::averageBands(NLMISC::CBitmap &bitmap, TKind kind, uint band, uint level)
{
	nlassert(bitmap.getPixelFormat() == CBitmap::RGBA);
	const uint size = bitmap.getWidth(level);
	nlassert(bitmap.getHeight(level) == size);

	std::vector<uint> first(size);
	for (uint i = 0; i < size; ++i)
		first[i] = getFirstEqualLine(kind, size, band, i);

	// sum of the equal pixels at the first of them
	std::vector<uint32> sum(size * size * 4, 0);
	std::vector<uint8> count(size * size, 0);
	CRGBA *pixels = (CRGBA *)&bitmap.getPixels(level)[0];
	for (uint y = 0; y < size; ++y)
	{
		for (uint x = 0; x < size; ++x)
		{
			const uint at = first[y] * size + first[x];
			const CRGBA &pixel = pixels[y * size + x];
			sum[at * 4 + 0] += pixel.R;
			sum[at * 4 + 1] += pixel.G;
			sum[at * 4 + 2] += pixel.B;
			sum[at * 4 + 3] += pixel.A;
			++count[at];
		}
	}

	uint changed = 0;
	for (uint y = 0; y < size; ++y)
	{
		for (uint x = 0; x < size; ++x)
		{
			const uint at = first[y] * size + first[x];
			const uint n = count[at];
			if (n < 2)
				continue;
			CRGBA mean;
			mean.R = (uint8)((sum[at * 4 + 0] + n / 2) / n);
			mean.G = (uint8)((sum[at * 4 + 1] + n / 2) / n);
			mean.B = (uint8)((sum[at * 4 + 2] + n / 2) / n);
			mean.A = (uint8)((sum[at * 4 + 3] + n / 2) / n);
			CRGBA &pixel = pixels[y * size + x];
			if (pixel != mean)
			{
				pixel = mean;
				++changed;
			}
		}
	}
	return changed;
}

// ***************************************************************************
bool CTileBands::isMiddleDoubled(const NLMISC::CBitmap &bitmap, bool &equal)
{
	const uint size = bitmap.getWidth();
	if (size == 0 || bitmap.getHeight() != size || size % 256 != 0)
		return false;
	switch (bitmap.getPixelFormat())
	{
	case CBitmap::RGBA:
	case CBitmap::DXTC1:
	case CBitmap::DXTC1Alpha:
	case CBitmap::DXTC3:
	case CBitmap::DXTC5:
		break;
	default:
		return false;
	}

	// where the band before the middle and its repeat cross, in both directions
	const uint band = size / 256;
	const uint start = size / 2 - band;
	equal = true;
	for (uint y = 0; y < band && equal; ++y)
	{
		for (uint x = 0; x < band; ++x)
		{
			const CRGBA pixel = bitmap.getPixelColor(start + x, start + y, 0);
			if (bitmap.getPixelColor(start + band + x, start + y, 0) != pixel
			    || bitmap.getPixelColor(start + x, start + band + y, 0) != pixel
			    || bitmap.getPixelColor(start + band + x, start + band + y, 0) != pixel)
			{
				equal = false;
				break;
			}
		}
	}
	return true;
}

} // NL3D
