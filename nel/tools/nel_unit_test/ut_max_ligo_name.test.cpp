/**
 * \file ut_max_ligo_name.test.cpp
 * \brief The names of the ligo bricks (LIGONAME, pipeline_max_export_common/ligo_name.h): which file names the ligo
 * export takes as a brick, of which kind, and the parts the names of its zones are made of.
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

#include <string>
#include <vector>

#include "../3d/pipeline_max_export_common/ligo_name.h"

namespace {

std::vector<std::string> parts(const char *a, const char *b, const char *c = NULL, const char *d = NULL)
{
	std::vector<std::string> p;
	p.push_back(a);
	p.push_back(b);
	if (c) p.push_back(c);
	if (d) p.push_back(d);
	return p;
}

} /* anonymous namespace */

// The three forms of a brick, each with the count of parts of its form, and their parts
TEST(CUTMaxLigoName, TheThreeFormsOfABrick)
{
	std::vector<std::string> p;
	EXPECT_EQ(LIGONAME::Material, LIGONAME::brickOf("zonematerial-bassin-ilot_croix", &p));
	EXPECT_EQ(parts("zonematerial", "bassin", "ilot_croix"), p);
	EXPECT_EQ(LIGONAME::Transition, LIGONAME::brickOf("zonetransition-a-b-3", &p));
	EXPECT_EQ(parts("zonetransition", "a", "b", "3"), p);
	EXPECT_EQ(LIGONAME::Special, LIGONAME::brickOf("zonespecial-portal", &p));
	EXPECT_EQ(parts("zonespecial", "portal"), p);
	EXPECT_TRUE(LIGONAME::isBrickName("zonespecial-portal"));
}

// The export script's split (filterString) drops the empty parts between two dashes, and its comparison of the first word
// ignores the letter case (the == of the script language): such a name is a brick, its parts as written but the empty ones
TEST(CUTMaxLigoName, TheSplitAndTheWordAreTheExportScripts)
{
	std::vector<std::string> p;
	EXPECT_EQ(LIGONAME::Material, LIGONAME::brickOf("ZoneMaterial-Bassin-Ilot", &p));
	EXPECT_EQ(parts("ZoneMaterial", "Bassin", "Ilot"), p);
	EXPECT_EQ(LIGONAME::Material, LIGONAME::brickOf("zonematerial--a-b", &p));
	EXPECT_EQ(parts("zonematerial", "a", "b"), p);
	EXPECT_EQ(LIGONAME::Special, LIGONAME::brickOf("-ZONESPECIAL-a-", &p));
	EXPECT_EQ(parts("ZONESPECIAL", "a"), p);
	EXPECT_EQ(LIGONAME::Transition, LIGONAME::brickOf("zoneTransition-a--b-3", &p));
	EXPECT_EQ(parts("zoneTransition", "a", "b", "3"), p);
	EXPECT_EQ(LIGONAME::NotABrick, LIGONAME::brickOf("zonematerial-a--"));
	LIGONAME::split("--", p);
	EXPECT_TRUE(p.empty());
}

// Another count of parts than the form's, or another first word, is no brick: the export passes the file over
TEST(CUTMaxLigoName, AnotherCountOrWordIsNoBrick)
{
	const char *names[] = { "zonematerial-jungle-jungle-2", "zonematerial-a", "zonetransition-a-b", "zonespecial-a-b", "zone-a-b",
		"material-a-b", "zonematerial", "" };
	for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
	{
		EXPECT_EQ(LIGONAME::NotABrick, LIGONAME::brickOf(names[i])) << names[i];
		EXPECT_FALSE(LIGONAME::isBrickName(names[i])) << names[i];
	}
}

/* end of file */
