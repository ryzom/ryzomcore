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

#include <nel/misc/types_nl.h>
#include <nel/misc/common.h>

#include <nel/net/login_cookie.h>

// the web pages and old clients read the text of a cookie as %08X|%08X|%08X: address hash, key, user id
TEST(CUTNetLoginCookie, theTextKeepsItsFormat)
{
	NLNET::CLoginCookie cookie(0x0000ABCD, 0x2A);
	ASSERT_TRUE(cookie.isValid());
	std::string text = cookie.setToString();
	ASSERT_EQ(26u, text.size());
	EXPECT_EQ("0000ABCD|", text.substr(0, 9));
	EXPECT_EQ(NLMISC::toString("%08X", cookie.getUserKey()), text.substr(9, 8));
	EXPECT_EQ("|0000002A", text.substr(17));

	NLNET::CLoginCookie read;
	read.setFromString(text);
	ASSERT_TRUE(read.isValid());
	EXPECT_TRUE(read == cookie);
}

TEST(CUTNetLoginCookie, everyBitOfTheKeyVaries)
{
	// the cookies of one user at one address: a bit of the key is the same in all 64 with a chance of 2^-63
	uint32 anySet = 0;
	uint32 anyClear = 0;
	for (uint i = 0; i < 64; ++i)
	{
		NLNET::CLoginCookie cookie(0x12345678, 42);
		ASSERT_TRUE(cookie.isValid());
		anySet |= cookie.getUserKey();
		anyClear |= ~cookie.getUserKey();
	}
	EXPECT_EQ(0xFFFFFFFFu, anySet);
	EXPECT_EQ(0xFFFFFFFFu, anyClear);
}

TEST(CUTNetLoginCookie, generateKeyGivesAKey)
{
	uint32 key = 0;
	std::string error;
	EXPECT_TRUE(NLNET::CLoginCookie::generateKey(key, error)) << error;
	EXPECT_TRUE(error.empty());
}
