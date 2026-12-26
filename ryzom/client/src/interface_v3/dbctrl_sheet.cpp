// Ryzom - MMORPG Framework <http://dev.ryzom.com/projects/ryzom/>
// Copyright (C) 2010-2021  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2011-2020  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
// Copyright (C) 2012  Matt RAYKOWSKI (sfb) <matt.raykowski@gmail.com>
// Copyright (C) 2013  Laszlo KIS-ADAM (dfighter) <dfighter1985@gmail.com>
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

#include "dbctrl_sheet.h"
#include "interface_manager.h"
#include "../client_ctrl.h"
#include "nel/gui/view_text.h"
#include "../sheet_manager.h"
#include "../client_sheets/entity_sheet.h"
#include "../client_sheets/pact_sheet.h"
#include "../client_sheets/mission_icon_sheet.h"
#include "../client_sheets/faction_sheet.h"
#include "game_share/skills.h"
#include "game_share/inventories.h"
#include "list_sheet_base.h"
#include "../string_manager_client.h"
#include "nel/gui/interface_options.h"
#include "inventory_manager.h"
#include "skill_manager.h"
#include "../user_entity.h"
#include "../entities.h"
#include "bar_manager.h"

#include "macrocmd_manager.h"
#include "../string_manager_client.h" // For GuildFlag type
#include "guild_manager.h" // For GuildFlag type
#include "sbrick_manager.h"
#include "sphrase_manager.h"
#include "../client_sheets/sphrase_sheet.h"
#include "nel/misc/xml_auto_ptr.h"
#include "nel/gui/lua_ihm.h"
#include "lua_ihm_ryzom.h"
#include "game_share/bot_chat_types.h"

#include "../r2/editor.h"

#include "nel/gui/lua_manager.h"
#include "nel/misc/xml_macros.h"

extern CSheetManager SheetMngr;

using namespace std;
using namespace NLMISC;
using namespace NL3D;
using namespace STRING_MANAGER;

NLMISC::CSmartPtr<CSPhraseComAdpater> CDBCtrlSheet::_PhraseAdapter;

CDBCtrlSheet *CDBCtrlSheet::_CurrSelection = nullptr;
CDBCtrlSheet *CDBCtrlSheet::_CurrMenuSheet = nullptr;
UMaterial CDBCtrlSheet::_GuildMat;


NLMISC::CRGBA CDBCtrlSheet::_ArmourColor[RM_COLOR::NumColors];

REGISTER_UI_CLASS(CDBCtrlSheet)


const uint64 NOTIFY_ANIM_MS_DURATION = 1000;

#ifdef RYZOM_FORGE

// state kept and changed by UI:SAVE:SHOW_ICON_BUFFS
bool CDBCtrlSheet::_ShowIconBuffs = true;

#endif

// ***************************************************************************
// The tooltip of some items shows their item info: the bricks of a crystallized spell and, in a RYZOM_FORGE
// build, the buffs and the durability of equipment and tools (CDBCtrlSheet::useItemInfoForFamily). The info
// is the one of the slot, which is asked to the server when the tooltip opens. There is one tooltip at a
// time, so one waiter.
class CItemInfoTooltipWaiter : public IItemInfoWaiter
{
public:
	// The control the tooltip was opened for (NULL once it is deleted)
	NLMISC::CRefPtr<CDBCtrlSheet> CtrlSheet;

public:
	virtual void infoReceived() NL_OVERRIDE;
};

static CItemInfoTooltipWaiter s_ItemInfoTooltipWaiter;

void CItemInfoTooltipWaiter::infoReceived()
{
	getInventory().removeItemInfoWaiter(this);

	// Fill the tooltip again with the info, if it is still the tooltip of this control
	CDBCtrlSheet *ctrlSheet = CtrlSheet;
	CtrlSheet = NULL;
	if (ctrlSheet && CWidgetManager::getInstance()->getCurContextHelp() == ctrlSheet)
		fillItemInfoTooltip(ctrlSheet);
}

// The script of the interface (a method of the Lua table game) that fills the tooltip of an item of this
// family, and the tooltip window it fills
static void getItemInfoTooltipNames(ITEMFAMILY::EItemFamily family, const char *&luaMethodName, const char *&windowName)
{
#ifdef RYZOM_FORGE
	if (family != ITEMFAMILY::CRYSTALLIZED_SPELL)
	{
		luaMethodName = "updateBuffItemTooltip";
		windowName = "buff_item_context_help";
		return;
	}
#endif
	luaMethodName = "updateCrystallizedSpellTooltip";
	windowName = "crystallized_spell_context_help";
}

std::string fillItemInfoTooltip(CDBCtrlSheet *ctrlSheet)
{
	std::string help;

	// The control may have lost its item since the tooltip was asked for: nothing to fill then
	const CItemSheet *item = ctrlSheet ? ctrlSheet->asItemSheet() : nullptr;
	if (!item)
		return help;

	const char *luaMethodName;
	const char *windowName;
	getItemInfoTooltipNames(item->Family, luaMethodName, windowName);

	// delegate setup of context help ( & window ) to lua
	CLuaState *ls = CLuaManager::getInstance().getLuaState();
	{
		CLuaStackRestorer lsr(ls, 0);

		CLuaIHM::pushReflectableOnStack(*ls, (CReflectableRefPtrTarget *)ctrlSheet);
		ls->pushGlobalTable();
		CLuaObject game(*ls);
		game = game["game"];
		game.callMethodByNameNoThrow(luaMethodName, 1, 1);

		// retrieve result from stack
		if (!ls->empty())
		{
#ifdef RYZOM_LUA_UCSTRING
			CLuaIHM::getUCStringOnStack(*ls, -1, help); // Compatibility
#else
			ls->toString(-1, help);
#endif
			ls->pop();
		}
		else
		{
			nlwarning("String result expected when calling 'game:%s', possible script error", luaMethodName);
		}
	}

	return help;
}

// ***************************************************************************
int CDBCtrlSheet::luaGetDraggedSheet(CLuaState &ls)
{
	CLuaIHM::pushUIOnStack(ls, dynamic_cast<CInterfaceElement *>( dynamic_cast< CDBCtrlSheet* >( CCtrlDraggable::getDraggedSheet() ) ));
	return 1;
}

#ifdef RYZOM_FORGE

// ***************************************************************************
int CDBCtrlSheet::luaGetItemInfo(CLuaState &ls)
{
	CDBCtrlSheet *ctrlSheet = const_cast<CDBCtrlSheet *>(this);
	uint32 itemSlotId = getInventory().getItemSlotId(ctrlSheet);
	// Until the info of the slot is up to date it may be the info of an item that was there before: no info then
	// (waitInfo() asks for it)
	CClientItemInfo itemInfo;
	if (getInventory().isItemInfoUpToDate(itemSlotId))
		itemInfo = getInventory().getItemInfo(itemSlotId);

	ls.newTable();
	CLuaObject out(ls);
	// for now all but magic
	out.setValue("CurrentDamage", itemInfo.CurrentDamage);
	out.setValue("MaxDamage", itemInfo.MaxDamage);
	out.setValue("DodgeModifier", itemInfo.DodgeModifier);
	out.setValue("ParryModifier", itemInfo.ParryModifier);
	out.setValue("AdversaryDodgeModifier", itemInfo.AdversaryDodgeModifier);
	out.setValue("AdversaryParryModifier", itemInfo.AdversaryParryModifier);
	out.setValue("Hp", itemInfo.Hp);
	out.setValue("HpMax", itemInfo.HpMax);
	out.setValue("Range", itemInfo.Range);
	out.setValue("HpBuff", itemInfo.HpBuff);
	out.setValue("SapBuff", itemInfo.SapBuff);
	out.setValue("StaBuff", itemInfo.StaBuff);
	out.setValue("FocusBuff", itemInfo.FocusBuff);
	out.setValue("SapLoadCurrent", itemInfo.SapLoadCurrent);
	out.setValue("SapLoadMax", itemInfo.SapLoadMax);
	out.setValue("ProtectionFactor", itemInfo.ProtectionFactor);
	out.setValue("MaxSlashingProtection", itemInfo.MaxSlashingProtection);
	out.setValue("MaxPiercingProtection", itemInfo.MaxPiercingProtection);
	out.setValue("MaxBluntProtection", itemInfo.MaxBluntProtection);
	out.setValue("WearEquipmentMalus", itemInfo.WearEquipmentMalus);
	out.push();

	return 1;
}

#endif

// ***************************************************************************
int CDBCtrlSheet::luaGetName(CLuaState &ls)
{
#ifdef RYZOM_LUA_UCSTRING
	CLuaIHM::pushUCString(ls, getItemActualName()); // Compatibility
#else
	ls.push(getItemActualName());
#endif
	return 1;
}

// **********************************************************************************************************
// The item info a script waits for with waitInfo(). One wait at a time: a wait for another slot replaces it.
class LuaInfoWaiter : public IItemInfoWaiter
{
public:
	virtual void infoReceived() NL_OVERRIDE;
};


void LuaInfoWaiter::infoReceived()
{
	getInventory().removeItemInfoWaiter(this);
}

static LuaInfoWaiter luaInfoWaiter;

// ***************************************************************************
int CDBCtrlSheet::luaGetCreatorName(CLuaState &ls)
{
	uint32	itemSlotId = getInventory().getItemSlotId(this);
	// Until the info of the slot is up to date it may be the info of an item that was there before: no name then
	// (waitInfo() asks for it)
	CClientItemInfo itemInfo;
	if (getInventory().isItemInfoUpToDate(itemSlotId))
		itemInfo = getInventory().getItemInfo(itemSlotId);
	string creatorName;
	STRING_MANAGER::CStringManagerClient::instance()->getString(itemInfo.CreatorName, creatorName);
#ifdef RYZOM_LUA_UCSTRING
	CLuaIHM::pushUCString(ls, creatorName); // Compatibility
#else
	ls.push(creatorName);
#endif

	return 1;
}

// ***************************************************************************
// A script calls this until it gives true: the info of the slot of the control is then the info of its item
// (none for a slot the server has no info for). Until then it gives nothing, and the info is asked to the
// server whenever the slot is not up to date: also for a slot that had the info of another item before.
int CDBCtrlSheet::luaWaitInfo(CLuaState &ls)
{
	CDBCtrlSheet *ctrlSheet = const_cast<CDBCtrlSheet*>(this);
	uint32	itemSlotId= getInventory().getItemSlotId(ctrlSheet);

	if (getInventory().isItemInfoUpToDate(itemSlotId))
	{
		ls.push(true);
		return 1;
	}

	// The waiter stays in the list until the info arrives. Asking again for the slot it waits for sends
	// nothing more to the server (CInventoryManager::updateItemInfoQueue).
	luaInfoWaiter.ItemSlotId = itemSlotId;
	luaInfoWaiter.ItemSheet = this->getSheetId();
	getInventory().addItemInfoWaiter(&luaInfoWaiter);
	return 0;
}

// ***************************************************************************
int CDBCtrlSheet::luaBuildCrystallizedSpellListBrick(CLuaState &ls)
{

	CDBCtrlSheet *ctrlSheet = const_cast<CDBCtrlSheet*>(this);
	uint32	itemSlotId= getInventory().getItemSlotId(ctrlSheet);
	// Until the info of the slot is up to date it may be the info of an item that was there before: no brick then
	CClientItemInfo itemInfo;
	if (getInventory().isItemInfoUpToDate(itemSlotId))
		itemInfo = getInventory().getItemInfo(itemSlotId);

	CInterfaceManager *pIM = CInterfaceManager::getInstance();
	CSBrickManager		*pBM= CSBrickManager::getInstance();

	uint currentBrick = 0;
	uint i;
	for(i=0;i<itemInfo.Enchantment.Bricks.size();i++)
	{
		//if ( ! (pBM->getBrick(itemInfo.Enchantment.Bricks[i])->isCredit() || pBM->getBrick(itemInfo.Enchantment.Bricks[i])->isParameter()))
		{
			CCDBNodeLeaf	*node= NLGUI::CDBManager::getInstance()->getDbProp(toString("UI:VARIABLES:CRYSTALBRICKS:%d:SHEET", currentBrick++));
			if(node)
				node->setValue32(itemInfo.Enchantment.Bricks[i].asInt());
		}
	}


	// Reset other to 0.
	for(;;currentBrick++)
	{
		CCDBNodeLeaf	*node= NLGUI::CDBManager::getInstance()->getDbProp(toString("UI:VARIABLES:CRYSTALBRICKS:%d:SHEET", currentBrick), false);
		if(node)
			node->setValue32(0);
		else
			break;
	}
	return 1;
}


// ***************************************************************************

// ----------------------------------------------------------------------------
CCtrlSheetInfo::CCtrlSheetInfo()
{
	_Type = CCtrlSheetInfo::SheetType_Item;
	_DispNoSheetBmpId = -1;
	_InterfaceColor= true;
	_SheetSelectionGroup = -1;
	_UseQuality = true;
	_DisplayItemQuality = true;
	_UseQuantity = true;
	_DuplicateOnDrag = false;
	_ItemSlot= SLOTTYPE::UNDEFINED;
	_AutoGrayed= false;
	_HasTradeSlotType = false;
	_BrickOverable= false;
	_ReadQuantityFromSheet = false;
	_AHOnLeftClick = nullptr;
	_AHOnRightClick = nullptr;
	_AHOnCanDrag = nullptr;
	_AHOnDrag = nullptr;
	_AHOnCanDrop = nullptr;
	_AHOnDrop = nullptr;
	_AHOnCannotDrop = nullptr;
	_AHOnDropRefused = nullptr;
	_DragCopy= false;
	_ForceItemBackGroundGeneric= false;
}

void CDBCtrlSheet::release ()
{
	NL3D::UDriver *Driver = CViewRenderer::getInstance()->getDriver();
	if (Driver)
		Driver->deleteMaterial(_GuildMat);

	// release now the phrase or it ll be release too late and crash
	_PhraseAdapter = nullptr;
}

// ----------------------------------------------------------------------------
bool CCtrlSheetInfo::parseCtrlInfo(xmlNodePtr cur, CInterfaceGroup * /* parentGroup */)
{
	CXMLAutoPtr prop;

	// read type
	prop = (char*) xmlGetProp( cur, (xmlChar*)"nature" );
	if (prop)
	{
		std::string lwrProp = NLMISC::toLower(prop.str());
		if (lwrProp == "item")
			_Type = CCtrlSheetInfo::SheetType_Item;
		else if (lwrProp == "pact")
			_Type = CCtrlSheetInfo::SheetType_Pact;
		else if (lwrProp == "skill")
			_Type = CCtrlSheetInfo::SheetType_Skill;
		else if (lwrProp == "auto")
			_Type = CCtrlSheetInfo::SheetType_Auto;
		else if (lwrProp == "macro")
			_Type = CCtrlSheetInfo::SheetType_Macro;
		else if (lwrProp == "guild_flag")
			_Type = CCtrlSheetInfo::SheetType_GuildFlag;
		else if (lwrProp == "mission")
			_Type = CCtrlSheetInfo::SheetType_Mission;
		else if (lwrProp == "sbrick")
			_Type = CCtrlSheetInfo::SheetType_SBrick;
		else if (lwrProp == "sphraseid")
			_Type = CCtrlSheetInfo::SheetType_SPhraseId;
		else if (lwrProp == "sphrase")
			_Type = CCtrlSheetInfo::SheetType_SPhrase;
		else if (lwrProp == "elevator_destination")
			_Type = CCtrlSheetInfo::SheetType_ElevatorDestination;
		else if (lwrProp == "outpost_building")
			_Type = CCtrlSheetInfo::SheetType_OutpostBuilding;
	}

	// Read bitmap
	prop = (char*) xmlGetProp( cur, (xmlChar*)"tx_noitem" );
	if (prop)
	{
		string TxName = toLowerAscii((const char *) prop);
		CViewRenderer &rVR = *CViewRenderer::getInstance();
		_DispNoSheetBmpId = rVR.getTextureIdFromName (TxName);
	}

	prop = (char*) xmlGetProp( cur, (xmlChar*)"col_noitem" );
	if (prop)
		_InterfaceColor = CInterfaceElement::convertBool(prop);

	prop = (char*) xmlGetProp( cur, (xmlChar*)"use_slot_type_db_entry" );
	if (prop)
		_HasTradeSlotType= CInterfaceElement::convertBool(prop);

	// Read Action handlers
	CAHManager::getInstance()->parseAH(cur, "onclick_l", "params_l", _AHOnLeftClick, _AHLeftClickParams);
	CAHManager::getInstance()->parseAH(cur, "onclick_r", "params_r", _AHOnRightClick, _AHRightClickParams);
	CAHManager::getInstance()->parseAH(cur, "oncandrop", "params_candrop", _AHOnCanDrop, _AHCanDropParams);
	CAHManager::getInstance()->parseAH(cur, "ondrop", "params_drop", _AHOnDrop, _AHDropParams);
	CAHManager::getInstance()->parseAH(cur, "oncannotdrop", "params_cannotdrop", _AHOnCannotDrop, _AHCannotDropParams);
	CAHManager::getInstance()->parseAH(cur, "ondroprefused", "params_droprefused", _AHOnDropRefused, _AHDropRefusedParams);
	CAHManager::getInstance()->parseAH(cur, "oncandrag", "params_candrag", _AHOnCanDrag, _AHCanDragParams);
	CAHManager::getInstance()->parseAH(cur, "ondrag", "params_drag", _AHOnDrag, _AHDragParams);

	prop = (char*) xmlGetProp( cur, (xmlChar*)"selection_group" );
	if (prop)
	{
		const CCtrlSheetSelection &css = CWidgetManager::getInstance()->getParser()->getCtrlSheetSelection();
		_SheetSelectionGroup = css.getGroupIndex((const char *) prop);
		if (_SheetSelectionGroup == -1)
		{
			nlwarning("<CCtrlSheetInfo::parseCtrlInfo> %s if not a sheet selection group", (const char *) prop);
		}
	}
	else _SheetSelectionGroup = -1;
	prop = (char*) xmlGetProp( cur, (xmlChar*)"use_quantity" );
	if (prop) _UseQuantity = CInterfaceElement::convertBool(prop);
	prop = (char*) xmlGetProp( cur, (xmlChar*)"read_quantity_from_sheet" );
	if (prop) _ReadQuantityFromSheet = CInterfaceElement::convertBool(prop);
	prop = (char*) xmlGetProp( cur, (xmlChar*)"use_quality" );
	if (prop) _UseQuality = CInterfaceElement::convertBool(prop);
	prop = (char*) xmlGetProp( cur, (xmlChar*)"duplicate_on_drag" );
	if (prop) _DuplicateOnDrag = CInterfaceElement::convertBool(prop);

	// Context menu association
	prop = (char*) xmlGetProp( cur, (xmlChar*)"menu_l" );
	if (prop)
	{
		_ListMenuLeft = toLowerAscii((const char *) prop);
	}
	prop = (char*) xmlGetProp( cur, (xmlChar*)"menu_r" );
	if (prop)
	{
		_ListMenuRight = toLowerAscii((const char *) prop);
	}
	prop = (char*) xmlGetProp( cur, (xmlChar*)"menu_r_empty_slot" );
	if (prop)
	{
		_ListMenuRightEmptySlot = toLowerAscii((const char *) prop);
	}
	// list menu on both clicks
	prop = (char*) xmlGetProp( cur, (xmlChar*)"menu_b" );
	if (prop)
	{
		setListMenuBoth(toLowerAscii((const char *) prop));
	}

	// _BrickTypeBitField
	prop = (char*) xmlGetProp( cur, (xmlChar*)"brick_type" );
	if(prop)
	{
		// Defined => filter none.
		_BrickTypeBitField= 0;

		// The string may have multiple brick type separated by |
		string	brickTypeArray= (const char*)prop;
		vector<string>	strList;
		NLMISC::splitString(NLMISC::toUpperAscii(brickTypeArray), "|", strList);

		// Test All words
		for(uint i=0;i<strList.size();i++)
		{
			BRICK_TYPE::EBrickType	brickType= BRICK_TYPE::toBrickType(strList[i]);
			if (brickType==BRICK_TYPE::UNKNOWN)
			{
				nlwarning("<CCtrlSheetInfo::parseCtrlInfo> %s has an unvalid Brick Type", (const char *) prop);
			}
			else
			{
				// must not have so much brick type else must change code!
				// nlassert(brickType<32);

				// Ok set the bit associated
				_BrickTypeBitField|= 1<<brickType;
			}
		}
	}

	// _SlotType
	prop = (char*) xmlGetProp( cur, (xmlChar*)"item_slot" );
	if(prop)
	{
		string str= prop.str();
		_ItemSlot= SLOTTYPE::stringToSlotType(NLMISC::toUpperAscii(str));
	}

	// _AutoGrayed
	prop = (char*) xmlGetProp( cur, (xmlChar*)"auto_grayed" );
	if(prop)	_AutoGrayed= CInterfaceElement::convertBool(prop);

	// _BrickOverable
	prop = (char*) xmlGetProp( cur, (xmlChar*)"brick_over" );
	if(prop)	_BrickOverable= CInterfaceElement::convertBool(prop);

	// Drag Copy support?
	prop = (char*) xmlGetProp( cur, (xmlChar*)"drag_copy" );
	if(prop)	_DragCopy= CInterfaceElement::convertBool(prop);

	// _ForceItemBackGroundGeneric
	prop = (char*) xmlGetProp( cur, (xmlChar*)"force_item_background_generic" );
	if(prop)	_ForceItemBackGroundGeneric= CInterfaceElement::convertBool(prop);

	return true;
}


// ***************************************************************************

NLMISC_REGISTER_OBJECT(CViewBase, CDBCtrlSheet, std::string, "sheet");

// ----------------------------------------------------------------------------
CDBCtrlSheet::CDBCtrlSheet(const TCtorParam &param) :
CCtrlDraggable(param)
{
	_LastSheetId = 0;
	_DispSlotBmpId= -1;
	_DispBackBmpId = -1;
	_DispSheetBmpId = -1;
	_DispOverBmpId = -1;
	_DispOver2BmpId= -1;
	_CanDrop = false;
	_Stackable= 1;
	_DispQuality= -1;
	_DispQuantity= -1;
	_Over = false;
	_TextureIdOver= -1;
	_IndexInDB= 0;
	_SecondIndexInDB= 0;
	_ShortCut= false;
	_SheetColor= CRGBA::White;
	_OtherHandItemFilter = nullptr;
	_ActualType = _Type;
	_ItemWeared= false;
	_ItemBeastGrayed= false;
	_Grayed= false;
	_Useable= true;
	_GrayedLink = nullptr;
	_NeedSetup= true;
#ifdef RYZOM_FORGE
	_LastItemCreateTime = 0;
	_LastItemSerial = 0;
#endif
	_IconW = 0;
	_IconH = 0;
	_SetupInit= false;
	_IconBackColor= CRGBA::White;
	_IconColor= CRGBA::White;
	_IconOverColor= CRGBA::White;
	_IconOver2Color= CRGBA::White;
	_PackedArmourColor= 0;
	_MacroID = -1;
	_GuildBack = _GuildSymb = nullptr;
	_UseGuildIcon = false;
	_GuildIcon = NLMISC::CSheetId::Unknown;
	_DrawSlot= true;
	_ItemCaracReqType= CHARACTERISTICS::Unknown;
	_ItemCaracReqValue= 0;
	_ArmourColorFromDB= false;
	_ArmourColorBmpOk= false;
	_ArmourColorIndex= 0;
	_UserColor = nullptr;
	m_CharacBuffsLeaf = nullptr;
	m_LastCharacBuffs = 0;
#ifdef RYZOM_FORGE
	for (uint i = 0; i < BRICK_ID_PACKING::NbEnchantIconValues; ++i)
	{
		m_EnchantIconsLeaf[i] = nullptr;
		m_LastEnchantIcons[i] = 0;
	}
	m_ItemCreateTimeLeaf = nullptr;
	m_ItemSerialLeaf = nullptr;
#endif
	_ItemSheet = nullptr;
	_ItemRMClassType = nullptr;
	_ItemRMFaberStatType = nullptr;
	_NotifyAnimEndTime = 0;

	_RegenText = nullptr;
	_RegenTextValue = 0;
	_RegenTextEnabled = true;
	_RegenTextShadow = true;
	_RegenTextOutline = false;
	_RegenTextFctLua = false;
	_RegenTextY = 2;
	_RegenTextFontSize = 8;
	_RegenTextColor = NLMISC::CRGBA::White;
	_RegenTextShadowColor = NLMISC::CRGBA::Black;
	_RegenTextOutlineColor = NLMISC::CRGBA::Black;
}

// ----------------------------------------------------------------------------
CDBCtrlSheet::~CDBCtrlSheet()
{
	NL3D::UDriver *Driver = CViewRenderer::getInstance()->getDriver();

	if (_GuildBack)
	{
		if (Driver)
			Driver->deleteTextureFile(_GuildBack);
		_GuildBack = nullptr;
	}
	if (_GuildSymb)
	{
		if (Driver)
			Driver->deleteTextureFile(_GuildSymb);
		_GuildSymb = nullptr;
	}
	if (_RegenText)
	{
		delete _RegenText;
		_RegenText = nullptr;
	}

	// ensure erase static
	if(this==_CurrMenuSheet)		_CurrMenuSheet = nullptr;
	if(this == dynamic_cast< CDBCtrlSheet* >( CCtrlDraggable::getDraggedSheet() ) )
		setDraggedSheet(nullptr);
	if(this==_CurrSelection)		_CurrSelection = nullptr;
}

// ----------------------------------------------------------------------------
bool CDBCtrlSheet::parse(xmlNodePtr cur, CInterfaceGroup * parentGroup)
{
	CXMLAutoPtr prop;

	if (! CCtrlBase::parse(cur,parentGroup) )
	{
		string tmp = "cannot parse view:"+getId()+", parent:"+parentGroup->getId();
		nlinfo("%s", tmp.c_str());
		return false;
	}

	// parse the common ctrl info
	if(!parseCtrlInfo(cur, parentGroup))
		return false;

	prop = (char*) xmlGetProp( cur, (xmlChar*)"dragable" );
	if (prop)
		setDraggable( CInterfaceElement::convertBool(prop) );
	else
		setDraggable( false );

	if (_Type != SheetType_Macro)
	{
		prop = (char*) xmlGetProp( cur, (xmlChar*)"value" );
		if (prop)
			initSheet (string((const char*)prop), *this);
		else
		{
			string tmp = "cannot get property value, view:"+getId()+", parent:"+parentGroup->getId();
			nlinfo("%s", tmp.c_str());
			return false;
		}
	}

	if( _Type == SheetType_SBrick || _Type == SheetType_SPhraseId || _Type == SheetType_SPhrase || _Type == SheetType_Macro )
	{
		prop = (char*) xmlGetProp( cur, (xmlChar*)"is_shortcut" );
		if (prop) _ShortCut= convertBool(prop);
	}

	// _OtherHandItemFilter
	prop= (char*) xmlGetProp( cur, (xmlChar*)"other_hand_slot" );
	if(prop)
	{
		_OptString= (const char*)prop;
		// Fill the Pointer in setupInit() at first updateCoords() call...
	}

	// _Grayed
	prop = (char*) xmlGetProp( cur, (xmlChar*)"grayed" );
	if(prop)	_Grayed= CInterfaceElement::convertBool(prop);

	// Draw the slot ?
	_DrawSlot = true;
	prop = (char*) xmlGetProp( cur, (xmlChar*)"slot" );
	if(prop)	_DrawSlot= CInterfaceElement::convertBool(prop);

	XML_READ_BOOL(cur, "regen_text", _RegenTextEnabled, true);
	XML_READ_BOOL(cur, "regen_text_shadow", _RegenTextShadow, true);
	XML_READ_BOOL(cur, "regen_text_outline", _RegenTextOutline, false);
	XML_READ_SINT(cur, "regen_text_y", _RegenTextY, 2);
	XML_READ_UINT(cur, "regen_text_fontsize", _RegenTextFontSize, 8);
	XML_READ_COLOR(cur, "regen_text_color", _RegenTextColor, NLMISC::CRGBA::White);
	XML_READ_COLOR(cur, "regen_text_shadow_color", _RegenTextShadowColor, NLMISC::CRGBA::Black);
	XML_READ_COLOR(cur, "regen_text_outline_color", _RegenTextOutlineColor, NLMISC::CRGBA::Black);
	XML_READ_STRING(cur, "regen_text_fct", _RegenTextFct, "");
	_RegenTextFctLua = startsWith(_RegenTextFct, "lua:");

	updateActualType();
	// Init size for Type
	initSheetSize();
	return true;
}

// ----------------------------------------------------------------------------
void CDBCtrlSheet::initSheet(const std::string &dbBranchId, const CCtrlSheetInfo &ctrlInfo)
{
	H_AUTO ( RZ_CDBCtrlSheet_initSheet )

	nlassert((ctrlInfo._Type == SheetType_Macro) || !dbBranchId.empty());
	nlassert((ctrlInfo._Type == SheetType_Macro) || !_Id.empty());

	// init
	*static_cast<CCtrlSheetInfo*>(this)= ctrlInfo;

	// link to the branch
	if (ctrlInfo._Type != SheetType_Macro)
	{
		setSheet(dbBranchId);

		// get over for spell
		CInterfaceManager *pIM = CInterfaceManager::getInstance();
		_TextureIdOver = CViewRenderer::getInstance()->getTextureIdFromName ("w_slot_spell_over.tga");
	}

	// Init size.
	initSheetSize();
}

// ----------------------------------------------------------------------------
void CDBCtrlSheet::initSheetFast( const std::string &dbParentBranchId, int sheetNum, int slotNum,
	const CCtrlSheetInfo &ctrlInfo )
{
	H_AUTO ( RZ_CDBCtrlSheet_initSheetFast )

	nlassert((ctrlInfo._Type == SheetType_Macro) || (!dbParentBranchId.empty()));
	nlassert((ctrlInfo._Type == SheetType_Macro) || (!_Id.empty()));

	// init
	*static_cast<CCtrlSheetInfo*>(this)= ctrlInfo;

	// link to the branch
	if (ctrlInfo._Type != SheetType_Macro)
	{
		setSheetFast( dbParentBranchId, sheetNum, slotNum );

		// get over for spell
		CInterfaceManager *pIM = CInterfaceManager::getInstance();
		_TextureIdOver = CViewRenderer::getInstance()->getTextureIdFromName ("w_slot_spell_over.tga");
	}

	// Init size.
	initSheetSize();
}

// ----------------------------------------------------------------------------
std::string CDBCtrlSheet::getSheet() const
{
	return _DbBranchName;
}


// ***************************************************************************
void CDBCtrlSheet::setSheet (const std::string &dbBranchId)
{
	// link to the DBBranch
	_DbBranchName= dbBranchId;

	// Compute the index in DB
	_IndexInDB= 0;
	_SecondIndexInDB= 0;
	string::size_type	pos= dbBranchId.rfind(':');
	if(pos!=string::npos)
	{
		// get the number after the ':'
		fromString(dbBranchId.substr(pos+1), _IndexInDB);
		// try to get the _SecondIndexInDB.
		if(pos>0)
		{
			_SecondIndexInDB= getInventorySlot(dbBranchId);
		}
	}

	// set sheet DB links
	setupSheetDbLinks();
}


// ***************************************************************************
void CDBCtrlSheet::setSheetFast( const std::string &dbParentBranchId, int sheetNum, int slotNum )
{
	H_AUTO ( RZ_CDBCtrlSheet_setSheet )

	// link to the DBBranch
	_DbBranchName = dbParentBranchId + ":" + NLMISC::toString(sheetNum);

	// Set the index in DB.
	_IndexInDB = sheetNum;
	_SecondIndexInDB = slotNum;

	// set sheet DB links
	setupSheetDbLinks();
}


// ***************************************************************************
void CDBCtrlSheet::setupSheetDbLinks ()
{
	H_AUTO ( RZ_CDBCtrlSheet_setSheet )

	CInterfaceManager	*pIM= CInterfaceManager::getInstance();

	// link to the DBBranch (NB: none for macros)
	CCDBNodeBranch *dbBranch = NLGUI::CDBManager::getInstance()->getDbBranch( _DbBranchName );
	//nlassert(dbBranch || _DbBranchName.empty());

	// link if possible with the database, else dummy link to the interface
	switch( _Type )
	{
	case SheetType_Mission:
	{
		// LastSheetId is used as last mission text (mission text which is a server string id)
		_LastSheetId = 0;

		// Mission icon use _SheetId -> gives the sheet that contains the name of the icon texture
		if( !_SheetId.link( dbBranch, _DbBranchName+":ICON", pIM->_DB_UI_DUMMY_SHEET ) )
			nlwarning ("ERROR !!! Cannot find mission icon");

		_Quality.link( pIM->_DB_UI_DUMMY_QUALITY );
		break;
	}
	case SheetType_SPhraseId:
	{
		_SheetId.link( dbBranch, _DbBranchName+":PHRASE", pIM->_DB_UI_DUMMY_PHRASE );
		break;
	}
	case SheetType_GuildFlag:
	case SheetType_ElevatorDestination:
	{
		// LastSheetId is used as last guild name (guild name which is a server string id)
		_LastSheetId = 0;

		// Guild name use _SheetId
		if( !_SheetId.link( dbBranch, _DbBranchName+":NAME", pIM->_DB_UI_DUMMY_SHEET ) )
			nlwarning ("ERROR !!! Cannot find guild name : %s", (_DbBranchName+":NAME").c_str());

		// Guild icon use _Quality
		if( !_Quality.link( dbBranch, _DbBranchName+":ICON", pIM->_DB_UI_DUMMY_QUALITY ) )
			nlwarning ("ERROR !!! Cannot find guild icon: %s", (_DbBranchName+":ICON").c_str());

		// MacroID is used as the last guild icon
		_MacroID = 0;
		break;
	}
	default:
	{
		// sheet
		_SheetId.link( dbBranch, _DbBranchName+":SHEET", pIM->_DB_UI_DUMMY_SHEET );

		if (_HasTradeSlotType)
			_TradeSlotType.link( dbBranch, _DbBranchName+":SLOT_TYPE", pIM->_DB_UI_DUMMY_SLOT_TYPE );

		updateActualType();

		if(_ActualType == SheetType_Item || _ActualType == SheetType_Pact)
		{
			// quality
			if (_UseQuality)
				_Quality.link( dbBranch, _DbBranchName+":QUALITY", pIM->_DB_UI_DUMMY_QUALITY );
			else
				_Quality.link(pIM->_DB_UI_DUMMY_QUALITY);

			// quantity
			if(_ActualType == SheetType_Item)
			{
				if (_UseQuantity)
					_Quantity.link( dbBranch, _DbBranchName+":QUANTITY", pIM->_DB_UI_DUMMY_QUANTITY );
				else
					_Quantity.link( pIM->_DB_UI_DUMMY_QUANTITY );
			}
			else if(_ActualType == SheetType_Pact)
				_UseQuantity = false;

			// Misc Item
			if(_ActualType == SheetType_Item)
			{
				// Link to worned state if possible
				_Worned.link( dbBranch, _DbBranchName+":WORNED", pIM->_DB_UI_DUMMY_WORNED );

				// Link to _PrerequisitValid state if possible
				_PrerequisitValid.link( dbBranch, _DbBranchName+":PREREQUISIT_VALID", pIM->_DB_UI_DUMMY_PREREQUISIT_VALID );
			}

		}

		break;
	}
	}	// switch( _Type )

	// Link to NameId if possible (if item, else will link to UI:DUMMY:NAMEID).
	_NameId.link( dbBranch, _DbBranchName+":NAMEID", pIM->_DB_UI_DUMMY_NAMEID );

	// Link to Enchant if possible (if item, else will link to UI:DUMMY:ENCHANT).
	_Enchant.link( dbBranch, _DbBranchName+":ENCHANT", pIM->_DB_UI_DUMMY_ENCHANT );

	if(dbBranch)
	{
		// Link to UserColor if possible. else will link NULL.
		_UserColor = dbBranch->getLeaf( _DbBranchName+":USER_COLOR", false );

		// Link to the leaves the icons over the item are drawn from if possible, else will link NULL
		m_CharacBuffsLeaf = dbBranch->getLeaf(_DbBranchName + ":CHARAC_BUFFS", false);
#ifdef RYZOM_FORGE
		for (uint i = 0; i < BRICK_ID_PACKING::NbEnchantIconValues; ++i)
			m_EnchantIconsLeaf[i] = dbBranch->getLeaf(_DbBranchName + toString(":ENCHANT_ICONS%u", i), false);

		// Link to the id of the item if possible, else will link NULL
		m_ItemCreateTimeLeaf = dbBranch->getLeaf(_DbBranchName + ":CREATE_TIME", false);
		m_ItemSerialLeaf = dbBranch->getLeaf(_DbBranchName + ":SERIAL", false);
#endif

		// Link to item RM types if possible, else will link NULL
		_ItemRMClassType= dbBranch->getLeaf( _DbBranchName+":RM_CLASS_TYPE", false );
		_ItemRMFaberStatType= dbBranch->getLeaf( _DbBranchName+":RM_FABER_STAT_TYPE", false );

		// If auto grayed, link to "LOCKED" if possible
		if(_AutoGrayed)
			_GrayedLink= dbBranch->getLeaf( _DbBranchName+":LOCKED", false );
		else
			_GrayedLink = nullptr;
	}
	else
	{
		_UserColor = nullptr;
		m_CharacBuffsLeaf = nullptr;
#ifdef RYZOM_FORGE
		for (uint i = 0; i < BRICK_ID_PACKING::NbEnchantIconValues; ++i)
			m_EnchantIconsLeaf[i] = nullptr;
		m_ItemCreateTimeLeaf = nullptr;
		m_ItemSerialLeaf = nullptr;
#endif
		_ItemRMClassType = nullptr;
		_ItemRMFaberStatType = nullptr;
		_GrayedLink = nullptr;
	}

	// force reset of cache
	_NeedSetup= true;
}


// ***************************************************************************
// determine the inventory slot from the database branch id
//	return 0 if no match found
uint CDBCtrlSheet::getInventorySlot( const string &dbBranchId )
{
	// skip the SERVER: or LOCAL:
	string::size_type pos = dbBranchId.find( ":" );
	if(pos==string::npos)
		return 0;
	const char *szName = dbBranchId.c_str() + pos+1;
	const char *szName2;

	// fast selection according to first letters
	switch( szName[0] )
	{
	case 'E':
		if( strncmp( "EXCHANGE:", szName, 9 ) )
			break;
		szName2 = &szName[9];
		if( !strncmp( "GIVE", szName2, 4 ) )
			return INVENTORIES::exchange;
		if( !strncmp( "RECEIVE", szName2, 7 ) )
			return INVENTORIES::exchange_proposition;
		break;
	case 'G':
		if( !strncmp( "GUILD:INVENTORY", szName, 15 ) )
			return INVENTORIES::guild;
		break;
	case 'I':
		if( strncmp( "INVENTORY:", szName, 10 ) )
			break;
		szName2 = &szName[10];
		switch( szName2[0] )
		{
		case 'B':
			if( !strncmp( "BAG", szName2, 3 ) )
				return INVENTORIES::bag;
			break;
		case 'P':
			nlctassert(MAX_INVENTORY_ANIMAL==4);
			if( strncmp( "PACK_ANIMAL", szName2, 11 ) )
				break;
			switch( szName2[11] )
			{
			case '0':
				return INVENTORIES::pet_animal1;
			case '1':
				return INVENTORIES::pet_animal2;
			case '2':
				return INVENTORIES::pet_animal3;
			case '3':
				return INVENTORIES::pet_animal4;
			default:
				break;
			}
			break;
		case 'R':
			if( !strncmp( "ROOM", szName2, 4 ) )
				return INVENTORIES::player_room;
			break;
		case 'T':
			if( !strncmp( "TEMP", szName2, 4 ) )
				return INVENTORIES::temporary;
			break;
		default:
			break;
		}
	default:
		break;
	}
	return 0;
}

// ----------------------------------------------------------------------------
void CDBCtrlSheet::initSheetSize()
{
	CInterfaceManager *pIM = CInterfaceManager::getInstance();
	CViewRenderer &rVR = *CViewRenderer::getInstance();
	// If the user type is auto, then select always item slot.
	if(_Type==SheetType_Auto)
	{
		_DispSlotBmpId = rVR.getTextureIdFromName ("w_slot_item.tga");
		_DispSelSlotId = rVR.getTextureIdFromName ("w_slot_item_selected.tga");
	}
	// Else select from actual type.
	else
	{
		switch(_ActualType)
		{
			case SheetType_Item:
			case SheetType_Pact:
			case SheetType_Mission:
			case SheetType_OutpostBuilding:
				_DispSlotBmpId = rVR.getTextureIdFromName ("w_slot_item.tga");
				_DispSelSlotId = rVR.getTextureIdFromName ("w_slot_item_selected.tga");
			break;
			case SheetType_Macro:
			case SheetType_SBrick:
			case SheetType_SPhraseId:
			case SheetType_SPhrase:
				if(_BrickOverable)
				{
					_DispSlotBmpId = rVR.getTextureIdFromName ("w_slot_spell.tga");
					_DispSelSlotId = rVR.getTextureIdFromName ("w_slot_spell_selected.tga");
				}
				else
				{
					_DispSlotBmpId = rVR.getTextureIdFromName ("w_slot_brick.tga");
					_DispSelSlotId = rVR.getTextureIdFromName ("w_slot_brick_selected.tga");
				}
			break;
			case SheetType_ElevatorDestination:
			case SheetType_GuildFlag:
				_DispSlotBmpId = rVR.getTextureIdFromName ("w_slot_blason.tga");
				_DispSelSlotId = rVR.getTextureIdFromName ("w_slot_blason_over.tga");
			break;
			default:
			break;
		}
	}
	rVR.getTextureSizeFromId (_DispSlotBmpId, _W, _H);
}

// ----------------------------------------------------------------------------
void CDBCtrlSheet::updateCoords ()
{
	if (getActive())
	{
		if (_Type != CCtrlSheetInfo::SheetType_Macro)
		{
			if (!_SetupInit) setupInit();

			if (_LastSheetId != _SheetId.getSInt32())
			{
				updateActualType();
			}
		}

		switch(_ActualType)
		{
			case CCtrlSheetInfo::SheetType_Item:  setupItem(); break;
			case CCtrlSheetInfo::SheetType_Pact:  setupPact(); break;
			case CCtrlSheetInfo::SheetType_SBrick:	setupSBrick(); break;
			case CCtrlSheetInfo::SheetType_SPhraseId: setupSPhraseId(); break;
			case CCtrlSheetInfo::SheetType_SPhrase: setupSPhrase(); break;
			case CCtrlSheetInfo::SheetType_Mission: setupMission(); break;
			case CCtrlSheetInfo::SheetType_OutpostBuilding: setupOutpostBuilding(); break;
			default: break;
		}

		if (_Type != CCtrlSheetInfo::SheetType_Macro)
		{
			_LastSheetId = _SheetId.getSInt32();
		}
	}
	CInterfaceElement::updateCoords();
}

// ----------------------------------------------------------------------------
void CDBCtrlSheet::updateIconSize()
{
	CInterfaceManager *pIM = CInterfaceManager::getInstance();
	CViewRenderer &rVR = *CViewRenderer::getInstance();
	if (_DispSheetBmpId != -1)
	{
		rVR.getTextureSizeFromId(_DispSheetBmpId, _IconW, _IconH);
	}
	else if (_DispBackBmpId != -1)
	{
		rVR.getTextureSizeFromId(_DispBackBmpId, _IconW, _IconH);
	}
	else if (_DispOverBmpId != -1)
	{
		rVR.getTextureSizeFromId(_DispOverBmpId, _IconW, _IconH);
	}
	else if (_DispOver2BmpId != -1)
	{
		rVR.getTextureSizeFromId(_DispOver2BmpId, _IconW, _IconH);
	}
	else
	{
		_IconW = _IconH = 0;
	}
}

void CDBCtrlSheet::updateCharacBuffs()
{
	CViewRenderer &rVR = *CViewRenderer::getInstance();
	uint8 characBuffs = getItemCharacBuffs();
	m_LastCharacBuffs = characBuffs;

	_BuffIcons.clear();
	if (characBuffs & (1 << CHARACTERISTICS::constitution)) _BuffIcons.push_back(SBuffIcon(rVR.getTextureIdFromName("ico_heal.tga")));
	if (characBuffs & (1 << CHARACTERISTICS::intelligence)) _BuffIcons.push_back(SBuffIcon(rVR.getTextureIdFromName("ico_sap.tga")));
	if (characBuffs & (1 << CHARACTERISTICS::strength)) _BuffIcons.push_back(SBuffIcon(rVR.getTextureIdFromName("ico_stamina.tga")));
	if (characBuffs & (1 << CHARACTERISTICS::dexterity)) _BuffIcons.push_back(SBuffIcon(rVR.getTextureIdFromName("ico_focus.tga")));

	// update sizes
	for(uint i = 0; i < _BuffIcons.size(); ++i)
	{
		rVR.getTextureSizeFromId(_BuffIcons[i].TextureId, _BuffIcons[i].IconW, _BuffIcons[i].IconH);
	}
}

#ifdef RYZOM_FORGE
// ***************************************************************************
void CDBCtrlSheet::updateEnchantIcons()
{
	_EnchantIcons.clear();
	_BoostIcons.clear();

	// The server sends the bricks of the enchantment that are drawn (no credit, no parameter), in the order
	// they have in the enchantment, two to a leaf
	uint32 values[BRICK_ID_PACKING::NbEnchantIconValues];
	for (uint i = 0; i < BRICK_ID_PACKING::NbEnchantIconValues; ++i)
	{
		values[i] = getItemEnchantIcons(i);
		m_LastEnchantIcons[i] = (sint32)values[i];
	}
	CSheetId bricks[BRICK_ID_PACKING::MaxEnchantIconBricks];
	BRICK_ID_PACKING::unpackBricks(values, BRICK_ID_PACKING::NbEnchantIconValues, bricks);

	CViewRenderer &rVR = *CViewRenderer::getInstance();
	CSBrickManager *pBM= CSBrickManager::getInstance();
	bool haveRoot = false;
	for(uint i=0; i<BRICK_ID_PACKING::MaxEnchantIconBricks; ++i)
	{
		if (bricks[i].asInt() == 0)
			continue;
		const CSBrickSheet *brick = pBM->getBrick(bricks[i]);
		if (brick)
		{
			if (brick->BrickFamily == BRICK_FAMILIES::BSGMCB) // Boost of Allegories, use it as boost icon
			{
				_BoostIcons.push_back(SBuffIcon(rVR.getTextureIdFromName(brick->getIcon()), brick->IconColor));
				rVR.getTextureSizeFromId(_BoostIcons.back().TextureId, _BoostIcons.back().IconW, _BoostIcons.back().IconH);
			}
			else if (!brick->isRoot() && !brick->isCredit() && !brick->isParameter())
			{
				if (!haveRoot)
				{
					haveRoot = true;
					if (brick->getIconBack().empty())
					{
						// use blank texture with size from main icon
						_EnchantIcons.push_back(SBuffIcon(rVR.getTextureIdFromName("blank.tga"), NLMISC::CRGBA::White));
						rVR.getTextureSizeFromId(rVR.getTextureIdFromName(brick->getIcon()), _EnchantIcons.back().IconW, _EnchantIcons.back().IconH);
					}
					else
					{
						_EnchantIcons.push_back(SBuffIcon(rVR.getTextureIdFromName(brick->getIconBack()), brick->IconBackColor));
						rVR.getTextureSizeFromId(_EnchantIcons.back().TextureId, _EnchantIcons.back().IconW, _EnchantIcons.back().IconH);
					}
				}
				_EnchantIcons.push_back(SBuffIcon(rVR.getTextureIdFromName(brick->getIcon()), brick->IconColor));
				rVR.getTextureSizeFromId(_EnchantIcons.back().TextureId, _EnchantIcons.back().IconW, _EnchantIcons.back().IconH);
			}
			else if (brick->isRoot())
			{
				haveRoot = true;
				// there should be single root icon and it should be first one
				_EnchantIcons.push_back(SBuffIcon(rVR.getTextureIdFromName(brick->getIconBack()), brick->IconBackColor));
				rVR.getTextureSizeFromId(_EnchantIcons.back().TextureId, _EnchantIcons.back().IconW, _EnchantIcons.back().IconH);
			}
		}
	}
}
#endif

// ***************************************************************************
void CDBCtrlSheet::setupPact()
{
	sint32 sheet = _SheetId.getSInt32();
	// If this is the same sheet, need to resetup
	if (_LastSheetId != sheet || _NeedSetup)
	{
		CInterfaceManager *pIM = CInterfaceManager::getInstance();
		CViewRenderer &rVR = *CViewRenderer::getInstance();

		_LastSheetId = sheet;
		CSheetId sheetId(sheet);
		CEntitySheet *pES = SheetMngr.get (sheetId);
		if ((pES != nullptr) && (pES->type() == CEntitySheet::PACT))
		{
			CPactSheet *pPS = (CPactSheet*)pES;
			_DispSheetBmpId = rVR.getTextureIdFromName (pPS->Icon);
			_DispBackBmpId = rVR.getTextureIdFromName (pPS->IconBackground);
			_DispOverBmpId = -1;
			_DispOver2BmpId = -1;
			updateIconSize();
			if (_UseQuality)
				_DispQuality = _Quality.getSInt32();
			else
				_DispQuality = -1;
		}
		else
		{
			resetAllTexIDs();
		}
	}
	else
	{
		// update quality
		if(_UseQuality)
			_DispQuality = _Quality.getSInt32();
		else
			_DispQuality = -1;
	}
}

// ***************************************************************************
bool CDBCtrlSheet::useItemInfoForFamily(ITEMFAMILY::EItemFamily family) const
{
#ifdef RYZOM_FORGE
	return family == ITEMFAMILY::CRYSTALLIZED_SPELL
		|| family == ITEMFAMILY::JEWELRY
		|| family == ITEMFAMILY::ARMOR
		|| family == ITEMFAMILY::MELEE_WEAPON
		|| family == ITEMFAMILY::RANGE_WEAPON
		|| family == ITEMFAMILY::SHIELD
		|| family == ITEMFAMILY::CRAFTING_TOOL
		|| family == ITEMFAMILY::HARVEST_TOOL
		|| family == ITEMFAMILY::TAMING_TOOL
		|| family == ITEMFAMILY::TRAINING_TOOL;
#else
	return family == ITEMFAMILY::CRYSTALLIZED_SPELL;
#endif
}

// ***************************************************************************
void CDBCtrlSheet::setupItem ()
{
	CInterfaceManager	*pIM= CInterfaceManager::getInstance();

	sint32 sheet = _SheetId.getSInt32();
#ifdef RYZOM_FORGE
	// Another item of the same sheet in the slot is another item
	sint32 itemCreateTime = getItemCreateTime();
	sint32 itemSerial = getItemSerial();
	bool isItemChanged = _LastSheetId != sheet || _LastItemCreateTime != itemCreateTime || _LastItemSerial != itemSerial;
#else
	bool isItemChanged = _LastSheetId != sheet;
#endif

	// If this is the same sheet, need to resetup
	if (isItemChanged || _NeedSetup)
	{
		CViewRenderer &rVR = *CViewRenderer::getInstance();

		_NeedSetup= false;
		_LastSheetId = sheet;
#ifdef RYZOM_FORGE
		_LastItemCreateTime = itemCreateTime;
		_LastItemSerial = itemSerial;
#endif
		CSheetId sheetId(sheet);
		CEntitySheet *pES = SheetMngr.get (sheetId);
		if ((pES != nullptr) && (pES->type() == CEntitySheet::ITEM))
		{
			_ItemSheet = (CItemSheet*)pES;

			// Display the item quality?
			_DisplayItemQuality= _UseQuality &&
				_ItemSheet->Family != ITEMFAMILY::COSMETIC &&
				_ItemSheet->Family != ITEMFAMILY::TELEPORT &&
				_ItemSheet->Family != ITEMFAMILY::SERVICE
				;

			_DispSheetBmpId = rVR.getTextureIdFromName (_ItemSheet->getIconMain());
			// if file not found or empty, replace by default icon
			if( _DispSheetBmpId == -1)
				_DispSheetBmpId = rVR.getSystemTextureId(CViewRenderer::DefaultItemTexture);
			if(_ForceItemBackGroundGeneric)
				_DispBackBmpId = rVR.getTextureIdFromName ("BK_generic.tga");
			else
				_DispBackBmpId = rVR.getTextureIdFromName (_ItemSheet->getIconBack());
			_DispOverBmpId = rVR.getTextureIdFromName (_ItemSheet->getIconOver());
			_DispOver2BmpId = rVR.getTextureIdFromName (_ItemSheet->getIconOver2());
			_PackedArmourColor = 0;
			_ArmourColorFromDB= false;
			_ArmourColorBmpOk= false;
			// if icon is an armour, and no over texture is given, build its name
			if (_ItemSheet->Family == ITEMFAMILY::ARMOR)
			{
				sint col = _ItemSheet->Color;
				if (col == -1) // user color wanted ?
				{
					col = getItemColor(); // read color from db
					// If the DB exist
					if(_UserColor)
						_ArmourColorFromDB= true;
				}
				updateArmourColor(col);
			}

			updateIconSize();

			// Icon Colors
			_IconBackColor= _ItemSheet->IconBackColor;
			_IconColor= _ItemSheet->IconColor;
			_IconOverColor= _ItemSheet->IconOverColor;
			_IconOver2Color= _ItemSheet->IconOver2Color;

			// Setup Quantity
			if (_UseQuantity)
			{
				// is this item stackable? more than one.
				_Stackable= _ItemSheet->Stackable;

				if (getStackable() > 1)
				{
					if (_ReadQuantityFromSheet)
					{
						_DispQuantity = getStackable();
					}
					else
					{
						// display the stack quantity
						_DispQuantity = _Quantity.getSInt32();
					}
				}
				else
					// do not display any number
					_DispQuantity = -1;
			}
			else _DispQuantity = -1;

			// Setup quality
			if(_DisplayItemQuality)
			{
				_DispQuality= _Quality.getSInt32();
			}
			else
			{
				_DispQuality= -1;
			}

			// special icon text
			if( _NeedSetup || _ItemSheet->getIconText() != _OptString )
			{
				// compute from OptString. Allow only 1 line and 4 chars
				_OptString= _ItemSheet->getIconText();
				// Display Top Left
				setupCharBitmaps(40, 1, 6, true);
			}

			// Special Item requirement
			updateItemCharacRequirement(_LastSheetId);

			// Update buff icons
			updateCharacBuffs();
#ifdef RYZOM_FORGE
			// Update enchant and boost icons
			updateEnchantIcons();
#endif
		}
		else
		{
			resetAllTexIDs();
		}
	}
	// must update dispNumber for good quantity/quality.
	else
	{
		// update the icons drawn from leaves of the item: these change without the sheet (a buff or an
		// enchantment put on the item in the slot)
		if (m_LastCharacBuffs != (sint32)getItemCharacBuffs())
			updateCharacBuffs();
#ifdef RYZOM_FORGE
		for (uint i = 0; i < BRICK_ID_PACKING::NbEnchantIconValues; ++i)
		{
			if (m_LastEnchantIcons[i] != (sint32)getItemEnchantIcons(i))
			{
				updateEnchantIcons();
				break;
			}
		}
#endif

		// update quantity
		if (getStackable() > 1)
		{
			if (_ReadQuantityFromSheet)
			{
				_DispQuantity = getStackable();
			}
			else
			{
				_DispQuantity = _Quantity.getSInt32();
			}
		}

		// update quality. NB: if quality change, the must updateItemCharacRequirement
		if(_DisplayItemQuality)
		{
			sint32	newQuality= _Quality.getSInt32();
			if(newQuality!=_DispQuality)
			{
				_DispQuality= newQuality;
				updateItemCharacRequirement(_LastSheetId);
			}
		}
		else
		{
			_DispQuality= -1;
		}

		// update armour color (if USER_COLOR db change comes after SHEET change)
		if(_ArmourColorFromDB && _UserColor)
		{
			// If the DB has changed
			if(_UserColor->getValue32() != _ArmourColorIndex)
			{
				updateArmourColor((sint8)_UserColor->getValue32());
			}
		}
	}

	// at each frame, must test for grayed.
	if(_AutoGrayed)
	{
		if(_GrayedLink)
		{
			// gray if not 0
			_Grayed= _GrayedLink->getValue32()!=0;
		}
		else
			_Grayed= false;
	}

	// at each frame, must test for Redifyed (player carac does not met item requirement)
	_Useable = _PrerequisitValid.getBool();
/*
	_Useable= pIM->isItemCaracRequirementMet(_ItemCaracReqType, _ItemCaracReqValue);

	if (_Useable && _ItemSheet != NULL)
	{
		if (_ItemSheet->RequiredCharac != CHARACTERISTICS::Unknown && _ItemSheet->RequiredCharacLevel>0)
			_Useable= pIM->isItemCaracRequirementMet(_ItemSheet->RequiredCharac, _ItemSheet->RequiredCharacLevel);

		if (_Useable && _ItemSheet->RequiredSkill != SKILLS::unknown && _ItemSheet->RequiredSkillLevel > 0)
			_Useable = CSkillManager::getInstance()->checkBaseSkillMetRequirement(_ItemSheet->RequiredSkill, _ItemSheet->RequiredSkillLevel);
	}
*/
}


// ***************************************************************************
void		CDBCtrlSheet::updateItemCharacRequirement(sint32 sheet)
{
	CSheetId sheetId(sheet);
	CEntitySheet *pES = SheetMngr.get (sheetId);
	if ((pES != nullptr) && (pES->type() == CEntitySheet::ITEM) && _Quality.getNodePtr())
	{
		CItemSheet *pIS = (CItemSheet*)pES;
		_ItemCaracReqType= CHARACTERISTICS::Unknown;
		_ItemCaracReqValue= 0;
		float	tmpVal;
		if(pIS->hasCharacRequirement(_Quality.getSInt32(), _ItemCaracReqType, tmpVal))
			_ItemCaracReqValue= (sint32)floor(tmpVal);
	}
}


// ***************************************************************************
void CDBCtrlSheet::setupMacro()
{
	if (!_NeedSetup) return;

	// compute from OptString
	setupCharBitmaps(26, 4, 5);

	_NeedSetup = false;

}


// ***************************************************************************
void CDBCtrlSheet::setupMission()
{
	sint32 currIcon = _SheetId.getSInt32();
	if (_LastSheetId != currIcon || _NeedSetup)
	{
		_LastSheetId = currIcon;
		_NeedSetup = false;

		CEntitySheet *pES = SheetMngr.get(CSheetId(currIcon));
		if (pES == nullptr) return;
		if (pES->Type != CEntitySheet::MISSION_ICON) return;
		CMissionIconSheet *pMIS = (CMissionIconSheet*)pES;

		CInterfaceManager *pIM = CInterfaceManager::getInstance();
		CViewRenderer &rVR = *CViewRenderer::getInstance();

		_DispBackBmpId  = rVR.getTextureIdFromName(pMIS->MainIconBg);
		_DispSheetBmpId = rVR.getTextureIdFromName(pMIS->MainIconFg);

		// Display a '?' only if not 0.
		if ((_DispBackBmpId == -1) && (currIcon != 0))
		{
			_DispBackBmpId = rVR.getSystemTextureId(CViewRenderer::DefaultItemTexture);
		}
	}
}

// ***************************************************************************
void CDBCtrlSheet::setupGuildFlag ()
{
	// Find the guild name
	string usGuildName;
	sint32 nGuildName = _SheetId.getSInt32();
	if (_LastSheetId != nGuildName || _NeedSetup)
	{
		CStringManagerClient *pSMC = CStringManagerClient::instance();
		bool bValid = pSMC->getDynString (nGuildName, usGuildName);
		if (bValid)
			_NeedSetup = false;
	}

	uint64 nGuildIcon;
	nGuildIcon = _Quality.getSInt64();


	_UseGuildIcon = ((nGuildIcon>>59)&1)!=0;		// 1 bits en pos 59
	if (_UseGuildIcon)
	{
		_GuildIcon = (uint32)(nGuildIcon&0xffffffff);	// 32 bits en pos 0
	}
	else
	{
		sint8 nGuildBack =		(sint8)(nGuildIcon&15);			// 4 bits en pos 0
		sint8 nGuildSymbol =	(sint8)((nGuildIcon>>4)&63);	// 6 bits en pos 4
		sint8 nGuildInvert =	(sint8)((nGuildIcon>>10)&1);	// 1 bit  en pos 10
		uint8 nGuildColBackR =	(uint8)((nGuildIcon>>11)&255);	// 8 bits en pos 11
		uint8 nGuildColBackG =	(uint8)((nGuildIcon>>19)&255);	// 8 bits en pos 19
		uint8 nGuildColBackB =	(uint8)((nGuildIcon>>27)&255);	// 8 bits en pos 27
		uint8 nGuildColSymbR =	(uint8)((nGuildIcon>>35)&255);	// 8 bits en pos 35
		uint8 nGuildColSymbG =	(uint8)((nGuildIcon>>43)&255);	// 8 bits en pos 43
		uint8 nGuildColSymbB =	(uint8)((nGuildIcon>>51)&255);	// 8 bits en pos 51

		sint8 nLastGuildBack =	(sint8)(_MacroID&15);		// 4 bits en pos 0
		sint8 nLastGuildSymbol = (sint8)((_MacroID>>4)&63);	// 6 bits en pos 4

		NL3D::UDriver *Driver = CViewRenderer::getInstance()->getDriver();

		if (_GuildMat.empty())
		{
			_GuildMat = Driver->createMaterial();
			_GuildMat.initUnlit ();

			// Alpha blend must use current alpha
			_GuildMat.setBlend (true);
			_GuildMat.setBlendFunc (UMaterial::one, UMaterial::invsrcalpha);

			// Stages 0
			_GuildMat.texEnvOpRGB (0, UMaterial::Modulate);
			_GuildMat.texEnvArg0RGB (0, UMaterial::Texture, UMaterial::SrcColor);
			_GuildMat.texEnvArg1RGB (0, UMaterial::Diffuse, UMaterial::SrcColor);
			_GuildMat.texEnvOpAlpha (0, UMaterial::Modulate);
			_GuildMat.texEnvArg0Alpha (0, UMaterial::Texture, UMaterial::SrcAlpha);
			_GuildMat.texEnvArg1Alpha (0, UMaterial::Diffuse, UMaterial::SrcAlpha);

			// This is alpha material, so don't zwrite
			_GuildMat.setZWrite (false);
			_GuildMat.setBlendFunc (UMaterial::srcalpha, UMaterial::invsrcalpha);
		}

		if (nGuildInvert == 0)
		{
			// Stages 1
			_GuildMat.texEnvOpRGB (1, UMaterial::Modulate);
			_GuildMat.texEnvArg0RGB (1, UMaterial::Texture, UMaterial::SrcColor);
			_GuildMat.texEnvArg1RGB (1, UMaterial::Previous, UMaterial::SrcColor);
		}
		else
		{
			// Stages 1
			_GuildMat.texEnvOpRGB (1, UMaterial::Add);
			_GuildMat.texEnvArg0RGB (1, UMaterial::Texture, UMaterial::InvSrcColor);
			_GuildMat.texEnvArg1RGB (1, UMaterial::Previous, UMaterial::SrcColor);
		}


		_SheetColor = CRGBA(nGuildColBackR,nGuildColBackG,nGuildColBackB);
		_IconColor = CRGBA(nGuildColSymbR,nGuildColSymbG,nGuildColSymbB);

		if (nLastGuildBack != nGuildBack)
		{
			if (_GuildBack != nullptr)
				Driver->deleteTextureFile(_GuildBack);
			_GuildBack = nullptr;
			if (nGuildBack > 0)
			{
				string txName = toString("Guild_Back_S_%02d.tga", nGuildBack-1);
				_GuildBack = Driver->createTextureFile (txName);
			}
		}

		if (nLastGuildSymbol != nGuildSymbol)
		{
			if (_GuildSymb != nullptr)
				Driver->deleteTextureFile(_GuildSymb);
			_GuildSymb = nullptr;
			if (nGuildSymbol > 0)
			{
				string txName = toString("Guild_Symbol_S_%02d.tga", nGuildSymbol-1);
				_GuildSymb = Driver->createTextureFile (txName);
			}
		}
		_GuildMat.setTexture(0, _GuildBack);
		_GuildMat.setTexture(1, _GuildSymb);

		_MacroID = (sint32)(nGuildIcon&1023); // on garde les 10 premiers bits
	}
}


// ***************************************************************************
void CDBCtrlSheet::setupDisplayAsSBrick(sint32 sheet, sint32 optSheet)
{
	// Setup with the param sheet
	CSBrickManager *pBM = CSBrickManager::getInstance();
	CViewRenderer &rVR = *CViewRenderer::getInstance();

 	CSBrickSheet *pBR = pBM->getBrick (CSheetId(sheet));
	CSBrickSheet *pBROpt = pBM->getBrick (CSheetId(optSheet));
	if (pBR != nullptr)
	{
		// Get Back and Over.
		_DispBackBmpId = rVR.getTextureIdFromName (pBR->getIconBack());
		_IconBackColor = pBR->IconBackColor;
		_DispOverBmpId = rVR.getTextureIdFromName (pBR->getIconOver());
		_IconOverColor = pBR->IconOverColor;

		// For phrase display, replace icon and over2 with optional brick
		if(pBROpt)
		{
			// get the correct icon
			bool iconOver2NotSuitableForActionDisplay;
			if ( pBM->getSabrinaCom().isMainDisplayIconInOverSlot( CSheetId(optSheet), iconOver2NotSuitableForActionDisplay ) )
			{
				_DispSheetBmpId = rVR.getTextureIdFromName (pBROpt->getIconOver());
				_IconColor = pBROpt->IconOverColor;
			}
			else
			{
				_DispSheetBmpId = rVR.getTextureIdFromName (pBROpt->getIcon());
				_IconColor = pBROpt->IconColor;
			}

			// get the correct over2
			if ( iconOver2NotSuitableForActionDisplay )
			{
				_DispOver2BmpId = rVR.getTextureIdFromName (pBR->getIconOver2());
				_IconOver2Color = pBR->IconOver2Color;
			}
			else
			{
				_DispOver2BmpId = rVR.getTextureIdFromName (pBROpt->getIconOver2());
				_IconOver2Color = pBROpt->IconOver2Color;
			}
		}
		else
		{
			_DispSheetBmpId = rVR.getTextureIdFromName (pBR->getIcon());
			_IconColor = pBR->IconColor;
			_DispOver2BmpId = rVR.getTextureIdFromName (pBR->getIconOver2());
			_IconOver2Color = pBR->IconOver2Color;
		}

		// if file not found or empty, replace by default icon
		if( _DispSheetBmpId == -1)
			_DispSheetBmpId = rVR.getSystemTextureId(CViewRenderer::DefaultBrickTexture);
		updateIconSize();
		_DispLevel = pBR->Level;
		_MustDisplayLevel = pBR->mustDisplayLevel();
	}
	else
	{
		resetAllTexIDs();
	}
}

// ***************************************************************************
void CDBCtrlSheet::setupSBrick ()
{
	sint32 sheet = (sint32)_SheetId.getSInt32();

	// If this is the same sheet id so no need to resetup
	if (_LastSheetId != sheet || _NeedSetup)
	{
		_LastSheetId = sheet;
		setupDisplayAsSBrick(sheet);

		// Reseted.
		_NeedSetup= false;
	}

	// SBrick support auto grayed. test each frame
	if(_AutoGrayed)
	{
		if(_GrayedLink)
		{
			// gray if not 0
			_Grayed= _GrayedLink->getValue32()!=0;
			// Reded, if 2
			_Useable= _GrayedLink->getValue32()!=2;
		}
		else
			_Grayed= false;
	}
}

// ***************************************************************************
void CDBCtrlSheet::setupDisplayAsPhrase(const std::vector<NLMISC::CSheetId> &bricks, const string &phraseName)
{
	CSBrickManager		*pBM = CSBrickManager::getInstance();

	// Get the best SBrick to display.
	CSheetId	rootBrickSheetId= bricks[0];
	{
		CSheetId	bestBrickSheetId= pBM->getSabrinaCom().getPhraseBestDisplayBrick(bricks);
		setupDisplayAsSBrick (rootBrickSheetId.asInt(), bestBrickSheetId.asInt() );
	}

	// Override background if type is forace extraction/prospection and ecosystem brick is used
	{
		BRICK_FAMILIES::TBrickFamily family = pBM->getSabrinaCom().getPhraseForageFamily(bricks);
		std::string icon;
		switch(family)
		{
			case BRICK_FAMILIES::BHFEMA:
			case BRICK_FAMILIES::BHFPMA:
				icon = "bk_matis_brick.tga";
				break;
			case BRICK_FAMILIES::BHFEMB:
			case BRICK_FAMILIES::BHFPMB:
				icon = "bk_fyros_brick.tga";
				break;
			case BRICK_FAMILIES::BHFEMC:
			case BRICK_FAMILIES::BHFPMC:
				icon = "bk_zorai_brick.tga";
				break;
			case BRICK_FAMILIES::BHFEMD:
			case BRICK_FAMILIES::BHFPMD:
				icon = "bk_tryker_brick.tga";
				break;
			case BRICK_FAMILIES::BHFEME:
			case BRICK_FAMILIES::BHFPME:
				icon = "bk_generic_brick.tga";
				break;
			default:
				icon = "";
				break;
		}
		if (!icon.empty())
		{
			CViewRenderer &rVR = *CViewRenderer::getInstance();
			_DispBackBmpId = rVR.getTextureIdFromName(icon);
		}
	}

	// not so beautiful to display .sphrase name in progression, and in botchat
	if(_ActualType==SheetType_SPhraseId)
	{
		// Compute the text from the phrase only if needed
//		string	iconName= phraseName.toString();
		const string &iconName = phraseName;
		if( _NeedSetup || iconName != _OptString )
		{
			// recompute text
			_OptString= iconName;
			// compute from OptString. Allow only 1 line and 5 chars
			setupCharBitmaps(26, 1, 5);
		}
	}
}

// ***************************************************************************
void CDBCtrlSheet::setupSPhrase()
{
	sint32 sheet = (sint32)_SheetId.getSInt32();

	// If this is the same sheet id so no need to resetup
	if (_LastSheetId != sheet || _NeedSetup)
	{
		_LastSheetId = sheet;
		CSPhraseSheet *pSPS = dynamic_cast<CSPhraseSheet*>(SheetMngr.get(CSheetId(sheet)));
		if (pSPS && !pSPS->Bricks.empty())
		{
			const char *phraseName = STRING_MANAGER::CStringManagerClient::getSPhraseLocalizedName(CSheetId(sheet));
			setupDisplayAsPhrase(pSPS->Bricks, phraseName);
		}
		else
		{
			resetAllTexIDs();
		}

		// Reseted.
		_NeedSetup= false;
	}

	// SPhrase support auto grayed. test each frame
	if(_AutoGrayed)
	{
		if(_GrayedLink)
		{
			// gray if not 0
			_Grayed= _GrayedLink->getValue32()!=0;
			// Reded, if 2
			_Useable= _GrayedLink->getValue32()!=2;
		}
		else
			_Grayed= false;
	}
}

// ***************************************************************************
void CDBCtrlSheet::setupSPhraseId ()
{
	// get the phrase id
	sint32	phraseId = getSPhraseId();

	// get the phrase Data version, to check if it had changed.
	CSPhraseManager	*pPM= CSPhraseManager::getInstance();
	sint32	phraseVersion= pPM->getPhraseVersion(phraseId);

	// If this is the same phrase id and phrase version no need to resetup
	if (_NeedSetup || _LastSheetId != phraseId || _LastPhraseVersion!= phraseVersion)
	{
		_LastSheetId= phraseId;
		_LastPhraseVersion= phraseVersion;

		// Empty Slot?
		if(phraseId==0)
		{
			resetAllTexIDs();
		}
		else
		{
			// Get the SPhrase.
			const CSPhraseCom	&phrase= pPM->getPhrase(phraseId);
			if(phrase.empty())
			{
				resetAllTexIDs();
			}
			else
			{
				setupDisplayAsPhrase(phrase.Bricks, phrase.Name.toUtf8()); // FIXME: UTF-8 (serial)
			}
		}

		// Reseted.
		_NeedSetup= false;
	}
}

// ***************************************************************************
void CDBCtrlSheet::setupOutpostBuilding()
{
	CInterfaceManager	*pIM= CInterfaceManager::getInstance();

	sint32 sheet = _SheetId.getSInt32();
	// If this is the same sheet, need to resetup
	if (_LastSheetId != sheet || _NeedSetup)
	{
		CViewRenderer &rVR = *CViewRenderer::getInstance();

		_NeedSetup= false;
		_LastSheetId = sheet;
		CSheetId sheetId(sheet);
		CEntitySheet *pES = SheetMngr.get (sheetId);
		if ((pES != nullptr) && (pES->type() == CEntitySheet::OUTPOST_BUILDING))
		{
			COutpostBuildingSheet *pOBSheet = (COutpostBuildingSheet*)pES;

			_DisplayItemQuality = false;

			_DispSheetBmpId = rVR.getTextureIdFromName (pOBSheet->getIconMain());
			// if file not found or empty, replace by default icon
			if( _DispSheetBmpId == -1)
				_DispSheetBmpId = rVR.getSystemTextureId(CViewRenderer::DefaultItemTexture);
			if(_ForceItemBackGroundGeneric)
				_DispBackBmpId = rVR.getTextureIdFromName ("BK_generic.tga");
			else
				_DispBackBmpId = rVR.getTextureIdFromName (pOBSheet->getIconBack());
			_DispOverBmpId = rVR.getTextureIdFromName (pOBSheet->getIconOver());
			_DispOver2BmpId = -1;
			_PackedArmourColor = 0;
			_ArmourColorFromDB= false;
			_ArmourColorBmpOk= false;
			updateIconSize();

			_DispQuantity = -1;
			_DispQuality = -1;

			// special icon text
			if (pOBSheet->getIconText() != _OptString)
			{
				// compute from OptString. Allow only 1 line and 4 chars
				_OptString= pOBSheet->getIconText();
				// Display Top Left
				setupCharBitmaps(40, 1, 6, true);
			}
		}
		else
		{
			resetAllTexIDs();
		}
	}
	// must update dispNumber for good quantity/quality.
	else
	{
		_DispQuality = -1;
	}

	// at each frame, must test for grayed.
	if(_AutoGrayed)
	{
		if(_GrayedLink)
		{
			// gray if not 0
			_Grayed= _GrayedLink->getValue32()!=0;
		}
		else
			_Grayed= false;
	}
}

// ***************************************************************************
sint32	CDBCtrlSheet::getSPhraseId() const
{
	if(_SheetId.getNodePtr())
		return (sint32)_SheetId.getSInt32();
	else
		return 0;
}

// ***************************************************************************
void CDBCtrlSheet::resetCharBitmaps()
{
	_CharBitmaps.clear();
}

// ***************************************************************************
void CDBCtrlSheet::setupCharBitmaps(sint32 maxW, sint32 maxLine, sint32 maxWChar, bool topDown)
{
	// Use the optString for the Macro name
	_OptString = toLowerAscii(_OptString);
	CInterfaceManager *pIM = CInterfaceManager::getInstance();
	CViewRenderer &rVR = *CViewRenderer::getInstance();

	_CharBitmaps.clear();

	if(maxLine<=0)
		return;

	uint h = rVR.getTypoTextureH('a');
	sint lineNb = 0;
	sint curLineSize = 0;
	uint i;
	uint xChar= 0;
	for (i = 0; i < _OptString.size(); ++i)
	{
		char c = _OptString[i];
		sint32 w = rVR.getTypoTextureW(c);
		if ((curLineSize + w) > maxW || (sint32)xChar>=maxWChar)
		{
			lineNb ++;
			if (lineNb == maxLine) break;
			curLineSize = 0;
			xChar = 0;
		}
		sint32 id = rVR.getTypoTextureId(c);
		if (id != -1)
		{
			CCharBitmap		bmp;
			bmp.X= curLineSize;
			bmp.Y= lineNb;
			bmp.Id= id;
			_CharBitmaps.push_back(bmp);
		}
		curLineSize += w;
		++xChar;
	}

	if (lineNb == maxLine) lineNb = maxLine-1;

	for (i = 0; i < _CharBitmaps.size(); ++i)
	{
		_CharBitmaps[i].Y = (lineNb - _CharBitmaps[i].Y)*h;
	}

	// if topDown, revert Y
	if (topDown)
	{
		for (i = 0; i < _CharBitmaps.size(); ++i)
		{
			_CharBitmaps[i].Y = _IconH - _CharBitmaps[i].Y - h;
		}
	}
}

// ***************************************************************************
void CDBCtrlSheet::displayCharBitmaps(sint32 rdrLayer, sint32 x, sint32 y, CRGBA color)
{
	CInterfaceManager *pIM = CInterfaceManager::getInstance();
	CViewRenderer &rVR = *CViewRenderer::getInstance();

	for (uint i = 0; i < _CharBitmaps.size(); ++i)
	{
		rVR.draw11RotFlipBitmap (rdrLayer, x+_CharBitmaps[i].X, y+_CharBitmaps[i].Y, 0, false,
								_CharBitmaps[i].Id, color);
	}
}


// ***************************************************************************
void CDBCtrlSheet::draw()
{
	H_AUTO( RZ_Interface_CDBCtrlSheet_draw )

	CInterfaceManager *pIM = CInterfaceManager::getInstance();
	CViewRenderer &rVR = *CViewRenderer::getInstance();

	if (_Type != SheetType_Macro)
	{
		if (_LastSheetId != _SheetId.getSInt32())
		{
			updateActualType();
			_LastSheetId = _SheetId.getSInt32();
			_NeedSetup= true;
		}
	}

	// Manage over for brick
	if( _BrickOverable && (isMacro() || isSBrickOrSPhraseId() || isSPhrase()) )
	{
		const vector<CCtrlBase*> &rVB = CWidgetManager::getInstance()->getCtrlsUnderPointer ();
		uint32 i;
		for (i = 0; i < rVB.size(); ++i)
		if (rVB[i] == this)
		{
			_Over = true;
			break;
		}
		if (i == rVB.size())
			_Over = false;
	}


	// Display slot
	if (_DrawSlot)
		rVR.draw11RotFlipBitmap (_RenderLayer, _XReal, _YReal, 0, false, _DispSlotBmpId, CWidgetManager::getInstance()->getGlobalColorForContent());

	// Drag'N'Drop : display the selected slot bitmap if this slot accept the currently dragged element
	_CanDrop = false;
	if (_AHOnCanDrop != nullptr)
	if ((CWidgetManager::getInstance()->getCapturePointerLeft() != nullptr) && (CWidgetManager::getInstance()->getCapturePointerLeft() != this))
	{
		if ((CWidgetManager::getInstance()->getPointer()->getX() >= _XReal) &&
			(CWidgetManager::getInstance()->getPointer()->getX() < (_XReal + _WReal))&&
			(CWidgetManager::getInstance()->getPointer()->getY() > _YReal) &&
			(CWidgetManager::getInstance()->getPointer()->getY() <= (_YReal+ _HReal)))
		if (CWidgetManager::getInstance()->getCurrentWindowUnder() == CWidgetManager::getInstance()->getWindow(this))
		{
			CDBCtrlSheet *pCSSrc = dynamic_cast<CDBCtrlSheet*>(CWidgetManager::getInstance()->getCapturePointerLeft());
			if ((pCSSrc != nullptr) && pCSSrc->isDragged())
			{
				string params = string("src=") + pCSSrc->getId();
				if (!_AHCanDropParams.empty())
				{
					if ( CAHManager::getInstance()->getAHName(_AHOnCanDrop) == "lua")
					{
						params = _AHCanDropParams;
						strFindReplace(params, "%src", pCSSrc->getId());
					}
					else
					{
						string sTmp = _AHCanDropParams;
						params = sTmp + "|" + params;
					}
				}
				CAHManager::getInstance()->runActionHandler (_AHOnCanDrop, this, params);
			}
		}
	}

	drawSheet (_XReal+1, _YReal+1, isDragged() );

	// Draw the selection after the sheet. Important for spells because selection border is same size as spell square
	if (_CanDrop)
	{
		// decal layer because must drawn after Items/Brick in DXTC
		rVR.draw11RotFlipBitmap (_RenderLayer+1, _XReal, _YReal, 0, false, _DispSelSlotId, CWidgetManager::getInstance()->getGlobalColorForContent());
	}

	if (_RegenTickRange.EndTick != _RegenTickRange.StartTick)
	{
		if (!_LastSheetId)
		{
			_RegenTickRange = CTickRange();
			if (_RegenText)
			{
				delete _RegenText;
				_RegenText = nullptr;
				_RegenTextValue = 0;
			}
		}
		else
		{
			// Render regen texture in overlay, in clock wise order
			float amount = (LastGameCycle - _RegenTickRange.StartTick) / float(_RegenTickRange.EndTick - _RegenTickRange.StartTick);
			clamp(amount, 0.f, 1.f);

			sint32 texWidth;
			sint32 texHeight;
			uint32 frontTex = rVR.getSystemTextureId(CViewRenderer::RegenTexture);
			uint32 backTex = rVR.getSystemTextureId(CViewRenderer::RegenBackTexture);

			rVR.getTextureSizeFromId(frontTex, texWidth, texHeight);
			CQuadUV regenTris[5];
			uint numTris = buildPie(regenTris, 0.f, amount, texWidth);
			nlassert(numTris <= sizeofarray(regenTris));
			for (uint tri = 0; tri < numTris; ++tri)
			{
				rVR.drawQuad(_RenderLayer + 1, regenTris[tri], frontTex, CRGBA::White, false);
			}
			numTris = buildPie(regenTris, amount, 1.f, texWidth);
			nlassert(numTris <= sizeofarray(regenTris));
			for (uint tri = 0; tri < numTris; ++tri)
			{
				rVR.drawQuad(_RenderLayer + 1, regenTris[tri], backTex, CRGBA::White, false);
			}

			if (_RegenTextEnabled)
				drawRegenText();
		}
	}

	if (_NotifyAnimEndTime > T1)
	{
		if (!_LastSheetId)
		{
			_NotifyAnimEndTime = 0;
		}
		else
		{
			float animProgress = 1.f - float(_NotifyAnimEndTime - T1) / float(NOTIFY_ANIM_MS_DURATION);
			sint32 texId = rVR.getSystemTextureId(CViewRenderer::GlowStarTexture);
			if (texId != -1)
			{
				sint32 texWidth, texHeight;
				rVR.getTextureSizeFromId(texId, texWidth, texHeight);
				const float freq0 = 1.f;
				const float phase0 = 0.f;
				const float freq1 = -1.f;
				const float phase1 = 0.f;
				float scale = sqrtf(1.f - animProgress);
				drawRotatedQuad(rVR, float(NLMISC::Pi) * animProgress * freq0 + phase0, scale, _RenderLayer + 3, (uint32)texId, texWidth, texHeight);
				drawRotatedQuad(rVR, float(NLMISC::Pi) * animProgress * freq1 + phase1, scale, _RenderLayer + 3, (uint32)texId, texWidth, texHeight);
			}
		}
	}
}

// ----------------------------------------------------------------------------
void CDBCtrlSheet::drawRegenText()
{
	if (!_RegenText) {
		_RegenText = new CViewText(CViewBase::TCtorParam());
		_RegenText->setId(getId() + ":regen");
		_RegenText->setParent(_Parent);
		_RegenText->setOverflowText(std::string());
		_RegenText->setModulateGlobalColor(false);
		_RegenText->setMultiLine(true);
		_RegenText->setTextMode(CViewText::ClipWord);
		_RegenText->setFontSize(_RegenTextFontSize);
		_RegenText->setColor(_RegenTextColor);
		// do not set shadow if outline is set to avoid clearing it on draw (would call invalidate)
		_RegenText->setShadow(_RegenTextShadow && !_RegenTextOutline);
		_RegenText->setShadowOutline(false);
		_RegenText->setShadowColor(_RegenTextShadowColor);

		_RegenText->setActive(true);
		_RegenText->updateTextContext();
	}

	// TODO: 10 hardcoded (ticks in second)
	sint32 nextValue;
	if (_RegenTickRange.EndTick > LastGameCycle)
		nextValue = (_RegenTickRange.EndTick - LastGameCycle) / 10;
	else if (_RegenTextFctLua)
		nextValue = ((sint64)_RegenTickRange.EndTick - (sint64)LastGameCycle) / 10;
	else
		nextValue = 0;

	if (_RegenTextValue != nextValue)
	{
		_RegenTextValue = nextValue;
		if (_RegenTextFct.empty())
		{
			// format as "10m", "9'59", "59"
			if (_RegenTextValue > 600)
			{
				_RegenText->setText(toString("%dm", _RegenTextValue / 60));
			}
			else if (_RegenTextValue > 0)
			{
				if (_RegenTextValue < 60)
					_RegenText->setText(toString("%d", _RegenTextValue));
				else
					_RegenText->setText(toString("%d'%02d", _RegenTextValue / 60, _RegenTextValue % 60));
			}
			else
			{
				_RegenText->setText("");
			}
		}
		else
		{
			std::string fct;
			if (_RegenTextFctLua)
			{
				CCDBNodeBranch *root = getRootBranch();
				if (root)
					fct = toString("%s(%d, '%s')", _RegenTextFct.c_str(), _RegenTextValue, root->getFullName().c_str());
				else
					fct = toString("%s(%d, nil)", _RegenTextFct.c_str(), _RegenTextValue);
			}
			else
			{
				fct = toString("%s(%d)", _RegenTextFct.c_str(), _RegenTextValue);
			}

			// if using color tags in format, then RegenText color should be set to CRGBA::White
			// as tag color is modulated with main color
			std::string result;
			if (CInterfaceExpr::evalAsString(fct, result))
				_RegenText->setTextFormatTaged(result);
		}

		_RegenText->updateTextContext();
		// todo: posref
		// note: if x,y is moved outside icon area it might get cliped and not be visible (wreal/hreal == 0)
		_RegenText->setX(_WReal / 2 -_RegenText->getMaxUsedW() / 2);
		// move RegenTextY=0 to baseline
		_RegenText->setY(_RegenTextY - _RegenText->getFontLegHeight());
	}

	_RegenText->setXReal(_XReal + _RegenText->getX());
	_RegenText->setYReal(_YReal + _RegenText->getY());
	_RegenText->setRenderLayer(_RenderLayer+2);

	// TODO: create shader for this
	if (_RegenTextOutline)
	{
		// player.xml t_bonus_text template way of drawing
		sint x = _RegenText->getXReal();
		sint y = _RegenText->getYReal();

		_RegenText->setColor(_RegenTextShadowColor);
		_RegenText->setXReal(x-1); _RegenText->setYReal(y+0); _RegenText->draw();
		_RegenText->setXReal(x+1); _RegenText->setYReal(y+0); _RegenText->draw();
		_RegenText->setXReal(x+0); _RegenText->setYReal(y-1); _RegenText->draw();
		_RegenText->setXReal(x+0); _RegenText->setYReal(y+1); _RegenText->draw();

		_RegenText->setColor(_RegenTextColor);
		_RegenText->setXReal(x); _RegenText->setYReal(y);
		_RegenText->draw();
		_RegenText->draw();
	}
	else
	{
		_RegenText->draw();
		_RegenText->draw();
	}
}

// ----------------------------------------------------------------------------
void CDBCtrlSheet::drawRotatedQuad(CViewRenderer &vr, float angle, float scale, uint renderLayer, uint32 texId, sint32 texWidth, sint32 texHeight)
{
	NLMISC::CQuadUV quv;
	float cosA =  cosf(angle);
	float sinA =  sinf(angle);
	//
	quv.V0.set(_XReal + 0.5f * _WReal + 0.5f * scale * texWidth * (- cosA + sinA),
			   _YReal + 0.5f * _HReal + 0.5f * scale * texHeight * (- sinA - cosA), 0.5f);
	//
	quv.V1.set(_XReal + 0.5f * _WReal + 0.5f * scale * texWidth * (cosA + sinA),
			   _YReal + 0.5f * _HReal + 0.5f * scale * texHeight * (sinA - cosA), 0.5f);
	//
	quv.V2.set(_XReal + 0.5f * _WReal + 0.5f * scale * texWidth * (cosA - sinA),
			   _YReal + 0.5f * _HReal + 0.5f * scale * texHeight * (sinA + cosA), 0.5f);
	//
	quv.V3.set(_XReal + 0.5f * _WReal + 0.5f * scale * texWidth * (- cosA - sinA),
			   _YReal + 0.5f * _HReal + 0.5f * scale * texHeight * (- sinA + cosA), 0.5f);
	//
	quv.Uv0.set(0.f, 0.f);
	quv.Uv1.set(1.f, 0.f);
	quv.Uv2.set(1.f, 1.f);
	quv.Uv3.set(0.f, 1.f);
	//
	vr.drawQuad(renderLayer, quv, texId, CRGBA::White, true);
}


// ----------------------------------------------------------------------------
inline void CDBCtrlSheet::uvToScreen(float x, float y, CVector &screenPos, uint texSize) const
{
	screenPos.set(_XReal + texSize * x, _YReal + texSize * (1.f - y), 0.5f);
}


// ----------------------------------------------------------------------------
void CDBCtrlSheet::buildPieCorner(float angle, CUV &uv, CVector &pos, uint texSize) const
{
	float radAngle = angle * 2.f * float(NLMISC::Pi);
	// angle origin is at 12'o'clock
	float x = cosf(0.5f * float(NLMISC::Pi) - radAngle);
	float y = sinf(0.5f * float(NLMISC::Pi) - radAngle);
	// project on sides
	if (fabsf(y) > fabsf(x))
	{
		if (y > 0.f)
		{
			// top
			x /= y;
			y = 1.f;
		}
		else
		{
			// bottom
			x /= -y;
			y = -1.f;
		}
	}
	else
	{
		if (x > 0.f)
		{
			y /= x;
			x = 1.f;
		}
		else
		{
			y /= -x;
			x = -1.f;
		}
	}
	// remap to unit quad
	// (well we could have worked with tan() too, I find it simpler this way ....)
	uv.set(0.5f * x + 0.5f, 0.5f - 0.5f * y);
	uvToScreen(uv.U, uv.V, pos, texSize);
}

// ----------------------------------------------------------------------------
uint CDBCtrlSheet::buildPie(CQuadUV *triPtr, float startAngle, float endAngle, uint texSize)
{
	static volatile bool exit1 = false;
	nlassert(startAngle <= endAngle);
	const sint32 factor = 65536;
	const float invFactor = 1.f / factor;
	sint32 iCurr = (uint32) (startAngle * factor) ;
	sint32 iEnd = (uint32) (endAngle * factor);
	clamp(iCurr, 0, factor);
	clamp(iEnd, 0, factor);
	uint triCount = 0;
	CVector quadCenter;
	uvToScreen(0.5f, 0.5f, quadCenter, texSize);

	while (iCurr != iEnd)
	{
		sint32 iNext = iCurr + (factor / 4);
		iNext -= ((iNext - factor / 8) % (factor / 4)); // snap to nearest corner
		iNext = std::min(iNext, iEnd);
		// well, not really a quad, but we don't have yet simple triangles rendering in the ui
		triPtr->Uv0.set(0.5f, 0.5f);
		triPtr->V0 = quadCenter;
		buildPieCorner(iCurr * invFactor, triPtr->Uv3, triPtr->V3, texSize);
		buildPieCorner(iNext * invFactor, triPtr->Uv2, triPtr->V2, texSize);
		// turn a quad into a tri ... :/
		triPtr->Uv1 = triPtr->Uv0;
		triPtr->V1 = triPtr->V0;
		//
		iCurr = iNext;
		//
		++ triPtr;
		++ triCount;
	}
	return triCount;
}

// ----------------------------------------------------------------------------
// Modulate only if iconColor is not White.
static inline CRGBA	fastMulRGB(CRGBA sheetColor, CRGBA iconColor)
{
	// NB: the test here is more to avoid loss of precision when icon value is 255,255,255
	if(iconColor==CRGBA::White)
	{
		return sheetColor;
	}
	else
	{
		CRGBA	ret= sheetColor;		// copy alpha from sheetColor
		ret.modulateFromColorRGBOnly(sheetColor, iconColor);
		return ret;
	}
}

// ----------------------------------------------------------------------------
// True if the phrase is a special power with a taunt brick.
// Called for each drawn phrase while nothing is targeted: the root brick is tested first (one lookup),
// only the few bricks of a special power are walked.
static bool isTauntPhrase(const CSPhraseCom &phrase)
{
	CSBrickManager *pBM = CSBrickManager::getInstance();
	if (phrase.Bricks.empty())
		return false;
	const CSBrickSheet *rootBrick = pBM->getBrick(phrase.Bricks[0]);
	if (!rootBrick || !rootBrick->isSpecialPower())
		return false;
	for (uint i = 0; i < phrase.Bricks.size(); i++)
	{
		const CSBrickSheet *brick = pBM->getBrick(phrase.Bricks[i]);
		if (brick && brick->BrickFamily == BRICK_FAMILIES::BSFMA)
			return true;
	}
	return false;
}

// ----------------------------------------------------------------------------
void CDBCtrlSheet::drawSheet (sint32 x, sint32 y, bool draging, bool showSelectionBorder /*= true*/)
{
	CInterfaceManager *pIM = CInterfaceManager::getInstance();
	CViewRenderer &rVR = *CViewRenderer::getInstance();
	// The sheet is the slot-2
	sint32	wSheet= _WReal-2;
	sint32	hSheet= _HReal-2;

	// the sheet color is modulated by GlobalAlpha, but not by global RGB
	CRGBA	curSheetColor= _SheetColor;
	curSheetColor.A= ( (CWidgetManager::getInstance()->getGlobalColorForContent().A+1) * _SheetColor.A )>>8;
	// The "disp with no sheet" case is a bit different
	CRGBA	curNoSheetColor;
	if(_InterfaceColor)
		curNoSheetColor= CWidgetManager::getInstance()->getGlobalColorForContent();
	else
		curNoSheetColor= CRGBA(255,255,255, CWidgetManager::getInstance()->getGlobalColorForContent().A);

	// The gray color
	CRGBA	grayColor= CWidgetManager::getInstance()->getSystemOption(CWidgetManager::OptionCtrlSheetGrayColor).getValColor();
	CRGBA	redifyColor= CWidgetManager::getInstance()->getSystemOption(CWidgetManager::OptionCtrlSheetRedifyColor).getValColor();

	// The color of the number.
	CRGBA	numberColor;
	if(!_Useable)
	{
		// do not modulate color for redifyed color
		numberColor= redifyColor;
		numberColor.A= (uint8)(((uint32)redifyColor.A * (CWidgetManager::getInstance()->getGlobalColorForContent().A+1))>>8);
	}
	else if(_Grayed)
		numberColor.modulateFromColor(grayColor, CWidgetManager::getInstance()->getGlobalColorForContent());
	else
		numberColor= CWidgetManager::getInstance()->getGlobalColorForContent();

	// Different draws according to Sheet Type.
	switch (_ActualType)
	{
		case CCtrlSheetInfo::SheetType_Pact:
			setupPact();
			rVR.draw11RotFlipBitmap (_RenderLayer, x, y, 0, false, _DispBackBmpId, curSheetColor);
			rVR.draw11RotFlipBitmap (_RenderLayer, x, y, 0, false, _DispSheetBmpId, curSheetColor);
			if (_DispQuality != -1)
			{
				// For pact sheets, the quality gives the level of the sheet
				drawNumber(x+1, y+1, wSheet, hSheet, numberColor, _DispQuality+1);
			}
		break;
		case CCtrlSheetInfo::SheetType_Skill:
			rVR.draw11RotFlipBitmap (_RenderLayer, x, y, 0, false, rVR.getSystemTextureId(CViewRenderer::SkillTexture), curSheetColor);
		break;
		case CCtrlSheetInfo::SheetType_Item:
			setupItem();

			if(!_Useable)
				curSheetColor.modulateFromColor(redifyColor, curSheetColor);
			else if (_Grayed || _ItemWeared || _ItemBeastGrayed)
				curSheetColor.modulateFromColor(grayColor, curSheetColor);

			// if worned display an icon over the item's icon (a red cross for exemple)
			if (_Worned.getBool())
			{
				rVR.draw11RotFlipBitmap (_RenderLayer+1, x, y, 0, false, rVR.getSystemTextureId(CViewRenderer::ItemWornedTexture), curSheetColor);
			}

			// Display
			if ((_DispSheetBmpId == -1) || (draging && !_DuplicateOnDrag))
			{
				if(_DispNoSheetBmpId!=-1)
				{
					rVR.draw11RotFlipBitmap (_RenderLayer, x, y, 0, false, _DispNoSheetBmpId, curNoSheetColor);
				}
			}
			else
			{
				// Background and icon
				rVR.draw11RotFlipBitmap (_RenderLayer, x, y, 0, false, _DispBackBmpId, fastMulRGB(curSheetColor, _IconBackColor));
				rVR.draw11RotFlipBitmap (_RenderLayer, x, y, 0, false, _DispSheetBmpId, fastMulRGB(curSheetColor, _IconColor));

				// if an armour, draw colored part
				if (_PackedArmourColor != 0)
				{
					CRGBA armourCol;
					armourCol.setPacked(_PackedArmourColor);
					armourCol.modulateFromColor(curSheetColor, armourCol);
					rVR.draw11RotFlipBitmap (_RenderLayer, x, y, 0, false, _DispOverBmpId, armourCol);
					// decal layer because must drawn after Items/Brick in DXTC
					// NB: use OverColor, not Over2Color here. Because of hack in updateArmourColor()
					rVR.draw11RotFlipBitmap (_RenderLayer+1, x, y, 0, false, _DispOver2BmpId, fastMulRGB(curSheetColor, _IconOverColor));
				}
				else
				{
					// decal layer because must drawn after Items/Brick in DXTC
					rVR.draw11RotFlipBitmap (_RenderLayer+1, x, y, 0, false, _DispOverBmpId, fastMulRGB(curSheetColor, _IconOverColor));
					rVR.draw11RotFlipBitmap (_RenderLayer+1, x, y, 0, false, _DispOver2BmpId, fastMulRGB(curSheetColor, _IconOver2Color));
				}

#ifdef RYZOM_FORGE
				if (_ShowIconBuffs && 
#else
				if (
#endif
					!_BuffIcons.empty())
				{
					// there is max 4 icons
					sint32 hArea = (hSheet / 4);
					sint32 xIcon = x;
#ifdef RYZOM_FORGE
					// move buff icons up a row, quantity text is displayed on bottom-left corner
					sint32 yIcon = y + (_DispQuantity > 0 ? hArea : 0);
#else
					sint32 yIcon = y;
#endif
					for (uint i = 0; i < _BuffIcons.size(); ++i)
					{
						sint32 wIcon = _BuffIcons[i].IconW;
						sint32 hIcon = _BuffIcons[i].IconH;
						if (hIcon > hArea)
						{
							wIcon = wIcon * ((float)hArea / hIcon);
							hIcon = hArea;
						}
						rVR.drawRotFlipBitmap (_RenderLayer+1, xIcon, yIcon, wIcon, hIcon, 0, false, _BuffIcons[i].TextureId, fastMulRGB(curSheetColor, _BuffIcons[i].Color));
#ifdef RYZOM_FORGE
						xIcon += wIcon;
						// move up the row for 3rd/4th icon
						if (i % 3 == 1) {
							xIcon = x;
							yIcon += hIcon;
						}
#else
						xIcon += wIcon / 2;
						// move up the row for 3rd/4th icon
						if (i % 3 == 1) {
							xIcon = x;
							yIcon += hIcon / 2;
						}
#endif
					}
				}

				// Is the item enchanted ?
				sint32 enchant = _Enchant.getSInt32();
				if (enchant > 0)
				{
					// Yes draw the additionnal bitmap and the charge (number of enchanted spell we can launch with the enchanted item)
					enchant--;
					rVR.draw11RotFlipBitmap (_RenderLayer+1, x, y, 0, false, rVR.getSystemTextureId(CViewRenderer::ItemEnchantedTexture), curSheetColor);
					drawNumber(x+1, y-2+hSheet-rVR.getFigurTextureH(), wSheet, hSheet, numberColor, enchant, false);
				}

#ifdef RYZOM_FORGE
				if (_ShowIconBuffs && !_EnchantIcons.empty())
				{
					// draw icons in column of 3, top-right
					sint32 hArea = (hSheet / 3);
					sint32 xIcon = x + wSheet - 1;
					sint32 yIcon = y + hSheet - 1;
					sint32 yTop = yIcon;
					// 0 is expected to be background
					for (uint i = 1; i < _EnchantIcons.size(); ++i)
					{
						sint32 wIcon = _EnchantIcons[i].IconW;
						sint32 hIcon = _EnchantIcons[i].IconH;
						if (hIcon > hArea)
						{
							wIcon = wIcon * ((float)hArea / hIcon);
							hIcon = hArea;
						}
						// need to move x before draw because of right aligned
						if (i == 1)
						{
							xIcon -= wIcon;
						}
						yIcon -= hIcon;
						rVR.drawRotFlipBitmap(_RenderLayer + 1, xIcon, yIcon, wIcon, hIcon, 0, false, _EnchantIcons[0].TextureId, fastMulRGB(curSheetColor, _EnchantIcons[0].Color));
						rVR.drawRotFlipBitmap(_RenderLayer + 1, xIcon, yIcon, wIcon, hIcon, 0, false, _EnchantIcons[i].TextureId, fastMulRGB(curSheetColor, _EnchantIcons[i].Color));

						// the boost icons go over the enchant icons, by their order
						if ((i - 1) < _BoostIcons.size())
						{
							rVR.drawRotFlipBitmap(_RenderLayer + 2, xIcon + wIcon - _BoostIcons[i - 1].IconW, yIcon, _BoostIcons[i - 1].IconW, _BoostIcons[i - 1].IconH, 0, false, _BoostIcons[i - 1].TextureId, fastMulRGB(curSheetColor, _BoostIcons[i - 1].Color));
						}

						// move to new column as needed
						if (i % 3 == 0)
						{
							xIcon -= wIcon;
							yIcon = yTop;
						}
					}
				}
#endif

				// Draw Quality. -1 for lookandfeel. Draw it with global color
				if (_DispQuality != -1)
				{
					drawNumber(x-1,y+1,wSheet, hSheet, numberColor, _DispQuality);
				}
				// Draw Quantity
				if (_UseQuantity && _DispQuantity>-1)
				{
					sint32	crossId= rVR.getSystemTextureId(CViewRenderer::QuantityCrossTexture);
					sint32	crossW= rVR.getSystemTextureW(CViewRenderer::QuantityCrossTexture);
					// +1 for lookandfeel
					// draw the "x" bitmap. decal layer because must drawn after Items/Brick in DXTC
					rVR.draw11RotFlipBitmap (_RenderLayer+2, x+1, y+1, 0, false, crossId, curSheetColor);
					// draw the number next to it

					sint32 quantity = _DispQuantity;
					if (getLockValuePtr())
					{
						quantity -= getLockValuePtr()->getValue32();
					}
					drawNumber(x+1+crossW, y+1, wSheet, hSheet, curSheetColor, quantity, false);
				}

				// if a raw material for example, must add special icon text.
				displayCharBitmaps(_RenderLayer+2, x, y, curSheetColor);

				// Add the lock overlay if needed
				if (getLockedByOwner())
				{
					rVR.draw11RotFlipBitmap (_RenderLayer+1, x - 2, y + 8, 0, false, rVR.getSystemTextureId(CViewRenderer::ItemLockedByOwnerTexture), curSheetColor);
				}
			}
			break;
		// Action
		case CCtrlSheetInfo::SheetType_Macro:
			setupMacro();
			if ( ((_DispBackBmpId == -1) && (_DispOverBmpId == -1) && (_DispOver2BmpId == -1)) ||
				 (draging && isShortCut()) )
			{
				if(_DispNoSheetBmpId != -1)
					rVR.draw11RotFlipBitmap (_RenderLayer, x, y, 0, false, _DispNoSheetBmpId, curNoSheetColor);
			}
			else
			{
				if (_DispBackBmpId != -1)
					rVR.draw11RotFlipBitmap (_RenderLayer, x, y, 0, false, _DispBackBmpId, curSheetColor);
				if (_DispOverBmpId != -1)
					rVR.draw11RotFlipBitmap (_RenderLayer, x, y, 0, false, _DispOverBmpId, curSheetColor);
				if (_DispOver2BmpId != -1)
					rVR.draw11RotFlipBitmap (_RenderLayer, x, y, 0, false, _DispOver2BmpId, curSheetColor);

				// if the pointer is over the button
				if (_Over)
					// Draw -1,-1 because the slot over is 26x26
					rVR.draw11RotFlipBitmap (_RenderLayer+1,  x-1, y-1, 0, false, _TextureIdOver, curSheetColor );
			}
			// Display Macro Text
			{
				displayCharBitmaps(_RenderLayer+2, x, y, curSheetColor);
			}
			break;
		case CCtrlSheetInfo::SheetType_GuildFlag:
			setupGuildFlag();
			if (_UseGuildIcon)
			{
				sint32 guildFlagBmpId = -1;
				CFactionSheet* guildIconSheet = nullptr;
				if (_GuildIcon!=NLMISC::CSheetId::Unknown)
					guildIconSheet = dynamic_cast<CFactionSheet*>(SheetMngr.get(_GuildIcon));
				if (guildIconSheet != nullptr && !guildIconSheet->Icon.empty())
					guildFlagBmpId = rVR.getTextureIdFromName(guildIconSheet->Icon);
			//	else
			//		guildFlagBmpId = rVR.getTextureIdFromName("asc_unknown.tga");
				if (guildFlagBmpId != -1)
					rVR.draw11RotFlipBitmap (_RenderLayer, x, y, 0, false, guildFlagBmpId, curSheetColor);
			}
			else if (_MacroID == 0)
			{
				if(_DispNoSheetBmpId != -1)
					rVR.draw11RotFlipBitmap (_RenderLayer, x, y, 0, false, _DispNoSheetBmpId, curNoSheetColor);
			}
			else
			{
				CRGBA col;
				col = _SheetColor;
				col.modulateFromui (col, curSheetColor.A);
				col.A = curSheetColor.A;

				rVR.drawCustom (x, y, 32, 32, CUV(0,0), CUV(0.5f,1), CUV(0,0), CUV(1,1), col, _GuildMat);

				col= _IconColor;
				col.modulateFromui (col, curSheetColor.A);
				col.A = curSheetColor.A;

				rVR.drawCustom (x, y, 32, 32, CUV(0.5f,0), CUV(1,1), CUV(0,0), CUV(1,1), col, _GuildMat);

				// if the pointer is over the button
				if (_Over)
					// Draw -1,-1 because the slot over is 26x26
					rVR.draw11RotFlipBitmap (_RenderLayer+2,  x-1, y-1, 0, false, _TextureIdOver, curSheetColor );
			}
			break;
		case CCtrlSheetInfo::SheetType_Mission:
			setupMission();
			rVR.draw11RotFlipBitmap (_RenderLayer, x, y, 0, false, _DispBackBmpId, curSheetColor);
			rVR.draw11RotFlipBitmap (_RenderLayer, x, y, 0, false, _DispSheetBmpId, curSheetColor);
			break;
		// same drawing for sbrick and sphrase
		case CCtrlSheetInfo::SheetType_SBrick:
		case CCtrlSheetInfo::SheetType_SPhraseId:
		case CCtrlSheetInfo::SheetType_SPhrase:
		{
			switch(_ActualType)
			{
				case SheetType_SBrick : setupSBrick(); break;
				case SheetType_SPhraseId : setupSPhraseId(); break;
				case SheetType_SPhrase : setupSPhrase(); break;
				default: nlassert(true); break;
			}


			bool showOutOfRangeSymbol = false;
			bool forceGrayed = false;

			// for phrases, display special icon if a target is selected and if it is too far
			if (_ActualType == CCtrlSheetInfo::SheetType_SPhraseId)
			{
				sint32	phraseId = getSPhraseId();
				if (phraseId)
				{
					CSPhraseManager	*pPM= CSPhraseManager::getInstance();
					const CSPhraseCom	&phrase= pPM->getPhrase(phraseId);
					// get the phrase Data version, to check if it had changed.
					uint32 totalActionMalus = pPM->getTotalActionMalus(phrase);
					uint8 targetSlot = UserEntity->targetSlot();
					if (targetSlot < CLFECOMMON::INVALID_SLOT)
					{
						CEntityCL *target = EntitiesMngr.entity(targetSlot);
						if (target && UserEntity)
						{
							double dist2 = (target->pos() - UserEntity->pos()).sqrnorm();
							CSBrickManager	*pBM= CSBrickManager::getInstance();
							CSBrickSheet	*rootBrick = nullptr;
							if(phrase.Bricks.size())
								rootBrick= pBM->getBrick(phrase.Bricks[0]);
							//
							if(rootBrick && rootBrick->isMagic())
							{
								// offensive magic can be used against an ennemy only
								if(rootBrick->ActionNature == ACTNATURE::OFFENSIVE_MAGIC)
								{
									forceGrayed = !target->isEnemy();
								}
								else
								{

									bool isPrimalMagic = false;
									uint	i;
									for(i=0;i<phrase.Bricks.size();i++)
									{
										CSBrickSheet	*brick= pBM->getBrick(phrase.Bricks[i]);
										if(brick && brick->BrickFamily == BRICK_FAMILIES::BMSTEA)
										{
											isPrimalMagic = true;
											break;
										}
									}

									if (!isPrimalMagic)
									{
										forceGrayed = !(target->isPlayer() && target->isFriend());
									}
									else
									{
										forceGrayed = false;
									}

								}

								if (!forceGrayed)
								{
									sint phraseRange;
									sint rangeMalus;
									pPM->getPhraseMagicRange(phrase, totalActionMalus, phraseRange, rangeMalus);
									double rangeDist = (float) (phraseRange + rangeMalus);
									if (phraseRange != 0) // if range is '0' then it is a 'self' action
									{
										rangeDist += 0.5 + target->getSheetScale() * target->getSheetColRadius(); // player radius
										if (dist2 > rangeDist * rangeDist)
										{
											showOutOfRangeSymbol = true;
										}
									}
								}
							}
							else if(rootBrick && rootBrick->isCombat())
							{
								forceGrayed = target->isNeutral();
							}
							else if(rootBrick && rootBrick->isSpecialPower())
							{
								bool isTaunt = false;

								uint	maxRange= 255;
								uint	i;
								for(i=0;i<phrase.Bricks.size();i++)
								{
									CSBrickSheet	*brick= pBM->getBrick(phrase.Bricks[i]);
									if (brick)
									{
										maxRange= min(maxRange, (uint)brick->MaxRange);
										if(brick->BrickFamily == BRICK_FAMILIES::BSFMA)
										{
											// a taunt is for an attackable creature or NPC: the server refuses it on any player
											forceGrayed = target->isNeutral() || target->isPlayer() || target->isUser();
											isTaunt = true;
										}
									}
								}

								if (isTaunt && !forceGrayed)
								{
										double rangeDist = (float) maxRange;
										rangeDist += 0.5 + target->getSheetScale() * target->getSheetColRadius(); // player radius
										if (dist2 > rangeDist * rangeDist)
										{
											showOutOfRangeSymbol = true;
										}
								}
							}
						}
					}
					// a taunt needs a target: the server refuses it without one
					if ((targetSlot >= CLFECOMMON::INVALID_SLOT || EntitiesMngr.entity(targetSlot) == NULL) && isTauntPhrase(phrase))
						forceGrayed = true;
					// in every cases, test against current gauges to see if the action is possible
					if (UserEntity)
					{
						sint cost;
						sint costMalus;
						CBarManager &bm = *CBarManager::getInstance();
						//
						pPM->getPhraseHpCost(phrase, totalActionMalus, cost, costMalus);
						if (cost > bm.getUserScore(SCORES::hit_points)) forceGrayed = true;
						//
						pPM->getPhraseSapCost(phrase, totalActionMalus, cost, costMalus);
						if (cost > bm.getUserScore(SCORES::sap)) forceGrayed = true;
						//
						pPM->getPhraseStaCost(phrase, totalActionMalus, cost, costMalus);
						if (cost > bm.getUserScore(SCORES::stamina)) forceGrayed = true;
						//
						pPM->getPhraseFocusCost(phrase, totalActionMalus, cost, costMalus);
						if (cost > bm.getUserScore(SCORES::focus)) forceGrayed = true;
					}
				}
			}


			if(!_Useable)
				curSheetColor.modulateFromColor(redifyColor, curSheetColor);
			else if(_Grayed || forceGrayed)
				curSheetColor.modulateFromColor(grayColor, curSheetColor);

			// display even if draging, fut for memory: act like shortcut
			if (_DispSheetBmpId == -1 || (draging && isShortCut()))
			{
				if(_DispNoSheetBmpId!=-1)
				{
					rVR.draw11RotFlipBitmap (_RenderLayer, x, y, 0, false, _DispNoSheetBmpId, curNoSheetColor);
				}
			}
			else
			{
				// center the brick (because may be in an item slot when sheetType is auto)
				sint32 px = x + ((_W - 2) / 2) - (BrickSheetWidth / 2);
				sint32 py = y + ((_H - 2) / 2) - (BrickSheetHeight / 2);

				// The brick must drawn in 24x24 even if bitmap is an item-like (MP knowledge bricks for example)
				rVR.drawRotFlipBitmap (_RenderLayer, px, py, BrickSheetWidth, BrickSheetHeight, 0, false, _DispBackBmpId, fastMulRGB(curSheetColor, _IconBackColor));
				rVR.drawRotFlipBitmap (_RenderLayer, px, py, BrickSheetWidth, BrickSheetHeight, 0, false, _DispSheetBmpId, fastMulRGB(curSheetColor, _IconColor));
				// decal layer because must drawn after Items/Brick in DXTC
				rVR.drawRotFlipBitmap (_RenderLayer+1, px, py, BrickSheetWidth, BrickSheetHeight, 0, false, _DispOverBmpId, fastMulRGB(curSheetColor, _IconOverColor));
				rVR.drawRotFlipBitmap (_RenderLayer+1, px, py, BrickSheetWidth, BrickSheetHeight, 0, false, _DispOver2BmpId, fastMulRGB(curSheetColor, _IconOver2Color));
				// Draw Quality. -1 for lookandfeel.
				if( _ActualType == CCtrlSheetInfo::SheetType_SBrick )
				{
					if (_UseQuality && _MustDisplayLevel) drawNumber(px-1,py+1,BrickSheetWidth, BrickSheetHeight, curSheetColor, _DispLevel);
				}
				else
				{
					// Display SPhrase Icon Name
					displayCharBitmaps(_RenderLayer+1, x, y, curSheetColor);
				}
				// if the pointer is over the button
				if (_Over)
					// Draw -1,-1 because the slot over is 26x26
					rVR.draw11RotFlipBitmap (_RenderLayer+1,  x-1, y-1, 0, false, _TextureIdOver, curSheetColor );
			}

			if (showOutOfRangeSymbol)
			{
				rVR.draw11RotFlipBitmap (_RenderLayer+1,  x, y, 0, false, rVR.getSystemTextureId(CViewRenderer::OutOfRangeTexture), CRGBA::White);
			}
		}
		break;
		case CCtrlSheetInfo::SheetType_OutpostBuilding:
			setupOutpostBuilding();
			if (_DispBackBmpId != -1)
				rVR.draw11RotFlipBitmap (_RenderLayer, x, y, 0, false, _DispBackBmpId, curSheetColor);
			if (_DispSheetBmpId != -1)
				rVR.draw11RotFlipBitmap (_RenderLayer, x, y, 0, false, _DispSheetBmpId, curSheetColor);
			if (_DispOverBmpId != -1)
				rVR.draw11RotFlipBitmap (_RenderLayer, x, y, 0, false, _DispOverBmpId, curSheetColor);
			displayCharBitmaps(_RenderLayer+2, x, y, curSheetColor);
			break;
		default:
			break;
	}

	if (showSelectionBorder)
	{
		if (!isDragged() || (isDragged() && _DuplicateOnDrag))
		{
			// draw selection border if this sheet is selected
			if (_SheetSelectionGroup != -1) // is this sheet selectable ?
			{   // yes, check if it is selected
				const CCtrlSheetSelection &css = CWidgetManager::getInstance()->getParser()->getCtrlSheetSelection();
				const CSheetSelectionGroup *ssg = css.getGroup(_SheetSelectionGroup);
				if (ssg)
				{
					// test is the selection group is active and if this item is selected
					if (ssg->isActive() && _CurrSelection == this)
					{
						// compute middle of the slot
						sint32 middleX = _XReal + (_WReal >> 1);
						sint32 middleY = _YReal + (_HReal >> 1);
						sint32 tw = ssg->getTextureWidth();
						sint32 th = ssg->getTextureHeight();
						// we are selected -> draw the selection border
						CRGBA color = ssg->getColor();
						if (ssg->isGlobalColorEnabled())
						{
							color.modulateFromColor(color, CWidgetManager::getInstance()->getGlobalColorForContent());
						}
						// decal layer because must drawn after Items/Brick in DXTC
						rVR.draw11RotFlipBitmap (_RenderLayer+1, middleX - (tw >> 1), middleY - (th >> 1), 0, false, ssg->getTextureIndex(), color);
					}
				}
			}
		}
	}
}

// ----------------------------------------------------------------------------
sint32 CDBCtrlSheet::drawNumber(sint32 x, sint32 y, sint32 wSheet, sint32 /* hSheet */, CRGBA color, sint32 value, bool rightAlign)
{
	CInterfaceManager *pIM = CInterfaceManager::getInstance();
	CViewRenderer &rVR = *CViewRenderer::getInstance();
	sint32	wDigit= rVR.getFigurTextureW();
	sint32	hDigit= rVR.getFigurTextureH();

	sint32 totalWidth = 0;

	if (value > -1)
	{
		// compute start pos
		sint32	units = value;
		sint32	pos;
		if(rightAlign)
			pos= wSheet-wDigit;
		else
		{
			// compute number of digits to display
			pos= 0;
			uint	numDigits= 0;
			do
			{
				units = units / 10;
				numDigits++;
			}
			while (units != 0);
			// so pos is:
			pos= numDigits*wDigit - wDigit;
		}
		// display digits
		units = value;
		do
		{
			sint32 unitsID = rVR.getFigurTextureId (units % 10);
			// decal layer because must drawn after Items/Brick in DXTC
			rVR.drawRotFlipBitmap (_RenderLayer+2, x+pos, y, wDigit, hDigit, 0, false, unitsID, color);
			units = units / 10;
			pos-= wDigit;
			totalWidth += wDigit;
		}
		while (units != 0);
		return totalWidth;
	}
	return -1;
}

// ----------------------------------------------------------------------------
bool CDBCtrlSheet::handleEvent (const NLGUI::CEventDescriptor &event)
{
	if (CCtrlBase::handleEvent(event)) return true;
	CInterfaceManager *pIM = CInterfaceManager::getInstance();
	if (event.getType() == NLGUI::CEventDescriptor::mouse)
	{
		const NLGUI::CEventDescriptorMouse &eventDesc = (const NLGUI::CEventDescriptorMouse &)event;

		// Handle drag'n'drop
		if (CWidgetManager::getInstance()->getCapturePointerLeft() == this)
		{
			if (eventDesc.getEventTypeExtended() == NLGUI::CEventDescriptorMouse::mouseleftdown && !isDragged())
			{
				_DragX = eventDesc.getX();
				_DragY = eventDesc.getY();
			}

			bool validClic = false;
			if (_DispSheetBmpId!=-1)
			{
				// Cannot drag if grayed (LOCKED or LATENT)!. Still can drag a shortcut
				if (asItemSheet() && asItemSheet()->Stackable > 1 && _UseQuantity)
				{
					validClic = isDraggable() && !isDragged() && (getQuantity() > 0);
					validClic = validClic && (!getItemWeared());
				}
				else
				{
					validClic = isDraggable() && !isDragged() && ((!getItemWeared()&&!getGrayed()) || isShortCut());
				}
			}
			if (_Type == SheetType_Macro)
			{
				validClic = isDraggable();
			}

			// posssibly check AH to see if really can draging
			if (validClic && _AHOnCanDrag != nullptr)
			{
				_TempCanDrag= true;
				CAHManager::getInstance()->runActionHandler (_AHOnCanDrag, this, _AHCanDragParams);
				validClic= _TempCanDrag;
			}

			if (validClic)
			{
				if ((abs(_DragX-eventDesc.getX()) > 5) || (abs(_DragY-eventDesc.getY()) > 5))
				{
					_DeltaDragX= _DragX-(_XReal+1);
					_DeltaDragY= _DragY-(_YReal+1);
					if (_DeltaDragX > _WReal) _DeltaDragX = _WReal;
					if (_DeltaDragY > _HReal) _DeltaDragY = _HReal;
					setDragged( true );
					setDraggedSheet( this );
					// the drag of the inventory is the one an item slot or list starts in its ondrag (inv_drag); any other
					// drag, as that of an exchange slot, has none
					getInventory().endDrag();

					if (_AHOnDrag != nullptr)
					{
						CAHManager::getInstance()->runActionHandler (_AHOnDrag, this, _AHDragParams);
					}
				}
			}

			if (isDragged())
			{
				// If mouse left up, must end the Drag
				if (eventDesc.getEventTypeExtended() == NLGUI::CEventDescriptorMouse::mouseleftup)
				{
					bool handled = false;
					// where the drop went, for a control tool that dragged the slot
					string dropOn;
					bool dropTakes = false;
					// get the ctrl under the drop
					const vector<CCtrlBase*> &rCUP = CWidgetManager::getInstance()->getCtrlsUnderPointer();
					CDBCtrlSheet *pCSdest = nullptr;
					for (uint32 i = 0; i < rCUP.size(); ++i)
					{
						CCtrlBase *pCB = rCUP[i];
						if (pCB != this)
						{
							CDBCtrlSheet *pCS = dynamic_cast<CDBCtrlSheet*>(pCB);
							pCSdest = pCS;
							if (pCSdest != nullptr)
								break;
						}
					}

					// if ctrl exist
					if (pCSdest != nullptr)
					{
						dropOn = pCSdest->getId();
						dropTakes = pCSdest->_AHOnDrop != nullptr && pCSdest->_AHOnCanDrop != nullptr;
						// dest have a drop action and have a drop request?
						if(pCSdest->_AHOnDrop != nullptr && pCSdest->_AHOnCanDrop != nullptr)
						{
							// test if can drop me on dest
							pCSdest->_CanDrop= false;
							string params = string("src=") + _Id;
							if (!pCSdest->_AHCanDropParams.empty())
							{
								if (CAHManager::getInstance()->getAHName(pCSdest->_AHOnCanDrop) == "lua")
								{
									params = pCSdest->_AHCanDropParams;
									strFindReplace(params, "%src", _Id);
								}
								else
								{
									string sTmp = pCSdest->_AHCanDropParams;
									params = sTmp + "|" + params;
								}
							}
							CAHManager::getInstance()->runActionHandler (pCSdest->_AHOnCanDrop, pCSdest, params);

							// Drop only if canDrop.
							if(pCSdest->_CanDrop)
							{
								// build params
								string params = string("src=") + _Id;
								if (!pCSdest->_AHDropParams.empty())
								{
									if (CAHManager::getInstance()->getAHName(pCSdest->_AHOnDrop) == "lua")
									{
										params = pCSdest->_AHDropParams;
										strFindReplace(params, "%src", _Id);
									}
									else
									{
										string sTmp = pCSdest->_AHDropParams;
										params = sTmp + "|" + params;// must copy 'drop' params at start because it could be the name of a procedure
									}
								}
								// call action
								CAHManager::getInstance()->runActionHandler (pCSdest->_AHOnDrop, pCSdest, params);
								handled = true;
							}
							else if (pCSdest->_AHOnDropRefused != nullptr)
							{
								// let the slot tell why it refused; the source still gets its oncannotdrop below
								string params = string("src=") + _Id;
								if (!pCSdest->_AHDropRefusedParams.empty())
								{
									if (CAHManager::getInstance()->getAHName(pCSdest->_AHOnDropRefused) == "lua")
									{
										params = pCSdest->_AHDropRefusedParams;
										strFindReplace(params, "%src", _Id);
									}
									else
									{
										params = pCSdest->_AHDropRefusedParams.toString() + "|" + params;
									}
								}
								CAHManager::getInstance()->runActionHandler(pCSdest->_AHOnDropRefused, pCSdest, params);
							}
						}
					}
					else // If slot not found try to drop on a list
					{
						// get the list under the drop
						const vector<CInterfaceGroup*> &rGUP = CWidgetManager::getInstance()->getGroupsUnderPointer();
						CDBGroupListSheet *pList = nullptr;
						CDBGroupListSheetText *pTextList = nullptr;
						for (uint32 i = 0; i < rGUP.size(); ++i)
						{
							pList = dynamic_cast<CDBGroupListSheet*>(rGUP[i]);
							if (pList != nullptr)
								if (pList->getCanDrop())
									break;

							pTextList = dynamic_cast<CDBGroupListSheetText*>(rGUP[i]);
							if (pTextList != nullptr)
								if (pTextList->getCanDrop())
									break;
						}

						if ((pList != nullptr) || (pTextList != nullptr))
						{
							const CCtrlSheetInfo &dropInfo = pList != nullptr ? pList->getCtrlSheetInfo() : pTextList->getCtrlSheetInfo();
							dropOn = pList != nullptr ? pList->getId() : pTextList->getId();
							dropTakes = dropInfo._AHOnDrop != nullptr && dropInfo._AHOnCanDrop != nullptr;
							if (pList != nullptr)
							if (pList->getCtrlSheetInfo()._AHOnDrop != nullptr && pList->getCtrlSheetInfo()._AHOnCanDrop != nullptr)
							{
								pList->setCanDrop(false);
								string params = string("src=") + _Id;
								if (!pList->getCtrlSheetInfo()._AHCanDropParams.empty())
								{
									if (CAHManager::getInstance()->getAHName(pList->getCtrlSheetInfo()._AHOnCanDrop) == "lua")
									{
										params = pList->getCtrlSheetInfo()._AHCanDropParams;
										strFindReplace(params, "%src", _Id);
									}
									else
									{
										string sTmp = pList->getCtrlSheetInfo()._AHCanDropParams;
										params = sTmp + "|" + params;
									}
								}
								CAHManager::getInstance()->runActionHandler (pList->getCtrlSheetInfo()._AHOnCanDrop, pList, params);

								// Drop only if canDrop.
								if(pList->getCanDrop())
								{
									// build params
									string params = string("src=") + _Id;
									if (!pList->getCtrlSheetInfo()._AHDropParams.empty())
									{
										if (CAHManager::getInstance()->getAHName(pList->getCtrlSheetInfo()._AHOnDrop) == "lua")
										{
											params = pList->getCtrlSheetInfo()._AHDropParams;
											strFindReplace(params, "%src", _Id);
										}
										else
										{
											string sTmp = pList->getCtrlSheetInfo()._AHDropParams;
											params = sTmp + "|" + params; // must copy 'drop' params at start because it could be the name of a procedure
										}
									}
									// call action
									CAHManager::getInstance()->runActionHandler (pList->getCtrlSheetInfo()._AHOnDrop, pList, params);
									handled = true;
								}
							}

							if (pTextList != nullptr)
							if (pTextList->getCtrlSheetInfo()._AHOnDrop != nullptr && pTextList->getCtrlSheetInfo()._AHOnCanDrop != nullptr)
							{
								pTextList->setCanDrop(false);
								string params = string("src=") + _Id;
								if (!pTextList->getCtrlSheetInfo()._AHCanDropParams.empty())
								{
									string sTmp = pTextList->getCtrlSheetInfo()._AHCanDropParams;
									params = sTmp + "|" + params;
								}
								CAHManager::getInstance()->runActionHandler (pTextList->getCtrlSheetInfo()._AHOnCanDrop, pTextList, params);

								// Drop only if canDrop.
								if(pTextList->getCanDrop())
								{
									// build params
									string params = string("src=") + _Id;
									if (!pTextList->getCtrlSheetInfo()._AHDropParams.empty())
									{
										string sTmp = pTextList->getCtrlSheetInfo()._AHDropParams;
										params = sTmp + "|" + params; // must copy 'drop' params at start because it could be the name of a procedure
									}
									// call action
									CAHManager::getInstance()->runActionHandler (pTextList->getCtrlSheetInfo()._AHOnDrop, pTextList, params);
									handled = true;
								}
							}

						}
					}

					const bool taken = handled;
					if (!handled && _AHOnCannotDrop != nullptr)
					{
						CAHManager::getInstance()->runActionHandler (_AHOnCannotDrop, this, _AHCannotDropParams);
						handled = true;
					}
					ClientCtrl::sheetDropped(_Id, dropOn, dropTakes, taken, !taken && _AHOnCannotDrop != nullptr ? CAHManager::getInstance()->getAHName(_AHOnCannotDrop) : string());

					// In all case, quit
					setDragged( false );
					setDraggedSheet(nullptr);
					// and the drag of the inventory ends with it: only inv_drop and inv_cannot_drop ended it, so an item of
					// the bag dropped on an exchange slot left it on, and the bag then took the next drag of a give slot
					// and ignored it, the item staying in the exchange
					getInventory().endDrag();
					// In call case, end of drag => consider handled to not call another action
					return true;
				}
			}
		}

		// If we are dragging, no more event on us
		if(isDragged())
			return false; // true;

		// The middle button puts an item of the bag in the apartment or the guild hall while one of them is open. It is
		// not taken at any other time: it turns the camera behind the player.
		if (eventDesc.getEventTypeExtended() == NLGUI::CEventDescriptorMouse::mousemiddledown)
		{
			return getType() == CCtrlSheetInfo::SheetType_Item && getSheetId() != 0 && !getGrayed() && !getItemWeared()
			    && CCtrlDraggable::getDraggedSheet() == nullptr
			    && startsWithCaseInsensitiveAscii(getSheet(), "LOCAL:INVENTORY:BAG:")
			    && getInventory().getOpenStorage() != INVENTORIES::UNDEFINED;
		}

		// Mouse events that must be done over the control
		if (!((eventDesc.getX() >= _XReal) &&
			(eventDesc.getX() < (_XReal + _WReal))&&
			(eventDesc.getY() > _YReal) &&
			(eventDesc.getY() <= (_YReal+ _HReal))))
			return false;

		if (eventDesc.getEventTypeExtended() == NLGUI::CEventDescriptorMouse::mouseleftup)
		{
			CInterfaceManager *pIM = CInterfaceManager::getInstance();
			if (CWidgetManager::getInstance()->getCapturePointerLeft() != this)
				return false;

			// RunAction
			if(_AHOnLeftClick != nullptr)
				CAHManager::getInstance()->runActionHandler (_AHOnLeftClick, this, _AHLeftClickParams);
			// Run Menu (if item is not being dragged)
			if (!_ListMenuLeft.empty() && dynamic_cast< CDBCtrlSheet* >( CCtrlDraggable::getDraggedSheet() ) == nullptr)
			{
				if (getSheetId() != 0)
				{
					_CurrMenuSheet = this;
					CWidgetManager::getInstance()->enableModalWindow (this, _ListMenuLeft);
				}
			}
			// Always return true on LeftClick.
			return true;
		}

		if (eventDesc.getEventTypeExtended() == NLGUI::CEventDescriptorMouse::mouserightdown)
		{
			return true;
		}

		if (eventDesc.getEventTypeExtended() == NLGUI::CEventDescriptorMouse::mouserightup)
		{
			bool	handled= false;
			CInterfaceManager *pIM = CInterfaceManager::getInstance();
			if (CWidgetManager::getInstance()->getCapturePointerRight() != this)
				return false;

			// RunAction
			if(_AHOnRightClick != nullptr)
			{
				handled= true;
				CAHManager::getInstance()->runActionHandler (_AHOnRightClick, this, _AHRightClickParams);
			}
			// Run Menu (if item is not being dragged)
			if (!_ListMenuRight.empty() || !_ListMenuRightEmptySlot.empty())
			{
				handled= true;
				// There must be no dragged sheet
				if( dynamic_cast< CDBCtrlSheet* >( CCtrlDraggable::getDraggedSheet() ) == nullptr)
				{
					// if a macro, don't test if Sheet==0
					if ( isMacro() || getSheetId() != 0)
					{
						if(!_ListMenuRight.empty())
						{
							_CurrMenuSheet = this;
							CWidgetManager::getInstance()->enableModalWindow (this, _ListMenuRight);
						}
					}
					// if sheetId==0, then may open the other menu
					else
					{
						if(!_ListMenuRightEmptySlot.empty())
						{
							_CurrMenuSheet = this;
							CWidgetManager::getInstance()->enableModalWindow (this, _ListMenuRightEmptySlot);
						}
					}
				}
			}
			// If not handled here, ret to parent
			return handled;
		}

		if (eventDesc.getEventTypeExtended() == NLGUI::CEventDescriptorMouse::mousemiddleup)
		{
			CAHManager::getInstance()->runActionHandler("move_to_open_storage", this);
			return true;
		}
	}
	return false;
}


// ----------------------------------------------------------------------------
CCDBNodeBranch *CDBCtrlSheet::getRootBranch() const
{
	if (_SheetId.getNodePtr())
	{
		return _SheetId.getNodePtr()->getParent();
	}
	return nullptr;
}


// ***************************************************************************
static void	swapDBProps(CCDBNodeLeaf *a, CCDBNodeLeaf *b)
{
	if(!a || !b)
		return;
	sint32	val= a->getValue32();
	a->setValue32(b->getValue32());
	b->setValue32(val);
}

// ***************************************************************************
void	CDBCtrlSheet::swapSheet(CDBCtrlSheet *other)
{
	sint32	sheetId= other->_SheetId.getSInt32();
	other->_SheetId.setSInt32(_SheetId.getSInt32());
	_SheetId.setSInt32(sheetId);
	// For Items try to swap all other infos
	if(_ActualType==SheetType_Item)
	{
		// quantity
		_Quantity.swap32(other->_Quantity);
		_Quality.swap32(other->_Quality);
		_NameId.swap32(other->_NameId);
		_Enchant.swap32(other->_Enchant);

		// swap the other props only if the DB exist in the 2 version. else no-op
		swapDBProps(_UserColor, other->_UserColor);
		swapDBProps(getItemCharacBuffsPtr(), other->getItemCharacBuffsPtr());
		swapDBProps(getItemAccessPtr(), other->getItemAccessPtr());
		swapDBProps(getItemLockedPtr(), other->getItemLockedPtr());
		swapDBProps(getItemWeightPtr(), other->getItemWeightPtr());
		swapDBProps(getItemInfoVersionPtr(), other->getItemInfoVersionPtr());
		swapDBProps(getItemRMClassTypePtr(), other->getItemRMClassTypePtr());
		swapDBProps(getItemRMFaberStatTypePtr(), other->getItemRMFaberStatTypePtr());
		swapDBProps(getItemPrerequisitValidPtr(), other->getItemPrerequisitValidPtr());
#ifdef RYZOM_FORGE
		for (uint i = 0; i < BRICK_ID_PACKING::NbEnchantIconValues; ++i)
			swapDBProps(getItemEnchantIconsPtr(i), other->getItemEnchantIconsPtr(i));
		swapDBProps(getItemSerialPtr(), other->getItemSerialPtr());
		swapDBProps(getItemCreateTimePtr(), other->getItemCreateTimePtr());
#endif
	}
}

// ***************************************************************************
void CDBCtrlSheet::setCurrSelection(CDBCtrlSheet *selected)
{
	_CurrSelection = selected;
	NLGUI::CDBManager::getInstance()->getDbProp("UI:SELECTED_ITEM_SHEET_ID:SHEET")->setValue64(selected ? selected->getSheetId() : 0);
	NLGUI::CDBManager::getInstance()->getDbProp("UI:SELECTED_ITEM_SHEET_ID:QUALITY")->setValue64(selected ? selected->getQuality() : 0);
	NLGUI::CDBManager::getInstance()->getDbProp("UI:SELECTED_ITEM_SHEET_ID:SLOT_TYPE")->setValue64(selected ? selected->getBehaviour() : 0);
	// set the selection group in the db
	NLGUI::CDBManager::getInstance()->getDbProp("UI:SELECTED_ITEM_SELECTION_GROUP")->setValue64(selected ? selected->getSelectionGroup() : -1);
}

// ***************************************************************************
const std::string &CDBCtrlSheet::getSelectionGroupAsString() const
{
	CInterfaceManager *im = CInterfaceManager::getInstance();
	const CCtrlSheetSelection &css = CWidgetManager::getInstance()->getParser()->getCtrlSheetSelection();
	const CSheetSelectionGroup *csg = css.getGroup(_SheetSelectionGroup);
	static const string emptyStr;
	return csg ? csg->getName() : emptyStr;
}

// ***************************************************************************
sint32 CDBCtrlSheet::getNonLockedQuantity() const
{
	sint32 nonLockedQt = getQuantity();
	CCDBNodeLeaf *lockedPtr = getItemLockedPtr();
	if (lockedPtr != nullptr)
		nonLockedQt -= lockedPtr->getValue32();
	if (nonLockedQt < 0)
		nonLockedQt = 0;
	return nonLockedQt;
}

// ***************************************************************************
const CItemSheet *CDBCtrlSheet::asItemSheet() const
{
	updateActualType();
	if( _ActualType!=SheetType_Item )
		return nullptr;

	CEntitySheet *sheet  = SheetMngr.get(CSheetId(getSheetId()));
	if (sheet && sheet->type() == CEntitySheet::ITEM)
	{
		return (CItemSheet *) sheet;
	}
	return nullptr;
}

// ***************************************************************************
const CPactSheet *CDBCtrlSheet::asPactSheet() const
{
	updateActualType();
	if( _ActualType!=SheetType_Pact )
		return nullptr;

	CEntitySheet *sheet  = SheetMngr.get(CSheetId(getSheetId()));
	if (sheet && sheet->type() == CEntitySheet::PACT)
	{
		return (CPactSheet *) sheet;
	}
	return nullptr;
}

// ***************************************************************************
const CSBrickSheet *CDBCtrlSheet::asSBrickSheet() const
{
	updateActualType();
	if( _ActualType!=SheetType_SBrick )
		return nullptr;

	CEntitySheet *sheet  = SheetMngr.get(CSheetId(getSheetId()));
	if (sheet && sheet->type() == CEntitySheet::SBRICK)
	{
		return (CSBrickSheet *) sheet;
	}
	return nullptr;
}

// ***************************************************************************
const CSPhraseSheet	*CDBCtrlSheet::asSPhraseSheet() const
{
	updateActualType();
	if( _ActualType!=SheetType_SPhrase )
		return nullptr;

	CEntitySheet *sheet  = SheetMngr.get(CSheetId(getSheetId()));
	if (sheet && sheet->type() == CEntitySheet::SPHRASE)
	{
		return (CSPhraseSheet *) sheet;
	}
	return nullptr;
}

// ***************************************************************************
const COutpostBuildingSheet *CDBCtrlSheet::asOutpostBuildingSheet() const
{
	updateActualType();
	if (_ActualType != SheetType_OutpostBuilding)
		return nullptr;

	CEntitySheet *sheet  = SheetMngr.get(CSheetId(getSheetId()));
	if (sheet && sheet->type() == CEntitySheet::OUTPOST_BUILDING)
	{
		return (COutpostBuildingSheet *) sheet;
	}
	return nullptr;
}

// ***************************************************************************
void	CDBCtrlSheet::getContextHelp(std::string &help) const
{
	if (getType() == CCtrlSheetInfo::SheetType_Skill)
	{
		// just show the name of the skill
		// the sheet id is interpreted as a skill enum
		help= STRING_MANAGER::CStringManagerClient::getSkillLocalizedName( (SKILLS::ESkills)_SheetId.getSInt32() );
	}
	else if(getType() == CCtrlSheetInfo::SheetType_Macro)
	{
		help = _ContextHelp;
		const CMacroCmd *macro = CMacroCmdManager::getInstance()->getMacroFromMacroID(getMacroId());
		if (!macro)
			return;

		string macroName = macro->Name;
		if (macroName.empty())
			macroName = CI18N::get("uiNotAssigned");

		string assignedTo = macro->Combo.toString();
		if (assignedTo.empty())
			assignedTo = CI18N::get("uiNotAssigned");

		string dispText;
		string dispCommands;
		const CMacroCmdManager *pMCM = CMacroCmdManager::getInstance();

		uint nb = 0;
		for (uint i = 0; i < macro->Commands.size(); ++i)
		{
			string commandName;
			for (uint j = 0; j < pMCM->ActionManagers.size(); ++j)
			{
				CAction::CName c(macro->Commands[i].Name.c_str(), macro->Commands[i].Params.c_str());
				if (pMCM->ActionManagers[j]->getBaseAction(c) != nullptr)
				{
					commandName = pMCM->ActionManagers[j]->getBaseAction(c)->getActionLocalizedText(c);
					// display a few commands
					if (nb < 5)
						dispCommands += "\n" + commandName;
					++nb;
					break;
				}
			}
		}
		// formats
		dispText = "%n (@{6F6F}%k@{FFFF})\n%c";
		if (nb > 5) // more?
			dispCommands += toString(" ... @{6F6F}%i@{FFFF}+", nb-5);

		strFindReplace(dispText, "%n", macroName);
		strFindReplace(dispText, "%k", assignedTo);
		strFindReplace(dispText, "%c", dispCommands);
		help = dispText;
	}
	else if(getType() == CCtrlSheetInfo::SheetType_Item)
	{
		const CItemSheet	*item= asItemSheet();
		if(item)
		{
#ifdef RYZOM_FORGE
			// The name, whatever context help the control has, for the items whose tooltip shows their item
			// info. Their tooltip is getContextHelpToolTip(); this text is also the line of the item in a
			// list, which asks nothing of the server and fills no tooltip window.
			if (useItemInfoForFamily(item->Family))
			{
				help = getItemActualName();
			}
			else
#endif
			if (!_ContextHelp.empty())
			{
				help = _ContextHelp;
			}
			else
			{
				help = getItemActualName();;
			}
		}
		else
			help= _ContextHelp;
	}
	else if(getType() == CCtrlSheetInfo::SheetType_Pact)
	{
		const CPactSheet	*item= asPactSheet();
		if(item)
		{
			sint32 quality = getQuality();
			if (quality >= (sint32) 0 && quality < (sint32) item->PactLose.size())
			{
				help= item->PactLose[quality].Name;
			}
			else
			{
				help= _ContextHelp;
			}
		}
		else
		{
			help= _ContextHelp;
		}
	}
	else if(getType() == CCtrlSheetInfo::SheetType_SBrick)
	{
		CSBrickManager	*pBM= CSBrickManager::getInstance();
		CSBrickSheet	*brick= pBM->getBrick(CSheetId(getSheetId()));
		if(brick)
			help= STRING_MANAGER::CStringManagerClient::getSBrickLocalizedName(brick->Id);
		else
			help= _ContextHelp;
	}
	else if(getType() == CCtrlSheetInfo::SheetType_SPhraseId)
	{
		sint32	phraseId= getSheetId();
		if (phraseId == 0)
		{
			help = std::string();
		}
		else
		{
			// delegate setup of context he help ( & window ) to lua
			CInterfaceManager *im = CInterfaceManager::getInstance();
			CLuaState *ls= CLuaManager::getInstance().getLuaState();
			{
				CLuaStackRestorer lsr(ls, 0);
				CSPhraseManager	*pPM= CSPhraseManager::getInstance();
				_PhraseAdapter = new CSPhraseComAdpater;
				_PhraseAdapter->Phrase = pPM->getPhrase(phraseId);
				CLuaIHM::pushReflectableOnStack(*ls, _PhraseAdapter);
				ls->pushGlobalTable();
				CLuaObject game(*ls);
				game = game["game"];
				game.callMethodByNameNoThrow("updatePhraseTooltip", 1, 1);
				// retrieve result from stack
				if (!ls->empty())
				{
#ifdef RYZOM_LUA_UCSTRING
					CLuaIHM::getUCStringOnStack(*ls, -1, help); // Compatibility
#else
					help = ls->toString();
#endif
					ls->pop();
				}
				else
				{
					nlwarning("Ucstring result expected when calling 'game:updatePhraseTooltip', possible script error");
				}
			}
		}
		/*
		CSPhraseManager	*pPM= CSPhraseManager::getInstance();
		// The sheetId point to a phrase in the manager, get it
		sint32	phraseId= getSheetId();
		if(phraseId)
			help= pPM->getPhrase(phraseId).Name;
		else
			help= _ContextHelp;

		sint32 phraseSheetID = pPM->getSheetFromPhrase(pPM->getPhrase(phraseId));
		if (phraseSheetID != 0)
		{
			// is it a built-in phrase?
			string desc = STRING_MANAGER::CStringManagerClient::getSPhraseLocalizedDescription(NLMISC::CSheetId(phraseSheetID));
			if (!desc.empty())
			{
				help += "\n\n@{CCCF}" + desc;
			}
		}
		*/
	}
	else if(getType() == CCtrlSheetInfo::SheetType_SPhrase)
	{
		CSPhraseSheet	*phrase= dynamic_cast<CSPhraseSheet*>(SheetMngr.get(CSheetId(getSheetId())));
		if(phrase)
			help= STRING_MANAGER::CStringManagerClient::getSPhraseLocalizedName(phrase->Id);
		else
			help= _ContextHelp;
	}
	else if(getType() == CCtrlSheetInfo::SheetType_OutpostBuilding)
	{
		const COutpostBuildingSheet *outpost = asOutpostBuildingSheet();
		if (outpost)
			help = CStringManagerClient::getOutpostBuildingLocalizedName(CSheetId(_SheetId.getSInt32()));
		else
			help = _ContextHelp;
	}
}

// ***************************************************************************
void	CDBCtrlSheet::getContextHelpToolTip(std::string &help) const
{
	// Special case for the items whose tooltip shows their item info, only for tooltips: the script of the
	// interface fills the tooltip window with it
	uint itemSlotId;
	if (getItemInfoTooltipSlot(itemSlotId))
	{
		CDBCtrlSheet *ctrlSheet = const_cast<CDBCtrlSheet *>(this);
		if (!getInventory().isItemInfoUpToDate(itemSlotId))
		{
			// Ask the server for the info: the tooltip is filled again when it arrives
			s_ItemInfoTooltipWaiter.ItemSheet = getSheetId();
			s_ItemInfoTooltipWaiter.ItemSlotId = itemSlotId;
			s_ItemInfoTooltipWaiter.CtrlSheet = ctrlSheet;
			getInventory().addItemInfoWaiter(&s_ItemInfoTooltipWaiter);
		}

		help = fillItemInfoTooltip(ctrlSheet);
		// the script returns the name of the item: without it (script error, logged) the name is still shown
		if (help.empty())
			help = getItemActualName();
		return;
	}

	// Default
	getContextHelp(help);

	// what is missing to learn the phrase, in the Action Progression window and at the trainers
	if (getType() == CCtrlSheetInfo::SheetType_SPhrase && getSheetId() != 0)
	{
		std::string missing = CSPhraseManager::getInstance()->getMissingRequirementText(getSheetId());
		if (!missing.empty())
			help += "\n" + missing;
	}
}

// ***************************************************************************
bool	CDBCtrlSheet::getItemInfoTooltipSlot(uint &itemSlotId) const
{
	if (getType() != CCtrlSheetInfo::SheetType_Item)
		return false;
	const CItemSheet *item = asItemSheet();
	if (!item || !useItemInfoForFamily(item->Family))
		return false;

	// The item info is the info of a slot of an inventory the server knows. A control on another branch
	// of the database has none: it must be the slot that holds this item (the trade list is not checked,
	// as for the item info waiters).
	CDBCtrlSheet *ctrlSheet = const_cast<CDBCtrlSheet *>(this);
	uint slotId = getInventory().getItemSlotId(ctrlSheet);
	bool isItemFromTrading = (slotId >> CItemInfos::SlotIdIndexBitSize) == INVENTORIES::trading;
#ifdef RYZOM_FORGE
	// The item of a chat link is in a slot of its own inventory, which the client makes with the info that
	// came with the link: nothing to check, and nothing to ask (the info is up to date)
	bool isItemFromChatLink = getInventory().isItemLinkSlot(slotId);
#else
	bool isItemFromChatLink = false;
#endif
	if (!isItemFromTrading && !isItemFromChatLink && getInventory().getItemSheetForSlotId(slotId) != (uint)getSheetId())
		return false;

	itemSlotId = slotId;
	return true;
}

// ***************************************************************************
bool	CDBCtrlSheet::canDropItem(CDBCtrlSheet *src) const
{
	if( src->getSheetId()==0 )
		return true;

	// If the dest or src is Grayed, cannot drop it
	if( src->getInventoryIndex() != INVENTORIES::exchange)
	{
		if (src->getGrayed() || getGrayed()) return false;
		if (src->getItemWeared() || getItemWeared()) return false;
	}

	// if no filter defined => OK.
	if( _ItemSlot== SLOTTYPE::UNDEFINED )
		return true;


	// Verify the item slot of the src
	CSheetId		sheetId(src->getSheetId());
	CEntitySheet	*pES = SheetMngr.get (sheetId);
	if ((pES != nullptr) && (pES->type() == CEntitySheet::ITEM))
	{
		CItemSheet *pIS = (CItemSheet*)pES;

		// build the bitField for test.
		uint32	bf;
		bf= 1<<_ItemSlot;
		// special for right hand
		if( _ItemSlot== SLOTTYPE::RIGHT_HAND )
		{
			// Can put an object in right hand also if it is TWO_HANDS, or RIGHT_HAND_EXCLUSIVE
			bf|= 1<<SLOTTYPE::TWO_HANDS;
			bf|= 1<<SLOTTYPE::RIGHT_HAND_EXCLUSIVE;
		}

		// Look if one slot solution match.
		if( pIS->SlotBF & bf )
		{
			// Ok the object is compatible with the dest

			// Can put an object in left or right hand is dependent of other hand content
			if( _OtherHandItemFilter && (_ItemSlot == SLOTTYPE::LEFT_HAND || _ItemSlot == SLOTTYPE::RIGHT_HAND) )
			{
				// special for left hand
				if( _ItemSlot == SLOTTYPE::LEFT_HAND )
				{
					// If the item comes from right hand cant drop
					if (src->_ItemSlot == SLOTTYPE::RIGHT_HAND)
						return false;
					// get the item in the right hand
					CSheetId		sheetId(_OtherHandItemFilter->getSheetId());
					CEntitySheet	*pRightHandES = SheetMngr.get (sheetId);
					// if item present: must check if the right has a TWO_HANDS or RIGHT_HAND_EXCLUSIVE
					if ( pRightHandES != nullptr && pRightHandES->type() == CEntitySheet::ITEM )
					{
						CItemSheet *pRightHandIS = (CItemSheet*)pRightHandES;
						if( pRightHandIS->hasSlot(SLOTTYPE::TWO_HANDS) ||
							pRightHandIS->hasSlot(SLOTTYPE::RIGHT_HAND_EXCLUSIVE) )
							return false;

						// if the current item we wants to drop is a dagger, check if right hand is a sword or a dagger
						if (pIS->ItemType == ITEM_TYPE::DAGGER)
						{
							if ((pRightHandIS->ItemType != ITEM_TYPE::DAGGER) &&
								(pRightHandIS->ItemType != ITEM_TYPE::SWORD))
								return false;
						}
					}
					else
					{
						// If nothing valid in right hand cant drop a dagger
						if (pIS->ItemType == ITEM_TYPE::DAGGER)
							return false;
					}
				}
				// special for right hand
				else
				{
					/*
					// If the right hand do not contains a two hand item
					bool bRightHandContainsTwoHandItem = false;
					CSheetId		sheetId(getSheetId());
					CEntitySheet	*pOwnES = SheetMngr.get (sheetId);
					// if item present: must check if the right has a TWO_HANDS or RIGHT_HAND_EXCLUSIVE
					if ( pOwnES != NULL && pOwnES->type() == CEntitySheet::ITEM )
					{
						CItemSheet *pOwnIS = (CItemSheet*)pOwnES;
						if( pOwnIS->hasSlot( SLOTTYPE::TWO_HANDS ) || pOwnIS->hasSlot( SLOTTYPE::RIGHT_HAND_EXCLUSIVE ) )
							bRightHandContainsTwoHandItem = true;
					}

					// if the LeftHand is not empty, and If the item we want to drop is a 2Hands item, CANNOT drop
					if (!bRightHandContainsTwoHandItem)
					if( _OtherHandItemFilter->getSheetId()!=0 )
					if( pIS->hasSlot( SLOTTYPE::TWO_HANDS ) || pIS->hasSlot( SLOTTYPE::RIGHT_HAND_EXCLUSIVE ) )
					{
						return false;
					}
					*/
				}
			}

			// Check if the ammo has the same type as the hand containing the weapon
			if( _OtherHandItemFilter && (_ItemSlot== SLOTTYPE::AMMO))
			{
				CSheetId		sheetId(_OtherHandItemFilter->getSheetId());
				CEntitySheet	*pESWeapon = SheetMngr.get (sheetId);
				if ( pESWeapon == nullptr || pESWeapon->type() != CEntitySheet::ITEM )
					return false;
				CItemSheet *pISWeapon = (CItemSheet*)pESWeapon;
				if (pISWeapon->Family != ITEMFAMILY::RANGE_WEAPON)
					return false;
				if(pIS->Family != ITEMFAMILY::AMMO)
					return false;
				if (pISWeapon->RangeWeapon.Skill != pIS->Ammo.Skill)
					return false;
			}

			// ok, can drop!
			return true;
		}
		else
			return false;

	}

	// Default: OK
	return true;
}

// ***************************************************************************
void CDBCtrlSheet::updateActualType() const
{
	if (_Type == SheetType_Auto)
	{
		TSheetType	newType;
		if (isMission())
		{
			newType = SheetType_Mission;
		}
		else if (isSkill())
		{
			newType = SheetType_Skill;
		}
		else
		{
			// get type from sheet id
			CEntitySheet *es = SheetMngr.get(CSheetId(_SheetId.getSInt32()));
			if (!es)
			{
				newType = SheetType_Item;
			}
			else
			{
				switch(es->type())
				{
					case CEntitySheet::ITEM:  newType = SheetType_Item; break;
					case CEntitySheet::PACT:  newType = SheetType_Pact; break;
					case CEntitySheet::SBRICK: newType = SheetType_SBrick; break;
					case CEntitySheet::SPHRASE: newType = SheetType_SPhrase; break;
					case CEntitySheet::OUTPOST_BUILDING: newType = SheetType_OutpostBuilding; break;
					default:
						newType = SheetType_Item;
					break;
				}
			}
		}

		// if type changed, must reset some ctrl state (important for list sheet trade for instance else
		// new SPhrase can get aspect of old SItem (eg: Upper-Left MP Text and Redified color...)
		if(newType!=_ActualType)
		{
			_ActualType= newType;
			const_cast<CDBCtrlSheet*>(this)->_Grayed= false;
			const_cast<CDBCtrlSheet*>(this)->_Useable= true;
			const_cast<CDBCtrlSheet*>(this)->_OptString.clear();
			const_cast<CDBCtrlSheet*>(this)->resetCharBitmaps();
		}
	}
	else
	{
		_ActualType = _Type;
	}
}

// ***************************************************************************
void CDBCtrlSheet::setType(CCtrlSheetInfo::TSheetType type)
{
	_ActualType = _Type = type;
	_NeedSetup = true;
}

// ***************************************************************************
void CDBCtrlSheet::resetAllTexIDs()
{
	_DispSheetBmpId = -1;
	_DispBackBmpId = -1;
	_DispOverBmpId = -1;
	_DispOver2BmpId = -1;
	_DispQuality = -1;
	_DispQuantity= -1;
	_Stackable= 1;
	_IconW = 0;
	_IconH = 0;

	// The icons made from the leaves of the item go with it: none is drawn while the control shows no item
	_BuffIcons.clear();
#ifdef RYZOM_FORGE
	_EnchantIcons.clear();
	_BoostIcons.clear();
#endif
}


// ***************************************************************************
CCtrlSheetInfo::TSheetType CDBCtrlSheet::getType() const
{
	if (_Type == SheetType_GuildFlag) return SheetType_GuildFlag;

	if (_Type != SheetType_Macro)
	{
		if (_LastSheetId != _SheetId.getSInt32())
		{
			updateActualType();
			_LastSheetId = _SheetId.getSInt32();
			_NeedSetup = true;
		}
		return _ActualType;
	}
	else
	{
		return SheetType_Macro;
	}
}

// ***************************************************************************
void CDBCtrlSheet::setBehaviour(TRADE_SLOT_TYPE::TTradeSlotType type)
{
	if (_HasTradeSlotType)
	{
		_TradeSlotType.setSInt32(type);
	}
}

// ***************************************************************************
void CDBCtrlSheet::copyAspect(CDBCtrlSheet *dest)
{
	dest->setType(getType());
	dest->setSheetId(getSheetId());
	if (!isSBrickOrSPhraseId() && !isMission())
	{
		if (getUseQuality())
		{
			dest->setUseQuality(true);
			if (_Quality.getNodePtr() != nullptr)
				dest->setQuality(getQuality());
			dest->setReadQuantityFromSheetFlag(getReadQuantityFromSheetFlag());
		}
		else
		{
			dest->setUseQuality(false);
		}
		if (getUseQuantity())
		{
			dest->setUseQuantity(true);
			if (_Quantity.getNodePtr() != nullptr)
				dest->setQuantity(getQuantity());
		}
		else
		{
			dest->setUseQuantity(false);
		}
		// copy color for items
		sint col = getItemColor();
		if (col != -1) dest->setItemColor(col);
		// copy charac buffs
		dest->setItemCharacBuffs(getItemCharacBuffs());
		// copy access
		dest->setItemAccess(getItemAccess());
		// copy weight
		dest->setItemWeight(getItemWeight());
		// copy nameId
		dest->setItemNameId(getItemNameId());
		// copy info version
		dest->setItemInfoVersion(getItemInfoVersion());
		// copy enchant info
		dest->setEnchant(getEnchant());
		// copy faber faber quality
		dest->setItemRMClassType(getItemRMClassType());
		// copy faber faber stat type
		dest->setItemRMFaberStatType(getItemRMFaberStatType());
		// copy faber faber stat type
		dest->setItemRMFaberStatType(getItemRMFaberStatType());
		// copy prerequisit valid flag
		dest->setItemPrerequisitValid(getItemPrerequisitValid());
#ifdef RYZOM_FORGE
		// copy the bricks drawn on the icon of an enchanted item
		for (uint i = 0; i < BRICK_ID_PACKING::NbEnchantIconValues; ++i)
			dest->setItemEnchantIcons(i, getItemEnchantIcons(i));
		// copy item serial
		dest->setItemSerial(getItemSerial());
		// copy item create time
		dest->setItemCreateTime(getItemCreateTime());
#endif
	}
	// if brick, sphrase or sphraseId
	if(isSBrick() || isSPhrase() || isSPhraseId())
	{
		// must reset dest Useable/Redifyed and slotType (in case precedent type was Item!)
		dest->setGrayed(false);
		dest->_Useable= true;
		dest->_OptString.clear();
		dest->resetCharBitmaps();
	}
	// misc
	if (dest->_HasTradeSlotType) dest->setBehaviour(getBehaviour());
	dest->invalidateCoords();
	dest->initSheetSize();


	dest->_NeedSetup = true;
}

// ***************************************************************************
bool CDBCtrlSheet::sameAspect(CDBCtrlSheet *dest) const
{
	if( dest->getType() != getType() )
		return false;
	if( dest->getSheetId() != getSheetId() )
		return false;
	if (!isSBrickOrSPhraseId() && !isSPhrase())
	{
		/*
		if( dest->getUseQuality() != getUseQuality() )
			return false;
		if( getUseQuality() && _Quality.getNodePtr() != NULL )
		{
			if( dest->getQuality() != getQuality() )
				return false;
		}
		if( dest->getUseQuantity() != getUseQuantity() )
			return false;
		if( getUseQuantity() && _Quantity.getNodePtr() != NULL )
		{
			if( dest->getQuantity() != getQuantity() )
				return false;
		}
		if( dest->getEnchant() != getEnchant() )
			return false;
		if( dest->getRMClassType() != getRMClassType() )
			return false;
		if( dest->getRMFaberStatType() != getRMFaberStatType() )
			return false;
		*/
		return false; // nico v : Items can be different because of their item info. So can't conclude about equality.
		              // default to false for safety
	}
	if (dest->_HasTradeSlotType)
	{
		if( dest->getBehaviour() != getBehaviour() )
			return false;
	}

	return true;
}

// ***************************************************************************
CDBCtrlSheet::TSheetCategory CDBCtrlSheet::getSheetCategory() const
{
	if (isSkill()) return Skill;
	if (getType() == SheetType_Pact) return Pact;
	if (getType() == SheetType_GuildFlag) return GuildFlag;
	if (getType() == SheetType_Mission) return Mission;
	if (isSPhrase()) return Phrase;
	return Item;
}

// ***************************************************************************
bool CDBCtrlSheet::isMission() const
{
	CCDBNodeBranch *root = getRootBranch();
	if (!root) return false;
	CCDBNodeLeaf *node = dynamic_cast<CCDBNodeLeaf *>(root->getNode(ICDBNode::CTextId("ICON"), false));
	return node != nullptr;
}

// ***************************************************************************
void	CDBCtrlSheet::setupInit()
{
	_SetupInit= true;

	// Init _OtherHandItemFilter (with the opti string)
	if( !_OptString.empty() )
	{
		// typically replace "handl" with "handr" or vice versa
		CInterfaceManager	*pIM= CInterfaceManager::getInstance();
		CInterfaceElement	*pElt = CWidgetManager::getInstance()->getElementFromId (_Id, _OptString);
		CDBCtrlSheet		*pOtherHand = dynamic_cast<CDBCtrlSheet*>(pElt);
		if( !pOtherHand  || pOtherHand ->getType() != CCtrlSheetInfo::SheetType_Item )
		{
			nlwarning("%s: other_hand_slot error", _Id.c_str());
		}
		_OtherHandItemFilter= pOtherHand;
	}
}

// ***************************************************************************
IListSheetBase					*CDBCtrlSheet::getListSheetParent() const
{
	IListSheetBase *parent = dynamic_cast<IListSheetBase *>(_Parent);
	// ListSheetTrade double parent sons (intermeidate _List)
	if(!parent && _Parent)
	{
		parent = dynamic_cast<IListSheetBase *>(_Parent->getParent());
	}
	return parent;
}

// ***************************************************************************
sint CDBCtrlSheet::getIndexInParent() const
{
	IListSheetBase *parent= getListSheetParent();
	if (!parent) return -1;
	return parent->getIndexOf(this);
}

// ***************************************************************************
void CDBCtrlSheet::readFromMacro(const CMacroCmd &mc)
{
	if (_Type != SheetType_Macro) return;
	CMacroCmdManager *pMCM = CMacroCmdManager::getInstance();

	_DispBackBmpId = (mc.BitmapBack == 0xFF) ? -1 : pMCM->getTexIdBack(mc.BitmapBack);

	_DispOverBmpId = (mc.BitmapIcon == 0xFF) ? -1 : pMCM->getTexIdIcon(mc.BitmapIcon);

	_DispOver2BmpId = (mc.BitmapOver == 0xFF) ? -1 : pMCM->getTexIdOver(mc.BitmapOver);

	_OptString = mc.DispText;
	_NeedSetup = true;
	_MacroID = mc.ID;
}

// ***************************************************************************
void CDBCtrlSheet::writeToMacro(CMacroCmd &mc)
{
	uint i = 0;
	if (_Type != SheetType_Macro) return;
	CMacroCmdManager *pMCM = CMacroCmdManager::getInstance();

	// Find back
	if (_DispBackBmpId == -1)
	{
		mc.BitmapBack = 0xFF;
	}
	else
	{
		i = 0;
		while (i != 255)
		{
			if (pMCM->getTexIdBack(i) == _DispBackBmpId) break;
			i++;
		}
		if (i == 255) nlwarning("cannot find back id for macro");
		mc.BitmapBack = i;
	}

	// Find Icon
	if (_DispOverBmpId == -1)
	{
		mc.BitmapIcon = 0xFF;
	}
	else
	{
		i = 0;
		while (i != 255)
		{
			if (pMCM->getTexIdIcon(i) == _DispOverBmpId) break;
			i++;
		}
		if (i == 255) nlwarning("cannot find icon id for macro");
		mc.BitmapIcon = i;
	}

	// Find over
	if (_DispOver2BmpId == -1)
	{
		mc.BitmapOver = 0xFF;
	}
	else
	{
		i = 0;
		while (i != 255)
		{
			if (pMCM->getTexIdOver(i) == _DispOver2BmpId) break;
			i++;
		}
		if (i == 255) nlwarning("cannot find over id for macro");
		mc.BitmapOver = i;
	}

	mc.DispText = _OptString;
	mc.ID = _MacroID;

}

// ***************************************************************************
void CDBCtrlSheet::setMacroBack(uint8 nb)
{
	if (_Type != SheetType_Macro) return;
	CMacroCmdManager *pMCM = CMacroCmdManager::getInstance();
	_DispBackBmpId = (nb == 0xFF) ? -1 : pMCM->getTexIdBack(nb);
}

// ***************************************************************************
void CDBCtrlSheet::setMacroIcon(uint8 nb)
{
	if (_Type != SheetType_Macro) return;
	CMacroCmdManager *pMCM = CMacroCmdManager::getInstance();
	_DispOverBmpId = (nb == 0xFF) ? -1 : pMCM->getTexIdIcon(nb);
}

// ***************************************************************************
void CDBCtrlSheet::setMacroOver(uint8 nb)
{
	if (_Type != SheetType_Macro) return;
	CMacroCmdManager *pMCM = CMacroCmdManager::getInstance();
	_DispOver2BmpId = (nb == 0xFF) ? -1 : pMCM->getTexIdOver(nb);
}

// ***************************************************************************
void CDBCtrlSheet::setMacroText(const std::string &mcText)
{
	_OptString = mcText;
	_NeedSetup = true;
}

// ***************************************************************************
bool CDBCtrlSheet::isSheetValid() const
{
	// get the actual type
	TSheetType	type= getType();

	sint32	sid = 0;
	bool validSheet = false;

	if ((type != SheetType_Macro) && (type != SheetType_Skill))
	{
		sid = getSheetId();
		validSheet = (sid!=0);
	}
	// different test according to type
	switch(type)
	{
		// brick OK?
		// always for macros and skills enums
		case SheetType_Macro:
		case SheetType_Skill:
			validSheet= true;
			break;
		case SheetType_GuildFlag:
			// sid == name, quality == icon if both are != 0 then its a valid guild flag
			validSheet= (sid!=0)&&(_Quality.getSInt32() != 0);
			break;
		// SBrick OK?
		case SheetType_SBrick:
			validSheet= validSheet && CSBrickManager::getInstance()->getBrick(CSheetId((uint32)sid));
			break;
		case SheetType_SPhraseId:
			// Suppose phrase always valid but if 0.
			break;
		// Same for Items, Pact, and SPhrase
		default:
			validSheet= validSheet && SheetMngr.get(CSheetId((uint32)sid));
			validSheet= validSheet && (!_ItemWeared);
		break;
	};

	// TODO_BRICK: SPhrase / SPhraseId????

	return validSheet;
}

// ***************************************************************************
// GUILD_FLAG
// ***************************************************************************

// ***************************************************************************
CRGBA CDBCtrlSheet::getGuildColor1() const
{
	CRGBA col = CRGBA::White;
	if (_Type != SheetType_GuildFlag) return col;
	uint64 nGuildIcon = _Quality.getSInt64();
	return CGuildManager::iconGetColor1(nGuildIcon);
}

// ***************************************************************************
CRGBA CDBCtrlSheet::getGuildColor2() const
{
	CRGBA col=CRGBA::White;
	if (_Type != SheetType_GuildFlag) return col;
	uint64 nGuildIcon = _Quality.getSInt64();
	return CGuildManager::iconGetColor2(nGuildIcon);
}

// ***************************************************************************
sint32 CDBCtrlSheet::getGuildBack() const
{
	sint32 back = 0;
	if (_Type != SheetType_GuildFlag) return back;
	uint64 nGuildIcon = _Quality.getSInt64();
	return CGuildManager::iconGetBack(nGuildIcon);
}

// ***************************************************************************
sint32 CDBCtrlSheet::getGuildSymbol() const
{
	sint32 symb = 0;
	if (_Type != SheetType_GuildFlag) return symb;
	uint64 nGuildIcon = _Quality.getSInt64();
	return CGuildManager::iconGetSymbol(nGuildIcon);
}

// ***************************************************************************
bool CDBCtrlSheet::getInvertGuildSymbol() const
{
	if (_Type != SheetType_GuildFlag) return false;
	uint64 nGuildIcon = _Quality.getSInt64();
	return CGuildManager::iconGetInvertSymbol(nGuildIcon);
}

// ***************************************************************************
void CDBCtrlSheet::setGuildColor1(CRGBA col)
{
	if (_Type != SheetType_GuildFlag) return;
	// Clean up bits
	uint64 nGuildIcon = _Quality.getSInt64();
	CGuildManager::iconSetColor1(nGuildIcon, col);
	_Quality.setSInt64(nGuildIcon);
}

// ***************************************************************************
void CDBCtrlSheet::setGuildColor2(CRGBA col)
{
	if (_Type != SheetType_GuildFlag) return;
	// Clean up bits
	uint64 nGuildIcon = _Quality.getSInt64();
	CGuildManager::iconSetColor2(nGuildIcon, col);
	_Quality.setSInt64(nGuildIcon);
}

// ***************************************************************************
void CDBCtrlSheet::setGuildBack(sint32 n)
{
	if (_Type != SheetType_GuildFlag) return;
	// Clean up bits
	uint64 nGuildIcon = _Quality.getSInt64();
	CGuildManager::iconSetBack(nGuildIcon, (uint8)n);
	_Quality.setSInt64(nGuildIcon);
}

// ***************************************************************************
void CDBCtrlSheet::setGuildSymbol(sint32 n)
{
	if (_Type != SheetType_GuildFlag) return;
	// Clean up bits
	uint64 nGuildIcon = _Quality.getSInt64();
	CGuildManager::iconSetSymbol(nGuildIcon, (uint8)n);
	_Quality.setSInt64(nGuildIcon);
}

// ***************************************************************************
void CDBCtrlSheet::setInvertGuildSymbol(bool b)
{
	if (_Type != SheetType_GuildFlag) return;
	// Clean up bits
	uint64 nGuildIcon = _Quality.getSInt64();
	CGuildManager::iconSetInvertSymbol(nGuildIcon, b);
	_Quality.setSInt64(nGuildIcon);
}

// ***************************************************************************
void CDBCtrlSheet::setSlot(const std::string &textureName)
{
	CInterfaceManager *pIM = CInterfaceManager::getInstance();
	CViewRenderer &rVR = *CViewRenderer::getInstance();
	_DispSlotBmpId = rVR.getTextureIdFromName (textureName);
	rVR.getTextureSizeFromId (_DispSlotBmpId, _W, _H);
	_DrawSlot = true;
}

// ***************************************************************************
// SBrick
// ***************************************************************************

// ***************************************************************************
bool		CDBCtrlSheet::isSPhraseIdMemory() const
{
	if(!isSPhraseId())
		return false;

	// test if mem match
	if( 0 == _DbBranchName.compare(0, PHRASE_DB_MEMORY.size(), PHRASE_DB_MEMORY) )
		return true;
	return false;
}

// ***************************************************************************
bool		CDBCtrlSheet::isMacroMemory() const
{
	if(!isMacro())
		return false;

	// test if mem match
	if( 0 == _DbBranchName.compare(0, PHRASE_DB_MEMORY.size(), PHRASE_DB_MEMORY) )
		return true;
	return false;
}

// ***************************************************************************
uint8 CDBCtrlSheet::getItemInfoVersion() const
{
	CCDBNodeLeaf *node = getItemInfoVersionPtr();
	return node ? (uint8) node->getValue8() : 0;
}

// ***************************************************************************
CCDBNodeLeaf *CDBCtrlSheet::getItemInfoVersionPtr() const
{
	CCDBNodeBranch *root = getRootBranch();
	if (!root) return nullptr;
	return dynamic_cast<CCDBNodeLeaf *>(root->getNode(ICDBNode::CTextId("INFO_VERSION"), false));
}

// ***************************************************************************
void CDBCtrlSheet::setItemInfoVersion(uint8 infoVersion)
{
	CCDBNodeLeaf *node = getItemInfoVersionPtr();
	if (node) node->setValue8((sint8) infoVersion);
}

// ***************************************************************************
CCDBNodeLeaf *CDBCtrlSheet::getItemWeightPtr() const
{
	CCDBNodeBranch *root = getRootBranch();
	if (!root) return nullptr;
	return dynamic_cast<CCDBNodeLeaf *>(root->getNode(ICDBNode::CTextId("WEIGHT"), false));
}

// ***************************************************************************
uint16 CDBCtrlSheet::getItemWeight() const
{
	CCDBNodeLeaf *node = getItemWeightPtr();
	return node ? (uint16) node->getValue16() : 0;
}

// ***************************************************************************
void CDBCtrlSheet::setItemWeight(uint16 weight)
{
	CCDBNodeLeaf *node = getItemWeightPtr();
	if (node) node->setValue16((sint16) weight);
}

// ***************************************************************************
CCDBNodeLeaf *CDBCtrlSheet::getItemLockedPtr() const
{
	CCDBNodeBranch *root = getRootBranch();
	if (!root) return nullptr;
	return dynamic_cast<CCDBNodeLeaf *>(root->getNode(ICDBNode::CTextId("LOCKED"), false));
}

// ***************************************************************************
uint16	CDBCtrlSheet::getItemLocked() const
{
	CCDBNodeLeaf *node = getItemLockedPtr();
	if (!node) return -1;
	return (sint) node->getValue32();
}

// ***************************************************************************
void CDBCtrlSheet::setItemLocked(uint16	lock)
{
	CCDBNodeLeaf *node = getItemLockedPtr();
	if (!node) return;
	node->setValue32(lock);
}

// ***************************************************************************
sint32 CDBCtrlSheet::getItemPrice() const
{
	CCDBNodeLeaf *node = getItemPricePtr();
	if (!node) return 0;
	return node->getValue32();
}

// ***************************************************************************
CCDBNodeLeaf *CDBCtrlSheet::getItemPricePtr() const
{
	CCDBNodeBranch *root = getRootBranch();
	if (!root) return nullptr;
	return dynamic_cast<CCDBNodeLeaf *>(root->getNode(ICDBNode::CTextId("PRICE"), false));
}

// ***************************************************************************
void CDBCtrlSheet::setItemPrice(sint32 price)
{
	CCDBNodeLeaf *node = getItemPricePtr();
	if (!node) return;
	node->setValue32(price);
}

// ***************************************************************************
sint32 CDBCtrlSheet::getItemResaleFlag() const
{
	CCDBNodeLeaf *node = getItemResaleFlagPtr();
	if (!node) return 0;
	return node->getValue32();
}

// ***************************************************************************
CCDBNodeLeaf *CDBCtrlSheet::getItemResaleFlagPtr() const
{
	CCDBNodeBranch *root = getRootBranch();
	if (!root) return nullptr;
	return dynamic_cast<CCDBNodeLeaf *>(root->getNode(ICDBNode::CTextId("RESALE_FLAG"), false));
}

// ***************************************************************************
void CDBCtrlSheet::setItemResaleFlag(sint32 rf)
{
	CCDBNodeLeaf *node = getItemResaleFlagPtr();
	if (!node) return;
	node->setValue32(rf);
}

#ifdef RYZOM_FORGE

// ***************************************************************************
sint32 CDBCtrlSheet::getItemCreateTime() const
{
	CCDBNodeLeaf *node = getItemCreateTimePtr();
	if (!node) return 0;
	return node->getValue32();
}

// ***************************************************************************
void CDBCtrlSheet::setItemCreateTime(sint32 ct)
{
	CCDBNodeLeaf *node = getItemCreateTimePtr();
	if (!node) return;
	node->setValue32(ct);
}

// ***************************************************************************
sint32 CDBCtrlSheet::getItemSerial() const
{
	CCDBNodeLeaf *node = getItemSerialPtr();
	if (!node) return 0;
	return node->getValue32();
}

// ***************************************************************************
void CDBCtrlSheet::setItemSerial(sint32 rf)
{
	CCDBNodeLeaf *node = getItemSerialPtr();
	if (!node) return;
	node->setValue32(rf);
}

// ***************************************************************************
uint32 CDBCtrlSheet::getItemEnchantIcons(uint index) const
{
	CCDBNodeLeaf *node = getItemEnchantIconsPtr(index);
	if (!node) return 0;
	return (uint32)node->getValue32();
}

// ***************************************************************************
CCDBNodeLeaf *CDBCtrlSheet::getItemEnchantIconsPtr(uint index) const
{
	nlassert(index < BRICK_ID_PACKING::NbEnchantIconValues);
	return m_EnchantIconsLeaf[index];
}

// ***************************************************************************
void CDBCtrlSheet::setItemEnchantIcons(uint index, uint32 val)
{
	CCDBNodeLeaf *node = getItemEnchantIconsPtr(index);
	if (!node) return;
	node->setValue32((sint32)val);
}

#endif

// ***************************************************************************
bool CDBCtrlSheet::getLockedByOwner() const
{
	return (getItemResaleFlag() == BOTCHATTYPE::ResaleKOLockedByOwner);
}

// ***************************************************************************
bool CDBCtrlSheet::canOwnerLock() const
{
	return (nullptr != getItemResaleFlagPtr());
}

// ***************************************************************************
sint32 CDBCtrlSheet::getItemSellerType() const
{
	CCDBNodeLeaf *node = getItemSellerTypePtr();
	if (!node) return 0;
	return node->getValue32();
}

// ***************************************************************************
CCDBNodeLeaf *CDBCtrlSheet::getItemSellerTypePtr() const
{
	CCDBNodeBranch *root = getRootBranch();
	if (!root) return nullptr;
	return dynamic_cast<CCDBNodeLeaf *>(root->getNode(ICDBNode::CTextId("SELLER_TYPE"), false));
}

// ***************************************************************************
void CDBCtrlSheet::setItemSellerType(sint32 rf)
{
	CCDBNodeLeaf *node = getItemSellerTypePtr();
	if (!node) return;
	node->setValue32(rf);
}

// ***************************************************************************
RM_CLASS_TYPE::TRMClassType CDBCtrlSheet::getItemRMClassType() const
{
	CCDBNodeLeaf *node = getItemRMClassTypePtr();
	return (RM_CLASS_TYPE::TRMClassType) (node ? node->getValue32() : 0);
}

// ***************************************************************************
void CDBCtrlSheet::setItemRMClassType(sint32 fq)
{
	CCDBNodeLeaf *node = getItemRMClassTypePtr();
	if (!node) return;
	node->setValue32(fq);
}

// ***************************************************************************
RM_FABER_STAT_TYPE::TRMStatType CDBCtrlSheet::getItemRMFaberStatType() const
{
	CCDBNodeLeaf *node = getItemRMFaberStatTypePtr();
	return (RM_FABER_STAT_TYPE::TRMStatType) (node ? node->getValue32() : 0);
}

// ***************************************************************************
void CDBCtrlSheet::setItemRMFaberStatType(sint32 fss)
{
	CCDBNodeLeaf *node = getItemRMFaberStatTypePtr();
	if (!node) return;
	node->setValue32(fss);
}

// ***************************************************************************
bool CDBCtrlSheet::getItemPrerequisitValid() const
{
	CCDBNodeLeaf *node = getItemPrerequisitValidPtr();
	return (bool) (node ? node->getValueBool() : true);
}

// ***************************************************************************
CCDBNodeLeaf *CDBCtrlSheet::getItemPrerequisitValidPtr() const
{
	CCDBNodeBranch *root = getRootBranch();
	if (!root) return nullptr;
	return dynamic_cast<CCDBNodeLeaf *>(root->getNode(ICDBNode::CTextId("PREREQUISIT_VALID"), false));
}

// ***************************************************************************
void CDBCtrlSheet::setItemPrerequisitValid(bool prv)
{
	CCDBNodeLeaf *node = getItemPrerequisitValidPtr();
	if (!node) return;
	node->setValueBool(prv);
}

// ***************************************************************************
uint8 CDBCtrlSheet::getItemCharacBuffs() const
{
	CCDBNodeLeaf *node = getItemCharacBuffsPtr();
	return (node ? (uint8)node->getValue8() : 0);
}

// ***************************************************************************
void CDBCtrlSheet::setItemCharacBuffs(uint8 val)
{
	CCDBNodeLeaf *node = getItemCharacBuffsPtr();
	if (!node) return;
	node->setValue8((sint8)val);
}

// ***************************************************************************
uint8 CDBCtrlSheet::getItemAccess() const // TODO: Guild grade & proper default
{
	CCDBNodeLeaf *node = getItemAccessPtr();
	return (node ? (uint8)node->getValue8() : 0);
}

// ***************************************************************************
CCDBNodeLeaf *CDBCtrlSheet::getItemAccessPtr() const
{
	CCDBNodeBranch *root = getRootBranch();
	if (!root) return nullptr;
	return dynamic_cast<CCDBNodeLeaf *>(root->getNode(ICDBNode::CTextId("ACCESS"), false));
}

// ***************************************************************************
void CDBCtrlSheet::setItemAccess(uint8 val)
{
	CCDBNodeLeaf *node = getItemAccessPtr();
	if (!node) return;
	node->setValue8((sint8)val);
}

// ***************************************************************************
void CDBCtrlSheet::initArmourColors()
{
	CInterfaceManager	*pIM= CInterfaceManager::getInstance();

	for(uint col = 0; col < RM_COLOR::NumColors; ++col)
	{
		_ArmourColor[col] = CRGBA::White;
		std::string defineName= "armour_color_" + toString(col);
		std::string	colVal= CWidgetManager::getInstance()->getParser()->getDefine(defineName);
		if(!colVal.empty())
			_ArmourColor[col] = convertColor(colVal.c_str());
	}
}


// ***************************************************************************
string CDBCtrlSheet::getItemActualName() const
{
	const CItemSheet *pIS= asItemSheet();
	if(!pIS)
		return string();
	else
	{
		string ret;
		// If NameId not 0, get from StringManager
		uint32	nameId= getItemNameId();
		if(nameId)
		{
			STRING_MANAGER::CStringManagerClient *pSMC = STRING_MANAGER::CStringManagerClient::instance();
			pSMC->getDynString(nameId, ret);
		}
		// else get standard localized version
		else
		{
			ret = STRING_MANAGER::CStringManagerClient::getItemLocalizedName(pIS->Id);
		}

		if (pIS->Family == ITEMFAMILY::SCROLL_R2)
		{
			const R2::TMissionItem *mi = R2::getEditor().getPlotItemInfos(getSheetId());
			if (mi) return mi->Name.toUtf8();
		}
		// if item is not a mp, append faber_quality & faber_stat_type
		// Don't append quality and stat type for Named Items!!!
		if (!nameId &&
			(pIS->Family == ITEMFAMILY::ARMOR ||
			pIS->Family == ITEMFAMILY::MELEE_WEAPON ||
			pIS->Family == ITEMFAMILY::RANGE_WEAPON ||
			pIS->Family == ITEMFAMILY::AMMO ||
			pIS->Family == ITEMFAMILY::SHIELD ||
			pIS->Family == ITEMFAMILY::JEWELRY)
			)
		{
			// get description string for item format
			std::string formatID = getItemRMFaberStatType() != RM_FABER_STAT_TYPE::Unknown ? "uihelpItemFaberPrefixAndSuffix" : "uihelpItemFaberPrefix";
			string format;
			if (!CI18N::hasTranslation(formatID))
			{
				format = "%p %n %s"; // not found, uses default string
			}
			else
			{
				format = CI18N::get(formatID);
			}
			// suffix
			strFindReplace(format, "%p", RM_CLASS_TYPE::toLocalString(getItemRMClassType()));
			// name
			strFindReplace(format, "%n", ret);
			// prefix
			strFindReplace(format, "%s", CI18N::get(toString("mpstatItemQualifier%d", (int) getItemRMFaberStatType()).c_str()));


			ret = format;
		}
		return ret;
	}
}

// ***************************************************************************
void	CDBCtrlSheet::updateArmourColor(sint8 col)
{
	// bkup index cache (bkup -1 too)
	_ArmourColorIndex= col;

	if(_ArmourColorIndex>=0 && _ArmourColorIndex<=7)
	{
		CInterfaceManager	*pIM= CInterfaceManager::getInstance();
		CViewRenderer		&rVR= *CViewRenderer::getInstance();

		// if the BMP have not been correctly setuped
		if(!_ArmourColorBmpOk)
		{
			_ArmourColorBmpOk= true;

			if (_DispOverBmpId != -1)
			{
				_DispOver2BmpId = _DispOverBmpId;
			}
			std::string iconName = rVR.getTextureNameFromId(_DispSheetBmpId);
			std::string maskName = CFile::getFilenameWithoutExtension(iconName) + "_mask." + CFile::getExtension(iconName);
			_DispOverBmpId = rVR.getTextureIdFromName (maskName);
		}

		// new true color
		_PackedArmourColor = _ArmourColor[col].getPacked();
	}
}

// ***************************************************************************
bool	CDBCtrlSheet::checkItemRequirement()
{
	if(getType()!=SheetType_Item)
		return true;

	// If quality not used, well, cannot check item requirement.
	if(!_UseQuality)
		return true;

	// NB: we cannot test directly _Useable, because callers typically call this method BEFORE updateCoords()

	// If this is not the same sheet/quality, need to resetup charac requirement
/*
	sint32 sheet = _SheetId.getSInt32();
	if (_LastSheetId != sheet || _NeedSetup || _Quality.getSInt32()!=_DispQuality)
	{
		// NB: don't update cache, leave this feature to updateCoords()
		// Special Item requirement
		updateItemCharacRequirement(sheet);
	}

	// at each frame, must test for Redifyed (player carac does not met item requirement)
	CInterfaceManager	*pIM= CInterfaceManager::getInstance();

	bool retVal = pIM->isItemCaracRequirementMet(_ItemCaracReqType, _ItemCaracReqValue);

	if (retVal && _ItemSheet)
	{
		if (_ItemSheet->RequiredCharac != CHARACTERISTICS::Unknown && _ItemSheet->RequiredCharacLevel>0)
			retVal = pIM->isItemCaracRequirementMet(_ItemSheet->RequiredCharac, _ItemSheet->RequiredCharacLevel);

		if (retVal && _ItemSheet->RequiredSkillLevel > 0 && _ItemSheet->RequiredSkill != SKILLS::unknown)
			_Useable = CSkillManager::getInstance()->checkBaseSkillMetRequirement(_ItemSheet->RequiredSkill, _ItemSheet->RequiredSkillLevel);
	}
	return retVal;
*/
	return _Useable = _PrerequisitValid.getBool();
}


bool NoOpForCCtrlSheetInfo_Serial = false; // Prevent an assert in CDBCtrlSheet::serial (set externally) for a very specific case.
										   // The only case where an empty implementation is ok is for r2 in edition mode
										   // when building in scene interface for entities (the CDBCtrlSheet are hidden then ...!)										  /

// ***************************************************************************
void CDBCtrlSheet::serial(NLMISC::IStream &f)
{
	CCtrlBase::serial(f);
	if (NoOpForCCtrlSheetInfo_Serial) return;	// no-op for now
	nlassert(0); // !! IMPLEMENT ME !!
}

// ***************************************************************************
std::string CDBCtrlSheet::getContextHelpWindowName() const
{
	if (getType() == CCtrlSheetInfo::SheetType_SPhraseId)
	{
		return "action_context_help";
	}
	// The window the script of the interface fills for an item whose tooltip shows its item info
	uint itemSlotId;
	if (getItemInfoTooltipSlot(itemSlotId))
	{
		const char *luaMethodName;
		const char *windowName;
		getItemInfoTooltipNames(asItemSheet()->Family, luaMethodName, windowName);
		return windowName;
	}
	return CCtrlBase::getContextHelpWindowName();
}

// ***************************************************************************
void CDBCtrlSheet::setRegenTextFct(const std::string &s)
{
	_RegenTextFct = s;
	_RegenTextFctLua = startsWith(s, "lua:");
}

// ***************************************************************************
void CDBCtrlSheet::setRegenTickRange(const CTickRange &tickRange)
{
	_RegenTickRange = tickRange;
}

// ***************************************************************************
void CDBCtrlSheet::startNotifyAnim()
{
	_NotifyAnimEndTime = T1 + NOTIFY_ANIM_MS_DURATION;
}

