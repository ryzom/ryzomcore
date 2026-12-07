// Ryzom - MMORPG Framework <http://dev.ryzom.com/projects/ryzom/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2012  Matt RAYKOWSKI (sfb) <matt.raykowski@gmail.com>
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



#ifndef NL_ACTION_PHRASE_FABER_H
#define NL_ACTION_PHRASE_FABER_H

#include "nel/misc/types_nl.h"
#include "inventory_manager.h"
#include "game_share/rm_family.h"
#include "game_share/brick_families.h"
#include "game_share/item_origin.h"
#include "game_share/people_pd.h"
#include "skill_change_callback.h"


// ***************************************************************************
class	CSBrickSheet;


// ***************************************************************************
// There is at max 10 requirement line: 5 item part, and 5 formula items
#define	MAX_ITEM_REQ_LINE		10
#define	MAX_MP_SLOT				36


// ***************************************************************************
/// A raw material of the craft window: where it is (an INVENTORIES::TInventory and its slot there) and what it is
struct CFaberMpView
{
	uint16				InventoryId;
	uint16				IdInInventory;
	NLMISC::CSheetId	Sheet;
	sint32				Quality;
	sint32				Quantity;
};

/// A requirement line of the craft window: what it asks, what its slots hold (with the quantity each takes) and what
/// the list of its empty slot offers (the stacks left with their quantity left); a line that has all it needs shows
/// no empty slot, and offers nothing
struct CFaberLineView
{
	bool						ItemPart;		// an item part, else a specific item
	RM_FABER_TYPE::TRMFType		FaberType;		// of an item part
	NLMISC::CSheetId			SpecificItem;	// of a specific item
	uint						Required;
	uint						Selected;
	std::vector<CFaberMpView>	Chosen;
	std::vector<CFaberMpView>	Offered;
};


// ***************************************************************************
/**
 * Faber Execution Manager
 * \author Lionel Berenguier
 * \author Nevrax France
 * \date 2003
 */
class CActionPhraseFaber
{
public:

	/// Constructor
	CActionPhraseFaber();

	/// open the window
	void		launchFaberCastWindow(sint32 memoryLine, uint memoryIndex, CSBrickSheet *rootBrick);
	/// called when the window is closed
	void		onCloseFaberCastWindow();


	/// Fill the Faber Plan selection DB (no window opened)
	void		fillFaberPlanSelection(const std::string &brickDB, uint maxSelection);
	/// Called when the user has selected the Plan. copy bag. the itemPlanBrick must have "FaberPlan" good infos.
	void		validateFaberPlanSelection(CSBrickSheet *itemPlanBrick);


	/// Called when the user click on a slot (full or empty)
	void		startMpSelection(uint itemReqLine, uint mpSlot);
	/// Called when the user validate click on a mp slot
	void		validateMpSelection(uint selectId);
	/// Called when the user selected the mp quantity to change
	void		validateMpSelectQuantity();


	/// Validate the execution
	void		validateExecution();

	/// The plan chosen and the requirement lines as the window shows them; nullptr when no plan is chosen
	CSBrickSheet	*getLines(std::vector<CFaberLineView> &lines);



private:
	struct	CItem
	{
		// Item Origin
		uint16					InventoryId;		// INVENTORIES::TInventory
		uint16					IdInInventory;
		// Item State
		NLMISC::CSheetId		Sheet;
		sint32					Quality;
		sint32					Quantity;
		sint32					UserColor;
		uint8					CharacBuffs;
		sint32					Weight;
		// BitField to know which itemReqLine has selected this Item
		uint					Selected;
		// This is the original quantity in inventory
		sint32					OriginalQuantity;
		bool                    LockedByOwner;

		CItem() : Sheet(0)
		{
			Quality= 0;
			Quantity= 0;
			UserColor= 1;
			CharacBuffs= 0;
			Weight= 0;
			Selected= 0;
			OriginalQuantity= 0;
		}

		void		reset()
		{
			InventoryId= 0;
			IdInInventory= 0;
			Sheet= NLMISC::CSheetId::Unknown;
			Quality= 0;
			Quantity= 0;
			UserColor= 1;
			CharacBuffs= 0;
			Weight= 0;
			Selected= 0;
			OriginalQuantity= 0;
		}
	};

	// The observer in case of skill change
	class CSkillObserver : public ISkillChangeCallback
	{
	public:
		virtual void onSkillChange() NL_OVERRIDE;
	};
	CSkillObserver          _SkillObserver;
	friend class CSkillObserver;

	// For Selection/Validate
	uint					_MpSelectionItemReqLine;
	std::vector<uint>		_MpCurrentSelection;
	// For Change Quantity/Validate
	uint					_MpChangeQuantitySlot;

	// the Launched Action
	sint32					_ExecuteFromMemoryLine;
	uint					_ExecuteFromMemoryIndex;
	CSBrickSheet			*_ExecuteFromItemPlanBrick;
	// The required brick family for the rootBrick
	std::vector<BRICK_FAMILIES::TBrickFamily>	_FaberPlanBrickFamilies;

	// The Inventory manipulated.
	std::vector<CItem>		_InventoryMirror;
	bool					_InventoryObsSetup;
	class CDBInventoryObs : public NLMISC::ICDBNode::IPropertyObserver
	{
	public:
		virtual void update(NLMISC::ICDBNode* node) NL_OVERRIDE;
	};
	CDBInventoryObs			_DBInventoryObs;
	friend class			CDBInventoryObs;
	// The animals Status
	class CDBAnimalObs : public NLMISC::ICDBNode::IPropertyObserver
	{
	public:
		virtual void update(NLMISC::ICDBNode* node) NL_OVERRIDE;
	};
	CDBAnimalObs			_DBAnimalObs;
	friend class			CDBAnimalObs;

	// mod_craft_success.sbrick
	class CDBModCraftObs : public NLMISC::ICDBNode::IPropertyObserver
	{
	public:
		virtual void update(NLMISC::ICDBNode* node) NL_OVERRIDE;
	};
	CDBModCraftObs			_DBModCraftObs;
	friend class			CDBModCraftObs;


	// The Current MP Construction for a Line of Item Requirement
	class CMPBuild
	{
	public:
		// Different Type of requirement per line
		enum	TReqLineType
		{
			ItemPartReq=0,	// The line requires MPs that can craft a particular ItemPart
			SpecificItemReq,		// The line requires specific MP
			NumReqLineType
		};

	public:
		TReqLineType				RequirementType;
		// Bkup from BrickPlan
		RM_FABER_TYPE::TRMFType		FaberTypeRequired;		// valid if RequirementType==ItemPartReq
		NLMISC::CSheetId			SpecificItemRequired;	// valid if RequirementType==SpecificItemReq
		// For each MpSlot, the Inventory index (points to _InventoryMirror), and the quantity selected
		uint				Id[MAX_MP_SLOT];
		// For each MpSlot, the quantity selected
		uint				QuantitySelected[MAX_MP_SLOT];
		// The quantity required for this line
		uint				QuantityReq;
		// The number of mpSlot setuped (ie where quantity!=0)
		uint				NumMpSlot;

	public:
		CMPBuild()
		{
			reset();
		}

		void	reset()
		{
			RequirementType= ItemPartReq;
			FaberTypeRequired= RM_FABER_TYPE::Unknown;
			SpecificItemRequired= NLMISC::CSheetId::Unknown;
			QuantityReq= 0;
			NumMpSlot= 0;

			// For all slot, reset the quantities setuped
			for(uint mpSlot=0;mpSlot<MAX_MP_SLOT;mpSlot++)
			{
				QuantitySelected[mpSlot]= 0;
				Id[mpSlot]= 0;	// useless, but for consistency
			}
		}
	};
	CMPBuild				_MPBuild[MAX_ITEM_REQ_LINE];
	uint					_MPBuildNumItemPartReq;			// The number of different itempart lines requirement
	uint					_MPBuildNumSpecificItemReq;		// The number of different specific items lines requirement
	uint					_MPBuildNumTotalItemReq;		// Total of requirement

	void			fillDBWithMP(const std::string &sheetBase, const CItem &item);

	void			resetSelection();
	void			fillSelection(const std::vector<uint> &mps);
	void			filterSelectionItemPart(std::vector<uint> &mps, RM_FABER_TYPE::TRMFType itemPartFilter, ITEM_ORIGIN::EItemOrigin itemOrigin, EGSPD::CPeople::TPeople planCiv);
	void			filterSelectionItemSpecific(std::vector<uint> &mps, NLMISC::CSheetId specificItemWanted);
	// the stacks the list of a line's empty slot offers, as indices in _InventoryMirror
	void			listSelectableMps(uint itemReqLine, std::vector<uint> &mps);

	uint			getMaxQuantityChange(uint itemReqLine, uint mpSlot) const;
	uint			getTotalQuantitySetuped(uint itemReqLine) const;

	void			updateEmptySlot(uint itemReqLine, CInterfaceGroup *itemReqLineGroup = nullptr);
	void			updateQuantityView(uint itemReqLine);
	void			updateValidButton();

	void			deleteMpSlot(uint itemReqLine, uint mpSlot);

	// When the inventory is modified, must do some checks on the current faber execution
	void			onInventoryChange();
	void			removeMpSlotThatUseInvSlot(uint invSlot, uint quantityToRemove);

	// from an index in _InventoryMirror, get the ItemImage
	CItemImage		*getInvMirrorItemImage(uint slotIndex, uint& invId, uint& indexInInv);
	bool			isMpAvailable(CItemSheet *mpSheet, uint invId, uint slotIndex) const;

	void			updateItemResult();
};


// ***************************************************************************
// Called when click a Faber phrase
extern void		launchFaberCastWindow(sint32 memoryLine, uint memoryIndex, CSBrickSheet *rootBrick);
// Called when select a Faber plan
extern void		fillFaberPlanSelection(const std::string &brickDB, uint maxSelection);
// Called when the Faber plan is selected
extern void		validateFaberPlanSelection(CSBrickSheet *itemPlanBrick);
// Called when something needs to close the crafting window (does nothing if not open)
extern void		closeFaberCastWindow();
// The plan of the crafting window and its requirement lines, as the window shows them; nullptr when no plan is chosen
extern CSBrickSheet	*getFaberWindowLines(std::vector<CFaberLineView> &lines);

#endif // NL_ACTION_PHRASE_FABER_H

/* End of action_phrase_faber.h */
