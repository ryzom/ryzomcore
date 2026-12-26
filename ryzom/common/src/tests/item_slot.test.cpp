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

// The inventory slot as the server sends it to the client (INVENTORIES::CItemSlot, game_share/inventories.h): what
// is written is read back, and the exact bits of fixed slots, which are the format of this build. A change of the
// property list, of a property size, of the write rule or of a slot index size fails the pinned tests: the format is
// part of the client-server protocol, and a client and a server that disagree on it cannot read each other.
//
// A build with RYZOM_FORGE has more properties and other sizes, so its pinned values are its own.

#include <gtest/gtest.h>

#include "nel/misc/types_nl.h"
#include "nel/misc/bit_mem_stream.h"

#include <cstdio>
#include <string>

#include "game_share/inventories.h"

using namespace NLMISC;
using namespace INVENTORIES;

namespace /* anonymous */ {

/// What a stream holds, as hexadecimal digits (the last byte is padded with zero bits)
std::string hex(const CBitMemStream &bms)
{
	std::string s;
	const uint8 *buffer = bms.buffer();
	for (uint32 i = 0; i < bms.length(); ++i)
	{
		char byte[4];
		snprintf(byte, sizeof(byte), "%02x", (uint)buffer[i]);
		s += byte;
	}
	return s;
}

/// A stream to read what another one wrote
void readerOf(const CBitMemStream &written, CBitMemStream &reader)
{
	nlassert(reader.isReading());
	reader.fill(written.buffer(), written.length());
}

/// The largest value a property can hold
sint32 maxValue(uint prop)
{
	uint bits = CItemSlot::DataBitSize[prop];
	return (sint32)(bits == 32 ? 0xFFFFFFFFu : ((1u << bits) - 1));
}

void expectSameSlot(const CItemSlot &expected, const CItemSlot &actual)
{
	EXPECT_EQ(expected.getSlotIndex(), actual.getSlotIndex());
	for (uint i = 0; i != NbItemPropId; ++i)
		EXPECT_EQ(expected.getItemProp((TItemPropId)i), actual.getItemProp((TItemPropId)i)) << "property " << CItemSlot::ItemPropStr[i];
}

/// Writes a slot whole, reads it back into a slot that held other values, and gives the size written
template <class TCategory>
uint32 roundTripAll(const CItemSlot &slot)
{
	CBitMemStream out;
	CItemSlot written = slot;
	written.serialAll(out, (const TCategory *)nullptr);
	uint32 bits = (uint32)out.getPosInBit();

	CBitMemStream in(true);
	readerOf(out, in);
	CItemSlot read(~slot.getSlotIndex());
	for (uint i = 0; i != NbItemPropId; ++i)
		read.setItemProp((TItemPropId)i, ~slot.getItemProp((TItemPropId)i));
	read.serialAll(in, (const TCategory *)nullptr);
	EXPECT_EQ(bits, (uint32)in.getPosInBit());
	expectSameSlot(slot, read);
	return bits;
}

/// A slot of a character's bag as it commonly is: an item without name, enchantment or price
CItemSlot typicalSlot()
{
	CItemSlot slot(5);
	slot.setItemProp(Sheet, 0x12345678);
	slot.setItemProp(Quality, 250);
	slot.setItemProp(Quantity, 1);
	slot.setItemProp(UserColor, 3);
	slot.setItemProp(Weight, 1234);
	slot.setItemProp(ItemClass, 2);
	slot.setItemProp(PrerequisitValid, 1);
	slot.setItemProp(ResaleFlag, 1);
#ifdef RYZOM_FORGE
	slot.setItemProp(CreateTime, 0x6789ABCD);
	slot.setItemProp(Serial, 7);
#endif
	return slot;
}

/// A slot with a value in every property
CItemSlot fullSlot()
{
#ifdef RYZOM_FORGE
	CItemSlot slot(9999);
#else
	CItemSlot slot(999);
#endif
	slot.setItemProp(Sheet, (sint32)0x89ABCDEF);
	slot.setItemProp(Quality, 250);
	slot.setItemProp(Quantity, 999);
	slot.setItemProp(UserColor, 5);
	slot.setItemProp(CharacBuffs, 0xA5);
	slot.setItemProp(Locked, 513);
	slot.setItemProp(Access, 2);
	slot.setItemProp(Weight, 0xBEEF);
	slot.setItemProp(NameId, 0x12345678);
	slot.setItemProp(Enchant, 777);
	slot.setItemProp(ItemClass, 5);
#ifdef RYZOM_FORGE
	slot.setItemProp(ItemBestStat, 37);
#else
	slot.setItemProp(ItemBestStat, 21);
#endif
	slot.setItemProp(PrerequisitValid, 1);
	slot.setItemProp(Price, 0x00C0FFEE);
	slot.setItemProp(ResaleFlag, 3);
	slot.setItemProp(Worned, 1);
#ifdef RYZOM_FORGE
	slot.setItemProp(EnchantIcons0, 0x00020001);
	slot.setItemProp(EnchantIcons1, 0x00040003);
	slot.setItemProp(EnchantIcons2, (sint32)0xFFFF0005);
	slot.setItemProp(CreateTime, 0x6789ABCD);
	slot.setItemProp(Serial, 0x00FEDCBA);
#endif
	return slot;
}

// What this build writes. The values without RYZOM_FORGE are the format of the open-source client and server, as
// the code wrote it before RYZOM_FORGE got properties of its own: they change only together with a new client-server
// protocol. The values with RYZOM_FORGE follow from the same write rule over its longer property list, with a slot
// index of 16 bits for a guild slot and a property number of 5 bits.
#ifdef RYZOM_FORGE
const uint32 PinnedTypicalBits = 167;
const char *const PinnedTypical = "01448d159e0fa005e0134b2eb99e26af340000000e";
const uint32 PinnedFullBits = 367;
const char *const PinnedFull = "270f89abcdef3ebe7aa54032fbbc2468acf0c2552c0181ffddc00040002000400037fff800299e26af3401fdb974";
const uint32 PinnedOnePropBits = 31;
const char *const PinnedOneProp = "014e09a4";
#else
const uint32 PinnedTypicalBits = 98;
const char *const PinnedTypical = "01448d159e0fa005e0134b2e80";
const uint32 PinnedFullBits = 195;
const char *const PinnedFull = "f9e26af37bcfaf9ea9500cbeef091a2b3c30955600c0ffeee0";
const uint32 PinnedOnePropBits = 30;
const char *const PinnedOneProp = "015c1348";
#endif

} /* anonymous namespace */

// The tables have an entry for every property: one too few would leave a size of 0 or a name of nullptr at the end
TEST(ItemSlot, PropertyTablesComplete)
{
	for (uint i = 0; i != NbItemPropId; ++i)
	{
		EXPECT_NE(nullptr, CItemSlot::ItemPropStr[i]) << "property " << i;
		EXPECT_GE(CItemSlot::DataBitSize[i], 1u) << "property " << i;
		EXPECT_LE(CItemSlot::DataBitSize[i], 32u) << "property " << i;
	}
	EXPECT_LE((uint)NbItemPropId, 1u << NbBitsForItemPropId);
}

TEST(ItemSlot, ConstructorResets)
{
	CItemSlot byDefault;
	EXPECT_EQ(0u, byDefault.getSlotIndex());
	CItemSlot byIndex(12);
	EXPECT_EQ(12u, byIndex.getSlotIndex());
	for (uint i = 0; i != NbItemPropId; ++i)
	{
		EXPECT_EQ(0, byDefault.getItemProp((TItemPropId)i));
		EXPECT_EQ(0, byIndex.getItemProp((TItemPropId)i));
	}
}

TEST(ItemSlot, SerialAllRoundTrip)
{
	// An empty slot: the four first properties, and the properties of one and two bits, are written plain,
	// every other property is one bit
	uint plainBits = 0;
	for (uint i = 0; i != NbItemPropId; ++i)
		plainBits += (i < 4 || CItemSlot::DataBitSize[i] < 3) ? CItemSlot::DataBitSize[i] : 1;
	EXPECT_EQ(CInventoryCategoryForCharacter::SlotBitSize + plainBits, roundTripAll<CInventoryCategoryForCharacter>(CItemSlot(0)));
	EXPECT_EQ(CInventoryCategoryForGuild::SlotBitSize + plainBits, roundTripAll<CInventoryCategoryForGuild>(CItemSlot(0)));

	roundTripAll<CInventoryCategoryForCharacter>(typicalSlot());
	roundTripAll<CInventoryCategoryForGuild>(typicalSlot());

	// Every property set: the properties of three bits and more cost one bit more than their size
	uint fullBits = 0;
	for (uint i = 0; i != NbItemPropId; ++i)
		fullBits += (i < 4 || CItemSlot::DataBitSize[i] < 3) ? CItemSlot::DataBitSize[i] : 1 + CItemSlot::DataBitSize[i];
	EXPECT_EQ(CInventoryCategoryForGuild::SlotBitSize + fullBits, roundTripAll<CInventoryCategoryForGuild>(fullSlot()));

	// Every property at its largest value, in the last slot of a character inventory
	CItemSlot largest((1u << CInventoryCategoryForCharacter::SlotBitSize) - 1);
	for (uint i = 0; i != NbItemPropId; ++i)
		largest.setItemProp((TItemPropId)i, maxValue(i));
	EXPECT_EQ(CInventoryCategoryForCharacter::SlotBitSize + fullBits, roundTripAll<CInventoryCategoryForCharacter>(largest));
}

TEST(ItemSlot, SerialOnePropRoundTrip)
{
	for (uint i = 0; i != NbItemPropId; ++i)
	{
		for (uint pass = 0; pass != 2; ++pass)
		{
			sint32 value = pass ? maxValue(i) : 0;
			CItemSlot slot(321);
			slot.getOneProp().ItemPropId = (TItemPropId)i;
			slot.getOneProp().ItemPropValue = value;
			CBitMemStream out;
			slot.serialOneProp(out, (const CInventoryCategoryForCharacter *)nullptr);
			EXPECT_EQ(CInventoryCategoryForCharacter::SlotBitSize + NbBitsForItemPropId + CItemSlot::DataBitSize[i], (uint32)out.getPosInBit());

			CBitMemStream in(true);
			readerOf(out, in);
			CItemSlot read;
			read.serialOneProp(in, (const CInventoryCategoryForCharacter *)nullptr);
			EXPECT_EQ(321u, read.getSlotIndex());
			EXPECT_EQ((TItemPropId)i, read.getOneProp().ItemPropId);
			EXPECT_EQ(value, read.getOneProp().ItemPropValue) << "property " << CItemSlot::ItemPropStr[i];
		}
	}
}

TEST(ItemSlot, PinnedFormat)
{
#ifdef RYZOM_FORGE
	EXPECT_EQ(1, (int)CItemSlot::getVersion());
	EXPECT_EQ(21, (int)NbItemPropId);
	EXPECT_EQ(5u, NbBitsForItemPropId);
	EXPECT_EQ(16, (int)CInventoryCategoryForGuild::SlotBitSize);
#else
	EXPECT_EQ(0, (int)CItemSlot::getVersion());
	EXPECT_EQ(16, (int)NbItemPropId);
	EXPECT_EQ(4u, NbBitsForItemPropId);
	EXPECT_EQ(10, (int)CInventoryCategoryForGuild::SlotBitSize);
#endif
	EXPECT_EQ(10, (int)CInventoryCategoryForCharacter::SlotBitSize);

	{
		CBitMemStream out;
		CItemSlot slot = typicalSlot();
		slot.serialAll(out, (const CInventoryCategoryForCharacter *)nullptr);
		EXPECT_EQ(PinnedTypicalBits, (uint32)out.getPosInBit());
		EXPECT_EQ(std::string(PinnedTypical), hex(out));
	}
	{
		CBitMemStream out;
		CItemSlot slot = fullSlot();
		slot.serialAll(out, (const CInventoryCategoryForGuild *)nullptr);
		EXPECT_EQ(PinnedFullBits, (uint32)out.getPosInBit());
		EXPECT_EQ(std::string(PinnedFull), hex(out));
	}
	{
		// One property of a slot: the slot index, the property number, the value
		CBitMemStream out;
		CItemSlot slot(5);
		slot.getOneProp().ItemPropId = Weight;
		slot.getOneProp().ItemPropValue = 1234;
		slot.serialOneProp(out, (const CInventoryCategoryForCharacter *)nullptr);
		EXPECT_EQ(PinnedOnePropBits, (uint32)out.getPosInBit());
		EXPECT_EQ(std::string(PinnedOneProp), hex(out));
	}
}

#ifdef RYZOM_FORGE
// The property number field holds more numbers than there are properties. The size of the value of a number that is
// no property is unknown, so the reader stops with an exception that the reader of the inventory message catches
// (updateInventoryFromStream, client net_manager.cpp). Without RYZOM_FORGE the sixteen properties fill the four bits
// and there is no such number.
TEST(ItemSlot, OnePropNumberOutOfRange)
{
	for (uint32 number = NbItemPropId; number != (1u << NbBitsForItemPropId); ++number)
	{
		CBitMemStream out;
		uint32 slotIndex = 5;
		out.serial(slotIndex, CInventoryCategoryForCharacter::SlotBitSize);
		uint32 n = number;
		out.serial(n, NbBitsForItemPropId);
		uint32 value = 0x12345678;
		out.serial(value, 32);

		CBitMemStream in(true);
		readerOf(out, in);
		CItemSlot read;
		EXPECT_THROW(read.serialOneProp(in, (const CInventoryCategoryForCharacter *)nullptr), EInvalidDataStream) << "property number " << number;
	}

	// The last property is read
	CBitMemStream out;
	uint32 slotIndex = 5;
	out.serial(slotIndex, CInventoryCategoryForCharacter::SlotBitSize);
	uint32 n = NbItemPropId - 1;
	out.serial(n, NbBitsForItemPropId);
	uint32 value = 0x12345678;
	out.serial(value, CItemSlot::DataBitSize[NbItemPropId - 1]);
	CBitMemStream in(true);
	readerOf(out, in);
	CItemSlot read;
	EXPECT_NO_THROW(read.serialOneProp(in, (const CInventoryCategoryForCharacter *)nullptr));
	EXPECT_EQ(0x12345678, read.getOneProp().ItemPropValue);
}
#endif

/* end of file */
