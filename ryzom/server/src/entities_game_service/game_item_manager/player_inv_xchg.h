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


#ifndef PLAYER_INV_XCHG_H
#define PLAYER_INV_XCHG_H

#include "game_item_manager/game_item.h"
#include "game_item_manager/player_inventory.h"
#include "game_share/item_type.h"


/**
 * CExchangeView
 *
 * \author Sebastien 'kxu' Guignot
 * \author Matthieu 'Trap' Besson
 * \author Nevrax France
 * \date February 2005
 */
class CExchangeView : public CCharacterInvView
{
public:
	static const uint32 NbExchangeSlots;

	/// ctor
	CExchangeView();

	/// dtor
	virtual ~CExchangeView() NL_OVERRIDE;

	/// clear exchange view
	void clearExchangeView();

	/// set interlocutor view, interlocutorView can be NULL in the case of bot gift
	void setInterlocutorView(CExchangeView * interlocutorView);

	/// get interlocutor view
	CExchangeView * getInterlocutorView() { return _InterlocutorView; }

	/// the following events are ignored
	virtual void onItemChanged(uint32 slot, INVENTORIES::TItemChangeFlags changeFlags) NL_OVERRIDE {}
	virtual void onInventoryChanged(INVENTORIES::TInventoryChangeFlags changeFlags) NL_OVERRIDE {}
	virtual void onItemStackSizeChanged(uint32 slot, uint32 previousStackSize) NL_OVERRIDE {}
	virtual void forceSlotUpdate(uint32 slot) NL_OVERRIDE {}

	/// an item offered from this bag slot is deleted (by a GM command, a Ring scenario taking its items back...): the
	/// exchange or the gift ends, which gives back the locks of the offer, and the player is told
	virtual void onItemDeleting(uint32 slot) NL_OVERRIDE;

	/// put an item in exchange
	bool putItemInExchange(uint32 bagSlot, uint32 exchangeSlot, uint32 quantity);
	bool putItemInFirstEmptyExchangeSlot(uint32 bagSlot, uint32 quantity);

	/// remove an item from exchange
	bool removeItemFromExchange(uint32 exchangeSlot, uint32 quantity = INVENTORIES::REMOVE_MAX_STACK_QUANTITY);

	/// validate exchange
	/// \param givenItems : if not NULL, return the given items
	void validateExchange(std::vector<CGameItemPtr> * givenItems);

	/// if we change this exchange view, call this on the interlocutor exchange view
	void onInterlocutorSlotChanged(uint32 interlocutorGiveSlot);

	/// helper: get the item proposed in the given exchange slot
	/// \param exchangeSlot : slot in the exchange view
	/// \param exchangeQuantity : if not NULL, returns the quantity of the item offered in the exchange
	CGameItemPtr getExchangeItem(uint32 exchangeSlot, uint32 * exchangeQuantity = NULL) const;

	/// return true if there is no item in the exchange view
	bool isEmpty() const;

	/// return true if item is offered in the exchange view
	bool containsItem(const CGameItemPtr &item) const;

	/// return nb ticket exchanged for an ticket type, counted from the exchange slots
	uint32 getPetTicketExchanged(ITEM_TYPE::TItemType itemType) const;

	/// check again that the pet animals of the tickets offered to a player can still be given,
	/// return false and tell the owner when one cannot
	bool checkPetTickets();

	/// return true if every item offered is still in the bag slot it was offered from, neither held nor worn, with
	/// the offered quantity still in its stack and locked by the exchange; log what differs otherwise
	bool isOfferHeld();

	/// return the quantity offered from a bag slot, by all the exchange slots
	uint32 getOfferedQuantity(uint32 bagSlot) const;

private:
	/// helper: used to update client when an exchange slot changes
	void updateExchangeSlot(uint32 exchangeSlot);

	/// helper: refuse an item put in exchange, send the exchange slot as it is to the client and return false
	bool refuseItemInExchange(uint32 bagSlot, uint32 exchangeSlot, const char *reason);

	/// return true if item is a pet animal ticket
	bool isPetTicket(ITEM_TYPE::TItemType itemType) const;

	/// return true if the pet animal of a ticket can be given (empty inventory, not mounted), tell the owner otherwise
	bool canGivePetTicket(const CGameItemPtr &item);

private:
	struct CExchangeSlot
	{
		CExchangeSlot();
		void reset();

		uint32 BagSlot;
		uint32 Quantity;
		/// raw id of the item offered, which the bag slot must still hold when the exchange completes
		uint64 ItemRawId;
	};

	/// exchange view of the interlocutor (can be NULL)
	NLMISC::CSmartPtr<CExchangeView> _InterlocutorView;

	/// exchange slots
	std::vector<CExchangeSlot> _ExchangeSlots;
};


#endif
