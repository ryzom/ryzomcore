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

#include <cstring>
#include <string>
#include <vector>

#include <nel/misc/types_nl.h>
#include <nel/misc/system_random.h>

TEST(CUTMiscSystemRandom, nothingAskedIsGiven)
{
	uint8 byte = 0x5A;
	std::string error;
	EXPECT_TRUE(NLMISC::readSystemRandom(&byte, 0, error)) << error;
	EXPECT_EQ(0x5A, byte);
}

TEST(CUTMiscSystemRandom, everyByteValueComes)
{
	// 16 KiB lacks one of the 256 byte values with a chance under 2^-80, unless the source is broken
	std::vector<uint8> bytes(16384, 0);
	std::string error;
	ASSERT_TRUE(NLMISC::readSystemRandom(&bytes[0], (uint)bytes.size(), error)) << error;
	EXPECT_TRUE(error.empty());
	bool seen[256];
	memset(seen, 0, sizeof(seen));
	for (size_t i = 0; i < bytes.size(); ++i)
		seen[bytes[i]] = true;
	for (uint value = 0; value < 256; ++value)
		EXPECT_TRUE(seen[value]) << "the byte value " << value << " never came";
}

TEST(CUTMiscSystemRandom, theBufferIsFilledToItsEnd)
{
	// an odd size, and the last 16 bytes are all left as they were with a chance of 2^-128
	std::vector<uint8> bytes(4099, 0);
	std::string error;
	ASSERT_TRUE(NLMISC::readSystemRandom(&bytes[0], (uint)bytes.size(), error)) << error;
	bool changed = false;
	for (size_t i = bytes.size() - 16; i < bytes.size(); ++i)
		changed = changed || bytes[i] != 0;
	EXPECT_TRUE(changed);
}

TEST(CUTMiscSystemRandom, twoReadsDiffer)
{
	uint8 first[32];
	uint8 second[32];
	std::string error;
	ASSERT_TRUE(NLMISC::readSystemRandom(first, (uint)sizeof(first), error)) << error;
	ASSERT_TRUE(NLMISC::readSystemRandom(second, (uint)sizeof(second), error)) << error;
	EXPECT_NE(0, memcmp(first, second, sizeof(first)));
}
