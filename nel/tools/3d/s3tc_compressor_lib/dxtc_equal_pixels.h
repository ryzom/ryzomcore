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

#ifndef NL_DXTC_EQUAL_PIXELS_H
#define NL_DXTC_EQUAL_PIXELS_H

#include "nel/misc/types_nl.h"

#include <vector>

/**
 * Makes pixels that are equal in a picture equal in its DXTC compression too.
 *
 * DXTC stores blocks of four by four pixels, each with two end colours of its own and, per pixel, the choice of one of
 * the four colours between them. Two equal pixels in two blocks come out different, as each block chose its end
 * colours for its own sixteen pixels. This pass takes the blocks that hold pixels which must be equal, compresses each
 * such set of blocks again as a whole, with one pair of end colours for all its pixels (and one pair of end alphas in
 * DXTC5), and writes them to each block. Equal pixels then find the same colours to choose from and choose the same.
 *
 * The blocks the pass does not touch stay as the compressor wrote them, and so do sets whose pixels are stored equal
 * already (a flat colour, or whole blocks that are equal). Equal means stored the same way, the same end colours and
 * the same choice among them: decoders round the colours between the end colours differently.
 *
 * Pixels may have to come out equal in several pictures that are compressed one by one: the lines on which the
 * variations of a landscape tile meet each other. A set of blocks then takes its end colours from pixels that all
 * these pictures have (IEndColorSource) and from nothing else, so each picture arrives at the same end colours by
 * itself; the other pixels of its blocks choose among the colours these give.
 */
struct CDxtcEqualPixels
{
	/// Tells which pixels the end colours of a block are made from
	class IEndColorSource
	{
	public:
		virtual ~IEndColorSource() { }
		/** \param pixels the pixels (y*width+x) the end colours of this block are made from; their order does not
		 * matter. The blocks of a set give the same pixels.
		 * \return false for a block whose set takes its end colours from all its own pixels */
		virtual bool getEndColorPixels(uint blockX, uint blockY, std::vector<uint32> &pixels) const = 0;
	};

	/// What the pass did to one level
	struct CStats
	{
		CStats()
		    : Sets(0)
		    , SetsCompressed(0)
		    , Blocks(0)
		    , SetsFromSource(0)
		    , UnequalBefore(0)
		    , UnequalAfter(0)
		    , SquareErrorBefore(0)
		    , SquareErrorAfter(0)
		    , Pixels(0)
		{
		}

		/// Sets of blocks that hold pixels which must be equal
		uint Sets;
		/// Sets that were compressed again, and the blocks in them
		uint SetsCompressed;
		uint Blocks;
		/// Of these, the sets whose end colours come from the pixels of an IEndColorSource
		uint SetsFromSource;
		/// Pixels that were not stored as the first pixel they must equal, before and after (after: 0)
		uint UnequalBefore;
		uint UnequalAfter;
		/// Sum of the squares of the differences with the source over the red, green and blue of the pixels of the sets
		/// that were compressed again, before and after, and the number of these pixels
		double SquareErrorBefore;
		double SquareErrorAfter;
		uint Pixels;
	};

	/**
	 * \param blocks the compressed level, changed in place
	 * \param algo DXT1, DXT3 or DXT5 of s3tc_compressor.h; DXT1 blocks are written without transparent pixels
	 * \param rgba the pixels the level was compressed from, four bytes each
	 * \param width, height the size of the level, multiples of four
	 * \param firstEqualPixel for each pixel (y*width+x), the first pixel that must come out equal to it, or itself;
	 * these pixels are equal in rgba
	 * \param endColorSource the pixels the end colours of some sets are made from, or NULL. Such a set is always
	 * compressed again.
	 */
	static void process(uint8 *blocks, uint algo, const uint8 *rgba, uint width, uint height, const std::vector<uint32> &firstEqualPixel, const IEndColorSource *endColorSource, CStats &stats);

	/// Uncompresses a level of DXT1, DXT3 or DXT5 into rgba (width*height*4 bytes)
	static void decode(const uint8 *blocks, uint algo, uint width, uint height, std::vector<uint8> &rgba);
};

#endif // NL_DXTC_EQUAL_PIXELS_H

/* End of dxtc_equal_pixels.h */
