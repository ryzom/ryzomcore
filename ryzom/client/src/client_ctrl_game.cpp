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

// The game methods of the control endpoint: the in-game browser (web.list, web.page, web.browse,
// web.back), the inventories and the journal (inventory.list, missions.list), the talk with NPCs
// (npc.options, npc.choose), the skills (skills.list), the player chat not read yet (chat.unread), and
// the Ring scenario editor (ring.state, ring.tree, ring.set, ring.create, ring.erase, ring.move,
// ring.undo, ring.redo, ring.select). The NPC methods run what the context menu, the bot chat windows
// and the NPC's bubble run; the Ring methods go through the editor's own requests, so they reach the
// server and the co-editors as the editor's buttons do.

#include "stdpch.h"

#include "client_ctrl_methods.h"

#ifdef RYZOM_HAS_CLIENT_CTRL

#include "nel/gui/action_handler.h"
#include "nel/gui/ctrl_base_button.h"
#include "nel/gui/ctrl_text_button.h"
#include "nel/gui/group_container.h"
#include "nel/gui/group_html.h"
#include "nel/gui/group_menu.h"
#include "nel/gui/reflect.h"
#include "nel/gui/view_text.h"
#include "nel/gui/view_text_id.h"
#include "nel/gui/widget_manager.h"
#include "nel/misc/algo.h"
#include "nel/misc/cdb_branch.h"
#include "nel/misc/cdb_leaf.h"
#include "nel/misc/common.h"
#include "nel/misc/i18n.h"
#include "nel/misc/sheet_id.h"

#include "game_share/bot_chat_types.h"
#include "game_share/constants.h"
#include "game_share/skills.h"
#include "game_share/slot_equipment.h"
#include "game_share/sp_type.h"
#include "game_share/trade_slot_type.h"
#include "nel/gui/db_manager.h"
#include "r2/editor.h"
#include "r2/tool_draw_prim.h"
#include "client_cfg.h"
#include "entities.h"
#include "far_tp.h"
#include "interface_v3/action_phrase_faber.h"
#include "interface_v3/bot_chat_manager.h"
#include "interface_v3/bot_chat_page_all.h"
#include "interface_v3/bot_chat_page_create_guild.h"
#include "interface_v3/bot_chat_page_dynamic_mission.h"
#include "interface_v3/bot_chat_page_mission.h"
#include "interface_v3/bot_chat_page_mission_end.h"
#include "interface_v3/bot_chat_page_news.h"
#include "interface_v3/bot_chat_page_player_gift.h"
#include "interface_v3/bot_chat_page_ring_sessions.h"
#include "interface_v3/bot_chat_page_trade.h"
#include "interface_v3/dbctrl_sheet.h"
#include "interface_v3/dbgroup_list_sheet_text.h"
#include "interface_v3/group_in_scene_bubble.h"
#include "interface_v3/guild_manager.h"
#include "interface_v3/interface_manager.h"
#include "interface_v3/inventory_manager.h"
#include "interface_v3/skill_manager.h"
#include "main_loop.h"
#include "sheet_manager.h"
#include "client_sheets/item_sheet.h"
#include "client_sheets/sbrick_sheet.h"
#include "string_manager_client.h"
#include "user_entity.h"

#include <algorithm>
#include <deque>
#include <list>
#include <map>
#include <set>

#ifdef DEBUG_NEW
#define new DEBUG_NEW
#endif

using namespace NLMISC;
using namespace NLGUI;

namespace ClientCtrl {

namespace {

// the bound of the world coordinates the methods take: a value beyond it is a mistake of the caller
const double s_MaxCoordinate = 1e6;
// the links web.page gives at most
const uint s_MaxLinks = 1000;

/// Reads a number of the arguments into value: absent or null leaves value as it is; false with the call failed when
/// it is not a number, not finite, or beyond limit either way
bool readNumber(CCtrlCall &call, const char *name, double limit, double &value)
{
	const CJsonValue &arg = call.getArgs().get(name);
	if (arg.isNull())
		return true;
	if (!arg.isNumber() || !isValidDouble(arg.getNumber()) || fabs(arg.getNumber()) > limit)
	{
		call.fail(toString("%s is a number from %g to %g", name, -limit, limit));
		return false;
	}
	value = arg.getNumber();
	return true;
}

/// Whether every number in a value is finite: the editor sends what it is given to the server as it is
bool finiteNumbers(const CJsonValue &value)
{
	if (value.isNumber())
		return isValidDouble(value.getNumber()) != 0.0;
	for (uint i = 0; i < value.items().size(); ++i)
		if (!finiteNumbers(value.items()[i]))
			return false;
	for (uint i = 0; i < value.members().size(); ++i)
		if (!finiteNumbers(value.members()[i].second))
			return false;
	return true;
}

/// The place of the first null item of a list in a value, as path followed by the members and the indexes from 0 of the
/// JSON; false when there is none. A null member of an object stands for one not given; a null item of a list ends the
/// list in Lua, which loses what follows it.
bool findNullItem(const CJsonValue &value, const std::string &path, std::string &place)
{
	for (uint i = 0; i < value.items().size(); ++i)
	{
		std::string item = toString("%s[%u]", path.c_str(), i);
		if (value.items()[i].isNull())
		{
			place = item;
			return true;
		}
		if (findNullItem(value.items()[i], item, place))
			return true;
	}
	for (uint i = 0; i < value.members().size(); ++i)
		if (findNullItem(value.members()[i].second, path + "." + value.members()[i].first, place))
			return true;
	return false;
}

// *** the browser ***

void findHtml(CInterfaceGroup *group, std::vector<CGroupHTML *> &out)
{
	if (group == nullptr)
		return;
	if (CGroupHTML *html = dynamic_cast<CGroupHTML *>(group))
		out.push_back(html);
	const std::vector<CInterfaceGroup *> &groups = group->getGroups();
	for (uint i = 0; i < groups.size(); ++i)
		findHtml(groups[i], out);
}

void allHtml(std::vector<CGroupHTML *> &out, bool activeOnly)
{
	std::vector<CWidgetManager::SMasterGroup> &masters = CWidgetManager::getInstance()->getAllMasterGroup();
	for (uint m = 0; m < masters.size(); ++m)
	{
		if (masters[m].Group == nullptr)
			continue;
		std::vector<CGroupHTML *> found;
		findHtml(masters[m].Group, found);
		for (uint i = 0; i < found.size(); ++i)
			if (!activeOnly || found[i]->isActiveThroughParents())
				out.push_back(found[i]);
	}
}

/// The title of a browser view, as the interface reads it: getTitle is not public, the reflected property title is
std::string htmlTitle(CGroupHTML *html)
{
	// a missing property is warned about by getReflectedProperty
	const CReflectedProperty *prop = html->getReflectedProperty("title");
	if (prop == nullptr)
		return std::string();
	if (prop->Type != CReflectedProperty::String)
	{
		nlwarning("CTRL: the reflected property title of %s is not a string", html->getReflectedClassName());
		return std::string();
	}
	return (html->*(prop->GetMethod.GetString))();
}

CGroupHTML *findHtmlById(CCtrlCall &call)
{
	const std::string &id = call.getArgs().get("id").getString();
	CGroupHTML *html = dynamic_cast<CGroupHTML *>(CWidgetManager::getInstance()->getElementFromId(id));
	if (html == nullptr)
		call.fail(toString("'%s' is not a browser view; web.list lists them", id.c_str()));
	return html;
}

void methodWebList(CCtrlCall &call)
{
	if (!requireInterface(call))
		return;
	std::vector<CGroupHTML *> views;
	allHtml(views, !call.getArgs().get("all").getBool(false));
	CJsonValue list = CJsonValue::array();
	for (uint i = 0; i < views.size(); ++i)
	{
		CGroupHTML *html = views[i];
		CJsonValue o = CJsonValue::object();
		o.set("id", html->getId());
		o.set("url", html->getURL());
		o.set("title", htmlTitle(html));
		o.set("loading", html->isBrowsing());
		o.set("shown", html->isActiveThroughParents());
		list.push(o);
	}
	call.reply(CJsonValue::object().set("views", list));
}

/// The text of HTML without its tags, scripts and styles, with the common entities, and its links (at most s_MaxLinks,
/// linksTruncated beyond)
void htmlText(const std::string &html, std::string &text, CJsonValue &links, bool &linksTruncated)
{
	// the tags are compared in lower case: the document is lowered once, the original gives the text and the addresses
	std::string lower = toLowerAscii(html);
	std::string::size_type i = 0;
	std::string linkHref;
	std::string linkText;
	bool inLink = false;
	while (i < html.size())
	{
		char c = html[i];
		if (c == '<')
		{
			std::string::size_type end = html.find('>', i);
			if (end == std::string::npos)
				break;
			std::string tag = lower.substr(i + 1, end - i - 1);
			bool closing = !tag.empty() && tag[0] == '/';
			std::string::size_type nameStart = closing ? 1 : 0;
			std::string::size_type nameEnd = tag.find_first_of(" \t\r\n/", nameStart);
			std::string name = tag.substr(nameStart, nameEnd == std::string::npos ? std::string::npos : nameEnd - nameStart);
			if (!closing && (name == "script" || name == "style"))
			{
				// to the end of the element; a document cut before it ends there
				std::string::size_type close = lower.find("</" + name, end);
				std::string::size_type closeEnd = close == std::string::npos ? std::string::npos : html.find('>', close);
				i = closeEnd == std::string::npos ? html.size() : closeEnd + 1;
				continue;
			}
			if (!closing && name == "a")
			{
				std::string::size_type h = tag.find("href=");
				if (h != std::string::npos && h + 5 < tag.size())
				{
					// the original case of the address, from the same place in the tag
					std::string rawTag = html.substr(i + 1, end - i - 1);
					char quote = rawTag[h + 5];
					std::string::size_type start = h + 5 + ((quote == '"' || quote == '\'') ? 1 : 0);
					std::string::size_type stop = (quote == '"' || quote == '\'') ? rawTag.find(quote, start) : rawTag.find_first_of(" >", start);
					linkHref = rawTag.substr(start, stop == std::string::npos ? std::string::npos : stop - start);
					linkText.clear();
					inLink = true;
				}
			}
			else if (closing && name == "a" && inLink)
			{
				if (links.size() < s_MaxLinks)
					links.push(CJsonValue::object().set("href", linkHref).set("text", trim(linkText)));
				else
					linksTruncated = true;
				inLink = false;
			}
			// a line break, and one at either end of a block
			if (name == "br" || name == "p" || name == "div" || name == "tr" || name == "li" || name == "h1" || name == "h2" || name == "h3")
				text += '\n';
			i = end + 1;
			continue;
		}
		std::string piece(1, c);
		if (c == '&')
		{
			std::string::size_type semi = html.find(';', i);
			if (semi != std::string::npos && semi - i < 8)
			{
				std::string entity = html.substr(i, semi - i + 1);
				piece = entity == "&amp;" ? "&" : entity == "&lt;" ? "<"
				    : entity == "&gt;"                             ? ">"
				    : entity == "&quot;"                           ? "\""
				    : entity == "&nbsp;"                           ? " "
				    : entity == "&#39;"                            ? "'"
				                                                   : entity;
				i = semi;
			}
		}
		text += piece;
		if (inLink)
			linkText += piece;
		++i;
	}
}

void methodWebPage(CCtrlCall &call)
{
	if (!requireInterface(call))
		return;
	CGroupHTML *html = findHtmlById(call);
	if (html == nullptr)
		return;
	std::string source = html->getHTML();
	std::string format = call.getArgs().get("format").getString("text");
	if (format != "text" && format != "html")
	{
		call.fail("format is text or html");
		return;
	}
	size_t maxBytes = (size_t)std::max((sint64)256, std::min((sint64)4 * 1024 * 1024, call.getArgs().get("max_bytes").getInt(64 * 1024)));
	CJsonValue r = CJsonValue::object();
	r.set("id", html->getId());
	r.set("url", html->getURL());
	r.set("title", htmlTitle(html));
	r.set("loading", html->isBrowsing());
	std::string body;
	if (format == "html")
	{
		body = source;
	}
	else
	{
		CJsonValue links = CJsonValue::array();
		bool linksTruncated = false;
		htmlText(source, body, links, linksTruncated);
		if (linksTruncated)
			r.set("links_truncated", toString("the first %u links", s_MaxLinks));
		// the blank lines a layout leaves
		std::string compact;
		uint blank = 0;
		std::vector<std::string> lines;
		explode(body, std::string("\n"), lines, false);
		for (uint i = 0; i < lines.size(); ++i)
		{
			std::string line = trim(lines[i]);
			if (line.empty() && ++blank > 1)
				continue;
			if (!line.empty())
				blank = 0;
			compact += line + "\n";
		}
		body = compact;
		r.set("links", links);
	}
	r.set("bytes", (uint64)body.size());
	if (body.size() > maxBytes)
	{
		body.resize(maxBytes);
		r.set("truncated", toString("the first %u bytes: max_bytes gives more", (uint)maxBytes));
	}
	r.set(format == "html" ? "html" : "text", body);
	call.reply(r);
}

void methodWebBrowse(CCtrlCall &call)
{
	if (!requireInterface(call))
		return;
	CGroupHTML *html = findHtmlById(call);
	if (html == nullptr)
		return;
	const std::string &url = call.getArgs().get("url").getString();
	if (url.empty())
	{
		call.fail("url is required");
		return;
	}
	html->browse(url.c_str());
	call.reply(CJsonValue::object().set("id", html->getId()).set("url", url).set("next", "web.list says when it is no longer loading"));
}

void methodWebBack(CCtrlCall &call)
{
	if (!requireInterface(call))
		return;
	CGroupHTML *html = findHtmlById(call);
	if (html == nullptr)
		return;
	if (call.getArgs().get("refresh").getBool(false))
		html->refresh();
	else
		html->browseUndo();
	call.reply(CJsonValue::object().set("id", html->getId()));
}

// *** inventories and journal ***

CCDBNodeLeaf *leaf(const std::string &path)
{
	return CDBManager::getInstance()->getDbProp(path, false);
}

sint64 leafValue(const std::string &path, sint64 defaultValue = 0)
{
	CCDBNodeLeaf *l = leaf(path);
	return l != nullptr ? l->getValue64() : defaultValue;
}

/// A world coordinate of the database in millimetres, in metres: the low 32 bits taken as signed, as the compass reads
/// them (CNamedEntityPositionState::getDbPos); the leaf is unsigned, so its 64 bit value is not the coordinate
double leafMetres(const std::string &path)
{
	CCDBNodeLeaf *l = leaf(path);
	return l != nullptr ? l->getValue32() / 1000.0 : 0.0;
}

std::string dynString(uint32 id, bool &arrived)
{
	std::string text;
	arrived = id == 0 || STRING_MANAGER::CStringManagerClient::instance()->getDynString(id, text);
	return text;
}

/// The item of a slot (its SHEET, QUANTITY... below base) into o; false for an empty slot
bool itemJson(const std::string &base, CJsonValue &o)
{
	uint32 sheet = (uint32)leafValue(base + ":SHEET");
	if (sheet == 0)
		return false;
	CSheetId id(sheet);
	o.set("sheet", id.toString());
	// a plot item of a Ring scenario is named by the scenario, as the item's slot shows it (CDBCtrlSheet::getItemActualName)
	const CItemSheet *itemSheet = dynamic_cast<const CItemSheet *>(SheetMngr.get(id));
	const R2::TMissionItem *plotItem = itemSheet && itemSheet->Family == ITEMFAMILY::SCROLL_R2 ? R2::getEditor().getPlotItemInfos(sheet) : nullptr;
	const char *localized = STRING_MANAGER::CStringManagerClient::getItemLocalizedName(id);
	if (plotItem)
		o.set("name", plotItem->Name.toUtf8());
	else if (localized != nullptr)
		o.set("name", localized);
	o.set("quantity", leafValue(base + ":QUANTITY"));
	o.set("quality", leafValue(base + ":QUALITY"));
	if (leafValue(base + ":LOCKED") != 0)
		o.set("locked", leafValue(base + ":LOCKED"));
	// the lock its owner put on it, which the slot draws as a lock (CDBCtrlSheet::getLockedByOwner)
	if (leafValue(base + ":RESALE_FLAG") == BOTCHATTYPE::ResaleKOLockedByOwner)
		o.set("owner_locked", true);
	return true;
}

/// Whether a node of an inventory is an item slot: those are numbered, the other nodes (SESSION, the TM_ team members
/// of the share) are not
bool isSlotName(const std::string &name)
{
	if (name.empty())
		return false;
	for (uint i = 0; i < name.size(); ++i)
		if (name[i] < '0' || name[i] > '9')
			return false;
	return true;
}

/// The list of the bag in an open window below group (the inventory's bag, as icons or as a list of text, whichever the
/// player chose), null when none is shown
IListSheetBase *findShownBagList(CInterfaceGroup *group)
{
	if (group == nullptr || !group->getActive())
		return nullptr;
	if (CDBGroupIconListBag *icons = dynamic_cast<CDBGroupIconListBag *>(group))
		if (icons->getInvType() == CInventoryManager::InvBag)
			return icons;
	if (CDBGroupListSheetBag *list = dynamic_cast<CDBGroupListSheetBag *>(group))
		if (list->getInvType() == CInventoryManager::InvBag)
			return list;
	const std::vector<CInterfaceGroup *> &groups = group->getGroups();
	for (uint i = 0; i < groups.size(); ++i)
	{
		IListSheetBase *found = findShownBagList(groups[i]);
		if (found != nullptr)
			return found;
	}
	return nullptr;
}

/// The bag list of the open windows, front to back, null when no window shows the bag
IListSheetBase *shownBagList()
{
	std::vector<CWidgetManager::SMasterGroup> &groups = CWidgetManager::getInstance()->getAllMasterGroup();
	for (uint m = 0; m < groups.size(); ++m)
	{
		if (groups[m].Group == nullptr || !groups[m].Group->getActive())
			continue;
		for (uint p = WIN_PRIORITY_MAX; p > 0; --p)
		{
			const std::list<CInterfaceGroup *> &list = groups[m].PrioritizedWindows[p - 1];
			for (std::list<CInterfaceGroup *>::const_reverse_iterator it = list.rbegin(); it != list.rend(); ++it)
			{
				IListSheetBase *found = findShownBagList(*it);
				if (found != nullptr)
					return found;
			}
		}
	}
	return nullptr;
}

/// Where the shown bag list shows a bag slot, into o: ui_id, its slot there (what ui.click and ui.drag take), or
/// not_shown, why the list does not show it (both bag windows leave out a worn item, the bag's filters leave it out)
void setBagSlotShown(CJsonValue &o, IListSheetBase *list, uint slot)
{
	// the windows show the client's copy of the bag (LOCAL:INVENTORY:BAG), slot for slot
	const std::string end = toString(":%u", slot);
	for (uint i = 0; i < list->getNbSheet(); ++i)
	{
		CDBCtrlSheet *sheet = list->getSheet(i);
		if (sheet == nullptr || sheet->getIndexInDB() != slot)
			continue;
		const std::string db = sheet->getSheet();
		if (db.size() < end.size() || db.compare(db.size() - end.size(), end.size(), end) != 0)
			continue;
		if (sheet->getActive())
			o.set("ui_id", sheet->getId());
		else if (sheet->getItemWeared())
			o.set("not_shown", "worn: the bag windows leave out a worn item (the equipment or the hands show it)");
		else
			o.set("not_shown", "the bag's filters (its item type buttons or search) leave it out");
		return;
	}
	o.set("not_shown", "the bag list has no slot for it");
}

void methodInventory(CCtrlCall &call)
{
	if (!requireInGame(call))
		return;
	std::string name = toUpperAscii(call.getArgs().get("inventory").getString("bag"));
	static const char *const s_Known[] = { "BAG", "EQUIP", "HAND", "PACK_ANIMAL0", "PACK_ANIMAL1", "PACK_ANIMAL2", "PACK_ANIMAL3", "ROOM", "TEMP", "SHARE", "GUILD",
		"EXCHANGE_GIVE", "EXCHANGE_RECEIVE" };
	bool known = false;
	for (uint i = 0; i < sizeof(s_Known) / sizeof(s_Known[0]); ++i)
		known = known || name == s_Known[i];
	if (!known)
	{
		call.fail("inventory is bag, equip, hand, pack_animal0 to 3, room, temp, share, guild, exchange_give or exchange_receive");
		return;
	}
	// the guild's is in the guild's bank, the others in the character's; the slots of an exchange are the client's copy
	// that its windows show
	std::string path;
	if (name == "GUILD")
		path = "SERVER:GUILD:INVENTORY";
	else if (name == "EXCHANGE_GIVE")
		path = "LOCAL:EXCHANGE:GIVE";
	else if (name == "EXCHANGE_RECEIVE")
		path = "LOCAL:EXCHANGE:RECEIVE";
	else
		path = "SERVER:INVENTORY:" + name;
	// the hands and the equipment hold where the item is in the bag, not the item
	bool inBag = name == "EQUIP" || name == "HAND";
	CCDBNodeBranch *branch = dynamic_cast<CCDBNodeBranch *>(CDBManager::getInstance()->getDB()->getNode(ICDBNode::CTextId(path), false));
	if (branch == nullptr)
	{
		call.fail("there is no " + path);
		return;
	}
	// the bag window, when one shows the bag: where it shows each item
	IListSheetBase *bagList = name == "BAG" ? shownBagList() : nullptr;
	CJsonValue items = CJsonValue::array();
	uint slots = 0;
	for (uint i = 0; i < branch->getNbNodes(); ++i)
	{
		ICDBNode *slot = branch->getNode((uint16)i);
		if (slot == nullptr || slot->isLeaf() || !isSlotName(*slot->getName()))
			continue;
		++slots;
		std::string base = path + ":" + *slot->getName();
		CJsonValue o = CJsonValue::object();
		o.set("slot", *slot->getName());
		if (inBag)
		{
			// 0 for nothing, otherwise the bag slot plus one
			sint64 index = leafValue(base + ":INDEX_IN_BAG");
			if (index <= 0)
				continue;
			uint place = 0;
			fromString(*slot->getName(), place);
			if (name == "HAND")
				o.set("place", place == 0 ? "right" : "left");
			else if (place < SLOT_EQUIPMENT::NB_SLOT_EQUIPMENT)
				o.set("place", toLowerAscii(SLOT_EQUIPMENT::toString((SLOT_EQUIPMENT::TSlotEquipment)place)));
			o.set("bag_slot", index - 1);
			// the bag slot can be empty while the bag is on its way
			itemJson(toString("SERVER:INVENTORY:BAG:%u", (uint)(index - 1)), o);
		}
		else if (!itemJson(base, o))
		{
			continue;
		}
		if (name == "BAG")
		{
			uint bagSlot = 0;
			fromString(*slot->getName(), bagSlot);
			// worn as the equipment or the hands show it (both bag windows leave the item out then)
			if (getInventory().isBagItemWeared((sint32)bagSlot))
				o.set("worn", true);
			if (bagList != nullptr)
				setBagSlotShown(o, bagList, bagSlot);
		}
		items.push(o);
	}
	CJsonValue r = CJsonValue::object();
	r.set("inventory", toLowerAscii(name));
	r.set("slots", slots);
	r.set("items", items);
	if (name == "BAG")
		r.set("shown_in", bagList != nullptr ? CJsonValue(bagList->getId()) : CJsonValue());
	// the trade with another player, as its window shows it
	CJsonValue exchange = CJsonValue::object();
	if ((name == "EXCHANGE_GIVE" || name == "EXCHANGE_RECEIVE") && exchangeJson(exchange))
		r.set("exchange", exchange);
	r.set("database", path + (inBag ? ":<slot>:INDEX_IN_BAG, the bag slot plus one (0: nothing); ui.drag moves items between the slots of the windows" : ":<slot>; ui.drag moves items between the slots of the windows"));
	call.reply(r);
}

/// The missions of a journal (the character's SERVER:MISSIONS, the group's SERVER:GROUP:MISSIONS) into list, with the
/// journal index the CSR commands take: firstIndex and on
void listMissions(const char *journal, uint firstIndex, const char *journalName, CJsonValue &list, bool &allArrived, bool &countsShown)
{
	for (uint i = 0; i < 64; ++i)
	{
		std::string base = toString("%s:%u", journal, i);
		if (leaf(base + ":TITLE") == nullptr)
			break;
		uint32 titleId = (uint32)leafValue(base + ":TITLE");
		if (titleId == 0)
			continue;
		bool arrived;
		CJsonValue m = CJsonValue::object();
		m.set("index", firstIndex + i);
		m.set("journal", journalName);
		m.set("title", dynString(titleId, arrived));
		allArrived = allArrived && arrived;
		// 0 under way, 1 succeeded, 2 failed
		sint64 finished = leafValue(base + ":FINISHED");
		m.set("finished", finished);
		m.set("state", finished == 0 ? "under_way" : (finished == 1 ? "succeeded" : (finished == 2 ? "failed" : "unknown")));
		uint32 detailId = (uint32)leafValue(base + ":DETAIL_TEXT");
		if (detailId != 0)
		{
			m.set("detail", dynString(detailId, arrived));
			allArrived = allArrived && arrived;
		}
		CJsonValue goals = CJsonValue::array();
		for (uint g = 0; g < 32; ++g)
		{
			std::string goal = toString("%s:GOALS:%u", base.c_str(), g);
			if (leaf(goal + ":TEXT") == nullptr)
				break;
			uint32 textId = (uint32)leafValue(goal + ":TEXT");
			if (textId == 0)
				continue;
			CJsonValue o = CJsonValue::object();
			std::string text = dynString(textId, arrived);
			allArrived = allArrived && arrived;
			// a count in the text of a goal under way: the note says how the journal shows its progress
			if (finished == 0 && text.find_first_of("0123456789") != std::string::npos)
				countsShown = true;
			o.set("text", text);
			// the NPC whose icon the goal shows, none when 0
			sint64 npcAlias = leafValue(goal + ":NPC_ALIAS");
			if (npcAlias != 0)
				o.set("npc_alias", npcAlias);
			goals.push(o);
		}
		m.set("goals", goals);
		CJsonValue targets = CJsonValue::array();
		for (uint t = 0; t < 8; ++t)
		{
			std::string target = toString("%s:TARGET%u", base.c_str(), t);
			if (leaf(target + ":TITLE") == nullptr)
				break;
			uint32 targetTitle = (uint32)leafValue(target + ":TITLE");
			if (targetTitle == 0)
				continue;
			CJsonValue o = CJsonValue::object();
			o.set("title", dynString(targetTitle, arrived));
			allArrived = allArrived && arrived;
			o.set("x", leafMetres(target + ":X"));
			o.set("y", leafMetres(target + ":Y"));
			targets.push(o);
		}
		if (targets.size() > 0)
			m.set("compass_targets", targets);
		list.push(m);
	}
}

void methodMissions(CCtrlCall &call)
{
	if (!requireInGame(call))
		return;
	CJsonValue list = CJsonValue::array();
	bool allArrived = true;
	bool countsShown = false;
	// the group's journal, the team's missions and then the guild's, comes after the character's 15 entries (commands.cpp
	// setMission, CAdminProperties::getMission)
	listMissions("SERVER:MISSIONS", 0, "character", list, allArrived, countsShown);
	listMissions("SERVER:GROUP:MISSIONS", 15, "group", list, allArrived, countsShown);
	CJsonValue r = CJsonValue::object();
	r.set("missions", list);
	// a finished mission keeps its place in the journal until it is removed, and a full journal takes no new mission
	uint used = 0;
	CJsonValue finished = CJsonValue::array();
	for (uint i = 0; i < list.size(); ++i)
	{
		const CJsonValue &m = list.at(i);
		if (m.get("journal").getString() != "character")
			continue;
		++used;
		if (m.get("finished").getInt() != 0)
			finished.push(m.get("index"));
	}
	CJsonValue journal = CJsonValue::object();
	journal.set("used", used);
	journal.set("of", 15);
	journal.set("finished", finished);
	r.set("character_journal", journal);
	std::string note = "index is the journal index the CSR commands take (failMission, progressMission): 0 to 14 the character's, 15 and on the group's (the team's missions, then the guild's)";
	if (finished.size() > 0)
		note += toString(". %u finished mission%s still take%s a journal place: remove one with ah.run mission_abandon and its index as params (the journal's [Finished] button does the same)%s",
		    finished.size(), finished.size() > 1 ? "s" : "", finished.size() > 1 ? "" : "s", used >= 15 ? "; the journal is full and takes no new mission until then" : "");
	// the journal has no count of its own: the server writes the text of a goal again as its count goes down (database.xml
	// SERVER:MISSIONS:<n>:GOALS:<g> holds only TEXT and NPC_ALIAS)
	if (countsShown)
		note += ". The count in the text of a goal under way (how many to kill, craft, forage, bring) is what is left, as the journal shows it: the server writes "
		        "the text again each time one counts. When the count does not go down, the journal shows no progress of that goal";
	r.set("note", note);
	if (!allArrived)
		r.set("strings_arrived", false);
	call.reply(r);
}

// *** talking to NPCs ***
//
// npc.options and npc.choose do what a player's right-click on an NPC and a choice do. The target is the click's
// selection; the options are the lines the game context menu shows for it, under the conditions CGameContextMenu
// shows them, then what the mission accept window, the NPC's bubble and the open bot chat page offer; a choice runs
// what that line, button, list sheet or bubble link runs, with the same caller, and waits for what the server answers.

const char *const s_ContextMenu = "ui:interface:game_context_menu";
const char *const s_MissionsWindow = "ui:interface:bot_chat_missions";
const char *const s_AcceptMissionWindow = "ui:interface:bot_chat_accept_mission";
const char *const s_GiftWindow = "ui:interface:bot_chat_player_gift";
const char *const s_DynBubblePrefix = "ui:interface:in_scene_dyn_bubble_";
// the bubbles of the server's dyn chats are numbered from 0, a new one taking the lowest number free
const uint s_MaxDynBubbles = 32;
// ms: how long a method waits for the server to answer the target
const TTime s_NpcSyncWait = 5000;
// seconds: how long the methods wait by default, and at most
const double s_NpcDefaultWait = 5.0;
const double s_NpcMaxWait = 30.0;
// ms: once the game answered a choice, how much longer for what comes with it (the strings, the rest of a list)
const TTime s_NpcSettle = 300;
// ms: a shop's list is complete once it stopped growing this long, as the server does not say when it ends
const TTime s_NpcListSettle = 600;
// ms: how much longer an answer with a shop's list waits at most for the trade window's own look to say the list is there
const TTime s_NpcListAttentionWait = 500;
// the missions and the items of a page an answer lists at most, the lines said during a wait it keeps, and the
// windows that opened it names
const uint s_NpcMaxListed = 40;
const uint s_NpcMaxSaid = 30;
const uint s_NpcMaxOpened = 5;
// metres: a jump of the character after a choice that no run makes, a teleport
const double s_NpcTeleportJump = 100.0;

double round2(double v)
{
	return floor(v * 100.0 + 0.5) / 100.0;
}

/// A text of the interface without the tags it reads: the page breaks of a bubble ({break}, as line breaks), the
/// markers {ros_exit} and {no_bubble}, and the colours and tooltips of a formatted text (@{...})
std::string plainText(const std::string &text)
{
	std::string s = strFindReplaceAll(text, std::string("{break}"), std::string("\n"));
	s = strFindReplaceAll(s, std::string("{ros_exit}"), std::string());
	s = strFindReplaceAll(s, std::string("{no_bubble}"), std::string());
	std::string out;
	out.reserve(s.size());
	for (std::string::size_type i = 0; i < s.size(); ++i)
	{
		if (s[i] == '@' && i + 1 < s.size() && s[i + 1] == '{')
		{
			std::string::size_type end = s.find('}', i);
			if (end != std::string::npos)
			{
				i = end;
				continue;
			}
		}
		out += s[i];
	}
	return trim(out);
}

/// A dynamic string of the server as plain text; allArrived false while it is on its way
std::string serverText(uint32 id, bool &allArrived)
{
	bool arrived;
	std::string text = dynString(id, arrived);
	allArrived = allArrived && arrived;
	return plainText(text);
}

/// The leaves of the numbered entries of a database branch (LOCAL:TRADING:<i>:SHEET...), found once, as the polls read
/// such a list at every frame. The branch is followed by a CRefPtr: a database made again is read again.
class CEntryLeaves
{
public:
	CEntryLeaves(const char *branch, const char *const *names, uint count)
	    : m_Path(branch)
	    , m_Names(names, names + count)
	{
	}

	/// The entries from 0 on, each with its leaves in the order of the names (null for a name the entry lacks)
	const std::vector<std::vector<CCDBNodeLeaf *> > &get()
	{
		CCDBNodeBranch *branch = CDBManager::getInstance()->getDbBranch(m_Path);
		if (branch != nullptr && (CCDBNodeBranch *)m_Branch == branch)
			return m_Entries;
		m_Branch = branch;
		m_Entries.clear();
		if (branch == nullptr)
			return m_Entries;
		for (uint i = 0;; ++i)
		{
			ICDBNode *entry = branch->getNode(ICDBNode::CTextId(toString(i)), false);
			if (entry == nullptr)
				break;
			m_Entries.push_back(std::vector<CCDBNodeLeaf *>());
			for (uint n = 0; n < m_Names.size(); ++n)
				m_Entries.back().push_back(dynamic_cast<CCDBNodeLeaf *>(entry->getNode(ICDBNode::CTextId(m_Names[n]), false)));
		}
		return m_Entries;
	}

private:
	std::string m_Path;
	std::vector<std::string> m_Names;
	CRefPtr<CCDBNodeBranch> m_Branch;
	std::vector<std::vector<CCDBNodeLeaf *> > m_Entries;
};

/// The value of a leaf of CEntryLeaves, 0 for a leaf the entry lacks
sint64 entryValue(const std::vector<CCDBNodeLeaf *> &entry, uint name)
{
	return name < entry.size() && entry[name] != nullptr ? entry[name]->getValue64() : 0;
}

/// The title of a window as it shows
std::string windowTitle(CGroupContainer *container)
{
	const std::string viewId = container->getId() + (container->isOpen() ? ":titopen" : ":titclose");
	const CViewText *view = dynamic_cast<const CViewText *>(container->getElement(viewId));
	if (view != nullptr && !view->getText().empty())
		return view->getText();
	const std::string title = container->getTitle();
	if (container->isLocalize() && startsWith(title, "ui"))
		return CI18N::get(title);
	return view != nullptr ? std::string() : title;
}

/// The text a button shows, or what it is called here when it shows none
std::string buttonText(CCtrlBaseButton *button, const char *otherwise)
{
	const CCtrlTextButton *text = dynamic_cast<const CCtrlTextButton *>(button);
	std::string shown = text != nullptr ? text->getText() : std::string();
	return shown.empty() ? std::string(otherwise) : shown;
}

/// The horizontal distance between the character and an entity, from centre to centre as the game measures it for talking
double flatDistance(CEntityCL *e)
{
	CVectorD d = e->pos() - UserEntity->pos();
	d.z = 0;
	return d.norm();
}

/// Whether the server answered the client's counted actions, the last target among them: the context menu's data is the
/// target's then, as the menu's copy of it waits for the same (CServerToLocalAutoCopy)
bool contextMenuSynced()
{
	return ClientCfg.Local || CInterfaceManager::getInstance()->localActionCounterSynchronizedWith(leaf("SERVER:TARGET:CONTEXT_MENU:COUNTER"));
}

/// Whether the server sent the last page of a list of the bot chat (SERVER:CHOOSE_MISSIONS, SERVER:TRADING) for the
/// current session
bool listComplete(const char *branch)
{
	CCDBNodeLeaf *session = leaf(std::string(branch) + ":SESSION");
	CCDBNodeLeaf *hasNext = leaf(std::string(branch) + ":HAS_NEXT");
	return session != nullptr && hasNext != nullptr && (uint16)session->getValue32() == CBotChatManager::getInstance()->getSessionID() && !hasNext->getValueBool();
}

/// The button below a group whose left click runs that action handler, or null
CCtrlBaseButton *findButton(CInterfaceGroup *group, const std::string &handler)
{
	if (group == nullptr)
		return nullptr;
	const std::vector<CCtrlBase *> &ctrls = group->getControls();
	for (uint i = 0; i < ctrls.size(); ++i)
	{
		CCtrlBaseButton *button = dynamic_cast<CCtrlBaseButton *>(ctrls[i]);
		if (button != nullptr && button->getActionOnLeftClick() != nullptr && CAHManager::getInstance()->getAHName(button->getActionOnLeftClick()) == handler)
			return button;
	}
	const std::vector<CInterfaceGroup *> &groups = group->getGroups();
	for (uint i = 0; i < groups.size(); ++i)
	{
		CCtrlBaseButton *button = findButton(groups[i], handler);
		if (button != nullptr)
			return button;
	}
	return nullptr;
}

/// The windows shown now, but those in the world space (the labels and bubbles over the entities)
void shownWindows(std::set<std::string> &out)
{
	std::vector<CWidgetManager::SMasterGroup> &masters = CWidgetManager::getInstance()->getAllMasterGroup();
	for (uint m = 0; m < masters.size(); ++m)
	{
		if (masters[m].Group == nullptr || !masters[m].Group->getActive())
			continue;
		for (uint p = WIN_PRIORITY_WORLD_SPACE + 1; p < WIN_PRIORITY_MAX; ++p)
		{
			const std::list<CInterfaceGroup *> &list = masters[m].PrioritizedWindows[p];
			for (std::list<CInterfaceGroup *>::const_iterator it = list.begin(); it != list.end(); ++it)
				if ((*it)->getActive())
					out.insert((*it)->getId());
		}
	}
}

/// An option of a talk with an NPC, as npc.options lists it and npc.choose runs it
struct CNpcOption
{
	std::string Id;
	std::string Kind;
	std::string Text;
	// shown grayed or frozen: the game does not run it
	bool Grayed;
	// what it runs: the left click of a button or of a list sheet, otherwise an action handler with its params (a line
	// of the context menu runs its own, without a caller)
	CCtrlBaseButton *Button;
	CDBCtrlSheet *Sheet;
	std::string Handler;
	std::string Params;
	// whether the server answers it: a close or a refusal is over at once
	bool Answered;
	// metres: the distance within which the menu offers it, 0 at any distance
	double Range;
	CJsonValue Extra;

	CNpcOption(const std::string &id, const std::string &kind, const std::string &text)
	    : Id(id)
	    , Kind(kind)
	    , Text(text)
	    , Grayed(false)
	    , Button(nullptr)
	    , Sheet(nullptr)
	    , Answered(true)
	    , Range(0)
	    , Extra(CJsonValue::object())
	{
	}

	CJsonValue json() const
	{
		CJsonValue o = CJsonValue::object();
		o.set("option", Id);
		o.set("kind", Kind);
		o.set("text", Text);
		if (Grayed)
			o.set("grayed", true);
		for (uint i = 0; i < Extra.members().size(); ++i)
			o.set(Extra.members()[i].first, Extra.members()[i].second);
		return o;
	}
};

/// The talk with an NPC as the game shows it now; the pointers of the options hold for the frame it was built in
struct CNpcState
{
	std::vector<CNpcOption> Options;
	// the talk lines the menu leaves out only because the NPC is too far
	std::vector<CNpcOption> OutOfRange;
	// every text arrived; every list of the open page arrived
	bool Arrived;
	bool Complete;
	// the open page's list may still grow (a shop's), and how many entries it has
	bool Growing;
	uint Listed;
	CJsonValue Json;

	CNpcState()
	    : Arrived(true)
	    , Complete(true)
	    , Growing(false)
	    , Listed(0)
	    , Json(CJsonValue::object())
	{
	}
};

/// The option of a line of the game context menu, with the action handler and params the line runs; false when the
/// interface's menu has no such line, which the player cannot choose either
bool menuOption(CGroupSubMenu *root, const std::string &line, const char *kind, const std::string &text, std::vector<CNpcOption> &into)
{
	sint index = root->getLineFromId(line);
	if (index < 0)
		return false;
	std::string shown = text;
	if (shown.empty())
	{
		// the text of the line, translated when the menu was read
		const CViewText *view = dynamic_cast<const CViewText *>(findElement(std::string(s_ContextMenu) + ":" + line));
		shown = view != nullptr ? view->getText() : line;
	}
	CNpcOption o(line, kind, shown);
	o.Handler = root->getActionHandler((uint)index);
	o.Params = root->getActionHandlerParam((uint)index);
	into.push_back(o);
	return true;
}

struct CTalkLine
{
	BOTCHATTYPE::TBotChatFlags Flag;
	const char *Line;
	const char *Kind;
};

// The talk lines of the context menu, in its order, with the program flag that shows each
// (CGameContextMenu::updateContextMenuTalkEntries). The outpost building's has its own distance; the news line runs
// context_talk, which talks to players only; the menu no longer shows the building lines nor the dynamic missions.
const CTalkLine s_TalkLines[] = {
	{ BOTCHATTYPE::TradeItemFlag, "trade_item", "trade" },
	{ BOTCHATTYPE::TradePactFlag, "trade_pact", "trainer" },
	{ BOTCHATTYPE::TradePhraseFlag, "trade_phrase", "trainer" },
	{ BOTCHATTYPE::TradeTeleportFlag, "trade_teleport", "teleport" },
	{ BOTCHATTYPE::TradeFactionFlag, "trade_faction", "faction_trade" },
	{ BOTCHATTYPE::TradeCosmeticFlag, "trade_cosmetic", "cosmetic_trade" },
	{ BOTCHATTYPE::TradeBuildingOptions, "trade_guild_options", "guild_options" },
	{ BOTCHATTYPE::GuildRoleMaster, "trade_guild_role_master", "guild_role_master" },
	{ BOTCHATTYPE::ChooseMissionFlag, "choose_mission", "missions" },
	{ BOTCHATTYPE::CreateGuildFlag, "create_guild", "guild_creation" },
	{ BOTCHATTYPE::AskGuildDutyFlag, "choose_zc_charge", "duty" },
	{ BOTCHATTYPE::CancelGuildDutyFlag, "cancel_zc_charge", "cancel_duty" },
};

/// The lines the game context menu shows for the target NPC, as CGameContextMenu::update shows them
void addMenuOptions(CEntityCL *e, CNpcState &state)
{
	CGroupMenu *menu = dynamic_cast<CGroupMenu *>(findElement(s_ContextMenu));
	CGroupSubMenu *root = menu != nullptr ? menu->getRootMenu() : nullptr;
	if (root == nullptr)
	{
		state.Json.set("menu", std::string("this interface has no ") + s_ContextMenu + ": the options of the menu are not listed");
		return;
	}
	// the programs the server gave the target, none while the Ring's animator plays (filterAvailablePrograms)
	const uint32 programs = R2::getEditor().isDMing() ? 0 : (uint32)leafValue("LOCAL:TARGET:CONTEXT_MENU:PROGRAMMES");
	CVectorD d = e->pos() - UserEntity->pos();
	const double distanceSquare = d.x * d.x + d.y * d.y;
	// the talk lines show for an NPC one can talk to, but not while fighting or riding nor during a bot chat page
	std::string blocked;
	if (UserEntity->isFighting())
		blocked = "the character is fighting";
	else if (UserEntity->isRiding())
		blocked = "the character is riding";
	else if (!e->properties().talkableTo())
		blocked = "the game does not let the character talk to it";
	else if (CBotChatManager::getInstance()->getCurrPage() != nullptr)
		blocked = "a bot chat page is open: its close option ends it";
	bool hidden = false;
	for (uint i = 0; i < sizeof(s_TalkLines) / sizeof(s_TalkLines[0]); ++i)
	{
		if ((programs & (1 << s_TalkLines[i].Flag)) == 0)
			continue;
		if (!blocked.empty())
		{
			hidden = true;
			continue;
		}
		std::vector<CNpcOption> &into = distanceSquare <= MaxTalkingDistSquare ? state.Options : state.OutOfRange;
		if (!menuOption(root, s_TalkLines[i].Line, s_TalkLines[i].Kind, std::string(), into))
			continue;
		into.back().Range = sqrt((double)MaxTalkingDistSquare);
		// the menu grays the guild creation for a character in a guild
		if (s_TalkLines[i].Flag == BOTCHATTYPE::CreateGuildFlag && CGuildManager::getInstance()->isInGuild())
		{
			into.back().Grayed = true;
			into.back().Extra.set("why", "the character is in a guild already");
		}
	}
	// the outpost building's line within its own distance
	if ((programs & (1 << BOTCHATTYPE::TradeOutpostBuilding)) != 0)
	{
		std::vector<CNpcOption> &into = distanceSquare <= MaxTalkingOutpostBuildingDistSquare ? state.Options : state.OutOfRange;
		if (!blocked.empty())
			hidden = true;
		else if (menuOption(root, "trade_outpost_building", "outpost_building", std::string(), into))
			into.back().Range = sqrt((double)MaxTalkingOutpostBuildingDistSquare);
	}
	if (hidden)
		state.Json.set("talk", "not offered now: " + blocked);
	// the mission options show whatever the distance, but not while riding
	if (!UserEntity->isRiding())
	{
		for (uint k = 0; k < NUM_MISSION_OPTIONS; ++k)
		{
			const uint32 title = (uint32)leafValue(toString("LOCAL:TARGET:CONTEXT_MENU:MISSIONS_OPTIONS:%u:TITLE", k));
			if (title == 0)
				continue;
			// the give step: the option opens the window where the items asked for are given
			if (menuOption(root, toString("mo%u", k), "mission_option", serverText(title, state.Arrived), state.Options)
			    && leafValue(toString("LOCAL:TARGET:CONTEXT_MENU:MISSIONS_OPTIONS:%u:PLAYER_GIFT_NEEDED", k)) != 0)
				state.Options.back().Extra.set("give", true);
		}
	}
	if ((programs & (1 << BOTCHATTYPE::WebPageFlag)) != 0)
	{
		const uint32 title = (uint32)leafValue("LOCAL:TARGET:CONTEXT_MENU:WEB_PAGE_TITLE");
		if (title != 0)
			menuOption(root, "web_page", "web_page", serverText(title, state.Arrived), state.Options);
	}
	if ((programs & (1 << BOTCHATTYPE::OutpostFlag)) != 0)
	{
		CSheetId outpost((uint32)leafValue("LOCAL:TARGET:CONTEXT_MENU:OUTPOST"));
		const CEntitySheet *sheet = SheetMngr.get(outpost);
		if (sheet != nullptr && sheet->Type == CEntitySheet::OUTPOST)
		{
			const char *name = STRING_MANAGER::CStringManagerClient::getOutpostLocalizedName(outpost);
			menuOption(root, "outpost_state", "outpost", name != nullptr ? std::string(name) : outpost.toString(), state.Options);
		}
	}
	for (uint k = 0; k < BOTCHATTYPE::MaxR2MissionEntryDatabase; ++k)
	{
		const uint32 title = (uint32)leafValue(toString("LOCAL:TARGET:CONTEXT_MENU:MISSION_RING:%u:TITLE", k));
		if (title != 0)
			menuOption(root, toString("mr%u", k), "ring_mission", serverText(title, state.Arrived), state.Options);
	}
	if ((programs & (1 << BOTCHATTYPE::Totem)) != 0)
		menuOption(root, "build_totem", "spire", std::string(), state.Options);
}

/// The window that asks to accept a mission chosen in a list: its title and text, accept and refuse
void addAcceptMission(CNpcState &state)
{
	CGroupContainer *window = dynamic_cast<CGroupContainer *>(findElement(s_AcceptMissionWindow));
	if (window == nullptr || !window->getActive())
		return;
	CJsonValue a = CJsonValue::object();
	a.set("window", s_AcceptMissionWindow);
	const CViewTextID *title = dynamic_cast<const CViewTextID *>(window->getView("text_title_id"));
	if (title != nullptr)
		a.set("title", serverText(title->getTextId(), state.Arrived));
	const CViewTextID *text = dynamic_cast<const CViewTextID *>(window->getView("text_id"));
	if (text != nullptr)
		a.set("text", serverText(text->getTextId(), state.Arrived));
	CCtrlBaseButton *accept = findButton(window, "accept_mission");
	if (accept == nullptr)
	{
		a.set("error", "the window has no button that runs accept_mission");
		state.Json.set("accept", a);
		return;
	}
	CNpcOption o("accept", "accept", buttonText(accept, "accept"));
	o.Button = accept;
	state.Options.push_back(o);
	// the refusal is the other button of the pair
	CInterfaceGroup *pair = accept->getParent();
	CCtrlBaseButton *refuse = pair != nullptr ? dynamic_cast<CCtrlBaseButton *>(pair->getCtrl("cancel")) : nullptr;
	if (refuse != nullptr)
	{
		CNpcOption r("refuse", "refuse", buttonText(refuse, "refuse"));
		r.Button = refuse;
		r.Answered = false;
		state.Options.push_back(r);
	}
	state.Json.set("accept", a);
}

/// The text of the page a bubble shows
std::string bubblePage(CGroupInSceneBubble *bubble, const std::string &window)
{
	const CViewText *view = dynamic_cast<const CViewText *>(bubble->getElement(window + "text"));
	return view != nullptr ? plainText(view->getText()) : std::string();
}

/// Whether a bubble shows the text of its last opening: the text goes into it once it arrived, and a bubble the server
/// opens again keeps its former text, with its options hidden, until then (CGroupInSceneBubbleManager::dynChatOpen, then
/// update, which shows the options on the last page)
bool bubbleTextArrived(CGroupInSceneBubble *bubble, const std::string &window)
{
	if (bubblePage(bubble, window).empty())
		return false;
	if (!bubble->isOnLastPage())
		return true;
	for (uint j = 0; j < 8; ++j)
	{
		const CViewTextID *view = dynamic_cast<const CViewTextID *>(bubble->getElement(window + toString("opt%u", j)));
		if (view != nullptr && view->getTextId() != 0 && !view->getActive())
			return false;
	}
	return true;
}

/// The NPC's bubble of the server's dyn chat: its text, read to the last page as its next button turns them when read
/// is true, and its options, which its links run
void addBubble(CEntityCL *e, bool read, CNpcState &state)
{
	for (uint i = 0; i < s_MaxDynBubbles; ++i)
	{
		const std::string id = s_DynBubblePrefix + toString(i);
		CGroupInSceneBubble *bubble = dynamic_cast<CGroupInSceneBubble *>(findElement(id));
		if (bubble == nullptr || InSceneBubbleManager.dynChatGetBotUID(i) != (uint32)e->dataSetId())
			continue;
		CJsonValue b = CJsonValue::object();
		b.set("window", id);
		// the bubble shows while its NPC is in the camera's view (CCharacterCL::updateClipped hides it), but its links run
		// all the same
		const std::string window = id + ":header_opened:window:";
		if (!bubbleTextArrived(bubble, window))
		{
			state.Arrived = false;
			b.set("text_arrived", false);
			state.Json.set("bubble", b);
			return;
		}
		if (!bubble->getActive())
			b.set("on_screen", false);
		std::string text = bubblePage(bubble, window);
		for (uint page = 0; read && !bubble->isOnLastPage() && page < 64; ++page)
		{
			InSceneBubbleManager.dynChatNext(i);
			text += "\n" + bubblePage(bubble, window);
		}
		b.set("text", text);
		if (!bubble->isOnLastPage())
			b.set("more_pages", true);
		for (uint j = 0; j < 8; ++j)
		{
			const CViewTextID *view = dynamic_cast<const CViewTextID *>(bubble->getElement(window + toString("opt%u", j)));
			if (view == nullptr || view->getTextId() == 0)
				continue;
			CNpcOption o(toString("bubble%u", j), "bubble", serverText(view->getTextId(), state.Arrived));
			o.Button = dynamic_cast<CCtrlBaseButton *>(bubble->getElement(window + toString("optb%u", j)));
			if (o.Button == nullptr)
			{
				o.Grayed = true;
				o.Extra.set("why", "the bubble has no link for it");
			}
			state.Options.push_back(o);
		}
		state.Json.set("bubble", b);
		return;
	}
}

/// What the bubble of the NPC shows, to see it change: its number, whether its text arrived, the texts of its options
std::string bubbleSignature(CEntityCL *e)
{
	for (uint i = 0; i < s_MaxDynBubbles; ++i)
	{
		const std::string id = s_DynBubblePrefix + toString(i);
		CGroupInSceneBubble *bubble = dynamic_cast<CGroupInSceneBubble *>(findElement(id));
		if (bubble == nullptr || InSceneBubbleManager.dynChatGetBotUID(i) != (uint32)e->dataSetId())
			continue;
		const std::string window = id + ":header_opened:window:";
		std::string s = toString("%u:%d", i, bubbleTextArrived(bubble, window) ? 1 : 0);
		for (uint j = 0; j < 8; ++j)
		{
			const CViewTextID *view = dynamic_cast<const CViewTextID *>(bubble->getElement(window + toString("opt%u", j)));
			s += toString(":%u", view != nullptr ? view->getTextId() : 0);
		}
		return s;
	}
	return std::string();
}

// the leaves of an entry of LOCAL:TRADING the answers read, in the order of CEntryLeaves
const char *const s_TradeLeaves[] = { "SHEET", "QUALITY", "PRICE", "FACTION_POINT_PRICE", "NAMEID", "SLOT_TYPE" };
enum
{
	TradeSheet,
	TradeQuality,
	TradePrice,
	TradeFactionPoints,
	TradeNameId,
	TradeSlotType
};

/// The name of an item, phrase or skill of a list of the bot chat (an entry of LOCAL:TRADING)
std::string tradeName(const std::vector<CCDBNodeLeaf *> &entry, uint32 sheet, bool &allArrived)
{
	const uint32 nameId = (uint32)entryValue(entry, TradeNameId);
	if (nameId != 0)
		return serverText(nameId, allArrived);
	const char *name = nullptr;
	if (entryValue(entry, TradeSlotType) == TRADE_SLOT_TYPE::Skill)
	{
		name = STRING_MANAGER::CStringManagerClient::getSkillLocalizedName((SKILLS::ESkills)sheet);
	}
	else
	{
		CSheetId id(sheet);
		const CEntitySheet *s = SheetMngr.get(id);
		if (s != nullptr && s->Type == CEntitySheet::SBRICK)
			name = STRING_MANAGER::CStringManagerClient::getSBrickLocalizedName(id);
		else if (s != nullptr && s->Type == CEntitySheet::SPHRASE)
			name = STRING_MANAGER::CStringManagerClient::getSPhraseLocalizedName(id);
		else
			name = STRING_MANAGER::CStringManagerClient::getItemLocalizedName(id);
		if (name == nullptr || *name == 0)
			return id.toString();
	}
	return name != nullptr ? std::string(name) : toString("skill %u", sheet);
}

/// The missions of the choose mission page, which it shows as the server sends them
void addMissionList(CNpcState &state, CJsonValue &page)
{
	const uint32 intro = (uint32)leafValue("SERVER:BOTCHAT:CHOOSE_MISSION");
	if (intro != 0)
		page.set("intro", serverText(intro, state.Arrived));
	CInterfaceGroup *window = dynamic_cast<CInterfaceGroup *>(findElement(s_MissionsWindow));
	CDBGroupListSheetText *list = window != nullptr ? dynamic_cast<CDBGroupListSheetText *>(window->getGroup("missions")) : nullptr;
	if (list == nullptr)
	{
		page.set("missions", std::string("this interface has no list 'missions' in ") + s_MissionsWindow);
		return;
	}
	// game_share/mission_desc.h TPreReqState
	static const char *const s_PreReq[] = { "available", "already_done", "requirements_not_met", "running" };
	uint total = 0;
	uint listed = 0;
	for (uint i = 0; i < list->getNbSheet(); ++i)
	{
		CDBCtrlSheet *sheet = list->getSheet(i);
		if (sheet == nullptr || sheet->getSheetId() == 0)
			continue;
		++total;
		if (listed >= s_NpcMaxListed)
			continue;
		++listed;
		CNpcOption o(toString("mission%u", i), "mission", serverText((uint32)leafValue(toString("LOCAL:CHOOSE_MISSIONS:%u:TEXT", i)), state.Arrived));
		// the list grays a mission whose requirements are not met; a click on it does nothing
		o.Grayed = sheet->getGrayed();
		const uint prereq = (uint)leafValue(toString("LOCAL:CHOOSE_MISSIONS:%u:PREREQ_STATE", i));
		if (prereq < sizeof(s_PreReq) / sizeof(s_PreReq[0]))
			o.Extra.set("state", s_PreReq[prereq]);
		o.Sheet = sheet;
		state.Options.push_back(o);
	}
	page.set("missions", total);
	if (listed < total)
		page.set("listed", listed);
	if (!listComplete("SERVER:CHOOSE_MISSIONS"))
	{
		state.Complete = false;
		page.set("loading", true);
	}
}

/// Whether a group of a window is shown, looked up as CBotChatPageTrade::begin looks it up
bool groupShown(CInterfaceGroup *window, const char *id)
{
	const CInterfaceGroup *group = window->getGroup(id);
	return group != nullptr && group->getActive();
}

/// What a trade window's prices are paid in, as the groups it shows say: CBotChatPageTrade::begin shows those of its
/// buy mean (money, fp, sp, money_guild_xp, guild_money_guild_xp)
std::string tradeCurrency(CInterfaceGroup *window)
{
	if (window == nullptr)
		return std::string();
	if (groupShown(window, "sp"))
		return "skill points of the category the trainer teaches (skills.list gives them)";
	if (groupShown(window, "fp"))
		return "dappers, and faction points where faction_points is given";
	if (groupShown(window, "money_guild_xp"))
		return groupShown(window, "money_guild_xp:money") ? "dappers and guild XP" : "guild XP";
	if (groupShown(window, "guild_money_guild_xp"))
	{
		const CViewBase *xp = window->getView("guild_money_guild_xp:xp_text");
		return xp != nullptr && xp->getActive() ? "guild money and guild XP" : "guild money";
	}
	if (groupShown(window, "money"))
		return "dappers";
	return std::string();
}

/// What a shop or a trainer sells, in brief, as the server sends it
void addTradeList(CNpcState &state, CJsonValue &page, CInterfaceGroup *window)
{
	static CEntryLeaves s_Trading("LOCAL:TRADING", s_TradeLeaves, sizeof(s_TradeLeaves) / sizeof(s_TradeLeaves[0]));
	const std::vector<std::vector<CCDBNodeLeaf *> > &entries = s_Trading.get();
	CJsonValue items = CJsonValue::array();
	uint total = 0;
	// faction points are a price where the window shows them, as the leaf may hold an earlier list's otherwise
	const bool factionPrices = window != nullptr && groupShown(window, "fp");
	for (uint i = 0; i < entries.size(); ++i)
	{
		const uint32 sheet = (uint32)entryValue(entries[i], TradeSheet);
		if (sheet == 0)
			continue;
		++total;
		if (items.size() >= s_NpcMaxListed)
			continue;
		CJsonValue o = CJsonValue::object();
		o.set("name", tradeName(entries[i], sheet, state.Arrived));
		// an item's quality: the pages of phrases and skills leave QUALITY as an earlier list left it (CHugeListObs::start
		// clears SHEET and SLOT_TYPE only)
		const CEntitySheet *entitySheet = SheetMngr.get(CSheetId(sheet));
		const bool item = entryValue(entries[i], TradeSlotType) != TRADE_SLOT_TYPE::Skill && entitySheet != nullptr && entitySheet->Type == CEntitySheet::ITEM;
		const sint64 quality = entryValue(entries[i], TradeQuality);
		if (item && quality > 0)
			o.set("quality", quality);
		o.set("price", entryValue(entries[i], TradePrice));
		const sint64 factionPoints = entryValue(entries[i], TradeFactionPoints);
		if (factionPrices && factionPoints > 0)
			o.set("faction_points", factionPoints);
		items.push(o);
	}
	page.set("items_total", total);
	const std::string currency = tradeCurrency(window);
	if (!currency.empty())
		page.set("price_in", currency);
	page.set("items", items);
	// the server marks every page of a shop as having a next one (CCharacterShoppingList::fillTradePage): the list is
	// there once the server answered this session and it stopped growing. A mission option chosen meanwhile starts
	// another session and leaves the list as it was.
	CCDBNodeLeaf *session = leaf("SERVER:TRADING:SESSION");
	if (total == 0 && (session == nullptr || (uint16)session->getValue32() != CBotChatManager::getInstance()->getSessionID()))
	{
		state.Complete = false;
		page.set("loading", true);
	}
	state.Growing = true;
	state.Listed = total;
	page.set("note", "buying, selling and learning go through the window's own lists and buttons (ui.tree with the window id)");
}

/// The window where the items a mission asks for are given: what it says, what is in its give slots, its give button
void addGift(CNpcState &state, CJsonValue &page)
{
	const uint32 intro = (uint32)leafValue("SERVER:BOTCHAT:PLAYER_GIFT");
	if (intro != 0)
		page.set("intro", serverText(intro, state.Arrived));
	CJsonValue items = CJsonValue::array();
	for (uint i = 0; i < 8; ++i)
	{
		CJsonValue o = CJsonValue::object();
		o.set("slot", i);
		if (itemJson(toString("LOCAL:EXCHANGE:GIVE:%u", i), o))
			items.push(o);
	}
	page.set("given_items", items);
	CCtrlBaseButton *give = findButton(dynamic_cast<CInterfaceGroup *>(findElement(s_GiftWindow)), "valid_player_gift");
	if (give == nullptr)
	{
		page.set("error", "the window has no button that runs valid_player_gift");
		return;
	}
	CNpcOption o("give", "give", buttonText(give, "give"));
	o.Button = give;
	if (give->getFrozen())
	{
		// the button follows LOCAL:EXCHANGE:ACCEPTED, which the server sets
		o.Grayed = true;
		o.Extra.set("why", "frozen until the server accepts what is in the give slots: ui.drag the items asked for from the bag to the window's give slots");
	}
	state.Options.push_back(o);
}

/// The open page of the bot chat: its window, what it holds in brief, its options and close
void addPage(CNpcState &state)
{
	CBotChatPage *current = CBotChatManager::getInstance()->getCurrPage();
	if (current == nullptr || BotChatPageAll == nullptr)
		return;
	const char *kind = "other";
	std::string window;
	if (current == BotChatPageAll->ChooseMission)
	{
		kind = "missions";
		window = s_MissionsWindow;
	}
	else if (current == BotChatPageAll->Trade)
	{
		kind = "trade";
		window = BotChatPageAll->Trade->getBuyOnly() ? "ui:interface:bot_chat_buy" : "ui:interface:bot_chat_trade";
	}
	else if (current == BotChatPageAll->PlayerGift)
	{
		kind = "gift";
		window = s_GiftWindow;
	}
	else if (current == BotChatPageAll->CreateGuild)
	{
		kind = "guild_creation";
		window = "ui:interface:bot_chat_create_guild";
	}
	else if (current == BotChatPageAll->MissionEnd)
	{
		kind = "mission_end";
		window = "ui:interface:bot_chat_mission_end";
	}
	else if (current == BotChatPageAll->DynamicMission)
	{
		kind = "dynamic_mission";
		window = "ui:interface:bot_chat_dynamic_mission";
	}
	else if (current == BotChatPageAll->News)
	{
		kind = "news";
		window = "ui:interface:bot_chat_news";
	}
	else if (current == BotChatPageAll->RingSessions)
	{
		kind = "ring_sessions";
		window = "ui:interface:ring_sessions";
	}
	CJsonValue page = CJsonValue::object();
	page.set("kind", kind);
	if (!window.empty())
	{
		page.set("window", window);
		CGroupContainer *container = dynamic_cast<CGroupContainer *>(findElement(window));
		if (container != nullptr)
		{
			const std::string title = windowTitle(container);
			if (!title.empty())
				page.set("title", title);
		}
	}
	// the NPC the page talks with
	const CLFECOMMON::TCLEntityId trader = UserEntity->trader();
	CEntityCL *with = trader != CLFECOMMON::INVALID_SLOT ? EntitiesMngr.entity(trader) : nullptr;
	if (with != nullptr)
		page.set("with", with->getDisplayName());
	if (current == BotChatPageAll->ChooseMission)
		addMissionList(state, page);
	else if (current == BotChatPageAll->Trade)
		addTradeList(state, page, dynamic_cast<CInterfaceGroup *>(findElement(window)));
	else if (current == BotChatPageAll->PlayerGift)
		addGift(state, page);
	// the close button of a bot chat window ends the talk with the server
	CNpcOption close("close", "close", "close");
	close.Handler = "close_bot_chat_program";
	close.Answered = false;
	state.Options.push_back(close);
	state.Json.set("page", page);
}

/// The talk with an NPC as the game shows it now; read turns the pages of its bubble to the last, as a player reading it
void buildNpcState(uint slot, CEntityCL *e, bool read, CNpcState &state)
{
	CJsonValue npc = CJsonValue::object();
	npc.set("slot", slot);
	npc.set("dataset", (uint32)e->dataSetId());
	npc.set("name", e->getDisplayName());
	npc.set("distance", round2(flatDistance(e)));
	state.Json.set("npc", npc);
	const bool targeted = UserEntity->selection() == slot;
	if (!targeted || !contextMenuSynced())
		state.Json.set("synced", false);
	addAcceptMission(state);
	addBubble(e, read, state);
	addPage(state);
	// the menu's data is the target's
	if (targeted)
		addMenuOptions(e, state);
	CJsonValue options = CJsonValue::array();
	for (uint i = 0; i < state.Options.size(); ++i)
		options.push(state.Options[i].json());
	state.Json.set("options", options);
	if (!state.OutOfRange.empty())
	{
		CJsonValue tooFar = CJsonValue::array();
		for (uint i = 0; i < state.OutOfRange.size(); ++i)
			tooFar.push(state.OutOfRange[i].json().set("range", state.OutOfRange[i].Range));
		state.Json.set("out_of_range", tooFar);
	}
	if (!state.Arrived)
		state.Json.set("strings_arrived", false);
}

// the leaves of a mission of the journal that a change of it shows in: its title, its state, the texts of its 20 goals
const char *const s_JournalLeaves[] = { "TITLE", "FINISHED", "GOALS:0:TEXT", "GOALS:1:TEXT", "GOALS:2:TEXT", "GOALS:3:TEXT", "GOALS:4:TEXT",
	"GOALS:5:TEXT", "GOALS:6:TEXT", "GOALS:7:TEXT", "GOALS:8:TEXT", "GOALS:9:TEXT", "GOALS:10:TEXT", "GOALS:11:TEXT", "GOALS:12:TEXT", "GOALS:13:TEXT",
	"GOALS:14:TEXT", "GOALS:15:TEXT", "GOALS:16:TEXT", "GOALS:17:TEXT", "GOALS:18:TEXT", "GOALS:19:TEXT" };

/// The missions of the journals (the character's and the group's), their steps and their state, to see the server
/// change them
std::string journalSignature()
{
	static CEntryLeaves s_Character("SERVER:MISSIONS", s_JournalLeaves, sizeof(s_JournalLeaves) / sizeof(s_JournalLeaves[0]));
	static CEntryLeaves s_Group("SERVER:GROUP:MISSIONS", s_JournalLeaves, sizeof(s_JournalLeaves) / sizeof(s_JournalLeaves[0]));
	CEntryLeaves *const journals[] = { &s_Character, &s_Group };
	std::string s;
	for (uint j = 0; j < sizeof(journals) / sizeof(journals[0]); ++j)
	{
		const std::vector<std::vector<CCDBNodeLeaf *> > &missions = journals[j]->get();
		for (uint i = 0; i < missions.size(); ++i)
		{
			if (entryValue(missions[i], 0) == 0)
				continue;
			s += toString("%u:%u", j, i);
			for (uint n = 0; n < missions[i].size(); ++n)
				s += toString(",%d", (sint32)entryValue(missions[i], n));
			s += ";";
		}
	}
	return s;
}

class CNpcCallData;
// the npc calls under way, which keep what is said while they wait
std::vector<CNpcCallData *> s_NpcCalls;

/// What the game shows around a talk, to see it answer a choice
struct CNpcSignature
{
	CBotChatPage *Page;
	std::string Bubble;
	bool Accept;
	std::string Journal;
	// the chat lines of the NPC itself
	uint NpcLines;
	std::set<std::string> Windows;

	CNpcSignature()
	    : Page(nullptr)
	    , Accept(false)
	    , NpcLines(0)
	{
	}
};

/// An npc.options or npc.choose under way
class CNpcCallData : public ICtrlCallData
{
public:
	uint Slot;
	uint32 Dataset;
	bool Choose;
	std::string Option;
	TTime Started;
	TTime Wait;
	// npc.choose: the option ran, when, and when the game first showed an answer (0 until then)
	bool Ran;
	TTime RanAt;
	TTime AnsweredAt;
	// the entries of the open page's list at the last poll, and when that count changed
	uint Listed;
	TTime ListedAt;
	bool ExpectAnswer;
	CJsonValue Chose;
	CNpcSignature Before;
	// where the character was when the option ran and its teleports then, to tell a teleport
	CVectorD RanPos;
	uint32 RanTeleports;
	// what the NPC and the system said while the call waited, and how many of those lines were the NPC's own
	CJsonValue Said;
	uint SaidDropped;
	uint NpcLines;

	CNpcCallData()
	    : Slot(0)
	    , Dataset(0)
	    , Choose(false)
	    , Started(0)
	    , Wait(0)
	    , Ran(false)
	    , RanAt(0)
	    , AnsweredAt(0)
	    , Listed(0)
	    , ListedAt(0)
	    , ExpectAnswer(true)
	    , RanPos(0, 0, 0)
	    , RanTeleports(0)
	    , Said(CJsonValue::array())
	    , SaidDropped(0)
	    , NpcLines(0)
	{
		s_NpcCalls.push_back(this);
	}

	~CNpcCallData()
	{
		s_NpcCalls.erase(std::remove(s_NpcCalls.begin(), s_NpcCalls.end(), this), s_NpcCalls.end());
	}

	void say(const CJsonValue &line)
	{
		if (Said.size() < s_NpcMaxSaid)
			Said.push(line);
		else
			++SaidDropped;
	}
};

void takeSignature(CEntityCL *e, const CNpcCallData &d, CNpcSignature &s)
{
	s.Page = CBotChatManager::getInstance()->getCurrPage();
	s.Bubble = bubbleSignature(e);
	const CInterfaceElement *accept = findElement(s_AcceptMissionWindow);
	s.Accept = accept != nullptr && accept->getActive();
	s.Journal = journalSignature();
	s.NpcLines = d.NpcLines;
	s.Windows.clear();
	shownWindows(s.Windows);
}

/// Whether the game answered since before: a page or a window opened, the NPC's bubble opened or changed, the mission
/// accept window opened, the journal changed, the NPC said something. What a choice closes at once (its bubble, the page,
/// the accept window) is no answer, nor are the system messages, whatever brought them (a target, a skill gained...),
/// and the popups that show them in the middle of the screen (message_popup).
bool answeredSince(const CNpcSignature &before, const CNpcSignature &now)
{
	if (now.Page != nullptr && now.Page != before.Page)
		return true;
	if (!now.Bubble.empty() && now.Bubble != before.Bubble)
		return true;
	if (now.Accept && !before.Accept)
		return true;
	if (now.Journal != before.Journal || now.NpcLines > before.NpcLines)
		return true;
	for (std::set<std::string>::const_iterator it = now.Windows.begin(); it != now.Windows.end(); ++it)
		if (before.Windows.find(*it) == before.Windows.end() && !startsWith(*it, "ui:interface:message_popup"))
			return true;
	return false;
}

/// The NPC of the arguments of npc.options and npc.choose: by slot, dataset id or name (the nearest living one of that
/// name), the target without any; nullptr with the call failed
CEntityCL *findNpc(CCtrlCall &call, uint &slot)
{
	const CJsonValue &args = call.getArgs();
	const uint given = (args.get("slot").isNull() ? 0 : 1) + (args.get("dataset").isNull() ? 0 : 1) + (args.get("name").isNull() ? 0 : 1);
	if (given > 1)
	{
		call.fail("give one of slot, dataset and name");
		return nullptr;
	}
	const uint count = (uint)EntitiesMngr.entities().size();
	CEntityCL *e = nullptr;
	if (!args.get("slot").isNull())
	{
		slot = (uint)args.get("slot").getInt(0);
		e = slot < count ? EntitiesMngr.entity(slot) : nullptr;
		if (e == nullptr)
		{
			call.fail(toString("no entity in slot %u; world.entities lists them", slot));
			return nullptr;
		}
	}
	else if (!args.get("dataset").isNull())
	{
		const uint32 dataset = (uint32)args.get("dataset").getInt(0);
		for (uint i = 1; i < count && e == nullptr; ++i)
		{
			CEntityCL *candidate = EntitiesMngr.entity(i);
			if (candidate != nullptr && (uint32)candidate->dataSetId() == dataset)
			{
				e = candidate;
				slot = i;
			}
		}
		if (e == nullptr)
		{
			call.fail(toString("no entity of dataset id %u in vision; world.entities lists them", dataset));
			return nullptr;
		}
	}
	else if (!args.get("name").isNull())
	{
		// the nearest living one of that name, else the nearest of that name (which is refused below)
		const std::string name = toLowerAscii(args.get("name").getString());
		double best = 1e30;
		bool bestAlive = false;
		for (uint i = 1; i < count; ++i)
		{
			CEntityCL *candidate = EntitiesMngr.entity(i);
			if (candidate == nullptr || toLowerAscii(candidate->getDisplayName()) != name)
				continue;
			const bool alive = !candidate->isDead();
			const double distance = flatDistance(candidate);
			if (e == nullptr || (alive && !bestAlive) || (alive == bestAlive && distance < best))
			{
				e = candidate;
				slot = i;
				best = distance;
				bestAlive = alive;
			}
		}
		if (e == nullptr)
		{
			call.fail(toString("no entity named '%s' in vision; world.entities lists them", args.get("name").getString().c_str()));
			return nullptr;
		}
	}
	else
	{
		slot = UserEntity->selection();
		e = slot != CLFECOMMON::INVALID_SLOT && slot < count ? EntitiesMngr.entity(slot) : nullptr;
		if (e == nullptr)
		{
			call.fail("give slot, dataset or name of the NPC, or target it first");
			return nullptr;
		}
	}
	const std::string name = e->getDisplayName();
	if (e == UserEntity)
	{
		call.fail("that is the character itself");
		return nullptr;
	}
	if (e->Type == CEntityCL::Player)
	{
		call.fail(toString("%s is a player: chat.send with channel tell talks to players; npc.options is for NPCs", name.c_str()));
		return nullptr;
	}
	if (e->isForageSource())
	{
		call.fail("that is a forage source, which has no talk");
		return nullptr;
	}
	if (e->isDead())
	{
		call.fail(toString("%s (slot %u) is dead: the game offers no talk with a corpse", name.c_str(), slot));
		return nullptr;
	}
	if (!e->properties().selectable() || slot == UserEntity->mount())
	{
		call.fail(toString("%s (slot %u) cannot be selected: a click does not select it either", name.c_str(), slot));
		return nullptr;
	}
	return e;
}

/// The option asked for, by its id or by the text it shows (both without case); nullptr with why in error, and missing
/// true when no option reads so, which may change once texts on their way arrived
const CNpcOption *findOption(const CNpcState &state, CEntityCL *e, const std::string &asked, std::string &error, bool &missing)
{
	missing = false;
	const std::string wanted = toLowerAscii(asked);
	for (uint i = 0; i < state.Options.size(); ++i)
		if (toLowerAscii(state.Options[i].Id) == wanted)
			return &state.Options[i];
	const CNpcOption *found = nullptr;
	uint matches = 0;
	for (uint i = 0; i < state.Options.size(); ++i)
	{
		if (toLowerAscii(state.Options[i].Text) == wanted)
		{
			found = &state.Options[i];
			++matches;
		}
	}
	if (matches == 1)
		return found;
	if (matches > 1)
	{
		error = toString("%u options read '%s': give the option id", matches, asked.c_str());
		return nullptr;
	}
	for (uint i = 0; i < state.OutOfRange.size(); ++i)
	{
		const CNpcOption &o = state.OutOfRange[i];
		if (toLowerAscii(o.Id) == wanted || toLowerAscii(o.Text) == wanted)
		{
			error = toString("%s offers '%s' within %g m, and is %.1f m away: world.go_to to it first", e->getDisplayName().c_str(), o.Id.c_str(), o.Range,
			    flatDistance(e));
			return nullptr;
		}
	}
	missing = true;
	std::string list;
	for (uint i = 0; i < state.Options.size(); ++i)
		list += (list.empty() ? "" : ", ") + state.Options[i].Id + " (" + state.Options[i].Text + ")";
	error = toString("%s offers no option '%s' now; %s", e->getDisplayName().c_str(), asked.c_str(),
	    list.empty() ? "it offers none (npc.options says why)" : ("its options: " + list).c_str());
	return nullptr;
}

/// Closes the game context menu when it is the modal window, as the menu closes itself once a line ran
/// (CGroupSubMenu::handleEvent); false with the call failed while another modal window takes the input (a message box,
/// the give window's money dialog), as a click on an option would not reach it then
bool closeContextMenu(CCtrlCall &call)
{
	CWidgetManager *wm = CWidgetManager::getInstance();
	CGroupMenu *menu = dynamic_cast<CGroupMenu *>(findElement(s_ContextMenu));
	if (menu != nullptr && wm->getModalWindow() == menu)
	{
		if (menu->getCloseSubMenuUsingPopModal())
			wm->popModalWindow();
		else
			wm->disableModalWindow();
	}
	return requireNoModal(call);
}

/// Runs an option as the player's click on it does
void runOption(const CNpcOption &o)
{
	if (o.Button != nullptr)
		o.Button->runLeftClickAction();
	else if (o.Sheet != nullptr)
		CAHManager::getInstance()->runActionHandler(o.Sheet->getActionOnLeftClick(), o.Sheet, o.Sheet->getParamsOnLeftClick());
	else
		CAHManager::getInstance()->runActionHandler(o.Handler, nullptr, o.Params);
}

/// What was said while the call waited, into an answer
void setSaid(CJsonValue &r, const CNpcCallData &d)
{
	if (d.Said.size() == 0)
		return;
	r.set("said", d.Said);
	if (d.SaidDropped > 0)
		r.set("said_dropped", d.SaidDropped);
}

void replyNpc(CCtrlCall &call, CNpcCallData &d, CEntityCL *e)
{
	CNpcState state;
	buildNpcState(d.Slot, e, true, state);
	CJsonValue r = state.Json;
	if (d.Choose)
	{
		r.set("chose", d.Chose);
		const bool answered = d.AnsweredAt != 0 || !d.ExpectAnswer;
		r.set("answered", answered);
		if (!answered)
			r.set("note", toString("the game showed nothing new within %.1f s of the choice (wait gives more time)", d.Wait / 1000.0));
		// the windows that opened since the choice
		std::set<std::string> windows;
		shownWindows(windows);
		CJsonValue opened = CJsonValue::array();
		for (std::set<std::string>::const_iterator it = windows.begin(); it != windows.end() && opened.size() < s_NpcMaxOpened; ++it)
		{
			if (d.Before.Windows.find(*it) != d.Before.Windows.end())
				continue;
			CJsonValue w = CJsonValue::object();
			w.set("id", *it);
			CGroupContainer *container = dynamic_cast<CGroupContainer *>(findElement(*it));
			const std::string title = container != nullptr ? windowTitle(container) : std::string();
			if (!title.empty())
				w.set("title", title);
			opened.push(w);
		}
		if (opened.size() > 0)
			r.set("opened", opened);
	}
	setSaid(r, d);
	call.reply(r);
}

/// Whether the choice took the character elsewhere: a loading or a far TP began, the server teleported it (a mission
/// option or a teleporter's line, or a lift walked into on the way to the NPC), or it jumped farther than a run goes
bool teleportedSince(const CNpcCallData &d)
{
	if (UserEntity == nullptr || !FarTP.isIngame() || FarTP.isFarTPInProgress() || !isInterfaceAvailable())
		return true;
	if (UserEntity->teleportCount() != d.RanTeleports)
		return true;
	CVectorD moved = UserEntity->pos() - d.RanPos;
	moved.z = 0;
	return moved.norm() > s_NpcTeleportJump;
}

void pollNpc(CCtrlCall &call)
{
	CNpcCallData &d = *static_cast<CNpcCallData *>(call.getData());
	if (d.Ran && teleportedSince(d))
	{
		// the talk is over there: the NPC is left behind
		CJsonValue r = CJsonValue::object();
		r.set("chose", d.Chose);
		r.set("answered", true);
		r.set("teleported", true);
		r.set("note", "the character was teleported (by the choice, or by a lift it walked into on the way to the NPC): wait for the state in_game, then world.self says where");
		setSaid(r, d);
		call.reply(r);
		return;
	}
	if (UserEntity == nullptr || !FarTP.isIngame() || FarTP.isFarTPInProgress() || !isInterfaceAvailable())
	{
		call.fail("the character left the game or went into a loading while the method waited");
		return;
	}
	CEntityCL *e = d.Slot < EntitiesMngr.entities().size() ? EntitiesMngr.entity(d.Slot) : nullptr;
	if (e == nullptr || (uint32)e->dataSetId() != d.Dataset)
	{
		call.fail(toString("the NPC (slot %u, dataset %u) left the character's vision while the method waited", d.Slot, d.Dataset));
		return;
	}
	if (UserEntity->selection() != d.Slot)
	{
		call.fail("the target changed while the method waited");
		return;
	}
	const TTime now = CTime::getLocalTime();
	if (!d.Ran)
	{
		const bool synced = contextMenuSynced();
		if (!d.Choose)
		{
			// the options once the server answered the target and their strings arrived
			if (now - d.Started < d.Wait)
			{
				if (!synced)
					return;
				CNpcState state;
				buildNpcState(d.Slot, e, false, state);
				if (!state.Arrived || !state.Complete)
					return;
			}
			replyNpc(call, d, e);
			return;
		}
		if (!synced)
		{
			if (now - d.Started < s_NpcSyncWait)
				return;
			call.fail(toString("the server did not answer the target within %u s: ask again", (uint)(s_NpcSyncWait / 1000)));
			return;
		}
		if (!closeContextMenu(call))
			return;
		CNpcState state;
		buildNpcState(d.Slot, e, true, state);
		std::string error;
		bool missing;
		const CNpcOption *o = findOption(state, e, d.Option, error, missing);
		if (o == nullptr)
		{
			// an option asked for by its text may come with texts still on their way
			if (missing && !state.Arrived && now - d.Started < s_NpcSyncWait)
				return;
			call.fail(error);
			return;
		}
		if (o->Grayed)
		{
			std::string why = o->Extra.get("why").getString(o->Extra.get("state").getString(std::string()));
			call.fail(toString("'%s' is grayed in the game, which does not run it%s", o->Id.c_str(), why.empty() ? "" : (": " + why).c_str()));
			return;
		}
		takeSignature(e, d, d.Before);
		d.Chose = o->json();
		d.ExpectAnswer = o->Answered;
		d.Ran = true;
		d.RanAt = now;
		d.ListedAt = now;
		d.RanPos = UserEntity->pos();
		d.RanTeleports = UserEntity->teleportCount();
		runOption(*o);
		if (!d.ExpectAnswer)
			replyNpc(call, d, e);
		return;
	}
	CNpcSignature signature;
	takeSignature(e, d, signature);
	if (d.AnsweredAt == 0 && answeredSince(d.Before, signature))
		d.AnsweredAt = now;
	if (d.AnsweredAt != 0 && now - d.AnsweredAt >= s_NpcSettle)
	{
		CNpcState state;
		buildNpcState(d.Slot, e, false, state);
		if (state.Listed != d.Listed)
		{
			d.Listed = state.Listed;
			d.ListedAt = now;
		}
		if (state.Arrived && state.Complete && (!state.Growing || now - d.ListedAt >= s_NpcListSettle))
		{
			// the trade window's own look at its list, which the attention and the window events say, settles alike
			// from when it saw the list's sheets grow: the answer waits for it a little, so that its attention does not
			// still say the list is loading. Asked at every frame of the wait, it sees the growth when it happens.
			std::string tradeWindow;
			if (state.Growing && BotChatPageAll != nullptr && BotChatPageAll->Trade != nullptr)
				tradeWindow = BotChatPageAll->Trade->getBuyOnly() ? "ui:interface:bot_chat_buy" : "ui:interface:bot_chat_trade";
			if (tradeWindow.empty() || now - d.ListedAt >= s_NpcListSettle + s_NpcListAttentionWait || !tradeListLoadingIn(tradeWindow))
			{
				replyNpc(call, d, e);
				return;
			}
		}
		else if (state.Growing && BotChatPageAll != nullptr && BotChatPageAll->Trade != nullptr)
		{
			// the window's look follows the growth at every frame too
			tradeListLoadingIn(BotChatPageAll->Trade->getBuyOnly() ? "ui:interface:bot_chat_buy" : "ui:interface:bot_chat_trade");
		}
	}
	if (now - d.RanAt >= d.Wait)
		replyNpc(call, d, e);
}

void startNpcCall(CCtrlCall &call, bool choose)
{
	if (!requireInGame(call))
		return;
	double seconds = s_NpcDefaultWait;
	if (!readNumber(call, "wait", s_NpcMaxWait, seconds))
		return;
	if (seconds < 0)
	{
		call.fail(toString("wait is from 0 to %g seconds", s_NpcMaxWait));
		return;
	}
	std::string option;
	if (choose)
	{
		option = trim(call.getArgs().get("option").getString());
		if (option.empty())
		{
			call.fail("option is required: an option id or its text, as npc.options lists them");
			return;
		}
	}
	uint slot = 0;
	CEntityCL *e = findNpc(call, slot);
	if (e == nullptr)
		return;
	CNpcCallData *d = new CNpcCallData();
	d->Slot = slot;
	d->Dataset = (uint32)e->dataSetId();
	d->Choose = choose;
	d->Option = option;
	d->Started = CTime::getLocalTime();
	d->Wait = (TTime)(seconds * 1000.0);
	call.setData(d);
	// what a click on the NPC does
	if (UserEntity->selection() != slot)
		UserEntity->selection((CLFECOMMON::TCLEntityId)slot);
	pollNpc(call);
}

void methodNpcOptions(CCtrlCall &call)
{
	startNpcCall(call, false);
}

void methodNpcChoose(CCtrlCall &call)
{
	startNpcCall(call, true);
}

// *** skills ***

void methodSkills(CCtrlCall &call)
{
	if (!requireInGame(call))
		return;
	const bool all = call.getArgs().get("all").getBool(false);
	const std::string contains = toLowerAscii(call.getArgs().get("contains").getString());
	CSkillManager *skills = CSkillManager::getInstance();
	// the tree from its roots down, in the order of the skills
	std::vector<SKILLS::ESkills> stack;
	for (sint i = (sint)SKILLS::NUM_SKILLS - 1; i >= 0; --i)
		if (!skills->isUnknown((SKILLS::ESkills)i) && skills->getParent((SKILLS::ESkills)i) == SKILLS::unknown)
			stack.push_back((SKILLS::ESkills)i);
	CJsonValue list = CJsonValue::array();
	while (!stack.empty())
	{
		const SKILLS::ESkills skill = stack.back();
		stack.pop_back();
		const std::vector<SKILLS::ESkills> &children = skills->getChildren(skill);
		for (sint c = (sint)children.size() - 1; c >= 0; --c)
			if (!skills->isUnknown(children[c]))
				stack.push_back(children[c]);
		// the skills window shows a skill whose parent is a root or was trained (CGroupSkills)
		const SKILLS::ESkills parent = skills->getParent(skill);
		if (skills->getParent(parent) != SKILLS::unknown && skills->getBaseSkillValue(parent) == 0)
			continue;
		const uint32 base = skills->getBaseSkillValue(skill);
		if (!all && base == 0)
			continue;
		const char *localized = STRING_MANAGER::CStringManagerClient::getSkillLocalizedName(skill);
		const std::string name = localized != nullptr ? std::string(localized) : std::string();
		const std::string &code = SKILLS::toString((uint16)skill);
		if (!contains.empty() && toLowerAscii(name).find(contains) == std::string::npos && toLowerAscii(code).find(contains) == std::string::npos)
			continue;
		CJsonValue o = CJsonValue::object();
		o.set("code", code);
		o.set("name", name);
		const uint32 level = skills->getSkillValue(skill);
		o.set("level", level);
		if (base != level)
			o.set("base", base);
		const uint32 max = skills->getMaxSkillValue(skill);
		o.set("max", max);
		// at max, a skill whose skills below are not open yet still takes XP, toward one more level: the EGS opens them at
		// max + 1 once it has that (CCharacter::addXpToSkillInternal); its bar shows that progress
		CJsonValue opens = CJsonValue::array();
		if (base >= max)
			for (uint c = 0; c < children.size(); ++c)
				if (!skills->isUnknown(children[c]) && skills->getBaseSkillValue(children[c]) == 0)
					opens.push(SKILLS::toString((uint16)children[c]));
		// the skills window's bar, of 255
		if (base < max || opens.size() > 0)
			o.set("progress", leafValue(toString("SERVER:CHARACTER_INFO:SKILLS:%u:PROGRESS_BAR", (uint)skill)) * 100 / 255);
		if (opens.size() > 0)
			o.set("opens", opens);
		if (parent != SKILLS::unknown)
			o.set("parent", SKILLS::toString((uint16)parent));
		list.push(o);
	}
	CJsonValue points = CJsonValue::object();
	for (uint i = 0; i < EGSPD::CSPType::EndSPType; ++i)
		// the client's copy the windows show, which a phrase bought from a trainer lowers before the server's answer
		points.set(toLowerAscii(EGSPD::CSPType::toString((EGSPD::CSPType::TSPType)i)), leafValue(toString("LOCAL:USER:SKILL_POINTS_%u:VALUE", i)));
	CJsonValue r = CJsonValue::object();
	r.set("skills", list);
	r.set("skill_points", points);
	r.set("note", "level counts buffs, base (when it differs) does not; progress is the percent toward the next level; at max, the XP of one more level opens the "
	              "skills below it (opens names them, progress is toward that); skill_points are unspent per category, what trainers take for actions (npc.options on a "
	              "trainer)");
	call.reply(r);
}

// *** what players say ***

struct CChatLine
{
	uint64 Time;
	std::string Channel;
	std::string Sender;
	std::string Text;
};
// the player chat lines and server broadcasts not read yet with chat.unread, the oldest dropped beyond s_MaxUnreadChat
std::deque<CChatLine> s_UnreadChat;
uint s_UnreadDropped = 0;
const uint s_MaxUnreadChat = 200;

/// Whether a chat event comes from a player, not the character's own line coming back, nor an NPC or the system. The
/// event names the sender's kind while it is in vision (net_manager.cpp); one out of vision, or a far tell, which
/// comes by name only, is a player unless it is the character's own name
bool isPlayerLine(const CJsonValue &data)
{
	const std::string &channel = data.get("channel").getString();
	const std::string &sender = data.get("sender").getString();
	if (channel == "system" || sender.empty())
		return false;
	const std::string &kind = data.get("sender_kind").getString();
	if (!kind.empty())
		return kind == "player";
	return UserEntity == nullptr || toLowerAscii(CEntityCL::removeTitleAndShardFromName(sender)) != toLowerAscii(UserEntity->getDisplayName());
}

void methodChatUnread(CCtrlCall &call)
{
	const bool keep = call.getArgs().get("keep").getBool(false);
	const uint64 now = getCtrlTimeMs();
	CJsonValue lines = CJsonValue::array();
	for (std::deque<CChatLine>::const_iterator it = s_UnreadChat.begin(); it != s_UnreadChat.end(); ++it)
	{
		CJsonValue o = CJsonValue::object();
		o.set("channel", it->Channel);
		o.set("sender", it->Sender);
		o.set("text", it->Text);
		o.set("age_s", (uint64)((now - it->Time) / 1000));
		lines.push(o);
	}
	CJsonValue r = CJsonValue::object();
	r.set("lines", lines);
	if (s_UnreadDropped > 0)
		r.set("dropped", toString("%u older lines, beyond the %u kept", s_UnreadDropped, s_MaxUnreadChat));
	if (!keep)
	{
		s_UnreadChat.clear();
		s_UnreadDropped = 0;
	}
	r.set("marked_read", !keep);
	call.reply(r);
}

// *** the Ring scenario editor ***

bool requireEditor(CCtrlCall &call)
{
	if (!R2::getEditor().isInitialized() || R2::getEditor().getMode() == R2::CEditor::NotInitialized)
	{
		call.fail("the scenario editor is not running");
		return false;
	}
	return true;
}

/// The scenario of the editor is there to read and change in edition mode only: a test or an animation holds the
/// translated scenario, and the edited one is erased until the editor comes back.
bool requireEdition(CCtrlCall &call)
{
	if (!requireEditor(call))
		return false;
	if (R2::getEditor().getMode() != R2::CEditor::EditionMode)
	{
		call.fail("the editor is not in edition mode: a test or an animation runs, and the scenario is read and changed in edition mode only (ring.state gives the mode and the act)");
		return false;
	}
	return true;
}

/// Runs a Lua chunk of the editor's methods and answers with its first result. The chunk bounds what it returns
/// itself (ring.tree has depth and max); the conversion only stops a runaway one, and says so.
void ringLua(CCtrlCall &call, const char *code, const CJsonValue &args)
{
	CJsonValue results;
	std::string error;
	bool truncated = false;
	if (!runLua(code, args, 40, 200000, results, error, &truncated))
	{
		call.fail(error);
		return;
	}
	CJsonValue r = results.at(0);
	if (truncated && r.isObject())
		r.set("conversion_truncated", "the result was larger than the conversion takes: narrow it");
	call.reply(r);
}

// the same, with a prelude of Lua definitions run before the code, in the same chunk
void ringLua(CCtrlCall &call, const char *prelude, const char *code, const CJsonValue &args)
{
	ringLua(call, (std::string(prelude) + code).c_str(), args);
}

// in a test or an animation the edited scenario is erased: the act is the index the server last gave (0 the
// permanent act), and the other fields are left out; in edition mode r2.getCurrentActIndex means nothing, and the
// index is the current act's place among the scenario's acts (classAct.getActId), as the translation numbers the
// acts (r2:getActId)
const char *const s_RingState = "local edition = ...\n"
                                "local r = {}\n"
                                "if not edition then\n"
                                "  r.current_act_index = r2.getCurrentActIndex()\n"
                                "  return r\n"
                                "end\n"
                                "r.can_undo = r2:canUndo()\n"
                                "r.can_redo = r2:canRedo()\n"
                                "r.selected = r2:getSelectedInstanceId()\n"
                                "if r2.Scenario then\n"
                                "  r.scenario = r2.Scenario.InstanceId\n"
                                "  local act = r2.Scenario:getCurrentAct()\n"
                                "  if act then r.current_act = act.InstanceId r.current_act_name = act.Name r.current_act_index = act:getActId() end\n"
                                "  r.acts = r2.Scenario.Acts.Size\n"
                                "end\n"
                                "return r\n";

const char *const s_RingTree = "local id, maxDepth, maxItems = ...\n"
                               "local root = r2.Scenario\n"
                               "if id and id ~= '' then root = r2:getInstanceFromId(id) end\n"
                               "if not root then error('no instance ' .. tostring(id)) end\n"
                               "local count = 0\n"
                               "local function walk(node, depth)\n"
                               "  count = count + 1\n"
                               "  if count > maxItems then return '<truncated>' end\n"
                               "  if not r2.isTable(node) then return node end\n"
                               "  if depth >= maxDepth then return { InstanceId = node.InstanceId, Class = node.Class, Name = node.Name, more = 'deeper than depth' } end\n"
                               "  local out = {}\n"
                               "  for k, v in specPairs(node) do\n"
                               "    if r2.isTable(v) then out[k] = walk(v, depth + 1) else out[k] = v end\n"
                               "  end\n"
                               "  return out\n"
                               "end\n"
                               "local tree = walk(root, 0)\n"
                               "return { tree = tree, items = count, truncated = count > maxItems }\n";

void methodRingState(CCtrlCall &call)
{
	if (!requireEditor(call))
		return;
	CJsonValue args = CJsonValue::array();
	args.push(CJsonValue(R2::getEditor().getMode() == R2::CEditor::EditionMode));
	CJsonValue results;
	std::string error;
	if (!runLua(s_RingState, args, 4, 1000, results, error))
	{
		call.fail(error);
		return;
	}
	CJsonValue r = results.at(0);
	static const char *const s_Modes[] = { "not_initialized", "edition", "going_to_test", "going_to_edition", "test", "dm", "animation_loading", "animation_waiting_for_loading",
		"animation_dm", "animation_play", "animation_going_to_dm", "animation_going_to_play" };
	uint mode = (uint)R2::getEditor().getMode();
	r.set("mode", mode < sizeof(s_Modes) / sizeof(s_Modes[0]) ? s_Modes[mode] : "unknown");
	call.reply(r);
}

void methodRingTree(CCtrlCall &call)
{
	if (!requireEdition(call))
		return;
	CJsonValue args = CJsonValue::array();
	args.push(call.getArgs().get("id").getString());
	args.push(CJsonValue((sint64)std::max((sint64)1, std::min((sint64)30, call.getArgs().get("depth").getInt(4)))));
	args.push(CJsonValue((sint64)std::max((sint64)10, std::min((sint64)100000, call.getArgs().get("max").getInt(3000)))));
	ringLua(call, s_RingTree, args);
}

// The values of ring.set and ring.create as the editor stores them: {"ref": id} is a reference to an instance
// (r2.RefId), an object with Class a new component of that class (r2.newComponent, then its own values), an object
// without Class fills the sub-object of that name (Position, Event, Action), and an array appends its items to the
// list of that name (Actions, Components, Conditions), as the editor's own code builds a handler with its steps. A
// value is checked against the type its class declares for the property (r2.Classes, Prop): a scalar, a reference or
// a component never replaces a list or a sub-object, a Number or a String property takes a number or a string, a
// reference an instance id; a property the class does not declare is checked by what it holds. The items of a list the
// editor fills with components are components, and a region's or a route's Points and a group's Components take what
// the tools put there. List items count from 0 in the messages, as the JSON of the caller does.
const char *const s_RingValues = "local function isRef(v)\n"
                                 "  if type(v) ~= 'table' or type(v.ref) ~= 'string' then return false end\n"
                                 "  for k in pairs(v) do if k ~= 'ref' then return false end end\n"
                                 "  return true\n"
                                 "end\n"
                                 "local function kindOf(cls, what)\n"
                                 "  local c = r2.Classes[cls]\n"
                                 "  while c do\n"
                                 "    if c.Name == what then return true end\n"
                                 "    c = c.BaseClass and r2.Classes[c.BaseClass] or nil\n"
                                 "  end\n"
                                 "  return false\n"
                                 "end\n"
                                 "local function propType(inst, name)\n"
                                 "  local cls = r2.Classes[inst.Class]\n"
                                 "  while cls do\n"
                                 "    for _, prop in ipairs(cls.Prop or {}) do\n"
                                 "      if prop.Name == name then return prop.Type end\n"
                                 "    end\n"
                                 "    cls = cls.BaseClass and r2.Classes[cls.BaseClass] or nil\n"
                                 "  end\n"
                                 "  return nil\n"
                                 "end\n"
                                 "local function newComponent(class, where)\n"
                                 "  local c = r2.newComponent(class)\n"
                                 "  if type(c) ~= 'table' or c.InstanceId == nil then error(where .. ': ' .. tostring(class) .. ' is not a component class') end\n"
                                 "  return c\n"
                                 "end\n"
                                 "-- the lists the editor fills with components through its requests (the others, such as ActivitiesId, hold ids;\n"
                                 "-- Ghosts it fills with local nodes only, which no request reaches)\n"
                                 "local componentLists = { Points = true, Components = true, Actions = true, Conditions = true, Activities = true, ChatSequences = true, Features = true,\n"
                                 "  Acts = true }\n"
                                 "-- a list among the instance's own attributes, by name, or nil: the projection's __index also answers members it makes\n"
                                 "-- (Parent, the list that holds the instance), values of the palette element and the class, and positions for numeric\n"
                                 "-- names, none of which the scenario service finds by that name\n"
                                 "local function ownList(owner, name)\n"
                                 "  for k, v in specPairs(owner) do\n"
                                 "    if k == name then\n"
                                 "      if r2.isTable(v) and not r2.isRefId(v) and v.Class == nil then return v end\n"
                                 "      return nil\n"
                                 "    end\n"
                                 "  end\n"
                                 "  return nil\n"
                                 "end\n"
                                 "-- whether a list holds that instance\n"
                                 "local function holds(list, inst)\n"
                                 "  for i = 0, list.Size - 1 do\n"
                                 "    if r2.isTable(list[i]) and list[i].InstanceId == inst.InstanceId then return true end\n"
                                 "  end\n"
                                 "  return false\n"
                                 "end\n"
                                 "-- a ghost is a local node of the editor (what a bandit camp or a fauna feature shows of its parts): no request reaches it\n"
                                 "local function refuseGhost(inst, what)\n"
                                 "  if inst.Ghost then error(what .. ' is a ghost, a local node of the editor (the parts a bandit camp or a fauna feature shows), which no request reaches') end\n"
                                 "end\n"
                                 "-- the fewest points an existing region or route keeps: the editor's delete erases a region rather than leave it under\n"
                                 "-- the drawing tool's minimum, and a route rather than leave it one point (RegionVertex.onDelete, WayPoint.onDelete)\n"
                                 "local function keptPoints(primClass, regionMinPoints)\n"
                                 "  if primClass == 'Road' then return 2 end\n"
                                 "  return regionMinPoints\n"
                                 "end\n"
                                 "-- the Position an instance takes below another parent to keep its place in the world, as requestMakePosRelativeTo\n"
                                 "-- computes it, worked out before the first request so that nothing raises once requests are queued; nil when its\n"
                                 "-- Position does not inherit its parent's (InheritPos 0: it is in the world already) or it has none\n"
                                 "local function relativePos(inst, parent)\n"
                                 "  if inst.InheritPos == 0 or not r2.isTable(inst.Position) then return nil end\n"
                                 "  if not inst.getWorldPos or not parent.getWorldPos then\n"
                                 "    error(tostring(inst.InstanceId) .. ' or ' .. tostring(parent.InstanceId) .. ' is no world object, whose place in the world it would keep')\n"
                                 "  end\n"
                                 "  local wp, pp = inst:getWorldPos(), parent:getWorldPos()\n"
                                 "  return { id = inst.Position.InstanceId, x = wp.x - pp.x, y = wp.y - pp.y, z = wp.z - pp.z,\n"
                                 "    same = inst.Position.x == wp.x - pp.x and inst.Position.y == wp.y - pp.y and inst.Position.z == wp.z - pp.z }\n"
                                 "end\n"
                                 "local function sendPos(rel)\n"
                                 "  if rel and not rel.same then\n"
                                 "    r2.requestSetNode(rel.id, 'x', rel.x)\n"
                                 "    r2.requestSetNode(rel.id, 'y', rel.y)\n"
                                 "    r2.requestSetNode(rel.id, 'z', rel.z)\n"
                                 "  end\n"
                                 "end\n"
                                 "-- a group dissolved as r2:ungroup and the editor's delete dissolve it: its members (but those in skip, which the\n"
                                 "-- erase takes) go to the default feature of their act keeping their place in the world, then the holder is erased.\n"
                                 "-- Planned before the first request, sent by sendDissolve.\n"
                                 "local function planDissolve(holder, members, skip)\n"
                                 "  local act = holder:getParentAct()\n"
                                 "  if not act then error(tostring(holder.InstanceId) .. ' is in no act, whose default feature would take its members') end\n"
                                 "  local default = act:getDefaultFeature()\n"
                                 "  local plan = { holder = holder, default = default, moves = {} }\n"
                                 "  for i = members.Size - 1, 0, -1 do\n"
                                 "    local m = members[i]\n"
                                 "    if r2.isTable(m) and not skip[m.InstanceId] then table.insert(plan.moves, { inst = m, rel = relativePos(m, default) }) end\n"
                                 "  end\n"
                                 "  return plan\n"
                                 "end\n"
                                 "local function sendDissolve(plan)\n"
                                 "  for _, mv in ipairs(plan.moves) do\n"
                                 "    sendPos(mv.rel)\n"
                                 "    r2.requestMoveNode(mv.inst.InstanceId, '', -1, plan.default.InstanceId, 'Components', -1)\n"
                                 "  end\n"
                                 "  r2.requestEraseNode(plan.holder.InstanceId, '', -1)\n"
                                 "end\n"
                                 "-- the frame of the scenario, which the editor never deletes nor moves: the scenario, a default feature, the permanent act\n"
                                 "local function refuseFrame(inst, what)\n"
                                 "  if inst.Class == 'Scenario' or kindOf(inst.Class, 'DefaultFeature')\n"
                                 "    or (r2.Scenario and r2.Scenario:getBaseAct() and inst.InstanceId == r2.Scenario:getBaseAct().InstanceId) then\n"
                                 "    error(what .. ' is the scenario, a default feature or the permanent act, the frame of the scenario, which the editor never deletes nor moves')\n"
                                 "  end\n"
                                 "end\n"
                                 "-- the first place of an act's Features is its default feature's, and the first of the scenario's Acts the permanent\n"
                                 "-- act's: the editor reads them there (getDefaultFeature, getBaseAct)\n"
                                 "local function refuseFramePlace(owner, listName, pos, what)\n"
                                 "  if pos == 0 and ((listName == 'Features' and kindOf(owner.Class, 'Act')) or (listName == 'Acts' and owner.Class == 'Scenario')) then\n"
                                 "    error(what .. ': position 0 is the place of the ' .. (listName == 'Acts' and 'permanent act' or 'default feature') .. ', which the editor reads there')\n"
                                 "  end\n"
                                 "end\n"
                                 "-- (ring.create) the lists of a new group whose {ref = id} items are existing entities that join it, and those items\n"
                                 "local joinRefs, joining = {}, {}\n"
                                 "-- a value of an entity not made yet: its own, else its palette element's (r2.getPropertyValue follows the Base chain,\n"
                                 "-- as an instance does)\n"
                                 "local function entityValue(item, name)\n"
                                 "  if item[name] ~= nil then return item[name] end\n"
                                 "  if type(item.Base) == 'string' and r2.isInPalette(item.Base) then return r2.getPropertyValue({ Base = item.Base }, name) end\n"
                                 "  return nil\n"
                                 "end\n"
                                 "-- the lists whose items the classes name: the owner's class (or a base of it), the list, and the class its items are\n"
                                 "-- kinds of, as the editor's tools fill them (an event handler's steps and conditions, the handlers of a behavior, the\n"
                                 "-- steps of a dialog and of an activity sequence, the sequences of a behavior)\n"
                                 "local listItems = {\n"
                                 "  { 'LogicEntityAction', 'Actions', 'ActionStep' }, { 'LogicEntityAction', 'Conditions', 'ConditionStep' },\n"
                                 "  { 'LogicEntityBehavior', 'Actions', 'LogicEntityAction' }, { 'ChatStep', 'Actions', 'ChatAction' },\n"
                                 "  { 'ChatSequence', 'Components', 'ChatStep' }, { 'ActivitySequence', 'Components', 'ActivityStep' },\n"
                                 "  { 'Behavior', 'Activities', 'ActivitySequence' },\n"
                                 "}\n"
                                 "-- what a list takes from the editor's tools, or nil: a region's Points its RegionVertex, a route's its WayPoint, a\n"
                                 "-- group's Components the NPCs and creatures grouping takes (r2:testCanGroup, CAutoGroup: no object, no plant by its\n"
                                 "-- class or its SheetClient, as isBotObject and isPlant test them), a default feature's Components entities, regions and\n"
                                 "-- routes, an act's Features features, groups and dialogs, and the lists of listItems; item has Class, and Base and\n"
                                 "-- SheetClient when given\n"
                                 "local function wrongItem(ownerClass, listName, item)\n"
                                 "  if type(ownerClass) ~= 'string' then ownerClass = '' end\n"
                                 "  -- an act goes only into the scenario's Acts, and only an act goes there\n"
                                 "  if (listName == 'Acts') ~= kindOf(item.Class, 'Act') then\n"
                                 "    return listName == 'Acts' and ('Acts take acts, not ' .. tostring(item.Class)) or ('an act goes only into the Acts of the scenario, not into ' .. tostring(listName))\n"
                                 "  end\n"
                                 "  for _, rule in ipairs(listItems) do\n"
                                 "    if listName == rule[2] and kindOf(ownerClass, rule[1]) and not kindOf(item.Class, rule[3]) then\n"
                                 "      return 'the ' .. listName .. ' of a ' .. rule[1] .. ' take ' .. rule[3] .. ' components, not ' .. tostring(item.Class)\n"
                                 "    end\n"
                                 "  end\n"
                                 "  if listName == 'Components' and kindOf(ownerClass, 'DefaultFeature')\n"
                                 "    and not (kindOf(item.Class, 'Npc') or kindOf(item.Class, 'Region') or kindOf(item.Class, 'Road')) then\n"
                                 "    return 'the Components of a default feature take entities, regions and routes, not ' .. tostring(item.Class)\n"
                                 "  end\n"
                                 "  if listName == 'Features' and kindOf(ownerClass, 'Act') and (not kindOf(item.Class, 'LogicEntity') or kindOf(item.Class, 'Npc') or kindOf(item.Class, 'Act')) then\n"
                                 "    return 'the Features of an act take features, groups and dialogs (its default feature it has from its making), not ' .. tostring(item.Class)\n"
                                 "  end\n"
                                 "  if listName == 'Points' then\n"
                                 "    local want = kindOf(ownerClass, 'Road') and 'WayPoint' or 'RegionVertex'\n"
                                 "    if not kindOf(item.Class, want) then\n"
                                 "      return 'the Points of a ' .. (want == 'WayPoint' and 'route' or 'region') .. ' take ' .. want .. ' components, not ' .. tostring(item.Class)\n"
                                 "    end\n"
                                 "  elseif listName == 'Components' and kindOf(ownerClass, 'NpcGrpFeature') then\n"
                                 "    local sheet = entityValue(item, 'SheetClient')\n"
                                 "    local base = type(item.Base) == 'string' and item.Base or ''\n"
                                 "    if not kindOf(item.Class, 'Npc') or kindOf(item.Class, 'NpcPlant') or string.sub(base, 1, 27) == 'palette.entities.botobjects'\n"
                                 "      or (type(sheet) == 'string' and (r2:isNPCPlant(sheet) or r2:isBotObject(sheet))) then\n"
                                 "      return 'the Components of a group take the NPCs and creatures grouping takes (no object, no plant), not ' .. tostring(item.Class)\n"
                                 "        .. (base ~= '' and (' ' .. base) or '') .. (type(sheet) == 'string' and (' (' .. sheet .. ')') or '')\n"
                                 "    end\n"
                                 "  end\n"
                                 "  return nil\n"
                                 "end\n"
                                 "-- the Category and SubCategory of an entity, which the members of a group share (r2:testCanGroup, CAutoGroup)\n"
                                 "local function entityKind(item)\n"
                                 "  return tostring(entityValue(item, 'Category')), tostring(entityValue(item, 'SubCategory'))\n"
                                 "end\n"
                                 "-- what a property holds, by the type its class declares, else by what it holds now: 'list' (Table), 'sub' and its\n"
                                 "-- class (a sub-object: Position, Behavior...), or nil for a value\n"
                                 "local function shapeOf(ptype, cur)\n"
                                 "  if ptype == 'Table' then return 'list' end\n"
                                 "  if ptype ~= nil and r2.Classes[ptype] ~= nil then return 'sub', ptype end\n"
                                 "  if ptype ~= 'Number' and ptype ~= 'String' and ptype ~= 'RefId' and r2.isTable(cur) and not r2.isRefId(cur) then\n"
                                 "    if cur.Class == nil then return 'list' end\n"
                                 "    return 'sub', cur.Class\n"
                                 "  end\n"
                                 "  return nil\n"
                                 "end\n"
                                 "-- (ring.create) the Positions whose height was given, by the caller or by the createComponent of a feature, and the\n"
                                 "-- place in the caller's values of each component made from them\n"
                                 "local heightGiven = {}\n"
                                 "local fromValues = {}\n"
                                 "local fill\n"
                                 "local function toRing(v, path, ptype, cur)\n"
                                 "  local shape, subClass = shapeOf(ptype, cur)\n"
                                 "  if type(v) ~= 'table' or isRef(v) then\n"
                                 "    local what = isRef(v) and 'a reference' or ('the ' .. type(v) .. ' ' .. tostring(v))\n"
                                 "    if shape == 'list' then error(path .. ': a list, which takes an array, not ' .. what) end\n"
                                 "    if shape == 'sub' then error(path .. ': a sub-object (' .. tostring(subClass) .. '), which takes an object of values, not ' .. what) end\n"
                                 "    if ptype == 'RefId' then\n"
                                 "      if isRef(v) then return r2.RefId(v.ref) end\n"
                                 "      if type(v) == 'string' then return r2.RefId(v) end\n"
                                 "      error(path .. ': a reference, which takes an instance id or {ref = id}, not ' .. what)\n"
                                 "    end\n"
                                 "    if isRef(v) then\n"
                                 "      if ptype ~= nil then error(path .. ': a ' .. tostring(ptype) .. ' property, which takes no reference') end\n"
                                 "      return r2.RefId(v.ref)\n"
                                 "    end\n"
                                 "    if (ptype == 'Number' and type(v) ~= 'number') or (ptype == 'String' and type(v) ~= 'string') then\n"
                                 "      error(path .. ': a ' .. ptype .. ' property, which takes a ' .. string.lower(ptype) .. ', not ' .. what)\n"
                                 "    end\n"
                                 "    return v\n"
                                 "  end\n"
                                 "  if type(v.Class) ~= 'string' then error(path .. ': an object here needs Class (a new component) or ref (a reference)') end\n"
                                 "  if shape == 'list' then error(path .. ': a list, which takes an array of components, not one component') end\n"
                                 "  if shape == 'sub' and not kindOf(v.Class, subClass) then error(path .. ': a sub-object of class ' .. tostring(subClass) .. ', not ' .. v.Class) end\n"
                                 "  if ptype == 'RefId' or ptype == 'Number' or ptype == 'String' then error(path .. ': a ' .. ptype .. ' property, which takes no component') end\n"
                                 "  if kindOf(v.Class, 'Npc') and not (type(v.Base) == 'string' and r2.isInPalette(v.Base)) then\n"
                                 "    error(path .. ': an entity needs Base, a palette element id (ring.palette lists them): the editor never makes one without, not ' .. tostring(v.Base))\n"
                                 "  end\n"
                                 "  local c = newComponent(v.Class, path)\n"
                                 "  fromValues[c] = path\n"
                                 "  fill(c, v, path)\n"
                                 "  return c\n"
                                 "end\n"
                                 "fill = function(inst, values, path)\n"
                                 "  for k, v in pairs(values) do\n"
                                 "    if k ~= 'Class' then\n"
                                 "      local where = path .. '.' .. tostring(k)\n"
                                 "      if k == 'Ghosts' then error(where .. ': the editor fills Ghosts with local nodes only, which no request reaches') end\n"
                                 "      local cur = inst[k]\n"
                                 "      if type(v) == 'table' and not isRef(v) and type(v.Class) ~= 'string' then\n"
                                 "        if r2.isRefId(cur) then error(where .. ': a reference, which takes an instance id or {ref = id}') end\n"
                                 "        if type(cur) ~= 'table' then error(where .. ': not a sub-object nor a list of the component') end\n"
                                 "        if v[1] ~= nil then\n"
                                 "          if cur.Class ~= nil then error(where .. ': a sub-object, which takes an object of values, not a list') end\n"
                                 "          for i, item in ipairs(v) do\n"
                                 "            local at = where .. '[' .. (i - 1) .. ']'\n"
                                 "            if joinRefs[cur] and isRef(item) then\n"
                                 "              table.insert(joining, { id = item.ref, at = at })\n"
                                 "            else\n"
                                 "              if componentLists[k] then\n"
                                 "                if type(item) ~= 'table' or isRef(item) or type(item.Class) ~= 'string' then\n"
                                 "                  error(at .. ': ' .. tostring(k) .. ' holds components, which an object with Class makes, not ' .. (isRef(item) and 'a reference' or ('the ' .. type(item) .. ' ' .. tostring(item))))\n"
                                 "                end\n"
                                 "                local wrong = wrongItem(inst.Class, k, item)\n"
                                 "                if wrong then error(at .. ': ' .. wrong) end\n"
                                 "              end\n"
                                 "              table.insert(cur, toRing(item, at))\n"
                                 "            end\n"
                                 "          end\n"
                                 "        elseif next(v) ~= nil then\n"
                                 "          if cur.Class == nil then error(where .. ': a list, which takes an array of components, not an object') end\n"
                                 "          fill(cur, v, where)\n"
                                 "        end\n"
                                 "      else\n"
                                 "        inst[k] = toRing(v, where, propType(inst, k), cur)\n"
                                 "      end\n"
                                 "      if k == 'Position' and type(v) == 'table' and v.z ~= nil and type(inst[k]) == 'table' then heightGiven[inst[k]] = true end\n"
                                 "    end\n"
                                 "  end\n"
                                 "end\n";

void methodRingSet(CCtrlCall &call)
{
	if (!requireEdition(call))
		return;
	// value is required by the schema: a missing one or a null is refused before this, as nothing would be requested
	if (!finiteNumbers(call.getArgs().get("value")))
	{
		call.fail("value is not a finite number");
		return;
	}
	CJsonValue args = CJsonValue::array();
	args.push(call.getArgs().get("id"));
	args.push(call.getArgs().get("property"));
	args.push(call.getArgs().get("value"));
	ringLua(call, s_RingValues,
	    "local id, prop, value = ...\n"
	    "local inst = r2:getInstanceFromId(id)\n"
	    "if not inst then error('no instance ' .. tostring(id)) end\n"
	    "refuseGhost(inst, tostring(id))\n"
	    "if type(value) == 'table' and not isRef(value) then error('value: a string, a number or {ref = id}; ring.create makes components') end\n"
	    "local v = toRing(value, 'value', propType(inst, prop), inst[prop])\n"
	    "r2.requestNewAction('Set ' .. tostring(prop))\n"
	    "r2.requestSetNode(id, prop, v)\n"
	    "return { id = id, property = prop, requested = true }\n",
	    args);
}

void methodRingCreate(CCtrlCall &call)
{
	if (!requireEdition(call))
		return;
	if (!finiteNumbers(call.getArgs().get("values")) || !finiteNumbers(call.getArgs().get("args")))
	{
		call.fail("values or args holds a number that is not finite");
		return;
	}
	if (!call.getArgs().get("args").isNull() && !call.getArgs().get("args").isArray())
	{
		call.fail("args is a list of the arguments of the feature's createComponent after x and y");
		return;
	}
	// a null in a list of the values would end that list in Lua, and lose what follows it without a word
	std::string nullPlace;
	if (findNullItem(call.getArgs().get("values"), "values", nullPlace))
	{
		call.fail(nullPlace + " is null, which a list of the values cannot hold: it holds components, references or values");
		return;
	}
	// the schema has checked the types: class, base, parent and property are strings, values an object
	CJsonValue args = CJsonValue::array();
	args.push(CJsonValue(call.getArgs().get("class").getString()));
	args.push(CJsonValue(call.getArgs().get("base").getString()));
	args.push(CJsonValue(call.getArgs().get("parent").getString()));
	args.push(CJsonValue(call.getArgs().get("property").getString()));
	args.push(CJsonValue((sint64)call.getArgs().get("position").getInt(-1)));
	args.push(call.getArgs().get("values").isObject() ? call.getArgs().get("values") : CJsonValue::object());
	args.push(call.getArgs().get("args").isArray() ? call.getArgs().get("args") : CJsonValue::array());
	// the count of args, for a null among them: Lua's length of the table stops at the first one
	args.push(CJsonValue((sint64)(call.getArgs().get("args").isArray() ? call.getArgs().get("args").size() : 0)));
	// the most points the drawing and new vertex tools give a region or a route, and the fewest the drawing tool makes
	// a route and a region with
	args.push(CJsonValue((sint64)R2::CToolDrawPrim::PrimMaxNumPoints));
	args.push(CJsonValue((sint64)R2::CToolDrawPrim::RoadMinNumPoints));
	args.push(CJsonValue((sint64)R2::CToolDrawPrim::RegionMinNumPoints));
	// an entity of the scenario is made as the palette tool makes it (CToolCreateEntity): the class the palette
	// element names (a creature's is NpcCreature or NpcPlant), Base the element, the element's name; without a base
	// the editor cannot display it. A custom NPC (the civilians) gets the editor's random look of its element. A
	// feature (TalkTo, Timer, ZoneTrigger...) is made by its own createComponent at x, y, as its palette tool makes it,
	// with the parts it needs (a zone, a Base), from arguments checked as its form bounds them. Each goes where the
	// editor's tools put it and is named as they name it: a feature, a dialog (ChatSequence, which has no
	// createComponent) and a group into the current act's Features, a region and a route into the permanent act's
	// default feature.
	ringLua(call, s_RingValues,
	    "local class, base, parent, prop, pos, values, extra, nextra, maxPoints, roadMinPoints, regionMinPoints = ...\n"
	    "local botObject = string.sub(base, 1, 27) == 'palette.entities.botobjects'\n"
	    "local creator, featureComponent\n"
	    "if class ~= '' then\n"
	    "  for _, f in pairs(r2.Features) do\n"
	    "    if type(f) == 'table' and type(f.Components) == 'table' and f.Components[class] ~= nil then\n"
	    "      creator = f.Components[class].createComponent or f.createComponent\n"
	    "      if creator then featureComponent = f.Components[class] break end\n"
	    "    end\n"
	    "  end\n"
	    "end\n"
	    "if creator and base ~= '' then error(class .. ' is a feature: it is made by its class, without base') end\n"
	    "local grouped = class == 'NpcGrpFeature'\n"
	    "local drawn = class == 'Region' or class == 'Road'\n"
	    "local zoned = class == 'ZoneTrigger' or class == 'BanditCamp' or class == 'Fauna'\n"
	    "-- where the editor puts it: a feature and a dialog where their tools put them, and a group where grouping puts a new\n"
	    "-- one (CAutoGroup::group, r2:group), into the current act's Features; an entity into the current act's default\n"
	    "-- feature and an object into the permanent act's, as the palette puts them; a region and a route into the permanent\n"
	    "-- act's default feature, as the drawing tool puts them (CToolDrawPrim::commit)\n"
	    "local actLevel = creator ~= nil or class == 'ChatSequence' or grouped\n"
	    "local parentId, property = parent, prop\n"
	    "if parentId == '' then\n"
	    "  if actLevel then\n"
	    "    parentId = r2.Scenario:getCurrentAct().InstanceId\n"
	    "  else\n"
	    "    local act = (botObject or drawn) and r2.Scenario:getBaseAct() or r2.Scenario:getCurrentAct()\n"
	    "    parentId = act.Features[0].InstanceId\n"
	    "  end\n"
	    "end\n"
	    "local parentInst = r2:getInstanceFromId(parentId)\n"
	    "if not parentInst then error('no parent instance ' .. tostring(parentId)) end\n"
	    "refuseGhost(parentInst, 'the parent ' .. tostring(parentId))\n"
	    "if property == '' then\n"
	    "  -- a point goes into the Points of its region or route, as the new vertex tool puts it\n"
	    "  if (class == 'RegionVertex' or class == 'WayPoint') and ownList(parentInst, 'Points') then\n"
	    "    property = 'Points'\n"
	    "  else\n"
	    "    property = actLevel and 'Features' or 'Components'\n"
	    "  end\n"
	    "end\n"
	    "-- the world position of the parent, which the positions below it are relative to\n"
	    "local offX, offY, offZ = 0, 0, 0\n"
	    "if parentInst.getWorldPos then\n"
	    "  local wp = parentInst:getWorldPos()\n"
	    "  if type(wp) == 'table' and type(wp.x) == 'number' then offX, offY, offZ = wp.x, wp.y, tonumber(wp.z) or 0 end\n"
	    "end\n"
	    "-- the parent holds it in a list of that name among its own attributes, at a place the list has (-1 the end): the\n"
	    "-- scenario service drops an insert into anything else with a line in its log only\n"
	    "if property == 'Ghosts' then error('Ghosts: the editor fills it with local nodes only, which no request reaches') end\n"
	    "local list = ownList(parentInst, property)\n"
	    "if not list then error(tostring(parentId) .. ' has no list ' .. tostring(property) .. ' to put it in') end\n"
	    "if pos < -1 or pos > list.Size then\n"
	    "  error('position ' .. tostring(pos) .. ' is not in ' .. tostring(parentId) .. '.' .. tostring(property) .. ', which has ' .. tostring(list.Size) .. ' items (-1 is the end)')\n"
	    "end\n"
	    "refuseFramePlace(parentInst, property, pos, tostring(parentId) .. '.' .. tostring(property))\n"
	    "-- the drawing and new vertex tools give a region or a route maxPoints points at most (CToolDrawPrim::PrimMaxNumPoints)\n"
	    "if property == 'Points' and list.Size >= maxPoints then\n"
	    "  error(tostring(parentId) .. ' has ' .. list.Size .. ' points, the most the editor\\'s tools give a region or a route')\n"
	    "end\n"
	    "local elt\n"
	    "-- the palette element is given as base, and tested: values.Base would replace it untested\n"
	    "if base ~= '' and values.Base ~= nil then error('values.Base: base gives the palette element already, ' .. base) end\n"
	    "if base ~= '' then\n"
	    "  if not r2.isInPalette(base) then error('no palette element ' .. base .. '; ring.palette lists them') end\n"
	    "  elt = r2.getPaletteElement(base)\n"
	    "  if class == '' then\n"
	    "    class = (elt and elt.Class) or 'Npc'\n"
	    "    if string.sub(base, 1, 26) == 'palette.entities.creatures' then\n"
	    "      class = 'NpcCreature'\n"
	    "      if elt and elt.SheetClient and r2:isNPCPlant(elt.SheetClient) then class = 'NpcPlant' end\n"
	    "    end\n"
	    "  end\n"
	    "elseif class == '' or class == 'Npc' or class == 'NpcCreature' or class == 'NpcPlant' or class == 'NpcCustom' then\n"
	    "  error('an entity needs base, a palette element id (ring.palette lists them): the editor never makes one without')\n"
	    "end\n"
	    "-- what goes in a region's or a route's Points or in a group, as the tools put it there\n"
	    "local wrong = wrongItem(parentInst.Class, property, { Class = class, Base = base ~= '' and base or values.Base, SheetClient = values.SheetClient })\n"
	    "if wrong then error(tostring(parentId) .. '.' .. tostring(property) .. ': ' .. wrong) end\n"
	    "-- an act names the Location of the scenario it takes place in, as the act tool gives it one (r2.acts:createAct): the\n"
	    "-- editor's deletion of an act, its properties and the translation read it\n"
	    "if class == 'Act' then\n"
	    "  local location = type(values.LocationId) == 'string' and r2:getInstanceFromId(values.LocationId) or nil\n"
	    "  local locations = r2.Scenario and ownList(r2.Scenario, 'Locations')\n"
	    "  if not (location and location.Class == 'Location' and locations and holds(locations, location)) then\n"
	    "    error('values.LocationId: an act names a Location of the scenario (its Locations), as the act tool gives it one, not ' .. tostring(values.LocationId))\n"
	    "  end\n"
	    "end\n"
	    "-- the arguments of a feature's createComponent after x and y, as its palette tool and its form give them, within the\n"
	    "-- form's bounds: what each is, its kind, its bounds or its palette branch, and whether it may be left out; the other\n"
	    "-- features take none\n"
	    "local featureArgs = {\n"
	    "  BanditCamp = { { 'the count of bandits', 'integer', 1, 12 }, { 'the race (0 Fyros, 1 Matis, 2 Tryker, 3 Zorai)', 'integer', 0, 3 },\n"
	    "    { 'the level (0 for 20, 1 for 70, 2 for 120, 3 for 170, 4 for 220)', 'integer', 0, 4 } },\n"
	    "  Fauna = { { 'the count of carnivores', 'integer', 1, 12 }, { 'the carnivore', 'creature', 'creatures_predators' }, { 'the name of the carnivores', 'text' },\n"
	    "    { 'the count of herbivores', 'integer', 1, 12 }, { 'the herbivore', 'creature', 'creatures_passive' }, { 'the name of the herbivores', 'text' } },\n"
	    "  Creature = { { 'the count of creatures', 'integer', 1, 12 }, { 'the creature', 'creature' }, { 'the name of the creatures', 'text' },\n"
	    "    { 'the sleep zone', 'region' }, { 'the food zone', 'region' } },\n"
	    "  Counter = { { 'the value it starts from', 'integer', 1 }, { 'the value it triggers at', 'integer', 0 } },\n"
	    "  Timer = { { 'the seconds', 'integer', 0, 999, true }, { 'the minutes', 'integer', 0, 120, true }, { 'cyclic (0 or 1)', 'integer', 0, 1, true } },\n"
	    "}\n"
	    "-- the ecosystems the Fauna form offers (its Lakes is Lacustre in the palette)\n"
	    "local formEcosystems = { Desert = true, Forest = true, Jungle = true, Lacustre = true, PrimeRoots = true, Goo = true }\n"
	    "if creator then\n"
	    "  local spec = featureArgs[class] or {}\n"
	    "  if nextra > #spec then error(class .. ' takes ' .. #spec .. ' args after x and y, not ' .. nextra) end\n"
	    "  for i, a in ipairs(spec) do\n"
	    "    local v, where = extra[i], 'args[' .. (i - 1) .. '], ' .. a[1]\n"
	    "    if v == nil then\n"
	    "      if not a[5] then error(where .. ', is required') end\n"
	    "    elseif a[2] == 'integer' then\n"
	    "      if type(v) ~= 'number' or v ~= math.floor(v) then error(where .. ', is an integer, not ' .. tostring(v)) end\n"
	    "      if v < a[3] or (a[4] ~= nil and v > a[4]) then\n"
	    "        error(where .. ', is ' .. (a[4] ~= nil and ('from ' .. a[3] .. ' to ' .. a[4]) or ('at least ' .. a[3])) .. ', not ' .. tostring(v))\n"
	    "      end\n"
	    "    elseif a[2] == 'text' then\n"
	    "      if type(v) ~= 'string' or v == '' then error(where .. ', is a text') end\n"
	    "    elseif a[2] == 'creature' then\n"
	    "      local found = type(v) == 'string' and r2.isInPalette(v) and string.sub(v, 1, 26) == 'palette.entities.creatures'\n"
	    "      if found and a[3] then\n"
	    "        -- one the form can list: of its branch of the palette, allowed by the Ring access, of an ecosystem and a level\n"
	    "        -- its choices hold\n"
	    "        local entries = r2.Palette.Entries.creature and r2.Palette.Entries.creature[a[3]]\n"
	    "        found = false\n"
	    "        for _, e in pairs(entries and entries.instances or {}) do\n"
	    "          if e.Id == v then found = true end\n"
	    "        end\n"
	    "        local e = found and r2.getPaletteElement(v)\n"
	    "        found = e and e.RingAccess and r2.RingAccess.testAccess(e.RingAccess) and formEcosystems[e.Ecosystem]\n"
	    "          and type(e.Level) == 'number' and e.Level >= 1 and e.Level <= 250\n"
	    "      end\n"
	    "      if not found then\n"
	    "        error(where .. ', is ' .. (a[3] and ('a creature the Fauna form lists (r2.Palette.Entries.creature.' .. a[3] .. ', allowed by the Ring access, of the form\\'s ecosystems and levels 1 to 250)')\n"
	    "          or 'a palette element of the creatures') .. ', not ' .. tostring(v))\n"
	    "      end\n"
	    "    elseif a[2] == 'region' then\n"
	    "      local zone = type(v) == 'string' and r2:getInstanceFromId(v)\n"
	    "      if not zone or not zone:isKindOf('Region') then error(where .. ', is the instance id of a region, not ' .. tostring(v)) end\n"
	    "    end\n"
	    "  end\n"
	    "  if class == 'BanditCamp' then\n"
	    "    -- the form offers the levels whose bandits the palette has and the Ring access allows (updateBanditCampEnum)\n"
	    "    local id = 'palette.entities.npcs.bandits.' .. featureComponent.RacesId[extra[2] + 1] .. '_melee_dd_' .. featureComponent.LevelsId[extra[3] + 1]\n"
	    "    local e = r2.isInPalette(id) and r2.getPaletteElement(id)\n"
	    "    if not (e and e.RingAccess and r2.RingAccess.testAccess(e.RingAccess)) then\n"
	    "      error('args[2], the level: the form offers no bandits of that race and level (' .. id .. ' is not in the palette, or the Ring access does not allow it)')\n"
	    "    end\n"
	    "  end\n"
	    "end\n"
	    "-- the room left, as the palette tools test it (r2:getLeftQuota, r2:checkAiQuota, r2:checkStaticQuota), for what it\n"
	    "-- makes and the entities its values hold (a group's members): an object on the static quota, the others on the AI\n"
	    "-- quota; a feature as its tool counts it, a bandit camp its bandits, a fauna feature its herds and itself, the others\n"
	    "-- one, and these tools only test that the smaller of the two quotas is not spent (r2:getLeftQuota() <= 0). The tools\n"
	    "-- of TalkTo, RewardProvider, NpcInteraction, SceneryObjectInteraction and SceneryObjectInteractionTaskStep warn and\n"
	    "-- never refuse (they drop what r2:checkAiQuota returns): those are refused on the AI quota all the same, as the act\n"
	    "-- has no room for them\n"
	    "local smallerQuota = { HuntTask = true, KillNpc = true, LootSpawner = true, ProximityDialog = true, Quest = true, SceneryObjectRemover = true,\n"
	    "  TargetMob = true, VisitZone = true }\n"
	    "local needAi, needStatic = 0, 0\n"
	    "local function countEntities(v)\n"
	    "  if type(v) ~= 'table' or isRef(v) then return end\n"
	    "  if type(v.Class) == 'string' and kindOf(v.Class, 'Npc') then\n"
	    "    if type(v.Base) == 'string' and string.sub(v.Base, 1, 27) == 'palette.entities.botobjects' then needStatic = needStatic + 1 else needAi = needAi + 1 end\n"
	    "  end\n"
	    "  for _, sub in pairs(v) do countEntities(sub) end\n"
	    "end\n"
	    "for k, v in pairs(values) do\n"
	    "  if k ~= 'Class' then countEntities(v) end\n"
	    "end\n"
	    "local left, leftAi, leftStatic = r2:getLeftQuota()\n"
	    "if base ~= '' then\n"
	    "  if botObject then needStatic = needStatic + 1 else needAi = needAi + 1 end\n"
	    "elseif creator then\n"
	    "  if smallerQuota[class] then\n"
	    "    if left < 1 then error('no room left in the act: ' .. math.floor(left) .. ' of the smaller of its AI and static quotas, which the tool of ' .. class .. ' tests') end\n"
	    "  elseif class == 'BanditCamp' then needAi = needAi + extra[1]\n"
	    "  elseif class == 'Fauna' then needAi = needAi + extra[1] + extra[4] + 1\n"
	    "  else needAi = needAi + 1 end\n"
	    "end\n"
	    "if needAi > 0 and leftAi < needAi then error('no room left in the act for ' .. needAi .. ' more of its AI quota (' .. math.floor(leftAi) .. ' left)') end\n"
	    "if needStatic > 0 and leftStatic < needStatic then error('no room left in the act for ' .. needStatic .. ' more objects (' .. math.floor(leftStatic) .. ' left of its static quota)') end\n"
	    "local p = values.Position\n"
	    "local at = type(p) == 'table' and not isRef(p) and p.Class == nil and type(p.x) == 'number' and type(p.y) == 'number'\n"
	    "local stands = base ~= '' or creator ~= nil or class == 'ChatSequence'\n"
	    "if stands and not at then error('values.Position {x, y}: where it stands') end\n"
	    "-- the heights a feature's createComponent gives what it makes are its tool's\n"
	    "local function markHeights(node, depth)\n"
	    "  if depth > 20 then error('the createComponent of ' .. class .. ' made components nested deeper than 20 levels') end\n"
	    "  for k, v in pairs(node) do\n"
	    "    if type(v) == 'table' and not r2.isRefId(v) then\n"
	    "      if k == 'Position' then heightGiven[v] = true else markHeights(v, depth + 1) end\n"
	    "    end\n"
	    "  end\n"
	    "end\n"
	    "local inst\n"
	    "if creator then\n"
	    "  -- made at its place in the world, as its tool makes it (its ground, and what it makes that does not inherit its\n"
	    "  -- position, are taken there), then stored relative to the parent\n"
	    "  inst = creator(offX + p.x, offY + p.y, (table.unpack or unpack)(extra, 1, nextra))\n"
	    "  if type(inst) ~= 'table' or inst.InstanceId == nil then error('the createComponent of ' .. class .. ' made nothing') end\n"
	    "  if inst.InheritPos ~= 0 then\n"
	    "    inst.Position.x, inst.Position.y = inst.Position.x - offX, inst.Position.y - offY\n"
	    "    inst.Position.z = (tonumber(inst.Position.z) or 0) - offZ\n"
	    "  end\n"
	    "  markHeights(inst, 0)\n"
	    "  if p.z ~= nil then values.Position = { z = p.z } else values.Position = nil end\n"
	    "else\n"
	    "  if class == 'NpcCustom' then\n"
	    "    -- the palette tool copies the look of the entity it shows while placing; without one the editor's own random\n"
	    "    -- look of the element is taken, as a bandit camp makes its bandits\n"
	    "    inst = r2:randomNPC(base)\n"
	    "  else\n"
	    "    inst = newComponent(class, 'class')\n"
	    "  end\n"
	    "  -- an act has its default feature from its making, at the first place of its Features (r2.acts:createAct)\n"
	    "  if class == 'Act' then table.insert(inst.Features, newComponent('DefaultFeature', 'the default feature of the act')) end\n"
	    "  -- a new group takes existing entities as {ref = id} in its Components (see below)\n"
	    "  if grouped then joinRefs[inst.Components] = true end\n"
	    "  if base ~= '' and class ~= 'NpcCustom' then\n"
	    "    inst.Base = base\n"
	    "    inst.Name = r2.PaletteIdToTranslation[base] or class\n"
	    "    -- as the palette names them: a creature keeps its name, the others get a number\n"
	    "    if string.sub(base, 1, 26) ~= 'palette.entities.creatures' then inst.Name = r2:genInstanceName(inst.Name) end\n"
	    "  elseif class == 'ChatSequence' then\n"
	    "    -- as the dialog tool makes one (r2.dialogs:newSequenceInst)\n"
	    "    inst.Base = r2.Translator.getDebugBase('palette.entities.botobjects.dialog')\n"
	    "    inst.Name = r2:genInstanceName(i18n.get('uiR2EDDialog'))\n"
	    "  elseif grouped then\n"
	    "    -- as grouping names a new group (r2:group), from the kind of its first member, new or joining\n"
	    "    local first = type(values.Components) == 'table' and values.Components[1]\n"
	    "    if isRef(first) then first = r2:getInstanceFromId(first.ref) end\n"
	    "    local kindName = r2.isTable(first) and type(first.Base) == 'string' and r2.PaletteIdToGroupTranslation[first.Base] or nil\n"
	    "    local groupName = i18n.get('uiR2EDNameGroup')\n"
	    "    if kindName ~= nil then groupName = kindName .. ' ' .. groupName end\n"
	    "    inst.Name = r2:genInstanceName(groupName)\n"
	    "  elseif drawn then\n"
	    "    -- as the drawing tool names them\n"
	    "    inst.Name = r2:genInstanceName(i18n.get(class == 'Road' and 'uiR2EDNameBotRoad' or 'uiR2EDNameBotRegion'))\n"
	    "  end\n"
	    "end\n"
	    "fill(inst, values, 'values')\n"
	    "if class == 'NpcCustom' and elt and (elt.SheetModel or '') ~= '' then\n"
	    "  -- the combat sheet that goes with the weapons it holds, as the palette tool sets it (r2:searchSheet)\n"
	    "  local sheet = r2:searchSheet(r2.getPropertyValue(inst, 'Equipment'), inst.WeaponRightHand, inst.WeaponLeftHand, r2.getPropertyValue(inst, 'Sheet'), elt.SheetModel)\n"
	    "  if sheet == '' then error('no combat sheet of ' .. base .. ' goes with the weapons it holds') end\n"
	    "  inst.Sheet = sheet\n"
	    "end\n"
	    "-- the position tests of the palette and drawing tools (r2:isValidPos, r2:isValidPoly), on ground the AI can use:\n"
	    "-- what stands in the world, a feature and a dialog where it is put, an entity given in values, every point of a\n"
	    "-- region or a route, and the zones of a trigger zone, a bandit camp or a herd, inside and at every point (their\n"
	    "-- palette tools test them; the other features' tools test their own position only). What is tested stands on the\n"
	    "-- ground: a height not given is the ground's at its place in the world, relative to what holds it, since the AI\n"
	    "-- service puts a bot or a point on the layer nearest to its height. A region or a route has maxPoints points at most,\n"
	    "-- and the members of a group stay within r2.MaxGroupRadius of each other, as grouping and the move tool keep them\n"
	    "-- (r2:testCanGroup, r2.checkGroupDistance)\n"
	    "local bad = {}\n"
	    "local groups = {}\n"
	    "local function test(x, y, path)\n"
	    "  if not r2:isValidPos(x, y) then table.insert(bad, string.format('%s at %.1f, %.1f', path, x, y)) end\n"
	    "end\n"
	    "local function walk(node, ox, oy, oz, path, depth)\n"
	    "  if depth > 20 then error(path .. ': nested deeper than 20 levels, past what the position tests follow') end\n"
	    "  local p = node.Position\n"
	    "  if type(p) == 'table' and not r2.isRefId(p) then\n"
	    "    if type(p.x) ~= 'number' or type(p.y) ~= 'number' then error(path .. '.Position: x and y are numbers, which the position tests need') end\n"
	    "    if node.InheritPos == 0 then ox, oy, oz = 0, 0, 0 end\n"
	    "    local wx, wy = ox + p.x, oy + p.y\n"
	    "    local tested\n"
	    "    if depth == 0 then\n"
	    "      -- a point added to a region or a route on its own is tested as the new vertex tool tests it\n"
	    "      tested = stands or class == 'RegionVertex' or class == 'WayPoint'\n"
	    "    elseif (drawn or zoned) and (node.Class == 'RegionVertex' or node.Class == 'WayPoint') then\n"
	    "      tested = true\n"
	    "    else\n"
	    "      tested = creator == nil and type(node.Class) == 'string' and kindOf(node.Class, 'Npc')\n"
	    "    end\n"
	    "    if tested then\n"
	    "      test(wx, wy, path)\n"
	    "      if not heightGiven[p] then p.z = r2:snapZToGround(wx, wy) - oz end\n"
	    "    end\n"
	    "    ox, oy, oz = wx, wy, oz + (tonumber(p.z) or 0)\n"
	    "  end\n"
	    "  if (node.Class == 'Region' or node.Class == 'Road') and type(node.Points) == 'table' then\n"
	    "    -- the drawing tool commits a route with roadMinPoints points at least, a region with regionMinPoints\n"
	    "    -- (CToolDrawPrim::canTerminate), and stops at maxPoints\n"
	    "    local fewest = node.Class == 'Road' and roadMinPoints or regionMinPoints\n"
	    "    if #node.Points < fewest then\n"
	    "      error(path .. '.Points: ' .. #node.Points .. ' points, fewer than the ' .. fewest .. ' the editor\\'s drawing tool makes a ' .. (node.Class == 'Road' and 'route' or 'region') .. ' with')\n"
	    "    end\n"
	    "    if #node.Points > maxPoints then\n"
	    "      error(path .. '.Points: ' .. #node.Points .. ' points, more than the ' .. maxPoints .. ' the editor\\'s drawing tool gives a region or a route')\n"
	    "    end\n"
	    "  end\n"
	    "  if node.Class == 'NpcGrpFeature' and type(node.Components) == 'table' then table.insert(groups, { node = node, path = path }) end\n"
	    "  if zoned and node.Class == 'Region' and type(node.Points) == 'table' then\n"
	    "    local poly = {}\n"
	    "    for _, v in ipairs(node.Points) do\n"
	    "      if type(v.Position) == 'table' then table.insert(poly, CVector2f(ox + v.Position.x, oy + v.Position.y)) end\n"
	    "    end\n"
	    "    if #poly >= 3 and not r2:isValidPoly(poly) then table.insert(bad, path .. ', inside the zone') end\n"
	    "  end\n"
	    "  for k, v in pairs(node) do\n"
	    "    if type(v) == 'table' and k ~= 'Position' and not r2.isRefId(v) then\n"
	    "      local sub = fromValues[v] or (type(k) == 'number' and (path .. '[' .. (k - 1) .. ']') or (path .. '.' .. tostring(k)))\n"
	    "      walk(v, ox, oy, oz, sub, depth + 1)\n"
	    "    end\n"
	    "  end\n"
	    "end\n"
	    "walk(inst, offX, offY, offZ, 'values', 0)\n"
	    "if #bad > 0 then\n"
	    "  error('off the ground the AI can use (the tops of root mounds and pillars, cliffs, the rim of the island), where the editor\\'s tools refuse it: ' .. table.concat(bad, '; '))\n"
	    "end\n"
	    "-- the existing entities given as {ref = id} in the Components of a new group join it, as grouping moves them into the\n"
	    "-- group it makes (r2:group, CAutoGroup): each once, not a ghost, an entity grouping takes, from a default feature or a\n"
	    "-- group of the group's act, keeping its place in the world; a group it leaves with fewer than two members is\n"
	    "-- dissolved, as ungrouping does\n"
	    "local joined, sources = {}, {}\n"
	    "if #joining > 0 then\n"
	    "  local groupAct = parentInst:isKindOf('Act') and parentInst or parentInst:getParentAct()\n"
	    "  local gx, gy, gz = inst.Position.x, inst.Position.y, tonumber(inst.Position.z) or 0\n"
	    "  if inst.InheritPos ~= 0 then gx, gy, gz = gx + offX, gy + offY, gz + offZ end\n"
	    "  local seen = {}\n"
	    "  for _, j in ipairs(joining) do\n"
	    "    local m = r2:getInstanceFromId(j.id)\n"
	    "    if not m then error(j.at .. ': no instance ' .. tostring(j.id)) end\n"
	    "    if seen[m.InstanceId] then error(j.at .. ': ' .. tostring(m.InstanceId) .. ' is given twice') end\n"
	    "    seen[m.InstanceId] = true\n"
	    "    refuseGhost(m, j.at .. ', ' .. tostring(j.id) .. ',')\n"
	    "    local wrong = wrongItem('NpcGrpFeature', 'Components', { Class = m.Class, Base = m.Base, SheetClient = m.SheetClient })\n"
	    "    if wrong then error(j.at .. ': ' .. wrong) end\n"
	    "    local from = m.ParentInstance\n"
	    "    if not (from and from.isKindOf and (from:isKindOf('DefaultFeature') or from:isKindOf('NpcGrpFeature'))) then\n"
	    "      error(j.at .. ': ' .. tostring(j.id) .. ' is in neither a default feature nor a group, where grouping takes an entity from')\n"
	    "    end\n"
	    "    local fromAct = from:getParentAct()\n"
	    "    if not (fromAct and groupAct and fromAct.InstanceId == groupAct.InstanceId) then\n"
	    "      error(j.at .. ': ' .. tostring(j.id) .. ' is in another act than the group')\n"
	    "    end\n"
	    "    local entry = { inst = m, from = from, path = j.at .. ' (' .. tostring(j.id) .. ')', pos = { x = m.Position.x, y = m.Position.y } }\n"
	    "    if m.InheritPos ~= 0 then\n"
	    "      local wp = m:getWorldPos()\n"
	    "      local x, y, z = wp.x - gx, wp.y - gy, wp.z - gz\n"
	    "      entry.rel = { id = m.Position.InstanceId, x = x, y = y, z = z, same = m.Position.x == x and m.Position.y == y and m.Position.z == z }\n"
	    "      entry.pos = entry.rel\n"
	    "    end\n"
	    "    table.insert(joined, entry)\n"
	    "    if from:isKindOf('NpcGrpFeature') then\n"
	    "      local s = sources[from.InstanceId]\n"
	    "      if not s then\n"
	    "        s = { group = from, leaving = 0 }\n"
	    "        sources[from.InstanceId] = s\n"
	    "      end\n"
	    "      s.leaving = s.leaving + 1\n"
	    "    end\n"
	    "  end\n"
	    "end\n"
	    "-- the groups the joining entities leave with fewer than two members, which the action dissolves\n"
	    "local dissolving = {}\n"
	    "for _, s in pairs(sources) do\n"
	    "  if ownList(s.group, 'Components').Size - s.leaving < 2 then\n"
	    "    -- in the editor's order (r2:group): the group is dissolved first, all its members to the default feature of the\n"
	    "    -- act, its joining ones included, which then move from there into the new group\n"
	    "    s.plan = planDissolve(s.group, ownList(s.group, 'Components'), {})\n"
	    "    table.insert(dissolving, s)\n"
	    "  end\n"
	    "end\n"
	    "for _, entry in ipairs(joined) do\n"
	    "  for _, s in ipairs(dissolving) do\n"
	    "    if entry.from.InstanceId == s.group.InstanceId and entry.rel then entry.rel.same = false end\n"
	    "  end\n"
	    "end\n"
	    "-- the new group's parent stays clear of what the action moves and erases: not a joining entity nor below one (that\n"
	    "-- entity's move would be a move below itself), not a group the action dissolves nor below one (that group's erase would\n"
	    "-- take the new group with it)\n"
	    "local up = parentInst\n"
	    "while up do\n"
	    "  for _, entry in ipairs(joined) do\n"
	    "    if up.InstanceId == entry.inst.InstanceId then\n"
	    "      error('the parent ' .. tostring(parentId) .. ' is ' .. tostring(up.InstanceId) .. ' or below it, which joins the new group (' .. entry.path\n"
	    "        .. '): its move into the group would be a move below itself')\n"
	    "    end\n"
	    "  end\n"
	    "  for _, s in ipairs(dissolving) do\n"
	    "    if up.InstanceId == s.group.InstanceId then\n"
	    "      error('the parent ' .. tostring(parentId) .. ' is the group ' .. tostring(up.InstanceId) .. ' or below it, which the joining entities leave with fewer than two '\n"
	    "        .. 'members and the action dissolves: its erase would take the new group with it')\n"
	    "    end\n"
	    "  end\n"
	    "  up = up.ParentInstance\n"
	    "end\n"
	    "-- the members of each group, the new ones and those that join the new group\n"
	    "local function membersOf(g)\n"
	    "  local out = {}\n"
	    "  for j, node in ipairs(g.node.Components) do\n"
	    "    table.insert(out, { item = node, pos = node.Position, path = fromValues[node] or (g.path .. '.Components[' .. (j - 1) .. ']') })\n"
	    "  end\n"
	    "  if g.node == inst then\n"
	    "    for _, entry in ipairs(joined) do table.insert(out, { item = entry.inst, pos = entry.pos, path = entry.path }) end\n"
	    "  end\n"
	    "  return out\n"
	    "end\n"
	    "-- a group has two members at least: grouping makes it of two, and ungrouping dissolves one left with fewer\n"
	    "for _, g in ipairs(groups) do\n"
	    "  local count = #membersOf(g)\n"
	    "  if count < 2 then\n"
	    "    error(g.path .. '.Components: ' .. count .. ' members, where a group has two at least, as grouping makes it')\n"
	    "  end\n"
	    "end\n"
	    "-- the group radius, measured in the group's coordinates as r2.checkGroupDistance measures it\n"
	    "local far = {}\n"
	    "local function apart(a, b)\n"
	    "  return math.sqrt((a.x - b.x) ^ 2 + (a.y - b.y) ^ 2)\n"
	    "end\n"
	    "for _, g in ipairs(groups) do\n"
	    "  local members = membersOf(g)\n"
	    "  for i = 1, #members do\n"
	    "    for j = i + 1, #members do\n"
	    "      if type(members[i].pos) == 'table' and type(members[j].pos) == 'table' then\n"
	    "        local d = apart(members[i].pos, members[j].pos)\n"
	    "        if d > r2.MaxGroupRadius then\n"
	    "          table.insert(far, string.format('%s is %.1f m from %s', members[j].path, d, members[i].path))\n"
	    "        end\n"
	    "      end\n"
	    "    end\n"
	    "  end\n"
	    "end\n"
	    "-- a new member of a group that is there: from each of its members\n"
	    "if property == 'Components' and parentInst.isKindOf and parentInst:isKindOf('NpcGrpFeature') and type(inst.Class) == 'string' and kindOf(inst.Class, 'Npc') then\n"
	    "  for i = 0, list.Size - 1 do\n"
	    "    local member = list[i]\n"
	    "    if r2.isTable(member.Position) and type(member.Position.x) == 'number' then\n"
	    "      local d = apart(inst.Position, member.Position)\n"
	    "      if d > r2.MaxGroupRadius then table.insert(far, string.format('values is %.1f m from member %s of %s', d, tostring(i), tostring(parentId))) end\n"
	    "    end\n"
	    "  end\n"
	    "end\n"
	    "if #far > 0 then\n"
	    "  error('farther from the other members of its group than the ' .. tostring(r2.MaxGroupRadius) .. ' m the editor\\'s grouping and move tool allow: ' .. table.concat(far, '; '))\n"
	    "end\n"
	    "-- the members of a group share the Category and SubCategory of its leader (its first member), as grouping requires\n"
	    "local mixed = {}\n"
	    "for _, g in ipairs(groups) do\n"
	    "  local members = membersOf(g)\n"
	    "  if #members > 0 then\n"
	    "    local category, subCategory = entityKind(members[1].item)\n"
	    "    for j = 2, #members do\n"
	    "      local c, s = entityKind(members[j].item)\n"
	    "      if c ~= category or s ~= subCategory then\n"
	    "        table.insert(mixed, string.format('%s is %s/%s, %s %s/%s', members[j].path, c, s, members[1].path, category, subCategory))\n"
	    "      end\n"
	    "    end\n"
	    "  end\n"
	    "end\n"
	    "if property == 'Components' and parentInst.isKindOf and parentInst:isKindOf('NpcGrpFeature') and list.Size > 0 then\n"
	    "  local category, subCategory = entityKind(list[0])\n"
	    "  local c, s = entityKind(inst)\n"
	    "  if c ~= category or s ~= subCategory then\n"
	    "    table.insert(mixed, string.format('values is %s/%s, the leader of %s %s/%s', c, s, tostring(parentId), category, subCategory))\n"
	    "  end\n"
	    "end\n"
	    "if #mixed > 0 then\n"
	    "  error('not of the Category and SubCategory of its group, which grouping requires: ' .. table.concat(mixed, '; '))\n"
	    "end\n"
	    "if class == 'NpcCustom' and values.Name == nil then\n"
	    "  -- a name of its people from the list the palette tool draws from (randomNPCName), which gives each name once: taken\n"
	    "  -- only now that nothing refuses the request\n"
	    "  local sex = isR2PlayerMale(inst.SheetClient) and r2.male or r2.female\n"
	    "  inst.Name = r2:randomNPCName(getR2PlayerRace(inst.SheetClient), sex)\n"
	    "end\n"
	    "r2.requestNewAction('Create ' .. tostring(inst.Name or class))\n"
	    "-- the groups the joining entities dissolve go first, as ungrouping before grouping: a request the service refuses\n"
	    "-- later leaves an entity in its act's default feature, not in a group that is erased\n"
	    "local joinedIds, dissolved = {}, {}\n"
	    "for _, s in ipairs(dissolving) do\n"
	    "  sendDissolve(s.plan)\n"
	    "  table.insert(dissolved, s.group.InstanceId)\n"
	    "end\n"
	    "r2.requestInsertNode(parentId, property, pos, '', inst)\n"
	    "-- the entities that join the new group move into it after it, in the same action, their Position relative to it\n"
	    "for _, entry in ipairs(joined) do\n"
	    "  sendPos(entry.rel)\n"
	    "  r2.requestMoveNode(entry.inst.InstanceId, '', -1, inst.InstanceId, 'Components', -1)\n"
	    "  table.insert(joinedIds, entry.inst.InstanceId)\n"
	    "end\n"
	    "return { id = inst.InstanceId, class = class, base = base, parent = parentId, property = property, joined = joinedIds, dissolved = dissolved, requested = true }\n",
	    args);
}

void methodRingPalette(CCtrlCall &call)
{
	if (!requireEditor(call))
		return;
	CJsonValue args = CJsonValue::array();
	args.push(CJsonValue(toLowerAscii(call.getArgs().get("contains").getString())));
	args.push(CJsonValue(call.getArgs().get("prefix").getString()));
	args.push(CJsonValue((sint64)std::max((sint64)1, std::min((sint64)2000, call.getArgs().get("max").getInt(100)))));
	ringLua(call,
	    "local contains, prefix, max = ...\n"
	    "local ids = {}\n"
	    "for id, name in pairs(r2.PaletteIdToTranslation) do\n"
	    "  local text = tostring(name)\n"
	    "  if (prefix == '' or string.sub(id, 1, string.len(prefix)) == prefix)\n"
	    "    and (contains == '' or string.find(string.lower(id .. ' ' .. text), contains, 1, true)) then\n"
	    "    table.insert(ids, id)\n"
	    "  end\n"
	    "end\n"
	    "table.sort(ids)\n"
	    "local out = {}\n"
	    "for i = 1, math.min(#ids, max) do out[i] = { id = ids[i], name = tostring(r2.PaletteIdToTranslation[ids[i]]) } end\n"
	    "return { elements = out, count = #ids, truncated = #ids > max }\n",
	    args);
}

void methodRingErase(CCtrlCall &call)
{
	if (!requireEdition(call))
		return;
	CJsonValue args = CJsonValue::array();
	args.push(call.getArgs().get("id"));
	// the fewest points a region keeps, which the editor's delete of a vertex goes by
	args.push(CJsonValue((sint64)R2::CToolDrawPrim::RegionMinNumPoints));
	ringLua(call, s_RingValues,
	    "local id, regionMinPoints = ...\n"
	    "local inst = r2:getInstanceFromId(id)\n"
	    "if not inst then error('no instance ' .. tostring(id)) end\n"
	    "refuseGhost(inst, tostring(id))\n"
	    "refuseFrame(inst, tostring(id))\n"
	    "-- what the editor offers to delete (isDeletable: not what has Deletable 0, such as the zones of trigger features and\n"
	    "-- camps, nor the scenario or the permanent act)\n"
	    "if inst.isDeletable and not inst:isDeletable() then error(tostring(id) .. ' is not deletable: the editor does not offer to delete it') end\n"
	    "-- an act, as the editor's act deletion does it (r2.ScenarioWindow:confirmDeleteAct): not the only act after the\n"
	    "-- permanent one, which the editor replaces by opening the act creation instead; its Location erased with it when no\n"
	    "-- other act names that Location. The renaming of the acts named by default after it is the editor's alone. A Location\n"
	    "-- an act still names stays.\n"
	    "local acts = r2.Scenario and ownList(r2.Scenario, 'Acts')\n"
	    "local location\n"
	    "if kindOf(inst.Class, 'Act') and acts then\n"
	    "  if acts.Size <= 2 then\n"
	    "    error(tostring(id) .. ' is the only act after the permanent act: the editor opens the act creation rather than leave the scenario without one')\n"
	    "  end\n"
	    "  local named = type(inst.LocationId) == 'string' and r2:getInstanceFromId(inst.LocationId) or nil\n"
	    "  if named then\n"
	    "    local users = 0\n"
	    "    for i = 0, acts.Size - 1 do\n"
	    "      if acts[i].LocationId == inst.LocationId then users = users + 1 end\n"
	    "    end\n"
	    "    if users <= 1 then location = named end\n"
	    "  end\n"
	    "end\n"
	    "if inst.Class == 'Location' and acts then\n"
	    "  for i = 0, acts.Size - 1 do\n"
	    "    if acts[i].LocationId == inst.InstanceId then error(tostring(id) .. ' is the Location of the act ' .. tostring(acts[i].InstanceId) .. ', which still names it') end\n"
	    "  end\n"
	    "end\n"
	    "-- what the editor's delete removes (the onDelete of an NPC, a WayPoint, a RegionVertex): an NPC whose parent is not a\n"
	    "-- default feature and holds two at most (a group of two) dissolves it, the other going to the act's default feature\n"
	    "-- keeping its place in the world, and the parent is erased with the instance; a point of a route of two, or of a\n"
	    "-- region at its fewest points, erases the route or the region. The same requests as onDelete, which is not called: it\n"
	    "-- also changes the selection, and marks the instance as being deleted for good even when the service refuses the\n"
	    "-- request. Everything is resolved before the first request.\n"
	    "local from = inst.ParentInstance\n"
	    "local plan\n"
	    "local erased = id\n"
	    "if kindOf(inst.Class, 'Npc') and from and not (from.isKindOf and from:isKindOf('DefaultFeature')) and r2.isTable(inst.Parent) and inst.Parent.Size <= 2 then\n"
	    "  plan = planDissolve(from, inst.Parent, { [inst.InstanceId] = true })\n"
	    "  erased = from.InstanceId\n"
	    "else\n"
	    "  local points = from and (from.Class == 'Region' or from.Class == 'Road') and ownList(from, 'Points')\n"
	    "  if points and holds(points, inst) and points.Size - 1 < keptPoints(from.Class, regionMinPoints) then erased = from.InstanceId end\n"
	    "end\n"
	    "r2.requestNewAction('Delete ' .. tostring(id))\n"
	    "if plan then\n"
	    "  sendDissolve(plan)\n"
	    "  return { id = id, erased = erased, dissolved = erased, requested = true }\n"
	    "end\n"
	    "if location then r2.requestEraseNode(location.InstanceId, '', -1) end\n"
	    "r2.requestEraseNode(erased, '', -1)\n"
	    "return { id = id, erased = erased, location = location and location.InstanceId or nil, requested = true }\n",
	    args);
}

void methodRingMove(CCtrlCall &call)
{
	if (!requireEdition(call))
		return;
	double x = 0, y = 0;
	if (!readNumber(call, "x", s_MaxCoordinate, x) || !readNumber(call, "y", s_MaxCoordinate, y))
		return;
	// a new place (x and y) or a new parent (parent, with property and position), never both: one would be dropped
	const CJsonValue &given = call.getArgs();
	bool place = !given.get("x").isNull() || !given.get("y").isNull();
	if (place && (given.get("x").isNull() || given.get("y").isNull()))
	{
		call.fail("x and y go together: they are the new place of the instance");
		return;
	}
	// an empty parent is none, as the chunk takes it (the schema has made parent a string when it is given)
	if (place && !given.get("parent").getString().empty())
	{
		call.fail(toString("ring.move takes x and y (a new place) or parent (a new parent), not both: parent '%s' with x %g, y %g", given.get("parent").getString().c_str(), x, y));
		return;
	}
	// (an empty property and the position -1 are what is taken when they are not given)
	if (place && (!given.get("property").getString().empty() || given.get("position").getInt(-1) != -1))
	{
		call.fail("property and position go with parent, not with x and y");
		return;
	}
	CJsonValue args = CJsonValue::array();
	args.push(call.getArgs().get("id"));
	args.push(call.getArgs().get("parent"));
	// an empty property is one not given, as the description says
	args.push(!call.getArgs().get("property").getString().empty() ? call.getArgs().get("property") : CJsonValue("Components"));
	args.push(CJsonValue((sint64)call.getArgs().get("position").getInt(-1)));
	args.push(call.getArgs().get("x").isNull() ? CJsonValue() : CJsonValue(x));
	args.push(call.getArgs().get("y").isNull() ? CJsonValue() : CJsonValue(y));
	// the point limits of the drawing and new vertex tools, as for ring.create
	args.push(CJsonValue((sint64)R2::CToolDrawPrim::PrimMaxNumPoints));
	args.push(CJsonValue((sint64)R2::CToolDrawPrim::RoadMinNumPoints));
	args.push(CJsonValue((sint64)R2::CToolDrawPrim::RegionMinNumPoints));
	// with the prelude of ring.create: the same list rules apply to a move below another parent
	ringLua(call, s_RingValues,
	    "local id, parent, prop, pos, x, y, maxPoints, roadMinPoints, regionMinPoints = ...\n"
	    "local inst = r2:getInstanceFromId(id)\n"
	    "if not inst then error('no instance ' .. tostring(id)) end\n"
	    "refuseGhost(inst, tostring(id))\n"
	    "refuseFrame(inst, tostring(id))\n"
	    "if x and y then\n"
	    "  -- the position test of the move tool (r2:isValidPos), on ground the AI can use: the new place of what stands in\n"
	    "  -- the world, or of every point of a region or a route and every member of a group, which the tool tests when\n"
	    "  -- they all were on that ground before the move (CToolSelectMove, CDisplayerVisualGroup::isAccessible)\n"
	    "  if not r2.isTable(inst.Position) or type(inst.Position.x) ~= 'number' then error(tostring(id) .. ' has no position') end\n"
	    "  local dx, dy = x - inst.Position.x, y - inst.Position.y\n"
	    "  local list, what\n"
	    "  if inst.Class == 'Region' or inst.Class == 'Road' then list, what = inst.Points, 'point '\n"
	    "  elseif inst.Class == 'NpcGrpFeature' then list, what = inst.Components, 'member ' end\n"
	    "  local places = {}\n"
	    "  if list then\n"
	    "    for i = 0, list.Size - 1 do\n"
	    "      if list[i].getWorldPos then table.insert(places, { wp = list[i]:getWorldPos(), name = what .. i }) end\n"
	    "    end\n"
	    "  elseif inst.getWorldPos then\n"
	    "    places[1] = { wp = inst:getWorldPos(), name = tostring(id) }\n"
	    "  end\n"
	    "  local tested = true\n"
	    "  if list then\n"
	    "    for _, pl in ipairs(places) do\n"
	    "      if not r2:isValidPos(pl.wp.x, pl.wp.y) then tested = false end\n"
	    "    end\n"
	    "  end\n"
	    "  local bad = {}\n"
	    "  local landed\n"
	    "  for _, pl in ipairs(places) do\n"
	    "    if r2:isValidPos(pl.wp.x + dx, pl.wp.y + dy) then\n"
	    "      landed = landed or pl\n"
	    "    elseif tested then\n"
	    "      table.insert(bad, string.format('%s at %.1f, %.1f', pl.name, pl.wp.x + dx, pl.wp.y + dy))\n"
	    "    end\n"
	    "  end\n"
	    "  -- partly off that ground before: the tool still takes it by a point on ground, so one at least lands on it\n"
	    "  if not tested and not landed and #places > 0 then table.insert(bad, 'none of its ' .. #places .. ' points or members') end\n"
	    "  if #bad > 0 then\n"
	    "    error('off the ground the AI can use (the tops of root mounds and pillars, cliffs, the rim of the island), where the editor\\'s move tool refuses it: ' .. table.concat(bad, '; '))\n"
	    "  end\n"
	    "  -- the distance test of the move tool (r2.checkGroupDistance): a member of a group stays within r2.MaxGroupRadius of\n"
	    "  -- every other member, all relative to the group\n"
	    "  local group = inst.ParentInstance\n"
	    "  if group and group.isKindOf and group:isKindOf('NpcGrpFeature') then\n"
	    "    local far = {}\n"
	    "    for i = 0, group.Components.Size - 1 do\n"
	    "      local member = group.Components[i]\n"
	    "      if member.InstanceId ~= inst.InstanceId and r2.isTable(member.Position) then\n"
	    "        local d = math.sqrt((x - member.Position.x) ^ 2 + (y - member.Position.y) ^ 2)\n"
	    "        if d > r2.MaxGroupRadius then table.insert(far, string.format('%.1f m from member %s', d, tostring(i))) end\n"
	    "      end\n"
	    "    end\n"
	    "    if #far > 0 then\n"
	    "      error('farther from the other members of its group than the ' .. tostring(r2.MaxGroupRadius) .. ' m the editor\\'s move tool allows: ' .. table.concat(far, '; '))\n"
	    "    end\n"
	    "  end\n"
	    "  -- the move tool also refuses a point that makes the outline of its region cross itself (isValidShape, which the\n"
	    "  -- world map's polygon gives): Lua cannot reach that test, so it is not made here, and the description says so\n"
	    "  -- the height, as the move tool writes the whole Position: the ground at the new place, relative to the parent. A\n"
	    "  -- region, a route or a group is taken by the first of its points or members that lands on that ground, as the tool\n"
	    "  -- takes it by a point on the ground: that one stands on the ground, the others keep their heights relative to it\n"
	    "  local z = inst.Position.z\n"
	    "  if inst.getWorldPos then\n"
	    "    local wp = inst:getWorldPos()\n"
	    "    local parentZ = wp.z - (tonumber(inst.Position.z) or 0)\n"
	    "    if not list then\n"
	    "      z = r2:snapZToGround(wp.x + dx, wp.y + dy) - parentZ\n"
	    "    elseif landed then\n"
	    "      z = r2:snapZToGround(landed.wp.x + dx, landed.wp.y + dy) - parentZ - (landed.wp.z - wp.z)\n"
	    "    end\n"
	    "  end\n"
	    "  r2.requestNewAction('Move ' .. tostring(id))\n"
	    "  r2.requestSetNode(inst.Position.InstanceId, 'x', x)\n"
	    "  r2.requestSetNode(inst.Position.InstanceId, 'y', y)\n"
	    "  if z ~= nil then r2.requestSetNode(inst.Position.InstanceId, 'z', z) end\n"
	    "  return { id = id, x = x, y = y, z = z, requested = true }\n"
	    "end\n"
	    "if not parent or parent == '' then error('parent, or x and y, is required') end\n"
	    "-- the new parent holds it in a list of that name among its own attributes, at a place the list has (-1 the end), as\n"
	    "-- for ring.create\n"
	    "local target = r2:getInstanceFromId(parent)\n"
	    "if not target then error('no parent instance ' .. tostring(parent)) end\n"
	    "refuseGhost(target, 'the parent ' .. tostring(parent))\n"
	    "if prop == 'Ghosts' then error('Ghosts: the editor fills it with local nodes only, which no request reaches') end\n"
	    "local list = ownList(target, prop)\n"
	    "if not list then error(tostring(parent) .. ' has no list ' .. tostring(prop) .. ' to move it into') end\n"
	    "-- not below itself or one of its own values, which the service refuses, after the Position sent below would be applied\n"
	    "local up = target\n"
	    "while up do\n"
	    "  if up.InstanceId == inst.InstanceId then error('cannot move ' .. tostring(id) .. ' below itself, into ' .. tostring(parent)) end\n"
	    "  up = up.ParentInstance\n"
	    "end\n"
	    "-- within the list that holds it now, the service takes it out before it puts it back: the list has one place less\n"
	    "local within = holds(list, inst)\n"
	    "local last = within and list.Size - 1 or list.Size\n"
	    "if pos < -1 or pos > last then\n"
	    "  error('position ' .. tostring(pos) .. ' is not in ' .. tostring(parent) .. '.' .. tostring(prop) .. ', which has ' .. tostring(list.Size) .. ' items'\n"
	    "    .. (within and ' with the moved one' or '') .. ': -1 (the end) or 0 to ' .. tostring(last))\n"
	    "end\n"
	    "refuseFramePlace(target, prop, pos, tostring(parent) .. '.' .. tostring(prop))\n"
	    "local from = inst.ParentInstance\n"
	    "local reparent = not (from and from.InstanceId == target.InstanceId)\n"
	    "local dissolve\n"
	    "if not within then\n"
	    "  -- what the list takes, as ring.create puts it there: a region's or a route's points, a group's NPCs and creatures of\n"
	    "  -- its leader's Category and SubCategory within r2.MaxGroupRadius of its members, an act only into Acts\n"
	    "  local wrong = wrongItem(target.Class, prop, { Class = inst.Class, Base = inst.Base, SheetClient = inst.SheetClient })\n"
	    "  if wrong then error(tostring(parent) .. '.' .. tostring(prop) .. ': ' .. wrong) end\n"
	    "  if prop == 'Points' and list.Size >= maxPoints then\n"
	    "    error(tostring(parent) .. ' has ' .. list.Size .. ' points, the most the editor\\'s tools give a region or a route')\n"
	    "  end\n"
	    "  if prop == 'Components' and target.isKindOf and target:isKindOf('NpcGrpFeature') and list.Size > 0 then\n"
	    "    local category, subCategory = entityKind(list[0])\n"
	    "    local c, s = entityKind(inst)\n"
	    "    if c ~= category or s ~= subCategory then\n"
	    "      error('not of the Category and SubCategory of the group, which grouping requires: ' .. tostring(id) .. ' is ' .. c .. '/' .. s .. ', the leader of '\n"
	    "        .. tostring(parent) .. ' ' .. category .. '/' .. subCategory)\n"
	    "    end\n"
	    "    -- where it will stand in the group, keeping its place in the world (see below)\n"
	    "    if inst.getWorldPos and target.getWorldPos and r2.isTable(inst.Position) then\n"
	    "      local rx, ry = inst.Position.x, inst.Position.y\n"
	    "      if reparent and inst.InheritPos ~= 0 then\n"
	    "        local wp, tp = inst:getWorldPos(), target:getWorldPos()\n"
	    "        rx, ry = wp.x - tp.x, wp.y - tp.y\n"
	    "      end\n"
	    "      local far = {}\n"
	    "      for i = 0, list.Size - 1 do\n"
	    "        local member = list[i]\n"
	    "        if r2.isTable(member.Position) and type(member.Position.x) == 'number' then\n"
	    "          local d = math.sqrt((rx - member.Position.x) ^ 2 + (ry - member.Position.y) ^ 2)\n"
	    "          if d > r2.MaxGroupRadius then table.insert(far, string.format('%.1f m from member %s', d, tostring(i))) end\n"
	    "        end\n"
	    "      end\n"
	    "      if #far > 0 then\n"
	    "        error('farther from the members of ' .. tostring(parent) .. ' than the ' .. tostring(r2.MaxGroupRadius) .. ' m the editor\\'s grouping allows: ' .. table.concat(far, '; '))\n"
	    "      end\n"
	    "    end\n"
	    "  end\n"
	    "  -- what it leaves: a group left with one member is dissolved, as ungrouping does (r2:ungroup, and r2:group for a\n"
	    "  -- member of a group of two); a region or a route keeps the points the editor keeps it at\n"
	    "  if from then\n"
	    "    local members = from.isKindOf and from:isKindOf('NpcGrpFeature') and ownList(from, 'Components')\n"
	    "    if members and holds(members, inst) and members.Size - 1 < 2 then\n"
	    "      local up = target\n"
	    "      while up do\n"
	    "        if up.InstanceId == from.InstanceId then\n"
	    "          error('cannot move ' .. tostring(id) .. ' into ' .. tostring(parent) .. ', below its group ' .. tostring(from.InstanceId) .. ', which it leaves with one member and is dissolved')\n"
	    "        end\n"
	    "        up = up.ParentInstance\n"
	    "      end\n"
	    "      dissolve = planDissolve(from, members, {})\n"
	    "    end\n"
	    "    local points = (from.Class == 'Region' or from.Class == 'Road') and ownList(from, 'Points')\n"
	    "    local kept = keptPoints(from.Class, regionMinPoints)\n"
	    "    if points and holds(points, inst) and points.Size - 1 < kept then\n"
	    "      error('it would leave ' .. tostring(from.InstanceId) .. ' with ' .. (points.Size - 1) .. ' points, where the editor keeps a ' .. (from.Class == 'Road' and 'route' or 'region')\n"
	    "        .. ' at ' .. kept .. ' points at least (its delete erases it instead)')\n"
	    "    end\n"
	    "  end\n"
	    "end\n"
	    "-- it keeps its place in the world, as grouping and ungrouping keep it (r2:group, r2:ungroup): its Position, relative to\n"
	    "-- its parent, is made relative to the new one; a Position that does not inherit its parent's (InheritPos 0: the zones of\n"
	    "-- herds, camps and trigger features) is in the world already. A reorder below the same parent sends the move only, as the\n"
	    "-- editor's reorder does.\n"
	    "local rel = reparent and relativePos(inst, target) or nil\n"
	    "r2.requestNewAction('Move ' .. tostring(id))\n"
	    "if dissolve then\n"
	    "  -- in the editor's order (r2:group, r2:ungroup): the group it leaves with one member is dissolved first, all its\n"
	    "  -- members to the default feature of the act, this one included, which moves on from there; a request the service\n"
	    "  -- refuses later leaves it in the default feature, not in a group that is erased\n"
	    "  sendDissolve(dissolve)\n"
	    "  if target.InstanceId == dissolve.default.InstanceId and prop == 'Components' then\n"
	    "    -- ungrouped into that default feature: it is there, and an explicit position puts it in its place\n"
	    "    if pos ~= -1 then r2.requestMoveNode(id, '', -1, parent, prop, pos) end\n"
	    "  else\n"
	    "    if rel then rel.same = false end\n"
	    "    sendPos(rel)\n"
	    "    r2.requestMoveNode(id, '', -1, parent, prop, pos)\n"
	    "  end\n"
	    "else\n"
	    "  sendPos(rel)\n"
	    "  r2.requestMoveNode(id, '', -1, parent, prop, pos)\n"
	    "end\n"
	    "return { id = id, parent = parent, property = prop, dissolved = dissolve and dissolve.holder.InstanceId or nil, requested = true }\n",
	    args);
}

void methodRingUndo(CCtrlCall &call)
{
	if (!requireEdition(call))
		return;
	bool redo = call.getArgs().get("redo").getBool(false);
	CAHManager::getInstance()->runActionHandler(redo ? "r2ed_redo" : "r2ed_undo", nullptr, std::string());
	CJsonValue args = CJsonValue::array();
	ringLua(call, "return { can_undo = r2:canUndo(), can_redo = r2:canRedo() }\n", args);
}

void methodRingSelect(CCtrlCall &call)
{
	if (!requireEdition(call))
		return;
	CJsonValue args = CJsonValue::array();
	args.push(call.getArgs().get("id"));
	ringLua(call,
	    "local id = ...\n"
	    "if id ~= '' and not r2:getInstanceFromId(id) then error('no instance ' .. tostring(id)) end\n"
	    "r2:setSelectedInstanceId(id)\n"
	    "return { selected = r2:getSelectedInstanceId() }\n",
	    args);
}

// *** the team ***

/// A member of the character's team as its team window shows it. SERVER:GROUP:<place> lists the other members (the
/// character is not among them); the bars are UI:VARIABLES:BARS:TEAM:<place>, of 127, which the bar manager takes from
/// the member's entity while it is in vision and from the server otherwise (the hit points below 0 while it is dead).
struct CTeamMember
{
	uint Place;
	uint32 NameId;
	std::string Name;
	bool NameArrived;
	sint32 Hp, Sap, Sta;
	bool Dead;
	bool HasPos;
	double X, Y, Distance;
	CEntityCL *Entity;

	CTeamMember()
	    : Place(0)
	    , NameId(0)
	    , NameArrived(false)
	    , Hp(0)
	    , Sap(0)
	    , Sta(0)
	    , Dead(false)
	    , HasPos(false)
	    , X(0)
	    , Y(0)
	    , Distance(0)
	    , Entity(nullptr)
	{
	}
};

/// A member farther than this from a kill gets no XP of it, unless the creature fought it (the EGS's
/// MaxDistanceForXpGain): the attention says a member farther than this from the character is far away, and counts it
/// near again within s_TeamNear only, so that one walking at that distance is not said far at every step
const double s_TeamFar = 50.0;
const double s_TeamNear = 40.0;
/// The places of the team in the database are 8 (CBarManager::MaxTeamMember); a bound for the walk
const uint s_TeamPlacesMax = 16;
/// The team window's invitation and its buttons (interaction.xml, game:onTeamInvation)
const char *const s_TeamInvitation = "ui:interface:join_team_proposal";

double teamTenths(double v)
{
	return floor(v * 10.0 + 0.5) / 10.0;
}

/// A bar of the team window, of 127, as a percent
sint32 teamPercent(sint32 bar)
{
	return (sint32)floor(bar * 100.0 / 127.0 + 0.5);
}

/// The member at a place of the team, false for an empty place
bool teamMember(uint place, CTeamMember &m)
{
	const std::string base = toString("SERVER:GROUP:%u", place);
	if (leafValue(base + ":PRESENT") == 0)
		return false;
	m.Place = place;
	// the name is a string of the server by id: the character's name with its title, as the team window has it
	m.NameId = (uint32)leafValue(base + ":NAME");
	std::string name;
	m.NameArrived = m.NameId != 0 && STRING_MANAGER::CStringManagerClient::instance()->getString(m.NameId, name);
	if (m.NameArrived)
		m.Name = CEntityCL::removeTitleAndShardFromName(name);
	const std::string bars = toString("UI:VARIABLES:BARS:TEAM:%u", place);
	CCDBNodeLeaf *hp = leaf(bars + ":HP"), *sap = leaf(bars + ":SAP"), *sta = leaf(bars + ":STA");
	m.Hp = hp != nullptr ? hp->getValue32() : 0;
	m.Sap = sap != nullptr ? sap->getValue32() : 0;
	m.Sta = sta != nullptr ? sta->getValue32() : 0;
	// the member's entity while it is in vision, with a position (as the map takes it: CUIDEntityPositionState)
	CEntityCL *entity = EntitiesMngr.getEntityByCompressedIndex((TDataSetIndex)leafValue(base + ":UID"));
	m.Entity = entity != nullptr && entity != UserEntity && entity->firstPositionReceived() ? entity : nullptr;
	m.Dead = m.Entity != nullptr ? m.Entity->isDead() : m.Hp <= 0;
	if (m.Entity != nullptr)
	{
		m.X = m.Entity->pos().x;
		m.Y = m.Entity->pos().y;
		m.HasPos = true;
	}
	else
	{
		// the server's last report, in millimetres, x in the high 32 bits, as the map reads it; 0 before the first one
		const sint64 pos = leafValue(base + ":POS");
		if (pos != 0)
		{
			m.X = (sint32)(pos >> 32) / 1000.0;
			m.Y = (sint32)(uint32)(pos & 0xffffffff) / 1000.0;
			m.HasPos = true;
		}
	}
	if (m.HasPos && UserEntity != nullptr)
	{
		const double dx = m.X - UserEntity->pos().x, dy = m.Y - UserEntity->pos().y;
		m.Distance = sqrt(dx * dx + dy * dy);
	}
	return true;
}

void listTeam(std::vector<CTeamMember> &members)
{
	for (uint place = 0; place < s_TeamPlacesMax && leaf(toString("SERVER:GROUP:%u:PRESENT", place)) != nullptr; ++place)
	{
		CTeamMember m;
		if (teamMember(place, m))
			members.push_back(m);
	}
}

/// A team invitation waiting for the character's answer, the window the game shows for it: its text (arrived false while
/// the server's text is on its way) and the ids of its buttons; false when none is shown
bool teamInvitation(std::string &text, bool &arrived, std::string &accept, std::string &decline)
{
	CInterfaceGroup *window = dynamic_cast<CInterfaceGroup *>(CWidgetManager::getInstance()->getElementFromId(s_TeamInvitation));
	if (window == nullptr || !window->getActive())
		return false;
	// the window's own lookup: the widget manager's logs every id it does not find
	const std::string id = s_TeamInvitation;
	const CViewTextID *view = dynamic_cast<const CViewTextID *>(window->getElement(id + ":content:inside:invitor_name"));
	arrived = false;
	text.clear();
	if (view != nullptr)
	{
		if (view->isTextReceived())
		{
			text = view->getText();
			arrived = true;
		}
		else
		{
			arrived = STRING_MANAGER::CStringManagerClient::instance()->getDynString(view->getTextId(), text);
		}
	}
	const CInterfaceElement *ok = window->getElement(id + ":content:ok_cancel:ok"), *cancel = window->getElement(id + ":content:ok_cancel:cancel");
	accept = ok != nullptr ? ok->getId() : std::string();
	decline = cancel != nullptr ? cancel->getId() : std::string();
	return true;
}

void methodTeam(CCtrlCall &call)
{
	if (!requireInGame(call))
		return;
	std::vector<CTeamMember> members;
	listTeam(members);
	// the place of the leader, and of the member who leads when the leader leaves: 0xf for the character
	const uint leader = (uint)leafValue("SERVER:GROUP:LEADER_INDEX", 0xf), successor = (uint)leafValue("SERVER:GROUP:SUCCESSOR_INDEX", 0xf);
	CJsonValue list = CJsonValue::array();
	bool arrived = true;
	for (uint i = 0; i < members.size(); ++i)
	{
		const CTeamMember &m = members[i];
		CJsonValue o = CJsonValue::object();
		o.set("name", m.NameArrived ? CJsonValue(m.Name) : CJsonValue());
		arrived = arrived && m.NameArrived;
		o.set("hp", teamPercent(m.Hp));
		o.set("sap", teamPercent(m.Sap));
		o.set("stamina", teamPercent(m.Sta));
		if (m.Dead)
			o.set("dead", true);
		if (m.HasPos)
		{
			o.set("x", teamTenths(m.X));
			o.set("y", teamTenths(m.Y));
			o.set("distance", teamTenths(m.Distance));
		}
		if (m.Entity != nullptr)
		{
			o.set("slot", (uint32)m.Entity->slot());
			o.set("dataset", (uint32)m.Entity->dataSetId());
		}
		if (m.Place == leader)
			o.set("leader", true);
		if (m.Place == successor)
			o.set("successor", true);
		list.push(o);
	}
	CJsonValue r = CJsonValue::object();
	r.set("in_team", !members.empty());
	if (!members.empty())
	{
		r.set("size", (uint32)members.size() + 1);
		r.set("character", leader == 0xf ? "leader" : (successor == 0xf ? "successor" : "member"));
	}
	r.set("members", list);
	std::string text, accept, decline;
	bool textArrived = false;
	if (teamInvitation(text, textArrived, accept, decline))
	{
		CJsonValue invitation = CJsonValue::object();
		invitation.set("text", textArrived ? CJsonValue(text) : CJsonValue());
		arrived = arrived && textArrived;
		invitation.set("accept", accept);
		invitation.set("decline", decline);
		r.set("invitation", invitation);
	}
	if (!arrived)
		r.set("strings_arrived", false);
	if (members.empty())
		r.set("note", "the character is in no team: world.target on a player offers the team invite (invit) among its actions");
	call.reply(r);
}

/// What the attention last knew of a member, by the id of its name (its place moves when another member leaves)
struct CTeamSeen
{
	std::string Name;
	bool Far;
	bool Dead;

	CTeamSeen()
	    : Far(false)
	    , Dead(false)
	{
	}
};

bool s_TeamKnown = false;
TTime s_TeamKnownAt = 0;
std::map<uint32, CTeamSeen> s_TeamSeen;
/// The database brings the team a moment after the character enters the game: members found this soon after the first
/// look are not said to have joined
const TTime s_TeamSettle = 10000;
// the changes the attention says once, until an answer carried them, as the target's actions (worldAttention): in the
// text teamAttention gave last, then armed with the count of answers once the attention with it was set
std::vector<std::string> s_TeamBrief;
uint s_TeamBriefDropped = 0;
const uint s_TeamBriefMax = 6;
bool s_TeamBriefInText = false;
bool s_TeamBriefArmed = false;
uint64 s_TeamBriefMark = 0;

void forgetTeam()
{
	s_TeamKnown = false;
	s_TeamSeen.clear();
	s_TeamBrief.clear();
	s_TeamBriefDropped = 0;
	s_TeamBriefInText = false;
	s_TeamBriefArmed = false;
}

void teamEvent(const char *action, const std::string &name, const CTeamMember *m)
{
	CJsonValue e = CJsonValue::object();
	e.set("action", action);
	e.set("name", name);
	if (m != nullptr && m->HasPos)
		e.set("distance", teamTenths(m->Distance));
	addEvent("team", e);
}

// *** the craft window ***

/// Where a raw material of the craft window is: the bag slot, or the pack animal or apartment and its slot
void setMpPlace(CJsonValue &o, const CFaberMpView &mp)
{
	if (mp.InventoryId == INVENTORIES::bag)
	{
		o.set("bag_slot", (uint)mp.IdInInventory);
		return;
	}
	if (mp.InventoryId >= INVENTORIES::pet_animal && mp.InventoryId < INVENTORIES::pet_animal + MAX_INVENTORY_ANIMAL)
		o.set("from", toString("pack_animal%u", (uint)(mp.InventoryId - INVENTORIES::pet_animal)));
	else if (mp.InventoryId == INVENTORIES::player_room)
		o.set("from", "room");
	o.set("slot", (uint)mp.IdInInventory);
}

CJsonValue mpJson(const CFaberMpView &mp)
{
	CJsonValue o = CJsonValue::object();
	o.set("sheet", mp.Sheet.toString());
	const char *name = STRING_MANAGER::CStringManagerClient::getItemLocalizedName(mp.Sheet);
	if (name != nullptr && name[0] != '\0')
		o.set("name", name);
	o.set("quality", mp.Quality);
	o.set("quantity", mp.Quantity);
	setMpPlace(o, mp);
	return o;
}

/// The text a view of the window shows, empty when it has none or is hidden
std::string shownText(const std::string &id)
{
	CViewText *text = dynamic_cast<CViewText *>(CWidgetManager::getInstance()->getElementFromId(id));
	return text != nullptr && text->getActive() ? text->getText() : std::string();
}

void methodCraftPlan(CCtrlCall &call)
{
	if (!requireInGame(call))
		return;
	CWidgetManager *wm = CWidgetManager::getInstance();
	static const std::string s_Window = "ui:interface:phrase_faber_execution";
	CGroupContainer *window = dynamic_cast<CGroupContainer *>(wm->getElementFromId(s_Window));
	if (window == nullptr)
	{
		call.fail("there is no " + s_Window);
		return;
	}
	CJsonValue r = CJsonValue::object();
	r.set("open", window->getActive());
	if (!window->getActive())
	{
		r.set("opens_with", "a craft action of the action bar or the action book (ui.click on its slot)");
		call.reply(r);
		return;
	}
	r.set("window", s_Window);
	r.set("title", window->getTitle());
	const std::string base = s_Window + ":header_opened:";
	std::vector<CFaberLineView> lines;
	CSBrickSheet *plan = getFaberWindowLines(lines);
	if (plan == nullptr)
	{
		r.set("plan", CJsonValue());
		r.set("choose_plan", base + "faber_plan: ui.click lists the plans the character knows, ui.click one (ui:interface:build_phrase_select_brick:list:list:but<n>)");
		call.reply(r);
		return;
	}
	CJsonValue p = CJsonValue::object();
	p.set("sheet", plan->Id.toString());
	const char *planName = STRING_MANAGER::CStringManagerClient::getSBrickLocalizedName(plan->Id);
	if (planName != nullptr && planName[0] != '\0')
		p.set("name", planName);
	p.set("change", base + "faber_plan");
	r.set("plan", p);
	CJsonValue jlines = CJsonValue::array();
	std::string missing;
	for (uint i = 0; i < lines.size(); ++i)
	{
		const CFaberLineView &line = lines[i];
		const std::string lineId = toString("%sitem_reqs:item_req_%u", base.c_str(), i);
		CJsonValue o = CJsonValue::object();
		o.set("line", i);
		// the line's text: the item part, or the name of the item it asks
		const std::string text = shownText(lineId + ":text");
		if (line.ItemPart)
		{
			o.set("part", text);
		}
		else
		{
			o.set("item", text);
			o.set("sheet", line.SpecificItem.toString());
		}
		o.set("needed", line.Required);
		o.set("selected", line.Selected);
		CJsonValue chosen = CJsonValue::array();
		for (uint j = 0; j < line.Chosen.size(); ++j)
		{
			CJsonValue mp = mpJson(line.Chosen[j]);
			mp.set("id", toString("%s:list:%u", lineId.c_str(), j));
			chosen.push(mp);
		}
		o.set("materials", chosen);
		if (line.Selected < line.Required)
		{
			o.set("add", toString("%s:list:%u", lineId.c_str(), (uint)line.Chosen.size()));
			CJsonValue offered = CJsonValue::array();
			for (uint j = 0; j < line.Offered.size(); ++j)
				offered.push(mpJson(line.Offered[j]));
			o.set("offered", offered);
			missing += toString("%s%s %u/%u", missing.empty() ? "" : ", ", text.c_str(), line.Selected, line.Required);
		}
		jlines.push(o);
	}
	r.set("lines", jlines);
	// the preview: the item with the quality and the stats the materials give, a stat the item will not use grayed
	CJsonValue result = CJsonValue::object();
	CDBCtrlSheet *item = dynamic_cast<CDBCtrlSheet *>(wm->getElementFromId(base + "item_result:item_result"));
	if (item != nullptr && item->getSheetId() != 0)
	{
		result.set("sheet", CSheetId((uint32)item->getSheetId()).toString());
		std::string name = item->getItemActualName();
		if (!name.empty())
			result.set("name", name);
		result.set("quality", leafValue("UI:PHRASE:FABER:RESULT_ITEM:QUALITY"));
		result.set("quantity", leafValue("UI:PHRASE:FABER:RESULT_ITEM:QUANTITY"));
	}
	CJsonValue stats = CJsonValue::array();
	for (uint i = 0; i < 64; ++i)
	{
		const std::string statId = toString("%sitem_result:stat%u", base.c_str(), i);
		CInterfaceGroup *stat = dynamic_cast<CInterfaceGroup *>(wm->getElementFromId(statId));
		if (stat == nullptr)
			break;
		if (!stat->getActive())
			continue;
		CJsonValue s = CJsonValue::object();
		s.set("stat", shownText(statId + ":text"));
		s.set("value", shownText(statId + ":textstat"));
		CViewText *title = dynamic_cast<CViewText *>(wm->getElementFromId(statId + ":text"));
		if (title != nullptr && title->getColor() != CRGBA::White)
			s.set("grayed", true);
		stats.push(s);
	}
	result.set("stats", stats);
	r.set("result", result);
	r.set("success", shownText(base + "success_text"));
	// the button that makes the item takes input once every line has what it needs
	const std::string start = base + "ok_cancel:ok";
	CCtrlBaseButton *ok = dynamic_cast<CCtrlBaseButton *>(wm->getElementFromId(start));
	const bool canStart = ok != nullptr && ok->getActive() && !ok->getFrozen();
	r.set("can_start", canStart);
	if (!canStart && !missing.empty())
		r.set("missing", missing);
	// grayed while a window it waits for is open: the crafted items (ui:interface:temp_inventory) are one
	if (window->isGrayed())
	{
		CInterfaceGroup *temp = dynamic_cast<CInterfaceGroup *>(wm->getElementFromId("ui:interface:temp_inventory"));
		r.set("grayed", temp != nullptr && temp->getActive() ? "until ui:interface:temp_inventory closes" : "until the window it waits for closes");
	}
	r.set("start", start);
	call.reply(r);
}

} // anonymous namespace

void noteEvent(const std::string &kind, const CJsonValue &data)
{
	if (kind == "system_info")
	{
		noteExchangeLine(data.get("text").getString());
		for (uint i = 0; i < s_NpcCalls.size(); ++i)
			s_NpcCalls[i]->say(CJsonValue::object().set("system", data.get("text").getString()));
		return;
	}
	if (kind != "chat")
		return;
	const std::string &channel = data.get("channel").getString();
	const std::string &sender = data.get("sender").getString();
	const std::string &text = data.get("text").getString();
	// what the NPC a method talks to says, as the sender's slot of the event tells (an NPC talks in vision); a system
	// line of the chat shows as a system message too (system_info), but for those shown in a bubble only (the category
	// bbl), which are kept without ending a wait
	const bool bubbleOnly = channel == "system" && toLowerAscii(text.substr(0, 5)) == "&bbl&";
	const CJsonValue &senderSlot = data.get("sender_slot");
	for (uint i = 0; i < s_NpcCalls.size(); ++i)
	{
		CNpcCallData *d = s_NpcCalls[i];
		const bool npcLine = channel != "system" && senderSlot.isNumber() && (uint)senderSlot.getInt(-1) == d->Slot;
		if (npcLine)
			++d->NpcLines;
		if (npcLine || bubbleOnly)
			d->say(CJsonValue::object().set("channel", channel).set("sender", sender).set("text", text));
	}
	// a server broadcast (the EGS broadcast command: game master announcements, shutdowns) is kept with the player chat,
	// so that the attention counts it, on its own channel and without its category
	const bool broadcast = channel == "system" && toLowerAscii(text.substr(0, 4)) == "&bc&";
	if (!broadcast && !isPlayerLine(data))
		return;
	CChatLine line;
	line.Time = getCtrlTimeMs();
	line.Channel = broadcast ? std::string("broadcast") : channel;
	line.Sender = broadcast ? std::string("server") : sender;
	line.Text = broadcast ? text.substr(4) : text;
	s_UnreadChat.push_back(line);
	while (s_UnreadChat.size() > s_MaxUnreadChat)
	{
		s_UnreadChat.pop_front();
		++s_UnreadDropped;
	}
}

void gameLeft()
{
	// the lines were said to the character that played
	s_UnreadChat.clear();
	s_UnreadDropped = 0;
	forgetTeam();
}

std::string chatAttention()
{
	if (s_UnreadChat.empty() && s_UnreadDropped == 0)
		return std::string();
	std::map<std::string, uint> channels;
	for (std::deque<CChatLine>::const_iterator it = s_UnreadChat.begin(); it != s_UnreadChat.end(); ++it)
		++channels[it->Channel];
	std::string parts;
	for (std::map<std::string, uint>::const_iterator it = channels.begin(); it != channels.end(); ++it)
		parts += (parts.empty() ? "" : ", ") + it->first + toString(" %u", it->second);
	return toString("unread chat: %u (%s), chat.unread reads it", (uint)s_UnreadChat.size() + s_UnreadDropped, parts.c_str());
}

std::string journalAttention()
{
	if (UserEntity == nullptr || !FarTP.isIngame() || FarTP.isFarTPInProgress() || !isInterfaceAvailable())
		return std::string();
	// the character's 15 places (SERVER:MISSIONS:0 to 14), a finished mission keeping its place until it is removed
	uint used = 0, finished = 0;
	for (uint i = 0; i < 15; ++i)
	{
		std::string base = toString("SERVER:MISSIONS:%u", i);
		if (leaf(base + ":TITLE") == nullptr)
			break;
		if (leafValue(base + ":TITLE") == 0)
			continue;
		++used;
		if (leafValue(base + ":FINISHED") != 0)
			++finished;
	}
	if (used < 15)
		return std::string();
	if (finished > 0)
		return toString("journal full (15/15), it takes no new mission: remove a finished one (%u; missions.list lists them, ah.run mission_abandon with its index removes one)", finished);
	return "journal full (15/15), it takes no new mission until one ends or is abandoned";
}

std::string teamAttention()
{
	s_TeamBriefInText = false;
	if (UserEntity == nullptr || !FarTP.isIngame() || FarTP.isFarTPInProgress())
	{
		forgetTeam();
		return std::string();
	}
	// a loading screen: what is known of the team stays for after it (a teleport away from the team)
	if (!isInterfaceAvailable())
		return std::string();
	std::vector<CTeamMember> members;
	listTeam(members);
	const TTime now = CTime::getLocalTime();
	if (!s_TeamKnown)
	{
		s_TeamKnown = true;
		s_TeamKnownAt = now;
	}
	const bool settling = now - s_TeamKnownAt < s_TeamSettle;
	std::vector<std::string> changes;
	std::map<uint32, CTeamSeen> seen;
	std::string dead;
	for (uint i = 0; i < members.size(); ++i)
	{
		const CTeamMember &m = members[i];
		std::map<uint32, CTeamSeen>::const_iterator was = s_TeamSeen.find(m.NameId);
		// a member is followed once its name arrived, so that the attention names it
		if (!m.NameArrived)
		{
			if (was != s_TeamSeen.end())
				seen[m.NameId] = was->second;
			continue;
		}
		CTeamSeen &s = seen[m.NameId];
		if (was != s_TeamSeen.end())
			s = was->second;
		s.Name = m.Name;
		const bool isFar = m.HasPos && m.Distance > s_TeamFar;
		if (was == s_TeamSeen.end())
		{
			s.Far = isFar;
			s.Dead = m.Dead;
			if (!settling)
			{
				changes.push_back(m.Name + " joined" + (isFar ? toString(" (%.0f m away)", m.Distance) : std::string()));
				teamEvent("joined", m.Name, &m);
			}
		}
		else
		{
			if (!s.Far && isFar)
			{
				s.Far = true;
				changes.push_back(toString("%s %.0f m away", m.Name.c_str(), m.Distance));
				teamEvent("far", m.Name, &m);
			}
			else if (s.Far && m.HasPos && m.Distance < s_TeamNear)
			{
				s.Far = false;
				teamEvent("near", m.Name, &m);
			}
			if (s.Dead != m.Dead)
			{
				s.Dead = m.Dead;
				teamEvent(m.Dead ? "dead" : "alive", m.Name, &m);
			}
		}
		if (m.Dead)
			dead += (dead.empty() ? "" : ", ") + m.Name;
	}
	std::string gone;
	for (std::map<uint32, CTeamSeen>::const_iterator it = s_TeamSeen.begin(); it != s_TeamSeen.end(); ++it)
	{
		if (seen.find(it->first) != seen.end())
			continue;
		teamEvent("left", it->second.Name, nullptr);
		// all of them gone at once is the character leaving, or the team ending: the client does not tell which
		if (!members.empty())
			changes.push_back(it->second.Name + " left");
		else
			gone += (gone.empty() ? "" : ", ") + it->second.Name;
	}
	if (!s_TeamSeen.empty() && members.empty())
		changes.push_back("no team now" + (gone.empty() ? std::string() : " (was with " + gone + ")"));
	s_TeamSeen.swap(seen);
	// an answer carried the changes since the attention that names them was set (teamAttentionSet); new ones wait for
	// the next answer, with those not carried yet
	if (s_TeamBriefArmed && getEndpoint() != nullptr && getEndpoint()->getAnswerCount() > s_TeamBriefMark)
	{
		s_TeamBrief.clear();
		s_TeamBriefDropped = 0;
		s_TeamBriefArmed = false;
	}
	if (!changes.empty())
	{
		s_TeamBrief.insert(s_TeamBrief.end(), changes.begin(), changes.end());
		s_TeamBriefArmed = false;
		if (s_TeamBrief.size() > s_TeamBriefMax)
		{
			s_TeamBriefDropped += (uint)s_TeamBrief.size() - s_TeamBriefMax;
			s_TeamBrief.erase(s_TeamBrief.begin(), s_TeamBrief.end() - s_TeamBriefMax);
		}
	}
	std::string text;
	if (!dead.empty())
		text = dead + " dead";
	for (uint i = 0; i < s_TeamBrief.size(); ++i)
		text += (text.empty() ? "" : ", ") + s_TeamBrief[i];
	if (s_TeamBriefDropped > 0)
		text += toString(" and %u earlier changes (team events)", s_TeamBriefDropped);
	if (!text.empty())
		text = "team: " + text + (s_TeamBrief.empty() ? std::string() : std::string(" (team.list)"));
	s_TeamBriefInText = !s_TeamBrief.empty();
	// an invitation waits for the character's answer for as long as its window is shown
	std::string invitation, accept, decline;
	bool arrived = false;
	if (teamInvitation(invitation, arrived, accept, decline))
	{
		std::string about = "team invitation " + (arrived ? "\"" + invitation + "\"" : std::string("(its text on its way)"));
		if (!accept.empty() && !decline.empty())
			about += " (ui.click " + accept + " accepts, " + decline + " declines)";
		text += (text.empty() ? "" : "; ") + about;
	}
	return text;
}

void teamAttentionSet()
{
	// the answers counted from now on carry the changes of the team, when the attention names them
	if (s_TeamBriefInText && !s_TeamBriefArmed && getEndpoint() != nullptr)
	{
		s_TeamBriefMark = getEndpoint()->getAnswerCount();
		s_TeamBriefArmed = true;
	}
}

void registerGameMethods(CCtrlEndpoint &endpoint)
{
	endpoint.addMethod(new CCtrlFunctionMethod("web.list", "The in-game browser views: id, URL, title, whether a page is loading, whether it is shown. all includes the hidden ones.",
	    CCtrlSchema().boolean("all", "Also the views that are not shown."), true, methodWebList));
	endpoint.addMethod(new CCtrlFunctionMethod("web.page",
	    "The page of a browser view: as text with its links (href and text, the first 1000; links_truncated says when there are more), or as HTML. max_bytes bounds it (64 KB by default) and "
	    "truncated says so. Links with ah: or lua: run interface actions; click them in the view (ui.tree with contains, then ui.click) rather than browsing them.",
	    CCtrlSchema()
	        .str("id", "The view, as web.list gives it.", true)
	        .choice("format", "text|html", "text with links (the default) or html.")
	        .integer("max_bytes", "At most this much text."),
	    true, methodWebPage));
	endpoint.addMethod(new CCtrlFunctionMethod("web.browse", "Opens an address in a browser view, as following a link does.",
	    CCtrlSchema().str("id", "The view.", true).str("url", "The address.", true), false, methodWebBrowse));
	endpoint.addMethod(new CCtrlFunctionMethod("web.back", "Goes back in a browser view, or reloads it with refresh.",
	    CCtrlSchema().str("id", "The view.", true).boolean("refresh", "Reload instead."), false, methodWebBack));
	endpoint.addMethod(new CCtrlFunctionMethod("inventory.list",
	    "The items of an inventory, from the database the server fills: slot, sheet, name, quantity, quality; locked, how many of the stack a trade, a gift to a bot, a craft "
	    "or a use holds (the bag draws the slot grayed, with that many less in its quantity); owner_locked: true for an item its owner locked (the bag draws a lock on it, and "
	    "its menu offers Unlock instead of Lock, and no Drop or Destroy). equip and hand hold where the item is in the bag: their items have place and "
	    "bag_slot, and the item of that bag slot. guild is the guild's bank. exchange_give is what the character offers in a trade with a player or a gift to a bot (a mission's "
	    "give window, which the game may fill with the item asked for), exchange_receive what the other player offers. While a trade with a player is open (its window "
	    "ui:interface:player_trade), these two give exchange, what the window shows: title (\"Exchange with\" the partner), accepted (the character's mark, after its "
	    "Accept), partner_accepted (the partner's mark), money_given, money_received. Exchange events (kind exchange) say the same with action began, offer_changed "
	    "(an offer or its money changed; accepts_reset when that took back an accept: both accept again to trade), accepts (a mark came or went), or ended (title, and "
	    "system_lines, the system messages shown within 2 s of the end: why it ended, or that both accepted). Equip, move and drop by ui.drag between the slots of the "
	    "windows, or by their action handlers. While a window shows the bag (shown_in: its list, as icons or as a list of text), each bag item has ui_id, the slot that "
	    "shows it there, or not_shown, why it does not show it: the bag of the inventory window (ui:interface:inventory) and the separate bag window "
	    "(ui:interface:inv_bag) both leave out the worn items, and the filters of either may leave some out; shown_in is null while no window shows the bag. A bag "
	    "item the character wears (the equipment or the hands show it) has worn: true.",
	    CCtrlSchema().choice("inventory", "bag|equip|hand|pack_animal0|pack_animal1|pack_animal2|pack_animal3|room|temp|share|guild|exchange_give|exchange_receive", "Which (bag by default)."),
	    true, methodInventory));
	endpoint.addMethod(new CCtrlFunctionMethod("craft.plan",
	    "The craft window (ui:interface:phrase_faber_execution, opened by a craft action) as it shows itself: open; plan (sheet, name; change: the plan slot, whose ui.click lists the "
	    "plans the character knows); lines, one per requirement: part (an item part such as Grip) or item (a specific item), needed, selected, materials (what its slots hold: "
	    "id, sheet, name, quality, quantity, bag_slot or from), and while it lacks some, add (the empty slot: ui.click opens its list) and offered (what that list shows, in its "
	    "order: ui.click ui:interface:phrase_faber_mp_selection:list:<n> picks the n-th, which takes as much of that stack as the line still needs). A stack the line holds "
	    "is not offered again: a ui.click on its filled slot opens the quantity window (ui:interface:phrase_faber_mp_quantity). result: the preview (sheet, name, quality, quantity, stats with the values the window shows, "
	    "grayed for a stat the item will not use); success: the success rate text; can_start, and missing (the lines short of what they need) when not; grayed while the "
	    "window waits for another (the crafted items); start: the button that makes the item, into the Crafted Items window (ui:interface:temp_inventory).",
	    CCtrlSchema(), true, methodCraftPlan));
	endpoint.addMethod(new CCtrlFunctionMethod("missions.list",
	    "The journal, the character's missions (journal 'character', index 0 to 14) and the group's, the team's missions and then the guild's (journal 'group', index 15 and on): each with its "
	    "index (the one CSR commands take), title, detail, finished (0 under way, 1 succeeded, 2 failed; state says it in words), goals (text, and npc_alias when the goal "
	    "shows an NPC's icon; the count in the text of a goal under way is what is left, as the journal shows it) and compass targets (title, and x, y in world "
	    "metres as world.self gives positions), the ones the game's compass menu and map show: a target stays until the mission's script removes it, so an "
	    "earlier step's NPC may still be among them, and a finished mission keeps its targets until it leaves the journal. strings_arrived false means some "
	    "text is on its way: ask again. character_journal counts the character's 15 places: a finished mission keeps its place until it is removed "
	    "(ah.run mission_abandon with its index), and a full journal takes no new mission.",
	    CCtrlSchema(), true, methodMissions));
	// the NPC methods take the target as a click does, so they are not read-only; they wait for the server in their poll
	endpoint.addMethod(newMethod("npc.options",
	    "Talks to an NPC as a player's right-click does: targets it (slot, dataset or name, the nearest living one of that name; the target by default), waits for "
	    "the server's answer to the target and for the texts (wait seconds, 5 by default), and lists what the game offers now, each with option (its id), kind and "
	    "text: the lines of its context menu (trade, trainer, teleport, missions, mission_option with the step's text and give when it opens the give window, "
	    "web_page, guild_creation, ...), the options of its bubble (bubble0..7, the bubble's text read to the last page as its next button does; on_screen false "
	    "while the NPC is outside the camera's view, which hides the bubble, though its options run all the same), the mission "
	    "accept window (accept, refuse) and the open bot chat page (page: a mission list as mission0.. with title and state, a shop's or trainer's items in "
	    "brief with what they are paid in, the give window's items and give, and close). npc.choose runs one. The talk lines need the character within their "
	    "range (8 m, an outpost building 16 m), not fighting nor riding, and no bot chat page open: out_of_range lists those too far with their range, talk says "
	    "what else hides them; mission options show at any distance. The menu's News line is left out (its handler talks to players only). A player, a corpse "
	    "and a forage source are refused. synced false: the server had not answered the target; strings_arrived false: some text is still on its way; said: "
	    "the NPC's chat lines and the system lines shown meanwhile.",
	    CCtrlSchema()
	        .integer("slot", "The NPC's slot (world.entities).")
	        .integer("dataset", "Or its dataset id (world.entities), which stays the NPC's while slots are reused.")
	        .str("name", "Or its name: the nearest living entity of that name.")
	        .number("wait", "Seconds to wait for the server (5 by default, 30 at most)."),
	    false, methodNpcOptions, pollNpc));
	endpoint.addMethod(newMethod("npc.choose",
	    "Runs an option that npc.options lists, as the player's click on it does (the menu line's action, the button, the mission list's entry, the bubble's link), "
	    "and waits for the game's answer instead of making the caller poll: a page or window that opens, the NPC's bubble, the accept window, a change of the "
	    "journal or a line of the NPC, then a moment for its texts and lists, up to wait seconds (5 by default); system messages alone do not end the wait. "
	    "Answers what npc.options answers after it, with chose, answered (false when nothing new showed in time), opened (the windows that opened) and said (the "
	    "NPC's chat lines and the system lines shown meanwhile); a choice that teleports answers teleported instead. option is the id (trade_phrase, mo0, "
	    "mission2, bubble1, accept, refuse, give, close, ...) or the text the option shows, without case. The NPC is the target unless given. An open game "
	    "context menu is closed first, as the menu closes once a line ran; another modal window (a message box, the give window's money dialog) refuses it, "
	    "as a click would not reach the option. A grayed option is refused, as the game does not run it. Missions: choose_mission, then mission<N> (the accept window with the "
	    "mission's text), then accept. A mission step: its mo<N>, then the bubble's options (bubble<N>); a give step opens the give window (put the items in its "
	    "slots with ui.drag, then give). close ends a bot chat page.",
	    CCtrlSchema()
	        .str("option", "The option id or text, as npc.options lists it.", true)
	        .integer("slot", "The NPC's slot (world.entities); the target by default.")
	        .integer("dataset", "Or its dataset id (world.entities).")
	        .str("name", "Or its name: the nearest living entity of that name.")
	        .number("wait", "Seconds to wait for the answer (5 by default, 30 at most)."),
	    false, methodNpcChoose, pollNpc));
	endpoint.addMethod(newMethod("skills.list",
	    "The character's skills as its skills window shows them, from the roots down: code, name, level (with buffs), base (without, when it differs), max (the "
	    "skill's last level), progress (percent toward the next level) and parent. At max, the skill still takes XP while the skills below it are not open: the "
	    "XP of one more level opens them at max + 1, and the skill has opens (their codes) and progress toward that; a skill at max without opens takes no more "
	    "XP. By default the trained ones only; all adds "
	    "those the window shows at 0; contains filters by name or code. skill_points: the unspent skill points per category (fight, magic, craft, harvest), "
	    "which trainers take, as the windows show them.",
	    CCtrlSchema().boolean("all", "Also the skills the window shows at 0.").str("contains", "Only skills whose name or code contains this, without case."), true,
	    methodSkills));
	endpoint.addMethod(newMethod("team.list",
	    "The character's team as its team window shows it: in_team; size (with the character) and character (leader, successor or member); members, the "
	    "others, each with name, hp, sap and stamina (percents of its maximum, from the window's bars; hp below 0 while dead), dead, x, y and distance in "
	    "metres from the character (from its entity while it is in vision, which gives slot and dataset, else the server's last report of its position; none "
	    "before the first), leader, and successor (who leads when the leader leaves). invitation: a team invitation waiting for the character's answer, the "
	    "window the game shows for it, with its text and the buttons accept and decline to ui.click (an invitation the character sent is the other player's to "
	    "answer: the client knows nothing of it). A member farther than 50 m from a kill gets no XP of it unless the creature fought it: the attention says "
	    "once when a member joins, leaves or goes farther than 50 m from the character (it counts as near again within 40 m), and while a member is dead or "
	    "an invitation waits; each change is a team event (get_events kinds team: action joined, left, far, near, dead or alive, with name and distance).",
	    CCtrlSchema(), true, methodTeam));
	// marking the lines read changes what the attention of the driving tool says: it takes the lease
	endpoint.addMethod(newMethod("chat.unread",
	    "The player chat lines not read yet, oldest first: every channel (tell, team, guild, region, universe, say, shout, dyn), from players only (not the "
	    "character's own lines coming back, nor NPCs or system lines), and the server's broadcasts (channel broadcast, sender server: game master "
	    "announcements, shutdown warnings), with channel, sender, text and age_s, the seconds since it arrived. Marks them read "
	    "unless keep. The latest 200 are kept, until the character leaves the game; the attention of the answers counts them.",
	    CCtrlSchema().boolean("keep", "Leave the lines unread."), false, methodChatUnread));
	// the ring methods check their arguments against their schemas (newMethod): an argument name they do not have, or a
	// value of another type, is refused rather than taken for one not given
	endpoint.addMethod(newMethod("ring.state",
	    "The scenario editor: its mode (edition, test, dm, animation...) and the index of the current act (0 the permanent act); in edition mode also the "
	    "scenario and current act, the selection, and whether undo and redo can run.",
	    CCtrlSchema(), true, methodRingState));
	endpoint.addMethod(newMethod("ring.tree",
	    "The scenario tree, or the tree below an instance (id): every property of every instance, with InstanceId and Class; arrays of the editor count from 0. depth (4 by default) and max (3000 items) bound it.",
	    CCtrlSchema().str("id", "An instance id (the scenario by default).").integer("depth", "Levels to follow (4 by default).").integer("max", "Items at most (3000 by default)."), true,
	    methodRingTree));
	// the editor sends its requests to the server, which applies them and sends the change back to every editor
	static const char *const s_RingRequest = " The server applies the request a moment later, and ring.tree shows it from then on; a quit right after it can lose it.";
	// ring.set, ring.create, ring.erase and ring.move change the scenario through the editor's requests with the checks
	// their descriptions name, which follow the editor's tools for places, lists and the frame of the scenario, but not
	// every check of its windows (ring.set writes any property of its type, ring.create makes any class): privileged, so
	// they run only in a client whose content is trusted. The co-editors get what they request.
	// a ghost is a local node of the editor, which the editor's requests do not reach: the ring methods refuse it
	static const char *const s_RingGhost = " A ghost (a local node of the editor: the parts a bandit camp or a fauna feature shows) is refused, as no request reaches it.";
	ICtrlMethod *ringSet = newMethod("ring.set",
	    std::string("Sets a property of an instance through the editor's request, as its property windows do: it reaches the server and the co-editors, and can be undone. "
	                "The value is checked against the type the instance's class declares for the property (a number, a string, a reference); a sub-object or a list is "
	                "not replaced, and nothing else is tested (a Position is written where it is given).")
	        + s_RingGhost + s_RingRequest,
	    CCtrlSchema().str("id", "The instance id.", true).str("property", "The property name.", true).any("value", "The value: a string, a number, or {ref = id} for a reference to an instance.", true), false, methodRingSet);
	ringSet->setPrivileged(true);
	endpoint.addMethod(ringSet);
	endpoint.addMethod(newMethod("ring.palette",
	    "The elements of the editor's palette (NPCs, creatures, objects): id and name, filtered by a word or an id prefix such as palette.entities.creatures. ring.create takes the id as base.",
	    CCtrlSchema().str("contains", "Only ids or names containing this.").str("prefix", "Only ids starting with this.").integer("max", "At most this many (100 by default)."), true,
	    methodRingPalette));
	// the point limits come from the drawing tool's own constants; the group radius is r2.MaxGroupRadius, which only the
	// editor's Lua holds
	ICtrlMethod *ringCreate = newMethod("ring.create",
	    std::string("Creates an instance in the scenario through the editor's request, as its tools do: an entity (an NPC, a creature, an object) from a palette element (base, as ring.palette lists them), "
	                "the way the palette makes it (a custom NPC, such as a civilian, with a random look and name of its people: set SheetClient, the look properties and Name in values); a feature by class (TalkTo, Timer, ZoneTrigger...) as its own createComponent makes it at values.Position, with args after x and y "
	                "for the ones that take more (BanditCamp, Fauna, Counter, Timer, Creature); other components by class (NpcGrpFeature, Region, Road, ChatSequence...); a group, a region and a route "
	                "are named as the editor names them. values sets properties first (Name, Position {x, y, z}, Angle...), each of the type its class declares: {ref = id} is a "
	                "reference to an instance, an object with Class a new component of that class built with its own values, an object without Class fills that sub-object (Event, Action), "
	                "and an array appends to that list (Actions, Points, Components), so an event handler comes with its steps and a group with its members in one request. The items of "
	                "a list the editor fills with components (Points, Components, Actions, Conditions, Activities, ChatSequences, Features, Acts) are objects with Class, and every "
	                "entity among them has a Base the palette holds; a region's Points take RegionVertex, a route's WayPoint, a group's Components the NPCs and creatures grouping "
	                "takes (no object and no plant, by class or by SheetClient as the editor's isBotObject and isPlant test them, all of the Category and SubCategory of its leader), "
	                "a group has two members at least, a default feature's Components take entities, regions and routes, an act's Features features, groups and dialogs (an act "
	                "made here gets its default feature first, as the editor makes one, and needs values.LocationId naming a Location of the scenario, as the act tool gives it "
	                "one), an act goes only into the scenario's Acts, an event handler's Actions and Conditions take "
	                "its steps and conditions, a behavior's Actions its event handlers and Activities its sequences, the Components of a dialog and of an activity sequence their "
	                "steps, a dialog step's Actions its chat actions, and so for the list a single component goes into. Ghosts, which the editor fills with local nodes only, is "
	                "refused. A new group takes existing entities too, as grouping does: {ref = id} items in its values.Components move into it after it is made, in the same action, "
	                "keeping their place in the world (after the new members, in their order), each instance once, not a ghost, from a default feature or a group of the group's act, "
	                "under the same kind, category and radius rules, new and existing members two at least; a group they leave with fewer than two members is dissolved first, as "
	                "the editor ungroups before it groups (all its members to the act's default feature, keeping their place, and the group erased), the joining ones moving on from "
	                "there. With base given, values.Base is refused. The new group's parent must not "
	                "be a joining entity or below one, nor a group the action dissolves or below one. It goes where the editor's tools put it unless parent says otherwise: an "
	                "entity into the current act's default feature, an "
	                "object, a region and a route into the permanent act's; a feature, a group and a dialog into the current act's Features. The parent must hold a list of that "
	                "property among its own attributes, must not be a ghost (a local node of the editor), and position must be one the list has (-1 the end), not 0 in an act's "
	                "Features nor in the scenario's Acts, the places of the default feature and of the permanent act. What stands in the "
	                "world needs values.Position. A position off the ground the AI can use (the tops of root mounds and "
	                "pillars, cliffs, the rim) is refused where the editor's tools refuse it: what stands in the world, a feature or a dialog, an entity given in the values of a "
	                "component that is not a feature (a group's members), a point of a region or route, and the zones of a ZoneTrigger, BanditCamp or Fauna (inside and at every "
	                "point); the outline of a region, which the drawing tool refuses when it crosses itself, is not tested. Each of these positions given without z stands on the ground: "
	                "its z is the ground's height at its place in the world, relative to what holds it. ")
	        + toString("A route has %u to %u points and a region %u to %u, as the drawing and new vertex tools give them: fewer or more in values.Points (left out, it holds "
	                   "none), or a point added to a region or a route that has %u, is refused. ",
	            (uint)R2::CToolDrawPrim::RoadMinNumPoints, (uint)R2::CToolDrawPrim::PrimMaxNumPoints, (uint)R2::CToolDrawPrim::RegionMinNumPoints,
	            (uint)R2::CToolDrawPrim::PrimMaxNumPoints, (uint)R2::CToolDrawPrim::PrimMaxNumPoints)
	        + "The members of a group stay within r2.MaxGroupRadius (20 m in the editor's Lua) of each other, as grouping and the move tool keep them: members given in values "
	          "farther apart, or an entity put below a group farther from one of its members, are refused. It is refused when the act has no room left, as the palette tools "
	          "test it: an entity and the entities in values count on the AI quota, objects on the static one. A feature needs room on the AI quota for what it makes (a bandit "
	          "camp its bandits, a fauna feature its herds and itself, the others one), as most feature tools test it; HuntTask, KillNpc, LootSpawner, ProximityDialog, Quest, "
	          "SceneryObjectRemover, TargetMob and VisitZone only need the smaller of the two quotas not spent, as their tools test it; TalkTo, RewardProvider, NpcInteraction, "
	          "SceneryObjectInteraction and SceneryObjectInteractionTaskStep, whose tools warn but never refuse, are refused on the AI quota all the same (Quest and "
	          "NpcInteraction exist only when the editor loads its dynamic features, R2EDLoadDynamicFeatures). Returns its instance id."
	        + s_RingRequest,
	    CCtrlSchema()
	        .str("base", "A palette element id, for an entity.")
	        .str("class", "The class: for a component that is not an entity, or to override the palette's.")
	        .str("parent", "The parent instance id; by default where the editor's tools put it (see above).")
	        .str("property", "The property of the parent it goes in: by default Points for a point (RegionVertex, WayPoint) below a region or a route, Features for a feature, a group "
	                         "or a dialog, Components for the others.")
	        .integer("position", "Where in it (-1, the end, by default).")
	        .object("values", "Properties to set on it first.")
	        .any("args",
	            "For a feature, the arguments of its createComponent after x and y, within the bounds of its form: BanditCamp the count of bandits (1 to 12), the race "
	            "(0 to 3: Fyros, Matis, Tryker, Zorai), the level (0 to 4: 20, 70, 120, 170, 220, one the palette has bandits of and the Ring access allows); Fauna the count "
	            "of carnivores (1 to 12), a carnivore's palette id as the Fauna form lists them (r2.Palette.Entries.creature.creatures_predators, allowed by the Ring access, of "
	            "the form's ecosystems and of level 1 to 250), their name, and the same three for the herbivores (creatures_passive); Counter the value it starts from (at least 1) and the "
	            "value it triggers at (at least 0); Timer the seconds (0 to 999), the minutes (0 to 120) and cyclic (0 or 1), each optional; Creature the count (1 to 12), "
	            "a creature's palette id, their name, the ids of its sleep and food regions. The other features take none."),
	    false, methodRingCreate);
	ringCreate->setPrivileged(true);
	endpoint.addMethod(ringCreate);
	ICtrlMethod *ringErase = newMethod("ring.erase",
	    std::string("Deletes an instance through the editor's requests, removing what the editor's delete removes: an NPC whose parent is not a default feature and holds two "
	                "at most, such as a group of two, dissolves it (the other member goes to the default feature of the act, keeping its place in the world, and the parent is "
	                "erased with the instance); a point of a route of two erases the route, ")
	        + toString("and a point of a region of %u erases the region; anything else is erased alone, with what it holds. The answer's erased names what is erased. What the "
	                   "editor does not offer to delete (isDeletable: Deletable 0, the permanent act), the scenario and a default feature are refused.",
	            (uint)R2::CToolDrawPrim::RegionMinNumPoints)
	        + " An act is erased as the editor's act deletion does it: not the only act after the permanent one (the editor opens the act creation instead), and with its "
	          "Location in the same action when no other act names that Location (the answer's location names it); the editor alone renames the acts named by default "
	          "after it. A Location an act still names is refused."
	        + s_RingGhost + s_RingRequest,
	    CCtrlSchema().str("id", "The instance id.", true), false, methodRingErase);
	ringErase->setPrivileged(true);
	endpoint.addMethod(ringErase);
	ICtrlMethod *ringMove = newMethod("ring.move",
	    std::string("Moves an instance, through the editor's requests: to x, y of its Position, which is relative to its parent (the world for what an act holds, the origin of "
	                "the points of a drawn region or route, the group for its members), or below another parent. With x and y it sets z too, as the move tool writes the whole "
	                "Position: what stands in the world goes on the ground at its new place; a region, a route or a group is raised or lowered so that the first of its points or "
	                "members that lands on that ground stands on it, the others keeping their heights relative to it. Refused as the editor's move tool refuses it: a place off "
	                "the ground the AI can use for what stands in the world, and for every point of a region or route and every member of a group when they all were on that "
	                "ground before (otherwise one of them at least must land on it); a member of a group put farther than r2.MaxGroupRadius (20 m in the editor's Lua) from another "
	                "member of its group. The move tool also refuses a point of a region moved where the outline would cross itself; that test is not made here. A move below "
	                "another parent keeps the instance's place in the world, as grouping and ungrouping do (its Position is made relative to the new parent first; a reorder "
	                "below the same parent sends the move only). The new parent must hold a list of that property among its own attributes, must not be the instance nor below "
	                "it, nor a ghost, and position must be one the list has (-1 the end; within the list that holds it now, one fewer, as it leaves the list first), not 0 in an "
	                "act's Features nor in the scenario's Acts. The scenario, a default feature and the permanent act are not moved. Into another list, the list rules of ring.create "
	                "apply: a region's Points take RegionVertex and a route's WayPoint, up to the drawing tool's most points; a group's Components take the NPCs and creatures "
	                "grouping takes, of its leader's Category and SubCategory, within r2.MaxGroupRadius of its members where the instance will stand; a default feature, an act's "
	                "Features and the other lists of the editor take what ring.create says; an act goes only into Acts; Ghosts is refused. A group it leaves with one member is "
	                "dissolved first, in the same action, as the editor ungroups before it groups: all its members, this one included, go to the default feature of the group's "
	                "act keeping their place in the world, the group is erased, and this one moves on from there (the answer's dissolved names the group). ")
	        + toString("It is refused when it would leave its region with fewer than %u points or its route with one point, which the editor keeps no smaller (its delete "
	                   "erases them instead). ",
	            (uint)R2::CToolDrawPrim::RegionMinNumPoints)
	        + "The ground is not tested there. x and y go together and exclude parent, property and position (an empty parent or property, and position -1, count as not "
	          "given)."
	        + s_RingGhost + s_RingRequest,
	    CCtrlSchema()
	        .str("id", "The instance id.", true)
	        .number("x", "x of its Position, relative to its parent.")
	        .number("y", "y of its Position, relative to its parent.")
	        .str("parent", "Or a new parent instance id.")
	        .str("property", "Its property (Components by default).")
	        .integer("position", "Where in it (-1 by default)."),
	    false, methodRingMove);
	ringMove->setPrivileged(true);
	endpoint.addMethod(ringMove);
	endpoint.addMethod(newMethod("ring.undo", "Undoes the last editing action, or redoes with redo, as the editor's buttons do; returns whether more can be undone and redone.",
	    CCtrlSchema().boolean("redo", "Redo instead."), false, methodRingUndo));
	endpoint.addMethod(newMethod("ring.select", "Selects an instance in the editor, or none with an empty id.", CCtrlSchema().str("id", "The instance id.", true), false,
	    methodRingSelect));
}

} // ClientCtrl

#endif // RYZOM_HAS_CLIENT_CTRL

/* End of client_ctrl_game.cpp */
