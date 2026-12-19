/**
 * \file max_thumbnail.h
 * \brief The thumbnail of a .max file for the browsers and the saves of zone_painter, and the caches of previews
 * \author Jan Boon (Kaetemi)
 * \author Grok 4.5
 * \author Claude Opus 5.5
 *
 * Public include contract: NLMISC only (path/file/bitmap types via strings). No
 * patch_eval, SCENELIB, NLGUI. The thumbnail is read and written through pipeline_max
 * (summary_thumbnail.h), in the form the modelling program writes it.
 *
 * Cache layout: CPath::getApplicationDirectory("zone_painter") + "thumbcache/"
 * keyed by source path hash + mtime.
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

#ifndef ZONE_PAINTER_MAX_THUMBNAIL_H
#define ZONE_PAINTER_MAX_THUMBNAIL_H

#include <nel/misc/types_nl.h>

#include <string>
#include <vector>

namespace NLMISC {
class CBitmap;
}

namespace ZPTHUMB {

/// OLE SummaryInformation stream name (leading \\05 / 0x05).
extern const char *kSummaryInformationStream;

/** Absolute thumbcache directory (created on demand). */
std::string thumbCacheDir();

/**
 * Cache path for a .max source: thumbcache/<pathhash>_<mtime>.tga
 * Empty if maxPath is empty.
 */
std::string cachedThumbPath(const std::string &maxPath);

/**
 * The thumbnail of a .max file as a picture (RGBA), read through pipeline_max
 * (PIPELINE::MAX::summaryThumbnailPixels). False when the file has none or one the
 * library does not read, with the reason: the form earlier saves of the painter
 * wrote (a bare bitmap instead of the metafile picture of the modelling program) is
 * refused there, and the next save with a thumbnail writes the program's form.
 */
bool extractThumbnailBitmap(const std::string &maxPath, NLMISC::CBitmap &out, std::string &why);

/**
 * Ensure a cached .tga exists for maxPath (extract on miss / stale mtime).
 * On success sets outTgaPath to the absolute cache path and returns true.
 * On failure outTgaPath is cleared and returns false; a file whose thumbnail the
 * library does not read is said once, with the reason (a file without one is not).
 */
bool ensureCachedThumbnail(const std::string &maxPath, std::string &outTgaPath);

/**
 * The SummaryInformation stream of maxPath with `picture` as its thumbnail, in the
 * form the modelling program writes (PIPELINE::MAX::setSummaryThumbnail): 128 pixels
 * wide and as high as the proportions of the picture give, every other byte of the
 * stream kept; a stream of its own when the file has none. False with err, when the
 * file cannot be read or its stream is not one the library writes into.
 */
bool buildSummaryInformationWithThumbnail(const std::string &maxPath, const NLMISC::CBitmap &picture,
                                          std::vector<uint8> &outStream, std::string &err);

// ---------------------------------------------------------------------------------------------
// Tileset palette previews: 64x64 TGA cache under thumbcache/tileset/

/** Absolute tileset-preview cache directory (created on demand). */
std::string tilesetPreviewCacheDir();

/**
 * Cache path for a tileset preview: thumbcache/tileset/<bankhash>_s<idx>_<season>_<srcmtime>.tga
 * seasonKey is a short tag (e.g. "sp", "su", "auto"); empty becomes "auto".
 */
std::string cachedTilesetPreviewPath(const std::string &bankPath, int setIndex,
                                    const std::string &seasonKey, uint32 sourceMtime);

/**
 * Ensure a 64x64 TGA preview exists for one tileset cell.
 * Loads sourcePath (absolute, already CPath-resolved diffuse) via CBitmap, resamples to
 * sidePx (default 64), writes the cache path. On hit (cache present) reuses without reload.
 * Returns true and sets outTgaPath on success; false leaves outTgaPath empty.
 */
bool ensureTilesetPreview(const std::string &bankPath, int setIndex,
                          const std::string &seasonKey, const std::string &sourcePath,
                          std::string &outTgaPath, uint sidePx = 64);

// ---------------------------------------------------------------------------------------------
// Displacement palette previews: 64x64 TGA cache under thumbcache/displace/
// Point-upsampled from 32x32 noise maps: min..max stretch + sqrt gamma lift.

/** Absolute displace-preview cache directory (created on demand). */
std::string displacePreviewCacheDir();

/**
 * Cache path: thumbcache/displace/<bankhash>_m<mapIdx>_<srcmtime>_g2.tga
 * Keyed by bank + global displacement-map index + source mtime + preview-gen version
 * (_g2 = min..max + sqrt gamma, 32-bit RGBA TGA; bump suffix when tone-map/layout changes).
 * Maps are season-invariant.
 */
std::string cachedDisplacePreviewPath(const std::string &bankPath, int mapIndex, uint32 sourceMtime);

/**
 * Ensure a 64x64 RGBA preview for one bank displacement map.
 * Loads sourcePath, stretches luminance min..max to 0..1, applies sqrt gamma lift,
 * point-upsamples to sidePx, writes 32-bit RGBA TGA cache (same container as tileset
 * previews). Returns true and sets outTgaPath on success.
 */
bool ensureDisplacePreview(const std::string &bankPath, int mapIndex,
                           const std::string &sourcePath, std::string &outTgaPath,
                           uint sidePx = 64);

} // namespace ZPTHUMB

#endif // ZONE_PAINTER_MAX_THUMBNAIL_H

/* end of file */
