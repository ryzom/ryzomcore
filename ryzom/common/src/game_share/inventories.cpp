// Ryzom - MMORPG Framework <http://dev.ryzom.com/projects/ryzom/>
// Copyright (C) 2010-2018  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2020  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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



#include "stdpch.h"
#include "inventories.h"
#include "nel/misc/string_conversion.h"

using namespace std;
using namespace NLMISC;

namespace INVENTORIES
{
	uint32 TItemId::_LastCreation = 0;
	uint32 TItemId::_NextSerialNumber = 0;


	NL_BEGIN_STRING_CONVERSION_TABLE(TInventory)
		NL_STRING_CONVERSION_TABLE_ENTRY(handling)
		NL_STRING_CONVERSION_TABLE_ENTRY(temporary)
		NL_STRING_CONVERSION_TABLE_ENTRY(equipment)
#ifdef RYZOM_FORGE
		NL_STRING_CONVERSION_TABLE_ENTRY(hotbar)
#endif
		NL_STRING_CONVERSION_TABLE_ENTRY(bag)
		NL_STRING_CONVERSION_TABLE_ENTRY(pet_animal1)
		NL_STRING_CONVERSION_TABLE_ENTRY(pet_animal2)
		NL_STRING_CONVERSION_TABLE_ENTRY(pet_animal3)
		NL_STRING_CONVERSION_TABLE_ENTRY(pet_animal4)
#ifdef RYZOM_FORGE
		NL_STRING_CONVERSION_TABLE_ENTRY(pet_animal5)
		NL_STRING_CONVERSION_TABLE_ENTRY(pet_animal6)
		NL_STRING_CONVERSION_TABLE_ENTRY(pet_animal7)
#endif
		//		NL_STRING_CONVERSION_TABLE_ENTRY(bot_gift)
		NL_STRING_CONVERSION_TABLE_ENTRY(UNDEFINED)
		NL_STRING_CONVERSION_TABLE_ENTRY(exchange)
		//		NL_STRING_CONVERSION_TABLE_ENTRY(exchange_proposition)
		NL_STRING_CONVERSION_TABLE_ENTRY(trading)
		NL_STRING_CONVERSION_TABLE_ENTRY(reward_sharing)
		NL_STRING_CONVERSION_TABLE_ENTRY(guild)
		NL_STRING_CONVERSION_TABLE_ENTRY(player_room)
		NL_END_STRING_CONVERSION_TABLE(TInventory, InventoryToString, UNDEFINED)


		const std::string& toString( TInventory inv )
	{
		// if this raise, correct the table above
#ifdef RYZOM_FORGE
		nlctassert(MAX_INVENTORY_ANIMAL==7);
#else
		nlctassert(MAX_INVENTORY_ANIMAL==4);
#endif
		return InventoryToString.toString(inv);
	}

#ifdef RYZOM_FORGE
	const std::string toLocalDbBranch( TInventory inv )
	{
		std::string branch = "";
		if (inv == handling)
			branch = "HAND";
		else if (inv == equipment)
			branch = "EQUIP";
		if (inv == hotbar)
			branch = "HOTBAR";
		return branch;
	}
#endif

	// convert job name to job enum value
	TInventory toInventory( const std::string& str )
	{
		TInventory inv = InventoryToString.fromString(str);

		// support for pack_animalx for backward compatibility (necessary to load old save games)
		if (inv == UNDEFINED)
		{
			if (str == "pack_animal1")
				inv = pet_animal1;
			else if (str == "pack_animal2")
				inv = pet_animal2;
			else if (str == "pack_animal3")
				inv = pet_animal3;
			else if (str == "pack_animal4")
				inv = pet_animal4;
#ifdef RYZOM_FORGE
			else if (str == "pack_animal5")
				inv = pet_animal5;
			else if (str == "pack_animal6")
				inv = pet_animal6;
			else if (str == "pack_animal7")
				inv = pet_animal7;
#endif
		}

		return inv;
	}


	// String for inventories that are not using CInventoryUpdater
	const char *DatabaseStringFromEInventory [NUM_ALL_INVENTORY] =
	{
		"HAND",			// handling
			"TEMP",			// temporary
			//	"",				// pick-up
			"EQUIP",		// equipment
#ifdef RYZOM_FORGE
			"HOTBAR",		// hotbar
#endif
			"",				// bag
			"",				// pack_animal1
			"",				// pack_animal2
			"",				// pack_animal3
			"",				// pack_animal4
#ifdef RYZOM_FORGE
			"",				// pack_animal5
			"",				// pack_animal6
			"",				// pack_animal7
#endif
			"",				// harvest
			//	"",				// bot_gift
			"",				// exchange
			//	"",				// exchange_proposition
			"",				// guild
			"",				// player_room
			""				// unknown
	};
	

	//
#ifdef RYZOM_FORGE
	const char *CInventoryCategoryForCharacter::InventoryStr [CInventoryCategoryForCharacter::NbInventoryIds] =
	{ "BAG",		"PACK_ANIMAL0",	"PACK_ANIMAL1",	"PACK_ANIMAL2",	"PACK_ANIMAL3", "PACK_ANIMAL4", "PACK_ANIMAL5", "PACK_ANIMAL6",	"ROOM" };
	const uint CInventoryCategoryForCharacter::InventoryNbSlots [CInventoryCategoryForCharacter::NbInventoryIds] =
	{ NbBagSlots,	NbPackerSlots,	NbPackerSlots,	NbPackerSlots,	NbPackerSlots, NbPackerSlots, NbPackerSlots, NbPackerSlots,	NbRoomSlots };
#else
	const char *CInventoryCategoryForCharacter::InventoryStr [CInventoryCategoryForCharacter::NbInventoryIds] =
	{ "BAG",		"PACK_ANIMAL0",	"PACK_ANIMAL1",	"PACK_ANIMAL2",	"PACK_ANIMAL3",	"ROOM" };
	const uint CInventoryCategoryForCharacter::InventoryNbSlots [CInventoryCategoryForCharacter::NbInventoryIds] =
	{ NbBagSlots,	NbPackerSlots,	NbPackerSlots,	NbPackerSlots,	NbPackerSlots,	NbRoomSlots };
#endif
	// Other values to change according to these InventoryNbSlots:
	// - game_share/inventories.h: CInventoryCategoryForCharacter::SlotBitSize
	// - data_common/database.xml: INVENTORY:BAG count
	// - data/gamedev/interfaces_v3/inventory.xml: inventory:content:bag param inv_branch_nb

	const char *CInventoryCategoryForGuild::InventoryStr [CInventoryCategoryForGuild::NbInventoryIds] =
	{ "GUILD" };
	const uint CInventoryCategoryForGuild::InventoryNbSlots [CInventoryCategoryForGuild::NbInventoryIds] =
	{ NbGuildSlots };
	// Other values to change according to this InventoryNbSlots:
	// - game_share/inventories.h: CInventoryCategoryForGuild::SlotBitSize
	// - data_common/database.xml: GUILD:INVENTORY count
	// - data/gamedev/interfaces_v3/inventory.xml: inventory:content:guild param inv_branch_nb

	const char *InfoVersionStr = "INFO_VERSION";

	// One entry for each TItemPropId, in its order
	const char *CItemSlot::ItemPropStr [NbItemPropId] =
	{ "SHEET", "QUALITY", "QUANTITY", "USER_COLOR", "CHARAC_BUFFS", "LOCKED", "ACCESS", "WEIGHT", "NAMEID", "ENCHANT", "RM_CLASS_TYPE", "RM_FABER_STAT_TYPE", "PREREQUISIT_VALID", "PRICE", "RESALE_FLAG", "WORNED",
#ifdef RYZOM_FORGE
	  "ENCHANT_ICONS0", "ENCHANT_ICONS1", "ENCHANT_ICONS2", "CREATE_TIME", "SERIAL",
#endif
	};
	const uint CItemSlot::DataBitSize [NbItemPropId]  =
	{ 32,      10,        10,         3,            8,              10,       2,        16,       32,       10,        3,               ItemBestStatBitSize,  1,                   32,      2,             1,
#ifdef RYZOM_FORGE
	  32,               32,               32,               32,            32,
#endif
	};

}
