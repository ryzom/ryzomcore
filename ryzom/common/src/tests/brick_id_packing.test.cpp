// Ryzom - MMORPG Framework <http://dev.ryzom.com/projects/ryzom/>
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

// Brick sheet ids in 16 bits and two of them in a 32-bit value (game_share/brick_id_packing.h), and that the 16-bit
// id is the one a phrase is sent with (CSPhraseCom::serial).

#include <gtest/gtest.h>

#include "nel/misc/types_nl.h"
#include "nel/misc/bit_mem_stream.h"
#include "nel/misc/debug.h"
#include "nel/misc/displayer.h"
#include "nel/misc/sheet_id.h"

#include <vector>

#include "game_share/brick_id_packing.h"
#include "game_share/sphrase_com.h"

using namespace NLMISC;
using namespace BRICK_ID_PACKING;

namespace /* anonymous */ {

/// Counts the warnings logged while it lives
class CWarningCounter : public IDisplayer
{
public:
	CWarningCounter()
	    : IDisplayer("brick_id_packing_test_warnings")
	    , Count(0)
	{
		INelContext::getInstance().getWarningLog()->addDisplayer(this);
	}

	~CWarningCounter() override
	{
		INelContext::getInstance().getWarningLog()->removeDisplayer(this);
	}

	uint Count;

protected:
	void doDisplay(const CLog::TDisplayInfo & /* args */, const char * /* message */) override
	{
		++Count;
	}
};

/// The .sbrick sheet of a short id
CSheetId brick(uint32 shortId)
{
	CSheetId sheet;
	sheet.buildSheetId(shortId, sbrickSheetType());
	return sheet;
}

} /* anonymous namespace */

TEST(BrickIdPacking, Id16)
{
	CWarningCounter warnings;

	// No brick is 0, the brick of short id n is n + 1
	EXPECT_EQ(0, (int)toBrickId16(CSheetId()));
	EXPECT_EQ(0, (int)toBrickId16(CSheetId::Unknown));
	EXPECT_EQ(1, (int)toBrickId16(brick(0)));
	EXPECT_EQ(2, (int)toBrickId16(brick(1)));
	EXPECT_EQ(65535, (int)toBrickId16(brick(65534)));
	EXPECT_EQ(0u, warnings.Count);

	EXPECT_TRUE(CSheetId::Unknown == fromBrickId16(0, sbrickSheetType()));
	EXPECT_TRUE(brick(0) == fromBrickId16(1, sbrickSheetType()));
	EXPECT_TRUE(brick(1) == fromBrickId16(2, sbrickSheetType()));
	EXPECT_TRUE(brick(65534) == fromBrickId16(65535, sbrickSheetType()));

	// A short id that does not fit is no brick, with one warning for each
	EXPECT_EQ(0, (int)toBrickId16(brick(65535)));
	EXPECT_EQ(1u, warnings.Count);
	EXPECT_EQ(0, (int)toBrickId16(brick(0x123456)));
	EXPECT_EQ(2u, warnings.Count);
}

TEST(BrickIdPacking, PackAndBack)
{
	CWarningCounter warnings;
	ASSERT_EQ(6u, MaxEnchantIconBricks);
	ASSERT_EQ(3u, NbEnchantIconValues);

	// Six bricks: the first of each two is in the low half
	CSheetId six[MaxEnchantIconBricks] = { brick(0), brick(1), brick(2), brick(3), brick(4), brick(65534) };
	uint32 values[NbEnchantIconValues] = { 0xDEADBEEF, 0xDEADBEEF, 0xDEADBEEF };
	packBricks(six, MaxEnchantIconBricks, values, NbEnchantIconValues);
	EXPECT_EQ(0x00020001u, values[0]);
	EXPECT_EQ(0x00040003u, values[1]);
	EXPECT_EQ(0xFFFF0005u, values[2]);
	CSheetId back[MaxEnchantIconBricks];
	unpackBricks(values, NbEnchantIconValues, back, sbrickSheetType());
	for (uint i = 0; i != MaxEnchantIconBricks; ++i)
		EXPECT_TRUE(six[i] == back[i]) << "brick " << i;
	unpackBricks(values, NbEnchantIconValues, back);
	for (uint i = 0; i != MaxEnchantIconBricks; ++i)
		EXPECT_TRUE(six[i] == back[i]) << "brick " << i;

	// Three bricks: the rest is no brick, and a value without brick is 0
	values[0] = values[1] = values[2] = 0xDEADBEEF;
	packBricks(six, 3, values, NbEnchantIconValues);
	EXPECT_EQ(0x00020001u, values[0]);
	EXPECT_EQ(0x00000003u, values[1]);
	EXPECT_EQ(0u, values[2]);
	unpackBricks(values, NbEnchantIconValues, back, sbrickSheetType());
	for (uint i = 0; i != MaxEnchantIconBricks; ++i)
		EXPECT_TRUE((i < 3 ? six[i] : CSheetId::Unknown) == back[i]) << "brick " << i;

	// No brick at all
	values[0] = values[1] = values[2] = 0xDEADBEEF;
	packBricks(nullptr, 0, values, NbEnchantIconValues);
	EXPECT_EQ(0u, values[0]);
	EXPECT_EQ(0u, values[1]);
	EXPECT_EQ(0u, values[2]);
	unpackBricks(values, NbEnchantIconValues, back, sbrickSheetType());
	for (uint i = 0; i != MaxEnchantIconBricks; ++i)
		EXPECT_TRUE(CSheetId::Unknown == back[i]) << "brick " << i;

	// No brick between two bricks keeps its place
	CSheetId withHole[3] = { brick(10), CSheetId(), brick(12) };
	packBricks(withHole, 3, values, NbEnchantIconValues);
	EXPECT_EQ(0x0000000Bu, values[0]);
	EXPECT_EQ(0x0000000Du, values[1]);
	EXPECT_EQ(0u, values[2]);
	EXPECT_EQ(0u, warnings.Count);

	// A brick that does not fit 16 bits is no brick, with one warning, and the others are packed
	CSheetId withLarge[3] = { brick(20), brick(70000), brick(22) };
	packBricks(withLarge, 3, values, NbEnchantIconValues);
	EXPECT_EQ(0x00000015u, values[0]);
	EXPECT_EQ(0x00000017u, values[1]);
	EXPECT_EQ(0u, values[2]);
	EXPECT_EQ(1u, warnings.Count);

	// More bricks than the values hold: the first ones are packed, with one warning
	CSheetId seven[7] = { brick(0), brick(1), brick(2), brick(3), brick(4), brick(65534), brick(6) };
	packBricks(seven, 7, values, NbEnchantIconValues);
	EXPECT_EQ(0x00020001u, values[0]);
	EXPECT_EQ(0x00040003u, values[1]);
	EXPECT_EQ(0xFFFF0005u, values[2]);
	EXPECT_EQ(2u, warnings.Count);
}

// The 16-bit id is the one of the list of bricks of a phrase on the wire
TEST(BrickIdPacking, SameIdAsPhrase)
{
	CSPhraseCom phrase;
	phrase.Bricks.push_back(brick(0));
	phrase.Bricks.push_back(CSheetId());
	phrase.Bricks.push_back(brick(1234));
	phrase.Bricks.push_back(brick(65534));

	CBitMemStream out;
	out.serial(phrase);
	CBitMemStream in(true);
	in.fill(out.buffer(), out.length());
	std::string name;
	in.serial(name);
	std::vector<uint16> ids;
	in.serialCont(ids);
	ASSERT_EQ(phrase.Bricks.size(), ids.size());
	for (uint i = 0; i != ids.size(); ++i)
	{
		EXPECT_EQ(ids[i], toBrickId16(phrase.Bricks[i])) << "brick " << i;
		EXPECT_TRUE(phrase.Bricks[i] == fromBrickId16(ids[i], sbrickSheetType())) << "brick " << i;
	}
}

/* end of file */
