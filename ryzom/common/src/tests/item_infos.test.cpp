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

// The item info the server sends on demand (CItemInfos, game_share/item_infos.h, message ITEM_INFO:SET): what is
// written is read back, and the size of the slot id and of an item info without content, which are part of the
// client-server protocol. A build with RYZOM_FORGE has a wider slot id and a pet number.

#include <gtest/gtest.h>

#include "nel/misc/types_nl.h"
#include "nel/misc/bit_mem_stream.h"
#include "nel/misc/sheet_id.h"

#include <string>

#include "game_share/inventories.h"
#include "game_share/item_infos.h"

using namespace NLMISC;

namespace /* anonymous */ {

/// An item info with a value of its own in every member
CItemInfos filledInfos()
{
	CItemInfos infos;
	infos.slotId = (CItemInfos::TSlotId)((INVENTORIES::player_room << CItemInfos::SlotIdIndexBitSize) | CItemInfos::SlotIdIndexBitMask);
	infos.versionInfo = 0xABCD;
	infos.Hp = 101;
	infos.HpMax = 102;
	infos.CreatorName = 103;
	infos.CurrentDamage = 104;
	infos.MaxDamage = 105;
	infos.HitRate = 1.5f;
	infos.SapLoadCurrent = 106;
	infos.SapLoadMax = 107;
	infos.Range = 2.5f;
	infos.ParryModifier = -108;
	infos.DodgeModifier = -109;
	infos.AdversaryParryModifier = -110;
	infos.AdversaryDodgeModifier = -111;
	infos.ProtectionFactor = 0.25f;
	infos.MaxSlashingProtection = 112;
	infos.MaxBluntProtection = 113;
	infos.MaxPiercingProtection = 114;
	for (uint i = 0; i < CItemInfos::MaxMagicProtectionByJewel; ++i)
	{
		infos.MagicProtection[i] = (PROTECTION_TYPE::TProtectionType)(PROTECTION_TYPE::Cold + i);
		infos.MagicProtectionFactor[i] = 120 + i;
	}
	infos.DesertMagicResistance = 130;
	infos.ForestMagicResistance = 131;
	infos.LacustreMagicResistance = 132;
	infos.JungleMagicResistance = 133;
	infos.PrimaryRootMagicResistance = 134;
	infos.HpBuff = -140;
	infos.SapBuff = 141;
	infos.StaBuff = -142;
	infos.FocusBuff = 143;
	infos.RequiredSkill = SKILLS::SF;
	infos.RequiredSkillLevel = 150;
	infos.RequiredSkill2 = SKILLS::SFM;
	infos.RequiredSkillLevel2 = 151;
	infos.RequiredCharac = CHARACTERISTICS::metabolism;
	infos.RequiredCharacLevel = 152;
	infos.TypeSkillMods.resize(2);
	infos.TypeSkillMods[0].Type = (EGSPD::CClassificationType::TClassificationType)1;
	infos.TypeSkillMods[0].Modifier = 7;
	infos.TypeSkillMods[1].Type = (EGSPD::CClassificationType::TClassificationType)2;
	infos.TypeSkillMods[1].Modifier = -8;
	for (uint i = 0; i < CItemInfos::NumMagicFactorType; ++i)
	{
		infos.CastingSpeedFactor[i] = 0.5f + (float)i;
		infos.MagicPowerFactor[i] = 0.75f + (float)i;
	}
	infos.Enchantment.Name = ucstring("phrase");
	infos.Enchantment.Bricks.push_back(CSheetId("item_infos_test_a.sbrick"));
	infos.Enchantment.Bricks.push_back(CSheetId("item_infos_test_b.sbrick"));
	infos.WearEquipmentMalus = 0.125f;
	infos.CustomText = "custom text, \xC3\xA9\xE2\x82\xAC";
	infos.R2ItemDescription = "description";
	infos.R2ItemComment = "comment";
#ifdef RYZOM_FORGE
	infos.PetNumber = 5;
#endif
	return infos;
}

void expectSameInfos(const CItemInfos &expected, const CItemInfos &actual)
{
	EXPECT_EQ(expected.slotId, actual.slotId);
	EXPECT_EQ(expected.versionInfo, actual.versionInfo);
	EXPECT_EQ(expected.Hp, actual.Hp);
	EXPECT_EQ(expected.HpMax, actual.HpMax);
	EXPECT_EQ(expected.CreatorName, actual.CreatorName);
	EXPECT_EQ(expected.CurrentDamage, actual.CurrentDamage);
	EXPECT_EQ(expected.MaxDamage, actual.MaxDamage);
	EXPECT_EQ(expected.HitRate, actual.HitRate);
	EXPECT_EQ(expected.SapLoadCurrent, actual.SapLoadCurrent);
	EXPECT_EQ(expected.SapLoadMax, actual.SapLoadMax);
	EXPECT_EQ(expected.Range, actual.Range);
	EXPECT_EQ(expected.ParryModifier, actual.ParryModifier);
	EXPECT_EQ(expected.DodgeModifier, actual.DodgeModifier);
	EXPECT_EQ(expected.AdversaryParryModifier, actual.AdversaryParryModifier);
	EXPECT_EQ(expected.AdversaryDodgeModifier, actual.AdversaryDodgeModifier);
	EXPECT_EQ(expected.ProtectionFactor, actual.ProtectionFactor);
	EXPECT_EQ(expected.MaxSlashingProtection, actual.MaxSlashingProtection);
	EXPECT_EQ(expected.MaxBluntProtection, actual.MaxBluntProtection);
	EXPECT_EQ(expected.MaxPiercingProtection, actual.MaxPiercingProtection);
	for (uint i = 0; i < CItemInfos::MaxMagicProtectionByJewel; ++i)
	{
		EXPECT_EQ(expected.MagicProtection[i], actual.MagicProtection[i]);
		EXPECT_EQ(expected.MagicProtectionFactor[i], actual.MagicProtectionFactor[i]);
	}
	EXPECT_EQ(expected.DesertMagicResistance, actual.DesertMagicResistance);
	EXPECT_EQ(expected.ForestMagicResistance, actual.ForestMagicResistance);
	EXPECT_EQ(expected.LacustreMagicResistance, actual.LacustreMagicResistance);
	EXPECT_EQ(expected.JungleMagicResistance, actual.JungleMagicResistance);
	EXPECT_EQ(expected.PrimaryRootMagicResistance, actual.PrimaryRootMagicResistance);
	EXPECT_EQ(expected.HpBuff, actual.HpBuff);
	EXPECT_EQ(expected.SapBuff, actual.SapBuff);
	EXPECT_EQ(expected.StaBuff, actual.StaBuff);
	EXPECT_EQ(expected.FocusBuff, actual.FocusBuff);
	EXPECT_EQ(expected.RequiredSkill, actual.RequiredSkill);
	EXPECT_EQ(expected.RequiredSkillLevel, actual.RequiredSkillLevel);
	EXPECT_EQ(expected.RequiredSkill2, actual.RequiredSkill2);
	EXPECT_EQ(expected.RequiredSkillLevel2, actual.RequiredSkillLevel2);
	EXPECT_EQ(expected.RequiredCharac, actual.RequiredCharac);
	EXPECT_EQ(expected.RequiredCharacLevel, actual.RequiredCharacLevel);
	ASSERT_EQ(expected.TypeSkillMods.size(), actual.TypeSkillMods.size());
	for (uint i = 0; i < expected.TypeSkillMods.size(); ++i)
	{
		EXPECT_EQ(expected.TypeSkillMods[i].Type, actual.TypeSkillMods[i].Type);
		EXPECT_EQ(expected.TypeSkillMods[i].Modifier, actual.TypeSkillMods[i].Modifier);
	}
	for (uint i = 0; i < CItemInfos::NumMagicFactorType; ++i)
	{
		EXPECT_EQ(expected.CastingSpeedFactor[i], actual.CastingSpeedFactor[i]);
		EXPECT_EQ(expected.MagicPowerFactor[i], actual.MagicPowerFactor[i]);
	}
	EXPECT_TRUE(expected.Enchantment.Name == actual.Enchantment.Name);
	EXPECT_TRUE(expected.Enchantment == actual.Enchantment);
	EXPECT_EQ(expected.WearEquipmentMalus, actual.WearEquipmentMalus);
	EXPECT_EQ(expected.CustomText, actual.CustomText);
	EXPECT_EQ(expected.R2ItemDescription, actual.R2ItemDescription);
	EXPECT_EQ(expected.R2ItemComment, actual.R2ItemComment);
#ifdef RYZOM_FORGE
	EXPECT_EQ(expected.PetNumber, actual.PetNumber);
#endif
}

/// Writes an item info, reads it back, and gives the size written
uint32 roundTrip(const CItemInfos &infos)
{
	CBitMemStream out;
	CItemInfos written = infos;
	out.serial(written);
	uint32 bits = (uint32)out.getPosInBit();

	CBitMemStream in(true);
	in.fill(out.buffer(), out.length());
	CItemInfos read = filledInfos();
	read.slotId = 1;
	in.serial(read);
	EXPECT_EQ(bits, (uint32)in.getPosInBit());
	expectSameInfos(infos, read);
	return bits;
}

} /* anonymous namespace */

// The slot id is the first thing of ITEM_INFO:SET, and all there is in ITEM_INFO:GET; ITEM_INFO:REFRESH_VERSION
// is a slot id and a version
TEST(ItemInfos, SlotIdSize)
{
#ifdef RYZOM_FORGE
	EXPECT_EQ(4u, sizeof(CItemInfos::TSlotId));
	EXPECT_EQ(17, (int)CItemInfos::SlotIdIndexBitSize);
#else
	EXPECT_EQ(2u, sizeof(CItemInfos::TSlotId));
	EXPECT_EQ(11, (int)CItemInfos::SlotIdIndexBitSize);
#endif
	EXPECT_EQ(sizeof(CItemInfos::TSlotId), sizeof(CItemInfos().slotId));

	// The index bits hold the slots of the largest inventories, the bits above them every inventory
	EXPECT_LE(INVENTORIES::NbGuildSlots, 1u << CItemInfos::SlotIdIndexBitSize);
	EXPECT_LE(INVENTORIES::NbRoomSlots, 1u << CItemInfos::SlotIdIndexBitSize);
	EXPECT_GE((int)CItemInfos::SlotIdIndexBitSize, (int)INVENTORIES::CInventoryCategoryForGuild::SlotBitSize);
	EXPECT_GE((int)CItemInfos::SlotIdIndexBitSize, (int)INVENTORIES::CInventoryCategoryForCharacter::SlotBitSize);
	EXPECT_LE((uint)INVENTORIES::NUM_ALL_INVENTORY, 1u << (sizeof(CItemInfos::TSlotId) * 8 - CItemInfos::SlotIdIndexBitSize));

	// A slot id alone, as ITEM_INFO:GET sends it
	CBitMemStream out;
	CItemInfos::TSlotId slotId = (CItemInfos::TSlotId)((INVENTORIES::guild << CItemInfos::SlotIdIndexBitSize) | 123);
	out.serial(slotId);
	EXPECT_EQ(sizeof(CItemInfos::TSlotId) * 8, (size_t)out.getPosInBit());
	CBitMemStream in(true);
	in.fill(out.buffer(), out.length());
	CItemInfos::TSlotId read = 0;
	in.serial(read);
	EXPECT_EQ(slotId, read);
	EXPECT_EQ((uint)INVENTORIES::guild, (uint)(read >> CItemInfos::SlotIdIndexBitSize));
	EXPECT_EQ(123u, (uint)(read & CItemInfos::SlotIdIndexBitMask));
}

TEST(ItemInfos, RoundTrip)
{
	// Without content: the size is that of the members alone. Worked out from CItemInfos::serial(): the slot id and
	// the version, 27 numbers of 32 bits, three protections of 64 bits, the phrase (a text and a list, 32 bits each
	// when empty), three required levels of 48 bits, the list of skill modifiers (32 bits when empty), eight factors
	// of 32 bits and three texts (32 bits each when empty).
#ifdef RYZOM_FORGE
	// a slot id of 32 bits, the pet number, and the icon index that the phrase (CSPhraseCom) of that build sends
	EXPECT_EQ(1712u, roundTrip(CItemInfos()));
#else
	EXPECT_EQ(1680u, roundTrip(CItemInfos()));
#endif

	roundTrip(filledInfos());
}

/* end of file */
