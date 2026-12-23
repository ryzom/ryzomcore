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

#ifndef NL_TILE_BANDS_H
#define NL_TILE_BANDS_H

#include "nel/misc/types_nl.h"

namespace NLMISC {
class CBitmap;
}

namespace NL3D {

/**
 * The repeated lines of the pictures of the landscape tiles.
 *
 * The landscape maps a tile of the ground from the middle of the first pixel of its picture to the middle of the
 * last one, so the last line of a picture of 128 pixels lies on the first line of the next tile: both must hold the
 * same pixels, and the picture repeats every 127 pixels. A 256 picture covers two tiles by two and is mapped as
 * four 128 pictures: its last line is its first one, and its two middle lines are equal as well. The same goes for
 * the columns.
 *
 * A picture is authored without these lines, at 127 pixels a side for one tile and 254 for two by two, or at these
 * sizes times a power of two. The build adds the repeated lines, as bands as wide as the scale of the picture:
 * the first band again at the end, and in a 256 the band before the middle again after it. The mipmaps down to
 * the plain size keep the rule by themselves.
 *
 * A side of 254 or more is both a tile at a larger scale and a 256 at a smaller one: the kind of a picture comes
 * from the tile bank.
 */
class CTileBands
{
public:
	/// What a picture covers: one tile of the landscape, or two by two
	enum TKind
	{
		Tile128 = 0,
		Tile256
	};

	/** What a picture of this size is for a tile of this kind.
	 * \param scale the pixels of the picture per pixel of the plain size, a power of two
	 * \param withBands false for a picture as it is authored (127 or 254 times the scale), true for one with its
	 * repeated lines (128 or 256 times the scale)
	 * \return false for any other size, the picture is not square or the scale no power of two */
	static bool getLayout(TKind kind, uint width, uint height, uint &scale, bool &withBands);

	/// The side of a picture with its bands
	static uint getSizeWithBands(TKind kind, uint scale) { return (kind == Tile256 ? 256 : 128) * scale; }
	/// The side of a picture as it is authored
	static uint getSizeWithoutBands(TKind kind, uint scale) { return (kind == Tile256 ? 254 : 127) * scale; }

	/** Adds the bands to a picture as it is authored. The bitmap is RGBA and has the authored size of this kind and
	 * scale; only its first level is kept. */
	static void addBands(NLMISC::CBitmap &bitmap, TKind kind, uint scale);

	/** Brings the picture of a tile to its plain size with bands, 128 or 256 pixels a side, as the checks of the tile
	 * bank take it: adds the bands to a picture as it is authored, and reduces a larger picture, each pixel the mean
	 * of the pixels it covers. The bitmap is RGBA; only its first level is kept.
	 * \return false when the picture has none of the sizes of a tile of this kind, it is left as it is then */
	static bool makePlain(NLMISC::CBitmap &bitmap, TKind kind);

	/** In a picture with bands of this side, the first line that holds the same pixels as this line (the line itself
	 * for most lines). Goes for columns as well.
	 * \param band the width of the bands, the scale of the picture */
	static uint getFirstEqualLine(TKind kind, uint size, uint band, uint line);

	/** Sets the pixels that the bands make equal to their mean, in one level of a square RGBA bitmap with bands (four
	 * pixels are equal where two bands cross). For a picture that was authored with its repeated lines, where they may
	 * differ.
	 * \param band the width of the bands, the scale of the picture
	 * \return the number of pixels that changed */
	static uint averageBands(NLMISC::CBitmap &bitmap, TKind kind, uint band, uint level = 0);

	/** Looks where the two middle bands of a 256 cross: the four pixels in the middle of a picture of 256, four blocks
	 * of scale by scale pixels in a larger one. The first level of the bitmap is read, RGBA or DXTC.
	 * \param equal true when the pixels that the bands make equal are equal: the middle lines are doubled
	 * \return false when the bitmap is not a picture of a 256 with bands, equal is not set then */
	static bool isMiddleDoubled(const NLMISC::CBitmap &bitmap, bool &equal);
};

} // NL3D

#endif // NL_TILE_BANDS_H

/* End of tile_bands.h */
