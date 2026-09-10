// NeL - MMORPG Framework <https://wiki.ryzom.dev/>
// Copyright (C) 2026 by authors
// SPDX-License-Identifier: AGPL-3.0-or-later

#include <gtest/gtest.h>
#include <nel/misc/bitmap.h>
#include <nel/misc/mem_stream.h>

using namespace NLMISC;

namespace {
void header(CMemStream &s, uint32 w, uint32 h, uint32 pitch, uint32 levels = 1)
{
	uint32 magic = DDS_HEADER;
	uint32 words[31] = {0};
	words[0] = 124; words[1] = 0x100f | (levels > 1 ? 0x20000 : 0);
	words[2] = h; words[3] = w; words[4] = pitch; words[6] = levels;
	words[18] = 32; words[19] = 0x40; words[21] = 16;
	words[22] = 0xf800; words[23] = 0x07e0; words[24] = 0x001f;
	words[26] = 0x1000 | (levels > 1 ? 0x400008 : 0);
	s.serial(magic);
	for (uint i = 0; i < 31; ++i) s.serial(words[i]);
}
}

TEST(MiscBitmapRGB565, EveryPackedCodeSurvivesLoadAndWrite)
{
	CMemStream source;
	header(source, 256, 256, 512);
	for (uint32 i = 0; i < 65536; ++i) { uint16 v = uint16(i); source.serial(v); }
	source.invert();
	CBitmap image;
	ASSERT_EQ(16, image.load(source));
	ASSERT_EQ(CBitmap::RGBA, image.PixelFormat);
	const CObjectVector<uint8> &pixels = image.getPixels();
	for (uint32 i = 0; i < 65536; ++i)
	{
		ASSERT_EQ(((i >> 11) * 255 + 15) / 31, pixels[i * 4]);
		ASSERT_EQ((((i >> 5) & 63) * 255 + 31) / 63, pixels[i * 4 + 1]);
		ASSERT_EQ(((i & 31) * 255 + 15) / 31, pixels[i * 4 + 2]);
		ASSERT_EQ(255, pixels[i * 4 + 3]);
	}
	CMemStream output;
	ASSERT_TRUE(image.writeDDSRGB565(output));
	ASSERT_EQ(source.length(), output.length());
	EXPECT_EQ(0, memcmp(source.buffer(), output.buffer(), source.length()));
}

TEST(MiscBitmapRGB565, PaddedRowsAndSizeProbe)
{
	CMemStream source;
	header(source, 1, 2, 4);
	uint16 red = 0xf800, blue = 0x001f, padding = 0xaaaa;
	source.serial(red); source.serial(padding); source.serial(blue); source.serial(padding);
	source.invert();
	uint32 w, h;
	CBitmap::loadSize(source, w, h);
	EXPECT_EQ(1u, w); EXPECT_EQ(2u, h);
	CBitmap image;
	ASSERT_EQ(16, image.load(source));
	EXPECT_EQ(255, image.getPixels()[0]);
	EXPECT_EQ(0, image.getPixels()[2]);
	EXPECT_EQ(0, image.getPixels()[4]);
	EXPECT_EQ(255, image.getPixels()[6]);
}

TEST(MiscBitmapRGB565, MipSkipAndOnePixelTail)
{
	CMemStream source;
	header(source, 4, 2, 8, 3);
	for (uint i = 0; i < 8; ++i) { uint16 v = 0xf800; source.serial(v); }
	for (uint i = 0; i < 2; ++i) { uint16 v = 0x07e0; source.serial(v); }
	uint16 blue = 0x001f; source.serial(blue);
	source.invert();
	CBitmap image;
	ASSERT_EQ(16, image.load(source, 1));
	EXPECT_EQ(2u, image.getWidth()); EXPECT_EQ(1u, image.getHeight());
	ASSERT_EQ(2u, image.getMipMapCount());
	EXPECT_EQ(255, image.getPixels()[1]);
	EXPECT_EQ(255, image.getPixels(1)[2]);
	CMemStream output;
	ASSERT_TRUE(image.writeDDSRGB565(output));
	output.invert();
	CBitmap last;
	ASSERT_EQ(16, last.load(output, 99));
	EXPECT_EQ(1u, last.getWidth()); EXPECT_EQ(1u, last.getMipMapCount());
	EXPECT_EQ(255, last.getPixels()[2]);
}

TEST(MiscBitmapRGB565, RejectsMalformedInput)
{
	{ CMemStream s; uint32 magic = DDS_HEADER, size = 4; s.serial(magic); s.serial(size);
	  s.invert(); CBitmap b; EXPECT_THROW(b.load(s), EStream); }
	{ CMemStream s; header(s, 2, 1, 2); s.invert(); CBitmap b; EXPECT_THROW(b.load(s), EStream); }
	{ CMemStream s; header(s, 0, 1, 0); s.invert(); CBitmap b; EXPECT_THROW(b.load(s), EStream); }
	{ CMemStream s; header(s, 1, 1, 2, 17); s.invert(); CBitmap b; EXPECT_THROW(b.load(s), EStream); }
	{ CMemStream s; header(s, 1, 1, 2); s.invert(); CBitmap b; EXPECT_THROW(b.load(s), EStream); }
}
