// Ryzom - MMORPG Framework <https://wiki.ryzom.dev/>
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

// The interface methods of the control endpoint: ui.windows, ui.tree, ui.get, ui.at, ui.click, ui.hover, ui.drag,
// ui.wheel, ui.set_text. Elements go by their id (ui:interface:...). Rectangles and points are window pixels from the
// top left, the pixels of input.mouse and of screen.grab; the interface's own units are the pixels divided by ui_scale.
// A click by id goes through the mouse, at the centre of the part of the element its groups show (a control larger than
// its group takes clicks only inside the group), after checking that the press there goes to the element as the widget
// manager would give it: to the deepest control that takes captures in the window under the point. A control of the
// same group drawn over all of the element that acts (the button over a row of a sheet list) takes the press for it. A
// click that a modal window keeps, or that another window or control over the element would take, fails with what
// takes it. A line of a menu has no control: the menu runs the line under the press, and the click fails when
// the menu is still open after it. The answers of the methods that send input say what the screen shows once the
// input is handled. The reads (ui.windows, ui.tree, ui.get) say whether what they read is final, and wait a moment for
// what is still on its way from the server or a download. The password of a password box is never given back, only
// its length.

#include "stdpch.h"

#include "client_ctrl.h"
#include "client_ctrl_methods.h"

#ifdef RYZOM_HAS_CLIENT_CTRL

#include "nel/3d/u_driver.h"
#include "nel/gui/action_handler.h"
#include "nel/gui/ctrl_base.h"
#include "nel/gui/ctrl_base_button.h"
#include "nel/gui/ctrl_draggable.h"
#include "nel/gui/ctrl_scroll.h"
#include "nel/gui/ctrl_text_button.h"
#include "nel/gui/db_manager.h"
#include "nel/gui/group_container.h"
#include "nel/gui/group_editbox.h"
#include "nel/gui/group_html.h"
#include "nel/gui/group_list.h"
#include "nel/gui/group_menu.h"
#include "nel/gui/interface_group.h"
#include "nel/gui/view_renderer.h"
#include "nel/gui/view_text.h"
#include "nel/gui/view_text_formated.h"
#include "nel/gui/view_text_id.h"
#include "nel/gui/view_text_id_formated.h"
#include "nel/gui/widget_manager.h"
#include "nel/misc/cdb_leaf.h"
#include "nel/misc/sheet_id.h"

#include "game_share/skills.h"
#include "client_cfg.h"
#include "entities.h"
#include "far_tp.h"
#include "global.h"
#include "interface_v3/bot_chat_manager.h"
#include "interface_v3/bot_chat_page_mission.h"
#include "interface_v3/bot_chat_page_trade.h"
#include "interface_v3/dbctrl_sheet.h"
#include "interface_v3/dbgroup_list_sheet.h"
#include "interface_v3/dbgroup_list_sheet_mission.h"
#include "interface_v3/dbgroup_list_sheet_text.h"
#include "interface_v3/dbgroup_list_sheet_trade.h"
#include "interface_v3/inventory_manager.h"
#include "interface_v3/macrocmd_manager.h"
#include "interface_v3/sbrick_manager.h"
#include "interface_v3/sphrase_manager.h"
#include "misc.h"
#include "string_manager_client.h"
#include "user_entity.h"

#include <cmath>
#include <deque>

#ifdef DEBUG_NEW
#define new DEBUG_NEW
#endif

using namespace NLMISC;
using namespace NLGUI;

// The tooltip of a weapon of the action editor's Weapon Compatibility row, in interface_v3/action_handler_phrase.cpp
std::string getCombatRestrictTooltip(const CDBCtrlSheet *ctrlSheet);

namespace ClientCtrl {

// findElement and isShown, declared in client_ctrl_methods.h: CWidgetManager::getElementFromId would log an id that is not
// there, and keep it

CInterfaceElement *findElement(const std::string &id)
{
	if (id.empty())
		return nullptr;
	std::vector<CWidgetManager::SMasterGroup> &groups = CWidgetManager::getInstance()->getAllMasterGroup();
	for (uint m = 0; m < groups.size(); ++m)
	{
		if (groups[m].Group == nullptr)
			continue;
		CInterfaceElement *e = groups[m].Group->getElement(id);
		if (e != nullptr)
			return e;
	}
	return nullptr;
}

bool isShown(const CInterfaceElement *e)
{
	for (; e != nullptr; e = e->getParent())
		if (!e->getActive())
			return false;
	return true;
}

// *** what is still on its way ***
//
// Much of what a window shows comes after it opens: the texts the server sends by their id (CViewTextID: the journal,
// the pages of the bot chat, the options of a bubble), the name of the NPC the character talks to in a formatted text
// ($b, $s), the name of a named item (NAMEID), the info of an item (its stats are the server's answer to the info asked
// for its slot: the info window and the buy dialog of a merchant say "Please wait..." until then), the page of a browser
// view, and the lists of a trade or of a choice of missions, which the server sends page by page. A read in that gap
// would take an empty text or "Please wait..." for what the window shows: the reads say what is still on its way, and
// wait a moment for it.

void CPending::add(const std::string &one, const std::string &many)
{
	for (uint i = 0; i < m_Things.size(); ++i)
	{
		if (m_Things[i].One == one)
		{
			++m_Things[i].Count;
			return;
		}
	}
	CThing thing;
	thing.One = one;
	thing.Many = many;
	thing.Count = 1;
	m_Things.push_back(thing);
}

CJsonValue CPending::json() const
{
	CJsonValue list = CJsonValue::array();
	for (uint i = 0; i < m_Things.size(); ++i)
	{
		const CThing &thing = m_Things[i];
		if (!thing.Many.empty())
			list.push(toString("%u %s", thing.Count, (thing.Count == 1 ? thing.One : thing.Many).c_str()));
		else if (thing.Count > 1)
			list.push(toString("%s (%u)", thing.One.c_str(), thing.Count));
		else
			list.push(thing.One);
	}
	return list;
}

std::string CPending::text() const
{
	CJsonValue list = json();
	std::string s;
	for (uint i = 0; i < list.size(); ++i)
		s += (i > 0 ? ", " : "") + list.at(i).getString();
	return s;
}

namespace {

// ms: a trade list is there once the server answered its session and the list stopped growing this long, as the server
// marks every page of a shop as having a next one (CCharacterShoppingList::fillTradePage)
const TTime s_TradeListSettle = 600;
// seconds: how long a read waits by default for what is on its way, and at most
const double s_DefaultReadWait = 2.0;
const double s_MaxReadWait = 10.0;
// ms between two looks of a read that waits
const TTime s_ReadLookMs = 100;

/// How many rows of a trade list held something at the last look, and when that changed
struct CListGrowth
{
	uint Filled;
	TTime ChangedAt;

	CListGrowth()
	    : Filled(0)
	    , ChangedAt(0)
	{
	}
};

// the trade lists looked at, by id
std::map<std::string, CListGrowth> s_TradeLists;

std::string shownTitle(const CGroupContainer *container);

/// What a look at what is on its way needs once: the windows that wait for the info of an item, with what they wait for
struct CPendingContext
{
	std::vector<std::pair<const CInterfaceElement *, std::string> > InfoWindows;
	bool InGame;

	CPendingContext()
	{
		// the inventories, the bot chat and the entities are those of the game: out of it, and in a far teleport that
		// makes the character again, there are none to ask
		InGame = UserEntity != nullptr && FarTP.isIngame() && !FarTP.isFarTPInProgress();
		if (!InGame)
			return;
		// a window waits while the info of the slot is not the item's yet, as refreshItemHelp tells it, and only while
		// the inventory asks the server for it (updateItemInfoQueue): the slots of a trade, or a slot that still holds
		// the item; once the item is sold, dropped or moved nobody asks, and the window keeps what it shows
		const std::list<IItemInfoWaiter *> &waiters = getInventory().getItemInfoWaiters();
		for (std::list<IItemInfoWaiter *>::const_iterator it = waiters.begin(); it != waiters.end(); ++it)
		{
			const CInterfaceGroup *window = (*it)->getInfoWindow();
			const uint slot = (*it)->ItemSlotId;
			if (window == nullptr || getInventory().isItemInfoUpToDate(slot))
				continue;
			if ((slot >> CItemInfos::SlotIdIndexBitSize) != INVENTORIES::trading && (*it)->ItemSheet != getInventory().getItemSheetForSlotId(slot))
				continue;
			// the item by the title of its window, the name its slot gives it (the help windows and the buy dialog take it
			// from the slot), else by the name of its sheet
			const CGroupContainer *container = dynamic_cast<const CGroupContainer *>(window);
			std::string name = container != nullptr ? shownTitle(container) : std::string();
			if (name.empty())
			{
				CSheetId sheet((*it)->ItemSheet);
				const char *localized = STRING_MANAGER::CStringManagerClient::getItemLocalizedName(sheet);
				name = localized != nullptr && localized[0] != '\0' ? std::string(localized) : sheet.toString();
			}
			InfoWindows.push_back(std::make_pair(window, "item info of " + name));
		}
	}
};

/// Whether a text by id waits for its string, which the view takes when the server sent it. The id 0xFFFFFFFF is no
/// text (the empty dynamic string, the id a view has before one is given), and 0 is none either (the database leaves an
/// empty entry at 0): a view of these is never given a string.
bool textIdPending(const CViewTextID *view)
{
	// a view linked to the database takes the id of its leaf when it is drawn: a window that just opened, or a view
	// linked anew, holds the former id until then
	const uint32 id = view->getNextTextId();
	if (id == 0 || id == 0xFFFFFFFF || view->isTextReceived())
		return false;
	// a view not drawn since it opened or got its id takes the string at its next draw when the client has it: asked as
	// its class asks for it (a formatted text by id always for a dynamic string)
	std::string text;
	STRING_MANAGER::CStringManagerClient *strings = STRING_MANAGER::CStringManagerClient::instance();
	if (view->getDynamicString() || dynamic_cast<const CViewTextIDFormated *>(view) != nullptr)
		return !strings->getDynString(id, text);
	return !strings->getString(id, text);
}

/// Whether a formatted text waits for a name from the server, as CRyzomTextFormatter reads it: the character's own ($p,
/// $P), or the string of the name id of the NPC the character talks to ($b, $s)
bool formattedPending(const CViewTextFormated *view, const CPendingContext &context)
{
	const std::string &format = view->getFormatString();
	if (!context.InGame || ClientCfg.Local)
		return false;
	if ((format.find("$p") != std::string::npos || format.find("$P") != std::string::npos) && UserEntity->getEntityName().empty())
		return true;
	if (format.find("$b") == std::string::npos && format.find("$s") == std::string::npos)
		return false;
	const CLFECOMMON::TCLEntityId trader = UserEntity->trader();
	CEntityCL *e = trader != CLFECOMMON::INVALID_SLOT ? EntitiesMngr.entity(trader) : nullptr;
	std::string name;
	return e != nullptr && e->getNameId() != 0 && !STRING_MANAGER::CStringManagerClient::instance()->getString(e->getNameId(), name);
}

/// Whether the list of a trade is loading: the server has not answered the session yet, or the list grew in the last
/// moment (as npc.options reads the list)
bool tradeListLoading(const CDBGroupListSheetTrade *list, const CPendingContext &context)
{
	if (!context.InGame || dynamic_cast<CBotChatPageTrade *>(CBotChatManager::getInstance()->getCurrPage()) == nullptr)
		return false;
	uint filled = 0;
	for (uint i = 0; i < list->getNbSheet(); ++i)
	{
		const CDBCtrlSheet *sheet = list->getSheet(i);
		if (sheet != nullptr && sheet->getSheetId() != 0)
			++filled;
	}
	// a mission option chosen meanwhile starts another session and leaves the list as it was
	const CCDBNodeLeaf *session = NLGUI::CDBManager::getInstance()->getDbProp("SERVER:TRADING:SESSION", false);
	if (filled == 0 && (session == nullptr || (uint16)session->getValue32() != CBotChatManager::getInstance()->getSessionID()))
		return true;
	const TTime now = CTime::getLocalTime();
	CListGrowth &growth = s_TradeLists[list->getId()];
	if (growth.ChangedAt == 0 || growth.Filled != filled)
	{
		growth.Filled = filled;
		growth.ChangedAt = now;
	}
	return now - growth.ChangedAt < s_TradeListSettle;
}

/// Whether the list of a choice of missions is loading: the server has not sent its last page of the session
bool missionListLoading(const CPendingContext &context)
{
	if (!context.InGame || dynamic_cast<CBotChatPageMission *>(CBotChatManager::getInstance()->getCurrPage()) == nullptr)
		return false;
	const CCDBNodeLeaf *session = NLGUI::CDBManager::getInstance()->getDbProp("SERVER:CHOOSE_MISSIONS:SESSION", false);
	const CCDBNodeLeaf *hasNext = NLGUI::CDBManager::getInstance()->getDbProp("SERVER:CHOOSE_MISSIONS:HAS_NEXT", false);
	return session == nullptr || hasNext == nullptr || (uint16)session->getValue32() != CBotChatManager::getInstance()->getSessionID() || hasNext->getValueBool();
}

/// Something an element shows that is on its way: how one is said, and how several are said after their count (empty
/// for a thing that is named)
struct CPendingThing
{
	std::string One, Many;

	bool set(const std::string &one, const std::string &many)
	{
		One = one;
		Many = many;
		return true;
	}
};

/// Whether an element itself shows something that is on its way, and what
bool ownPending(const CInterfaceElement *e, const CPendingContext &context, CPendingThing &thing)
{
	for (uint i = 0; i < context.InfoWindows.size(); ++i)
		if (context.InfoWindows[i].first == e)
			return thing.set(context.InfoWindows[i].second, std::string());
	if (const CViewTextID *view = dynamic_cast<const CViewTextID *>(e))
		return textIdPending(view) && thing.set("text from the server", "texts from the server");
	if (const CViewTextFormated *view = dynamic_cast<const CViewTextFormated *>(e))
		return formattedPending(view, context) && thing.set("text from the server", "texts from the server");
	if (const CDBCtrlSheet *sheet = dynamic_cast<const CDBCtrlSheet *>(e))
	{
		// a named item takes its name from a dynamic string (getItemActualName)
		std::string name;
		return sheet->getType() == CCtrlSheetInfo::SheetType_Item && sheet->getSheetId() != 0 && sheet->getItemNameId() != 0
		    && !STRING_MANAGER::CStringManagerClient::instance()->getDynString(sheet->getItemNameId(), name) && thing.set("item name from the server", "item names from the server");
	}
	if (const CGroupHTML *html = dynamic_cast<const CGroupHTML *>(e))
		return const_cast<CGroupHTML *>(html)->isBrowsing() && thing.set("web page loading", std::string());
	if (const CDBGroupListSheetTrade *list = dynamic_cast<const CDBGroupListSheetTrade *>(e))
		return tradeListLoading(list, context) && thing.set("trade list loading", std::string());
	if (dynamic_cast<const CDBGroupListSheetMission *>(e) != nullptr)
		return missionListLoading(context) && thing.set("mission list loading", std::string());
	return false;
}

/// What is on its way in a shown element and below it
void walkPending(const CInterfaceElement *e, const CPendingContext &context, CPending &pending)
{
	if (e == nullptr || !e->getActive())
		return;
	CPendingThing thing;
	if (ownPending(e, context, thing))
		pending.add(thing.One, thing.Many);
	// the lists of children are given by a group that is not const
	CInterfaceGroup *group = dynamic_cast<CInterfaceGroup *>(const_cast<CInterfaceElement *>(e));
	if (group == nullptr)
		return;
	const std::vector<CInterfaceGroup *> &groups = group->getGroups();
	for (uint i = 0; i < groups.size(); ++i)
		walkPending(groups[i], context, pending);
	const std::vector<CCtrlBase *> &ctrls = group->getControls();
	for (uint i = 0; i < ctrls.size(); ++i)
		walkPending(ctrls[i], context, pending);
	const std::vector<CViewBase *> &views = group->getViews();
	for (uint i = 0; i < views.size(); ++i)
		walkPending(views[i], context, pending);
}

/// What is on its way in the part of the interface below root, and in what holds root that waits for something (the
/// window that waits for the info of an item, the list or the browser view it is in); in every shown window for null
void findPendingWith(const CInterfaceElement *root, const CPendingContext &context, CPending &pending)
{
	if (root != nullptr)
	{
		if (!isShown(root))
			return;
		walkPending(root, context, pending);
		CPendingThing thing;
		for (const CInterfaceElement *e = root->getParent(); e != nullptr; e = e->getParent())
			if (ownPending(e, context, thing))
				pending.add(thing.One, thing.Many);
		return;
	}
	std::vector<CWidgetManager::SMasterGroup> &masters = CWidgetManager::getInstance()->getAllMasterGroup();
	for (uint m = 0; m < masters.size(); ++m)
	{
		if (masters[m].Group == nullptr || !masters[m].Group->getActive())
			continue;
		for (uint p = 0; p < WIN_PRIORITY_MAX; ++p)
		{
			const std::list<CInterfaceGroup *> &list = masters[m].PrioritizedWindows[p];
			for (std::list<CInterfaceGroup *>::const_iterator it = list.begin(); it != list.end(); ++it)
				walkPending(*it, context, pending);
		}
	}
}

} // anonymous namespace

void findPending(const CInterfaceElement *root, CPending &pending)
{
	CPendingContext context;
	findPendingWith(root, context, pending);
}

bool readWait(CCtrlCall &call, TTime &ms)
{
	const CJsonValue &arg = call.getArgs().get("wait");
	const double seconds = arg.isNull() ? s_DefaultReadWait : arg.getNumber();
	if (seconds < 0.0 || seconds > s_MaxReadWait)
	{
		call.fail(toString("wait is 0 to %g seconds", s_MaxReadWait));
		return false;
	}
	ms = (TTime)(seconds * 1000.0 + 0.5);
	return true;
}

void setReadiness(CJsonValue &result, const CPending &pending)
{
	result.set("ready", pending.empty());
	if (pending.empty())
		return;
	result.set("pending", pending.json());
	const std::string note = "not final yet: read again for what is still on its way (wait sets how long a read waits for it)";
	const std::string before = result.get("note").getString();
	result.set("note", before.empty() ? note : before + "; " + note);
}

namespace {

/// The window size in pixels and the interface size in its units
struct CUiScale
{
	uint32 WindowWidth, WindowHeight;
	uint32 UiWidth, UiHeight;
	double Scale;

	CUiScale()
	{
		Driver->getWindowSize(WindowWidth, WindowHeight);
		CViewRenderer::getInstance()->getScreenSize(UiWidth, UiHeight);
		// the scale the renderer draws with: the interface size is it rounded down
		Scale = CViewRenderer::getInstance()->getInterfaceScale();
		if (Scale <= 0.0)
			Scale = 1.0;
	}

	bool hasArea() const { return WindowWidth > 0 && WindowHeight > 0 && UiWidth > 0 && UiHeight > 0; }

	CJsonValue rect(const CInterfaceElement *e) const
	{
		// the interface counts from the bottom left
		CJsonValue r = CJsonValue::object();
		r.set("x", std::floor(e->getXReal() * Scale + 0.5));
		r.set("y", std::floor(WindowHeight - (e->getYReal() + e->getHReal()) * Scale + 0.5));
		r.set("width", std::floor(e->getWReal() * Scale + 0.5));
		r.set("height", std::floor(e->getHReal() * Scale + 0.5));
		return r;
	}

	/// The interface point the pointer goes to for a window pixel, as the client computes it from the event postMouse
	/// posts: the position in 0..1 as a float, times the interface size, rounded (CWidgetManager::handleMouseMoveEvent)
	void toUi(double px, double py, sint32 &ux, sint32 &uy) const
	{
		float x = (float)(px / (double)WindowWidth);
		float y = (float)(1.0 - py / (double)WindowHeight);
		ux = (sint32)std::floor(x * UiWidth + 0.5f);
		uy = (sint32)std::floor(y * UiHeight + 0.5f);
	}

	/// The window pixel that toUi takes back to an interface point
	void toWindow(sint32 ux, sint32 uy, double &px, double &py) const
	{
		px = (double)ux * WindowWidth / UiWidth;
		py = WindowHeight - (double)uy * WindowHeight / UiHeight;
	}

	/// The interface point at the centre of the part of an element where the mouse reaches it, inside it by the rule of
	/// CInterfaceElement::isIn: x in [x, x + w), y in (y, y + h]. That part is its rectangle within the rectangle and
	/// the clip of every group it is in, as CInterfaceGroup::getCtrlsUnder tests them: a control larger than its group
	/// takes clicks only inside the group. False, with the group that leaves nothing of it in clippedBy, when no part
	/// is left (a row of a list scrolled out of view). An element without an area of its own has nothing to clip: its
	/// point is its centre as it is, and what takes a press there decides.
	bool centreUi(const CInterfaceElement *e, sint32 &ux, sint32 &uy, const CInterfaceGroup **clippedBy = nullptr) const
	{
		sint32 x0 = e->getXReal(), y0 = e->getYReal();
		sint32 x1 = x0 + e->getWReal(), y1 = y0 + e->getHReal();
		if (x0 >= x1 || y0 >= y1)
		{
			ux = e->getXReal() + e->getWReal() / 2;
			uy = e->getYReal() + (e->getHReal() + 1) / 2;
			return true;
		}
		for (const CInterfaceGroup *g = e->getParent(); g != nullptr; g = g->getParent())
		{
			clip(g->getXReal(), g->getYReal(), g->getWReal(), g->getHReal(), x0, y0, x1, y1);
			// the clip of a group with a size limit, as CInterfaceGroup::computeClipContribution gives it
			sint32 cx = g->getXReal(), cy = g->getYReal(), cw = g->getWReal(), ch = g->getHReal();
			if (g->getMaxWReal() < cw)
			{
				if (g->getPosRef() == Hotspot_TR || g->getPosRef() == Hotspot_MR || g->getPosRef() == Hotspot_BR)
					cx = g->getXReal() + g->getWReal() - g->getMaxWReal();
				cw = g->getMaxWReal();
			}
			if (g->getMaxHReal() < ch)
			{
				if (g->getPosRef() == Hotspot_TL || g->getPosRef() == Hotspot_TM || g->getPosRef() == Hotspot_TR)
					cy = g->getYReal() + g->getHReal() - g->getMaxHReal();
				ch = g->getMaxHReal();
			}
			clip(cx, cy, cw, ch, x0, y0, x1, y1);
			if (x0 >= x1 || y0 >= y1)
			{
				if (clippedBy != nullptr)
					*clippedBy = g;
				return false;
			}
		}
		ux = x0 + (x1 - x0) / 2;
		uy = y0 + (y1 - y0 + 1) / 2;
		return true;
	}

	bool centre(const CInterfaceElement *e, double &px, double &py, const CInterfaceGroup **clippedBy = nullptr) const
	{
		sint32 ux, uy;
		if (!centreUi(e, ux, uy, clippedBy))
			return false;
		toWindow(ux, uy, px, py);
		return true;
	}

	/// The rectangle a group shows of what is in it, in interface units: its own, narrowed by its size limit as
	/// CInterfaceGroup::computeClipContribution does (the view of a list that scrolls)
	static void groupClip(const CInterfaceGroup *g, sint32 &x0, sint32 &y0, sint32 &x1, sint32 &y1)
	{
		sint32 cx = g->getXReal(), cy = g->getYReal(), cw = g->getWReal(), ch = g->getHReal();
		if (g->getMaxWReal() < cw)
		{
			if (g->getPosRef() == Hotspot_TR || g->getPosRef() == Hotspot_MR || g->getPosRef() == Hotspot_BR)
				cx = g->getXReal() + g->getWReal() - g->getMaxWReal();
			cw = g->getMaxWReal();
		}
		if (g->getMaxHReal() < ch)
		{
			if (g->getPosRef() == Hotspot_TL || g->getPosRef() == Hotspot_TM || g->getPosRef() == Hotspot_TR)
				cy = g->getYReal() + g->getHReal() - g->getMaxHReal();
			ch = g->getMaxHReal();
		}
		x0 = cx;
		y0 = cy;
		x1 = cx + cw;
		y1 = cy + ch;
	}

private:
	/// Narrows x0..x1, y0..y1 to a rectangle
	static void clip(sint32 x, sint32 y, sint32 w, sint32 h, sint32 &x0, sint32 &y0, sint32 &x1, sint32 &y1)
	{
		x0 = std::max(x0, x);
		y0 = std::max(y0, y);
		x1 = std::min(x1, x + w);
		y1 = std::min(y1, y + h);
	}
};

/// The failure of a call aimed at an element that its groups clip away entirely
std::string clippedAway(const std::string &id, const CInterfaceGroup *clippedBy)
{
	return toString("'%s' is outside what its group %s shows (a row of a list scrolled out of view, or a part cut off): ui.scroll_to brings a row of a list into view", id.c_str(),
	    clippedBy != nullptr ? clippedBy->getId().c_str() : "?");
}

/// The title a container shows: the text of its title view, open or closed, whatever its title class (a key, a
/// database text, a format); without the view, or before a formatted view has filled its text at its first draw,
/// the title by the rule of CViewText::setTextLocalized
std::string shownTitle(const CGroupContainer *container)
{
	const std::string viewId = container->getId() + (container->isOpen() ? ":titopen" : ":titclose");
	// the container's own lookup: the widget manager's logs every id it does not find
	const CViewText *view = dynamic_cast<const CViewText *>(const_cast<CGroupContainer *>(container)->getElement(viewId));
	if (view != nullptr && !view->getText().empty())
		return view->getText();
	const std::string title = container->getTitle();
	if (container->isLocalize() && NLMISC::startsWith(title, "ui"))
		return CI18N::get(title);
	// an empty view of another title class would give a database path or a format: nothing until it is drawn
	return view != nullptr ? std::string() : title;
}

CJsonValue scaleJson(const CUiScale &s)
{
	CJsonValue r = CJsonValue::object();
	r.set("window", CJsonValue::object().set("width", s.WindowWidth).set("height", s.WindowHeight));
	r.set("interface", CJsonValue::object().set("width", s.UiWidth).set("height", s.UiHeight));
	r.set("ui_scale", std::floor(s.Scale * 1000.0 + 0.5) / 1000.0);
	return r;
}

bool isPasswordBox(const CGroupEditBox *edit)
{
	return edit->getProperty("enter_type") == "password";
}

/// What an edit box holds: its text, or only the length of a password
void setInput(CJsonValue &o, const CGroupEditBox *edit)
{
	if (isPasswordBox(edit))
	{
		o.set("password", true);
		o.set("input_length", (uint32)edit->getInputStringRef().size());
	}
	else
	{
		o.set("input", edit->getInputString());
	}
	if (edit->getFrozen())
		o.set("frozen", true);
}

/// The kind of what a slot holds, by its type as the slot resolves it (a slot of type auto takes the type of its sheet)
const char *slotKind(CCtrlSheetInfo::TSheetType type)
{
	switch (type)
	{
	case CCtrlSheetInfo::SheetType_Item: return "item";
	case CCtrlSheetInfo::SheetType_Pact: return "pact";
	case CCtrlSheetInfo::SheetType_Skill: return "skill";
	case CCtrlSheetInfo::SheetType_Auto: return "auto";
	case CCtrlSheetInfo::SheetType_Macro: return "macro";
	case CCtrlSheetInfo::SheetType_GuildFlag: return "guild_flag";
	case CCtrlSheetInfo::SheetType_Mission: return "mission";
	case CCtrlSheetInfo::SheetType_SBrick: return "brick";
	case CCtrlSheetInfo::SheetType_SPhraseId: return "phrase";
	case CCtrlSheetInfo::SheetType_SPhrase: return "phrase_sheet";
	case CCtrlSheetInfo::SheetType_Teleport_Location: return "teleport_location";
	case CCtrlSheetInfo::SheetType_ElevatorDestination: return "elevator_destination";
	case CCtrlSheetInfo::SheetType_OutpostBuilding: return "outpost_building";
	}
	return "unknown";
}

/// Sets a name that is there: a lookup that finds nothing gives an empty one
void setName(CJsonValue &o, const char *name)
{
	if (name != nullptr && name[0] != '\0')
		o.set("name", name);
}

/// A leaf of a slot's item branch (QUANTITY, QUALITY...), 0 when the branch has none
sint32 slotLeaf(const CDBCtrlSheet *sheet, const char *leaf)
{
	CCDBNodeLeaf *node = NLGUI::CDBManager::getInstance()->getDbProp(sheet->getSheet() + ":" + leaf, false);
	return node != nullptr ? node->getValue32() : 0;
}

/// The item an item slot shows, with the fields of inventory.list (sheet, name, quantity, quality, locked, owner_locked)
/// into o; the name is the one the slot gives in its tooltip: a plot item of a Ring scenario by the scenario's name for
/// it, a named item by its own name, a crafted one with its class and stats. False for an empty slot.
bool slotItemJson(const CDBCtrlSheet *sheet, CJsonValue &o)
{
	sint32 id = sheet->getSheetId();
	if (id == 0)
		return false;
	o.set("sheet", CSheetId((uint32)id).toString());
	std::string name = sheet->getItemActualName();
	if (!name.empty())
		o.set("name", name);
	// a slot that does not show its quantity or quality is not linked to it; the leaves are read through the slot's
	// branch, as a slot linked while it held no item has no node for them
	if (sheet->getUseQuantity())
		o.set("quantity", slotLeaf(sheet, "QUANTITY"));
	if (sheet->getUseQuality())
		o.set("quality", slotLeaf(sheet, "QUALITY"));
	CCDBNodeLeaf *locked = sheet->getItemLockedPtr();
	if (locked != nullptr && locked->getValue32() != 0)
		o.set("locked", locked->getValue32());
	// the lock its owner put on it, which the slot draws as a lock
	if (sheet->getLockedByOwner())
		o.set("owner_locked", true);
	return true;
}

/// What a slot (a sheet control) holds: slot_kind, then the item of an item slot, the sheet and name of a brick or a
/// phrase sheet, the phrase of the phrase book, the macro or the skill; empty when it holds nothing
void setSlot(CJsonValue &o, const CDBCtrlSheet *sheet)
{
	CCtrlSheetInfo::TSheetType type = sheet->getType();
	o.set("slot_kind", slotKind(type));
	bool empty = false;
	switch (type)
	{
	case CCtrlSheetInfo::SheetType_Item: {
		CJsonValue item = CJsonValue::object();
		empty = !slotItemJson(sheet, item);
		if (!empty)
			o.set("item", item);
		break;
	}
	case CCtrlSheetInfo::SheetType_SBrick:
	case CCtrlSheetInfo::SheetType_SPhrase:
	case CCtrlSheetInfo::SheetType_Pact:
	case CCtrlSheetInfo::SheetType_OutpostBuilding: {
		empty = sheet->getSheetId() == 0;
		if (empty)
			break;
		CSheetId id((uint32)sheet->getSheetId());
		o.set("sheet", id.toString());
		// a weapon of the action editor's Weapon Compatibility row is named as its tooltip says, whether the action
		// is compatible with it; its brick's name is only the pattern of that text
		if (type == CCtrlSheetInfo::SheetType_SBrick && sheet->getContextHelpActionHandler() == "phrase_combat_restrict_tooltip")
			setName(o, getCombatRestrictTooltip(sheet).c_str());
		else if (type == CCtrlSheetInfo::SheetType_SBrick)
			setName(o, STRING_MANAGER::CStringManagerClient::getSBrickLocalizedName(id));
		else if (type == CCtrlSheetInfo::SheetType_SPhrase)
			setName(o, STRING_MANAGER::CStringManagerClient::getSPhraseLocalizedName(id));
		else if (type == CCtrlSheetInfo::SheetType_OutpostBuilding)
			setName(o, STRING_MANAGER::CStringManagerClient::getOutpostBuildingLocalizedName(id));
		break;
	}
	case CCtrlSheetInfo::SheetType_SPhraseId: {
		sint32 phrase = sheet->getSPhraseId();
		empty = phrase == 0;
		if (empty)
			break;
		o.set("phrase_id", phrase);
		setName(o, CSPhraseManager::getInstance()->getPhrase((uint32)phrase).Name.toUtf8().c_str());
		break;
	}
	case CCtrlSheetInfo::SheetType_Macro: {
		sint32 macro = sheet->getMacroId();
		empty = macro < 0;
		if (empty)
			break;
		o.set("macro_id", macro);
		// the manager's own lookup warns of an id it does not have
		const std::vector<CMacroCmd> &macros = CMacroCmdManager::getInstance()->getMacros();
		for (uint i = 0; i < macros.size(); ++i)
			if (macros[i].ID == macro)
				setName(o, macros[i].Name.c_str());
		break;
	}
	case CCtrlSheetInfo::SheetType_Skill: {
		// the sheet id of a skill slot is the skill
		sint32 skill = sheet->getSheetId();
		empty = skill < 0 || skill >= SKILLS::NUM_SKILLS;
		if (empty)
			break;
		o.set("skill", SKILLS::toString((uint16)skill));
		setName(o, STRING_MANAGER::CStringManagerClient::getSkillLocalizedName((SKILLS::ESkills)skill));
		break;
	}
	default:
		empty = sheet->getSheetId() == 0;
		break;
	}
	if (empty)
	{
		o.set("empty", true);
		return;
	}
	// as the slot draws what it holds: red when the character does not meet its requirements, else grayed (an action
	// of the Action Progression not learnt yet, an action of the bar that the hands or the moment do not allow, a locked
	// or worn item)
	if (!sheet->getUseable())
		o.set("red", true);
	else if (sheet->getGrayed() || (type == CCtrlSheetInfo::SheetType_Item && (sheet->getItemWeared() || sheet->getItemBeastGrayed())))
		o.set("grayed", true);
}

/// What a tool needs to know of an element, without its children
CJsonValue elementJson(const CInterfaceElement *e, const CUiScale &scale)
{
	CJsonValue o = CJsonValue::object();
	o.set("id", e->getId());
	o.set("type", const_cast<CInterfaceElement *>(e)->getClassName());
	o.set("rect", scale.rect(e));
	o.set("active", e->getActive());
	if (e->getActive() && !isShown(e))
	{
		o.set("hidden_by_parent", true);
	}
	else if (e->getActive())
	{
		// shown but cut off by its groups: a row of a list scrolled out of view takes no click
		sint32 ux, uy;
		if (!scale.centreUi(e, ux, uy))
			o.set("out_of_view", true);
	}
	if (const CViewText *text = dynamic_cast<const CViewText *>(e))
		o.set("text", text->getText());
	// a grayed line of a menu is shown but not run
	if (const CViewTextMenu *line = dynamic_cast<const CViewTextMenu *>(e))
		if (line->getGrayed())
			o.set("grayed", true);
	if (const CCtrlTextButton *button = dynamic_cast<const CCtrlTextButton *>(e))
		o.set("text", button->getText());
	if (const CGroupEditBox *edit = dynamic_cast<const CGroupEditBox *>(e))
		setInput(o, edit);
	if (const CGroupContainer *container = dynamic_cast<const CGroupContainer *>(e))
		o.set("title", shownTitle(container));
	if (const CDBCtrlSheet *sheet = dynamic_cast<const CDBCtrlSheet *>(e))
		setSlot(o, sheet);
	if (const CCtrlBase *ctrl = dynamic_cast<const CCtrlBase *>(e))
	{
		std::string help = ctrl->getDefaultContextHelp();
		if (!help.empty())
			o.set("tooltip", help);
	}
	if (const CCtrlBaseButton *button = dynamic_cast<const CCtrlBaseButton *>(e))
	{
		// the handlers the button runs (its properties give them only in the interface editor)
		std::string left = button->_getActionOnLeftClick();
		if (!left.empty())
		{
			o.set("onclick_l", left);
			std::string params = button->_getParamsOnLeftClick();
			if (!params.empty())
				o.set("params_l", params);
		}
		std::string right = button->_getActionOnRightClick();
		if (!right.empty())
			o.set("onclick_r", right);
		o.set("pushed", button->getPushed());
		if (button->getFrozen())
			o.set("frozen", true);
	}
	return o;
}

/// The separator a menu draws over the place of a separator line: a group the menu names menu_separator
/// (CGroupSubMenu::addSeparatorAtIndex), an id that leads to no element
bool isMenuSeparatorDrawn(const CInterfaceElement *e)
{
	return e->getId() == "menu_separator" && dynamic_cast<const CGroupSubMenu *>(e->getParent()) != nullptr;
}

/// The place of a separator among the lines of a menu: the list of a menu holds a view per line and a group per separator
bool isMenuSeparatorPlace(const CInterfaceElement *e)
{
	const CGroupList *list = dynamic_cast<const CGroupList *>(e->getParent());
	return list != nullptr && dynamic_cast<const CInterfaceGroup *>(e) != nullptr && dynamic_cast<const CGroupSubMenu *>(list->getParent()) != nullptr;
}

/// A shown row of a sheet list, by where it is drawn: top to bottom, then left to right
struct CListRow
{
	CDBCtrlSheet *Sheet;

	bool operator<(const CListRow &other) const
	{
		if (Sheet->getYReal() != other.Sheet->getYReal())
			return Sheet->getYReal() > other.Sheet->getYReal();
		return Sheet->getXReal() < other.Sheet->getXReal();
	}
};

/// The rows of a sheet list (a bag, a trade list, the actions of the phrase book) as a player sees them, top to bottom:
/// each shown row with its slot's id (ui.click and ui.drag take it), what the slot holds as ui.tree gives it (name,
/// quality, quantity, red or grayed), the text of a row of text (a trade list's names with their prices), and
/// out_of_view for a row scrolled out of view; contains keeps the rows whose id, text or name has the word. Each row
/// counts against the budget of the walk.
CJsonValue listRows(const IListSheetBase *list, const CUiScale &scale, const std::string &contains, uint &budget, bool &truncated)
{
	std::vector<CListRow> shown;
	for (uint i = 0; i < list->getNbSheet(); ++i)
	{
		CListRow row;
		row.Sheet = list->getSheet(i);
		// the list hides a row its filters leave out, or one that holds nothing
		if (row.Sheet != nullptr && row.Sheet->getActive())
			shown.push_back(row);
	}
	std::stable_sort(shown.begin(), shown.end());
	CJsonValue rows = CJsonValue::array();
	for (uint i = 0; i < shown.size(); ++i)
	{
		CDBCtrlSheet *sheet = shown[i].Sheet;
		CJsonValue o = CJsonValue::object();
		o.set("id", sheet->getId());
		setSlot(o, sheet);
		// a list of text rows draws a text beside each slot, ...:textN beside ...:sheetN (the list sorts its rows, so N
		// is the slot's own, not its place among the rows)
		const std::string &id = sheet->getId();
		const std::string::size_type at = id.rfind(":sheet");
		CViewText *text = nullptr;
		if (dynamic_cast<const CDBGroupListSheetText *>(list) != nullptr && at != std::string::npos)
			text = dynamic_cast<CViewText *>(findElement(id.substr(0, at) + ":text" + id.substr(at + 6)));
		if (text != nullptr && text->getActive())
			o.set("text", text->getText());
		sint32 ux, uy;
		if (!scale.centreUi(sheet, ux, uy))
			o.set("out_of_view", true);
		if (!contains.empty() && toLowerAscii(sheet->getId()).find(contains) == std::string::npos
		    && toLowerAscii(o.get("text").getString()).find(contains) == std::string::npos
		    && toLowerAscii(o.get("item").get("name").getString()).find(contains) == std::string::npos
		    && toLowerAscii(o.get("name").getString()).find(contains) == std::string::npos)
			continue;
		if (budget == 0)
		{
			truncated = true;
			break;
		}
		--budget;
		rows.push(o);
	}
	return rows;
}

/// Decoration in a tree: a view or a group whose element says no more than where it is (a frame, border or background
/// bitmap, a group left with no children to give); controls take input, so they always count
bool isDecoration(const CInterfaceElement *e, const CJsonValue &node)
{
	if (dynamic_cast<const CCtrlBase *>(e) != nullptr && dynamic_cast<const CInterfaceGroup *>(e) == nullptr)
		return false;
	const CJsonValue::TMembers &members = node.members();
	for (uint i = 0; i < members.size(); ++i)
	{
		const std::string &key = members[i].first;
		if (key != "id" && key != "type" && key != "rect" && key != "active" && key != "hidden_by_parent"
		    && key != "out_of_view")
			return false;
	}
	return true;
}

struct CTreeWalk
{
	const CUiScale *Scale;
	const CPendingContext *Pending;
	uint MaxDepth;
	uint Budget;
	bool ActiveOnly;
	/// A sheet list gives its rows in short (listRows) instead of its elements, and decoration below the root is left
	/// out (isDecoration) unless contains names it
	bool Rows;
	std::string Contains;
	bool Truncated;

	/// The element and what is below it; a filter keeps the path to what it matches
	bool walk(CInterfaceElement *e, uint depth, CJsonValue &out)
	{
		if (ActiveOnly && !e->getActive())
			return false;
		// a menu's separator is given once, at its place among the lines, without an id: it is not clicked
		if (isMenuSeparatorDrawn(e))
			return false;
		if (Budget == 0)
		{
			Truncated = true;
			return false;
		}
		if (isMenuSeparatorPlace(e))
		{
			if (!Contains.empty())
				return false;
			--Budget;
			out.push(CJsonValue::object().set("separator", true).set("rect", Scale->rect(e)).set("active", e->getActive()));
			return true;
		}
		// the slot of this element is taken before its children are walked, and given back when the filter leaves it out
		--Budget;
		CJsonValue node = elementJson(e, *Scale);
		// what a shown element waits for: an empty text that is on its way is not an empty text
		CPendingThing thing;
		if (e->getActive() && ownPending(e, *Pending, thing) && isShown(e))
			node.set("pending", thing.One);
		bool matches = Contains.empty() || toLowerAscii(e->getId()).find(Contains) != std::string::npos
		    || toLowerAscii(node.get("text").getString()).find(Contains) != std::string::npos
		    || toLowerAscii(node.get("item").get("name").getString()).find(Contains) != std::string::npos
		    || toLowerAscii(node.get("name").getString()).find(Contains) != std::string::npos
		    || toLowerAscii(node.get("title").getString()).find(Contains) != std::string::npos;
		const bool named = !Contains.empty() && matches;
		CInterfaceGroup *group = dynamic_cast<CInterfaceGroup *>(e);
		const IListSheetBase *list = Rows ? dynamic_cast<const IListSheetBase *>(e) : nullptr;
		if (list != nullptr)
		{
			CJsonValue rows = listRows(list, *Scale, Contains, Budget, Truncated);
			node.set("rows", rows);
			matches = matches || rows.size() > 0;
		}
		else if (group != nullptr)
		{
			uint children = (uint)(group->getGroups().size() + group->getControls().size() + group->getViews().size());
			if (depth >= MaxDepth)
			{
				if (children > 0)
					node.set("children_not_shown", children);
			}
			else
			{
				CJsonValue list = CJsonValue::array();
				bool any = false;
				CGroupList *lines = dynamic_cast<CGroupList *>(group);
				if (lines != nullptr && dynamic_cast<CGroupSubMenu *>(lines->getParent()) != nullptr)
				{
					// the lines of a menu and its separators, in the order the menu shows them
					for (uint i = 0; i < lines->getNumChildren(); ++i)
						any = walkChild(lines->getChild(i), depth, list) || any;
				}
				else
				{
					const std::vector<CInterfaceGroup *> &groups = group->getGroups();
					for (uint i = 0; i < groups.size(); ++i)
						any = walkChild(groups[i], depth, list) || any;
					const std::vector<CCtrlBase *> &ctrls = group->getControls();
					for (uint i = 0; i < ctrls.size(); ++i)
						any = walkChild(ctrls[i], depth, list) || any;
					const std::vector<CViewBase *> &views = group->getViews();
					for (uint i = 0; i < views.size(); ++i)
						any = walkChild(views[i], depth, list) || any;
				}
				if (list.size() > 0)
					node.set("children", list);
				matches = matches || any;
			}
		}
		if (!matches || (Rows && depth > 0 && !named && isDecoration(e, node)))
		{
			++Budget;
			return false;
		}
		out.push(node);
		return true;
	}

	bool walkChild(CInterfaceElement *e, uint depth, CJsonValue &list)
	{
		return e != nullptr && walk(e, depth + 1, list);
	}
};

// *** the reads: ui.windows, ui.tree, ui.get ***
//
// A read answers at once when what it reads is ready, or when wait is 0. Otherwise the call stays open, and is answered
// at the first update where nothing of it is on its way any more, at the latest once wait has passed: the answer says
// ready, and what is still on its way when it is not.

/// Answers a read with what is on its way in what it reads
typedef void (*TReadAnswer)(CCtrlCall &call, const CPending &pending);

/// A read that waits for what is on its way in what it reads
class CReadData : public ICtrlCallData
{
public:
	TTime Deadline;
	/// When the read looks again at what it waits for
	TTime NextLook;
	/// The argument that names the element read, null for every shown window
	const char *IdArg;
	TReadAnswer Answer;
};

/// The element a read covers: the one its argument idArg names, null for every shown window (no idArg, or an empty
/// id); false with the call failed when the id names no element
bool readRoot(CCtrlCall &call, const char *idArg, const CInterfaceElement *&root)
{
	root = nullptr;
	const std::string &id = idArg != nullptr ? call.getArgs().get(idArg).getString() : std::string();
	if (id.empty())
		return true;
	root = findElement(id);
	if (root == nullptr)
	{
		call.fail(toString("no interface element '%s'", id.c_str()));
		return false;
	}
	return true;
}

/// Answers a read after a look at the windows in this update, so that the window events and the attention its answer
/// carries agree with it (the windows are looked at four times a second otherwise)
void answerRead(CCtrlCall &call, TReadAnswer answer, const CPending &pending)
{
	lookAtWindowsInNextUpdate();
	trackWindows();
	answer(call, pending);
}

/// Answers the read now when what it reads is ready or it does not wait, else leaves it to pollRead
void startRead(CCtrlCall &call, const char *idArg, TReadAnswer answer)
{
	TTime wait;
	const CInterfaceElement *root;
	if (!readWait(call, wait) || !readRoot(call, idArg, root))
		return;
	CPending pending;
	findPending(root, pending);
	if (pending.empty() || wait == 0)
	{
		answerRead(call, answer, pending);
		return;
	}
	CReadData *data = new CReadData();
	data->Deadline = CTime::getLocalTime() + wait;
	data->NextLook = CTime::getLocalTime() + s_ReadLookMs;
	data->IdArg = idArg;
	data->Answer = answer;
	call.setData(data);
}

void pollRead(CCtrlCall &call)
{
	CReadData &data = *static_cast<CReadData *>(call.getData());
	const TTime now = CTime::getLocalTime();
	const bool late = now >= data.Deadline;
	// what is on its way comes over the network or a download: a look every tenth of a second is soon enough
	if (!late && now < data.NextLook)
		return;
	data.NextLook = now + s_ReadLookMs;
	// a loading screen has no interface to read: the read waits for it, within its wait
	if (!isInterfaceAvailable())
	{
		if (late)
			requireInterface(call);
		return;
	}
	const CInterfaceElement *root;
	if (!readRoot(call, data.IdArg, root))
		return;
	CPending pending;
	findPending(root, pending);
	if (pending.empty() || late)
		answerRead(call, data.Answer, pending);
}

void answerWindows(CCtrlCall &call, const CPending &pending)
{
	CUiScale scale;
	CPendingContext context;
	CWidgetManager *wm = CWidgetManager::getInstance();
	bool all = call.getArgs().get("all").getBool(false);
	CJsonValue masters = CJsonValue::array();
	std::vector<CWidgetManager::SMasterGroup> &groups = wm->getAllMasterGroup();
	for (uint m = 0; m < groups.size(); ++m)
	{
		CWidgetManager::SMasterGroup &mg = groups[m];
		if (mg.Group == nullptr || (!all && !mg.Group->getActive()))
			continue;
		CJsonValue windows = CJsonValue::array();
		// front to back: the highest priority first, the last of a list in front
		for (uint p = WIN_PRIORITY_MAX; p > 0; --p)
		{
			const std::list<CInterfaceGroup *> &list = mg.PrioritizedWindows[p - 1];
			for (std::list<CInterfaceGroup *>::const_reverse_iterator it = list.rbegin(); it != list.rend(); ++it)
			{
				if (!all && !(*it)->getActive())
					continue;
				CJsonValue w = elementJson(*it, scale);
				w.set("priority", p - 1);
				CPending inWindow;
				findPendingWith(*it, context, inWindow);
				if (!inWindow.empty())
					w.set("pending", inWindow.json());
				windows.push(w);
			}
		}
		masters.push(CJsonValue::object().set("id", mg.Group->getId()).set("active", mg.Group->getActive()).set("windows", windows));
	}
	CJsonValue r = scaleJson(scale);
	r.set("master_groups", masters);
	CInterfaceGroup *modal = wm->getModalWindow();
	r.set("modal", modal != nullptr ? CJsonValue(modal->getId()) : CJsonValue());
	CCtrlBase *keyboard = wm->getCaptureKeyboard();
	r.set("keyboard_focus", keyboard != nullptr ? CJsonValue(keyboard->getId()) : CJsonValue());
	// the windows say what each waits for
	r.set("ready", pending.empty());
	if (!pending.empty())
		r.set("note", "not final yet: the windows with pending wait for what they show; read again (wait sets how long a read waits for it)");
	call.reply(r);
}

void methodWindows(CCtrlCall &call)
{
	if (!requireInterface(call))
		return;
	startRead(call, nullptr, answerWindows);
}

void answerTree(CCtrlCall &call, const CPending &pending)
{
	const CJsonValue &args = call.getArgs();
	// a search goes down to the rows of the lists, which sit five or six levels below their window
	sint64 depth = args.get("depth").getInt(args.get("contains").getString().empty() ? 4 : 64);
	sint64 max = args.get("max").getInt(400);
	CUiScale scale;
	CPendingContext context;
	CTreeWalk walk;
	walk.Scale = &scale;
	walk.Pending = &context;
	walk.MaxDepth = (uint)depth;
	walk.Budget = (uint)max;
	walk.ActiveOnly = args.get("active_only").getBool(true);
	walk.Rows = args.get("rows").getBool(true);
	walk.Contains = toLowerAscii(args.get("contains").getString());
	walk.Truncated = false;
	CJsonValue nodes = CJsonValue::array();
	const CInterfaceElement *root;
	if (!readRoot(call, "id", root))
		return;
	if (root != nullptr)
	{
		walk.walk(const_cast<CInterfaceElement *>(root), 0, nodes);
	}
	else
	{
		// the active windows of the active master groups, front to back, each at depth 0 as the root of a tree is
		std::vector<CWidgetManager::SMasterGroup> &groups = CWidgetManager::getInstance()->getAllMasterGroup();
		for (uint m = 0; m < groups.size(); ++m)
		{
			if (groups[m].Group == nullptr || !groups[m].Group->getActive())
				continue;
			for (uint p = WIN_PRIORITY_MAX; p > 0; --p)
			{
				const std::list<CInterfaceGroup *> &list = groups[m].PrioritizedWindows[p - 1];
				for (std::list<CInterfaceGroup *>::const_reverse_iterator it = list.rbegin(); it != list.rend(); ++it)
					walk.walk(*it, 0, nodes);
			}
		}
	}
	CJsonValue r = scaleJson(scale);
	r.set("elements", nodes);
	r.set("truncated", walk.Truncated);
	if (walk.Truncated)
		r.set("note", "more elements than max: narrow with id, depth or contains");
	setReadiness(r, pending);
	call.reply(r);
}

void methodTree(CCtrlCall &call)
{
	if (!requireInterface(call))
		return;
	const CJsonValue &args = call.getArgs();
	sint64 depth = args.get("depth").getInt(args.get("contains").getString().empty() ? 4 : 64);
	sint64 max = args.get("max").getInt(400);
	if (depth < 0 || depth > 64)
	{
		call.fail("depth is 0 to 64");
		return;
	}
	if (max < 1 || max > 5000)
	{
		call.fail("max is 1 to 5000");
		return;
	}
	startRead(call, "id", answerTree);
}

void answerGet(CCtrlCall &call, const CPending &pending)
{
	const CInterfaceElement *root;
	if (!readRoot(call, "id", root))
		return;
	CInterfaceElement *e = const_cast<CInterfaceElement *>(root);
	CUiScale scale;
	CJsonValue r = elementJson(e, scale);
	const CJsonValue &names = call.getArgs().get("properties");
	if (names.size() > 0)
	{
		CJsonValue properties = CJsonValue::object();
		for (uint i = 0; i < names.size(); ++i)
			properties.set(names.at(i).getString(), e->getProperty(names.at(i).getString()));
		r.set("properties", properties);
	}
	if (e->getParent() != nullptr)
		r.set("parent", e->getParent()->getId());
	setReadiness(r, pending);
	call.reply(r);
}

void methodGet(CCtrlCall &call)
{
	if (!requireInterface(call))
		return;
	// an empty id would be every window for the read
	if (call.getArgs().get("id").getString().empty())
	{
		call.fail("no interface element ''");
		return;
	}
	startRead(call, "id", answerGet);
}

/// Whether one element is the other or inside it
bool within(const CInterfaceElement *e, const CInterfaceElement *ancestor)
{
	for (; e != nullptr; e = e->getParent())
		if (e == ancestor)
			return true;
	return false;
}

/// What a press of the mouse at an interface point goes to, by the rule of CWidgetManager::handleMouseEvent: in the
/// window under the point, the deepest control that takes captures, the last drawn on a tie
struct CHit
{
	CInterfaceGroup *Window;
	CCtrlBase *Control;
	/// A modal window that keeps the press, or one the press closes first (exit_click_out)
	CInterfaceGroup *Modal;
	bool ClosesModal;

	CHit()
	    : Window(nullptr)
	    , Control(nullptr)
	    , Modal(nullptr)
	    , ClosesModal(false)
	{
	}
};

CHit hitAt(sint32 ux, sint32 uy)
{
	CWidgetManager *wm = CWidgetManager::getInstance();
	CHit hit;
	hit.Window = wm->getWindowUnder(ux, uy);
	if (wm->hasModal())
	{
		CWidgetManager::SModalWndInfo &modal = wm->getModal();
		CInterfaceGroup *modalWindow = modal.ModalWindow;
		if (modalWindow != nullptr && hit.Window != modalWindow)
		{
			hit.Modal = modalWindow;
			if (!modal.ModalExitClickOut)
			{
				hit.Window = nullptr;
				return hit;
			}
			// the press closes the modal window, then goes on to what is under the point
			hit.ClosesModal = true;
		}
	}
	// no control takes a press while a sheet is dragged
	if (hit.Window == nullptr || CCtrlDraggable::getDraggedSheet() != nullptr)
		return hit;
	std::vector<CCtrlBase *> ctrls;
	wm->getCtrlsUnder(ux, uy, ctrls);
	uint32 deepest = 0;
	for (sint i = (sint)ctrls.size() - 1; i >= 0; --i)
	{
		CCtrlBase *ctrl = ctrls[i];
		if (ctrl == nullptr || !ctrl->isCapturable() || !ctrl->isInGroup(hit.Window))
			continue;
		uint32 depth = ctrl->getDepth(hit.Window);
		if (depth > deepest)
		{
			deepest = depth;
			hit.Control = ctrl;
		}
	}
	return hit;
}

/// Whether a press goes to an element: to it or to a control inside it; for a view, also to the control that holds it
/// (the text of a button); for a group or a view under the point, also to its window when no control takes the press
bool reaches(const CHit &hit, CInterfaceElement *e, sint32 ux, sint32 uy)
{
	if (hit.Window == nullptr)
		return false;
	bool isControl = dynamic_cast<CCtrlBase *>(e) != nullptr;
	bool isGroup = dynamic_cast<CInterfaceGroup *>(e) != nullptr;
	if (hit.Control != nullptr)
		return within(hit.Control, e) || (!isControl && within(e, hit.Control));
	return (isGroup || !isControl) && within(e, hit.Window) && e->isIn(ux, uy);
}

/// Where the mouse acts on an element
struct CReach
{
	double X, Y;
	/// What takes the press there: a control, the line of a menu, or the window
	std::string Target;
	/// The modal window the press closes first, exit_click_out
	std::string ClosesModal;
	/// The element, and the control that takes the press (null when the window takes it)
	CInterfaceElement *Element;
	CCtrlBase *Control;
	/// The control is not the element nor in it: it is drawn over the element to take its clicks (drawnFor)
	bool Through;
	/// The lists scrolled to bring the element into view first (scrollIntoView), an array; null when none moved
	CJsonValue Scrolled;

	CReach()
	    : X(0)
	    , Y(0)
	    , Element(nullptr)
	    , Control(nullptr)
	    , Through(false)
	{
	}
};

/// The scroll bar whose target a group is, among the controls of the groups around it (a container's, a list's
/// scroll_row), null when none scrolls it
CCtrlScroll *scrollBarOf(CInterfaceGroup *target)
{
	for (CInterfaceGroup *g = target->getParent(); g != nullptr; g = g->getParent())
	{
		const std::vector<CCtrlBase *> &ctrls = g->getControls();
		for (uint i = 0; i < ctrls.size(); ++i)
		{
			CCtrlScroll *bar = dynamic_cast<CCtrlScroll *>(ctrls[i]);
			if (bar != nullptr && bar->getTarget() == target)
				return bar;
		}
	}
	return nullptr;
}

/// The group a scroll bar scrolls, as the caller knows it: the sheet list for the group it scrolls in place of its rows
CInterfaceGroup *scrolledGroup(CCtrlScroll *bar)
{
	CDBGroupListSheet *list = dynamic_cast<CDBGroupListSheet *>(bar->getParent());
	if (list != nullptr && list->getScrollBar() == bar)
		return list;
	return bar->getTarget();
}

/// Why an element that is not shown is not: its window closed, a group around it hidden, or itself not active (a row
/// of a list that is empty or filtered out)
std::string notShown(const CInterfaceElement *e)
{
	const CInterfaceElement *hidden = e;
	while (hidden != nullptr && hidden->getActive())
		hidden = hidden->getParent();
	const std::string &id = e->getId();
	if (hidden == nullptr)
		return toString("'%s' is not shown", id.c_str());
	if (hidden == e)
		return toString("'%s' is not shown: it is not active itself (a row of a list that is empty or filtered out, or a part its window hides now); no scroll brings it into view",
		    id.c_str());
	if (hidden == const_cast<CInterfaceElement *>(e)->getRootWindow())
		return toString("'%s' is not shown: its window %s is closed", id.c_str(), hidden->getId().c_str());
	return toString("'%s' is not shown: the group %s around it is not active (a tab or a part of its window hidden now)", id.c_str(), hidden->getId().c_str());
}

/// Where the rows of the group a scroll bar moves are: at the top (the first rows shown), at the bottom (the last
/// ones), or between, by the alignment CCtrlScroll::setTarget gives the group
const char *scrollEnd(const CInterfaceGroup *target)
{
	const sint32 range = target->getHReal() - target->getMaxHReal();
	if (range <= 0)
		return "all_shown";
	const sint32 ofs = target->getOfsY();
	const bool topAligned = (target->getPosRef() & Hotspot_Tx) != 0;
	const sint32 first = topAligned ? 0 : -range, last = topAligned ? range : 0;
	if (ofs <= first)
		return "top";
	if (ofs >= last)
		return "bottom";
	return "between";
}

/// Scrolls an element into view as a player does with the scroll bar or the wheel of the lists and windows around it:
/// a row that a sheet list keeps hidden while scrolled away (CDBGroupListSheet) is brought in by its list a row at a
/// time, as its wheel moves it; then each group around the element whose scroll bar can show more of it, innermost
/// first, is scrolled by that scroll bar (CCtrlScroll::moveTargetY, what the wheel does) until all of the element is in
/// its view, or its top for one taller than the view. The interface then lays out its coordinates again, as the next
/// frame does, so that what is read afterwards is what is drawn next. scrolled gets an array with one entry per list
/// moved, null when none moved. False with the reason when the element is not shown for another reason (a window
/// closed, a row empty or filtered out); an element left cut off by a group without a scroll bar is the caller's to
/// find (CUiScale::centreUi).
bool scrollIntoView(CInterfaceElement *e, CJsonValue &scrolled, std::string &error)
{
	scrolled = CJsonValue();
	CJsonValue moves = CJsonValue::array();
	const CUiScale scale;
	if (!isShown(e))
	{
		CDBCtrlSheet *sheet = dynamic_cast<CDBCtrlSheet *>(e);
		CDBGroupListSheet *list = sheet != nullptr ? dynamic_cast<CDBGroupListSheet *>(sheet->getParent()) : nullptr;
		sint rows = 0;
		if (list != nullptr && isShown(list) && list->scrollToSheet(sheet, rows))
		{
			CJsonValue move = CJsonValue::object();
			move.set("list", list->getId());
			move.set("scroll_bar", list->getScrollBar()->getId());
			move.set("rows", (sint32)rows);
			moves.push(move);
			CWidgetManager::getInstance()->checkCoords();
		}
		if (!isShown(e))
		{
			error = notShown(e);
			if (moves.size() > 0)
				scrolled = moves;
			return false;
		}
	}
	sint32 x0 = e->getXReal(), y0 = e->getYReal();
	sint32 x1 = x0 + e->getWReal(), y1 = y0 + e->getHReal();
	bool laidOut = false;
	for (CInterfaceGroup *g = e->getParent(); g != nullptr && x0 < x1 && y0 < y1; g = g->getParent())
	{
		sint32 cx0, cy0, cx1, cy1;
		CUiScale::groupClip(g, cx0, cy0, cx1, cy1);
		CCtrlScroll *bar = (y0 < cy0 || y1 > cy1) && g->getHReal() > g->getMaxHReal() ? scrollBarOf(g) : nullptr;
		if (bar != nullptr)
		{
			// the rows move up by what the scroll bar gives (OfsY), what is in them with them; a step of the scroll bar
			// (target_stepy) may move further than asked, so it goes no further once it turned back
			sint32 total = 0, lastWant = 0;
			for (uint step = 0; step < 200; ++step)
			{
				const sint32 want = (y1 > cy1 || y1 - y0 >= cy1 - cy0) ? cy1 - y1 : (y0 < cy0 ? cy0 - y0 : 0);
				if (want == 0 || (lastWant != 0 && (want > 0) != (lastWant > 0)))
					break;
				lastWant = want;
				const sint32 before = g->getOfsY();
				bar->moveTargetY(want);
				const sint32 shift = g->getOfsY() - before;
				if (shift == 0)
					break;
				y0 += shift;
				y1 += shift;
				total += shift;
			}
			if (total != 0)
			{
				CJsonValue move = CJsonValue::object();
				move.set("list", scrolledGroup(bar)->getId());
				move.set("scroll_bar", bar->getId());
				// window pixels the rows moved, up when positive (the rows after came into view)
				move.set("moved", std::floor(total * scale.Scale + 0.5));
				move.set("at", scrollEnd(g));
				moves.push(move);
				laidOut = true;
			}
		}
		x0 = std::max(x0, cx0);
		y0 = std::max(y0, cy0);
		x1 = std::min(x1, cx1);
		y1 = std::min(y1, cy1);
	}
	if (laidOut)
		CWidgetManager::getInstance()->checkCoords();
	if (moves.size() > 0)
		scrolled = moves;
	return true;
}

/// The menu that holds a line of a menu (a CViewTextMenu in the list of a CGroupSubMenu) and the index of the line
/// there, -1 when it is not found; null for another element
CGroupSubMenu *subMenuOfLine(CInterfaceElement *e, sint &index)
{
	index = -1;
	CViewTextMenu *view = dynamic_cast<CViewTextMenu *>(e);
	CGroupList *list = view != nullptr ? dynamic_cast<CGroupList *>(view->getParent()) : nullptr;
	CGroupSubMenu *sub = list != nullptr ? dynamic_cast<CGroupSubMenu *>(list->getParent()) : nullptr;
	if (sub == nullptr)
		return nullptr;
	// the list of a menu holds one child per line, separators included, in the order of the lines; the ids of the lines
	// need not be unique
	sint32 child = list->getElementIndex(view);
	if (child >= 0 && (uint)child < sub->getNumLines())
		index = (sint)child;
	return sub;
}

/// Whether a control covers all of an element, as the select button of a combo box covers its group
bool covers(const CCtrlBase *ctrl, const CInterfaceElement *e)
{
	return ctrl->getXReal() <= e->getXReal() && ctrl->getYReal() <= e->getYReal() && ctrl->getXReal() + ctrl->getWReal() >= e->getXReal() + e->getWReal()
	    && ctrl->getYReal() + ctrl->getHReal() >= e->getYReal() + e->getHReal();
}

/// Whether the control that takes a press is drawn over an element to take its clicks: a control of the same group
/// that covers all of it and acts on the button (left, right, or empty for either: a hover, a wheel), a slot or a
/// button with a handler for that button, as the button over a row of a sheet list, the button over an option of an
/// NPC's bubble, or the :over button of the window pad over its text button
bool drawnFor(const CCtrlBase *ctrl, const CInterfaceElement *e, const std::string &button)
{
	if (ctrl == nullptr || ctrl->getParent() == nullptr || ctrl->getParent() != e->getParent() || !covers(ctrl, e))
		return false;
	if (dynamic_cast<const CDBCtrlSheet *>(ctrl) != nullptr)
		return true;
	const CCtrlBaseButton *buttonCtrl = dynamic_cast<const CCtrlBaseButton *>(ctrl);
	if (buttonCtrl == nullptr)
		return false;
	const bool left = buttonCtrl->getActionOnLeftClick() != nullptr, right = buttonCtrl->getActionOnRightClick() != nullptr;
	if (button == "left")
		return left;
	if (button == "right")
		return right;
	return left || right;
}

/// The menu an element is in, or the element itself when it is one; null out of a menu
CGroupMenu *menuOf(CInterfaceElement *e)
{
	for (; e != nullptr; e = e->getParent())
		if (CGroupMenu *menu = dynamic_cast<CGroupMenu *>(e))
			return menu;
	return nullptr;
}

/// The line of a menu that a press at an interface point runs, null when there is none: in the front-most submenu
/// under the point, the line whose row holds it, as CGroupSubMenu::handleEvent finds it (a row is as wide as its
/// submenu, its text may be shorter)
CViewTextMenu *menuLineAt(CGroupMenu *menu, sint32 ux, sint32 uy)
{
	std::vector<CInterfaceGroup *> groups;
	CWidgetManager::getInstance()->getGroupsUnder(ux, uy, groups);
	// outermost first: the submenu nearest the end is the one in front
	for (sint i = (sint)groups.size() - 1; i >= 0; --i)
	{
		CGroupSubMenu *sub = dynamic_cast<CGroupSubMenu *>(groups[i]);
		if (sub == nullptr || menuOf(sub) != menu)
			continue;
		const std::vector<CInterfaceGroup *> &children = sub->getGroups();
		for (uint c = 0; c < children.size(); ++c)
		{
			CGroupList *list = dynamic_cast<CGroupList *>(children[c]);
			if (list == nullptr)
				continue;
			const std::vector<CViewBase *> &views = list->getViews();
			for (uint v = 0; v < views.size(); ++v)
			{
				CViewTextMenu *line = dynamic_cast<CViewTextMenu *>(views[v]);
				if (line != nullptr && line->getActive() && uy > line->getYReal() && uy <= line->getYReal() + line->getHReal())
					return line;
			}
		}
		return nullptr;
	}
	return nullptr;
}

/// The point of an element where the mouse acts on it, for a press of the button (left, right, or empty for a hover or
/// a wheel); false with the call failed when the press would not go to it. With scrollIn, the lists around it are first
/// scrolled to bring it into view (scrollIntoView), and reach.Scrolled says which.
bool reachElement(CCtrlCall &call, const std::string &idArg, const std::string &button, CReach &reach, bool scrollIn = false)
{
	const std::string &id = call.getArgs().get(idArg).getString();
	CInterfaceElement *e = findElement(id);
	if (e == nullptr)
	{
		call.fail(toString("no interface element '%s'", id.c_str()));
		return false;
	}
	if (scrollIn)
	{
		std::string error;
		if (!scrollIntoView(e, reach.Scrolled, error))
		{
			call.fail(error, CJsonValue::object().set("scrolled_into_view", reach.Scrolled));
			return false;
		}
	}
	if (!isShown(e))
	{
		call.fail(notShown(e));
		return false;
	}
	if (!CWidgetManager::getInstance()->isMouseHandlingEnabled())
	{
		call.fail("the interface does not handle the mouse now");
		return false;
	}
	CUiScale scale;
	if (!scale.hasArea())
	{
		call.fail("the window has no area (minimized?)");
		return false;
	}
	double px, py;
	const CInterfaceGroup *clippedBy = nullptr;
	if (!scale.centre(e, px, py, &clippedBy))
	{
		call.fail(clippedAway(id, clippedBy));
		return false;
	}
	// an offset from the centre, in pixels, for an element whose centre is not where it takes clicks
	px += call.getArgs().get("dx").getNumber(0);
	py += call.getArgs().get("dy").getNumber(0);
	if (px < 0 || py < 0 || px >= scale.WindowWidth || py >= scale.WindowHeight)
	{
		call.fail(toString("the point of '%s' is outside the window", id.c_str()));
		return false;
	}
	sint32 ux, uy;
	scale.toUi(px, py, ux, uy);
	CHit hit = hitAt(ux, uy);
	// a control drawn over the element to take its clicks takes the press for it, and target names it
	const bool through = !reaches(hit, e, ux, uy) && drawnFor(hit.Control, e, button);
	if (!reaches(hit, e, ux, uy) && !through)
	{
		CJsonValue details = CJsonValue::object();
		details.set("x", px);
		details.set("y", py);
		if (hit.Window == nullptr && hit.Modal != nullptr)
		{
			details.set("modal", hit.Modal->getId());
			call.fail("a modal window takes the input: " + hit.Modal->getId() + "; close it first (ui.tree shows its buttons, ui.click presses one)", details);
			return false;
		}
		if (hit.Control != nullptr)
			details.set("takes_the_press", hit.Control->getId());
		else if (hit.Window != nullptr)
			details.set("takes_the_press", hit.Window->getId());
		call.fail(toString("the mouse would not reach '%s' at that point: %s takes the press there", id.c_str(),
		              hit.Control != nullptr ? "another control" : (hit.Window != nullptr ? "a window without a control there" : "nothing of the interface")),
		    details);
		return false;
	}
	if (const CCtrlBaseButton *button = dynamic_cast<const CCtrlBaseButton *>(hit.Control))
	{
		if (button->getFrozen())
		{
			call.fail(toString("'%s' is frozen: the button takes no click now", button->getId().c_str()), CJsonValue::object().set("frozen", true));
			return false;
		}
	}
	// a line of a menu takes the press through its menu (CGroupSubMenu::handleEvent), not through a control
	sint line;
	const bool menuLine = hit.Control == nullptr && subMenuOfLine(e, line) != nullptr;
	reach.X = px;
	reach.Y = py;
	reach.Target = hit.Control != nullptr ? hit.Control->getId() : (menuLine ? e->getId() : hit.Window->getId());
	reach.ClosesModal = hit.ClosesModal ? hit.Modal->getId() : std::string();
	reach.Element = e;
	reach.Control = hit.Control;
	reach.Through = through;
	return true;
}

void setReach(CJsonValue &r, const CReach &reach)
{
	r.set("x", reach.X);
	r.set("y", reach.Y);
	r.set("target", reach.Target);
	// the press goes to another control than the one asked for, drawn over it
	if (reach.Through)
		r.set("pressed", reach.Control->getId());
	if (!reach.ClosesModal.empty())
		r.set("closes_modal", reach.ClosesModal);
	if (!reach.Scrolled.isNull())
		r.set("scrolled_into_view", reach.Scrolled);
}

void methodAt(CCtrlCall &call)
{
	if (!requireInterface(call))
		return;
	double px = call.getArgs().get("x").getNumber(), py = call.getArgs().get("y").getNumber();
	CUiScale scale;
	if (!scale.hasArea())
	{
		call.fail("the window has no area (minimized?)");
		return;
	}
	if (px < 0 || py < 0 || px >= scale.WindowWidth || py >= scale.WindowHeight)
	{
		call.fail(toString("%.0f, %.0f is outside the client area, which is %ux%u", px, py, scale.WindowWidth, scale.WindowHeight));
		return;
	}
	sint32 ux, uy;
	scale.toUi(px, py, ux, uy);
	std::vector<CCtrlBase *> ctrls;
	std::vector<CInterfaceGroup *> groups;
	CWidgetManager::getInstance()->getCtrlsUnder(ux, uy, ctrls);
	CWidgetManager::getInstance()->getGroupsUnder(ux, uy, groups);
	// the controls come in the order they are drawn: the front-most is the last
	CJsonValue c = CJsonValue::array();
	for (uint i = (uint)ctrls.size(); i > 0; --i)
		c.push(elementJson(ctrls[i - 1], scale));
	CJsonValue g = CJsonValue::array();
	for (uint i = 0; i < groups.size(); ++i)
		g.push(CJsonValue(groups[i]->getId()));
	CJsonValue r = CJsonValue::object();
	r.set("controls", c);
	r.set("groups", g);
	CHit hit = hitAt(ux, uy);
	if (hit.Control != nullptr)
		r.set("press_goes_to", hit.Control->getId());
	else if (hit.Window != nullptr)
		r.set("press_goes_to", hit.Window->getId());
	else
		r.set("press_goes_to", CJsonValue());
	if (hit.Modal != nullptr)
		r.set(hit.ClosesModal ? "closes_modal" : "modal", hit.Modal->getId());
	call.reply(r);
}

/// After a left click on a line of the menu that is the modal window: the menu ran the line when it closed after it or
/// when another modal window took its place, or opened the submenu of the line; otherwise it is still open and takes
/// all input. A menu that closed before the click was posted ran nothing: the press went to what was under it.
class CMenuLineCheck : public IInputCheck
{
public:
	CMenuLineCheck(const std::string &line, CGroupMenu *menu, CInterfaceGroup *subMenu)
	    : m_Line(line)
	    , m_MenuId(menu->getId())
	    , m_Menu(menu)
	    , m_SubMenu(subMenu)
	{
	}

	virtual bool check(const CShownWindows *before, CJsonValue &result, std::string &error) NL_OVERRIDE
	{
		if (before != nullptr && before->Modal != m_MenuId)
		{
			error = toString("the menu %s had closed before the click reached it: '%s' did not run, and the press went to what was under the point instead",
			    m_MenuId.c_str(), m_Line.c_str());
			return false;
		}
		CInterfaceGroup *menu = m_Menu;
		const bool shown = menu != nullptr && isShown(menu);
		if (!shown || CWidgetManager::getInstance()->getModalWindow() != menu)
		{
			// a handler that opens a modal window of its own may leave the menu below it
			result.set("menu_closed", !shown);
			return true;
		}
		if (m_SubMenu != nullptr && isShown(m_SubMenu))
		{
			result.set("submenu_opened", true);
			return true;
		}
		error = toString("the menu %s is still open after the click: it did not run '%s', and it takes all input until it closes (input.key KeyESCAPE closes it)",
		    menu->getId().c_str(), m_Line.c_str());
		return false;
	}

private:
	std::string m_Line;
	std::string m_MenuId;
	NLMISC::CRefPtr<CInterfaceGroup> m_Menu;
	NLMISC::CRefPtr<CInterfaceGroup> m_SubMenu;
};

/// The execute messages the client sent so far (PHRASE:EXECUTE, PHRASE:EXECUTE_CYCLIC): what tells that an action went
uint32 executesSent()
{
	return sentImpulses("PHRASE:EXECUTE") + sentImpulses("PHRASE:EXECUTE_CYCLIC");
}

/// After a left click on a slot of the action bar that holds an action, or the key of the slot: the action and the bar
/// page, and what came of it: that it went to the server (whose answer comes later), that the character first walks to
/// where the action goes out, or why the game sent nothing (it returns without a word from a grayed slot, an action
/// whose bricks the phrase book lacks, a combat action without a target)
class CBarSlotCheck : public IInputCheck
{
public:
	CBarSlotCheck(const CDBCtrlSheet *slot)
	    : m_Grayed(slot->getGrayed())
	    , m_Phrase(slot->getSPhraseId())
	    , m_Page(CSPhraseManager::getInstance()->getSelectedMemoryLineDB() + 1)
	    , m_Sent(executesSent())
	{
	}

	virtual bool check(const CShownWindows * /* before */, CJsonValue &result, std::string & /* error */) NL_OVERRIDE
	{
		CSPhraseManager *pm = CSPhraseManager::getInstance();
		const CSPhraseCom &phrase = pm->getPhrase((uint32)m_Phrase);
		CJsonValue action = CJsonValue::object();
		action.set("name", phrase.Name.toUtf8());
		action.set("phrase_id", m_Phrase);
		action.set("bar_page", m_Page);
		if (!phrase.empty())
			action.set("first_brick", phrase.Bricks[0].toString());
		result.set("action", action);
		const CSBrickSheet *root = phrase.empty() ? nullptr : CSBrickManager::getInstance()->getBrick(phrase.Bricks[0]);
		// the action window that opens with it says nothing of whether it went: the execute message does
		std::string cast;
		if (executesSent() != m_Sent)
		{
			// the server refuses an action whose power recovers, with a system message
			const NLMISC::TGameCycle total = phrase.empty() ? 0 : pm->getTotalRegenTime(phrase), elapsed = phrase.empty() ? 0 : pm->getRegenTime(phrase);
			if (total > elapsed)
				cast = toString("sent to the server, while its power recovers for %u s more (the actions of one power share it): the server refuses it",
				    (uint)((total - elapsed + 9) / 10));
			else
				cast = "sent to the server: the action window or a system message (get_events) says what it did";
		}
		else if (m_Grayed)
			cast = "not cast: the slot is grayed (the hands or the moment do not allow the action), and the game casts nothing from it";
		else if (phrase.empty())
			cast = toString("not cast: the phrase book has no bricks for its phrase %d, and the game casts nothing", m_Phrase);
		else if (root == nullptr)
			cast = toString("not cast: the client does not know its first brick %s", phrase.Bricks[0].toString().c_str());
		else if (root->isFaber())
			cast = "not sent: a craft action opens the crafting window, and the craft goes to the server from there";
		else if (root->isCombat() && (UserEntity == nullptr || EntitiesMngr.entity(UserEntity->targetSlot()) == nullptr))
			cast = "not cast: a combat action needs a target";
		else if (UserEntity != nullptr && UserEntity->moveTo() && (pm->getNextExecutePhraseId() == (uint32)m_Phrase || pm->getCycleExecutePhraseId() == (uint32)m_Phrase))
		{
			// the action window shows the action while the character still walks: nothing went to the server yet, and a
			// walk held by what is in the way never sends it
			if (root->isCombat())
				cast = "not sent yet: with a melee weapon the character first walks to its place to fight the target (always for the first action on a target, "
				       "and when it does not face the target from within reach), and the action goes to the server once it is there; a walk held by what is in "
				       "the way never sends it (world.self shows walking_to and the character not moving): a movement key, world.go_to, world.face or world.stop "
				       "ends the walk and the action with it, so walk in with world.go_to to the target (it goes around what is in the way) and press the key "
				       "again, or with the target within reach, world.face toward it and the key again send it at once";
			else
				cast = "not sent yet: the character first walks to the targeted source, and the extraction goes to the server once it is there";
		}
		else
			cast = "not sent: the game sent nothing for it; a system message (get_events) says why when the game gives one (no spell while moving; no "
			       "fight while sitting, swimming or riding)";
		result.set("cast", cast);
		return true;
	}

private:
	bool m_Grayed;
	sint32 m_Phrase;
	sint32 m_Page;
	uint32 m_Sent;
};

void methodClick(CCtrlCall &call)
{
	if (!requireInterface(call))
		return;
	const std::string button = call.getArgs().get("button").getString("left");
	CReach reach;
	if (!reachElement(call, "id", button, reach, true))
		return;
	const std::string &id = call.getArgs().get("id").getString();
	// a group is not what takes a click: at that point a control inside it does, or in a menu the line under the press.
	// A control that covers all of the group, as the select button of a combo box does, is the group's own: target
	// names it.
	if (CInterfaceGroup *group = dynamic_cast<CInterfaceGroup *>(reach.Element))
	{
		if (reach.Control != nullptr && !covers(reach.Control, group))
		{
			call.fail(toString("'%s' is a group, not a control: at that point the press goes to the control '%s' inside it; ui.click that control by its id", id.c_str(),
			              reach.Control->getId().c_str()),
			    CJsonValue::object().set("takes_the_press", reach.Control->getId()));
			return;
		}
	}
	// in a menu the press runs the line under it, whatever element was named: only a line is clicked by its id (a
	// control in the user group of a line takes the press itself)
	CGroupMenu *pressMenu = reach.Control == nullptr ? menuOf(reach.Element) : nullptr;
	if (pressMenu != nullptr && dynamic_cast<CViewTextMenu *>(reach.Element) == nullptr)
	{
		CJsonValue details = CJsonValue::object();
		sint32 ux, uy;
		CUiScale().toUi(reach.X, reach.Y, ux, uy);
		const CViewTextMenu *under = menuLineAt(pressMenu, ux, uy);
		if (under != nullptr)
			details.set("line_there", under->getId());
		call.fail(toString("'%s' is in the menu '%s' but is not a line of it: the press would run %s; ui.click a line by its id (type CViewTextMenu in ui.tree)",
		              id.c_str(), pressMenu->getId().c_str(), under != nullptr ? ("the line under it, " + under->getId()).c_str() : "whatever line is under it"),
		    details);
		return;
	}
	std::string action = call.getArgs().get("double").getBool(false) ? "double_click" : "click";
	// a line of a menu is run by its menu, which runs no line that is grayed or that cannot be selected
	sint line = -1;
	CGroupSubMenu *sub = reach.Control == nullptr ? subMenuOfLine(reach.Element, line) : nullptr;
	if (sub != nullptr)
	{
		if (static_cast<const CViewTextMenu *>(reach.Element)->getGrayed())
		{
			call.fail(toString("'%s' is grayed: the menu does not run it now", id.c_str()), CJsonValue::object().set("grayed", true));
			return;
		}
		if (line >= 0 && !sub->getSelectable((uint)line))
		{
			call.fail(toString("'%s' is a line of the menu that cannot be selected: the menu takes no click on it", id.c_str()));
			return;
		}
	}
	// a line of the menu that takes all input must close it or open its submenu: a menu left open keeps the input
	IInputCheck *check = nullptr;
	CGroupMenu *menu = sub != nullptr ? menuOf(sub) : nullptr;
	if (menu != nullptr && button == "left" && CWidgetManager::getInstance()->getModalWindow() == menu)
		check = new CMenuLineCheck(id, menu, line >= 0 ? sub->getSubMenu((uint)line) : nullptr);
	// a slot of the action bar casts its action, or says nothing when the game casts nothing
	CDBCtrlSheet *barSlot = dynamic_cast<CDBCtrlSheet *>(reach.Control != nullptr ? reach.Control : reach.Element);
	if (check == nullptr && button == "left" && barSlot != nullptr && barSlot->isShortCut() && barSlot->isSPhraseIdMemory() && barSlot->getSPhraseId() != 0)
		check = new CBarSlotCheck(barSlot);
	std::string error;
	if (!postMouse(action, reach.X, reach.Y, button, call.getArgs(), 0, error))
	{
		delete check;
		discardInput();
		call.fail(error);
		return;
	}
	CJsonValue r = CJsonValue::object();
	r.set("id", call.getArgs().get("id"));
	setReach(r, reach);
	r.set("action", action);
	finishAfterPumpOnElement(call, r, check);
}

void methodHover(CCtrlCall &call)
{
	if (!requireInterface(call))
		return;
	CReach reach;
	if (!reachElement(call, "id", std::string(), reach))
		return;
	std::string error;
	if (!postMouse("move", reach.X, reach.Y, "left", call.getArgs(), 0, error))
	{
		discardInput();
		call.fail(error);
		return;
	}
	CJsonValue r = CJsonValue::object();
	r.set("id", call.getArgs().get("id"));
	setReach(r, reach);
	finishAfterPump(call, r);
}

/// After the wheel over an element: what takes a press at the point once the lists moved and the interface laid them out
/// again (the coordinates of the next frame), and how far each scroll bar of the element and of the groups around it
/// moved its rows
class CWheelCheck : public IInputCheck
{
public:
	CWheelCheck(CInterfaceElement *e, sint32 ux, sint32 uy)
	    : m_UX(ux)
	    , m_UY(uy)
	{
		CInterfaceGroup *g = dynamic_cast<CInterfaceGroup *>(e);
		for (g = g != nullptr ? g : e->getParent(); g != nullptr; g = g->getParent())
		{
			const std::vector<CCtrlBase *> &ctrls = g->getControls();
			for (uint i = 0; i < ctrls.size(); ++i)
			{
				CCtrlScroll *bar = dynamic_cast<CCtrlScroll *>(ctrls[i]);
				if (bar == nullptr || bar->getTarget() == nullptr)
					continue;
				CBar b;
				b.Bar = bar;
				b.Target = bar->getTarget();
				b.OfsY = bar->getTarget()->getOfsY();
				m_Bars.push_back(b);
			}
		}
	}

	virtual bool check(const CShownWindows * /* before */, CJsonValue &result, std::string & /* error */) NL_OVERRIDE
	{
		CWidgetManager::getInstance()->checkCoords();
		const CHit hit = hitAt(m_UX, m_UY);
		if (hit.Control != nullptr)
			result.set("target", hit.Control->getId());
		else if (hit.Window != nullptr)
			result.set("target", hit.Window->getId());
		else
			result.set("target", CJsonValue());
		const CUiScale scale;
		CJsonValue scrolled = CJsonValue::array();
		for (uint i = 0; i < m_Bars.size(); ++i)
		{
			CCtrlScroll *bar = static_cast<CCtrlScroll *>((CCtrlBase *)m_Bars[i].Bar);
			CInterfaceGroup *target = m_Bars[i].Target;
			if (bar == nullptr || target == nullptr || target->getOfsY() == m_Bars[i].OfsY)
				continue;
			CJsonValue move = CJsonValue::object();
			move.set("list", scrolledGroup(bar)->getId());
			move.set("scroll_bar", bar->getId());
			// window pixels the rows moved, up when positive (the rows after came into view)
			move.set("moved", std::floor((target->getOfsY() - m_Bars[i].OfsY) * scale.Scale + 0.5));
			move.set("at", scrollEnd(target));
			scrolled.push(move);
		}
		result.set("scrolled", scrolled);
		if (scrolled.size() == 0)
			result.set("scrolled_note", "nothing scrolled: the list under the point was at its end already, or nothing there scrolls with the wheel");
		return true;
	}

private:
	struct CBar
	{
		// a scroll bar is also a database observer, a second reference count: it is followed as a control
		NLMISC::CRefPtr<CCtrlBase> Bar;
		NLMISC::CRefPtr<CInterfaceGroup> Target;
		sint32 OfsY;
	};
	sint32 m_UX, m_UY;
	std::vector<CBar> m_Bars;
};

void methodWheel(CCtrlCall &call)
{
	if (!requireInterface(call))
		return;
	sint64 steps = call.getArgs().get("steps").getInt(-1);
	if (steps == 0 || steps > 100 || steps < -100)
	{
		call.fail("steps is 1 to 100 up, or -1 to -100 down");
		return;
	}
	CReach reach;
	if (!reachElement(call, "id", std::string(), reach))
		return;
	std::string error;
	if (!postMouse("wheel", reach.X, reach.Y, "left", CJsonValue::object(), (sint)steps, error))
	{
		discardInput();
		call.fail(error);
		return;
	}
	CJsonValue r = CJsonValue::object();
	r.set("id", call.getArgs().get("id"));
	r.set("x", reach.X);
	r.set("y", reach.Y);
	if (!reach.ClosesModal.empty())
		r.set("closes_modal", reach.ClosesModal);
	r.set("steps", (sint32)steps);
	sint32 ux, uy;
	CUiScale().toUi(reach.X, reach.Y, ux, uy);
	finishAfterPumpOnElement(call, r, new CWheelCheck(reach.Element, ux, uy));
}

void methodScrollTo(CCtrlCall &call)
{
	if (!requireInterface(call))
		return;
	const std::string &id = call.getArgs().get("id").getString();
	CInterfaceElement *e = findElement(id);
	if (e == nullptr)
	{
		call.fail(toString("no interface element '%s'", id.c_str()));
		return;
	}
	CJsonValue scrolled;
	std::string error;
	if (!scrollIntoView(e, scrolled, error))
	{
		call.fail(error, CJsonValue::object().set("scrolled", scrolled));
		return;
	}
	CUiScale scale;
	CJsonValue r = CJsonValue::object();
	r.set("id", id);
	r.set("rect", scale.rect(e));
	sint32 ux, uy;
	const CInterfaceGroup *clippedBy = nullptr;
	const bool visible = scale.hasArea() && scale.centreUi(e, ux, uy, &clippedBy);
	r.set("visible", visible);
	if (visible)
	{
		// where ui.click presses it
		double px, py;
		scale.toWindow(ux, uy, px, py);
		r.set("x", px);
		r.set("y", py);
	}
	else if (clippedBy != nullptr)
	{
		r.set("cut_off_by", clippedBy->getId());
		r.set("note", "a group that no scroll bar scrolls cuts it off: the window may be too small to show it (ui.drag the window's resizer), or it lies outside its window");
	}
	r.set("scrolled", scrolled.isNull() ? CJsonValue::array() : scrolled);
	if (scrolled.isNull() && visible)
		r.set("already_in_view", true);
	call.reply(r);
}

/// The drop handlers of a sheet list under the drop point, null for another group
const CCtrlSheetInfo *listDropInfo(CInterfaceGroup *group)
{
	if (CDBGroupListSheet *list = dynamic_cast<CDBGroupListSheet *>(group))
		return &list->getCtrlSheetInfo();
	if (CDBGroupListSheetText *list = dynamic_cast<CDBGroupListSheetText *>(group))
		return &list->getCtrlSheetInfo();
	return nullptr;
}

/// Where a dragged slot is let go at an interface point, by the rule of CDBCtrlSheet::handleEvent, into the result of
/// ui.drag: drop_on, the first slot under the point in the window in front there (not the dragged one), else a sheet
/// list under it that takes drops; drop_note when that slot takes no drops, or when nothing there takes one (the
/// dragged slot then does what it does when let go on nothing, which may be nothing)
void setDropTarget(CJsonValue &r, sint32 ux, sint32 uy, const CReach &from)
{
	const CDBCtrlSheet *dragged = dynamic_cast<const CDBCtrlSheet *>(from.Element);
	if (dragged == nullptr)
		dragged = dynamic_cast<const CDBCtrlSheet *>(from.Control);
	CWidgetManager *wm = CWidgetManager::getInstance();
	std::vector<CCtrlBase *> ctrls;
	wm->getCtrlsUnder(ux, uy, ctrls);
	for (uint i = 0; i < ctrls.size(); ++i)
	{
		const CDBCtrlSheet *sheet = dynamic_cast<const CDBCtrlSheet *>(ctrls[i]);
		if (sheet == nullptr || sheet == dragged)
			continue;
		r.set("drop_on", sheet->getId());
		if (sheet->getActionOnDrop().empty() || sheet->getActionOnCanDrop().empty())
			r.set("drop_note", "this slot takes no drops");
		return;
	}
	std::vector<CInterfaceGroup *> groups;
	wm->getGroupsUnder(ux, uy, groups);
	for (uint i = 0; i < groups.size(); ++i)
	{
		const CCtrlSheetInfo *info = listDropInfo(groups[i]);
		if (info != nullptr && info->_AHOnDrop != nullptr && info->_AHOnCanDrop != nullptr)
		{
			r.set("drop_on", groups[i]->getId());
			return;
		}
	}
	r.set("drop_on", CJsonValue());
	CInterfaceGroup *window = wm->getWindowUnder(ux, uy);
	r.set("drop_note", window != nullptr ? "no slot or list there takes a drop (the window there is " + window->getId() + ")" : std::string("the drop point is over the scene, not a window"));
}

/// The last release of a dragged slot, as CDBCtrlSheet reported it (sheetDropped), counted so that a drag call tells its own
struct CDropReport
{
	uint32 Count;
	std::string Source, On, CannotDrop;
	bool TakesDrops, Taken;

	CDropReport()
	    : Count(0)
	    , TakesDrops(false)
	    , Taken(false)
	{
	}
};
CDropReport s_LastDrop;

/// After the release of ui.drag: what the game did with the drop (drop), or that no drag started from the slot
class CDropCheck : public IInputCheck
{
public:
	CDropCheck(const std::string &from, const std::string &covered)
	    : m_From(from)
	    , m_Covered(covered)
	    , m_Count(s_LastDrop.Count)
	{
	}

	virtual bool check(const CShownWindows * /* before */, CJsonValue &result, std::string &error) NL_OVERRIDE
	{
		if (s_LastDrop.Count == m_Count)
		{
			error = toString("no drag started from '%s': the game drags no empty, grayed or worn slot, nor one its can-drag check refuses (a locked item), "
			                 "and the release did nothing",
			    m_From.c_str());
			return false;
		}
		std::string drop;
		if (s_LastDrop.On.empty())
			drop = "nothing there takes a drop";
		else if (!s_LastDrop.TakesDrops)
			drop = s_LastDrop.On + " takes no drops";
		else if (s_LastDrop.Taken)
			drop = "taken by " + s_LastDrop.On;
		else
			drop = "refused by " + s_LastDrop.On + " (its check does not take that from there)";
		// a give slot of an exchange let go where nothing takes it (the bag among them) gives its item back to the bag
		if (s_LastDrop.CannotDrop == "put_exchange_item_to_bag")
			drop = "the item goes back to the bag: " + drop + ", so the give slot's own handler put_exchange_item_to_bag took it out of the exchange";
		else if (!s_LastDrop.CannotDrop.empty())
			drop += "; then the dragged slot's own handler for a drop nothing took ran: " + s_LastDrop.CannotDrop;
		if (!m_Covered.empty())
			drop += "; " + m_Covered;
		result.set("drop", drop);
		return true;
	}

private:
	std::string m_From;
	/// What says that another window lay in front of the element dropped on, empty when none did
	std::string m_Covered;
	uint32 m_Count;
};

void methodDrag(CCtrlCall &call)
{
	if (!requireInterface(call))
		return;
	// both ends are scrolled into view, the drop first: scrolling from afterwards keeps it where the press starts
	CJsonValue toScrolled;
	if (call.getArgs().get("to").isString())
	{
		std::string error;
		CInterfaceElement *to = findElement(call.getArgs().get("to").getString());
		if (to != nullptr && !scrollIntoView(to, toScrolled, error))
		{
			call.fail(error, CJsonValue::object().set("to_scrolled_into_view", toScrolled));
			return;
		}
	}
	CReach from;
	if (!reachElement(call, "from", "left", from, true))
		return;
	double tx, ty;
	CUiScale scale;
	CInterfaceElement *toElement = nullptr;
	if (call.getArgs().get("to").isString())
	{
		if (!call.getArgs().get("x").isNull() || !call.getArgs().get("y").isNull())
		{
			call.fail("to (an element id) or x and y (window pixels): not both");
			return;
		}
		// the target only needs to be where the drop lands; what covers it is the drop's business
		const std::string &to = call.getArgs().get("to").getString();
		CInterfaceElement *e = findElement(to);
		if (e == nullptr)
		{
			call.fail(toString("no interface element '%s'", to.c_str()));
			return;
		}
		if (!isShown(e))
		{
			call.fail(notShown(e));
			return;
		}
		const CInterfaceGroup *clippedBy = nullptr;
		if (!scale.centre(e, tx, ty, &clippedBy))
		{
			call.fail(clippedAway(to, clippedBy));
			return;
		}
		toElement = e;
	}
	else if (call.getArgs().get("x").isNumber() && call.getArgs().get("y").isNumber())
	{
		tx = call.getArgs().get("x").getNumber();
		ty = call.getArgs().get("y").getNumber();
	}
	else
	{
		call.fail("to (an element id) or x and y (window pixels) are required");
		return;
	}
	// the drop must be in the window, or the button would stay held
	if (tx < 0 || ty < 0 || tx >= scale.WindowWidth || ty >= scale.WindowHeight)
	{
		call.fail(toString("the drop point %.0f, %.0f is outside the client area, which is %ux%u", tx, ty, scale.WindowWidth, scale.WindowHeight));
		return;
	}
	std::string error;
	// press, move in steps as a hand does (a drag starts after a few pixels), and release over the drop point in a
	// later frame: the game draws the dragged slot and finds the slots and lists that take it while it is held there.
	// The modifiers stay down through it.
	bool ok = postMouse("down", from.X, from.Y, "left", call.getArgs(), 0, error);
	// the first move stays over the element, as a hand's does: a row of a sheet list hands its press to its slot only
	// while the pointer is over the list, and the slot starts its drag after a few pixels
	const double length = sqrt((tx - from.X) * (tx - from.X) + (ty - from.Y) * (ty - from.Y));
	if (ok && length > 10.0)
		ok = postMouse("move_held", from.X + (tx - from.X) * 10.0 / length, from.Y + (ty - from.Y) * 10.0 / length, "left", call.getArgs(), 0, error);
	for (uint i = 1; i <= 8 && ok; ++i)
		ok = postMouse("move_held", from.X + (tx - from.X) * i / 8.0, from.Y + (ty - from.Y) * i / 8.0, "left", call.getArgs(), 0, error);
	if (ok)
	{
		splitInput();
		ok = postMouse("up", tx, ty, "left", call.getArgs(), 0, error);
	}
	if (!ok)
	{
		discardInput();
		call.fail(error);
		return;
	}
	CJsonValue r = CJsonValue::object();
	r.set("from", call.getArgs().get("from"));
	r.set("target", from.Target);
	if (from.Through)
		r.set("pressed", from.Control->getId());
	if (!from.ClosesModal.empty())
		r.set("closes_modal", from.ClosesModal);
	if (!from.Scrolled.isNull())
		r.set("scrolled_into_view", from.Scrolled);
	if (!toScrolled.isNull())
		r.set("to_scrolled_into_view", toScrolled);
	r.set("x", tx);
	r.set("y", ty);
	sint32 ux, uy;
	scale.toUi(tx, ty, ux, uy);
	setDropTarget(r, ux, uy, from);
	// the drop goes to the window in front at the drop point: when that is not the window of to, the drop never reaches to
	std::string covered;
	CInterfaceGroup *front = toElement != nullptr ? CWidgetManager::getInstance()->getWindowUnder(ux, uy) : nullptr;
	if (front != nullptr && !within(toElement, front))
	{
		CInterfaceGroup *window = toElement->getRootWindow();
		covered = toString("the window %s lies in front of %s at the drop point, so the drop lands on it, not on %s: move that window (ui.drag its title bar) or "
		                   "close it, and drag again",
		    front->getId().c_str(), window != nullptr ? window->getId().c_str() : "the window of to", toElement->getId().c_str());
		r.set("covered_by", front->getId());
		r.set("covered_note", covered);
	}
	// a slot dragged says what the game did with it at the release; another element (a window's title, a scroll bar) is
	// moved by the drag itself
	const bool slot = dynamic_cast<const CDBCtrlSheet *>(from.Element) != nullptr || dynamic_cast<const CDBCtrlSheet *>(from.Control) != nullptr;
	finishAfterPumpOnElement(call, r, slot ? new CDropCheck(call.getArgs().get("from").getString(), covered) : nullptr);
}

void methodSetText(CCtrlCall &call)
{
	if (!requireInterface(call))
		return;
	const std::string &id = call.getArgs().get("id").getString();
	CGroupEditBox *edit = dynamic_cast<CGroupEditBox *>(findElement(id));
	if (edit == nullptr)
	{
		call.fail(toString("'%s' is not an edit box (the id of a CGroupEditBox, often ending in :eb)", id.c_str()));
		return;
	}
	// the box as a player reaches it: shown, under the mouse, not behind a modal window
	CReach reach;
	if (!reachElement(call, "id", "left", reach))
		return;
	if (edit->getFrozen())
	{
		call.fail(toString("'%s' is frozen: it takes no text now", id.c_str()));
		return;
	}
	const std::string &text = call.getArgs().get("text").getString();
	const bool submit = call.getArgs().get("submit").getBool(false);
	// Enter goes to the box that has the keyboard focus, which a click on it gives. It is taken before the text is
	// written, as a player clicks before typing: a box may reset what it holds when it takes the focus (the main chat
	// does, the first time in game), and Enter would then send nothing.
	CWidgetManager *wm = CWidgetManager::getInstance();
	if (submit && wm->getCaptureKeyboard() != edit)
		wm->setCaptureKeyboard(edit);
	if (submit && wm->getCaptureKeyboard() != edit)
	{
		call.fail(toString("'%s' did not take the keyboard focus: nothing was written nor submitted", id.c_str()));
		return;
	}
	// as a paste: the box keeps what its entry type, max_num_chars and max_num_bytes let through, then its change
	// handler runs, as for a typed character
	if (CGroupEditBoxBase::getCurrSelection() == edit)
		CGroupEditBoxBase::disableSelection();
	edit->setInputString(std::string());
	edit->writeString(text, true, true);
	std::string onChange = edit->getProperty("onchange");
	if (!onChange.empty())
		CAHManager::getInstance()->runActionHandler(onChange, edit, edit->getProperty("onchange_params"));
	CJsonValue r = CJsonValue::object();
	r.set("id", id);
	setInput(r, edit);
	if (edit->getInputString() != text)
		r.set("filtered", "the box did not take all of the text: its entry type or its length limit left some out");
	if (!submit)
	{
		r.set("submitted", false);
		call.reply(r);
		return;
	}
	// the focus is still the box's, and the box still holds the text: its change handler may have done anything
	if (wm->getCaptureKeyboard() != edit)
	{
		call.fail(toString("'%s' lost the keyboard focus while its text was written: nothing was submitted", id.c_str()), r);
		return;
	}
	if (edit->getInputString().empty() && !text.empty())
	{
		call.fail(toString("'%s' holds no text once written: nothing was submitted", id.c_str()), r);
		return;
	}
	// a top window with an Enter handler of its own takes Enter, unless the box is in it (CWidgetManager::handleKeyboardEvent)
	CInterfaceGroup *top = wm->getTopWindow();
	if (top != nullptr && top->getActive() && !top->getAHOnEnter().empty() && edit->getRootWindow() != top)
	{
		call.fail(toString("Enter would go to the handler of the top window '%s', not to the box: nothing was submitted", top->getId().c_str()), r);
		return;
	}
	std::string error;
	if (!postKey("KeyRETURN", error))
	{
		discardInput();
		call.fail(error);
		return;
	}
	r.set("submitted", true);
	finishAfterPump(call, r);
}

} // anonymous namespace

namespace {

// the windows shown at the last look, by id, and the modal window then
std::map<std::string, bool> s_ShownWindows;
std::string s_ShownModal;
TTime s_LastWindowLook = 0;
// the next look is not to wait for its quarter of a second: calls are answered after it
bool s_LookNow = false;

// the item slots of a window whose contents the window events follow, at most: a bag has more, and inventory.list
// gives it
const uint s_MaxFollowedSlots = 16;

/// The item slots of a window with a title that the window events follow: their ids, found when the window is first
/// seen with its title, and what they held at the last look
struct CFollowedSlots
{
	/// None for a window without item slots, or with more than s_MaxFollowedSlots
	std::vector<std::string> Ids;
	/// For each filled slot shown, its place in Ids, sheet, quantity and quality
	std::vector<sint32> Signature;
};

// the windows with a title shown at the last look, by id. The slots go by their ids, looked up at each look: a page
// may build its slots anew.
std::map<std::string, CFollowedSlots> s_FollowedSlots;

// the windows that a window event said were not final (pending): an event with action contents says when they are
std::set<std::string> s_PendingReported;

/// The ids of the item slots in a group and below, into ids; false once there are more than s_MaxFollowedSlots
bool findItemSlots(CInterfaceGroup *group, std::vector<std::string> &ids)
{
	const std::vector<CCtrlBase *> &ctrls = group->getControls();
	for (uint i = 0; i < ctrls.size(); ++i)
	{
		const CDBCtrlSheet *sheet = dynamic_cast<const CDBCtrlSheet *>(ctrls[i]);
		if (sheet == nullptr || sheet->getType() != CCtrlSheetInfo::SheetType_Item)
			continue;
		ids.push_back(sheet->getId());
		if (ids.size() > s_MaxFollowedSlots)
			return false;
	}
	const std::vector<CInterfaceGroup *> &groups = group->getGroups();
	for (uint i = 0; i < groups.size(); ++i)
		if (groups[i] != nullptr && !findItemSlots(groups[i], ids))
			return false;
	return true;
}

/// The item slots of ids in a window, shown and holding an item, by their place in ids; false when one of them is no
/// longer there
bool shownItemSlots(CInterfaceGroup *window, const std::vector<std::string> &ids, std::vector<std::pair<uint, const CDBCtrlSheet *> > &filled, uint &shown)
{
	shown = 0;
	for (uint i = 0; i < ids.size(); ++i)
	{
		// the window's own lookup: the widget manager's logs every id it does not find
		const CDBCtrlSheet *sheet = dynamic_cast<const CDBCtrlSheet *>(window->getElement(ids[i]));
		if (sheet == nullptr)
			return false;
		// a slot of type auto that now holds a brick or a phrase is no item slot for as long
		if (!isShown(sheet) || sheet->getType() != CCtrlSheetInfo::SheetType_Item)
			continue;
		++shown;
		if (sheet->getSheetId() != 0)
			filled.push_back(std::make_pair(i, sheet));
	}
	return true;
}

/// What the item slots of a window hold, as a window event gives it: items, the filled ones shown with their id and
/// item, and item_slots, how many item slots are shown
void setItems(CJsonValue &e, const std::vector<std::string> &ids, const std::vector<std::pair<uint, const CDBCtrlSheet *> > &filled, uint shown)
{
	CJsonValue items = CJsonValue::array();
	for (uint i = 0; i < filled.size(); ++i)
	{
		CJsonValue item = CJsonValue::object();
		slotItemJson(filled[i].second, item);
		items.push(CJsonValue::object().set("id", ids[filled[i].first]).set("item", item));
	}
	e.set("items", items);
	e.set("item_slots", shown);
}

/// Follows the item slots of a shown window with a title into followed. When the window is new to the window events,
/// or when what its slots hold changed since the last look, what they hold goes into e (setItems) and the result is
/// true; a window that was shown before its title was, and whose slots hold nothing, gives nothing.
bool followSlots(CInterfaceGroup *window, std::map<std::string, CFollowedSlots> &followed, CJsonValue &e)
{
	const std::string &id = window->getId();
	CFollowedSlots &now = followed[id];
	std::map<std::string, CFollowedSlots>::iterator was = s_FollowedSlots.find(id);
	const bool known = was != s_FollowedSlots.end();
	if (known)
	{
		now.Ids.swap(was->second.Ids);
		now.Signature.swap(was->second.Signature);
	}
	std::vector<std::pair<uint, const CDBCtrlSheet *> > filled;
	uint shown = 0;
	if (!known || !shownItemSlots(window, now.Ids, filled, shown))
	{
		// found once, when the window is first seen with its title, and again when a slot is no longer there
		now.Ids.clear();
		filled.clear();
		if (!findItemSlots(window, now.Ids) || !shownItemSlots(window, now.Ids, filled, shown))
		{
			now.Ids.clear();
			filled.clear();
			shown = 0;
		}
	}
	if (now.Ids.empty())
		return false;
	std::vector<sint32> signature;
	signature.reserve(filled.size() * 4);
	for (uint i = 0; i < filled.size(); ++i)
	{
		signature.push_back((sint32)filled[i].first);
		signature.push_back(filled[i].second->getSheetId());
		signature.push_back(slotLeaf(filled[i].second, "QUANTITY"));
		signature.push_back(slotLeaf(filled[i].second, "QUALITY"));
	}
	if (known && signature == now.Signature)
		return false;
	const bool opened = s_ShownWindows.find(id) == s_ShownWindows.end();
	now.Signature.swap(signature);
	if (!known && !opened && filled.empty())
		return false;
	setItems(e, now.Ids, filled, shown);
	return true;
}

/// The buttons of a window whose ids end in one of the names (cancel, close, no, ok), shown and acting, the first of
/// each into found; budget bounds the walk
void findCloseButtons(CInterfaceGroup *group, CCtrlBase *found[4], uint &budget)
{
	static const char *s_Names[4] = { "cancel", "close", "no", "ok" };
	if (!group->getActive())
		return;
	const std::vector<CCtrlBase *> &ctrls = group->getControls();
	for (uint i = 0; i < ctrls.size(); ++i)
	{
		if (budget == 0)
			return;
		--budget;
		CCtrlBase *ctrl = ctrls[i];
		const CCtrlBaseButton *button = dynamic_cast<const CCtrlBaseButton *>(ctrl);
		if (button == nullptr || !ctrl->getActive() || button->getFrozen() || button->getActionOnLeftClick() == nullptr)
			continue;
		const std::string &id = ctrl->getId();
		const std::string::size_type colon = id.rfind(':');
		const std::string last = colon == std::string::npos ? id : id.substr(colon + 1);
		for (uint n = 0; n < 4; ++n)
			if (found[n] == nullptr && last == s_Names[n])
				found[n] = ctrl;
	}
	// what the walk of a child used up of the budget is gone for the next ones
	const std::vector<CInterfaceGroup *> &groups = group->getGroups();
	for (uint i = 0; i < groups.size(); ++i)
	{
		if (budget == 0)
			return;
		--budget;
		if (groups[i] != nullptr)
			findCloseButtons(groups[i], found, budget);
	}
}

/// What the attention says of the window of the items to take (crafted items, loot, quarterings, a forage's): it
/// stays open while it holds some, and its cancel button is Drop All, so it is said by the labels of its buttons, with
/// the bulk of what it holds and the bag's bulk as the bag shows it (Take All refuses what the bag has no room for)
std::string tempInventoryHint(CInterfaceGroup *window)
{
	CInventoryManager *inventory = CInventoryManager::getInstance();
	uint items = 0;
	double bulk = 0;
	for (uint i = 0; i < MAX_TEMPINV_ENTRIES; ++i)
	{
		CCDBNodeLeaf *sheet = NLGUI::CDBManager::getInstance()->getDbProp(toString(LOCAL_INVENTORY ":TEMP:%u:SHEET", i), false);
		CCDBNodeLeaf *quantity = NLGUI::CDBManager::getInstance()->getDbProp(toString(LOCAL_INVENTORY ":TEMP:%u:QUANTITY", i), false);
		if (sheet == nullptr || sheet->getValue32() == 0)
			continue;
		++items;
		bulk += (quantity != nullptr ? quantity->getValue32() : 1) * inventory->getItemBulk(sheet->getValue32());
	}
	const std::string buttons = window->getId() + ":content:ok_cancel:";
	CCtrlBaseButton *take = dynamic_cast<CCtrlBaseButton *>(CWidgetManager::getInstance()->getElementFromId(buttons + "ok"));
	std::string hint = toString(" (holds %u item%s", items, items == 1 ? "" : "s");
	if (take != nullptr && take->getActive() && !take->getFrozen())
	{
		hint += toString(", %g bulk; the bag holds %d/%d bulk: Take All %sok or a click on an item takes them when the bag has room", std::floor(bulk * 10 + 0.5) / 10,
		    (sint32)inventory->getBagBulk(0), (sint32)inventory->getMaxBagBulk(0), buttons.c_str());
	}
	return hint + "; Drop All " + buttons + "cancel drops them)";
}

/// How the attention says to close a window: " (close: <id>)" with the close button of a container (its right button
/// when it closes the window), else a button of the window ending in :cancel, :close, :no or :ok, in that order; empty
/// when the window has none of these (a menu has none: for the modal window, its own ways to close are said instead)
std::string closeHint(CInterfaceGroup *window)
{
	if (window->getId() == "ui:interface:temp_inventory")
		return tempInventoryHint(window);
	if (CGroupContainer *container = dynamic_cast<CGroupContainer *>(window))
	{
		// the container's own lookup: the widget manager's logs every id it does not find
		CCtrlBaseButton *right = dynamic_cast<CCtrlBaseButton *>(container->getElement(container->getId() + ":rightbut"));
		if (right != nullptr && isShown(right) && right->_getActionOnLeftClick() == "ic_deactive")
			return " (close: " + right->getId() + ")";
	}
	CCtrlBase *found[4] = { nullptr, nullptr, nullptr, nullptr };
	uint budget = 400;
	findCloseButtons(window, found, budget);
	for (uint n = 0; n < 4; ++n)
		if (found[n] != nullptr)
			return " (close: " + found[n]->getId() + ")";
	return std::string();
}

/// What the windows show that is still on its way, looked at once a window in a look, and only for the windows that an
/// event or the attention speaks of: a walk of every window at each look would cost more than it tells
struct CPendingLook
{
	CPendingContext Context;
	std::map<const CInterfaceGroup *, CPending> Found;

	const CPending &of(const CInterfaceGroup *window)
	{
		std::map<const CInterfaceGroup *, CPending>::iterator it = Found.find(window);
		if (it != Found.end())
			return it->second;
		CPending &pending = Found[window];
		findPendingWith(window, Context, pending);
		return pending;
	}
};

// *** the trade with another player ***

const char *const s_TradeWindow = "ui:interface:player_trade";

/// The trade with another player as its window shows it
struct CExchangeLook
{
	bool Open;
	/// The window's title, which names the partner ("Exchange with ...")
	std::string Title;
	/// The marks over the offers: the character's accept (player_ready) and the partner's (other_ready)
	bool Accepted, PartnerAccepted;
	sint64 MoneyGiven, MoneyReceived;
	/// What the give and receive slots hold: sheet, quantity and quality of each
	std::vector<sint32> Offer;

	CExchangeLook()
	    : Open(false)
	    , Accepted(false)
	    , PartnerAccepted(false)
	    , MoneyGiven(0)
	    , MoneyReceived(0)
	{
	}
};

sint64 dbValue(const std::string &path)
{
	const CCDBNodeLeaf *leaf = CDBManager::getInstance()->getDbProp(path, false);
	return leaf != nullptr ? leaf->getValue64() : 0;
}

void lookAtExchange(CExchangeLook &look)
{
	CGroupContainer *window = dynamic_cast<CGroupContainer *>(findElement(s_TradeWindow));
	look.Open = window != nullptr && isShown(window);
	if (!look.Open)
		return;
	look.Title = shownTitle(window);
	const std::string validation = std::string(s_TradeWindow) + ":header_opened:validation:";
	const CInterfaceElement *mine = findElement(validation + "player_validation:player_ready");
	const CInterfaceElement *partner = findElement(validation + "other_player_validation:other_ready");
	look.Accepted = mine != nullptr && isShown(mine);
	look.PartnerAccepted = partner != nullptr && isShown(partner);
	// the money the character offers (its own field), and the partner's
	look.MoneyGiven = dbValue("UI:MONEY_PROPOSAL");
	look.MoneyReceived = dbValue("LOCAL:EXCHANGE:MONEY");
	static const char *const s_Sides[2] = { "LOCAL:EXCHANGE:GIVE", "LOCAL:EXCHANGE:RECEIVE" };
	for (uint side = 0; side < 2; ++side)
	{
		for (uint i = 0; i < 8; ++i)
		{
			const std::string base = toString("%s:%u:", s_Sides[side], i);
			look.Offer.push_back((sint32)dbValue(base + "SHEET"));
			look.Offer.push_back((sint32)dbValue(base + "QUANTITY"));
			look.Offer.push_back((sint32)dbValue(base + "QUALITY"));
		}
	}
}

void setExchange(CJsonValue &o, const CExchangeLook &look)
{
	o.set("title", look.Title);
	o.set("accepted", look.Accepted);
	o.set("partner_accepted", look.PartnerAccepted);
	o.set("money_given", look.MoneyGiven);
	o.set("money_received", look.MoneyReceived);
}

// the trade at the last look, and an end whose event waits for the lines the chat shows around it
CExchangeLook s_Exchange;
bool s_ExchangeEnding = false;
TTime s_ExchangeEndedAt = 0;
std::string s_ExchangeEndedTitle;
// ms: the system messages that close to the end of a trade go with its event: the server says why it ended (the other
// one cancelled, too far, moved away, another action) or that both accepted
const TTime s_ExchangeLineWindow = 2000;
// the system messages of the last seconds, with when they came
std::deque<std::pair<TTime, std::string> > s_RecentSystemLines;

void endExchangeEvent()
{
	CJsonValue lines = CJsonValue::array();
	for (std::deque<std::pair<TTime, std::string> >::const_iterator it = s_RecentSystemLines.begin(); it != s_RecentSystemLines.end(); ++it)
		if (it->first + s_ExchangeLineWindow >= s_ExchangeEndedAt && it->first <= s_ExchangeEndedAt + s_ExchangeLineWindow)
			lines.push(it->second);
	CJsonValue e = CJsonValue::object();
	e.set("action", "ended");
	e.set("title", s_ExchangeEndedTitle);
	e.set("system_lines", lines);
	addEvent("exchange", e);
	s_ExchangeEnding = false;
}

/// At each look at the windows: the exchange events, when the trade window opens, its offers or accepts change, or it
/// closes
void trackExchange(TTime now)
{
	if (s_ExchangeEnding && now - s_ExchangeEndedAt >= s_ExchangeLineWindow)
		endExchangeEvent();
	CExchangeLook look;
	lookAtExchange(look);
	CJsonValue e = CJsonValue::object();
	if (look.Open && !s_Exchange.Open)
	{
		if (s_ExchangeEnding)
			endExchangeEvent();
		e.set("action", "began");
	}
	else if (look.Open && s_Exchange.Open)
	{
		if (look.Offer != s_Exchange.Offer || look.MoneyGiven != s_Exchange.MoneyGiven || look.MoneyReceived != s_Exchange.MoneyReceived)
		{
			e.set("action", "offer_changed");
			// a change of either offer takes back both accepts, which the window shows
			if ((s_Exchange.Accepted && !look.Accepted) || (s_Exchange.PartnerAccepted && !look.PartnerAccepted))
				e.set("accepts_reset", true);
		}
		else if (look.Accepted != s_Exchange.Accepted || look.PartnerAccepted != s_Exchange.PartnerAccepted)
		{
			e.set("action", "accepts");
		}
	}
	else if (!look.Open && s_Exchange.Open)
	{
		s_ExchangeEnding = true;
		s_ExchangeEndedAt = now;
		s_ExchangeEndedTitle = s_Exchange.Title;
	}
	if (e.has("action"))
	{
		setExchange(e, look);
		addEvent("exchange", e);
	}
	s_Exchange.Open = look.Open;
	s_Exchange.Title.swap(look.Title);
	s_Exchange.Accepted = look.Accepted;
	s_Exchange.PartnerAccepted = look.PartnerAccepted;
	s_Exchange.MoneyGiven = look.MoneyGiven;
	s_Exchange.MoneyReceived = look.MoneyReceived;
	s_Exchange.Offer.swap(look.Offer);
}

} // anonymous namespace

bool exchangeJson(CJsonValue &o)
{
	CExchangeLook look;
	lookAtExchange(look);
	if (!look.Open)
		return false;
	setExchange(o, look);
	return true;
}

void noteExchangeLine(const std::string &text)
{
	const TTime now = CTime::getLocalTime();
	while (!s_RecentSystemLines.empty() && s_RecentSystemLines.front().first + 2 * s_ExchangeLineWindow < now)
		s_RecentSystemLines.pop_front();
	if (s_RecentSystemLines.size() >= 64)
		s_RecentSystemLines.pop_front();
	s_RecentSystemLines.push_back(std::make_pair(now, text));
}

void trackWindows()
{
	// four looks a second: a window that opens is known within a quarter of a second, without a walk at every frame;
	// and a look in the update that answers calls whose input was just handled, so their answers are not behind
	TTime now = CTime::getLocalTime();
	if (!s_LookNow && now - s_LastWindowLook < 250)
		return;
	s_LookNow = false;
	s_LastWindowLook = now;
	CWidgetManager *wm = CWidgetManager::getInstance();
	std::map<std::string, bool> shown;
	std::map<std::string, CInterfaceGroup *> windows;
	std::map<std::string, std::string> titles;
	// the item slots of the windows with a title, and what they hold for a window that opened or whose slots changed
	std::map<std::string, CFollowedSlots> followed;
	std::map<std::string, CJsonValue> slotContents;
	// in the game, the windows with a title that cover the centre of the screen, where the character and what it
	// faces are: a popup the game opened, or a window left in the way (the bars and pads have no title)
	std::string overCentre;
	uint overCentreCount = 0;
	// the window of the items to take, when it is open and over the centre is not where it is named
	CInterfaceGroup *itemsToTake = nullptr;
	uint32 uiWidth = 0, uiHeight = 0;
	CViewRenderer::getInstance()->getScreenSize(uiWidth, uiHeight);
	const sint32 centreX = (sint32)uiWidth / 2, centreY = (sint32)uiHeight / 2;
	CInterfaceGroup *modal = wm->getModalWindow();
	// what the windows show that is still on its way: their events and the attention say so
	CPendingLook pending;
	std::vector<CWidgetManager::SMasterGroup> &masters = wm->getAllMasterGroup();
	for (uint m = 0; m < masters.size(); ++m)
	{
		if (masters[m].Group == nullptr || !masters[m].Group->getActive())
			continue;
		const bool inGame = masters[m].Group->getId() == "ui:interface";
		// the labels over the entities live in the world space priority: they come and go with the entities
		for (uint p = WIN_PRIORITY_WORLD_SPACE + 1; p < WIN_PRIORITY_MAX; ++p)
		{
			const std::list<CInterfaceGroup *> &list = masters[m].PrioritizedWindows[p];
			for (std::list<CInterfaceGroup *>::const_iterator it = list.begin(); it != list.end(); ++it)
			{
				if (!(*it)->getActive())
					continue;
				const std::string &id = (*it)->getId();
				shown[id] = true;
				windows[id] = *it;
				if (const CGroupContainer *container = dynamic_cast<const CGroupContainer *>(*it))
				{
					std::string title = shownTitle(container);
					titles[id] = title;
					if (!title.empty())
					{
						CJsonValue contents = CJsonValue::object();
						if (followSlots(*it, followed, contents))
							slotContents[id].swap(contents);
					}
					CInterfaceGroup *w = *it;
					// the window of the items to take stays open while it holds some, and the craft window waits for
					// it: it is named wherever it was moved
					const bool takeWindow = inGame && w != modal && id == WIN_TEMPINV;
					if (takeWindow)
						itemsToTake = w;
					if (inGame && w != modal && !title.empty() && w->isIn(centreX, centreY))
					{
						// a few named with what closes them, the rest counted: a layout that keeps windows in the
						// middle stays short
						if (++overCentreCount <= 3)
						{
							const CPending &inWindow = pending.of(w);
							overCentre += (overCentre.empty() ? "" : ", ") + id + " \"" + title + "\""
							    + (!inWindow.empty() ? " (pending: " + inWindow.text() + ")" : std::string()) + closeHint(w);
							if (takeWindow)
								itemsToTake = nullptr;
						}
					}
				}
			}
		}
	}
	for (std::map<std::string, bool>::const_iterator it = shown.begin(); it != shown.end(); ++it)
	{
		if (s_ShownWindows.find(it->first) != s_ShownWindows.end())
			continue;
		CJsonValue e = CJsonValue::object();
		e.set("id", it->first);
		e.set("action", "opened");
		std::map<std::string, std::string>::const_iterator title = titles.find(it->first);
		if (title != titles.end() && !title->second.empty())
			e.set("title", title->second);
		std::map<std::string, CJsonValue>::const_iterator contents = slotContents.find(it->first);
		if (contents != slotContents.end())
		{
			e.set("items", contents->second.get("items"));
			e.set("item_slots", contents->second.get("item_slots"));
		}
		// what it shows is not final yet (a window without a title too, whose title may be what is on its way): an event
		// with action contents says when it is
		const CPending &inWindow = pending.of(windows[it->first]);
		if (!inWindow.empty())
		{
			e.set("pending", inWindow.json());
			s_PendingReported.insert(it->first);
		}
		addEvent("window", e);
	}
	// the slots of a window may be filled after it opened, as the database brings what they hold, and what it shows may
	// arrive after it opened: what a window event said was pending says when it is no longer
	std::set<std::string> changed;
	for (std::map<std::string, CJsonValue>::const_iterator it = slotContents.begin(); it != slotContents.end(); ++it)
		if (s_ShownWindows.find(it->first) != s_ShownWindows.end())
			changed.insert(it->first);
	for (std::set<std::string>::const_iterator it = s_PendingReported.begin(); it != s_PendingReported.end(); ++it)
		if (s_ShownWindows.find(*it) != s_ShownWindows.end() && shown.find(*it) != shown.end() && pending.of(windows[*it]).empty())
			changed.insert(*it);
	for (std::set<std::string>::const_iterator it = changed.begin(); it != changed.end(); ++it)
	{
		CJsonValue e = CJsonValue::object();
		e.set("id", *it);
		e.set("action", "contents");
		std::map<std::string, std::string>::const_iterator title = titles.find(*it);
		if (title != titles.end())
			e.set("title", title->second);
		std::map<std::string, CJsonValue>::const_iterator contents = slotContents.find(*it);
		std::map<std::string, CFollowedSlots>::const_iterator slots = followed.find(*it);
		if (contents != slotContents.end())
		{
			e.set("items", contents->second.get("items"));
			e.set("item_slots", contents->second.get("item_slots"));
		}
		else if (slots != followed.end() && !slots->second.Ids.empty())
		{
			// what its slots hold, unchanged, now that the rest arrived
			std::vector<std::pair<uint, const CDBCtrlSheet *> > filled;
			uint slotsShown = 0;
			if (shownItemSlots(windows[*it], slots->second.Ids, filled, slotsShown))
				setItems(e, slots->second.Ids, filled, slotsShown);
		}
		const CPending &inWindow = pending.of(windows[*it]);
		e.set("ready", inWindow.empty());
		if (!inWindow.empty())
		{
			e.set("pending", inWindow.json());
			s_PendingReported.insert(*it);
		}
		else
		{
			s_PendingReported.erase(*it);
		}
		addEvent("window", e);
	}
	for (std::map<std::string, bool>::const_iterator it = s_ShownWindows.begin(); it != s_ShownWindows.end(); ++it)
	{
		if (shown.find(it->first) == shown.end())
		{
			addEvent("window", CJsonValue::object().set("id", it->first).set("action", "closed"));
			s_PendingReported.erase(it->first);
		}
	}
	s_ShownWindows.swap(shown);
	s_FollowedSlots.swap(followed);
	trackExchange(now);
	std::string modalId = modal != nullptr ? modal->getId() : std::string();
	std::string attention;
	if (!modalId.empty())
	{
		attention = "modal " + modalId;
		if (const CGroupContainer *container = dynamic_cast<const CGroupContainer *>(modal))
		{
			std::string title = shownTitle(container);
			if (!title.empty())
				attention += " \"" + title + "\"";
		}
		const CPending &inModal = pending.of(modal);
		if (!inModal.empty())
			attention += " (pending: " + inModal.text() + ")";
		// a modal without a close button closes by the way it was opened: a key, or a click outside it
		std::string hint = closeHint(modal);
		if (hint.empty() && wm->hasModal())
		{
			const CWidgetManager::SModalWndInfo &info = wm->getModal();
			if (info.ModalExitKeyPushed || modal->getEscapable())
				hint = " (close: input.key KeyESCAPE)";
			else if (info.ModalExitClickOut)
				hint = " (close: a click outside it)";
		}
		attention += " takes all input" + hint;
	}
	if (overCentreCount > 3)
		overCentre += toString(" and %u more", overCentreCount - 3);
	if (!overCentre.empty())
		attention += std::string(attention.empty() ? "" : "; ") + "over the centre: " + overCentre;
	if (itemsToTake != nullptr)
	{
		const std::string &title = titles[itemsToTake->getId()];
		attention += std::string(attention.empty() ? "" : "; ") + "items to take: " + itemsToTake->getId()
		    + (title.empty() ? std::string() : " \"" + title + "\"") + closeHint(itemsToTake);
	}
	std::string world = worldAttention();
	if (!world.empty())
		attention += (attention.empty() ? "" : "; ") + world;
	std::string team = teamAttention();
	if (!team.empty())
		attention += (attention.empty() ? "" : "; ") + team;
	// what players said to the character and it has not read yet (chat.unread reads it)
	std::string chat = chatAttention();
	if (!chat.empty())
		attention += (attention.empty() ? "" : "; ") + chat;
	std::string journal = journalAttention();
	if (!journal.empty())
		attention += (attention.empty() ? "" : "; ") + journal;
	std::string bar = barAttention();
	if (!bar.empty())
		attention += (attention.empty() ? "" : "; ") + bar;
	setAttention(attention);
	worldAttentionSet();
	teamAttentionSet();
	if (modalId != s_ShownModal)
	{
		// one modal window in the place of another: the first closed
		if (!s_ShownModal.empty())
			addEvent("window", CJsonValue::object().set("id", s_ShownModal).set("action", "modal_closed"));
		if (!modalId.empty())
			addEvent("window", CJsonValue::object().set("id", modalId).set("action", "modal_opened"));
		s_ShownModal = modalId;
	}
}

void lookAtWindowsInNextUpdate()
{
	s_LookNow = true;
}

void lookBeforeAnswer()
{
	if (!isInterfaceAvailable())
		return;
	s_LookNow = true;
	trackWindows();
}

/// Whether a shown trade list below e is loading (tradeListLoading)
bool tradeListLoadingBelow(const CInterfaceElement *e, const CPendingContext &context)
{
	if (e == nullptr || !e->getActive())
		return false;
	if (const CDBGroupListSheetTrade *list = dynamic_cast<const CDBGroupListSheetTrade *>(e))
		return tradeListLoading(list, context);
	// the lists of children are given by a group that is not const
	CInterfaceGroup *group = dynamic_cast<CInterfaceGroup *>(const_cast<CInterfaceElement *>(e));
	if (group == nullptr)
		return false;
	const std::vector<CInterfaceGroup *> &groups = group->getGroups();
	for (uint i = 0; i < groups.size(); ++i)
		if (tradeListLoadingBelow(groups[i], context))
			return true;
	return false;
}

bool tradeListLoadingIn(const std::string &windowId)
{
	if (!isInterfaceAvailable())
		return false;
	const CInterfaceElement *window = CWidgetManager::getInstance()->getElementFromId(windowId);
	if (window == nullptr || !isShown(window))
		return false;
	CPendingContext context;
	return tradeListLoadingBelow(window, context);
}

IInputCheck *newShortcutCheck(const std::string &params)
{
	// as the run_shortcut action handler finds the slot of its key: below RYZOM_MAX_SHORTCUT on the action bar, the second bar's after
	sint shortcut = -1;
	fromString(params, shortcut);
	if (shortcut < 0 || shortcut >= 2 * RYZOM_MAX_SHORTCUT)
		return nullptr;
	const std::string id = shortcut < RYZOM_MAX_SHORTCUT ? toString("ui:interface:gestionsets:shortcuts:s%d", shortcut)
	                                                     : toString("ui:interface:gestionsets2:header_closed:shortcuts:s%d", shortcut - RYZOM_MAX_SHORTCUT);
	CDBCtrlSheet *slot = dynamic_cast<CDBCtrlSheet *>(CWidgetManager::getInstance()->getElementFromId(id));
	if (slot == nullptr || !slot->isSPhraseIdMemory() || slot->isMacro() || slot->getSPhraseId() == 0)
		return nullptr;
	return new CBarSlotCheck(slot);
}

void sheetDropped(const std::string &source, const std::string &on, bool takesDrops, bool taken, const std::string &cannotDropHandler)
{
	++s_LastDrop.Count;
	s_LastDrop.Source = source;
	s_LastDrop.On = on;
	s_LastDrop.TakesDrops = takesDrops;
	s_LastDrop.Taken = taken;
	s_LastDrop.CannotDrop = cannotDropHandler;
}

std::string barAttention()
{
	// the page the bar shows: its slots s0..s19 and the keys Key1..Key0 act on that page's actions. The page selector's
	// leaf, which the bar follows at the next update of the interface: an answer right after a change says the new page.
	if (UserEntity == nullptr || !FarTP.isIngame())
		return std::string();
	const CCDBNodeLeaf *selected = NLGUI::CDBManager::getInstance()->getDbProp("UI:PHRASE:SELECT_MEMORY", false);
	const sint32 page = selected != nullptr ? selected->getValue32() : 0;
	const CInterfaceElement *bar = findElement("ui:interface:gestionsets");
	if (page <= 1 || bar == nullptr || !isShown(bar))
		return std::string();
	return toString("action bar on page %d, not 1: its slots s0..s19 are page %d's (ui:interface:gestionsets:select_memory:arrow_down goes a page down)", page, page);
}

void lookAtWindows(CShownWindows &shown)
{
	shown.Ids.clear();
	CWidgetManager *wm = CWidgetManager::getInstance();
	CInterfaceGroup *modal = wm->getModalWindow();
	shown.Modal = modal != nullptr ? modal->getId() : std::string();
	std::vector<CWidgetManager::SMasterGroup> &masters = wm->getAllMasterGroup();
	for (uint m = 0; m < masters.size(); ++m)
	{
		if (masters[m].Group == nullptr || !masters[m].Group->getActive())
			continue;
		// as trackWindows counts them: not the labels over the entities
		for (uint p = WIN_PRIORITY_WORLD_SPACE + 1; p < WIN_PRIORITY_MAX; ++p)
		{
			const std::list<CInterfaceGroup *> &list = masters[m].PrioritizedWindows[p];
			for (std::list<CInterfaceGroup *>::const_iterator it = list.begin(); it != list.end(); ++it)
				if ((*it)->getActive())
					shown.Ids.insert((*it)->getId());
		}
	}
}

void setWindowChanges(CJsonValue &result, const CShownWindows &before, const CShownWindows &after)
{
	// a change of screen shows the windows of another master group at once: the first few are named, the rest counted
	const uint maxNamed = 16;
	CJsonValue opened = CJsonValue::array();
	uint openedCount = 0;
	CPendingContext context;
	for (std::set<std::string>::const_iterator it = after.Ids.begin(); it != after.Ids.end(); ++it)
	{
		if (before.Ids.find(*it) != before.Ids.end() || ++openedCount > maxNamed)
			continue;
		CJsonValue w = CJsonValue::object();
		w.set("id", *it);
		if (const CGroupContainer *container = dynamic_cast<const CGroupContainer *>(findElement(*it)))
		{
			std::string title = shownTitle(container);
			if (!title.empty())
				w.set("title", title);
			// what it shows is not final yet: a read waits for it, and a window event with action contents says when
			CPending pending;
			findPendingWith(container, context, pending);
			if (!pending.empty())
				w.set("pending", pending.json());
		}
		opened.push(w);
	}
	CJsonValue closed = CJsonValue::array();
	uint closedCount = 0;
	for (std::set<std::string>::const_iterator it = before.Ids.begin(); it != before.Ids.end(); ++it)
	{
		if (after.Ids.find(*it) != after.Ids.end() || ++closedCount > maxNamed)
			continue;
		closed.push(CJsonValue(*it));
	}
	if (openedCount > 0)
		result.set("opened", opened);
	if (openedCount > maxNamed)
		result.set("opened_more", openedCount - maxNamed);
	if (closedCount > 0)
		result.set("closed", closed);
	if (closedCount > maxNamed)
		result.set("closed_more", closedCount - maxNamed);
	if (before.Modal != after.Modal)
	{
		if (!before.Modal.empty())
			result.set("modal_closed", before.Modal);
		if (!after.Modal.empty())
			result.set("modal_opened", after.Modal);
	}
}

void registerUiMethods(CCtrlEndpoint &endpoint)
{
	// what the reads say of the content that arrives after a window opened
	const std::string readiness = " Much of what a window shows arrives after it opens: texts the server sends by id, the name of the NPC talked to, item names, the info of an item "
	                              "(its stats: the info window and a merchant's buy dialog say \"Please wait...\" until then), web pages, the list of a trade or of a choice of missions. "
	                              "The read waits up to wait seconds for what is on its way in what it reads (2 by default, 0 answers at once), then answers with ready; ready false "
	                              "means it is not final yet: pending says what is still on its way (\"2 texts from the server\", \"item info of ...\", \"web page loading\", \"trade list "
	                              "loading\") and the note asks to read again.";
	const char *wait = "Seconds to wait for what is still on its way before answering, 0 to 10 (2 by default; 0 answers at once).";
	endpoint.addMethod(newMethod("ui.windows",
	    "The open windows, front to back per master group (ui:interface in the game, ui:login and ui:outgame before), with their id, type, rectangle in window pixels and title as shown; "
	    "the modal window, which takes all input while open; and what has the keyboard focus. all includes the hidden ones. A window that opens or closes, and the modal window, are also window events: get_events with kinds window and wait_seconds waits for one. "
	    "A window with a title and 1 to 16 item slots (an exchange, a gift to a bot, a loot) opens with items, its filled item slots shown (id and item: sheet, name, quantity, quality), and "
	    "item_slots, how many item slots it shows; while it stays open, a change of what they hold (the server fills the slots a moment after the window opens) is a window event "
	    "with action contents, the title and the new items and item_slots. A window that opens before what it shows arrived (its title among it) has pending in its event (as below), and "
	    "a window event with action contents and ready true follows once it arrived; contents events always say ready."
	        + readiness
	        + " Here each window that is not ready has its own pending.",
	    CCtrlSchema().boolean("all", "Also the windows that are not active.").number("wait", wait), true, methodWindows, pollRead, nullptr));
	endpoint.addMethod(newMethod("ui.tree",
	    "The element tree of a window or element (id), or of every open window: id, type, rectangle in window pixels, active, text, edit box input (only the length of a password), "
	    "tooltip, the action handler of a button, frozen, grayed for a line of a menu that is not run. A slot (CDBCtrlSheet) gives slot_kind (item, brick, phrase, phrase_sheet, macro, skill, mission, pact, guild_flag...) and "
	    "what it holds: item for an item (sheet, name as the slot's tooltip gives it, quantity, quality; locked, how many of the stack a trade, a gift to a bot, a craft or a "
	    "use holds, which the slot draws grayed with that many less in its quantity; owner_locked: true for an item its owner locked, which the slot draws with a lock, and "
	    "whose menu offers Unlock instead of Lock, and no Drop or Destroy), sheet and name for a brick or a phrase sheet, phrase_id and name for "
	    "a phrase of the phrase book, macro_id and name, skill and name; a slot that holds nothing has empty: true and none of these. A filled slot is drawn as it says: red "
	    "when the character does not meet the requirements of what it holds, grayed otherwise when shown gray (in the Action Progression an action not learnt yet, "
	    "the learnt ones being neither; on the action bar an action the hands or the moment do not allow; a locked or worn item). out_of_view marks an element that is shown "
	    "but cut off by its groups (a row of a list scrolled out of view: ui.scroll_to brings it into view, and ui.click and ui.drag do it themselves). The rows of a sheet list (a bag, a trade list, the actions of the phrase "
	    "book) are slots ...:list:sheetN, or ...:N in a grid, with a button ...:list:butN over a row of text that takes its clicks and drags. By default (rows true), such a "
	    "list gives rows instead of its elements: its shown rows top to bottom, each with id (the slot, which ui.click and ui.drag take), what the slot holds as above (name, "
	    "quality, quantity, red or grayed), text (a row of text as shown: a trade list's name and price) and out_of_view (ui.scroll_to or a click on it brings it in); and the tree below the root leaves out decoration, the "
	    "views without text (frame, border and background bitmaps) and the groups left with nothing more to say than their id, type and rectangle (no text, title, tooltip, "
	    "slot, rows or children), unless contains names them. rows false gives the full tree: every element, the elements of the lists and the decoration among them. The lines of a menu are found by "
	    "their ids, and its submenus as ...:header:<line id>; a separator between them is separator: true, without an id. depth bounds it below the root, or below each window (4 by default, 64 with contains), contains keeps the "
	    "elements whose id, text, title or slot name has the word (in a list given as rows, the rows that have it), and the path to them; max caps it, a row counting as an element (truncated says when)."
	        + readiness
	        + " An element whose own content is on its way has pending too, what it waits for (an empty text with pending is not an empty text); ready covers the whole root, "
	          "or every open window, whatever depth and contains leave out.",
	    CCtrlSchema()
	        .str("id", "The root element, ui:interface:... (every open window by default).")
	        .integer("depth", "How many levels below the root or each window, 0 to 64 (4 by default, 64 with contains).")
	        .str("contains", "Only the elements whose id, text, title or slot name (an item, an action...) contains this (case-insensitive), with their parents.")
	        .boolean("active_only", "Only the active elements (the default).")
	        .boolean("rows", "The sheet lists (a trade or learn list, the bag, the phrase book) give their shown rows in short instead of their elements, and decoration "
	                         "(frame and background bitmaps, empty groups) is left out (the default); false gives the full tree, every element.")
	        .integer("max", "At most this many elements, 1 to 5000 (400 by default).")
	        .number("wait", wait),
	    true, methodTree, pollRead, nullptr));
	endpoint.addMethod(newMethod("ui.get",
	    "One element: what ui.tree gives for it, its parent, and the properties asked for (any XML property of its type: text, onclick_l, x, posref, color...); a name its type "
	    "does not have gives an empty value and a warning in the log."
	        + readiness
	        + " ready covers the element, what is below it, and the window or list it is in (a text of the info window waits with the window for the item's info).",
	    CCtrlSchema().str("id", "The element.", true).strings("properties", "The property names.").number("wait", wait), true, methodGet, pollRead, nullptr));
	endpoint.addMethod(newMethod("ui.at",
	    "What the mouse would find at a window pixel: the controls there, front-most first, the groups, outermost first, and what a press there goes to (press_goes_to), as "
	    "ui.click checks it.",
	    CCtrlSchema().number("x", "Window pixels from the left.", true).number("y", "Window pixels from the top.", true), true, methodAt, nullptr, nullptr));
	endpoint.addMethod(newMethod("ui.click",
	    "Clicks an element by id with the mouse, at the centre of the part of it that its groups show (dx, dy move the point), after checking that the press there goes to it "
	    "as the interface gives it (to the deepest control that takes clicks in the window under the point); it fails with what takes the press otherwise, for a frozen "
	    "button, and for an element its groups cut off. An element out of view in a list or window that scrolls (out_of_view in ui.tree, a row of a sheet list scrolled "
	    "away) is first scrolled into view as ui.scroll_to does, and scrolled_into_view lists the lists moved, so a row is clicked by its id directly. target says what takes the press: the element, or a control of its group drawn over all "
	    "of it with a handler for that button (the button over a row of a sheet list or over an NPC's option, the :over button of the window pad), which takes it for "
	    "the element as it does for a hand, and which pressed then names too; closes_modal a modal window that a click outside closes first. A group is clicked when "
	    "the press goes to it, or to a control that covers all of it (the select button of a combo box, which target names); when it would go to a smaller control "
	    "inside it, the call fails and names that control. In a menu only a line (CViewTextMenu) is clicked by its id: another element of it fails, with line_there, the "
	    "line its point would run. A line is run by its menu: a grayed line or one that cannot be selected fails, and a left click fails when the menu is still open after it, or had closed before the click reached it; "
	    "menu_closed or submenu_opened say what it did. A left click on a slot of the action bar (gestionsets:shortcuts:s0..s19) that holds an action gives action (name, "
	    "phrase_id, bar_page, first_brick) and cast: that it went to the server (the client sent its execute message; and whether its power still recovers), that "
	    "the character first walks to its place to fight (a melee action) or to the targeted source, or why the game sent nothing (a grayed slot, a phrase without "
	    "bricks, a combat action without a target, a craft action, whose crafting window sends the craft, or a refusal the game says in a system message). Answers once the client has handled the click, with what changed on the screen from just before it (opened with "
	    "titles, and pending for a window whose content is still on its way, as ui.tree says it; closed, modal_opened, modal_closed; calls sent together see each other's "
	    "changes there); it fails when the interface did not take it (an interface "
	    "animation holds the buttons while a screen changes). Input sent just before a loading screen is dropped there, and the call fails.",
	    CCtrlSchema()
	        .str("id", "The element.", true)
	        .choice("button", "left|right", "The button (left by default); the middle one goes to the game: input.mouse.")
	        .boolean("double", "A double click.")
	        .number("dx", "Pixels right of the centre.")
	        .number("dy", "Pixels below the centre.")
	        .boolean("ctrl", "With Ctrl held.")
	        .boolean("shift", "With Shift held.")
	        .boolean("alt", "With Alt held."),
	    false, methodClick, pollAfterPump, nullptr));
	endpoint.addMethod(newMethod("ui.hover",
	    "Moves the mouse over an element, for its tooltip or its hover state, after the same check of where the press would go as ui.click. Answers once the client has "
	    "handled the move, with what changed on the screen as ui.click gives it (opened, closed, modal_opened, modal_closed).",
	    CCtrlSchema().str("id", "The element.", true).number("dx", "Pixels right of the centre.").number("dy", "Pixels below the centre."), false, methodHover, pollAfterPump, nullptr));
	endpoint.addMethod(newMethod("ui.wheel",
	    "Turns the mouse wheel over an element, after the same check of where the press would go as ui.click: a list, a scroll area or a long menu scrolls, by what "
	    "its own wheel gives a notch (a row of a sheet list, a fixed part of the track of a window's scroll bar: more rows in a longer list). Answers once the "
	    "client has handled it and laid the interface out again, with target, what takes a press at the point now (the row under the pointer after the scroll), "
	    "scrolled, for each list around the element that moved: list, scroll_bar, moved (window pixels the rows went up, negative down) and at (top, bottom or "
	    "between: where the list now is), and what changed on the screen as ui.click gives it; it fails when the interface did not take it. To bring a given row "
	    "into view, ui.scroll_to it (or ui.click it: a click scrolls it in first).",
	    CCtrlSchema()
	        .str("id", "The element.", true)
	        .integer("steps", "Notches, 1 to 100 up, -1 to -100 down (-1 by default).")
	        .number("dx", "Pixels right of the centre.")
	        .number("dy", "Pixels below the centre."),
	    false, methodWheel, pollAfterPump, nullptr));
	endpoint.addMethod(newMethod("ui.scroll_to",
	    "Scrolls an element into view as a player does with the scroll bars or the wheel: every list or window around it that scrolls, innermost first, is moved by its "
	    "scroll bar until all of the element is in its view (the top of one taller than the view), and a row a sheet list hides while scrolled away (a bag or a "
	    "list of actions in icons) is brought in by its list a row at a time. Answers at once, the interface laid out again: rect (window pixels), visible, x and y "
	    "where ui.click presses it, scrolled (list, scroll_bar, and moved in window pixels, up when positive, and at: top, bottom or between; rows for a sheet "
	    "list), already_in_view when nothing had to move, cut_off_by when a group that no scroll bar moves still cuts it off. It fails when the element is not "
	    "shown for another reason: its window closed, a group around it hidden (another tab), or the element itself not active (a row that is empty or filtered "
	    "out of its list).",
	    CCtrlSchema().str("id", "The element, a row of a list (ui.tree gives the ids).", true), false, methodScrollTo, nullptr, nullptr));
	endpoint.addMethod(newMethod("ui.drag",
	    "Drags an element with the left button to another element (to) or to a window pixel (x, y), as a hand does: press, move in steps, and release over the drop point "
	    "in a later frame, once the game has drawn the dragged element there; ctrl, shift and alt are held through it (ctrl drops one of a stack or copies an action, "
	    "shift all of a stack). to and from are first scrolled into view in their lists as ui.scroll_to does (to_scrolled_into_view and scrolled_into_view say "
	    "which lists moved), then ui.click's check of where the press goes comes, at the centre of from (dx, dy move it). drop_on is the slot or list the drop is aimed "
	    "at, found by the game's rule before the drag: the first slot under the point in the window in front there (a slot of the action bar swaps with the dragged action or takes it, an exchange slot takes "
	    "the item), else a sheet list that takes drops; null, with drop_note, when nothing there takes one (an action let go on nothing stays on the bar: the Delete line "
	    "of its right-click menu clears it). drop says what the game did at the release: taken by a slot or list, refused by it (an exchange slot takes items from the "
	    "bag only: not one from another give slot), or nothing there takes a drop, and then the handler the dragged slot runs for a drop nothing took (a give slot "
	    "of an exchange puts its item back in the bag: the bag takes no drop from it, and drop then says the item goes back). When another window lies in front of to at the "
	    "drop point, that window takes the drop: covered_by names it, and covered_note and drop say so. It fails when no drag started (an empty, grayed or worn slot). What the "
	    "drop handler then does may take a server's answer: the window events with action contents say "
	    "what the slots of an exchange or gift window hold afterwards. Answers once the client has handled the release, with what changed on the screen as ui.click "
	    "gives it (a stack dialog that opened, a modal that closed); it fails when the interface did not take the press.",
	    CCtrlSchema()
	        .str("from", "The element to drag.", true)
	        .number("dx", "Pixels right of the centre of from, where the press starts.")
	        .number("dy", "Pixels below the centre of from.")
	        .str("to", "The element to drop on.")
	        .number("x", "Or the window pixel to drop at.")
	        .number("y", "Its y.")
	        .boolean("ctrl", "With Ctrl held.")
	        .boolean("shift", "With Shift held.")
	        .boolean("alt", "With Alt held."),
	    false, methodDrag, pollAfterPump, nullptr));
	endpoint.addMethod(newMethod("ui.set_text",
	    "Sets the text of an edit box as a paste does, not key by key: the box keeps what its entry type and length limits let through (filtered says when it left some out), "
	    "and its change handler runs. The box must be shown and reachable as for ui.click, and not frozen. With submit, the box gets the keyboard focus as a click gives it and "
	    "Enter is pressed in it; submitted says so, and the call answers once the client has handled Enter, with interface and what changed on the screen as input.key "
	    "gives them (after the next frame when the interface did not take Enter). A password box gives back only its length.",
	    CCtrlSchema()
	        .str("id", "The edit box (often ...:eb).", true)
	        .str("text", "The text; empty clears the box.", true)
	        .boolean("submit", "Press Enter in it after.")
	        .number("dx", "Pixels right of the centre, for the check of where the press would go.")
	        .number("dy", "Pixels below the centre."),
	    false, methodSetText, pollAfterPump, nullptr));
}

} // ClientCtrl

#endif // RYZOM_HAS_CLIENT_CTRL

/* End of client_ctrl_ui.cpp */
