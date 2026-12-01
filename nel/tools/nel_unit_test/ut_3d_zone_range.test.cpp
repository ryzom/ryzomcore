/**
 * \file ut_3d_zone_range.test.cpp
 * \brief The range of zones the zone tools work on (zone_lib): the coordinates of the first and the last zone
 * named, put in order on each axis, so that a range given from its last corner holds the same zones.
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

#include <gtest/gtest.h>

#include <nel/misc/types_nl.h>
#include <nel/misc/app_context.h>

#include <string>

#include "../3d/zone_lib/zone_utility.h"

namespace {

NLMISC::CApplicationContext s_Context;

struct CZoneRange
{
	uint16 FirstX, FirstY, LastX, LastY;
};

/// The ordered range between two zones named as the tools take them
CZoneRange rangeOf(const char *first, const char *last)
{
	CZoneRange r;
	EXPECT_TRUE(getZoneCoordByName(first, r.FirstX, r.FirstY)) << first;
	EXPECT_TRUE(getZoneCoordByName(last, r.LastX, r.LastY)) << last;
	orderZoneRange(r.FirstX, r.FirstY, r.LastX, r.LastY);
	return r;
}

void expectRange(const CZoneRange &r, uint16 firstX, uint16 firstY, uint16 lastX, uint16 lastY)
{
	EXPECT_EQ(firstX, r.FirstX);
	EXPECT_EQ(firstY, r.FirstY);
	EXPECT_EQ(lastX, r.LastX);
	EXPECT_EQ(lastY, r.LastY);
}

} // namespace

TEST(CUTZoneRange, TheCornersInOrderStayAsTheyAre)
{
	// the letters give X (aa is 0), the number Y
	expectRange(rangeOf("1_aa", "3_ac"), 0, 1, 2, 3);
	// a region of the pipeline's continents: 62_ad to 70_aj
	expectRange(rangeOf("62_ad", "70_aj"), 3, 62, 9, 70);
	// one zone
	expectRange(rangeOf("2_ab", "2_ab"), 1, 2, 1, 2);
}

TEST(CUTZoneRange, TheCornersGivenTheOtherWayHoldTheSameZones)
{
	// both axes, X alone, Y alone: the nine zones from 1_aa to 3_ac every time
	const char *const pairs[][2] = { { "3_ac", "1_aa" }, { "1_ac", "3_aa" }, { "3_aa", "1_ac" } };
	for (size_t i = 0; i < sizeof(pairs) / sizeof(pairs[0]); ++i)
	{
		SCOPED_TRACE(std::string(pairs[i][0]) + " to " + pairs[i][1]);
		const CZoneRange r = rangeOf(pairs[i][0], pairs[i][1]);
		expectRange(r, 0, 1, 2, 3);
		EXPECT_EQ(9, (r.LastX - r.FirstX + 1) * (r.LastY - r.FirstY + 1));
	}
}

/* end of file */
