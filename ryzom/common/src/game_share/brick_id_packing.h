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

#ifndef RY_BRICK_ID_PACKING_H
#define RY_BRICK_ID_PACKING_H

#include "nel/misc/types_nl.h"
#include "nel/misc/debug.h"
#include "nel/misc/sheet_id.h"

/**
 * Brick sheet ids in 16 bits, and two of them in one 32-bit value.
 *
 * The 16-bit id of a brick is the one CSPhraseCom::serial() sends: 0 for no brick, else the short id of the
 * .sbrick sheet plus 1. A 32-bit value holds two of them, the first in its low half, so a list of bricks fits
 * database leaves of 32 bits, and a value of 0 is two times no brick.
 *
 * The bricks drawn on the icon of an enchanted item go from the server to the client this way, in the slot
 * properties ENCHANT_ICONS0 to ENCHANT_ICONS2 that a build with RYZOM_FORGE has (inventories.h).
 */
namespace BRICK_ID_PACKING
{
	/// The number of bricks one 32-bit value holds
	const uint BricksPerValue = 2;

	/// The most bricks of an enchantment that are drawn on the icon of an item, and the 32-bit values they take
	const uint MaxEnchantIconBricks = 6;
	const uint NbEnchantIconValues = MaxEnchantIconBricks / BricksPerValue;

	/// The sheet type of the .sbrick sheets (CSheetId must know the sheets)
	inline uint32 sbrickSheetType()
	{
		static uint32 s_SbrickType = NLMISC::CSheetId::typeFromFileExtension("sbrick");
		return s_SbrickType;
	}

	/// The 16-bit id of a brick. A brick whose short id does not fit is not sent: 0, with a warning.
	inline uint16 toBrickId16(const NLMISC::CSheetId &brick)
	{
		if (brick.asInt() == 0)
			return 0;
		uint32 shortId = brick.getShortId();
		if (shortId >= 65535)
		{
			nlwarning("Brick sheet %u has the short id %u, which does not fit the 16 bits a brick is sent in (65534 at most): it is sent as no brick. The .sbrick sheets need lower ids in sheet_id.bin",
			    brick.asInt(), shortId);
			return 0;
		}
		return (uint16)(shortId + 1);
	}

	/// The brick of a 16-bit id; sbrickType is the sheet type of the .sbrick sheets
	inline NLMISC::CSheetId fromBrickId16(uint16 id, uint32 sbrickType)
	{
		NLMISC::CSheetId brick;
		if (id != 0)
			brick.buildSheetId((uint32)id - 1, sbrickType);
		return brick;
	}

	/** Packs bricks into 32-bit values, two bricks in each, the first of the two in the low half.
	 * \param bricks the bricks, nbBricks of them; a CSheetId of 0 is no brick
	 * \param values receives nbValues values; those past the last brick are 0
	 * More than nbValues * BricksPerValue bricks do not fit: the rest is left out, with a warning.
	 */
	inline void packBricks(const NLMISC::CSheetId *bricks, uint nbBricks, uint32 *values, uint nbValues)
	{
		for (uint i = 0; i != nbValues; ++i)
			values[i] = 0;
		if (nbBricks > nbValues * BricksPerValue)
		{
			nlwarning("%u bricks to pack into %u values of %u bricks: the last %u are left out", nbBricks, nbValues, BricksPerValue, nbBricks - nbValues * BricksPerValue);
			nbBricks = nbValues * BricksPerValue;
		}
		for (uint i = 0; i != nbBricks; ++i)
			values[i / BricksPerValue] |= (uint32)toBrickId16(bricks[i]) << (16 * (i % BricksPerValue));
	}

	/** Unpacks the bricks of 32-bit values.
	 * \param values the values, nbValues of them
	 * \param bricks receives nbValues * BricksPerValue bricks; a CSheetId of 0 where there is no brick
	 * \param sbrickType the sheet type of the .sbrick sheets
	 */
	inline void unpackBricks(const uint32 *values, uint nbValues, NLMISC::CSheetId *bricks, uint32 sbrickType)
	{
		for (uint i = 0; i != nbValues * BricksPerValue; ++i)
			bricks[i] = fromBrickId16((uint16)(values[i / BricksPerValue] >> (16 * (i % BricksPerValue))), sbrickType);
	}

	/// Unpacks the bricks of 32-bit values, for a program whose CSheetId knows the sheets
	inline void unpackBricks(const uint32 *values, uint nbValues, NLMISC::CSheetId *bricks)
	{
		unpackBricks(values, nbValues, bricks, sbrickSheetType());
	}

} // namespace BRICK_ID_PACKING

#endif // RY_BRICK_ID_PACKING_H

/* End of brick_id_packing.h */
