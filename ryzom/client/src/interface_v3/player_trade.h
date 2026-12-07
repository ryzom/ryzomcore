// Ryzom - MMORPG Framework <http://dev.ryzom.com/projects/ryzom/>
// Copyright (C) 2010  Winch Gate Property Limited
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



#ifndef CL_PLAYER_TRADE_H
#define CL_PLAYER_TRADE_H

#include <vector>
#include "nel/misc/types_nl.h"
#include "nel/misc/cdb.h"



class CDBCtrlSheet;

// class to track the traded items during a transaction
class CPlayerTrade
{
public:
	enum { NumTradeSlot = 8 };

	CPlayerTrade();

	// Put item to exchange, and remove ALL previous slot (even if same item type exchanged...)
	void putItemInExchange(CDBCtrlSheet *inventorySlot, CDBCtrlSheet *exchangeSlot, uint quantitySrc);
	// Empty a give slot, its item going back to the bag
	void restoreItem(CDBCtrlSheet *exchangeSlot);
	void restoreAllItems();

	// Observe the give slots the server sends (once the database exists)
	void initServerGiveObserver();
	// The client asked the server to put an item of this sheet in a give slot (EXCHANGE:ADD)
	void onAddSent(uint exchangeSlot, uint32 sheetId);
	// The client took the item of a give slot back, or the exchange ends: no answer is awaited for it any more
	void forgetAdd(uint exchangeSlot);
	// The server sent give slots: for each one that answers an item the client asked for (its INFO_VERSION changed
	// since), tell the player when the server holds another item there, which means it refused that one
	void onServerGiveSlots();
	// get an exchange slot from its index
	static CDBCtrlSheet *getExchangeItem(uint index);

	// true if currently used in BotChaftGift context
	bool			BotChatGiftContext;

private:
	// sheet of the item asked for in each give slot, 0 when no answer is awaited
	uint32 _PendingAddSheet[NumTradeSlot];
	// INFO_VERSION of the give slot sent by the server when the item was asked for
	uint32 _PendingAddVersion[NumTradeSlot];
	// bag slot the client offered the item of each give slot from, -1 when the client did not (empty, or the server
	// filled it, as for a mission gift)
	sint32 _OfferedBagSlot[NumTradeSlot];

	// called once a whole update of the server database is read, so the sheet and version of a slot agree
	class CServerGiveObs : public NLMISC::ICDBNode::IPropertyObserver
	{
	public:
		virtual void update(NLMISC::ICDBNode *node) NL_OVERRIDE;
	};
	CServerGiveObs _ServerGiveObs;
};

// the instance to manage player trade
extern CPlayerTrade PlayerTrade;

#endif
