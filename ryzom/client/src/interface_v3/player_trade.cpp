// Ryzom - MMORPG Framework <http://dev.ryzom.com/projects/ryzom/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2013  Laszlo KIS-ADAM (dfighter) <dfighter1985@gmail.com>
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
//
#include "player_trade.h"
#include "interface_manager.h"
#include "dbctrl_sheet.h"
#include "dbgroup_list_sheet.h"
#include "nel/gui/action_handler.h"
#include "inventory_manager.h"
//
#include "game_share/inventories.h"
//
#include "../sheet_manager.h"
#include "../client_sheets/item_sheet.h"

using namespace std;
using namespace NLMISC;

/////////////
// GLOBALS //
/////////////


CPlayerTrade PlayerTrade;

// Context help
extern void contextHelp (const std::string &help);

//////////////////////
// MEMBER FUNCTIONS //
//////////////////////

CPlayerTrade::CPlayerTrade()
{
	BotChatGiftContext = false;
	for (uint k = 0; k < NumTradeSlot; ++k)
	{
		_PendingAddSheet[k] = 0;
		_PendingAddVersion[k] = 0;
		_OfferedBagSlot[k] = -1;
	}
}

void CPlayerTrade::initServerGiveObserver()
{
	// init runs again for each game session, and the database may be the same one
	NLGUI::CDBManager::getInstance()->removeBranchObserver("SERVER:EXCHANGE:GIVE", &_ServerGiveObs);
	NLGUI::CDBManager::getInstance()->addBranchObserver("SERVER:EXCHANGE:GIVE", &_ServerGiveObs);
}

void CPlayerTrade::onAddSent(uint exchangeSlot, uint32 sheetId)
{
	if (exchangeSlot >= NumTradeSlot)
		return;
	CCDBNodeLeaf *version = NLGUI::CDBManager::getInstance()->getDbProp(toString("SERVER:EXCHANGE:GIVE:%u:INFO_VERSION", exchangeSlot), false);
	_PendingAddSheet[exchangeSlot] = version != nullptr ? sheetId : 0;
	_PendingAddVersion[exchangeSlot] = version != nullptr ? (uint32)version->getValue32() : 0;
}

void CPlayerTrade::forgetAdd(uint exchangeSlot)
{
	if (exchangeSlot < NumTradeSlot)
		_PendingAddSheet[exchangeSlot] = 0;
}

void CPlayerTrade::onServerGiveSlots()
{
	for (uint k = 0; k < NumTradeSlot; ++k)
	{
		CCDBNodeLeaf *version = NLGUI::CDBManager::getInstance()->getDbProp(toString("SERVER:EXCHANGE:GIVE:%u:INFO_VERSION", k), false);
		CCDBNodeLeaf *sheet = NLGUI::CDBManager::getInstance()->getDbProp(toString("SERVER:EXCHANGE:GIVE:%u:SHEET", k), false);
		if (version == nullptr || sheet == nullptr)
			continue;
		if (_PendingAddSheet[k] == 0)
		{
			// the server emptied the slot (the trade or the gift ended): no bag slot holds an item for it any more
			if (sheet->getValue32() == 0)
				_OfferedBagSlot[k] = -1;
			continue;
		}
		if ((uint32)version->getValue32() == _PendingAddVersion[k])
			continue;

		// the server sent the slot since the item was asked for: it holds that item, or it refused it and sent the
		// slot back as it holds it, which the slot shows once the client is in step with the server
		uint32 asked = _PendingAddSheet[k];
		_PendingAddSheet[k] = 0;
		if ((uint32)sheet->getValue32() != asked)
		{
			_OfferedBagSlot[k] = -1;
			CInterfaceManager::getInstance()->displaySystemInfo(CI18N::get("uiCannotExchangeItem"), "CHK");
		}
	}
}

void CPlayerTrade::CServerGiveObs::update(ICDBNode * /* node */)
{
	PlayerTrade.onServerGiveSlots();
}


void CPlayerTrade::putItemInExchange(CDBCtrlSheet *src, CDBCtrlSheet *dest, uint quantityMove)
{
	if (dest && src)
	{
		restoreItem(dest);
		src->copyAspect(dest);
		dest->setQuantity(quantityMove);

		// The server keeps an offered item in the bag and holds the offered part of its stack (LOCKED) until the item
		// is taken back or the trade ends: the bag shows it so until the server's update comes
		CCDBNodeLeaf *locked = src->getItemLockedPtr();
		uint exchangeSlot = (uint)dest->getIndexInDB();
		if (locked != nullptr && src->getInventoryIndex() == INVENTORIES::bag && exchangeSlot < NumTradeSlot)
		{
			locked->setValue32(std::min(locked->getValue32() + (sint32)quantityMove, (sint32)src->getQuantity()));
			_OfferedBagSlot[exchangeSlot] = src->getIndexInDB();
		}
	}
}

void CPlayerTrade::restoreItem(CDBCtrlSheet *exchangeSlot)
{
	if (!exchangeSlot) return;
	if (exchangeSlot->getSheetId() == 0) return; // not used

	// The item never left the bag: the server holds the offered part of its stack (LOCKED) and lets it go once the item
	// is taken back or the trade ends. The client lets it go in the bag slot it offered it from, as the server will.
	// The item of a slot the server filled itself (a mission gift) stays held until the server's update, as the
	// client does not know its bag slot; adding it to a stack would show more than the bag holds.
	uint index = (uint)exchangeSlot->getIndexInDB();
	if (index < NumTradeSlot && _OfferedBagSlot[index] >= 0)
	{
		const CItemImage &bagItem = getInventory().getBagItem((uint)_OfferedBagSlot[index]);
		CCDBNodeLeaf *locked = NLGUI::CDBManager::getInstance()->getDbProp(toString(LOCAL_INVENTORY ":BAG:%d:LOCKED", _OfferedBagSlot[index]), false);
		sint32 quantity = exchangeSlot->getQuantity();
		if (locked != nullptr && bagItem.getSheetID() == (uint32)exchangeSlot->getSheetId()
		    && bagItem.getQuality() == exchangeSlot->getQuality() && locked->getValue32() >= quantity)
			locked->setValue32(locked->getValue32() - quantity);
		_OfferedBagSlot[index] = -1;
	}

	// clear item from exchange
	exchangeSlot->setSheetId(0);
	exchangeSlot->setQuality(0);
	exchangeSlot->setQuantity(0);
}

CDBCtrlSheet *CPlayerTrade::getExchangeItem(uint index)
{
	CInterfaceManager *im = CInterfaceManager::getInstance();
	return dynamic_cast<CDBCtrlSheet *>(CWidgetManager::getInstance()->getElementFromId(NLMISC::toString("ui:interface:player_trade:header_opened:give:given_items:slot%d", (int) index)));
}


void CPlayerTrade::restoreAllItems()
{
	for(uint k = 0; k < NumTradeSlot; ++k)
	{
		restoreItem(getExchangeItem(k));
		forgetAdd(k);
	}
}


/////////////////////
// ACTION HANDLERS //
/////////////////////

class CPlayerTradeStartHandler : public IActionHandler
{
	virtual void execute (CCtrlBase * /* pCaller */, const string &/* Params */) NL_OVERRIDE
	{
		CInterfaceManager *im = CInterfaceManager::getInstance();
		if (NLGUI::CDBManager::getInstance()->getDbProp("LOCAL:EXCHANGE:BEGUN")->getValue8() != 0)
		{
			//PlayerTrade.reset();

			// Context help
			contextHelp ("inventory");
		}
	}
};
REGISTER_ACTION_HANDLER(CPlayerTradeStartHandler, "player_trade_start");


class CPlayerTradeLeftClickOnSlotHandler : public IActionHandler
{
	virtual void execute (CCtrlBase *pCaller, const string &/* Params */) NL_OVERRIDE
	{
		CDBCtrlSheet *sheet = dynamic_cast<CDBCtrlSheet *>(pCaller);
		if (!sheet) return;
		if (sheet->getSheetId() == 0)
		{
			CInventoryManager *pInv = CInventoryManager::getInstance();
			// is there's no item that is not worn, can't choose any item)
			bool isThereObjectNotWorn = false;
			for(uint k = 0; k < MAX_BAGINV_ENTRIES; ++k)
			{
				uint32 sheetid = pInv->getBagItem(k).getSheetID();
				if (sheetid != 0)
				{
					if (!pInv->isBagItemWeared(k))
					{
						CEntitySheet *pES = SheetMngr.get(CSheetId(sheetid));
						if (pES && pES->type()== CEntitySheet::ITEM)
						{
							CItemSheet *pIS = (CItemSheet*)pES;
							if (pIS->canExchangeOrGive(PlayerTrade.BotChatGiftContext))
							{
								isThereObjectNotWorn = true;
								break;
							}
						}
					}
				}
			}

			if (!isThereObjectNotWorn)
			{
				// every object are worn, so there's no use to display an empty list -> no-op
				return;
			}
		}
		CInterfaceManager *im = CInterfaceManager::getInstance();
		CWidgetManager::getInstance()->pushModalWindow(pCaller, "ui:interface:exchange_choose_in_bag");
	}
};
REGISTER_ACTION_HANDLER(CPlayerTradeLeftClickOnSlotHandler, "exchange_left_click_on_slot");
