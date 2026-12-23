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

#include <gtest/gtest.h>

#include <string>

#include <nel/misc/bitmap.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>
#include <nel/3d/tile_bands.h>
#include <nel/3d/texture_tile.h>
#include <nel/3d/tessellation.h>

using NL3D::CTileBands;
using NLMISC::CBitmap;
using NLMISC::CRGBA;

namespace {

// A picture in which every pixel is told from every other
CBitmap makePicture(uint size, uint seed = 0)
{
	CBitmap bitmap;
	bitmap.resize(size, size, CBitmap::RGBA);
	CRGBA *pixels = (CRGBA *)&bitmap.getPixels(0)[0];
	for (uint y = 0; y < size; ++y)
	{
		for (uint x = 0; x < size; ++x)
			pixels[y * size + x].set((uint8)(x & 0xff), (uint8)(y & 0xff), (uint8)(((x >> 8) | ((y >> 8) << 2) | (seed << 4)) & 0xff), 255);
	}
	return bitmap;
}

CRGBA pixel(const CBitmap &bitmap, uint x, uint y)
{
	return ((const CRGBA *)&bitmap.getPixels(0)[0])[y * bitmap.getWidth() + x];
}

// The lines and columns that the landscape lays on each other hold the same pixels
void expectBands(const CBitmap &bitmap, CTileBands::TKind kind, uint scale)
{
	const uint size = bitmap.getWidth();
	ASSERT_EQ(size, CTileBands::getSizeWithBands(kind, scale));
	ASSERT_EQ(bitmap.getHeight(), size);
	for (uint i = 0; i < size; ++i)
	{
		for (uint b = 0; b < scale; ++b)
		{
			// the first band again at the end
			ASSERT_EQ(pixel(bitmap, i, b), pixel(bitmap, i, size - scale + b)) << "column " << i << " line " << b;
			ASSERT_EQ(pixel(bitmap, b, i), pixel(bitmap, size - scale + b, i)) << "line " << i << " column " << b;
			if (kind == CTileBands::Tile256)
			{
				// the band before the middle again after it
				ASSERT_EQ(pixel(bitmap, i, size / 2 - scale + b), pixel(bitmap, i, size / 2 + b)) << "column " << i << " line " << b;
				ASSERT_EQ(pixel(bitmap, size / 2 - scale + b, i), pixel(bitmap, size / 2 + b, i)) << "line " << i << " column " << b;
			}
		}
	}
}

std::string scratchFile(const char *name)
{
	const std::string dir = NEL_UNIT_SCRATCH "tile_bands/";
	NLMISC::CFile::createDirectoryTree(dir);
	return dir + name;
}

void writePicture(const CBitmap &bitmap, const std::string &fileName)
{
	NLMISC::COFile file;
	ASSERT_TRUE(file.open(fileName));
	CBitmap copy = bitmap;
	ASSERT_TRUE(copy.writePNG(file, 32));
}

} // namespace

TEST(CUT3DTileBands, layoutBySize)
{
	uint scale = 0;
	bool withBands = false;
	ASSERT_TRUE(CTileBands::getLayout(CTileBands::Tile128, 127, 127, scale, withBands));
	EXPECT_EQ(scale, 1u);
	EXPECT_FALSE(withBands);
	ASSERT_TRUE(CTileBands::getLayout(CTileBands::Tile128, 128, 128, scale, withBands));
	EXPECT_EQ(scale, 1u);
	EXPECT_TRUE(withBands);
	// 254 is a 128 at twice the size, and a 256 at the plain size
	ASSERT_TRUE(CTileBands::getLayout(CTileBands::Tile128, 254, 254, scale, withBands));
	EXPECT_EQ(scale, 2u);
	EXPECT_FALSE(withBands);
	ASSERT_TRUE(CTileBands::getLayout(CTileBands::Tile256, 254, 254, scale, withBands));
	EXPECT_EQ(scale, 1u);
	EXPECT_FALSE(withBands);
	ASSERT_TRUE(CTileBands::getLayout(CTileBands::Tile256, 1016, 1016, scale, withBands));
	EXPECT_EQ(scale, 4u);
	EXPECT_FALSE(withBands);
	ASSERT_TRUE(CTileBands::getLayout(CTileBands::Tile256, 1024, 1024, scale, withBands));
	EXPECT_EQ(scale, 4u);
	EXPECT_TRUE(withBands);

	// no tile: smaller than the plain size, not square, a scale that is no power of two
	EXPECT_FALSE(CTileBands::getLayout(CTileBands::Tile128, 64, 64, scale, withBands));
	EXPECT_FALSE(CTileBands::getLayout(CTileBands::Tile256, 128, 128, scale, withBands));
	EXPECT_FALSE(CTileBands::getLayout(CTileBands::Tile128, 127, 128, scale, withBands));
	EXPECT_FALSE(CTileBands::getLayout(CTileBands::Tile128, 381, 381, scale, withBands));
	EXPECT_FALSE(CTileBands::getLayout(CTileBands::Tile128, 0, 0, scale, withBands));
}

TEST(CUT3DTileBands, addBandsTo128)
{
	const CBitmap source = makePicture(127);
	CBitmap bitmap = source;
	CTileBands::addBands(bitmap, CTileBands::Tile128, 1);
	expectBands(bitmap, CTileBands::Tile128, 1);
	// the authored pixels stay where they are
	for (uint y = 0; y < 127; ++y)
	{
		for (uint x = 0; x < 127; ++x)
			ASSERT_EQ(pixel(bitmap, x, y), pixel(source, x, y));
	}
}

TEST(CUT3DTileBands, addBandsTo256)
{
	const CBitmap source = makePicture(254);
	CBitmap bitmap = source;
	CTileBands::addBands(bitmap, CTileBands::Tile256, 1);
	expectBands(bitmap, CTileBands::Tile256, 1);
	// each quarter is the picture of a 128: 127 authored lines and the line the next quarter starts with
	EXPECT_EQ(pixel(bitmap, 0, 0), pixel(source, 0, 0));
	EXPECT_EQ(pixel(bitmap, 127, 127), pixel(source, 127, 127));
	EXPECT_EQ(pixel(bitmap, 128, 128), pixel(source, 127, 127));
	EXPECT_EQ(pixel(bitmap, 129, 129), pixel(source, 128, 128));
	EXPECT_EQ(pixel(bitmap, 254, 254), pixel(source, 253, 253));
	EXPECT_EQ(pixel(bitmap, 255, 255), pixel(source, 0, 0));
}

TEST(CUT3DTileBands, addBandsAtLargerScales)
{
	CBitmap bitmap = makePicture(127 * 4);
	CTileBands::addBands(bitmap, CTileBands::Tile128, 4);
	expectBands(bitmap, CTileBands::Tile128, 4);

	bitmap = makePicture(254 * 2);
	CTileBands::addBands(bitmap, CTileBands::Tile256, 2);
	expectBands(bitmap, CTileBands::Tile256, 2);

	// the mipmaps keep the bands down to the plain size
	bitmap.buildMipMaps();
	CBitmap level;
	level.resize(256, 256, CBitmap::RGBA);
	level.getPixels(0) = bitmap.getPixels(1);
	expectBands(level, CTileBands::Tile256, 1);
}

TEST(CUT3DTileBands, firstEqualLine)
{
	// 128: the last line is the first one
	EXPECT_EQ(CTileBands::getFirstEqualLine(CTileBands::Tile128, 128, 1, 0), 0u);
	EXPECT_EQ(CTileBands::getFirstEqualLine(CTileBands::Tile128, 128, 1, 126), 126u);
	EXPECT_EQ(CTileBands::getFirstEqualLine(CTileBands::Tile128, 128, 1, 127), 0u);
	// 256: the last line is the first one, and line 128 is line 127
	EXPECT_EQ(CTileBands::getFirstEqualLine(CTileBands::Tile256, 256, 1, 127), 127u);
	EXPECT_EQ(CTileBands::getFirstEqualLine(CTileBands::Tile256, 256, 1, 128), 127u);
	EXPECT_EQ(CTileBands::getFirstEqualLine(CTileBands::Tile256, 256, 1, 129), 129u);
	EXPECT_EQ(CTileBands::getFirstEqualLine(CTileBands::Tile256, 256, 1, 255), 0u);
	// at four times the size the bands are four lines wide
	EXPECT_EQ(CTileBands::getFirstEqualLine(CTileBands::Tile256, 1024, 4, 512), 508u);
	EXPECT_EQ(CTileBands::getFirstEqualLine(CTileBands::Tile256, 1024, 4, 515), 511u);
	EXPECT_EQ(CTileBands::getFirstEqualLine(CTileBands::Tile256, 1024, 4, 516), 516u);
	EXPECT_EQ(CTileBands::getFirstEqualLine(CTileBands::Tile256, 1024, 4, 1021), 1u);
}

TEST(CUT3DTileBands, averageBands)
{
	// a picture authored with its repeated lines, which differ
	CBitmap bitmap = makePicture(256);
	EXPECT_GT(CTileBands::averageBands(bitmap, CTileBands::Tile256, 1), 0u);
	expectBands(bitmap, CTileBands::Tile256, 1);
	// the mean of the two lines: columns 10 of lines 127 and 128 held green 127 and 128
	EXPECT_EQ(pixel(bitmap, 10, 127).G, 128);
	EXPECT_EQ(pixel(bitmap, 10, 128).G, 128);
	// where the bands cross, four pixels are equal
	EXPECT_EQ(pixel(bitmap, 0, 0), pixel(bitmap, 255, 255));
	EXPECT_EQ(pixel(bitmap, 127, 127), pixel(bitmap, 128, 128));
	EXPECT_EQ(pixel(bitmap, 127, 0), pixel(bitmap, 128, 255));
	// nothing is left to change
	EXPECT_EQ(CTileBands::averageBands(bitmap, CTileBands::Tile256, 1), 0u);

	// a picture whose repeated lines are equal already stays as it is
	CBitmap banded = makePicture(127);
	CTileBands::addBands(banded, CTileBands::Tile128, 1);
	EXPECT_EQ(CTileBands::averageBands(banded, CTileBands::Tile128, 1), 0u);
}

TEST(CUT3DTileBands, middleDoubled)
{
	bool equal = false;

	CBitmap banded = makePicture(254);
	CTileBands::addBands(banded, CTileBands::Tile256, 1);
	ASSERT_TRUE(CTileBands::isMiddleDoubled(banded, equal));
	EXPECT_TRUE(equal);

	// a 256 as it was made before: its two middle lines differ
	const CBitmap before = makePicture(256);
	ASSERT_TRUE(CTileBands::isMiddleDoubled(before, equal));
	EXPECT_FALSE(equal);

	// larger: four blocks of scale by scale pixels
	CBitmap large = makePicture(254 * 4);
	CTileBands::addBands(large, CTileBands::Tile256, 4);
	ASSERT_TRUE(CTileBands::isMiddleDoubled(large, equal));
	EXPECT_TRUE(equal);
	((CRGBA *)&large.getPixels(0)[0])[515 * 1024 + 515].R ^= 1;
	ASSERT_TRUE(CTileBands::isMiddleDoubled(large, equal));
	EXPECT_FALSE(equal);

	// no picture of a 256
	EXPECT_FALSE(CTileBands::isMiddleDoubled(makePicture(128), equal));
	EXPECT_FALSE(CTileBands::isMiddleDoubled(makePicture(254), equal));
}

TEST(CUT3DTileBands, makePlain)
{
	// authored at twice the size
	CBitmap bitmap = makePicture(254 * 2);
	ASSERT_TRUE(CTileBands::makePlain(bitmap, CTileBands::Tile256));
	expectBands(bitmap, CTileBands::Tile256, 1);

	// authored at the plain size
	bitmap = makePicture(127);
	ASSERT_TRUE(CTileBands::makePlain(bitmap, CTileBands::Tile128));
	expectBands(bitmap, CTileBands::Tile128, 1);

	// with its bands at the plain size: as it is
	const CBitmap plain = makePicture(128);
	bitmap = plain;
	ASSERT_TRUE(CTileBands::makePlain(bitmap, CTileBands::Tile128));
	EXPECT_EQ(bitmap.getWidth(), 128u);
	EXPECT_EQ(pixel(bitmap, 127, 127), pixel(plain, 127, 127));

	// no size of a tile: left as it is
	bitmap = makePicture(64);
	EXPECT_FALSE(CTileBands::makePlain(bitmap, CTileBands::Tile128));
	EXPECT_EQ(bitmap.getWidth(), 64u);
}

TEST(CUT3DTileBands, lastTilesDecideTheMapping)
{
	NLMISC::CSmartPtr<NL3D::CTile256Layout> layout = new NL3D::CTile256Layout;
	// no tile loaded: mapped the right way
	EXPECT_FALSE(layout->isOldMapping());
	layout->tileLoaded(true);
	EXPECT_FALSE(layout->isOldMapping());
	// one tile without its middle doubled
	layout->tileLoaded(false);
	EXPECT_TRUE(layout->isOldMapping());
	// it decides until twelve tiles were loaded after it
	for (uint i = 0; i < NL3D::CTile256Layout::NumTiles - 1; ++i)
	{
		layout->tileLoaded(true);
		EXPECT_TRUE(layout->isOldMapping()) << i;
	}
	layout->tileLoaded(true);
	EXPECT_FALSE(layout->isOldMapping());
	// another tile bank starts over
	layout->tileLoaded(false);
	EXPECT_TRUE(layout->isOldMapping());
	layout->reset();
	EXPECT_FALSE(layout->isOldMapping());
}

TEST(CUT3DTileBands, textureOfAnAuthoredTile)
{
	// a 256 as it is authored gets its repeated lines when it is read, and tells that its middle is doubled
	const std::string authored = scratchFile("authored_254.png");
	writePicture(makePicture(254), authored);
	NLMISC::CSmartPtr<NL3D::CTile256Layout> layout = new NL3D::CTile256Layout;
	NLMISC::CSmartPtr<NL3D::CTextureTile> texture = new NL3D::CTextureTile(authored, CTileBands::Tile256, layout);
	texture->generate();
	EXPECT_EQ(texture->getWidth(), 256u);
	EXPECT_EQ(texture->getHeight(), 256u);
	expectBands(*texture, CTileBands::Tile256, 1);
	EXPECT_FALSE(layout->isOldMapping());

	// a 128 as it is authored
	const std::string authored128 = scratchFile("authored_127.png");
	writePicture(makePicture(127), authored128);
	NLMISC::CSmartPtr<NL3D::CTextureTile> texture128 = new NL3D::CTextureTile(authored128, CTileBands::Tile128, nullptr);
	texture128->generate();
	EXPECT_EQ(texture128->getWidth(), 128u);
	expectBands(*texture128, CTileBands::Tile128, 1);

	// a 256 made before the rule is read as it is, and asks for the mapping it was made for
	const std::string before = scratchFile("before_256.png");
	writePicture(makePicture(256), before);
	NLMISC::CSmartPtr<NL3D::CTextureTile> textureBefore = new NL3D::CTextureTile(before, CTileBands::Tile256, layout);
	textureBefore->generate();
	EXPECT_EQ(textureBefore->getWidth(), 256u);
	EXPECT_EQ(pixel(*textureBefore, 128, 128), pixel(makePicture(256), 128, 128));
	EXPECT_TRUE(layout->isOldMapping());

	// the tile is loaded once more from the texture that is there: it tells again
	layout->reset();
	EXPECT_FALSE(layout->isOldMapping());
	textureBefore->tileLoadedAgain();
	EXPECT_TRUE(layout->isOldMapping());
}

namespace {

// Where a corner of a tile lies in its picture, in pixels of a picture of this size
NLMISC::CUV tilePixel(float cornerU, float cornerV, uint8 orient, bool is256, uint8 uvOff, bool oldMapping256, float size)
{
	NLMISC::CUV uv(cornerU, cornerV);
	NL3D::CTessFace::computeTileUvRGBA(orient, is256, uvOff, oldMapping256, NLMISC::CVector(0, 0, 1), uv);
	uv.U *= size;
	uv.V *= size;
	return uv;
}

} // namespace

TEST(CUT3DTileBands, uvOfA128)
{
	// from the middle of the first pixel to the middle of the last one
	NLMISC::CUV uv = tilePixel(0, 0, 0, false, 0, false, 128);
	EXPECT_NEAR(uv.U, 0.5f, 1e-3f);
	EXPECT_NEAR(uv.V, 0.5f, 1e-3f);
	uv = tilePixel(1, 1, 0, false, 0, false, 128);
	EXPECT_NEAR(uv.U, 127.5f, 1e-3f);
	EXPECT_NEAR(uv.V, 127.5f, 1e-3f);
	// turned once: the corner at 0, 0 shows the pixels at the end of the first line
	uv = tilePixel(0, 0, 1, false, 0, false, 128);
	EXPECT_NEAR(uv.U, 127.5f, 1e-3f);
	EXPECT_NEAR(uv.V, 0.5f, 1e-3f);
	// a picture at four times the size: the same place, half a band inside
	uv = tilePixel(0, 0, 0, false, 0, false, 512);
	EXPECT_NEAR(uv.U, 2.0f, 1e-3f);
	uv = tilePixel(1, 1, 0, false, 0, false, 512);
	EXPECT_NEAR(uv.U, 510.0f, 1e-3f);
}

TEST(CUT3DTileBands, uvOfA256)
{
	// each quarter as a 128: the first one from pixel 0 to pixel 127
	NLMISC::CUV uv = tilePixel(0, 0, 0, true, 0, false, 256);
	EXPECT_NEAR(uv.U, 0.5f, 1e-3f);
	EXPECT_NEAR(uv.V, 0.5f, 1e-3f);
	uv = tilePixel(1, 1, 0, true, 0, false, 256);
	EXPECT_NEAR(uv.U, 127.5f, 1e-3f);
	EXPECT_NEAR(uv.V, 127.5f, 1e-3f);
	// the quarter beside it from pixel 128, which holds the same as pixel 127, to pixel 255
	uv = tilePixel(0, 0, 0, true, 3, false, 256);
	EXPECT_NEAR(uv.U, 128.5f, 1e-3f);
	EXPECT_NEAR(uv.V, 0.5f, 1e-3f);
	uv = tilePixel(1, 1, 0, true, 3, false, 256);
	EXPECT_NEAR(uv.U, 255.5f, 1e-3f);
	EXPECT_NEAR(uv.V, 127.5f, 1e-3f);
	// the quarter under the first one
	uv = tilePixel(0, 0, 0, true, 1, false, 256);
	EXPECT_NEAR(uv.U, 0.5f, 1e-3f);
	EXPECT_NEAR(uv.V, 128.5f, 1e-3f);
	// and the last one
	uv = tilePixel(1, 1, 0, true, 2, false, 256);
	EXPECT_NEAR(uv.U, 255.5f, 1e-3f);
	EXPECT_NEAR(uv.V, 255.5f, 1e-3f);
}

TEST(CUT3DTileBands, uvOfA256MappedAsBefore)
{
	// the whole picture from the middle of its first pixel to the middle of its last one: the quarters meet
	// between pixels 127 and 128
	NLMISC::CUV uv = tilePixel(0, 0, 0, true, 0, true, 256);
	EXPECT_NEAR(uv.U, 0.5f, 1e-3f);
	uv = tilePixel(1, 1, 0, true, 0, true, 256);
	EXPECT_NEAR(uv.U, 128.0f, 1e-3f);
	EXPECT_NEAR(uv.V, 128.0f, 1e-3f);
	uv = tilePixel(0, 0, 0, true, 3, true, 256);
	EXPECT_NEAR(uv.U, 128.0f, 1e-3f);
	uv = tilePixel(1, 1, 0, true, 2, true, 256);
	EXPECT_NEAR(uv.U, 255.5f, 1e-3f);
	EXPECT_NEAR(uv.V, 255.5f, 1e-3f);
	// a 128 does not change with it
	uv = tilePixel(1, 1, 0, false, 0, true, 128);
	EXPECT_NEAR(uv.U, 127.5f, 1e-3f);
}
