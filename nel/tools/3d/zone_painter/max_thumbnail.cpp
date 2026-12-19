/**
 * \file max_thumbnail.cpp
 * \brief The thumbnail of a .max file for zone_painter, and the caches of previews
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5
 * \author Grok 4.5
 * \author Claude Opus 5.5
 *
 * The thumbnail is read and written through pipeline_max (summary_thumbnail.h), in the form the
 * modelling program writes it; the painter keeps its caches of the pictures and of the previews.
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

#include "max_thumbnail.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include <nel/misc/bitmap.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>
#include <nel/misc/stream.h>
#include <nel/misc/common.h>

#include "../pipeline_max/storage_ole.h"
#include "../pipeline_max/summary_thumbnail.h"

using namespace NLMISC;
using namespace PIPELINE::MAX;

namespace ZPTHUMB {

// Leading 0x05 = '\05' stream name marker used by OLE property storage.
const char *kSummaryInformationStream = "\05SummaryInformation";

// ---------------------------------------------------------------------------------------------

std::string thumbCacheDir()
{
	std::string dir = CPath::getApplicationDirectory("zone_painter", true);
	if (!dir.empty() && dir[dir.size() - 1] != '/' && dir[dir.size() - 1] != '\\')
		dir += "/";
	dir += "thumbcache";
	if (!CFile::isDirectory(dir))
		CFile::createDirectoryTree(dir);
	return dir;
}

static uint32 hashPath(const std::string &s)
{
	// FNV-1a 32-bit
	uint32 h = 2166136261u;
	for (size_t i = 0; i < s.size(); ++i)
	{
		h ^= (uint8)s[i];
		h *= 16777619u;
	}
	return h;
}

std::string cachedThumbPath(const std::string &maxPath)
{
	if (maxPath.empty())
		return std::string();
	// makePathAbsolute(..., true) may append a trailing slash which breaks stat() on files.
	std::string abs = CPath::makePathAbsolute(maxPath, CPath::getCurrentPath(), /*addTrailingSlash=*/false);
	while (!abs.empty() && (abs[abs.size() - 1] == '/' || abs[abs.size() - 1] == '\\'))
		abs.resize(abs.size() - 1);
	uint32 mtime = CFile::getFileModificationDate(abs);
	uint32 h = hashPath(abs);
	return thumbCacheDir() + "/" + NLMISC::toString("%08x_%08x.tga", h, mtime);
}

/** The SummaryInformation stream of a .max file, empty when the file has none; false with err when the file is no compound
 *  file or its stream cannot be read. */
static bool readSummaryInformationStream(const std::string &maxPath, std::vector<uint8> &out, std::string &err)
{
	out.clear();
	CStorageOleIn in;
	if (!in.open(maxPath))
	{
		err = "the file is not a compound file";
		return false;
	}
	const std::vector<std::string> &names = in.streamNames();
	if (std::find(names.begin(), names.end(), std::string(kSummaryInformationStream)) == names.end())
		return true;
	if (!in.readStream(kSummaryInformationStream, out))
	{
		err = "its summary information stream cannot be read";
		return false;
	}
	return true;
}

// ---------------------------------------------------------------------------------------------

bool extractThumbnailBitmap(const std::string &maxPath, CBitmap &out, std::string &why)
{
	out.reset();
	std::vector<uint8> summary;
	if (!readSummaryInformationStream(maxPath, summary, why))
		return false;
	if (summary.empty())
	{
		why = "the file has no summary information";
		return false;
	}
	uint width = 0, height = 0;
	std::vector<uint8> rgb;
	if (!summaryThumbnailPixels(summary, width, height, rgb, why))
		return false;
	out.resize(width, height, CBitmap::RGBA);
	CObjectVector<uint8> &px = out.getPixels();
	for (size_t i = 0, n = (size_t)width * height; i < n; ++i)
	{
		px[i * 4] = rgb[i * 3];
		px[i * 4 + 1] = rgb[i * 3 + 1];
		px[i * 4 + 2] = rgb[i * 3 + 2];
		px[i * 4 + 3] = 255;
	}
	return true;
}

/** Write a cache .tga; on ANY failure delete the partial file. COFile creates it on
 *  open, and the caches are keyed by source mtime, so a truncated file left behind
 *  (disk full, kill) would be served forever as a permanently broken preview. */
static bool writeCacheTGA(const std::string &cache, CBitmap &bmp)
{
	bool ok = false;
	try
	{
		COFile of(cache);
		ok = bmp.writeTGA(of, 32, false);
	}
	catch (...)
	{
		ok = false;
	}
	if (!ok)
	{
		CFile::deleteFile(cache);
		return false;
	}
	return CFile::fileExists(cache);
}

/// The files whose thumbnail was not shown and said so (the browsers ask again at each listing)
static std::mutex s_SaidMutex;
static std::set<std::string> s_Said;

bool ensureCachedThumbnail(const std::string &maxPath, std::string &outTgaPath)
{
	outTgaPath.clear();
	if (maxPath.empty() || !CFile::fileExists(maxPath))
		return false;

	std::string cache = cachedThumbPath(maxPath);
	if (cache.empty())
		return false;
	if (CFile::fileExists(cache))
	{
		outTgaPath = cache;
		return true;
	}

	CBitmap bmp;
	std::string why;
	if (!extractThumbnailBitmap(maxPath, bmp, why))
	{
		std::lock_guard<std::mutex> lock(s_SaidMutex);
		if (s_Said.insert(maxPath).second)
			fprintf(stderr, "WARNING: %s: no thumbnail is shown: %s\n", maxPath.c_str(), why.c_str());
		return false;
	}

	// Ensure parent exists
	thumbCacheDir();
	if (!writeCacheTGA(cache, bmp))
		return false;
	outTgaPath = cache;
	return true;
}

bool buildSummaryInformationWithThumbnail(const std::string &maxPath, const CBitmap &picture, std::vector<uint8> &outStream,
    std::string &err)
{
	outStream.clear();
	if (picture.getWidth() == 0 || picture.getHeight() == 0)
	{
		err = "the picture is empty";
		return false;
	}
	std::vector<uint8> summary;
	if (!readSummaryInformationStream(maxPath, summary, err))
		return false;
	// the program's form: 128 pixels wide, the height of the view's proportions
	const uint width = DefaultThumbnailWidth;
	const uint height = (uint)std::max<uint64>(1, std::min<uint64>(0x7FFF,
	    ((uint64)picture.getHeight() * width + picture.getWidth() / 2) / picture.getWidth()));
	CBitmap scaled = picture;
	if (scaled.getPixelFormat() != CBitmap::RGBA)
		scaled.convertToType(CBitmap::RGBA);
	if (scaled.getWidth() != width || scaled.getHeight() != height)
		scaled.resample(width, height);
	const CObjectVector<uint8> &px = scaled.getPixels();
	std::vector<uint8> rgb((size_t)width * height * 3);
	for (size_t i = 0, n = (size_t)width * height; i < n; ++i)
	{
		rgb[i * 3] = px[i * 4];
		rgb[i * 3 + 1] = px[i * 4 + 1];
		rgb[i * 3 + 2] = px[i * 4 + 2];
	}
	if (!setSummaryThumbnail(summary, width, height, rgb, err))
		return false;
	outStream.swap(summary);
	return true;
}

// ---------------------------------------------------------------------------------------------
// Tileset palette previews

std::string tilesetPreviewCacheDir()
{
	std::string dir = thumbCacheDir() + "/tileset";
	if (!CFile::isDirectory(dir))
		CFile::createDirectoryTree(dir);
	return dir;
}

std::string cachedTilesetPreviewPath(const std::string &bankPath, int setIndex,
                                     const std::string &seasonKey, uint32 sourceMtime)
{
	if (bankPath.empty() || setIndex < 0)
		return std::string();
	std::string abs = CPath::makePathAbsolute(bankPath, CPath::getCurrentPath(), false);
	while (!abs.empty() && (abs[abs.size() - 1] == '/' || abs[abs.size() - 1] == '\\'))
		abs.resize(abs.size() - 1);
	uint32 h = hashPath(abs);
	std::string season = seasonKey.empty() ? std::string("auto") : seasonKey;
	// Sanitize season tag for filenames
	for (size_t i = 0; i < season.size(); ++i)
	{
		char c = season[i];
		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-'))
			season[i] = '_';
	}
	return tilesetPreviewCacheDir() + "/"
		+ NLMISC::toString("%08x_s%03d_%s_%08x.tga", h, setIndex, season.c_str(), sourceMtime);
}

bool ensureTilesetPreview(const std::string &bankPath, int setIndex,
                          const std::string &seasonKey, const std::string &sourcePath,
                          std::string &outTgaPath, uint sidePx)
{
	outTgaPath.clear();
	if (sourcePath.empty() || !CFile::fileExists(sourcePath))
		return false;
	if (sidePx == 0)
		sidePx = 64;

	uint32 mtime = CFile::getFileModificationDate(sourcePath);
	std::string cache = cachedTilesetPreviewPath(bankPath, setIndex, seasonKey, mtime);
	if (cache.empty())
		return false;
	if (CFile::fileExists(cache))
	{
		outTgaPath = cache;
		return true;
	}

	// Load source (png/tga/dds; CBitmap handles all three); written back as a small cache
	// TGA that NLGUI can load without knowing the source format.
	CBitmap bmp;
	try
	{
		CIFile in;
		if (!in.open(sourcePath))
			return false;
		bmp.load(in);
	}
	catch (...)
	{
		return false;
	}
	if (bmp.getWidth() == 0 || bmp.getHeight() == 0)
		return false;
	if (bmp.getPixelFormat() != CBitmap::RGBA)
		bmp.convertToType(CBitmap::RGBA);
	if (bmp.getWidth() != sidePx || bmp.getHeight() != sidePx)
		bmp.resample(sidePx, sidePx);

	tilesetPreviewCacheDir();
	if (!writeCacheTGA(cache, bmp))
		return false;
	outTgaPath = cache;
	return true;
}

// ---------------------------------------------------------------------------------------------
// Displacement palette previews

std::string displacePreviewCacheDir()
{
	std::string dir = thumbCacheDir() + "/displace";
	if (!CFile::isDirectory(dir))
		CFile::createDirectoryTree(dir);
	return dir;
}

std::string cachedDisplacePreviewPath(const std::string &bankPath, int mapIndex, uint32 sourceMtime)
{
	if (bankPath.empty() || mapIndex < 0)
		return std::string();
	std::string abs = CPath::makePathAbsolute(bankPath, CPath::getCurrentPath(), false);
	while (!abs.empty() && (abs[abs.size() - 1] == '/' || abs[abs.size() - 1] == '\\'))
		abs.resize(abs.size() - 1);
	uint32 h = hashPath(abs);
	// _g2 suffix: same tone map as _g1, but cache key bumped so writers always
	// re-emit after the CPath-index fix (see rebuildTilesetPalette). Previews are
	// true 32-bit RGBA (type-2 TGA); bump again if tone-map or pixel layout changes.
	return displacePreviewCacheDir() + "/"
		+ NLMISC::toString("%08x_m%03d_%08x_g2.tga", h, mapIndex, sourceMtime);
}

bool ensureDisplacePreview(const std::string &bankPath, int mapIndex,
                           const std::string &sourcePath, std::string &outTgaPath,
                           uint sidePx)
{
	outTgaPath.clear();
	if (sourcePath.empty() || !CFile::fileExists(sourcePath))
		return false;
	if (sidePx == 0)
		sidePx = 64;

	uint32 mtime = CFile::getFileModificationDate(sourcePath);
	std::string cache = cachedDisplacePreviewPath(bankPath, mapIndex, mtime);
	if (cache.empty())
		return false;
	if (CFile::fileExists(cache))
	{
		outTgaPath = cache;
		return true;
	}

	// Load noise map (typically 32x32 grayscale).
	CBitmap bmp;
	try
	{
		CIFile in;
		if (!in.open(sourcePath))
			return false;
		bmp.load(in);
	}
	catch (...)
	{
		return false;
	}
	if (bmp.getWidth() == 0 || bmp.getHeight() == 0)
		return false;
	if (bmp.getPixelFormat() != CBitmap::RGBA)
		bmp.convertToType(CBitmap::RGBA);

	const uint sw = bmp.getWidth();
	const uint sh = bmp.getHeight();
	const CObjectVector<uint8> &srcPx = bmp.getPixels();

	// Luminance min/max (displacement maps are signed-ish around mid-gray; stretch for readability)
	uint8 minL = 255, maxL = 0;
	for (uint y = 0; y < sh; ++y)
	{
		for (uint x = 0; x < sw; ++x)
		{
			const size_t si = ((size_t)y * sw + x) * 4;
			// Prefer R (luminance textures store gray in RGB equally after convert)
			uint8 l = srcPx[si];
			if (l < minL) minL = l;
			if (l > maxL) maxL = l;
		}
	}
	const int range = (int)maxL - (int)minL;

	// Point upsample + min..max stretch + sqrt gamma lift so structure is
	// readable at 64px; raw noise often clusters near black after linear stretch alone.
	// Written as 32-bit RGBA (type-2 TGA), same path as tileset previews. ImageMagick
	// may still label equal-channel content "GrayscaleAlpha"; that is content typing,
	// not an 8-bit luminance container. NLGUI loads these via createTextureFile fine
	// once CPath can resolve the basename (re-indexes after write).
	CBitmap out;
	out.resize(sidePx, sidePx, CBitmap::RGBA);
	CObjectVector<uint8> &dstPx = out.getPixels();
	for (uint y = 0; y < sidePx; ++y)
	{
		const uint sy = (sh == 0) ? 0 : (y * sh) / sidePx;
		for (uint x = 0; x < sidePx; ++x)
		{
			const uint sx = (sw == 0) ? 0 : (x * sw) / sidePx;
			const size_t si = ((size_t)sy * sw + sx) * 4;
			const uint8 raw = srcPx[si];
			float t;
			if (range > 0)
				t = (float)((int)raw - (int)minL) / (float)range;
			else
				t = 0.5f;
			if (t < 0.f) t = 0.f;
			if (t > 1.f) t = 1.f;
			// sqrt gamma lift: mid-tones pop; near-black structure stays visible
			t = std::sqrt(t);
			const uint8 l = (uint8)(t * 255.f + 0.5f);
			const size_t di = ((size_t)y * sidePx + x) * 4;
			dstPx[di + 0] = l;
			dstPx[di + 1] = l;
			dstPx[di + 2] = l;
			dstPx[di + 3] = 255;
		}
	}
	// Defensive: keep writer consistent with ensureTilesetPreview (RGBA before TGA).
	if (out.getPixelFormat() != CBitmap::RGBA)
		out.convertToType(CBitmap::RGBA);

	displacePreviewCacheDir();
	if (!writeCacheTGA(cache, out))
		return false;
	outTgaPath = cache;
	return true;
}

} // namespace ZPTHUMB

/* end of file */
