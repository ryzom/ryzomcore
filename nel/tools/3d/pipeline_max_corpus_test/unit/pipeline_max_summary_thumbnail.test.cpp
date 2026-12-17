/**
 * \file pipeline_max_summary_thumbnail.test.cpp
 * \brief The thumbnail of the summary information of a .max file (summary_thumbnail.h)
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The files of the library's test folders: the thumbnail the modelling program wrote, read and
 * written again with its own pixels, gives the same bytes (the form is the program's, byte for
 * byte), and so are those of the files of the graphics folder when NEL_GRAPHICS_DIR names it; a
 * picture of another size takes its place and every other property stays; a stream without
 * a thumbnail gets one; an empty stream gets one of its own; what is no property set is refused.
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

#include <gtest/gtest.h>

#include <nel/misc/types_nl.h>
#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>

#include <cstdlib>
#include <iostream>
#include <map>
#include <string>
#include <vector>

#include "../../pipeline_max/storage_ole.h"
#include "../../pipeline_max/summary_thumbnail.h"

using namespace PIPELINE::MAX;

namespace {

typedef std::vector<uint8> TBytes;

uint32 get32(const TBytes &b, size_t at)
{
	return (uint32)b[at] | ((uint32)b[at + 1] << 8) | ((uint32)b[at + 2] << 16) | ((uint32)b[at + 3] << 24);
}

TBytes summaryOf(const std::string &path)
{
	TBytes s;
	CStorageOleIn in;
	EXPECT_TRUE(in.open(path)) << path;
	EXPECT_TRUE(in.readStream("\05SummaryInformation", s)) << path;
	return s;
}

// A picture of a gradient that differs at every pixel from its neighbours
TBytes gradient(uint width, uint height, uint seed)
{
	TBytes rgb((size_t)width * height * 3);
	for (uint y = 0; y < height; ++y)
		for (uint x = 0; x < width; ++x)
		{
			uint8 *p = &rgb[((size_t)y * width + x) * 3];
			p[0] = (uint8)(x * 2 + seed);
			p[1] = (uint8)(y * 2 + seed * 3);
			p[2] = (uint8)(x + y + seed * 7);
		}
	return rgb;
}

// The values of the properties of the first section of a property set, by id (each from its offset to the next
// offset or the end of the section, as stored)
std::map<uint32, TBytes> propertiesOf(const TBytes &d)
{
	std::map<uint32, TBytes> props;
	const uint32 sec = get32(d, 28 + 16);
	const uint32 size = get32(d, sec);
	const uint32 count = get32(d, sec + 4);
	std::map<uint32, uint32> offsets; // offset -> id
	for (uint32 i = 0; i < count; ++i)
		offsets[get32(d, sec + 12 + i * 8)] = get32(d, sec + 8 + i * 8);
	for (std::map<uint32, uint32>::const_iterator it = offsets.begin(); it != offsets.end(); ++it)
	{
		std::map<uint32, uint32>::const_iterator next = it;
		++next;
		const uint32 end = next == offsets.end() ? size : next->first;
		props[it->second] = TBytes(d.begin() + sec + it->first, d.begin() + sec + end);
	}
	return props;
}

// Where the size of the thumbnail value is in the stream (the first section's property 17)
size_t thumbnailSizeAt(const TBytes &d)
{
	const uint32 sec = get32(d, 28 + 16);
	const uint32 count = get32(d, sec + 4);
	for (uint32 i = 0; i < count; ++i)
		if (get32(d, sec + 8 + i * 8) == 17)
			return sec + get32(d, sec + 12 + i * 8) + 4;
	return 0;
}

} /* anonymous namespace */

// The thumbnails the program wrote into the test files: written again with their own pixels, the same bytes
TEST(SummaryThumbnail, TheProgramsThumbnailWrittenAgainIsTheSameBytes)
{
	const char *files[] = { PIPELINE_MAX_TEST_SCENE, PIPELINE_MAX_TEST_KEYED_50 };
	for (size_t f = 0; f < sizeof(files) / sizeof(files[0]); ++f)
	{
		const TBytes original = summaryOf(files[f]);
		uint width = 0, height = 0;
		TBytes rgb;
		std::string why;
		ASSERT_TRUE(summaryThumbnailPixels(original, width, height, rgb, why)) << files[f] << ": " << why;
		EXPECT_EQ(width, 128u);
		EXPECT_EQ(height, 84u);
		TBytes again = original;
		ASSERT_TRUE(setSummaryThumbnail(again, width, height, rgb, why)) << why;
		EXPECT_TRUE(again == original) << files[f];
	}
}

// A thumbnail whose size counts its own type and size (as most files of the graphics repository have it) reads as the
// same picture, and is written again in the program's form
TEST(SummaryThumbnail, AThumbnailWhoseSizeCountsItsOwnHeaderIsRead)
{
	const TBytes original = summaryOf(PIPELINE_MAX_TEST_SCENE);
	const size_t at = thumbnailSizeAt(original);
	ASSERT_NE(at, 0u);
	TBytes counted = original;
	const uint32 cb = get32(original, at) + 8;
	for (int i = 0; i < 4; ++i)
		counted[at + i] = (uint8)(cb >> (8 * i));
	uint width = 0, height = 0, w = 0, h = 0;
	TBytes rgb, back;
	std::string why;
	ASSERT_TRUE(summaryThumbnailPixels(original, width, height, rgb, why)) << why;
	ASSERT_TRUE(summaryThumbnailPixels(counted, w, h, back, why)) << why;
	EXPECT_EQ(w, width);
	EXPECT_EQ(h, height);
	EXPECT_TRUE(back == rgb);
	ASSERT_TRUE(setSummaryThumbnail(counted, w, h, back, why)) << why;
	EXPECT_TRUE(counted == original);
}

// The same of every file of the graphics folder that has a thumbnail in that form, of whatever size: the same bytes, or,
// for a size that counted its own header, the same bytes but that size
TEST(SummaryThumbnailCorpus, TheProgramsThumbnailsWrittenAgainAreTheSameBytes)
{
	const char *graphics = getenv("NEL_GRAPHICS_DIR");
	if (!graphics || !*graphics)
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the files of the corpus are needed";
	std::vector<std::string> files;
	NLMISC::CPath::getPathContent(graphics, true, false, true, files);
	std::map<std::string, uint> sizes;
	uint same = 0, counted = 0, without = 0, other = 0;
	std::vector<std::string> differ;
	for (size_t i = 0; i < files.size(); ++i)
	{
		if (NLMISC::toLowerAscii(NLMISC::CFile::getExtension(files[i])) != "max") continue;
		PIPELINE::MAX::CStorageOleIn in;
		TBytes summary;
		if (!in.open(files[i]) || !in.readStream("\05SummaryInformation", summary))
		{
			++without;
			continue;
		}
		uint width = 0, height = 0;
		TBytes rgb;
		std::string why;
		if (!summaryThumbnailPixels(summary, width, height, rgb, why))
		{
			if (why.find("no thumbnail") != std::string::npos) ++without;
			else
			{
				++other;
				++sizes["other form: " + why];
			}
			continue;
		}
		TBytes again = summary;
		if (!setSummaryThumbnail(again, width, height, rgb, why))
		{
			differ.push_back(files[i] + " (" + why + ")");
			continue;
		}
		++sizes[NLMISC::toString("%ux%u", width, height)];
		if (again == summary)
		{
			++same;
			continue;
		}
		// the size that counted the 8 bytes of the type and the size, written as the program counts it
		TBytes programs = summary;
		const size_t at = thumbnailSizeAt(summary);
		const uint32 cb = get32(summary, at) - 8;
		for (int b = 0; b < 4; ++b)
			programs[at + b] = (uint8)(cb >> (8 * b));
		if (again == programs) ++counted;
		else differ.push_back(files[i]);
	}
	std::cout << same << " thumbnails written again with the same bytes, " << counted << " with the same bytes but their size, which counted its own header, "
	          << differ.size() << " otherwise, " << other << " of another form, " << without << " files without one" << std::endl;
	for (std::map<std::string, uint>::const_iterator it = sizes.begin(); it != sizes.end(); ++it)
		std::cout << "  " << it->first << ": " << it->second << std::endl;
	EXPECT_GT(same, 0u);
	EXPECT_EQ(other, 0u);
	for (size_t i = 0; i < differ.size() && i < 10; ++i)
		ADD_FAILURE() << differ[i] << ": its thumbnail written again gives other bytes";
}

// A picture of another size in its place: it reads back as given, every other property and section stays, a
// second write gives the same bytes, and the old picture written back gives the stream as it was
TEST(SummaryThumbnail, APictureOfAnotherSizeTakesThePlaceOfTheOldOne)
{
	const TBytes original = summaryOf(PIPELINE_MAX_TEST_SCENE);
	uint width = 0, height = 0;
	TBytes old;
	std::string why;
	ASSERT_TRUE(summaryThumbnailPixels(original, width, height, old, why)) << why;
	const TBytes rgb = gradient(DefaultThumbnailWidth, DefaultThumbnailHeight, 5);
	TBytes summary = original;
	ASSERT_TRUE(setSummaryThumbnail(summary, DefaultThumbnailWidth, DefaultThumbnailHeight, rgb, why)) << why;
	uint w = 0, h = 0;
	TBytes back;
	ASSERT_TRUE(summaryThumbnailPixels(summary, w, h, back, why)) << why;
	EXPECT_EQ(w, 128u);
	EXPECT_EQ(h, 115u);
	EXPECT_TRUE(back == rgb);
	std::map<uint32, TBytes> was = propertiesOf(original), now = propertiesOf(summary);
	ASSERT_EQ(was.size(), now.size());
	ASSERT_TRUE(was.count(17) && now.count(17));
	was.erase(17);
	now.erase(17);
	EXPECT_TRUE(was == now);
	TBytes twice = summary;
	ASSERT_TRUE(setSummaryThumbnail(twice, DefaultThumbnailWidth, DefaultThumbnailHeight, rgb, why)) << why;
	EXPECT_TRUE(twice == summary);
	ASSERT_TRUE(setSummaryThumbnail(summary, width, height, old, why)) << why;
	EXPECT_TRUE(summary == original);
}

// A stream without a thumbnail (the sample of the cluster viewer) gets one, its other properties as they were
TEST(SummaryThumbnail, AStreamWithoutAThumbnailGetsOne)
{
	const TBytes original = summaryOf(PIPELINE_MAX_TEST_SAMPLE);
	uint width = 0, height = 0;
	std::string why;
	ASSERT_FALSE(summaryThumbnailSize(original, width, height, why));
	EXPECT_NE(why.find("no thumbnail"), std::string::npos) << why;
	const TBytes rgb = gradient(DefaultThumbnailWidth, DefaultThumbnailHeight, 9);
	TBytes summary = original;
	ASSERT_TRUE(setSummaryThumbnail(summary, DefaultThumbnailWidth, DefaultThumbnailHeight, rgb, why)) << why;
	TBytes back;
	ASSERT_TRUE(summaryThumbnailPixels(summary, width, height, back, why)) << why;
	EXPECT_EQ(width, 128u);
	EXPECT_EQ(height, 115u);
	EXPECT_TRUE(back == rgb);
	std::map<uint32, TBytes> was = propertiesOf(original), now = propertiesOf(summary);
	ASSERT_EQ(now.size(), was.size() + 1);
	now.erase(17);
	EXPECT_TRUE(was == now);
	// the value is the one the program writes for that picture: the same as written in place of another
	TBytes replaced = summaryOf(PIPELINE_MAX_TEST_SCENE);
	ASSERT_TRUE(setSummaryThumbnail(replaced, DefaultThumbnailWidth, DefaultThumbnailHeight, rgb, why)) << why;
	const TBytes added = propertiesOf(summary)[17];
	TBytes inPlace = propertiesOf(replaced)[17];
	EXPECT_TRUE(added == inPlace);
}

// An empty stream gets one of its own: the code page and the thumbnail
TEST(SummaryThumbnail, AnEmptyStreamGetsOneOfItsOwn)
{
	TBytes summary;
	const TBytes rgb = gradient(DefaultThumbnailWidth, DefaultThumbnailHeight, 1);
	std::string why;
	ASSERT_TRUE(setSummaryThumbnail(summary, DefaultThumbnailWidth, DefaultThumbnailHeight, rgb, why)) << why;
	uint width = 0, height = 0;
	TBytes back;
	ASSERT_TRUE(summaryThumbnailPixels(summary, width, height, back, why)) << why;
	EXPECT_TRUE(back == rgb);
	const std::map<uint32, TBytes> props = propertiesOf(summary);
	ASSERT_EQ(props.size(), 2u);
	ASSERT_TRUE(props.count(1));
	EXPECT_EQ(get32(props.find(1)->second, 4) & 0xFFFF, 1200u);
}

// What is no property set, and a picture of the wrong size, are refused; the stream stays as it was
TEST(SummaryThumbnail, WhatCannotBeWrittenIsRefused)
{
	const TBytes rgb = gradient(4, 4, 0);
	std::string why;
	TBytes junk(40, 0x11);
	TBytes summary = junk;
	EXPECT_FALSE(setSummaryThumbnail(summary, 4, 4, rgb, why));
	EXPECT_NE(why.find("not a property set"), std::string::npos) << why;
	EXPECT_TRUE(summary == junk);
	const TBytes original = summaryOf(PIPELINE_MAX_TEST_SCENE);
	summary = original;
	EXPECT_FALSE(setSummaryThumbnail(summary, 5, 4, rgb, why));
	EXPECT_TRUE(summary == original);
	EXPECT_FALSE(setSummaryThumbnail(summary, 0, 0, TBytes(), why));
	EXPECT_TRUE(summary == original);
}

/* end of file */
