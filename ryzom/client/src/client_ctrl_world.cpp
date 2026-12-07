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

// The world methods of the control endpoint: world.self, world.entities, world.target, world.go_to,
// world.stop, world.face, camera.get, camera.set, world.collision, and the landmarks of the map:
// map.landmarks, map.add_landmark, map.remove_landmark, map.rename_landmark. They act as the player's
// input does: a target is a selection, a move turns and autowalks along a planned path (to an entity
// until a straight move reaches it, then the client's own move goes on; in a straight line with the
// collision's sliding when asked), the camera is the player's camera, a user landmark is made, removed
// and renamed as the map's menu does it. Positions are world metres (x east, y north, z up); headings
// are degrees, counterclockwise from east, as atan2 gives them.

#include "stdpch.h"

#include "client_ctrl_methods.h"

#ifdef RYZOM_HAS_CLIENT_CTRL

#include "nel/gui/action_handler.h"
#include "nel/gui/db_manager.h"
#include "nel/misc/aabbox.h"
#include "nel/misc/algo.h"
#include "nel/misc/cdb_leaf.h"
#include "nel/misc/common.h"
#include "nel/misc/i18n.h"
#include "nel/misc/line.h"
#include "nel/misc/sheet_id.h"
#include "nel/pacs/global_retriever.h"
#include "nel/pacs/u_global_position.h"
#include "nel/pacs/u_global_retriever.h"
#include "nel/pacs/u_move_container.h"
#include "nel/pacs/u_move_primitive.h"

#include "client_cfg.h"
#include "continent.h"
#include "continent_manager.h"
#include "entities.h"
#include "entity_cl.h"
#include "far_tp.h"
#include "game_context_menu.h"
#include "game_share/mode_and_behaviour.h"
#include "interface_v3/group_map.h"
#include "interface_v3/interface_manager.h"
#include "motion/user_controls.h"
#include "pacs_client.h"
#include "sheet_manager.h"
#include "string_manager_client.h"
#include "user_entity.h"
#include "view.h"
#include "world_database_manager.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <queue>

#ifdef DEBUG_NEW
#define new DEBUG_NEW
#endif

using namespace NLMISC;

namespace ClientCtrl {

namespace {

const double s_Pi = 3.14159265358979323846;
// the bounds of the numbers the methods take: a value beyond them is a mistake of the caller, which the engine's
// floats and angles would carry on (a heading of infinity turns the character to NaN for good)
const double s_MaxCoordinate = 1e6; // metres: the world is some tens of kilometres across
const double s_MaxDegrees = 3600; // ten turns
// a jump of the character between two polls that no run makes: a teleport
const double s_TeleportJump = 100;

/// Reads a number of an object (the arguments, or an object among them) into value: absent or null leaves value as it
/// is; false with the call failed when it is not a number, not finite, or beyond limit either way
bool readNumber(CCtrlCall &call, const CJsonValue &object, const char *name, double limit, double &value)
{
	const CJsonValue &arg = object.get(name);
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

/// The point x, y of an object: false with the call failed unless both are there, as numbers within the world
bool readPoint(CCtrlCall &call, const CJsonValue &object, double &x, double &y)
{
	if (object.get("x").isNull() || object.get("y").isNull())
	{
		call.fail("a point needs both x and y");
		return false;
	}
	return readNumber(call, object, "x", s_MaxCoordinate, x) && readNumber(call, object, "y", s_MaxCoordinate, y);
}

double round2(double v)
{
	return floor(v * 100.0 + 0.5) / 100.0;
}

/// An angle in radians brought to -pi..pi, by fmod: a loop that adds or takes a turn never ends for a value far beyond
/// one, once a turn is below the precision of the double
double normaliseRadians(double a)
{
	a = fmod(a, 2 * s_Pi);
	if (a > s_Pi)
		a -= 2 * s_Pi;
	else if (a < -s_Pi)
		a += 2 * s_Pi;
	return a;
}

/// A heading in degrees from 0 to 360, to a tenth
double degrees(double radians)
{
	double d = fmod(radians * 180.0 / s_Pi, 360.0);
	if (d < 0)
		d += 360.0;
	d = floor(d * 10.0 + 0.5) / 10.0;
	return d >= 360.0 ? d - 360.0 : d;
}

CJsonValue posJson(const CVectorD &p)
{
	return CJsonValue::object().set("x", round2(p.x)).set("y", round2(p.y)).set("z", round2(p.z));
}

double flatDistance(const CVectorD &a, const CVectorD &b)
{
	return (CVectorD(a.x, a.y, 0) - CVectorD(b.x, b.y, 0)).norm();
}

// metres: two places more than this apart in height, and more than their distance on the ground (steeper than the
// slopes a character walks up), are on two levels: two floors of a building, or the ground and a ledge above it
const double s_LevelGap = 2.0;

/// Whether two places are on the same level (s_LevelGap); slack: how much more height a swimmer's place may be off
/// (swimDepth)
bool sameLevel(const CVectorD &a, const CVectorD &b, double slack = 0.0)
{
	double gap = fabs(a.z - b.z) - slack;
	return gap <= s_LevelGap || gap <= flatDistance(a, b);
}

/// How far below its ground an entity's position may be: a swimmer floats under the water line (up to some 1.6 m), so
/// the height of a swimmer at a bank and of one standing on it differ by more than their levels do
double swimDepth(const CEntityCL *e)
{
	MBEHAV::EMode mode = e->mode();
	return mode == MBEHAV::SWIM || mode == MBEHAV::SWIM_DEATH || mode == MBEHAV::MOUNT_SWIM ? 2.0 : 0.0;
}

/// Whether an entity has a dataset id: the entities the client makes itself (those of the Ring editor) have none, and
/// the character has none until the shard gives it
bool hasDataset(const CEntityCL *e)
{
	return e->dataSetId() != CLFECOMMON::INVALID_CLIENT_DATASET_INDEX;
}

const char *typeName(const CEntityCL *e)
{
	switch (e->Type)
	{
	case CEntityCL::User: return "user";
	case CEntityCL::Player: return "player";
	case CEntityCL::NPC: return "npc";
	case CEntityCL::Fauna: return "fauna";
	case CEntityCL::ForageSource: return "forage_source";
	default: return "entity";
	}
}

/** An entity as the world methods give it, short: slot, dataset (the id that stays with the entity while it exists,
 * where a slot is given to another entity once it leaves the vision; none for an entity without one), name, type, x, y,
 * distance on the ground, and only when they say something: mode when not NORMAL, z when the entity is more than 2 m
 * above or below the character. details adds z, mode, sheet and heading always.
 */
CJsonValue entityJson(uint slot, CEntityCL *e, bool details = false)
{
	CJsonValue o = CJsonValue::object();
	o.set("slot", slot);
	if (hasDataset(e))
		o.set("dataset", (uint32)e->dataSetId());
	std::string name = e->getDisplayName();
	o.set("name", name);
	// an entity without a name id has no name to wait for
	if (name.empty() && e->getNameId() != 0)
		o.set("name_arrived", false);
	o.set("type", typeName(e));
	o.set("x", round2(e->pos().x));
	o.set("y", round2(e->pos().y));
	if (details || (UserEntity != nullptr && fabs(e->pos().z - UserEntity->pos().z) > s_LevelGap))
		o.set("z", round2(e->pos().z));
	if (UserEntity != nullptr)
		o.set("distance", round2(flatDistance(e->pos(), UserEntity->pos())));
	if (details || e->mode() != MBEHAV::NORMAL)
		o.set("mode", MBEHAV::modeToString(e->mode()));
	if (details)
	{
		o.set("sheet", e->sheetId().toString());
		o.set("heading", degrees(e->frontYaw()));
	}
	return o;
}

/// An entity named in a message: its name and dataset id
std::string entityLabel(CEntityCL *e)
{
	std::string name = e->getDisplayName();
	return (name.empty() ? std::string("an entity without a name yet") : "'" + name + "'")
	    + (hasDataset(e) ? toString(" (dataset %u)", (uint32)e->dataSetId()) : std::string(" (no dataset)"));
}

// The slots of the entity table: an entity can be in any of them (the frontend gives the slots), while
// CEntityManager::nbEntitiesAllocated is how many are in use, not where they end
uint slotCount()
{
	return (uint)EntitiesMngr.entities().size();
}

/** The entity the arguments name, as the methods that act on one take it: dataset, the id world.entities gives, which
 * stays with the entity while it exists (looked up in the slots each time); slot, which the client gives to another
 * entity once this one leaves the vision, so that a slot listed a while ago may hold another entity now (with dataset
 * too, the call is refused then); or name, the nearest living entity of that name (dead true takes corpses too). A name
 * given with a slot or a dataset must be the entity's. nullptr with the call failed and why.
 */
CEntityCL *findEntity(CCtrlCall &call, uint &slot)
{
	const CJsonValue &args = call.getArgs();
	const CJsonValue &slotArg = args.get("slot"), &datasetArg = args.get("dataset");
	const std::string &name = args.get("name").getString();
	if (!slotArg.isNull() && (!slotArg.isNumber() || slotArg.getNumber() < 0 || slotArg.getNumber() >= slotCount() || slotArg.getNumber() != floor(slotArg.getNumber())))
	{
		call.fail(toString("slot is a whole number from 0 to %u", slotCount() - 1));
		return nullptr;
	}
	if (!datasetArg.isNull() && (!datasetArg.isNumber() || datasetArg.getNumber() < 0 || datasetArg.getNumber() > 4294967295.0 || datasetArg.getNumber() != floor(datasetArg.getNumber())))
	{
		call.fail("dataset is the id world.entities gives an entity: a whole number");
		return nullptr;
	}
	CEntityCL *e = nullptr;
	if (!datasetArg.isNull())
	{
		uint32 dataset = (uint32)datasetArg.getInt(0);
		// the id of no entity: the entities without one (those of the Ring editor) have it all
		if (dataset == CLFECOMMON::INVALID_CLIENT_DATASET_INDEX)
		{
			call.fail(toString("dataset %u is the id of no entity: an entity without a dataset (world.entities gives it none) is named by slot", dataset));
			return nullptr;
		}
		e = EntitiesMngr.getEntityByCompressedIndex(dataset);
		if (!slotArg.isNull())
		{
			slot = (uint)slotArg.getInt(0);
			CEntityCL *inSlot = EntitiesMngr.entity(slot);
			if (inSlot != e || e == nullptr)
			{
				std::string now = inSlot == nullptr ? toString("slot %u is empty now", slot)
				                                    : toString("slot %u holds %s now: the slot was given to another entity", slot, entityLabel(inSlot).c_str());
				std::string where = e != nullptr ? toString("dataset %u is in slot %u", dataset, (uint)e->slot()) : toString("dataset %u has left the vision", dataset);
				call.fail(now + "; " + where);
				return nullptr;
			}
		}
		if (e == nullptr)
		{
			call.fail(toString("no entity of dataset %u in vision: it left the vision (or the id is not one world.entities gave)", dataset));
			return nullptr;
		}
		slot = e->slot();
	}
	else if (!slotArg.isNull())
	{
		slot = (uint)slotArg.getInt(0);
		e = EntitiesMngr.entity(slot);
		if (e == nullptr)
		{
			call.fail(toString("no entity in slot %u", slot));
			return nullptr;
		}
	}
	else
	{
		if (name.empty())
		{
			call.fail("dataset, slot or name says which entity");
			return nullptr;
		}
		// the nearest of that name, living unless dead is asked for, with its place known
		const bool dead = args.get("dead").getBool(false);
		uint corpses = 0, placeless = 0;
		double bestDistance = 1e30;
		for (uint i = 1; i < slotCount(); ++i)
		{
			CEntityCL *candidate = EntitiesMngr.entity(i);
			if (candidate == nullptr || toLowerAscii(candidate->getDisplayName()) != toLowerAscii(name))
				continue;
			if (!candidate->firstPositionReceived())
			{
				++placeless;
				continue;
			}
			if (candidate->isDead() && !dead)
			{
				++corpses;
				continue;
			}
			double d = (candidate->pos() - UserEntity->pos()).norm();
			if (d < bestDistance)
			{
				bestDistance = d;
				e = candidate;
				slot = i;
			}
		}
		if (e == nullptr)
		{
			if (corpses > 0)
				call.fail(toString("no living entity named '%s' in vision, only %u dead (dead true takes them)", name.c_str(), corpses));
			else if (placeless > 0)
				call.fail(toString("'%s' is not in vision yet: the client knows the entity, but its position has not come", name.c_str()));
			else
				call.fail(toString("no entity named '%s' in vision (world.entities lists them; vision ends about 100 m away, and those in another building "
				                   "or room are not in it): a point x, y is reached without it",
				    name.c_str()));
			return nullptr;
		}
		return e;
	}
	if (!name.empty() && toLowerAscii(e->getDisplayName()) != toLowerAscii(name))
	{
		call.fail(toString("slot %u holds %s, not '%s'", slot, entityLabel(e).c_str(), name.c_str()));
		return nullptr;
	}
	if (!e->firstPositionReceived())
	{
		call.fail(toString("%s is not in vision yet: the client knows the entity, but its position has not come", entityLabel(e).c_str()));
		return nullptr;
	}
	return e;
}

/// Whether the player could select the entity, as a click or /target does: false with the call failed and why
bool checkSelectable(CCtrlCall &call, uint slot, CEntityCL *e)
{
	if (!e->properties().selectable())
	{
		call.fail(toString("the entity in slot %u cannot be selected: a click or /target does not select it either", slot));
		return false;
	}
	if (slot == UserEntity->mount())
	{
		call.fail(toString("slot %u is the character's mount, which a click does not select", slot));
		return false;
	}
	return true;
}

// *** what the target offers ***
//
// The actions the game offers on the target are the lines of its context menu: CGameContextMenu makes them from the
// state of the selection and of the character (a corpse to quarter or loot, a creature to attack, the talk lines and
// mission options of an NPC, a player to invite or trade with, the orders of the character's own animals), and
// getShownLines gives them whether the menu is open or not. Each comes with what runs it here: the line's action handler
// with ah.run, the lines npc.options lists with npc.choose (which waits for the server's answer), a player's talk line
// with chat.send. The attention names them when they change and while the target is a corpse, the events say each
// change, and world.self and world.target list them in full.

// the lines of the menu that do not depend on the target: the free look, the autowalk, getting off the mount, leaving a
// fight or the team; and News, which the menu shows for an NPC, but whose handler talks to players only
const char *const s_NotTargetLines[] = { "free_look", "move", "stop", "unseat", "disengage", "quit_team", "news" };
// the lines npc.choose runs, as npc.options lists them, besides the mission options (mo<N>) and the Ring's (mr<N>)
const char *const s_NpcLines[] = { "trade_item", "trade_pact", "trade_phrase", "trade_teleport", "trade_faction", "trade_cosmetic", "trade_guild_options",
	"trade_outpost_building", "trade_guild_role_master", "choose_mission", "create_guild", "choose_zc_charge", "cancel_zc_charge", "web_page",
	"outpost_state", "build_totem" };
// the lines the menu shows for nearly every entity: listed in full, left out of the attention
const char *const s_CommonLines[] = { "info", "follow", "assist" };
// ms: how long a new target's actions wait for the server's answer to the selection (its programs, mission options and
// web page come with it) and for the server's texts of its lines
const TTime s_TargetSyncWait = 3000;
// the actions the attention names at most
const uint s_TargetBriefMax = 6;

bool inList(const char *const *list, uint count, const std::string &id)
{
	for (uint i = 0; i < count; ++i)
		if (id == list[i])
			return true;
	return false;
}

/// A mission option (mo<N>) or a Ring mission (mr<N>) of the menu: lines whose text is the server's
bool isMissionLine(const std::string &id)
{
	return id.size() > 2 && (id.compare(0, 2, "mo") == 0 || id.compare(0, 2, "mr") == 0) && isdigit((unsigned char)id[2]);
}

/// Whether the server answered the client's counted actions, the last selection among them: the menu's data from the
/// server is the target's then, as the menu's copy of it waits for the same (CServerToLocalAutoCopy)
bool contextMenuSynced()
{
	return ClientCfg.Local
	    || CInterfaceManager::getInstance()->localActionCounterSynchronizedWith(NLGUI::CDBManager::getInstance()->getDbProp("SERVER:TARGET:CONTEXT_MENU:COUNTER", false));
}

/// The params of a menu line for the target: the beast_order lines' beast_index=@UI:GCM_BEAST_SELECTED, which the open
/// menu sets to the animal it was opened on, is the target's own index among the character's animals (as the order
/// takes it, 0 being all of them)
std::string resolvedParams(CEntityCL *target, const std::string &params)
{
	static const std::string beastSelected = "beast_index=@UI:GCM_BEAST_SELECTED";
	std::vector<std::string> parts;
	splitString(params, "|", parts);
	std::string out;
	for (uint i = 0; i < parts.size(); ++i)
	{
		sint index;
		if (parts[i] == beastSelected && target->getPackAnimalIndexInDB(index))
			parts[i] = toString("beast_index=%d", index + 1);
		out += (out.empty() ? "" : "|") + parts[i];
	}
	return out;
}

/// An action the target offers: the menu line's id and text, the method and args that run it, grayed when the menu
/// shows it but a click runs nothing
struct CTargetAction
{
	std::string Id;
	std::string Text;
	std::string Method;
	CJsonValue Args;
	bool Grayed;
	// the text is the server's (a mission step, a web page, an outpost, a Ring mission)
	bool ServerText;
	// a line of nearly every entity (s_CommonLines)
	bool Common;

	CTargetAction()
	    : Args(CJsonValue::object())
	    , Grayed(false)
	    , ServerText(false)
	    , Common(false)
	{
	}

	CJsonValue json() const
	{
		CJsonValue o = CJsonValue::object();
		o.set("id", Id);
		o.set("text", Text);
		o.set("method", Method);
		o.set("args", Args);
		if (Grayed)
			o.set("grayed", true);
		return o;
	}

	/// What the attention says of it: its text (lower case, a server's text quoted) and what runs it, marked privileged
	/// when the client refuses that method (its content is not trusted)
	std::string brief(bool trusted) const
	{
		std::string label;
		if (ServerText)
		{
			// a long text cut between two UTF-8 characters
			std::string::size_type cut = 57;
			while (Text.size() > 60 && cut > 0 && ((unsigned char)Text[cut] & 0xC0) == 0x80)
				--cut;
			label = "\"" + (Text.size() > 60 ? Text.substr(0, cut) + "..." : Text) + "\"";
		}
		else
			label = Text.empty() ? Id : toLowerAscii(Text);
		std::string run = Method;
		if (Method == "ah.run")
			run += " " + Args.get("name").getString() + (Args.get("params").getString().empty() ? std::string() : " " + Args.get("params").getString())
			    + (trusted ? std::string() : std::string(", privileged"));
		else if (Method == "npc.choose")
			run += " " + Args.get("option").getString();
		else if (Method == "chat.send")
			run += " tell to " + Args.get("to").getString();
		return label + " (" + run + ")";
	}
};

/// The actions the selection offers, as its context menu shows them now; false when the interface has no menu to ask
bool listTargetActions(CEntityCL *target, std::vector<CTargetAction> &actions)
{
	actions.clear();
	std::vector<CGameContextMenu::CShownLine> lines;
	if (!GameContextMenu.getShownLines(lines))
		return false;
	for (uint i = 0; i < lines.size(); ++i)
	{
		const CGameContextMenu::CShownLine &line = lines[i];
		if (inList(s_NotTargetLines, sizeof(s_NotTargetLines) / sizeof(s_NotTargetLines[0]), line.Id))
			continue;
		CTargetAction a;
		a.Id = line.Id;
		a.Text = trim(line.Text);
		a.Grayed = line.Grayed;
		a.ServerText = isMissionLine(line.Id) || line.Id == "web_page" || line.Id == "outpost_state";
		a.Common = inList(s_CommonLines, sizeof(s_CommonLines) / sizeof(s_CommonLines[0]), line.Id);
		if (isMissionLine(line.Id) || inList(s_NpcLines, sizeof(s_NpcLines) / sizeof(s_NpcLines[0]), line.Id))
		{
			a.Method = "npc.choose";
			a.Args.set("option", line.Id);
		}
		else if (line.Id == "talk" && target->isPlayer())
		{
			// the menu's talk opens a tell to the player
			a.Method = "chat.send";
			a.Args.set("channel", "tell");
			a.Args.set("to", target->getDisplayName());
		}
		else
		{
			a.Method = "ah.run";
			a.Args.set("name", line.Handler);
			std::string params = resolvedParams(target, line.Params);
			if (!params.empty())
				a.Args.set("params", params);
		}
		actions.push_back(a);
	}
	return true;
}

/// Whether the server's texts of the lines arrived: a line shows a placeholder while its text is on its way
bool serverTextsArrived(const std::vector<CTargetAction> &actions)
{
	for (uint i = 0; i < actions.size(); ++i)
	{
		if (!actions[i].ServerText)
			continue;
		const std::string &text = actions[i].Text;
		if (text.empty() || text == CI18N::get("uiMissionOptionNotReceived") || text == CI18N::get("uiWebPageNameNotReceived")
		    || text == CI18N::get("uiMissionRingNameNotReceived"))
			return false;
	}
	return true;
}

/// The target's actions into its entity object: actions; actions_synced false while the server has not answered the
/// selection (an NPC's talk lines and mission options come with its answer), strings_arrived false while the server's
/// text of a line is on its way; privileged on the actions whose method a client whose content is not trusted refuses
void setTargetActions(CJsonValue &o, CEntityCL *target)
{
	std::vector<CTargetAction> actions;
	if (!listTargetActions(target, actions))
	{
		o.set("actions", "unknown: the interface has no game context menu to ask");
		return;
	}
	const bool trusted = getEndpoint() != nullptr && getEndpoint()->isTrusted();
	CJsonValue list = CJsonValue::array();
	for (uint i = 0; i < actions.size(); ++i)
	{
		CJsonValue a = actions[i].json();
		if (!trusted && actions[i].Method == "ah.run")
			a.set("privileged", true);
		list.push(a);
	}
	o.set("actions", list);
	if (!contextMenuSynced())
		o.set("actions_synced", false);
	if (!serverTextsArrived(actions))
		o.set("strings_arrived", false);
}

// What the attention and the events last said of the target: the entity, and its actions as ids (grayed ones with a
// '~'), with the server's texts of the lines, to tell a change
bool s_TargetSeen = false;
uint s_TargetSeenSlot = CLFECOMMON::INVALID_SLOT;
uint32 s_TargetSeenDataset = CLFECOMMON::INVALID_CLIENT_DATASET_INDEX;
std::vector<std::string> s_TargetSeenActions;
std::string s_TargetSeenTexts;
// a change waits for an answer to carry it in the attention: in the text worldAttention gave last, then armed with the
// count of answers once the attention with it was set (worldAttentionSet)
bool s_TargetBriefPending = false;
bool s_TargetBriefInText = false;
bool s_TargetBriefArmed = false;
uint64 s_TargetBriefMark = 0;
// the entity whose lines wait for the server, since when (0: not waiting), and whether its wait ran out: its lines then
// go as they are, without waiting for a text again
uint s_TargetWaitSlot = CLFECOMMON::INVALID_SLOT;
uint32 s_TargetWaitDataset = CLFECOMMON::INVALID_CLIENT_DATASET_INDEX;
TTime s_TargetWaitSince = 0;
bool s_TargetWaitOver = false;

/// Forgets what was said of the target, out of the game: nothing is said of it then
void forgetTarget()
{
	s_TargetSeen = false;
	s_TargetSeenSlot = CLFECOMMON::INVALID_SLOT;
	s_TargetSeenDataset = CLFECOMMON::INVALID_CLIENT_DATASET_INDEX;
	s_TargetSeenActions.clear();
	s_TargetSeenTexts.clear();
	s_TargetBriefPending = false;
	s_TargetBriefInText = false;
	s_TargetWaitSlot = CLFECOMMON::INVALID_SLOT;
	s_TargetWaitDataset = CLFECOMMON::INVALID_CLIENT_DATASET_INDEX;
	s_TargetWaitSince = 0;
	s_TargetWaitOver = false;
}

/// The ids of the actions a click runs, of a list where the grayed ones end with '~'
std::vector<std::string> usableIds(const std::vector<std::string> &ids)
{
	std::vector<std::string> usable;
	for (uint i = 0; i < ids.size(); ++i)
		if (ids[i].empty() || ids[i][ids[i].size() - 1] != '~')
			usable.push_back(ids[i]);
	return usable;
}

/// The ids of a list of actions that the other does not have
CJsonValue missingIds(const std::vector<std::string> &from, const std::vector<std::string> &in)
{
	CJsonValue list = CJsonValue::array();
	for (uint i = 0; i < from.size(); ++i)
		if (std::find(in.begin(), in.end(), from[i]) == in.end())
			list.push(from[i]);
	return list;
}

/** Looks at what the target offers, for the attention: a change is a target event, and the attention names the actions
 * until an answer has carried them, and while the target is a corpse (what it offers lasts only until it goes). Returns
 * the actions to name, empty for none: those a click runs, without the lines of nearly every entity.
 */
std::string targetAttention(CLFECOMMON::TCLEntityId slot)
{
	s_TargetBriefInText = false;
	CEntityCL *t = slot != CLFECOMMON::INVALID_SLOT ? EntitiesMngr.entity(slot) : nullptr;
	std::vector<CTargetAction> actions;
	if (t != nullptr && !listTargetActions(t, actions))
		return std::string();
	const uint32 dataset = t != nullptr ? (uint32)t->dataSetId() : CLFECOMMON::INVALID_CLIENT_DATASET_INDEX;
	const bool otherEntity = !s_TargetSeen || (t != nullptr ? (uint)slot : (uint)CLFECOMMON::INVALID_SLOT) != s_TargetSeenSlot || dataset != s_TargetSeenDataset;
	// a new target's lines wait for the server's answer to the selection, which brings its programs (the selection
	// cleared them), and any line for its text, but not forever: once an entity's wait ran out, its lines go as they are
	if (t != nullptr && ((uint)slot != s_TargetWaitSlot || dataset != s_TargetWaitDataset))
	{
		s_TargetWaitSlot = slot;
		s_TargetWaitDataset = dataset;
		s_TargetWaitSince = 0;
		s_TargetWaitOver = false;
	}
	if (t != nullptr && !s_TargetWaitOver && ((otherEntity && !contextMenuSynced()) || !serverTextsArrived(actions)))
	{
		const TTime now = CTime::getLocalTime();
		if (s_TargetWaitSince == 0)
			s_TargetWaitSince = now;
		if (now - s_TargetWaitSince < s_TargetSyncWait)
		{
			// what the attention named is out of it meanwhile: the answers count again once it is back
			s_TargetBriefArmed = false;
			return std::string();
		}
		s_TargetWaitOver = true;
	}
	s_TargetWaitSince = 0;
	std::vector<std::string> ids;
	std::string texts;
	for (uint i = 0; i < actions.size(); ++i)
	{
		ids.push_back(actions[i].Grayed ? actions[i].Id + "~" : actions[i].Id);
		if (actions[i].ServerText)
			texts += actions[i].Id + "=" + actions[i].Text + "\n";
	}
	if (otherEntity || ids != s_TargetSeenActions || texts != s_TargetSeenTexts)
	{
		// the change, as an event: a new target with its actions, or the actions the same target gained and lost
		CJsonValue e = CJsonValue::object();
		if (t == nullptr)
			e.set("target", CJsonValue());
		else
		{
			CJsonValue target = CJsonValue::object();
			target.set("slot", (uint32)slot);
			if (hasDataset(t))
				target.set("dataset", dataset);
			target.set("name", slot == UserEntity->slot() ? std::string("(the character itself)") : t->getDisplayName());
			if (t->isDead())
				target.set("dead", true);
			e.set("target", target);
			CJsonValue usable = CJsonValue::array(), grayed = CJsonValue::array();
			for (uint i = 0; i < actions.size(); ++i)
				(actions[i].Grayed ? grayed : usable).push(actions[i].Id);
			e.set("actions", usable);
			if (grayed.size() > 0)
				e.set("grayed", grayed);
			if (!otherEntity)
			{
				const std::vector<std::string> now = usableIds(ids), before = usableIds(s_TargetSeenActions);
				CJsonValue added = missingIds(now, before), removed = missingIds(before, now);
				if (added.size() > 0)
					e.set("added", added);
				if (removed.size() > 0)
					e.set("removed", removed);
			}
			else
				e.set("new_target", true);
			if (!contextMenuSynced())
				e.set("synced", false);
		}
		// no target before and none now (out of the game and back) is no change
		if (t != nullptr || s_TargetSeenSlot != CLFECOMMON::INVALID_SLOT)
			addEvent("target", e);
		s_TargetSeen = true;
		s_TargetSeenSlot = t != nullptr ? (uint)slot : (uint)CLFECOMMON::INVALID_SLOT;
		s_TargetSeenDataset = dataset;
		s_TargetSeenActions.swap(ids);
		s_TargetSeenTexts.swap(texts);
		s_TargetBriefPending = true;
		s_TargetBriefArmed = false;
	}
	else if (s_TargetBriefPending && s_TargetBriefArmed && getEndpoint() != nullptr && getEndpoint()->getAnswerCount() > s_TargetBriefMark)
	{
		// an answer carried the change since the attention that names it was set (worldAttentionSet)
		s_TargetBriefPending = false;
	}
	if (t == nullptr || (!t->isDead() && !s_TargetBriefPending))
		return std::string();
	std::string brief;
	uint named = 0, more = 0;
	const bool trusted = getEndpoint() != nullptr && getEndpoint()->isTrusted();
	for (uint i = 0; i < actions.size(); ++i)
	{
		if (actions[i].Grayed || actions[i].Common)
			continue;
		if (named == s_TargetBriefMax)
		{
			++more;
			continue;
		}
		brief += (brief.empty() ? "" : ", ") + actions[i].brief(trusted);
		++named;
	}
	if (more > 0)
		brief += toString(" and %u more (world.self lists them)", more);
	s_TargetBriefInText = s_TargetBriefPending && !brief.empty();
	return brief;
}

/// What a walk to a target is for: the action the game runs once the character is there (CUserEntity::moveToAction), as
/// the line of the context menu or the action that started the walk; empty for a plain walk (a double click, the move
/// of a world.go_to to an entity)
const char *walkPurpose(CUserEntity::TMoveToAction action)
{
	switch (action)
	{
	case CUserEntity::Attack:
	case CUserEntity::CombatPhrase:
		return "attack";
	case CUserEntity::Quarter:
		return "quarter";
	case CUserEntity::Loot:
		return "loot";
	case CUserEntity::PickUp:
		return "pick up";
	case CUserEntity::ExtractRM:
		return "extract from";
	case CUserEntity::TradeItem:
	case CUserEntity::TradeFaction:
	case CUserEntity::TradeCosmetic:
		return "trade with";
	case CUserEntity::TradePhrase:
		return "train with";
	case CUserEntity::TradePact:
		return "buy a pact from";
	case CUserEntity::TradeTeleport:
		return "buy a teleport from";
	case CUserEntity::Mission:
	case CUserEntity::MissionRing:
		return "take a mission option of";
	case CUserEntity::DynamicMission:
	case CUserEntity::StaticMission:
		return "see the missions of";
	case CUserEntity::CreateGuild:
		return "create a guild with";
	case CUserEntity::News:
	case CUserEntity::Talk:
		return "talk to";
	case CUserEntity::Mount:
		return "mount";
	case CUserEntity::WebPage:
		return "open the web page of";
	case CUserEntity::Outpost:
		return "open the outpost window of";
	case CUserEntity::BuildTotem:
		return "build a spire at";
	default:
		return "";
	}
}

/// The entity a walk to a target or follow mode moves the character to: its target (CUserEntity::applyMotion), nullptr
/// when it has none or it left the vision (the character then stands where it is until the walk ends)
CEntityCL *walkEntity()
{
	CLFECOMMON::TCLEntityId slot = UserEntity->targetSlot();
	return slot != CLFECOMMON::INVALID_SLOT && slot < slotCount() ? EntitiesMngr.entity(slot) : nullptr;
}

/// The entity of a walk to a target or follow mode, for world.self: slot, dataset, name
CJsonValue walkJson()
{
	CJsonValue o = CJsonValue::object();
	CEntityCL *e = walkEntity();
	if (e == nullptr)
		return o.set("note", "no target in vision to go to: the character stands where it is until a movement ends it");
	o.set("slot", (uint32)UserEntity->targetSlot());
	if (hasDataset(e))
		o.set("dataset", (uint32)e->dataSetId());
	return o.set("name", e->getDisplayName());
}

/// Whether the walk to a target is the move of the world.go_to under way (defined with the moves)
bool goToWalks();

/** Ends a walk to a target and follow mode as a player's movement does (a movement or turn key: disableFollow, then a
 * move to no entity, which drops the action that waited for the walk and its action icon: resetAnyMoveTo). The game
 * moves and turns the character by them before the autowalk or a turn (CUserEntity::applyMotion), and a walk held by
 * what is in the way short of its target's place pushes on forever. Returns what it ended, empty for nothing.
 */
std::string endPendingWalk()
{
	CEntityCL *e = walkEntity();
	const std::string label = e != nullptr ? entityLabel(e) : std::string("a target no longer in vision");
	std::string ended;
	if (UserEntity->moveTo())
	{
		const std::string purpose = walkPurpose(UserEntity->getMoveToAction());
		ended = "the walk to " + (purpose.empty() ? label : purpose + " " + label);
	}
	if (UserEntity->follow())
		ended += (ended.empty() ? "following " : ", and following ") + label;
	UserEntity->disableFollow();
	UserEntity->moveTo(CLFECOMMON::INVALID_SLOT, 0.0, CUserEntity::None);
	return ended;
}

void methodSelf(CCtrlCall &call)
{
	if (!requireInGame(call))
		return;
	CJsonValue r = CJsonValue::object();
	r.set("name", UserEntity->getDisplayName());
	r.set("slot", (uint32)UserEntity->slot());
	if (hasDataset(UserEntity))
		r.set("dataset", (uint32)UserEntity->dataSetId());
	r.set("pos", posJson(UserEntity->pos()));
	r.set("heading", degrees(UserEntity->frontYaw()));
	r.set("mode", MBEHAV::modeToString(UserEntity->mode()));
	r.set("continent", ContinentMngr.getCurrentContinentSelectName());
	r.set("autowalk", UserControls.autowalkState());
	// the game runs the character to its target while an action waits for the walk there, and while it follows it
	if (UserEntity->moveTo())
	{
		CJsonValue walk = walkJson();
		const char *purpose = walkPurpose(UserEntity->getMoveToAction());
		if (*purpose != 0)
			walk.set("action", purpose);
		if (goToWalks())
			walk.set("by", "world.go_to");
		r.set("walking_to", walk);
	}
	if (UserEntity->follow())
		r.set("following", walkJson());
	CLFECOMMON::TCLEntityId target = UserEntity->selection();
	CEntityCL *t = target != CLFECOMMON::INVALID_SLOT ? EntitiesMngr.entity(target) : nullptr;
	if (t != nullptr)
	{
		CJsonValue o = entityJson(target, t);
		setTargetActions(o, t);
		r.set("target", o);
	}
	else
		r.set("target", CJsonValue());
	call.reply(r);
}

void methodEntities(CCtrlCall &call)
{
	if (!requireInGame(call))
		return;
	const CJsonValue &args = call.getArgs();
	double radius = 100.0;
	if (!readNumber(call, args, "radius", s_MaxCoordinate, radius))
		return;
	std::string type = args.get("type").getString();
	std::string contains = toLowerAscii(args.get("contains").getString());
	uint max = (uint)std::max((sint64)1, std::min((sint64)1000, args.get("max").getInt(50)));
	bool details = args.get("details").getBool(false);
	// distance and slot
	typedef std::pair<double, uint> TFound;
	std::vector<TFound> found;
	for (uint i = 1; i < slotCount(); ++i)
	{
		CEntityCL *e = EntitiesMngr.entity(i);
		// one whose position has not come stands nowhere yet
		if (e == nullptr || !e->firstPositionReceived())
			continue;
		double distance = flatDistance(e->pos(), UserEntity->pos());
		if (distance > radius)
			continue;
		// a corpse is a dead entity of any type; the other types take the living and the dead
		if (!type.empty() && (type == "corpse" ? !e->isDead() : type != typeName(e)))
			continue;
		if (!contains.empty() && toLowerAscii(e->getDisplayName()).find(contains) == std::string::npos)
			continue;
		found.push_back(std::make_pair(distance, i));
	}
	std::sort(found.begin(), found.end());
	CJsonValue list = CJsonValue::array();
	for (uint i = 0; i < found.size() && i < max; ++i)
		list.push(entityJson(found[i].second, EntitiesMngr.entity(found[i].second), details));
	CJsonValue r = CJsonValue::object();
	r.set("entities", list);
	r.set("count", (uint32)found.size());
	if (found.size() > max)
		r.set("truncated", true);
	r.set("self", posJson(UserEntity->pos()));
	call.reply(r);
}

/// The selection that world.target waits for the server to answer
class CTargetData : public ICtrlCallData
{
public:
	uint Slot;
};

/// world.target's answer: the target with its actions
void replyTarget(CCtrlCall &call, uint slot, CEntityCL *e)
{
	CJsonValue o = entityJson(slot, e);
	setTargetActions(o, e);
	call.reply(CJsonValue::object().set("target", o));
}

void pollTarget(CCtrlCall &call);

void methodTarget(CCtrlCall &call)
{
	if (!requireInGame(call))
		return;
	if (call.getArgs().get("none").getBool(false))
	{
		UserEntity->selection(CLFECOMMON::INVALID_SLOT);
		call.reply(CJsonValue::object().set("target", CJsonValue()));
		return;
	}
	uint slot;
	CEntityCL *e = findEntity(call, slot);
	if (e == nullptr || !checkSelectable(call, slot, e))
		return;
	// what a click on the entity does
	UserEntity->selection((CLFECOMMON::TCLEntityId)slot);
	// the actions wait for the server's answer to the selection and for the texts of the lines (pollTarget)
	CTargetData *d = new CTargetData();
	d->Slot = slot;
	call.setData(d);
	pollTarget(call);
}

void pollTarget(CCtrlCall &call)
{
	const CTargetData &d = *static_cast<CTargetData *>(call.getData());
	if (UserEntity == nullptr || !FarTP.isIngame() || FarTP.isFarTPInProgress() || !isInterfaceAvailable())
	{
		call.fail("the character left the game before the server answered the target");
		return;
	}
	if (UserEntity->selection() != d.Slot)
	{
		call.fail(UserEntity->selection() == CLFECOMMON::INVALID_SLOT ? std::string("the target was cleared before the server answered it")
		                                                              : toString("the target changed to slot %u before the server answered it", (uint)UserEntity->selection()));
		return;
	}
	CEntityCL *e = EntitiesMngr.entity(d.Slot);
	if (e == nullptr)
	{
		call.fail("the target left the vision before the server answered it");
		return;
	}
	// the server's answer to the selection and the texts of the lines; past the wait, the answer says actions_synced or
	// strings_arrived false
	std::vector<CTargetAction> actions;
	if ((contextMenuSynced() && listTargetActions(e, actions) && serverTextsArrived(actions)) || call.getElapsed() >= s_TargetSyncWait)
		replyTarget(call, d.Slot, e);
}

// *** the path of a move ***
//
// A move to a point goes along a planned path, in two steps. PACS's path search over the surfaces of the loaded
// retrievers (CGlobalRetriever::findPath) gives the way around walls and cliffs; it knows nothing of the walls of
// buildings (the exterior meshes of interiors, through whose doors one enters them) nor of the static primitives
// (sacks, barrels, stalls), and its path runs along the walls it goes around. So the points of that path are then
// joined by the moves a cylinder of the character's size really makes there (the collision of the retrievers, which
// has the buildings, and the static primitives as circles and boxes): a point is joined to the farthest following one
// it reaches in a straight line, and where it reaches none, a search over a grid of such moves goes around what
// is in the way. Only the retrievers loaded around the character (400 m) are known: a far target is reached in legs,
// each to a place toward it that the path search reaches. The floors of a building lie over each other: the search
// goes to the surface at the target's height, up its stairs, and a join to a point of a floor must end on that floor
// (the interiors hold their heights exactly; the landscape, which has no floors over each other, does not).

const double s_PathCell = 1.0; // metres: the cell of the grid search
const double s_PathMargin = 30.0; // metres around the start and the goal that the grid search may use
const sint32 s_PathGridMax = 200; // cells: the side of the grid search at most
const uint s_PathExpandMax = 6000; // cells the grid search expands at most
const TTime s_PathBudget = 250; // ms that a plan may take at most
const double s_PathLeg = 250.0; // metres: a target farther away is reached in legs of this length
const double s_PathGridReach = 80.0; // metres: the goal of a grid search is at most this far
const double s_PathLookAhead = 80.0; // metres: how far a straight join may go
const double s_PathPointReach = 1.0; // metres: a point of the path is passed within this distance
const double s_PathSlack = 0.6; // metres: a straight join that stops this near its end reaches it (the points of
                                // PACS's path are on the walls it goes along)
const uint s_PathLegTries = 12; // leg ends the path search tries at most when the one straight ahead is not reached
const TTime s_PathLegBudget = 80; // ms of the plan's s_PathBudget those tries may take at most
// where a grid search does not reach its goal, a passage narrower than its cells and the margin of the plan's
// cylinder may be the way (between a tent and a wall, two stalls): a second search on a finer grid, with the
// character's own size and a smaller area around the start and the goal, given this much more time
const double s_PathFineCell = 0.3;
const double s_PathFineMargin = 16.0;
const double s_PathFineReach = 25.0; // metres: the goal of a search on the finer grid is at most this far
const TTime s_PathFineBudget = 150;
const uint s_PathFineTries = 2; // searches on the finer grid in a plan's joins at most

/** A point of a path, and whether its height counts (Level): a move to it must then reach its level too, not only its
 * place on the ground. The height counts on the surfaces of a building (an interior, whose floors may lie over each
 * other and whose heights the collision holds exactly), and for an entity or a height given to a move.
 */
struct CPathPoint
{
	CVectorD Pos;
	bool Level;
	// how much farther its height may be off its level: an entity swimming floats below the water line (swimDepth)
	double Slack;

	CPathPoint()
	    : Level(false)
	    , Slack(0)
	{
	}

	CPathPoint(const CVectorD &pos, bool level, double slack = 0.0)
	    : Pos(pos)
	    , Level(level)
	    , Slack(slack)
	{
	}
};

/// A static primitive in the way, as the character's cylinder meets it: a circle, or a box (half sizes along its
/// angle), grown by the radius of the cylinder
struct CPathObstacle
{
	CVectorD Pos;
	bool IsBox;
	double Radius, HalfWidth, HalfDepth, Cos, Sin;
	// its own sizes, before the radius of the cylinder is added
	double OwnRadius, OwnHalfWidth, OwnHalfDepth;
	// the primitive
	const NLPACS::UMovePrimitive *Prim;
	// the heights of its bottom and its top
	double Bottom, Top;
};

/// Whether a static primitive holds the character's primitive up, as the move container tests two primitives: both
/// obstacles, the collision mask of one in the occlusion mask of the other (their heights are the caller's)
bool stopsCharacter(const NLPACS::UMovePrimitive *self, const NLPACS::UMovePrimitive *prim)
{
	if (prim == self || !self->getObstacle() || !prim->isCollisionable() || !prim->getObstacle() || prim->getReactionType() != NLPACS::UMovePrimitive::DoNothing)
		return false;
	return (self->getCollisionMask() & prim->getOcclusionMask()) != 0 || (self->getOcclusionMask() & prim->getCollisionMask()) != 0;
}

/// The collision temporary of the plans, one as they run in the main thread (some 150 KB: not on the stack)
NLPACS::CCollisionSurfaceTemp &pathCst()
{
	static NLPACS::CCollisionSurfaceTemp s_Cst;
	return s_Cst;
}

/// Plans and checks the moves of the character's cylinder: what a move to a point needs
class CPathPlanner
{
public:
	CPathPlanner()
	    : m_Retriever(nullptr)
	    , m_Radius(0.5f)
	    , m_Margin(0.0f)
	    , m_SelfZ(0)
	    , m_SelfSlack(0)
	    , m_FromZ(0)
	    , m_SelfHeight(2.0)
	    , m_Deadline(0)
	    , m_Tests(0)
	    , m_ClosedIn(false)
	{
	}

	/** False when there is no collision data (no continent) or no character's primitive: no plan then. ignore is a
	 * primitive the moves go through: the entity moved to, which an NPC standing still or a prop has as a static one.
	 * margin: how much larger than the character the cylinder of the moves is; deadline: when the plan must end (0:
	 * s_PathBudget from now).
	 */
	bool init(const CVectorD &from, const CVectorD &to, const NLPACS::UMovePrimitive *ignore = nullptr, float margin = 0.1f, TTime deadline = 0)
	{
		// the client's global retriever is the one of PACS (UGlobalRetriever::createGlobalRetriever makes it): the
		// path search and the moves of a cylinder are not in the interface
		m_Retriever = static_cast<NLPACS::CGlobalRetriever *>(GR);
		const NLPACS::UMovePrimitive *self = UserEntity != nullptr ? UserEntity->getPrimitive() : nullptr;
		if (m_Retriever == nullptr || self == nullptr)
			return false;
		// by default a little more than the character, which the collision then does not hold up at every corner
		m_Radius = self->getRadius() + margin;
		m_Margin = margin;
		m_Deadline = deadline != 0 ? deadline : CTime::getLocalTime() + s_PathBudget;
		m_Tests = 0;
		m_ClosedIn = false;
		m_Self = selfPosition();
		m_SelfZ = UserEntity->pos().z;
		m_SelfSlack = swimDepth(UserEntity);
		collectObstacles(self, ignore, from, to);
		return true;
	}

	/// Where the character is for the collision
	NLPACS::UGlobalPosition selfPosition() const
	{
		NLPACS::UGlobalPosition gp;
		UserEntity->getPrimitive()->getGlobalPosition(gp, dynamicWI);
		return gp;
	}

	CVectorD world(const NLPACS::UGlobalPosition &gp) const { return m_Retriever->getDoubleGlobalPosition(gp); }

	/** The height of a position on the surface of a building (an interior), whose floors the collision holds exactly;
	 * false on the landscape, whose surfaces do not hold their height (the visual ground gives it)
	 */
	bool interiorHeight(const NLPACS::UGlobalPosition &gp, double &z) const
	{
		if (gp.InstanceId < 0 || gp.LocalPosition.Surface < 0 || !m_Retriever->isInterior(gp))
			return false;
		// the face of its surface under the place, the one nearest the height the position has; a place on no face of
		// its surface (on the edge between two, as the points of a path often are) is looked up again a little aside,
		// where one of the faces along that edge is; no height when none is found
		static const float s_Aside[][2] = { { 0.f, 0.f }, { 0.1f, 0.f }, { -0.1f, 0.f }, { 0.f, 0.1f }, { 0.f, -0.1f }, { 0.07f, 0.07f }, { -0.07f, 0.07f },
			{ 0.07f, -0.07f }, { -0.07f, -0.07f } };
		for (uint i = 0; i < sizeof(s_Aside) / sizeof(s_Aside[0]); ++i)
		{
			NLPACS::UGlobalPosition p = gp;
			p.LocalPosition.Estimation.x += s_Aside[i][0];
			p.LocalPosition.Estimation.y += s_Aside[i][1];
			float height;
			if (faceHeight(p, height))
			{
				p = gp;
				p.LocalPosition.Estimation.z = height;
				z = m_Retriever->getDoubleGlobalPosition(p).z;
				return true;
			}
		}
		return false;
	}

	/** The height (local to its instance) of the face of the surface of p under its place, the one nearest the height
	 * p has: CLocalRetriever::getHeight, which gives back the height p has for a place on no face, told apart by a
	 * second look from higher up (within the 200 m getHeight takes a face from)
	 */
	bool faceHeight(NLPACS::UGlobalPosition p, float &height) const
	{
		const float hint = p.LocalPosition.Estimation.z;
		m_Retriever->updateHeight(p);
		if (p.LocalPosition.Estimation.z == hint)
		{
			p.LocalPosition.Estimation.z = hint + 50.0f;
			m_Retriever->updateHeight(p);
			if (p.LocalPosition.Estimation.z == hint + 50.0f)
				return false;
		}
		height = p.LocalPosition.Estimation.z;
		return true;
	}

	/// A position as a point of a path: in a building with its height, which counts
	CPathPoint point(const NLPACS::UGlobalPosition &gp) const
	{
		CVectorD p = world(gp);
		double z;
		if (interiorHeight(gp, z))
			return CPathPoint(CVectorD(p.x, p.y, z), true);
		return CPathPoint(p, false);
	}

	/// The moves from now on with a cylinder this much larger than the character (init's margin)
	void setMargin(float margin)
	{
		if (UserEntity == nullptr || UserEntity->getPrimitive() == nullptr)
			return;
		m_Radius = UserEntity->getPrimitive()->getRadius() + margin;
		m_Margin = margin;
		for (uint i = 0; i < m_Obstacles.size(); ++i)
		{
			CPathObstacle &o = m_Obstacles[i];
			o.Radius = o.OwnRadius + m_Radius;
			o.HalfWidth = o.OwnHalfWidth + m_Radius;
			o.HalfDepth = o.OwnHalfDepth + m_Radius;
		}
	}

	float margin() const { return m_Margin; }
	const std::vector<CPathObstacle> &obstacleList() const { return m_Obstacles; }

	/** The static primitive at the height of the plan that the cylinder going from a to b meets first (the one
	 * obstacleHit stops it at), leaving out those it starts in or against; null for none
	 */
	const CPathObstacle *blockingObstacle(const CVectorD &a, const CVectorD &b) const
	{
		const CPathObstacle *first = nullptr;
		double firstT = 1.0;
		for (uint i = 0; i < m_Obstacles.size(); ++i)
		{
			const CPathObstacle &o = m_Obstacles[i];
			if (!atHeight(o, 0.0, false))
				continue;
			double ax = a.x - o.Pos.x, ay = a.y - o.Pos.y, dx = b.x - a.x, dy = b.y - a.y;
			double t = 1.0;
			if (o.IsBox)
			{
				double lax = ax * o.Cos + ay * o.Sin, lay = -ax * o.Sin + ay * o.Cos;
				double ldx = dx * o.Cos + dy * o.Sin, ldy = -dx * o.Sin + dy * o.Cos;
				if (fabs(lax) < o.HalfWidth && fabs(lay) < o.HalfDepth)
					continue;
				double t0 = 0.0, t1 = 1.0;
				if (!slab(lax, ldx, o.HalfWidth, t0, t1) || !slab(lay, ldy, o.HalfDepth, t0, t1))
					continue;
				t = t0;
			}
			else
			{
				double c = ax * ax + ay * ay - o.Radius * o.Radius;
				if (c < 0)
					continue;
				double qa = dx * dx + dy * dy, qb = 2 * (ax * dx + ay * dy);
				double disc = qb * qb - 4 * qa * c;
				if (qa <= 0 || disc < 0)
					continue;
				t = (-qb - sqrt(disc)) / (2 * qa);
				if (t < 0 || t > 1)
					continue;
			}
			if (t < firstT)
			{
				firstT = t;
				first = &o;
			}
		}
		return first;
	}
	/// At least ms more from now for the plan
	void extendDeadline(TTime ms) { m_Deadline = std::max(m_Deadline, CTime::getLocalTime() + ms); }
	bool late() const { return CTime::getLocalTime() >= m_Deadline; }
	/// Whether the last grid search found every cell it reaches around its start, the start and its neighbours at most
	bool closedIn() const { return m_ClosedIn; }
	/// Gives back what an earlier grid search found of closedIn, when a later one is not taken
	void restoreClosedIn(bool closedIn) { m_ClosedIn = closedIn; }
	TTime deadline() const { return m_Deadline; }
	float radius() const { return m_Radius; }
	uint tests() const { return m_Tests; }
	uint obstacles() const { return (uint)m_Obstacles.size(); }

	/** Whether the cylinder goes from gp straight to the point to: reached is where it stops, at to unless held up by a
	 * wall, a surface too steep or a static primitive. A move held up within slack of its end reaches it. When the
	 * height of to counts, the move must end on its level too: a straight move stays on the floor it starts on, unless
	 * it goes up a stair or a slope, so a move on the ground floor under a point of the floor above does not reach it.
	 */
	bool moveClear(const NLPACS::UGlobalPosition &gp, const CPathPoint &to, double slack, NLPACS::UGlobalPosition &reached)
	{
		++m_Tests;
		CVectorD here = world(gp);
		reached = gp;
		double startZ = 0;
		bool startKnown = interiorHeight(gp, startZ);
		if (flatDistance(here, to.Pos) >= 0.001)
		{
			// the static primitives at the height of the move: where the first one in the way is met, as a part of it
			double limit = obstacleHit(here, to.Pos, startZ, startKnown);
			if (!cylinderMove(gp, to.Pos, limit, reached) && flatDistance(world(reached), to.Pos) > slack)
				return false;
		}
		if (!to.Level)
			return true;
		double z;
		if (interiorHeight(reached, z))
			return fabs(z - to.Pos.z) <= s_LevelGap + to.Slack;
		// on the landscape, whose height the collision does not give: what a walk from a place of known height can
		// climb on the way (from the character swimming, from below the water line)
		double selfSlack = 0, walked = 0;
		if (!startKnown && isSelf(gp, startZ))
		{
			startKnown = true;
			selfSlack = m_SelfSlack;
		}
		// or, in a join, from the last place of known height before the start (join)
		if (!startKnown && m_Bound.Known)
		{
			startKnown = true;
			startZ = m_Bound.Z;
			walked = m_Bound.Walked;
		}
		if (startKnown)
			return fabs(to.Pos.z - startZ) <= walked + flatDistance(here, world(reached)) + s_LevelGap + to.Slack + selfSlack;
		return true;
	}

	/** Joins the points from with straight moves: each point to the farthest following one it reaches (within the
	 * look-ahead). joined gets the points reached after from; false where a point reaches not even the next one, then
	 * index is that one, and at the position joined ends.
	 */
	bool join(const std::vector<CPathPoint> &points, uint &index, NLPACS::UGlobalPosition &at, std::vector<CPathPoint> &joined)
	{
		// the height of at as far as it is known, for a move from the landscape (moveClear): exact in a building, the
		// character's own, or that of the last such place and the way walked since
		CHeightBound bound;
		double z;
		if (interiorHeight(at, z) || isSelf(at, z))
		{
			bound.Known = true;
			bound.Z = z;
			bound.Walked = isSelf(at, z) ? m_SelfSlack : 0.0;
		}
		while (index < points.size())
		{
			CVectorD here = world(at);
			sint best = -1;
			NLPACS::UGlobalPosition bestAt;
			m_Bound = bound;
			for (uint j = index; j < points.size(); ++j)
			{
				if (j > index && flatDistance(points[j].Pos, here) > s_PathLookAhead)
					break;
				NLPACS::UGlobalPosition reached;
				if (!moveClear(at, points[j], s_PathSlack, reached))
					break;
				best = (sint)j;
				bestAt = reached;
			}
			m_Bound = CHeightBound();
			if (best < 0)
				return false;
			at = bestAt;
			CPathPoint p = point(at);
			if (p.Level)
			{
				bound.Known = true;
				bound.Z = p.Pos.z;
				bound.Walked = 0;
			}
			else
			{
				bound.Walked += flatDistance(here, p.Pos);
			}
			joined.push_back(p);
			index = (uint)best + 1;
		}
		return true;
	}

	/// Whether no step leaves at: a move of 1 m in each of 8 directions, held up by walls, ground too steep and the
	/// static primitives, gets nowhere (a quarter of a metre at most)
	bool stuck(const NLPACS::UGlobalPosition &at) const
	{
		CVectorD here = world(at);
		double z = 0;
		bool known = interiorHeight(at, z);
		for (uint k = 0; k < 8; ++k)
		{
			double a = k * s_Pi / 4.0;
			CVectorD to(here.x + cos(a), here.y + sin(a), here.z);
			NLPACS::UGlobalPosition reached;
			cylinderMove(at, to, obstacleHit(here, to, z, known), reached);
			if (flatDistance(here, world(reached)) > 0.25)
				return false;
		}
		return true;
	}

	/** What holds the character where it stands, when no move leaves its place: the static primitives it touches (with
	 * the entity whose primitive it is, as world.entities names it) and the directions in which a wall or ground too
	 * steep stops a step
	 */
	std::string holders(const NLPACS::UGlobalPosition &at) const
	{
		CVectorD here = world(at);
		double z = 0;
		bool known = interiorHeight(at, z);
		std::string text;
		for (uint i = 0; i < m_Obstacles.size(); ++i)
		{
			const CPathObstacle &o = m_Obstacles[i];
			if (!atHeight(o, z, known))
				continue;
			double gap;
			if (o.IsBox)
			{
				double ax = here.x - o.Pos.x, ay = here.y - o.Pos.y;
				double lx = fabs(ax * o.Cos + ay * o.Sin) - o.HalfWidth, ly = fabs(-ax * o.Sin + ay * o.Cos) - o.HalfDepth;
				gap = sqrt(std::max(0.0, lx) * std::max(0.0, lx) + std::max(0.0, ly) * std::max(0.0, ly));
			}
			else
			{
				gap = std::max(0.0, flatDistance(here, o.Pos) - o.Radius);
			}
			if (gap > 0.3)
				continue;
			std::string what = toString("a static primitive at %.2f, %.2f", o.Pos.x, o.Pos.y);
			for (uint slot = 1; slot < slotCount(); ++slot)
			{
				CEntityCL *e = EntitiesMngr.entity(slot);
				if (e != nullptr && flatDistance(e->pos(), o.Pos) < 0.3)
				{
					what = entityLabel(e) + toString(" at %.2f, %.2f", o.Pos.x, o.Pos.y);
					break;
				}
			}
			text += (text.empty() ? "" : ", ") + what;
		}
		static const char *const s_Directions[] = { "east", "north-east", "north", "north-west", "west", "south-west", "south", "south-east" };
		std::string walls;
		for (uint k = 0; k < 8; ++k)
		{
			double a = k * s_Pi / 4.0;
			NLPACS::UGlobalPosition reached;
			if (!cylinderMove(at, CVectorD(here.x + cos(a), here.y + sin(a), here.z), 1.0, reached) && flatDistance(here, world(reached)) < 0.9)
				walls += std::string(walls.empty() ? "" : ", ") + s_Directions[k];
		}
		if (!walls.empty())
			text += (text.empty() ? "" : "; ") + ("a wall or ground too steep to the " + walls);
		return text.empty() ? std::string("nothing the collision shows near the character") : text;
	}

	/** The grid search from at to goal: the moves of the cylinder from cell to cell (the 8 neighbours). path gets the
	 * cells from at to the one nearest the goal, then the goal if a straight move reaches it; true then. When the
	 * search ends on its bounds first (cells, time), path goes to the cell nearest to the goal and partial is set.
	 * cell: the side of a cell; margin: the metres around the start and the goal the grid covers.
	 */
	bool gridSearch(const NLPACS::UGlobalPosition &start, const CPathPoint &goalPoint, std::vector<CPathPoint> &path, NLPACS::UGlobalPosition &end, bool &partial,
	    double cell = s_PathCell, double margin = s_PathMargin)
	{
		partial = false;
		const CVectorD &goal = goalPoint.Pos;
		CVectorD from = world(start);
		double minX = std::min(from.x, goal.x) - margin, minY = std::min(from.y, goal.y) - margin;
		sint32 width = std::min(s_PathGridMax, (sint32)((std::max(from.x, goal.x) + margin - minX) / cell) + 1);
		sint32 height = std::min(s_PathGridMax, (sint32)((std::max(from.y, goal.y) + margin - minY) / cell) + 1);
		std::vector<sint32> cells(width * height, -1);
		std::vector<CGridNode> nodes;
		typedef std::pair<double, sint32> TOpen;
		std::priority_queue<TOpen, std::vector<TOpen>, std::greater<TOpen> > open;

		sint32 sx = (sint32)((from.x - minX) / cell), sy = (sint32)((from.y - minY) / cell);
		if (sx < 0 || sy < 0 || sx >= width || sy >= height)
			return false;
		CGridNode first;
		first.X = sx;
		first.Y = sy;
		first.Parent = -1;
		first.G = 0;
		first.Closed = false;
		first.Pos = start;
		first.World = from;
		nodes.push_back(first);
		cells[sy * width + sx] = 0;
		open.push(TOpen(heuristic(from, goal), 0));

		sint32 best = 0, found = -1;
		double bestH = heuristic(from, goal);
		uint expanded = 0;
		// the search went through every cell it reaches, before its bounds
		bool exhausted = true;
		static const sint32 dx[8] = { 1, -1, 0, 0, 1, 1, -1, -1 };
		static const sint32 dy[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };
		while (!open.empty())
		{
			sint32 n = open.top().second;
			open.pop();
			if (nodes[n].Closed)
				continue;
			nodes[n].Closed = true;
			CVectorD here = nodes[n].World;
			double h = heuristic(here, goal);
			if (h < bestH)
			{
				bestH = h;
				best = n;
			}
			// near enough: the goal in a straight move
			NLPACS::UGlobalPosition reached;
			if (h <= 4.0 * s_PathCell && moveClear(nodes[n].Pos, goalPoint, s_PathSlack, reached))
			{
				found = n;
				end = reached;
				break;
			}
			if (++expanded > s_PathExpandMax || late())
			{
				exhausted = false;
				break;
			}
			for (uint k = 0; k < 8; ++k)
			{
				sint32 x = nodes[n].X + dx[k], y = nodes[n].Y + dy[k];
				if (x < 0 || y < 0 || x >= width || y >= height)
					continue;
				sint32 m = cells[y * width + x];
				if (m >= 0 && nodes[m].Closed)
					continue;
				double g = nodes[n].G + ((dx[k] != 0 && dy[k] != 0) ? 1.41421356 : 1.0) * cell;
				if (m >= 0 && g >= nodes[m].G)
					continue;
				CPathPoint centre(CVectorD(minX + (x + 0.5) * cell, minY + (y + 0.5) * cell, here.z), false);
				if (!moveClear(nodes[n].Pos, centre, 0.0, reached))
					continue;
				if (m < 0)
				{
					CGridNode node;
					node.X = x;
					node.Y = y;
					node.Closed = false;
					m = (sint32)nodes.size();
					nodes.push_back(node);
					cells[y * width + x] = m;
				}
				nodes[m].Parent = n;
				nodes[m].G = g;
				nodes[m].Pos = reached;
				nodes[m].World = world(reached);
				open.push(TOpen(g + heuristic(nodes[m].World, goal), m));
			}
		}
		// every cell reached, and they cover no more than the start and its neighbours on the grid of 1 m cells: the
		// character is shut in a place a few metres across
		m_ClosedIn = found < 0 && exhausted && expanded > 0 && (double)nodes.size() * cell * cell <= 9.0;
		sint32 last = found >= 0 ? found : best;
		partial = found < 0;
		if (partial)
			end = nodes[best].Pos;
		std::vector<CPathPoint> reversed;
		for (sint32 n = last; n >= 0; n = nodes[n].Parent)
			reversed.push_back(point(nodes[n].Pos));
		path.assign(reversed.rbegin(), reversed.rend());
		if (!partial)
			path.push_back(point(end));
		return !partial || last != 0;
	}

private:
	/// A height known at or before a place, and the way walked from there
	struct CHeightBound
	{
		bool Known;
		double Z, Walked;

		CHeightBound()
		    : Known(false)
		    , Z(0)
		    , Walked(0)
		{
		}
	};

	struct CGridNode
	{
		sint32 X, Y, Parent;
		double G;
		bool Closed;
		NLPACS::UGlobalPosition Pos;
		CVectorD World;
	};

	static double heuristic(const CVectorD &a, const CVectorD &b)
	{
		// the octile distance, which the 8 moves make
		double dx = fabs(a.x - b.x), dy = fabs(a.y - b.y);
		return std::max(dx, dy) + (1.41421356 - 1.0) * std::min(dx, dy);
	}

	/** The move of the cylinder from gp toward the point to on the ground, the part limit (0 to 1) of it, in the
	 * collision of the retrievers: reached is where it stops. False when it is held up: by a wall or a surface too steep,
	 * or at the limit short of to.
	 */
	bool cylinderMove(const NLPACS::UGlobalPosition &gp, const CVectorD &to, double limit, NLPACS::UGlobalPosition &reached) const
	{
		NLPACS::CCollisionSurfaceTemp &cst = pathCst();
		CVectorD here = world(gp);
		CVectorD delta(to.x - here.x, to.y - here.y, 0);
		reached = gp;
		// in steps of 2 m at most, as the move container moves an entity a frame at a time
		uint steps = (uint)(delta.norm() * limit / 2.0) + 1;
		CVector step((float)(delta.x * limit / steps), (float)(delta.y * limit / steps), 0.0f);
		for (uint s = 0; s < steps; ++s)
		{
			const NLPACS::TCollisionSurfaceDescVector *cols = m_Retriever->testCylinderMove(reached, step, m_Radius, cst);
			// the first collision that stops a move as the move container takes them: no surface (a wall) or one
			// neither floor nor ceiling; the others are surfaces the move goes into
			float t = 1.0f;
			for (uint c = 0; cols != nullptr && c < cols->size(); ++c)
			{
				const NLPACS::CRetrievableSurface *surface = m_Retriever->getSurfaceById((*cols)[c].ContactSurface);
				if (surface == nullptr || !(surface->isFloor() || surface->isCeiling()))
				{
					t = (float)(*cols)[c].ContactTime;
					break;
				}
			}
			reached = m_Retriever->doMove(reached, step, t, cst);
			if (t < 1.0f)
				return false;
		}
		return limit >= 1.0;
	}

	/// Whether gp is where the character stands, whose height the client knows (z), on the landscape too
	bool isSelf(const NLPACS::UGlobalPosition &gp, double &z) const
	{
		if (gp.InstanceId != m_Self.InstanceId || gp.LocalPosition.Surface != m_Self.LocalPosition.Surface || gp.LocalPosition.Estimation.x != m_Self.LocalPosition.Estimation.x
		    || gp.LocalPosition.Estimation.y != m_Self.LocalPosition.Estimation.y)
			return false;
		z = m_SelfZ;
		return true;
	}

	/// The static primitives near the way that hold the character up (stopsCharacter), at the height of the way
	void collectObstacles(const NLPACS::UMovePrimitive *self, const NLPACS::UMovePrimitive *ignore, const CVectorD &from, const CVectorD &to)
	{
		m_Obstacles.clear();
		m_FromZ = from.z;
		m_SelfHeight = self->getHeight();
		if (PACS == nullptr)
			return;
		double minX = std::min(from.x, to.x) - s_PathMargin - RYZOM_PACS_PRIMITIVE_SIZE_MAX, maxX = std::max(from.x, to.x) + s_PathMargin + RYZOM_PACS_PRIMITIVE_SIZE_MAX;
		double minY = std::min(from.y, to.y) - s_PathMargin - RYZOM_PACS_PRIMITIVE_SIZE_MAX, maxY = std::max(from.y, to.y) + s_PathMargin + RYZOM_PACS_PRIMITIVE_SIZE_MAX;
		std::vector<const NLPACS::UMovePrimitive *> prims;
		PACS->getPrimitives(prims);
		for (uint i = 0; i < prims.size(); ++i)
		{
			const NLPACS::UMovePrimitive *prim = prims[i];
			if (prim == ignore || !stopsCharacter(self, prim))
				continue;
			uint8 wi = prim->getFirstWorldImageV();
			CVectorD p = prim->getFinalPosition(wi);
			if (p.x < minX || p.x > maxX || p.y < minY || p.y > maxY)
				continue;
			// at every height: a move tells which are on its floor (obstacleHit)
			CPathObstacle o;
			o.Prim = prim;
			o.Pos = p;
			o.Bottom = p.z;
			o.Top = p.z + prim->getHeight();
			o.IsBox = prim->getPrimitiveType() == NLPACS::UMovePrimitive::_2DOrientedBox;
			float width = 0, depth = 0;
			if (o.IsBox)
				prim->getSize(width, depth);
			o.OwnRadius = prim->getRadius();
			o.OwnHalfWidth = width * 0.5;
			o.OwnHalfDepth = depth * 0.5;
			o.Radius = o.OwnRadius + m_Radius;
			o.HalfWidth = o.OwnHalfWidth + m_Radius;
			o.HalfDepth = o.OwnHalfDepth + m_Radius;
			double angle = prim->getOrientation(wi);
			o.Cos = cos(angle);
			o.Sin = sin(angle);
			m_Obstacles.push_back(o);
		}
	}

	/** Whether a static primitive stands at the height of a move: between its feet and its head, with some room for the
	 * ground going up or down on the way. A move in a building has its floor's height (known), so a prop of the floor
	 * below does not hold up a move on the floor above; on the landscape, which has no floors over each other, the
	 * height is the one of the start of the plan.
	 */
	bool atHeight(const CPathObstacle &o, double z, bool known) const
	{
		double base = known ? z : m_FromZ;
		return o.Top >= base - 0.5 && o.Bottom <= base + m_SelfHeight + 0.5;
	}

	/// How far (0 to 1) the move a-b goes before a static primitive at its height (atHeight) holds it up: 1 for none.
	/// A move that starts within the radius of the cylinder around one (the character pressed against a prop: the plan's
	/// cylinder is a little larger than the character) is held up at once when it goes toward the primitive, and not by
	/// it when it goes away or along it, as the character slides along a prop; one that starts in the primitive itself
	/// is left out.
	double obstacleHit(const CVectorD &a, const CVectorD &b, double z, bool known) const
	{
		double first = 1.0;
		for (uint i = 0; i < m_Obstacles.size(); ++i)
		{
			const CPathObstacle &o = m_Obstacles[i];
			if (!atHeight(o, z, known))
				continue;
			double ax = a.x - o.Pos.x, ay = a.y - o.Pos.y, dx = b.x - a.x, dy = b.y - a.y;
			double t = 1.0;
			if (o.IsBox)
			{
				// in the frame of the box: where the move enters it (the slabs of its two axes)
				double lax = ax * o.Cos + ay * o.Sin, lay = -ax * o.Sin + ay * o.Cos;
				double ldx = dx * o.Cos + dy * o.Sin, ldy = -dx * o.Sin + dy * o.Cos;
				if (fabs(lax) < o.HalfWidth && fabs(lay) < o.HalfDepth)
				{
					// how far outside the box itself along each of its axes (0 within), and whether the move comes nearer
					double ox = std::max(0.0, fabs(lax) - (o.HalfWidth - m_Radius)), oy = std::max(0.0, fabs(lay) - (o.HalfDepth - m_Radius));
					if ((ox > 0.0 || oy > 0.0) && ox * (lax < 0.0 ? -ldx : ldx) + oy * (lay < 0.0 ? -ldy : ldy) < 0.0)
						first = 0.0;
					continue;
				}
				double t0 = 0.0, t1 = 1.0;
				if (!slab(lax, ldx, o.HalfWidth, t0, t1) || !slab(lay, ldy, o.HalfDepth, t0, t1))
					continue;
				t = t0;
			}
			else
			{
				double c = ax * ax + ay * ay - o.Radius * o.Radius;
				if (c < 0)
				{
					// outside the primitive itself, a move toward its centre comes nearer
					if (sqrt(ax * ax + ay * ay) > std::max(0.0, o.Radius - m_Radius) && ax * dx + ay * dy < 0.0)
						first = 0.0;
					continue;
				}
				double qa = dx * dx + dy * dy, qb = 2 * (ax * dx + ay * dy);
				double disc = qb * qb - 4 * qa * c;
				if (qa <= 0 || disc < 0)
					continue;
				t = (-qb - sqrt(disc)) / (2 * qa);
				if (t < 0 || t > 1)
					continue;
			}
			first = std::min(first, t);
		}
		return first;
	}

	static bool slab(double start, double delta, double half, double &t0, double &t1)
	{
		if (fabs(delta) < 1e-9)
			return fabs(start) < half;
		double ta = (-half - start) / delta, tb = (half - start) / delta;
		if (ta > tb)
			std::swap(ta, tb);
		t0 = std::max(t0, ta);
		t1 = std::min(t1, tb);
		return t0 <= t1;
	}

	NLPACS::CGlobalRetriever *m_Retriever;
	float m_Radius;
	// how much larger than the character m_Radius is
	float m_Margin;
	// where the character stands, and its height as the client knows it
	NLPACS::UGlobalPosition m_Self;
	double m_SelfZ;
	// how far below its ground the character's height may be (swimming)
	double m_SelfSlack;
	// a height known for the start of the moves of a join, from the landscape (join)
	CHeightBound m_Bound;
	// the height where the plan starts, and the height of the character's cylinder
	double m_FromZ;
	double m_SelfHeight;
	TTime m_Deadline;
	uint m_Tests;
	// the last grid search reached no more than the neighbour cells of its start (closedIn)
	bool m_ClosedIn;
	std::vector<CPathObstacle> m_Obstacles;
};

/// A planned path: its points (after the character's position) and how it was made
struct CPathPlan
{
	std::vector<CPathPoint> Points;
	// the points of PACS's path over the surfaces, before they were joined
	std::vector<CPathPoint> SearchPoints;
	// where the character was, and the end of this plan: the target, or the end of a leg toward a far one
	CVectorD Start;
	CPathPoint End;
	bool Leg;
	// "surfaces" (PACS's path search found one), "straight" (none, or no need), "none" (no collision data)
	std::string Search;
	// the points reach the end of the plan; else they end where the moves found were held up
	bool Complete;
	// why the plan does not reach its end, when that is known
	std::string Why;
	// no move of the character's cylinder leaves the place where it stands, and what holds it there
	bool Wedged;
	std::string HeldBy;
	uint GridSearches;
	// the grid searches whose finer grid gave the detour
	uint FineSearches;
	// the static primitives the plan knew of (NPCs, creatures, props in vision, the primitives of the loaded places), and
	// where they stood
	std::vector<std::pair<const NLPACS::UMovePrimitive *, CVectorD> > Known;
	// the leg ends the path search tried
	uint LegTries;
	TTime Ms;
	uint Tests;
	uint Obstacles;

	CPathPlan()
	    : Leg(false)
	    , Complete(false)
	    , Wedged(false)
	    , GridSearches(0)
	    , FineSearches(0)
	    , LegTries(0)
	    , Ms(0)
	    , Tests(0)
	    , Obstacles(0)
	{
	}
};

/** Moves the corners of a path away from what it goes around, by offset: PACS's path goes along the walls, where the
 * character's cylinder cannot be. At a corner the path turns around something on the inner side of the turn; the
 * point goes the other way, along the bisector. The last point is the end of the path and stays.
 */
void offsetCorners(const CVectorD &from, std::vector<CPathPoint> &points, double offset)
{
	std::vector<CPathPoint> moved = points;
	for (uint i = 0; i + 1 < points.size(); ++i)
	{
		const CVectorD &prev = i > 0 ? points[i - 1].Pos : from;
		const CVectorD &here = points[i].Pos, &next = points[i + 1].Pos;
		CVectorD a(prev.x - here.x, prev.y - here.y, 0), b(next.x - here.x, next.y - here.y, 0);
		if (a.norm() < 0.01 || b.norm() < 0.01)
			continue;
		a.normalize();
		b.normalize();
		CVectorD inner = a + b;
		// nearly straight on: no corner
		if (inner.norm() < 0.1)
			continue;
		inner.normalize();
		moved[i].Pos = here - inner * offset;
	}
	points.swap(moved);
}

/** Finds PACS's path from at to the end of a leg toward target, which is farther than a plan reaches: the point
 * s_PathLeg ahead on the line to it, or, where that point is on no surface the search reaches from at (a plateau, ground
 * behind a cliff, a zone not loaded), the first one it reaches of points around it, 100 to 250 m away and up to 60
 * degrees aside, tried in the order of what they leave to go. end gets the leg end, surfaces the path, tries the points
 * searched; false when none is reached.
 */
bool findLegPath(CPathPlanner &planner, const NLPACS::UGlobalPosition &at, const CVectorD &from, const CVectorD &target, CPathPoint &end,
    NLPACS::CGlobalRetriever::CGlobalPath &surfaces, uint &tries)
{
	NLPACS::CGlobalRetriever *gr = static_cast<NLPACS::CGlobalRetriever *>(GR);
	const double distance = flatDistance(target, from);
	const double heading = atan2(target.y - from.y, target.x - from.x);
	static const double s_Lengths[] = { 250.0, 200.0, 150.0, 100.0 };
	static const double s_Angles[] = { 0.0, 20.0, -20.0, 40.0, -40.0, 60.0, -60.0 };
	const uint lengths = sizeof(s_Lengths) / sizeof(s_Lengths[0]), angles = sizeof(s_Angles) / sizeof(s_Angles[0]);
	// what a point leaves to go to the target, and which point
	typedef std::pair<double, uint> TCandidate;
	std::vector<TCandidate> candidates;
	for (uint l = 0; l < lengths; ++l)
		for (uint a = 0; a < angles; ++a)
		{
			double angle = s_Angles[a] * s_Pi / 180.0;
			double left = sqrt(std::max(0.0, distance * distance + s_Lengths[l] * s_Lengths[l] - 2.0 * distance * s_Lengths[l] * cos(angle)));
			candidates.push_back(TCandidate(left, l * angles + a));
		}
	std::sort(candidates.begin(), candidates.end());
	tries = 0;
	// a part of the plan's time, which leaves the rest to the moves along the way found
	const TTime until = std::min(planner.deadline(), CTime::getLocalTime() + s_PathLegBudget);
	for (uint i = 0; i < candidates.size() && tries < s_PathLegTries && CTime::getLocalTime() < until; ++i)
	{
		uint l = candidates[i].second / angles, a = candidates[i].second % angles;
		double angle = heading + s_Angles[a] * s_Pi / 180.0;
		NLPACS::UGlobalPosition gp = gr->retrievePosition(CVectorD(from.x + cos(angle) * s_Lengths[l], from.y + sin(angle) * s_Lengths[l], from.z));
		// on no surface of the loaded collision
		if (gp.InstanceId < 0 || gr->getSurfaceById(NLPACS::CSurfaceIdent(gp.InstanceId, gp.LocalPosition.Surface)) == nullptr)
			continue;
		++tries;
		if (gr->findPath(at, gp, surfaces))
		{
			end = planner.point(gp);
			return true;
		}
	}
	return false;
}

/** Joins the points of a plan from at with the moves of the planner's cylinder (CPathPlanner::join), around what is in
 * the way where it reaches no next point (grid searches); index ends past the last point when they are all reached
 */
void joinPoints(CPathPlanner &planner, const std::vector<CPathPoint> &points, NLPACS::UGlobalPosition at, CPathPlan &plan, uint &index)
{
	// the searches on the finer grid, which take more time
	uint fineTries = 0;
	for (uint round = 0; index < points.size() && round < 16; ++round)
	{
		if (planner.join(points, index, at, plan.Points))
			break;
		if (planner.late())
			break;
		// the farthest point within the reach of a grid search on the level of the character (a grid has one level),
		// or the way to the next one cut there
		CPathPoint here = planner.point(at);
		uint goalIndex = index;
		for (uint j = index + 1; j < points.size() && flatDistance(points[j].Pos, here.Pos) <= s_PathGridReach; ++j)
		{
			if (points[j].Level && here.Level && fabs(points[j].Pos.z - here.Pos.z) > s_LevelGap)
				break;
			goalIndex = j;
		}
		CPathPoint goal = points[goalIndex];
		CVectorD toGoal(goal.Pos.x - here.Pos.x, goal.Pos.y - here.Pos.y, 0);
		bool cut = toGoal.norm() > s_PathGridReach;
		if (cut)
			goal = CPathPoint(here.Pos + toGoal * (s_PathGridReach / toGoal.norm()), false);
		std::vector<CPathPoint> detour;
		NLPACS::UGlobalPosition detourEnd;
		bool partial = false;
		++plan.GridSearches;
		bool searched = planner.gridSearch(at, goal, detour, detourEnd, partial);
		// short of the goal: the way may be a passage the cells of 1 m and the plan's larger cylinder do not go
		// through (the grid finds a gap only where its cell centres fall in it), so that the plan led into a pocket
		// between stalls and tents and could not lead out of it. A finer grid with the character's own size tries
		// again, over a smaller area: toward the point of the path search that its reach along the path gets to (a
		// passage is where that path goes), or the way to the next one cut there. Its detour counts when it gets there
		// or ends nearer that point; its moves are then joined with the character's size too, as the cylinder of the
		// plan does not go through the passage.
		const float margin = planner.margin();
		bool fine = false;
		uint fineIndex = index;
		bool fineCut = false;
		if ((!searched || partial) && fineTries < s_PathFineTries)
		{
			++fineTries;
			double along = flatDistance(here.Pos, points[index].Pos);
			for (uint j = index + 1; j <= goalIndex && along + flatDistance(points[j - 1].Pos, points[j].Pos) <= s_PathFineReach; ++j)
			{
				along += flatDistance(points[j - 1].Pos, points[j].Pos);
				fineIndex = j;
			}
			CPathPoint fineGoal = points[fineIndex];
			CVectorD toFineGoal(fineGoal.Pos.x - here.Pos.x, fineGoal.Pos.y - here.Pos.y, 0);
			fineCut = toFineGoal.norm() > s_PathFineReach;
			if (fineCut)
				fineGoal = CPathPoint(here.Pos + toFineGoal * (s_PathFineReach / toFineGoal.norm()), false);
			std::vector<CPathPoint> fineDetour;
			NLPACS::UGlobalPosition fineEnd;
			bool finePartial = false;
			// whether the character is shut in is the first search's to say, unless the finer one is taken
			const bool closedIn = planner.closedIn();
			planner.setMargin(0.0f);
			planner.extendDeadline(s_PathFineBudget);
			++plan.GridSearches;
			if (planner.gridSearch(at, fineGoal, fineDetour, fineEnd, finePartial, s_PathFineCell, s_PathFineMargin)
			    && (!searched || !finePartial
			        || flatDistance(planner.world(fineEnd), fineGoal.Pos) < flatDistance(planner.world(detourEnd), fineGoal.Pos) - 1.0))
			{
				detour.swap(fineDetour);
				detourEnd = fineEnd;
				partial = finePartial;
				searched = true;
				fine = true;
				++plan.FineSearches;
			}
			else
			{
				planner.setMargin(margin);
				planner.restoreClosedIn(closedIn);
			}
		}
		if (!searched)
			break;
		// the cells of the detour joined again by straight moves (the first is where it starts)
		uint detourIndex = 1;
		NLPACS::UGlobalPosition detourAt = at;
		if (!planner.join(detour, detourIndex, detourAt, plan.Points))
		{
			// the cells are moves of the cylinder: they join, but for a slack
			for (uint j = detourIndex; j < detour.size(); ++j)
				plan.Points.push_back(detour[j]);
		}
		if (fine)
			planner.setMargin(margin);
		at = detourEnd;
		if (partial)
			break;
		if (fine ? !fineCut : !cut)
			index = (fine ? fineIndex : goalIndex) + 1;
	}
}

/** Plans the way of the character to target: see "the path of a move" above. A target whose height counts is planned
 * to its surface (the floor it stands on); one without is taken on the character's level. Without collision data the
 * plan is the straight line. ignore: the primitive of the entity moved to (CPathPlanner::init).
 */
void planPath(const CPathPoint &target, CPathPlan &plan, const NLPACS::UMovePrimitive *ignore)
{
	TTime start = CTime::getLocalTime();
	CVectorD from = UserEntity->pos();
	double distance = flatDistance(target.Pos, from);
	plan = CPathPlan();
	plan.Start = from;
	plan.End = target;
	if (!target.Level)
		plan.End.Pos.z = from.z;
	plan.Leg = distance > s_PathLeg;
	if (plan.Leg)
	{
		CVectorD flat(target.Pos.x - from.x, target.Pos.y - from.y, 0);
		plan.End = CPathPoint(from + flat * (s_PathLeg / distance), false);
		plan.End.Pos.z = from.z;
	}
	CPathPlanner planner;
	if (!planner.init(from, plan.End.Pos, ignore))
	{
		plan.Search = "none";
		plan.Points.push_back(plan.End);
		plan.Complete = true;
		return;
	}
	NLPACS::UGlobalPosition at = planner.selfPosition();
	NLPACS::CGlobalRetriever *gr = static_cast<NLPACS::CGlobalRetriever *>(GR);

	// the way over the surfaces, if PACS finds one
	NLPACS::CGlobalRetriever::CGlobalPath surfaces;
	bool found = false;
	if (at.InstanceId < 0)
	{
		plan.Why = "the character stands on no surface of the collision";
	}
	else if (plan.Leg)
	{
		CPathPoint legEnd;
		found = findLegPath(planner, at, from, target.Pos, legEnd, surfaces, plan.LegTries);
		if (found)
		{
			plan.End = legEnd;
			// the static primitives along the way to that end
			planner.init(from, plan.End.Pos, ignore, 0.1f, planner.deadline());
		}
		else
		{
			plan.Why = "PACS found no way to any place 100 to 250 m toward the target over the collision loaded around the character (ground not walkable "
			           "from here, such as a plateau or the far side of a canyon wall, or zones not loaded)";
		}
	}
	else
	{
		NLPACS::UGlobalPosition end = gr->retrievePosition(plan.End.Pos);
		if (end.InstanceId < 0)
		{
			plan.Why = "the target is on no surface of the loaded collision";
		}
		else
		{
			// in a building, the floor the end is on: its height counts
			CPathPoint onSurface = planner.point(end);
			if (onSurface.Level && !plan.End.Level)
				plan.End = CPathPoint(CVectorD(plan.End.Pos.x, plan.End.Pos.y, onSurface.Pos.z), true);
			found = gr->findPath(at, end, surfaces);
			if (!found)
				plan.Why = "PACS found no way over the loaded surfaces to the target's: it may stand on ground not walkable from here (a plateau, a closed place, "
				           "a floor without a way up from here)";
		}
	}
	std::vector<CPathPoint> points;
	if (found)
	{
		plan.Search = "surfaces";
		// the height of the floor the path is on, from the character's: the height a point of the path is looked up
		// from (the points have none), and its height when it is on no face of its surface (CPathPlanner::point)
		double floorZ = from.z;
		for (uint i = 0; i < surfaces.size(); ++i)
		{
			const double originZ = gr->getInstance(surfaces[i].InstanceId).getOrigin().z;
			for (uint j = 0; j < surfaces[i].Path.size(); ++j)
			{
				// the points of a step of the path are on its surface: in a building, the height of its floor counts
				NLPACS::UGlobalPosition gp;
				gp.InstanceId = surfaces[i].InstanceId;
				gp.LocalPosition.Surface = surfaces[i].Start.Surface;
				gp.LocalPosition.Estimation = surfaces[i].Path[j].unpack3f((float)(floorZ - originZ));
				CPathPoint p = planner.point(gp);
				if (p.Level)
					floorZ = p.Pos.z;
				if (points.empty() || flatDistance(p.Pos, points.back().Pos) > 0.05)
					points.push_back(p);
			}
		}
		// the first is where the character is, the last is the end
		if (!points.empty())
			points.erase(points.begin());
		if (!points.empty())
			points.pop_back();
	}
	else
	{
		plan.Search = "straight";
	}
	points.push_back(plan.End);
	plan.SearchPoints = points;
	// no way found to an end on another level than the character's, and too high or low for a slope: no straight move
	// nor a grid search goes there
	if (!found && plan.End.Level && fabs(plan.End.Pos.z - from.z) > flatDistance(plan.End.Pos, from) + s_LevelGap)
	{
		plan.Points.push_back(plan.End);
		plan.Why += toString("%sthe target is %.1f m %s the character, and no way over the surfaces goes there", plan.Why.empty() ? "" : "; ", fabs(plan.End.Pos.z - from.z),
		    plan.End.Pos.z > from.z ? "above" : "below");
		plan.Ms = CTime::getLocalTime() - start;
		return;
	}
	offsetCorners(from, points, planner.radius() + 0.2);

	// the points joined by the moves the cylinder makes, around what is in the way where it reaches no next point
	uint index = 0;
	joinPoints(planner, points, at, plan, index);
	plan.Tests = planner.tests();
	plan.Obstacles = planner.obstacles();
	for (uint i = 0; i < planner.obstacleList().size(); ++i)
		plan.Known.push_back(std::make_pair(planner.obstacleList()[i].Prim, planner.obstacleList()[i].Pos));
	// no point at all: the character is already at the place nearest the target that the moves reach, or it is shut in
	// (the grid search reached no more than the cells next to it, or no step leaves). Pressed against props or a wall,
	// it may stand where the plan's cylinder, a little larger than it, is held: then the moves are tried again with its
	// own size, and if they are shut in too, it is wedged
	bool nearest = false;
	if (plan.Points.empty() && !planner.late())
	{
		nearest = !planner.closedIn() && !planner.stuck(at);
		CPathPlanner tight;
		if (!nearest && tight.init(from, plan.End.Pos, ignore, 0.0f, std::max(planner.deadline(), CTime::getLocalTime() + 100)))
		{
			index = 0;
			joinPoints(tight, points, at, plan, index);
			plan.Tests += tight.tests();
			if (plan.Points.empty())
			{
				plan.Wedged = tight.closedIn() || tight.stuck(at);
				nearest = !plan.Wedged;
				if (plan.Wedged)
					plan.HeldBy = tight.holders(at);
			}
		}
	}
	plan.Complete = index >= points.size() && !plan.Points.empty();
	// the last leg goes straight to the end asked for: the joins end within a slack of it, which a small trigger (a
	// teleport pad) misses
	if (plan.Complete)
		plan.Points.back() = plan.End;
	else if (plan.Wedged)
		plan.Why = "wedged: the moves of the character's size reach no farther than a step or two around where it stands";
	else if (plan.Why.empty())
		plan.Why = planner.late() ? "the plan ran out of time before its end"
		    : nearest             ? "no place nearer the end is reached from where the character stands"
		                          : "held up short of its end by what is in the way";
	plan.Ms = CTime::getLocalTime() - start;
}

/// The points of a path, 64 at most: x, y, and z where the height counts
CJsonValue pathPointsJson(const std::vector<CPathPoint> &points)
{
	CJsonValue list = CJsonValue::array();
	for (uint i = 0; i < points.size() && i < 64; ++i)
	{
		CJsonValue xy = CJsonValue::array();
		xy.push(CJsonValue(round2(points[i].Pos.x)));
		xy.push(CJsonValue(round2(points[i].Pos.y)));
		if (points[i].Level)
			xy.push(CJsonValue(round2(points[i].Pos.z)));
		list.push(xy);
	}
	return list;
}

CJsonValue pathJson(const CPathPlan &plan, uint replans, uint obstacleReplans, uint legs, bool details)
{
	CJsonValue o = CJsonValue::object();
	o.set("search", plan.Search);
	o.set("complete", plan.Complete);
	if (!plan.Complete && !plan.Why.empty())
		o.set("why", plan.Why);
	if (plan.Wedged)
		o.set("held_by", plan.HeldBy);
	if (plan.Leg)
		o.set("leg_end", posJson(plan.End.Pos));
	double length = 0;
	CVectorD prev = plan.Start;
	for (uint i = 0; i < plan.Points.size(); ++i)
	{
		length += flatDistance(plan.Points[i].Pos, prev);
		prev = plan.Points[i].Pos;
	}
	o.set("length", round2(length));
	if (replans > 0)
		o.set("replans", replans);
	if (obstacleReplans > 0)
		o.set("obstacle_replans", obstacleReplans);
	if (legs > 0)
		o.set("legs_before", legs);
	if (details)
	{
		o.set("point_count", (uint32)plan.Points.size());
		o.set("points", pathPointsJson(plan.Points));
		if (plan.Search == "surfaces")
			o.set("search_points", pathPointsJson(plan.SearchPoints));
		o.set("grid_searches", plan.GridSearches);
		if (plan.FineSearches > 0)
			o.set("fine_grid_detours", plan.FineSearches);
		if (plan.Leg)
			o.set("leg_ends_tried", plan.LegTries);
		o.set("moves_tested", plan.Tests);
		o.set("static_primitives", plan.Obstacles);
		o.set("plan_ms", (sint64)plan.Ms);
	}
	return o;
}

class CMoveData;
/// The go_to under way: one at a time, as the character has one move
CMoveData *s_Move = nullptr;

/// A move under way: to an entity through the client's move, or to a point by turning and walking
class CMoveData : public ICtrlCallData
{
public:
	CCtrlCall *Call;
	bool ToEntity;
	// to an entity: its slot, and its dataset, which says whether the slot is still that entity's; its name then
	uint Slot;
	uint32 Dataset;
	std::string Name;
	// to a point: where, and whether its height was given (then the move must end on its level)
	CVectorD Point;
	bool HasZ;
	double Distance;
	// the answer gives the whole path ("details")
	bool Details;
	// to an entity: stop within this many metres of it (0: go to the client's stop place)
	double Range;
	TTime Deadline;
	TTime LastProgress;
	double BestDistance;
	// where the character was at the last poll, and its teleports when the move began (a lift's are a few metres)
	CVectorD LastPos;
	uint32 Teleports;
	// the metres the character covered on the ground, over all the plans of the move
	double Walked;
	// the autowalk is this move's: a move that never started, or that ended, leaves the player's own alone
	bool Walking;
	// the move may go along a planned path ("path" of the call); it does while Pathing: to a point always, to an
	// entity until a straight move reaches it, then the client's move takes over
	bool UsePath;
	bool Pathing;
	CPathPlan Plan;
	// the point of the plan walked to, how near the character came to it and when
	uint Next;
	double BestToNext;
	TTime NextProgress;
	// when the character last looked for a later point it reaches straight, and for the entity
	TTime LastLook;
	TTime LastEntityLook;
	uint Replans;
	// the plans made again because something that holds the character up came on the way ahead since (an NPC, a
	// creature or a prop that came into vision, a place loaded), and when the way ahead was last looked at for that
	uint ObstacleReplans;
	TTime LastAheadCheck;
	// the legs walked to the end before the one planned last
	uint Legs;
	// where the entity was when its path was planned, when it was planned again for the entity's moves, and the
	// nearest the character came to it then
	CVectorD PlannedFor;
	TTime LastEntityReplan;
	double BestToEntity;
	// the camera follows the character's turns eased, back to the offset it had when the move began (or one given
	// since): the offset to reach, the one the move left last, and when it eased last
	double CameraOffset;
	double LastCameraYaw;
	TTime LastCameraEase;
	// the move ends when something starts fighting the character ("stop_when_attacked"); those fighting it when the
	// move began, and still now, do not end it (a move away from them); the slot of the one that ended it
	bool StopWhenAttacked;
	std::vector<uint> Attackers;
	uint Attacker;
	// the move ends when a creature comes within StopNear metres of the character or of the path ahead ("stop_near"),
	// one whose name holds one of StopNearNames when they are given; those already that near the character when the
	// move began do not end it (a move away from them); the slot of the one that ended it
	double StopNear;
	std::vector<std::string> StopNearNames;
	std::vector<uint32> NearAtStart;
	uint NearCreature;
	// the walk to a target and the follow mode the move ended as it began (endPendingWalk), for the answer
	std::string Ended;

	CMoveData(CCtrlCall &call)
	    : Call(&call)
	    , ToEntity(false)
	    , Slot(0)
	    , Dataset(0)
	    , HasZ(false)
	    , Distance(0)
	    , Details(false)
	    , Range(0)
	    , Deadline(0)
	    , LastProgress(0)
	    , BestDistance(0)
	    , Teleports(0)
	    , Walked(0)
	    , Walking(false)
	    , UsePath(false)
	    , Pathing(false)
	    , Next(0)
	    , BestToNext(0)
	    , NextProgress(0)
	    , LastLook(0)
	    , LastEntityLook(0)
	    , Replans(0)
	    , ObstacleReplans(0)
	    , LastAheadCheck(0)
	    , Legs(0)
	    , LastEntityReplan(0)
	    , BestToEntity(0)
	    , CameraOffset(0)
	    , LastCameraYaw(0)
	    , LastCameraEase(0)
	    , StopWhenAttacked(true)
	    , Attacker(CLFECOMMON::INVALID_SLOT)
	    , StopNear(0)
	    , NearCreature(CLFECOMMON::INVALID_SLOT)
	{
	}

	~CMoveData()
	{
		if (s_Move == this)
			s_Move = nullptr;
		if (Walking && UserEntity != nullptr)
			UserControls.autowalkState(false);
	}
};

// a path walked that gains on none of its points this long is planned again from where the character is
const TTime s_PathStall = 2000;
// and so many times at most: then the move is blocked
const uint s_PathReplansMax = 4;
// ms between two looks for a later point of the path the character reaches straight
const TTime s_PathLookEvery = 500;
// metres of the path ahead that the walk looks at for what the plan did not know, and how many plans it makes again
// for that at most in a move
const double s_PathAheadCheck = 25.0;
const uint s_PathObstacleReplansMax = 30;
// a path to an entity that moved this far is planned again, at most this often (ms); one that brought the character
// no nearer to the entity counts with the replans of the move
const double s_PathEntityMoved = 5.0;
const TTime s_PathEntityReplanEvery = 3000;
// metres from an entity within which a straight move counts as reaching it: the moves of the cylinder meet no
// moving primitive, so one that is not held up reaches the entity's centre
const double s_PathEntityReach = 1.0;

/// The entity of a move to one: null once it left the vision, its slot empty or given to another entity
CEntityCL *moveEntity(const CMoveData &data)
{
	CEntityCL *e = data.Slot < slotCount() ? EntitiesMngr.entity(data.Slot) : nullptr;
	return e != nullptr && e->dataSetId() == data.Dataset ? e : nullptr;
}

double moveDistance(const CMoveData &data)
{
	CVectorD target = data.Point;
	if (data.ToEntity)
	{
		CEntityCL *e = moveEntity(data);
		if (e == nullptr)
			return -1;
		target = e->pos();
	}
	CVectorD d = target - UserEntity->pos();
	d.z = 0;
	return d.norm();
}

/// The distance from the character to where the client's move to an entity stops (CUserEntity::applyMotion): the place
/// a melee attacker takes, the size of the entity and the reach of the character away from it
double distanceToStop(CEntityCL *e)
{
	CVectorD toEntity = e->pos() - UserEntity->pos();
	toEntity.z = 0;
	if (toEntity == CVectorD::Null)
		toEntity = UserEntity->front();
	CVectorD stop = e->getAttackerPos(atan2(toEntity.y, toEntity.x), UserEntity->attackRadius() + ClientCfg.AttackDist);
	CVectorD d = stop - UserEntity->pos();
	d.z = 0;
	return d.norm();
}

/// The time the camera takes to come back behind the character after a turn of a move, as an eased follow
const double s_MoveCameraEase = 0.15; // seconds to cover about two thirds of the way

/// Whether a world.face or camera.set turn under way turns the camera: the move leaves the camera to it
bool turnHoldsCamera();

/// Whether the move may move the camera now: in the view from behind, while no turn holds it and no smooth reset of
/// the game (a middle click, the automatic camera) brings it back by itself
bool moveFollowsCamera()
{
	return UserEntity->viewMode() == CUserEntity::ThirdPV && !turnHoldsCamera() && !UserControls.isResetSmoothCDYActive();
}

/// Turns the character of a move toward a point at once, so that it walks its path; in the view from behind the
/// camera keeps looking where it did and follows eased (easeMoveCamera), as a player's camera turns
void turnToward(CMoveData &data, const CVectorD &point)
{
	CVectorD d = point - UserEntity->pos();
	if (d.x == 0 && d.y == 0)
		return;
	float delta = (float)normaliseRadians(atan2(d.y, d.x) - UserEntity->frontYaw());
	UserEntity->rotate(delta);
	if (moveFollowsCamera())
	{
		UserControls.appendCameraDeltaYaw(-delta);
		data.LastCameraYaw = UserControls.getCameraDeltaYaw();
	}
}

/// Brings the camera of a move toward its offset, eased, while follow (not during the client's own move, which turns
/// the camera itself); an offset the player or a call gave since the last poll becomes the one to reach. Unlike the
/// game's own compensations, which bring the camera back only with the automatic camera, a move always brings it back
/// behind the character (or to the offset given), so that a caller sees where the character goes.
void easeMoveCamera(CMoveData &data, TTime now, bool follow)
{
	double dt = std::max(0.0, std::min(0.1, (double)(now - data.LastCameraEase) / 1000.0));
	data.LastCameraEase = now;
	if (UserEntity->viewMode() != CUserEntity::ThirdPV)
		return;
	double offset = UserControls.getCameraDeltaYaw();
	// a smooth reset of the game brings the camera behind the character: that is the offset to keep
	if (UserControls.isResetSmoothCDYActive())
	{
		data.CameraOffset = 0;
		data.LastCameraYaw = offset;
		return;
	}
	// a world.face or camera.set turn that holds the camera sets it: where it puts the camera is the offset to keep
	if (turnHoldsCamera())
	{
		data.CameraOffset = normaliseRadians(offset);
		data.LastCameraYaw = offset;
		return;
	}
	data.CameraOffset = normaliseRadians(data.CameraOffset + normaliseRadians(offset - data.LastCameraYaw));
	if (!follow)
	{
		data.LastCameraYaw = offset;
		return;
	}
	double gap = normaliseRadians(data.CameraOffset - offset);
	if (fabs(gap) > 1e-4)
	{
		UserControls.resetCameraDeltaYaw();
		UserControls.appendCameraDeltaYaw((float)(offset + gap * (1.0 - exp(-dt / s_MoveCameraEase))));
	}
	data.LastCameraYaw = UserControls.getCameraDeltaYaw();
}

/// Whether a straight move of the character reaches the entity within slack, on its level (true without collision data)
bool straightReaches(CEntityCL *e, double slack)
{
	CPathPlanner planner;
	CPathPoint to(e->pos(), true, swimDepth(e));
	if (!planner.init(UserEntity->pos(), to.Pos, e->getPrimitive()))
		return true;
	NLPACS::UGlobalPosition reached;
	return planner.moveClear(planner.selfPosition(), to, slack, reached);
}

/// Plans the path of the move again from where the character is, to its point or its entity
void replanMove(CMoveData &data, TTime now)
{
	CPathPoint target(data.Point, data.HasZ);
	const NLPACS::UMovePrimitive *ignore = nullptr;
	if (data.ToEntity)
	{
		CEntityCL *e = moveEntity(data);
		if (e != nullptr)
		{
			target = CPathPoint(e->pos(), true, swimDepth(e));
			ignore = e->getPrimitive();
		}
	}
	planPath(target, data.Plan, ignore);
	// nothing found at all: the straight line, which the stall then ends
	if (data.Plan.Points.empty())
		data.Plan.Points.push_back(data.Plan.End);
	data.PlannedFor = target.Pos;
	data.Next = 0;
	data.BestToNext = flatDistance(UserEntity->pos(), data.Plan.Points[0].Pos);
	data.NextProgress = now;
	data.LastLook = now;
}

/// Whether the character at pos is at a point of its path: within reach of it on the ground, and on its level when
/// its height counts (a step of a stair passed below on the ground floor is not)
bool atPoint(const CVectorD &pos, const CPathPoint &p)
{
	return flatDistance(pos, p.Pos) <= s_PathPointReach && (!p.Level || sameLevel(pos, p.Pos, p.Slack + swimDepth(UserEntity)));
}

/// Whether the walk of a move has more of its plan to follow toward the target: points after the one it walks to, or
/// the end of a plan that reaches the target, while the character is not at its place on the ground yet
bool pathGoesOn(const CMoveData &data)
{
	if (!data.Pathing)
		return false;
	const std::vector<CPathPoint> &points = data.Plan.Points;
	return data.Next + 1 < points.size() || (data.Plan.Complete && flatDistance(UserEntity->pos(), points.back().Pos) > s_PathPointReach);
}

/// Whether the walk of a move has done what its plans can toward a target on another level: nothing more to follow, and
/// the plan reached its end or its replans are used up (a plan that ends short is planned again first)
bool pathEnded(const CMoveData &data)
{
	return !pathGoesOn(data) && (!data.Pathing || data.Plan.Complete || data.Replans >= s_PathReplansMax);
}

/// Whether the character is on the level of the target of its move: the entity e, or a point given with its height
/// (one without is on every level); a swimmer's height counts from its ground (swimDepth)
bool onTargetLevel(const CMoveData &data, CEntityCL *e)
{
	double slack = swimDepth(UserEntity);
	if (e != nullptr)
		return sameLevel(UserEntity->pos(), e->pos(), slack + swimDepth(e));
	return !data.HasZ || sameLevel(UserEntity->pos(), data.Point, slack);
}

/** Whether something that holds the character up stands on the next s_PathAheadCheck metres of the path of a move and
 * was not where the plan knew it: entities come into vision about 100 m away (fewer in a crowded town, where the
 * client holds the nearest), and the primitives of a place come with its loading, so a plan made far away does not
 * know the NPCs, creatures and props near its end; a moving one counts again once it moved
 */
bool unknownObstacleAhead(const CMoveData &data, const CVectorD &pos)
{
	const std::vector<CPathPoint> &points = data.Plan.Points;
	std::vector<CVectorD> way(1, pos);
	double along = 0;
	for (uint i = data.Next; i < points.size() && along < s_PathAheadCheck; ++i)
	{
		CVectorD next = points[i].Pos;
		double length = flatDistance(way.back(), next);
		if (along + length > s_PathAheadCheck && length > 0)
			next = way.back() + (next - way.back()) * ((s_PathAheadCheck - along) / length);
		along += length;
		way.push_back(next);
	}
	if (way.size() < 2)
		return false;
	CPathPlanner planner;
	CEntityCL *e = data.ToEntity ? moveEntity(data) : nullptr;
	// with the character's own size, as what the plan went around with a larger one is clear of it
	if (!planner.init(pos, way.back(), e != nullptr ? e->getPrimitive() : nullptr, 0.0f))
		return false;
	for (uint i = 0; i + 1 < way.size(); ++i)
	{
		const CPathObstacle *o = planner.blockingObstacle(way[i], way[i + 1]);
		if (o == nullptr)
			continue;
		bool known = false;
		for (uint k = 0; k < data.Plan.Known.size() && !known; ++k)
			known = data.Plan.Known[k].first == o->Prim && flatDistance(data.Plan.Known[k].second, o->Pos) < 1.0;
		if (!known)
			return true;
	}
	return false;
}

/// Walks the path of the move a poll further: passes the points reached, takes a later point the character reaches
/// straight, plans again when the walk stalls or comes to the end of a leg, or when something the plan did not know
/// holds up the way ahead. A result word when the move ends, else nullptr.
const char *walkPath(CMoveData &data, TTime now)
{
	CVectorD pos = UserEntity->pos();
	std::vector<CPathPoint> &points = data.Plan.Points;
	while (data.Next + 1 < points.size() && atPoint(pos, points[data.Next]))
	{
		++data.Next;
		data.BestToNext = flatDistance(pos, points[data.Next].Pos);
		data.NextProgress = now;
	}
	// at the end of a plan that is a leg, or that was held up short of its end: the next plan sees farther, as the
	// retrievers around the character are loaded where it now is
	bool atLast = data.Next + 1 == points.size() && atPoint(pos, points[data.Next]);
	if (atLast && (data.Plan.Leg || !data.Plan.Complete))
	{
		// a plan held up short of its end gives the same plan from there: that counts as a stall
		if (!data.Plan.Complete && ++data.Replans > s_PathReplansMax)
			return "blocked";
		if (data.Plan.Complete)
			++data.Legs;
		replanMove(data, now);
		pos = UserEntity->pos();
	}
	// what came on the way ahead since the plan: planned again from here, apart from the replans of a stall
	if (now - data.LastAheadCheck >= s_PathLookEvery && data.ObstacleReplans < s_PathObstacleReplansMax)
	{
		data.LastAheadCheck = now;
		if (unknownObstacleAhead(data, pos))
		{
			++data.ObstacleReplans;
			replanMove(data, now);
		}
	}
	if (now - data.LastLook >= s_PathLookEvery && data.Next + 1 < points.size())
	{
		data.LastLook = now;
		CPathPlanner planner;
		CEntityCL *e = data.ToEntity ? moveEntity(data) : nullptr;
		if (planner.init(pos, points.back().Pos, e != nullptr ? e->getPrimitive() : nullptr))
		{
			NLPACS::UGlobalPosition self = planner.selfPosition(), reached;
			for (uint j = std::min((uint)points.size() - 1, data.Next + 4); j > data.Next; --j)
				if (flatDistance(pos, points[j].Pos) <= s_PathLookAhead && planner.moveClear(self, points[j], s_PathSlack, reached))
				{
					data.Next = j;
					data.BestToNext = flatDistance(pos, points[j].Pos);
					data.NextProgress = now;
					break;
				}
		}
	}
	double toNext = flatDistance(pos, points[data.Next].Pos);
	if (toNext < data.BestToNext - 0.2)
	{
		data.BestToNext = toNext;
		data.NextProgress = now;
	}
	else if (now - data.NextProgress > s_PathStall)
	{
		if (++data.Replans > s_PathReplansMax)
			return "blocked";
		replanMove(data, now);
	}
	turnToward(data, data.Plan.Points[data.Next].Pos);
	return nullptr;
}

/// The move to an entity goes on with the client's move: what a click and a double click on it do. select makes the
/// entity the target first, at the start of a move; a path hands over with the target as it is (the entity, or the
/// move has ended on a target changed)
void startEntityMove(CMoveData &data, bool select)
{
	if (data.Walking && UserControls.autowalkState())
		UserControls.autowalkState(false);
	data.Walking = false;
	data.Pathing = false;
	if (select && UserEntity->selection() != data.Slot)
		UserEntity->selection((CLFECOMMON::TCLEntityId)data.Slot);
	UserEntity->moveTo((CLFECOMMON::TCLEntityId)data.Slot, data.Distance, CUserEntity::None);
	data.BestDistance = moveDistance(data);
	data.LastProgress = CTime::getLocalTime();
}

/// Whether the client's move to an entity is still the one of this go_to: the move goes to the target, so a move the
/// player started to another target is not
bool ownEntityMove(const CMoveData &data)
{
	return data.ToEntity && !data.Pathing && UserEntity->moveTo() && UserEntity->targetSlot() == data.Slot;
}

bool goToWalks()
{
	return s_Move != nullptr && ownEntityMove(*s_Move);
}

/// The entities that fight the character: in a fight with it as their target; a player in a fight who selects it (a
/// team mate healing it) only when hostile (PvP, a duel); an NPC or a creature whether it can be attacked or not
void listAttackers(std::vector<uint> &slots)
{
	slots.clear();
	if (UserEntity == nullptr)
		return;
	for (uint slot = 0; slot < slotCount(); ++slot)
	{
		if (slot == UserEntity->slot())
			continue;
		CEntityCL *e = EntitiesMngr.entity(slot);
		if (e == nullptr || e->isDead() || e->targetSlot() != UserEntity->slot())
			continue;
		if (e->isPlayer() && !e->isEnemy())
			continue;
		if (e->mode() != MBEHAV::COMBAT && e->mode() != MBEHAV::COMBAT_FLOAT)
			continue;
		slots.push_back(slot);
	}
}

// metres of the way ahead that "stop_near" watches
const double s_StopNearAhead = 40.0;

/// Whether an entity is a creature that the "stop_near" of a move watches: a living creature the character can attack
/// (the game offers to attack it), not the one the move goes to, whose name holds one of the names given (any, when
/// none is)
bool watchedCreature(const CMoveData &data, uint slot, CEntityCL *e)
{
	if (e == nullptr || !e->isFauna() || e->isDead() || !e->properties().attackable() || !e->firstPositionReceived())
		return false;
	if (data.ToEntity && slot == data.Slot)
		return false;
	if (data.StopNearNames.empty())
		return true;
	const std::string name = toLowerAscii(e->getDisplayName());
	for (uint i = 0; i < data.StopNearNames.size(); ++i)
		if (name.find(data.StopNearNames[i]) != std::string::npos)
			return true;
	return false;
}

/// The distance on the ground from p to the segment a-b
double segmentDistance(const CVectorD &p, const CVectorD &a, const CVectorD &b)
{
	double dx = b.x - a.x, dy = b.y - a.y;
	double length2 = dx * dx + dy * dy;
	double t = length2 > 1e-9 ? std::max(0.0, std::min(1.0, ((p.x - a.x) * dx + (p.y - a.y) * dy) / length2)) : 0.0;
	double ex = a.x + dx * t - p.x, ey = a.y + dy * t - p.y;
	return sqrt(ex * ex + ey * ey);
}

/// How near the place p is to the way of a move ahead of the character: the character itself, then the points of its
/// path still to walk (or the straight line to its point or entity), s_StopNearAhead metres of it at most
double distanceToWayAhead(const CMoveData &data, const CVectorD &p)
{
	CVectorD prev = UserEntity->pos();
	double best = flatDistance(p, prev), along = 0;
	std::vector<CVectorD> ahead;
	if (data.Pathing)
	{
		for (uint i = data.Next; i < data.Plan.Points.size(); ++i)
			ahead.push_back(data.Plan.Points[i].Pos);
	}
	else if (!data.ToEntity)
	{
		ahead.push_back(data.Point);
	}
	else
	{
		CEntityCL *e = moveEntity(data);
		if (e != nullptr)
			ahead.push_back(e->pos());
	}
	for (uint i = 0; i < ahead.size() && along < s_StopNearAhead; ++i)
	{
		CVectorD next = ahead[i];
		double length = flatDistance(prev, next);
		// the last piece cut where the way watched ends
		if (along + length > s_StopNearAhead && length > 0)
			next = prev + (next - prev) * ((s_StopNearAhead - along) / length);
		best = std::min(best, segmentDistance(p, prev, next));
		along += length;
		prev = next;
	}
	return best;
}

/// The slot of the first creature the "stop_near" of a move watches that is within its distance of the character or of
/// the way ahead and was not that near the character when the move began; INVALID_SLOT for none
uint creatureNear(const CMoveData &data)
{
	for (uint slot = 1; slot < slotCount(); ++slot)
	{
		CEntityCL *e = EntitiesMngr.entity(slot);
		if (e == UserEntity || !watchedCreature(data, slot, e))
			continue;
		if (std::find(data.NearAtStart.begin(), data.NearAtStart.end(), (uint32)e->dataSetId()) != data.NearAtStart.end())
			continue;
		if (distanceToWayAhead(data, e->pos()) <= data.StopNear)
			return slot;
	}
	return CLFECOMMON::INVALID_SLOT;
}

/// Answers a go_to and ends its move: only its own, as one the player started since (another target, the autowalk
/// turned off) is theirs
void finishMove(CCtrlCall &call, CMoveData &data, const char *result)
{
	if (ownEntityMove(data))
		UserEntity->resetAnyMoveTo();
	else if (data.Walking && UserControls.autowalkState())
		UserControls.autowalkState(false);
	data.Walking = false;
	if (s_Move == &data)
		s_Move = nullptr;
	// the camera still on its way back behind the character glides the rest as the game's own reset does
	if (UserEntity->viewMode() == CUserEntity::ThirdPV && !turnHoldsCamera() && fabs(data.CameraOffset) < 1e-3
	    && fabs(normaliseRadians(UserControls.getCameraDeltaYaw())) > 1e-3)
		UserControls.resetSmoothCameraDeltaYaw();
	double distance = moveDistance(data);
	CEntityCL *e = data.ToEntity ? moveEntity(data) : nullptr;
	// a move that ends at its target's place on the ground, but below or above it: another floor (or a ledge), which
	// the character did not reach
	bool there = strcmp(result, "arrived") == 0 || strcmp(result, "blocked") == 0;
	bool hasTarget = e != nullptr || (!data.ToEntity && data.HasZ);
	CVectorD targetPos = e != nullptr ? e->pos() : data.Point;
	if (there && hasTarget && !onTargetLevel(data, e)
	    && (e != nullptr ? distanceToStop(e) <= data.Distance + 0.3 : distance >= 0 && distance <= data.Distance))
		result = "another floor";
	// held where it stands since the plan began, shut in by what is around it: wedged
	else if (strcmp(result, "blocked") == 0 && data.Plan.Wedged && flatDistance(UserEntity->pos(), data.Plan.Start) < 0.5)
		result = "wedged";
	CJsonValue r = CJsonValue::object();
	r.set("result", result);
	r.set("pos", posJson(UserEntity->pos()));
	if (strcmp(result, "teleported") == 0)
		r.set("note", "the server placed the character elsewhere (a lift or a teleporter it walked into, a GM): pos is where it stands now, on another floor when z changed");
	if (distance >= 0)
		r.set("distance", round2(distance));
	r.set("walked", round2(data.Walked));
	if (!data.Ended.empty())
		r.set("ended", data.Ended);
	if (strcmp(result, "another floor") == 0)
		r.set("heights", CJsonValue::object().set("character", round2(UserEntity->pos().z)).set("target", round2(targetPos.z)));
	if (data.ToEntity)
	{
		// the entity moved to, as the go_to found it: its dataset is what world.entities names it by
		CJsonValue entity = CJsonValue::object().set("slot", data.Slot);
		if (data.Dataset != CLFECOMMON::INVALID_CLIENT_DATASET_INDEX)
			entity.set("dataset", data.Dataset);
		r.set("entity", entity.set("name", data.Name));
		if (e != nullptr)
			r.set("distance_to_stop", round2(distanceToStop(e)));
	}
	if (data.Attacker != CLFECOMMON::INVALID_SLOT)
	{
		CEntityCL *a = EntitiesMngr.entity(data.Attacker);
		r.set("attacker", a != nullptr ? entityJson(data.Attacker, a) : CJsonValue::object().set("slot", data.Attacker));
	}
	if (data.NearCreature != CLFECOMMON::INVALID_SLOT)
	{
		CEntityCL *c = EntitiesMngr.entity(data.NearCreature);
		r.set("creature", c != nullptr ? entityJson(data.NearCreature, c) : CJsonValue::object().set("slot", data.NearCreature));
	}
	if (!data.Plan.Search.empty())
		r.set("path", pathJson(data.Plan, data.Replans, data.ObstacleReplans, data.Legs, data.Details));
	else if (data.UsePath && data.ToEntity)
		r.set("path", "not needed: a straight move reached the entity");
	r.set("elapsed_ms", (sint64)call.getElapsed());
	call.reply(r);
}

void methodGoTo(CCtrlCall &call)
{
	if (!requireInGame(call))
		return;
	if (UserEntity->isDead())
	{
		call.fail("the character is dead: it respawns or is revived first");
		return;
	}
	const CJsonValue &args = call.getArgs();
	double distance = 2.0, timeout = 60.0, range = 0.0;
	if (!readNumber(call, args, "distance", 1000, distance) || !readNumber(call, args, "timeout_seconds", 1e6, timeout)
	    || !readNumber(call, args, "range", 1000, range))
		return;
	const CJsonValue &pathArg = args.get("path");
	if (!pathArg.isNull() && !pathArg.isBool())
	{
		call.fail("path is true (the default: a planned path around what is in the way) or false (straight)");
		return;
	}
	bool usePath = pathArg.getBool(true);
	const CJsonValue &attackedArg = args.get("stop_when_attacked");
	if (!attackedArg.isNull() && !attackedArg.isBool())
	{
		call.fail("stop_when_attacked is true (the default: the move ends when something starts fighting the character) or false");
		return;
	}
	bool stopWhenAttacked = attackedArg.getBool(true);
	double stopNear = 0.0;
	if (!readNumber(call, args, "stop_near", 100, stopNear))
		return;
	if (stopNear < 0)
	{
		call.fail("stop_near is a distance in metres, 0 (the default) for none");
		return;
	}
	const CJsonValue &namesArg = args.get("stop_near_names");
	std::vector<std::string> stopNearNames;
	if (!namesArg.isNull())
	{
		bool valid = namesArg.isArray();
		for (uint i = 0; valid && i < namesArg.size(); ++i)
		{
			valid = namesArg.at(i).isString() && !namesArg.at(i).getString().empty();
			if (valid)
				stopNearNames.push_back(toLowerAscii(namesArg.at(i).getString()));
		}
		if (!valid || stopNear <= 0)
		{
			call.fail("stop_near_names is a list of names or parts of names (such as \"Gingo\"), with stop_near");
			return;
		}
	}
	bool toPoint = !args.get("x").isNull() || !args.get("y").isNull();
	double x = 0, y = 0, z = 0;
	uint slot = 0;
	CEntityCL *target = nullptr;
	if (toPoint)
	{
		if (!readPoint(call, args, x, y) || !readNumber(call, args, "z", s_MaxCoordinate, z))
			return;
	}
	else
	{
		if (!args.get("z").isNull())
		{
			call.fail("z goes with a point x, y: an entity's height is its own");
			return;
		}
		target = findEntity(call, slot);
		if (target == nullptr)
			return;
		if (target == UserEntity)
		{
			call.fail("that is the character itself");
			return;
		}
		if (!checkSelectable(call, slot, target))
			return;
	}
	// one move at a time, as the character has one: the open one ends here, and the new one brings the camera to the
	// offset the open one was bringing it to
	bool carryCamera = s_Move != nullptr;
	double carriedOffset = carryCamera ? s_Move->CameraOffset : 0.0;
	if (s_Move != nullptr)
	{
		// the camera of the open move is the new move's to bring back: no smooth reset of the game in between
		s_Move->CameraOffset = normaliseRadians(UserControls.getCameraDeltaYaw());
		finishMove(*s_Move->Call, *s_Move, "replaced by another world.go_to");
	}
	CMoveData *data = new CMoveData(call);
	// the move is the character's movement, as a player's keys make it: a walk to a target that an action waits for, and
	// follow mode, end first, as the game would move the character by them instead of the autowalk, and run it to
	// whatever the move selects
	data->Ended = endPendingWalk();
	TTime now = CTime::getLocalTime();
	// to a point, as near as asked down to 0.2 m (a teleport pad); to an entity, a tolerance around its stop place
	data->Distance = std::max(toPoint ? 0.2 : 0.5, distance);
	data->Details = args.get("details").getBool(false);
	data->Range = std::max(0.0, range);
	data->Deadline = now + (TTime)(std::max(1.0, std::min(600.0, timeout)) * 1000.0);
	data->LastProgress = now;
	data->LastPos = UserEntity->pos();
	data->Teleports = UserEntity->teleportCount();
	data->UsePath = usePath;
	data->CameraOffset = carryCamera ? carriedOffset : normaliseRadians(UserControls.getCameraDeltaYaw());
	data->LastCameraYaw = UserControls.getCameraDeltaYaw();
	data->LastCameraEase = now;
	data->StopWhenAttacked = stopWhenAttacked;
	listAttackers(data->Attackers);
	data->StopNear = stopNear;
	data->StopNearNames = stopNearNames;
	if (toPoint)
	{
		data->HasZ = !args.get("z").isNull();
		data->Point = CVectorD(x, y, data->HasZ ? z : UserEntity->pos().z);
		if (usePath)
		{
			data->Pathing = true;
			replanMove(*data, now);
			turnToward(*data, data->Plan.Points[0].Pos);
		}
		else
		{
			turnToward(*data, data->Point);
		}
		UserControls.autowalkState(true);
		data->Walking = true;
	}
	else
	{
		data->ToEntity = true;
		data->Slot = slot;
		data->Dataset = target->dataSetId();
		data->Name = target->getDisplayName();
		// already within the range asked for: the entity becomes the target, as a click makes it, and the character
		// stays where it is
		if (data->Range > 0 && moveDistance(*data) >= 0 && moveDistance(*data) <= data->Range)
		{
			if (UserEntity->selection() != slot)
				UserEntity->selection((CLFECOMMON::TCLEntityId)slot);
			finishMove(call, *data, "arrived");
			delete data;
			return;
		}
		// a path while a straight move does not reach the entity (on its level); then, or at once, the client's move
		if (usePath && !straightReaches(target, s_PathEntityReach))
		{
			data->Pathing = true;
			if (UserEntity->selection() != slot)
				UserEntity->selection((CLFECOMMON::TCLEntityId)slot);
			replanMove(*data, now);
			data->LastEntityReplan = now;
			data->BestToEntity = moveDistance(*data);
			turnToward(*data, data->Plan.Points[0].Pos);
			UserControls.autowalkState(true);
			data->Walking = true;
		}
		else
		{
			startEntityMove(*data, true);
		}
	}
	data->BestDistance = moveDistance(*data);
	// the creatures already within stop_near of the character: the move may be one away from them
	if (data->StopNear > 0)
	{
		for (uint i = 1; i < slotCount(); ++i)
		{
			CEntityCL *e = EntitiesMngr.entity(i);
			if (e != UserEntity && watchedCreature(*data, i, e) && flatDistance(e->pos(), UserEntity->pos()) <= data->StopNear)
				data->NearAtStart.push_back((uint32)e->dataSetId());
		}
	}
	call.setData(data);
	s_Move = data;
}

void pollGoTo(CCtrlCall &call)
{
	CMoveData &data = *static_cast<CMoveData *>(call.getData());
	if (UserEntity == nullptr || !FarTP.isIngame())
	{
		call.fail("the character left the game during the move");
		return;
	}
	// a loading screen, a teleport by the server (a lift's moves the character a few metres, to another floor), or a
	// jump between two polls that no run makes: the move asked for has no meaning at the new place
	CVectorD moved = UserEntity->pos() - data.LastPos;
	moved.z = 0;
	if (!isInterfaceAvailable() || UserEntity->teleportCount() != data.Teleports || moved.norm() > s_TeleportJump)
	{
		finishMove(call, data, "teleported");
		return;
	}
	data.Walked += moved.norm();
	data.LastPos = UserEntity->pos();
	if (UserEntity->isDead())
	{
		finishMove(call, data, "the character died");
		return;
	}
	easeMoveCamera(data, CTime::getLocalTime(), !ownEntityMove(data));
	// something that starts fighting the character ends the move, so the caller answers it at once; the entity the
	// move goes to does not (the move is to reach it)
	if (data.StopWhenAttacked)
	{
		std::vector<uint> attackers;
		listAttackers(attackers);
		for (uint i = 0; i < attackers.size(); ++i)
		{
			if (data.ToEntity && attackers[i] == data.Slot)
				continue;
			if (std::find(data.Attackers.begin(), data.Attackers.end(), attackers[i]) == data.Attackers.end())
			{
				data.Attacker = attackers[i];
				finishMove(call, data, "attacked");
				return;
			}
		}
		// one that stops fighting and starts again ends the move then
		data.Attackers.swap(attackers);
	}
	// a creature watched within stop_near of the character or of its way ahead ends the move before it comes to a fight
	if (data.StopNear > 0)
	{
		data.NearCreature = creatureNear(data);
		if (data.NearCreature != CLFECOMMON::INVALID_SLOT)
		{
			finishMove(call, data, "creature near");
			return;
		}
	}
	double distance = moveDistance(data);
	if (distance < 0)
	{
		finishMove(call, data, "the entity left the vision");
		return;
	}
	TTime now = CTime::getLocalTime();
	if (data.ToEntity && data.Pathing)
	{
		if (!UserControls.autowalkState())
		{
			finishMove(call, data, "interrupted");
			return;
		}
		// the move is to the target it was given: another one selected since is the player's
		if (UserEntity->selection() != data.Slot)
		{
			finishMove(call, data, "target changed");
			return;
		}
		// within the range asked for, the move ends there, as with the client's move
		if (data.Range > 0 && distance <= data.Range)
		{
			finishMove(call, data, "arrived");
			return;
		}
		// at the client's stop place for the entity (a merchant across his counter), or with the entity in reach of a
		// straight move: the client's move takes over, and ends at once in the first case, there
		// (on its level: the stop place on the floor below is not there, and the path goes on, up its stairs)
		CEntityCL *e = moveEntity(data);
		bool atStop = distanceToStop(e) <= data.Distance + 0.3;
		bool handOver = atStop && onTargetLevel(data, e);
		if (!handOver && now - data.LastEntityLook >= s_PathLookEvery)
		{
			data.LastEntityLook = now;
			handOver = straightReaches(e, s_PathEntityReach);
		}
		if (handOver)
		{
			startEntityMove(data, false);
			return;
		}
		// under or over the entity with no more path to walk: another floor (finishMove)
		if (atStop && pathEnded(data))
		{
			finishMove(call, data, "arrived");
			return;
		}
		if (flatDistance(e->pos(), data.PlannedFor) > s_PathEntityMoved && now - data.LastEntityReplan >= s_PathEntityReplanEvery)
		{
			// an entity the character comes no nearer to (out of reach, or faster) ends in a blocked move
			if (distance < data.BestToEntity - 1.0)
				data.BestToEntity = distance;
			else if (++data.Replans > s_PathReplansMax)
			{
				finishMove(call, data, "blocked");
				return;
			}
			data.LastEntityReplan = now;
			replanMove(data, now);
		}
	}
	else if (data.ToEntity)
	{
		// the client's move ends by itself where it stops for that entity (distanceToStop), or held up within distance
		// of it; a movement key or another action ends it too
		if (!UserEntity->moveTo())
		{
			bool there = distanceToStop(moveEntity(data)) <= data.Distance + 0.3 || (data.Range > 0 && distance <= data.Range);
			finishMove(call, data, there ? "arrived" : "interrupted");
			return;
		}
		if (UserEntity->targetSlot() != data.Slot)
		{
			finishMove(call, data, "target changed");
			return;
		}
		// within the range asked for (a spell's reach), the move ends there, before the client's stop place
		if (data.Range > 0 && distance <= data.Range)
		{
			finishMove(call, data, "arrived");
			return;
		}
	}
	else
	{
		if (!UserControls.autowalkState())
		{
			finishMove(call, data, "interrupted");
			return;
		}
		// within the distance on the ground, and on the point's level when its height was given; below or above it, the
		// path goes on while it has points (a stair), else the move ends on another floor (finishMove)
		if (distance <= data.Distance && (onTargetLevel(data, nullptr) || pathEnded(data)))
		{
			finishMove(call, data, "arrived");
			return;
		}
	}
	if (data.Pathing)
	{
		// a path stalls on its points (walkPath): the distance to the target may grow on the way around
		const char *result = walkPath(data, now);
		if (result != nullptr)
		{
			finishMove(call, data, result);
			return;
		}
	}
	else
	{
		// a move that gains nothing for three seconds is stuck against something
		if (distance < data.BestDistance - 0.2)
		{
			data.BestDistance = distance;
			data.LastProgress = now;
		}
		else if (now - data.LastProgress > 3000)
		{
			finishMove(call, data, "blocked");
			return;
		}
	}
	if (now >= data.Deadline)
	{
		finishMove(call, data, "timed out");
		return;
	}
	if (!data.ToEntity && !data.Pathing)
		turnToward(data, data.Point);
}

void cancelGoTo(CCtrlCall &call)
{
	// the autowalk of a move to a point stops with the data
	CMoveData *data = static_cast<CMoveData *>(call.getData());
	if (data != nullptr && UserEntity != nullptr && ownEntityMove(*data))
		UserEntity->resetAnyMoveTo();
}

void methodStop(CCtrlCall &call)
{
	if (!requireInGame(call))
		return;
	bool ended = s_Move != nullptr;
	if (ended)
		finishMove(*s_Move->Call, *s_Move, "stopped by world.stop");
	// a walk to a target and follow mode move the character too
	const std::string walk = endPendingWalk();
	UserControls.autowalkState(false);
	CJsonValue r = CJsonValue::object().set("pos", posJson(UserEntity->pos())).set("ended_go_to", ended);
	if (!walk.empty())
		r.set("ended", walk);
	call.reply(r);
}

CJsonValue cameraJson();

class CTurnData;
/// The turn under way: one at a time, as the character and the camera have one heading each
CTurnData *s_Turn = nullptr;

/// A turn of the character and the camera spread over a time, as a player's mouse makes it, eased in and out: from
/// where they were when the call came to where it asks (world.face, camera.set); the call answers at its end
class CTurnData : public ICtrlCallData
{
public:
	CCtrlCall *Call;
	// the answer is world.face's (the heading) or camera.set's (the camera)
	bool Face;
	TTime Duration;
	bool TurnCharacter;
	double Yaw0, YawDelta;
	bool TurnCamera;
	double CameraYaw0, CameraYawTarget;
	bool Pitch;
	double Pitch0, PitchTarget;
	bool Distance;
	double Distance0, DistanceTarget;
	// what the last frame of the turn left, to see the player's mouse or keys, or a teleport, in the next one
	bool Applied;
	double LastYaw, LastCameraYaw, LastPitch, LastDistance;
	CVectorD LastPos;
	uint32 Teleports;
	// the walk to a target and the follow mode a turn of the character ended as it began (endPendingWalk)
	std::string Ended;

	CTurnData(CCtrlCall &call, bool face)
	    : Call(&call)
	    , Face(face)
	    , Duration(0)
	    , TurnCharacter(false)
	    , Yaw0(0)
	    , YawDelta(0)
	    , TurnCamera(false)
	    , CameraYaw0(0)
	    , CameraYawTarget(0)
	    , Pitch(false)
	    , Pitch0(0)
	    , PitchTarget(0)
	    , Distance(false)
	    , Distance0(0)
	    , DistanceTarget(0)
	    , Applied(false)
	    , LastYaw(0)
	    , LastCameraYaw(0)
	    , LastPitch(0)
	    , LastDistance(0)
	    , Teleports(0)
	{
	}

	~CTurnData()
	{
		if (s_Turn == this)
			s_Turn = nullptr;
	}
};

bool turnHoldsCamera()
{
	return s_Turn != nullptr && s_Turn->TurnCamera;
}

/// The duration_ms argument of a turn: 300 ms by default, 0 for at once (a picture taken right after)
bool readTurnDuration(CCtrlCall &call, TTime &duration)
{
	double ms = 300.0;
	if (!readNumber(call, call.getArgs(), "duration_ms", 10000, ms))
		return false;
	if (ms < 0)
	{
		call.fail("duration_ms is from 0 to 10000");
		return false;
	}
	duration = (TTime)ms;
	return true;
}

/// Puts the character and the camera where the turn is at t (0 to 1), at 1 exactly where it asks; the axes that skip
/// sets are left to it (a turn that replaces this one)
void applyTurn(CTurnData &d, double t, const CTurnData *skip)
{
	const bool atEnd = t >= 1.0;
	const double e = atEnd ? 1.0 : t * t * (3.0 - 2.0 * t);
	// during a world.go_to the character's heading is the move's
	const bool character = d.TurnCharacter && s_Move == nullptr && (skip == nullptr || !skip->TurnCharacter);
	if (character)
		UserEntity->rotate((float)normaliseRadians(d.Yaw0 + d.YawDelta * e - UserEntity->frontYaw()));
	if (d.TurnCamera && (skip == nullptr || !skip->TurnCamera))
	{
		// at the end the offset as asked, as an offset is kept as it is given; while the character turns too, the
		// camera's heading in the world is eased the shorter way and the offset follows from the character's
		double offset;
		if (atEnd)
		{
			offset = d.CameraYawTarget;
		}
		else if (character)
		{
			double from = d.Yaw0 + d.CameraYaw0, to = d.Yaw0 + d.YawDelta + d.CameraYawTarget;
			offset = normaliseRadians(from + normaliseRadians(to - from) * e - UserEntity->frontYaw());
		}
		else
		{
			offset = d.CameraYaw0 + normaliseRadians(d.CameraYawTarget - d.CameraYaw0) * e;
		}
		UserControls.resetCameraDeltaYaw();
		UserControls.appendCameraDeltaYaw((float)offset);
	}
	if (d.Pitch && (skip == nullptr || !skip->Pitch))
		UserEntity->setHeadPitch(atEnd ? d.PitchTarget : d.Pitch0 + (d.PitchTarget - d.Pitch0) * e);
	if (d.Distance && (skip == nullptr || !skip->Distance))
		View.cameraDistance((float)(atEnd ? d.DistanceTarget : d.Distance0 + (d.DistanceTarget - d.Distance0) * e));
	d.Applied = true;
	d.LastYaw = UserEntity->frontYaw();
	d.LastCameraYaw = UserControls.getCameraDeltaYaw();
	d.LastPitch = UserEntity->getHeadPitch();
	d.LastDistance = ClientCfg.CameraDistance;
	d.LastPos = UserEntity->pos();
}

/// Whether the player's mouse or keys turned what the turn turns since its last frame (more than the game's own small
/// corrections): the turn gives way to them
bool turnedByPlayer(const CTurnData &d)
{
	const double angle = 0.03, metres = 0.05;
	if (d.TurnCharacter && s_Move == nullptr && fabs(normaliseRadians(UserEntity->frontYaw() - d.LastYaw)) > angle)
		return true;
	if (d.TurnCamera && fabs(normaliseRadians(UserControls.getCameraDeltaYaw() - d.LastCameraYaw)) > angle)
		return true;
	if (d.Pitch && fabs(UserEntity->getHeadPitch() - d.LastPitch) > angle)
		return true;
	return d.Distance && fabs(ClientCfg.CameraDistance - d.LastDistance) > metres;
}

/// Answers a turn with where the character or the camera ended
void finishTurn(CCtrlCall &call, CTurnData &d, const char *interrupted)
{
	if (s_Turn == &d)
		s_Turn = nullptr;
	CJsonValue r = d.Face ? CJsonValue::object().set("heading", degrees(UserEntity->frontYaw())) : cameraJson();
	if (interrupted != nullptr)
		r.set("interrupted", interrupted);
	if (!d.Ended.empty())
		r.set("ended", d.Ended);
	call.reply(r);
}

/// Starts a turn: at once without a duration, else over it, the call answered at its end; a turn under way ends, the
/// axes the new one turns where they got to and the others where it was going
void startTurn(CCtrlCall &call, CTurnData *d)
{
	if (s_Turn != nullptr)
	{
		applyTurn(*s_Turn, 1.0, d);
		finishTurn(*s_Turn->Call, *s_Turn, "replaced by another world.face or camera.set");
	}
	// a turn of the character is a player's turn key: it ends a walk to a target and follow mode, which turn the
	// character toward their target every frame (a world.go_to under way ended them, and its move keeps the heading)
	if (d->TurnCharacter && s_Move == nullptr)
		d->Ended = endPendingWalk();
	if (d->Duration <= 0)
	{
		applyTurn(*d, 1.0, nullptr);
		finishTurn(call, *d, nullptr);
		delete d;
		return;
	}
	d->LastPos = UserEntity->pos();
	d->Teleports = UserEntity->teleportCount();
	call.setData(d);
	s_Turn = d;
}

void pollTurn(CCtrlCall &call)
{
	CTurnData &d = *static_cast<CTurnData *>(call.getData());
	if (UserEntity == nullptr || !FarTP.isIngame() || !isInterfaceAvailable())
	{
		if (s_Turn == &d)
			s_Turn = nullptr;
		call.fail("the character left the game during the turn");
		return;
	}
	// a teleport (a lift's too), or a jump no run makes: the turn asked for has no meaning at the new place
	CVectorD moved = UserEntity->pos() - d.LastPos;
	moved.z = 0;
	if (UserEntity->teleportCount() != d.Teleports || moved.norm() > s_TeleportJump)
	{
		finishTurn(call, d, "teleported");
		return;
	}
	if (d.Applied && turnedByPlayer(d))
	{
		// a walk to a target or follow mode (one a turn of the camera alone leaves on, or one started since) turns the
		// character toward it every frame, and the camera keeps its heading meanwhile
		finishTurn(call, d,
		    UserEntity->moveTo() || UserEntity->follow() ? "interrupted by a walk to the target or follow mode, which turn the character toward it"
		                                                 : "interrupted by the player's mouse or keys");
		return;
	}
	double t = (double)call.getElapsed() / (double)d.Duration;
	applyTurn(d, std::min(1.0, t), nullptr);
	if (t >= 1.0)
		finishTurn(call, d, nullptr);
}

/// The heading toward a point, false when the character stands on it
bool headingToward(const CVectorD &point, double &heading)
{
	CVectorD d = point - UserEntity->pos();
	if (d.x == 0 && d.y == 0)
		return false;
	heading = atan2(d.y, d.x);
	return true;
}

void methodFace(CCtrlCall &call)
{
	if (!requireInGame(call))
		return;
	const CJsonValue &args = call.getArgs();
	TTime duration = 0;
	if (!readTurnDuration(call, duration))
		return;
	double wanted = 0;
	bool turn = true;
	if (!args.get("heading").isNull())
	{
		double heading = 0;
		if (!readNumber(call, args, "heading", s_MaxDegrees, heading))
			return;
		wanted = heading * s_Pi / 180.0;
	}
	else if (!args.get("x").isNull() || !args.get("y").isNull())
	{
		double x = 0, y = 0;
		if (!readPoint(call, args, x, y))
			return;
		turn = headingToward(CVectorD(x, y, 0), wanted);
	}
	else
	{
		uint slot;
		CEntityCL *e = findEntity(call, slot);
		if (e == nullptr)
			return;
		turn = headingToward(e->pos(), wanted);
	}
	CTurnData *d = new CTurnData(call, true);
	d->Duration = duration;
	d->TurnCharacter = turn;
	d->Yaw0 = UserEntity->frontYaw();
	d->YawDelta = normaliseRadians(wanted - d->Yaw0);
	// the camera looks where the character does
	if (!args.get("keep_camera").getBool(false))
	{
		d->TurnCamera = true;
		d->CameraYaw0 = UserControls.getCameraDeltaYaw();
		d->CameraYawTarget = 0;
	}
	startTurn(call, d);
}

CJsonValue cameraJson()
{
	CJsonValue r = CJsonValue::object();
	r.set("heading", degrees(UserEntity->frontYaw() + UserControls.getCameraDeltaYaw()));
	r.set("camera_offset", round2(normaliseRadians(UserControls.getCameraDeltaYaw()) * 180.0 / s_Pi));
	r.set("pitch", round2(UserEntity->getHeadPitch() * 180.0 / s_Pi));
	r.set("distance", round2(ClientCfg.CameraDistance));
	r.set("first_person", UserEntity->viewMode() == CUserEntity::FirstPV);
	r.set("position", posJson(CVectorD(View.currentViewPos())));
	return r;
}

void methodCameraGet(CCtrlCall &call)
{
	if (!requireInGame(call))
		return;
	call.reply(cameraJson());
}

void methodCameraSet(CCtrlCall &call)
{
	if (!requireInGame(call))
		return;
	const CJsonValue &args = call.getArgs();
	// everything is checked before anything changes
	bool hasPitch = !args.get("pitch").isNull(), hasDistance = !args.get("distance").isNull(), hasOffset = !args.get("offset").isNull(),
	     hasLookAt = !args.get("look_at").isNull();
	double pitch = 0, distance = 0, offset = 0, lookX = 0, lookY = 0;
	if (!readNumber(call, args, "pitch", 90, pitch) || !readNumber(call, args, "distance", 1000, distance) || !readNumber(call, args, "offset", s_MaxDegrees, offset))
		return;
	if (hasDistance && distance < 0)
	{
		call.fail("distance is from 0 to 1000 metres");
		return;
	}
	// as the mouse wheel and /camera: inside a building that keeps the view from the eyes the distance does not change
	if (hasDistance && UserEntity->forceIndoorFPV())
	{
		call.fail("the character is inside a building that keeps the view from the eyes: the distance does not change there, as with the mouse wheel; leave distance out");
		return;
	}
	if (hasLookAt)
	{
		if (!args.get("look_at").isObject())
		{
			call.fail("look_at is an object with x and y");
			return;
		}
		if (!readPoint(call, args.get("look_at"), lookX, lookY))
			return;
	}
	TTime duration = 0;
	if (!readTurnDuration(call, duration))
		return;
	bool reset = args.get("reset").getBool(false);
	CTurnData *d = new CTurnData(call, false);
	d->Duration = duration;
	// reset puts the camera behind the character and level; a pitch, an offset or a point given with it win
	if (hasPitch || reset)
	{
		d->Pitch = true;
		d->Pitch0 = UserEntity->getHeadPitch();
		d->PitchTarget = hasPitch ? pitch * s_Pi / 180.0 : 0.0;
	}
	// as /camera: never below the shortest view from behind, so that the same arguments give the same view; the
	// longest is the one of the place (the view clamps to it)
	if (hasDistance)
	{
		d->Distance = true;
		// from the view from the eyes (zoomed in below the shortest view from behind) the camera starts at that view,
		// as the mouse wheel does, or every frame of the turn would switch between the two views
		d->Distance0 = std::max(ClientCfg.CameraDistance, ClientCfg.CameraDistMin);
		d->DistanceTarget = std::max(distance, (double)ClientCfg.CameraDistMin);
	}
	// the offset is brought to a half turn either way first: the yaw the camera adds is kept as it is given; a point
	// to look at turns the character and puts the camera behind it
	if (hasOffset || hasLookAt || reset)
	{
		d->TurnCamera = true;
		d->CameraYaw0 = UserControls.getCameraDeltaYaw();
		d->CameraYawTarget = hasLookAt || !hasOffset ? 0.0 : normaliseRadians(offset * s_Pi / 180.0);
	}
	if (hasLookAt)
	{
		double wanted = 0;
		d->TurnCharacter = headingToward(CVectorD(lookX, lookY, 0), wanted);
		d->Yaw0 = UserEntity->frontYaw();
		d->YawDelta = normaliseRadians(wanted - d->Yaw0);
	}
	startTurn(call, d);
}

// *** the collision view ***

const char *const s_EdgeNames[] = { "wall", "surface_boundary", "cell_border", "water_edge", "exterior_edge", "door" };
const char *const s_EdgeColors[] = { "#d22", "#3a3", "#888", "#28c", "#c80", "#e0e" };
// what an answer gives by default, the nearest to the centre first: the edges of each kind (in the picture, in the
// lines), the primitives and the entities. A radius of 30 m in a city holds thousands of edges, an answer too long to read.
const uint s_CollisionSvgEdges = 100;
const uint s_CollisionJsonEdges = 40;
const uint s_CollisionOthers = 40;
// the summary: how many of each it names, the nearest first, and how far in height an edge may be from the centre to
// count as at its level
const uint s_CollisionSummaryNamed = 5;
const double s_CollisionSummaryLevel = 3.0;
// the directions of the summary's open ground, in degrees from the east, counter-clockwise (north is +y)
const char *const s_CollisionDirections[] = { "N", "NE", "E", "SE", "S", "SW", "W", "NW" };
const double s_CollisionDirectionAngles[] = { 90, 45, 0, -45, -90, -135, 180, 135 };

/// The distance on the ground from p to an edge, and the point of the edge nearest to p
double edgeDistance(const CLine &l, const CVectorD &p, CVectorD &nearest)
{
	double dx = (double)l.V1.x - l.V0.x, dy = (double)l.V1.y - l.V0.y;
	double length2 = dx * dx + dy * dy;
	double t = length2 > 0.0 ? ((p.x - l.V0.x) * dx + (p.y - l.V0.y) * dy) / length2 : 0.0;
	t = std::max(0.0, std::min(1.0, t));
	nearest = CVectorD(l.V0.x + t * dx, l.V0.y + t * dy, l.V0.z + t * ((double)l.V1.z - l.V0.z));
	return sqrt((nearest.x - p.x) * (nearest.x - p.x) + (nearest.y - p.y) * (nearest.y - p.y));
}

/// How far a ray on the ground from p along (dirX, dirY), a unit vector, goes before it meets the edge; negative when
/// it does not meet it
double rayToEdge(const CVectorD &p, double dirX, double dirY, const CLine &l)
{
	double dx = (double)l.V1.x - l.V0.x, dy = (double)l.V1.y - l.V0.y;
	double cross = dirX * dy - dirY * dx;
	if (fabs(cross) < 1e-9)
		return -1.0;
	double wx = l.V0.x - p.x, wy = l.V0.y - p.y;
	double t = (wx * dy - wy * dx) / cross;
	double s = (wx * dirY - wy * dirX) / cross;
	if (t < 0.0 || s < 0.0 || s > 1.0)
		return -1.0;
	return t;
}

CJsonValue pointJson(double x, double y)
{
	CJsonValue a = CJsonValue::array();
	a.push(CJsonValue(round2(x)));
	a.push(CJsonValue(round2(y)));
	return a;
}

/// A candidate of the answer and its distance to the centre on the ground, to keep the nearest
typedef std::pair<double, uint> TByDistance;

/// Keeps the nearest max of list, sorted by distance; returns how many it left out
uint keepNearest(std::vector<TByDistance> &list, uint max)
{
	std::sort(list.begin(), list.end());
	if (list.size() <= max)
		return 0;
	uint omitted = (uint)list.size() - max;
	list.resize(max);
	return omitted;
}

void methodCollision(CCtrlCall &call)
{
	if (!requireInGame(call))
		return;
	if (GR == nullptr)
	{
		call.fail("no collision data: no continent is loaded");
		return;
	}
	const CJsonValue &args = call.getArgs();
	double radius = 30.0;
	if (!readNumber(call, args, "radius", s_MaxCoordinate, radius))
		return;
	radius = std::max(2.0, std::min(200.0, radius));
	CVectorD centre = UserEntity->pos();
	if (!args.get("x").isNull() || !args.get("y").isNull())
	{
		double x = 0, y = 0;
		if (!readPoint(call, args, x, y))
			return;
		centre = CVectorD(x, y, centre.z);
	}
	std::string format = args.get("format").getString("svg");
	if (format != "svg" && format != "json" && format != "summary")
	{
		call.fail("format is svg, json or summary");
		return;
	}
	bool asSvg = format == "svg";
	bool summary = format == "summary";
	// the primitives and the entities as a list beside the picture: with json, or with details
	bool lists = !asSvg || args.get("details").getBool(false);
	// the edges of each kind, and the primitives and the entities: at most this many, the nearest first
	bool maxGiven = !args.get("max").isNull();
	uint max = (uint)std::max((sint64)1, std::min((sint64)50000, args.get("max").getInt(1)));
	uint maxEdges = maxGiven ? max : (asSvg ? s_CollisionSvgEdges : s_CollisionJsonEdges);
	uint maxOthers = maxGiven ? max : s_CollisionOthers;
	bool wantBorders = true, wantPrimitives = true, wantEntities = true;
	const CJsonValue &layers = args.get("layers");
	if (!layers.isNull() && !layers.isArray())
	{
		call.fail("layers is a list: borders, primitives, entities");
		return;
	}
	if (layers.size() > 0)
	{
		wantBorders = wantPrimitives = wantEntities = false;
		for (uint i = 0; i < layers.size(); ++i)
		{
			const std::string &l = layers.at(i).getString();
			if (l != "borders" && l != "primitives" && l != "entities")
			{
				call.fail(toString("layers are borders, primitives and entities: '%s' is none of them", l.c_str()));
				return;
			}
			wantBorders = wantBorders || l == "borders";
			wantPrimitives = wantPrimitives || l == "primitives";
			wantEntities = wantEntities || l == "entities";
		}
	}
	// the cell borders by default not: they never hold a move up
	bool typeWanted[6] = { true, true, false, true, true, true };
	const CJsonValue &types = args.get("types");
	if (!types.isNull() && !types.isArray())
	{
		call.fail("types is a list of edge types: numbers 0 to 5 or their names");
		return;
	}
	if (types.size() > 0)
	{
		for (uint t = 0; t < 6; ++t)
			typeWanted[t] = false;
		for (uint i = 0; i < types.size(); ++i)
		{
			const CJsonValue &type = types.at(i);
			sint64 t = -1;
			if (type.isNumber() && floor(type.getNumber()) == type.getNumber())
				t = type.getInt(-1);
			for (uint k = 0; k < 6 && t < 0; ++k)
				if (type.getString() == s_EdgeNames[k])
					t = k;
			if (t < 0 || t >= 6)
			{
				call.fail(toString("type %s is none of the edge types: 0 to 5, or wall, surface_boundary, cell_border, water_edge, exterior_edge, door", type.toString().c_str()));
				return;
			}
			typeWanted[t] = true;
		}
	}

	// the borders of the retrievers that are loaded around the centre
	typedef std::pair<CLine, uint8> TEdge;
	std::vector<TEdge> edges;
	if (wantBorders)
	{
		CAABBox box;
		box.setCenter(CVector((float)centre.x, (float)centre.y, (float)centre.z));
		box.setHalfSize(CVector((float)radius, (float)radius, 50.f));
		GR->getBorders(box, edges);
	}
	// the edges in the square, by kind, with their distance to the centre
	std::vector<TByDistance> edgesOfKind[6];
	for (uint i = 0; i < edges.size(); ++i)
	{
		uint8 t = edges[i].second;
		if (t >= 6 || !typeWanted[t])
			continue;
		const CLine &l = edges[i].first;
		// both ends outside the square: not shown. The exterior mesh edges and the doors come for the whole retriever,
		// so most of them go here.
		if ((fabs(l.V0.x - centre.x) > radius && fabs(l.V1.x - centre.x) > radius && (l.V0.x - centre.x) * (l.V1.x - centre.x) > 0)
		    || (fabs(l.V0.y - centre.y) > radius && fabs(l.V1.y - centre.y) > radius && (l.V0.y - centre.y) * (l.V1.y - centre.y) > 0))
			continue;
		CVectorD nearest;
		edgesOfKind[t].push_back(TByDistance(edgeDistance(l, centre, nearest), i));
	}

	// the move primitives and the entities in the square, with their distance to the centre
	std::vector<const NLPACS::UMovePrimitive *> prims;
	std::vector<TByDistance> primsNear;
	const NLPACS::UMovePrimitive *self = UserEntity->getPrimitive();
	if (wantPrimitives && PACS != nullptr)
	{
		PACS->getPrimitives(prims);
		for (uint i = 0; i < prims.size(); ++i)
		{
			CVectorD p = prims[i]->getFinalPosition(prims[i]->getFirstWorldImageV());
			if (fabs(p.x - centre.x) > radius || fabs(p.y - centre.y) > radius)
				continue;
			// a summary names the obstacles that hold the character up, as a planned path goes around them
			if (summary
			    && (self == nullptr || prims[i]->getReactionType() != NLPACS::UMovePrimitive::DoNothing || !prims[i]->isCollisionable() || !stopsCharacter(self, prims[i])))
				continue;
			primsNear.push_back(TByDistance(flatDistance(p, centre), i));
		}
	}
	std::vector<TByDistance> entitiesNear;
	if (wantEntities)
	{
		for (uint i = 1; i < slotCount(); ++i)
		{
			CEntityCL *e = EntitiesMngr.entity(i);
			if (e == nullptr || fabs(e->pos().x - centre.x) > radius || fabs(e->pos().y - centre.y) > radius)
				continue;
			entitiesNear.push_back(TByDistance(flatDistance(e->pos(), centre), i));
		}
	}

	CJsonValue r = CJsonValue::object();
	r.set("centre", posJson(centre));
	r.set("radius", radius);

	if (summary)
	{
		// every edge in the square, by kind
		CJsonValue countJson = CJsonValue::object();
		for (uint t = 0; t < 6; ++t)
			if (!edgesOfKind[t].empty())
				countJson.set(s_EdgeNames[t], (uint)edgesOfKind[t].size());
		r.set("edges", countJson);
		if (wantBorders)
		{
			// the walls and the exterior mesh edges at the centre's level: those of another floor, whose height the
			// collision holds, are left out (an edge without a known height has the centre's)
			std::vector<TByDistance> blocking;
			for (uint k = 0; k < 2; ++k)
			{
				const std::vector<TByDistance> &list = edgesOfKind[k == 0 ? 0 : 4];
				for (uint i = 0; i < list.size(); ++i)
				{
					const CLine &l = edges[list[i].second].first;
					if (std::min(l.V0.z, l.V1.z) - s_CollisionSummaryLevel <= centre.z && centre.z <= std::max(l.V0.z, l.V1.z) + s_CollisionSummaryLevel)
						blocking.push_back(list[i]);
				}
			}
			// how far the ground is open from the centre in eight directions, up to the first of them
			CJsonValue open = CJsonValue::object();
			for (uint d = 0; d < 8; ++d)
			{
				double angle = s_CollisionDirectionAngles[d] * s_Pi / 180.0;
				double dirX = cos(angle), dirY = sin(angle);
				double nearest = radius + 1.0;
				for (uint i = 0; i < blocking.size(); ++i)
				{
					double t = rayToEdge(centre, dirX, dirY, edges[blocking[i].second].first);
					if (t >= 0.0 && t < nearest)
						nearest = t;
				}
				open.set(s_CollisionDirections[d], nearest <= radius ? CJsonValue(floor(nearest * 10.0 + 0.5) / 10.0) : CJsonValue());
			}
			r.set("open", open);
			uint blockingCount = (uint)blocking.size();
			keepNearest(blocking, s_CollisionSummaryNamed);
			CJsonValue walls = CJsonValue::array();
			for (uint i = 0; i < blocking.size(); ++i)
			{
				const TEdge &edge = edges[blocking[i].second];
				CVectorD at;
				edgeDistance(edge.first, centre, at);
				walls.push(CJsonValue::object()
				        .set("type", s_EdgeNames[edge.second])
				        .set("distance", round2(blocking[i].first))
				        .set("at", pointJson(at.x, at.y))
				        .set("from", pointJson(edge.first.V0.x, edge.first.V0.y))
				        .set("to", pointJson(edge.first.V1.x, edge.first.V1.y)));
			}
			r.set("walls_at_level", blockingCount);
			r.set("walls_nearest", walls);
			std::vector<TByDistance> doors = edgesOfKind[5];
			keepNearest(doors, s_CollisionSummaryNamed);
			CJsonValue doorList = CJsonValue::array();
			for (uint i = 0; i < doors.size(); ++i)
			{
				const CLine &l = edges[doors[i].second].first;
				doorList.push(CJsonValue::object()
				        .set("distance", round2(doors[i].first))
				        .set("from", pointJson(l.V0.x, l.V0.y))
				        .set("to", pointJson(l.V1.x, l.V1.y)));
			}
			if (!doors.empty())
				r.set("doors_nearest", doorList);
		}
		if (wantPrimitives)
		{
			r.set("obstacles", (uint)primsNear.size());
			keepNearest(primsNear, s_CollisionSummaryNamed);
			CJsonValue obstacles = CJsonValue::array();
			for (uint i = 0; i < primsNear.size(); ++i)
			{
				const NLPACS::UMovePrimitive *prim = prims[primsNear[i].second];
				obstacles.push(CJsonValue::object().set("distance", round2(primsNear[i].first)).set("pos", posJson(prim->getFinalPosition(prim->getFirstWorldImageV()))));
			}
			r.set("obstacles_nearest", obstacles);
		}
		if (wantEntities)
		{
			r.set("entities", (uint)entitiesNear.size());
			keepNearest(entitiesNear, s_CollisionSummaryNamed);
			CJsonValue list = CJsonValue::array();
			for (uint i = 0; i < entitiesNear.size(); ++i)
			{
				CEntityCL *e = EntitiesMngr.entity(entitiesNear[i].second);
				list.push(CJsonValue::object().set("slot", entitiesNear[i].second).set("name", e->getDisplayName()).set("distance", round2(entitiesNear[i].first)));
			}
			r.set("entities_nearest", list);
		}
		call.reply(r);
		return;
	}

	// the nearest edges of each kind, the nearest primitives and entities
	uint omittedEdges[6] = { 0, 0, 0, 0, 0, 0 };
	for (uint t = 0; t < 6; ++t)
		omittedEdges[t] = keepNearest(edgesOfKind[t], maxEdges);
	uint omittedPrimitives = keepNearest(primsNear, maxOthers);
	uint omittedEntities = keepNearest(entitiesNear, maxOthers);

	uint counts[6] = { 0, 0, 0, 0, 0, 0 };
	std::string paths[6];
	CJsonValue lines = CJsonValue::array();
	uint heightsKnown = 0, heightsUnknown = 0;
	for (uint t = 0; t < 6; ++t)
	{
		for (uint k = 0; k < edgesOfKind[t].size(); ++k)
		{
			const CLine &l = edges[edgesOfKind[t][k].second].first;
			++counts[t];
			// SVG has y down: north is up in the picture
			if (asSvg)
			{
				paths[t] += toString("M%.2f %.2fL%.2f %.2f", l.V0.x, -l.V0.y, l.V1.x, -l.V1.y);
				paths[t] += ' ';
			}
			// where the retriever has no ordered chains, both heights of a chain edge are the centre of the box; the
			// exterior mesh edges and the doors always have their own
			bool known = t >= 4 || !(fabs(l.V0.z - centre.z) < 0.001 && fabs(l.V1.z - centre.z) < 0.001);
			if (known)
				++heightsKnown;
			else
				++heightsUnknown;
			if (!asSvg)
			{
				CJsonValue o = CJsonValue::object();
				o.set("type", s_EdgeNames[t]);
				o.set("from", pointJson(l.V0.x, l.V0.y));
				o.set("to", pointJson(l.V1.x, l.V1.y));
				if (known)
				{
					CJsonValue z = CJsonValue::array();
					z.push(CJsonValue(round2(l.V0.z)));
					z.push(CJsonValue(round2(l.V1.z)));
					o.set("z", z);
				}
				lines.push(o);
			}
		}
	}

	std::string shapes;
	CJsonValue primitives = CJsonValue::array();
	for (uint k = 0; k < primsNear.size(); ++k)
	{
		const NLPACS::UMovePrimitive *prim = prims[primsNear[k].second];
		uint8 wi = prim->getFirstWorldImageV();
		CVectorD p = prim->getFinalPosition(wi);
		const char *kind = !prim->isCollisionable() ? "trigger" : (prim->getReactionType() == NLPACS::UMovePrimitive::DoNothing ? "static" : "moving");
		const char *color = !prim->isCollisionable() ? "#bbb" : (prim->getReactionType() == NLPACS::UMovePrimitive::DoNothing ? "#d22" : "#cc0");
		CJsonValue o = CJsonValue::object();
		o.set("kind", kind);
		o.set("pos", posJson(p));
		// what a planned path goes around (the move container's test, the heights aside)
		if (self != nullptr && prim->getReactionType() == NLPACS::UMovePrimitive::DoNothing && prim->isCollisionable())
			o.set("stops_character", stopsCharacter(self, prim));
		if (prim->getPrimitiveType() == NLPACS::UMovePrimitive::_2DOrientedBox)
		{
			float width, depth;
			prim->getSize(width, depth);
			double angle = prim->getOrientation(wi);
			o.set("box", CJsonValue::object().set("width", round2(width)).set("depth", round2(depth)).set("angle", degrees(angle)));
			shapes += toString("<rect x='%.2f' y='%.2f' width='%.2f' height='%.2f' transform='rotate(%.1f %.2f %.2f)' fill='none' stroke='%s' stroke-width='0.1'/>", p.x - width / 2,
			    -p.y - depth / 2, width, depth, -angle * 180.0 / s_Pi, p.x, -p.y, color);
		}
		else
		{
			o.set("radius", round2(prim->getRadius()));
			shapes += toString("<circle cx='%.2f' cy='%.2f' r='%.2f' fill='none' stroke='%s' stroke-width='0.1'/>", p.x, -p.y, prim->getRadius(), color);
		}
		primitives.push(o);
	}

	CJsonValue entities = CJsonValue::array();
	for (uint k = 0; k < entitiesNear.size(); ++k)
	{
		uint i = entitiesNear[k].second;
		CEntityCL *e = EntitiesMngr.entity(i);
		std::string name = e->getDisplayName();
		// a name is text of the picture: its markup characters are escaped
		std::string label = name.empty() ? toString("#%u", i) : name;
		std::string escaped;
		for (uint c = 0; c < label.size(); ++c)
		{
			char ch = label[c];
			escaped += ch == '<' ? std::string("&lt;") : ch == '>' ? std::string("&gt;")
			    : ch == '&'                                        ? std::string("&amp;")
			    : ch == '\''                                       ? std::string("&apos;")
			                                                       : std::string(1, ch);
		}
		shapes += toString("<circle cx='%.2f' cy='%.2f' r='0.4' fill='#06c'/><text x='%.2f' y='%.2f' font-size='%.2f' fill='#036'>", e->pos().x, -e->pos().y, e->pos().x + 0.6, -e->pos().y,
		    radius / 40.0);
		shapes += escaped + "</text>";
		CJsonValue o = CJsonValue::object().set("slot", i);
		if (hasDataset(e))
			o.set("dataset", (uint32)e->dataSetId());
		entities.push(o.set("name", name).set("type", typeName(e)).set("pos", posJson(e->pos())));
	}

	// the character as a triangle along its heading
	CVectorD selfPos = UserEntity->pos();
	double yaw = UserEntity->frontYaw();
	shapes += toString("<path d='M%.2f %.2fL%.2f %.2fL%.2f %.2fZ' fill='#000'/>", selfPos.x + cos(yaw) * 1.2, -(selfPos.y + sin(yaw) * 1.2), selfPos.x + cos(yaw + 2.5) * 0.7,
	    -(selfPos.y + sin(yaw + 2.5) * 0.7), selfPos.x + cos(yaw - 2.5) * 0.7, -(selfPos.y + sin(yaw - 2.5) * 0.7));

	// the edges given, by the types there are
	CJsonValue countJson = CJsonValue::object();
	for (uint t = 0; t < 6; ++t)
		if (counts[t] > 0)
			countJson.set(s_EdgeNames[t], counts[t]);
	r.set("edges", countJson);
	if (!asSvg)
		r.set("heights", toString("%u lines with real heights, %u without (no ordered chains loaded there)", heightsKnown, heightsUnknown));
	if (lists)
	{
		r.set("primitives", primitives);
		r.set("entities", entities);
	}
	CJsonValue omittedKinds = CJsonValue::object();
	for (uint t = 0; t < 6; ++t)
		if (omittedEdges[t] > 0)
			omittedKinds.set(s_EdgeNames[t], omittedEdges[t]);
	bool truncated = omittedKinds.size() > 0 || omittedPrimitives > 0 || omittedEntities > 0;
	if (truncated)
	{
		// the farthest were left out: a smaller radius, a centre, layers or types, or max give the rest
		r.set("truncated", true);
		CJsonValue omitted = CJsonValue::object();
		if (omittedKinds.size() > 0)
			omitted.set("edges", omittedKinds);
		if (omittedPrimitives > 0)
			omitted.set("primitives", omittedPrimitives);
		if (omittedEntities > 0)
			omitted.set("entities", omittedEntities);
		omitted.set("max_edges_per_kind", maxEdges);
		omitted.set("max_others", maxOthers);
		r.set("omitted", omitted);
	}
	if (!asSvg)
	{
		r.set("lines", lines);
		call.reply(r);
		return;
	}
	std::string svg = toString("<svg xmlns='http://www.w3.org/2000/svg' viewBox='%.2f %.2f %.2f %.2f'>", centre.x - radius, -centre.y - radius, radius * 2, radius * 2);
	svg += "<!-- world metres, x east, north up (y is negated); ";
	for (uint t = 0; t < 6; ++t)
		svg += toString("%s %s%s", s_EdgeNames[t], s_EdgeColors[t], t < 5 ? ", " : "");
	svg += " -->";
	for (uint t = 0; t < 6; ++t)
		if (!paths[t].empty())
		{
			// the path data is long: it does not go through a format, which caps what it writes
			svg += toString("<path class='%s' stroke='%s' stroke-width='%.2f' fill='none' d='", s_EdgeNames[t], s_EdgeColors[t], radius / 300.0);
			svg += paths[t];
			svg += "'/>";
		}
	svg += shapes;
	svg += "</svg>";
	r.set("svg", call.attach("image/svg+xml", svg));
	call.reply(r);
}

// *** the landmarks of the map ***
//
// A continent has its own landmarks, the named places of its map (CContinent::ContLandMarks, from the game's data), and
// the user's (CContinent::UserLandMarks), which the game saves for the character, all continents in one file, each time
// one is made, removed or renamed. The map window's map has a flag (a button) for each user landmark of the continent it
// shows, kept in the order of the continent's list: while it shows the character's continent, a landmark is changed
// through it, as its menu and name box do; else the list is changed and saved alone, and the map makes the flags from it
// when it shows that continent. The map's methods do not say whether their save worked; the direct save does.

// the types of the user landmarks, as CUserLandMark::EUserLandMarkType numbers them
const char *const s_UserLandMarkTypes[] = { "misc", "tribe", "bandit", "citizen", "fauna", "fauna_excel", "fauna_sup", "forage", "forage_excel", "forage_sup", "sap",
	"amber", "node", "fiber", "bark", "seed", "shell", "resin", "wood", "oil", "mission", "food", "construction", "goo", "insect", "kitin", "nocive", "preservative",
	"passage", "teleporter" };
nlctassert(sizeof(s_UserLandMarkTypes) / sizeof(s_UserLandMarkTypes[0]) == CUserLandMark::UserLandMarkTypeCount);
// the types of the continent's landmarks, as CContLandMark::TContLMType numbers them
const char *const s_ContLandMarkTypes[] = { "capital", "village", "outpost", "stable", "region", "place", "street", "unknown" };
nlctassert(sizeof(s_ContLandMarkTypes) / sizeof(s_ContLandMarkTypes[0]) == CContLandMark::Unknown + 1);
// the most characters of a title, as the map's name box takes them
const uint s_LandMarkTitleMax = 255;

/// The names of the user landmark types, joined by separator: "|" for a choice of the schemas
std::string userLandMarkTypeList(const char *separator)
{
	std::string list;
	for (uint t = 0; t < CUserLandMark::UserLandMarkTypeCount; ++t)
	{
		if (t > 0)
			list += separator;
		list += s_UserLandMarkTypes[t];
	}
	return list;
}

const char *userLandMarkTypeName(uint8 type)
{
	return type < CUserLandMark::UserLandMarkTypeCount ? s_UserLandMarkTypes[type] : "unknown";
}

const char *contLandMarkTypeName(CContLandMark::TContLMType type)
{
	return (uint)type <= (uint)CContLandMark::Unknown ? s_ContLandMarkTypes[type] : "unknown";
}

/// The title of a landmark of the continent as the map shows it: a stable has the word for one
std::string contLandMarkTitle(const CContLandMark &lm)
{
	if (lm.Type == CContLandMark::Stable)
		return CI18N::get("uiStable");
	return STRING_MANAGER::CStringManagerClient::getPlaceLocalizedName(lm.TitleTextID);
}

double flatDistance2f(const CVectorD &a, const CVector2f &b)
{
	return (CVectorD(a.x, a.y, 0) - CVectorD(b.x, b.y, 0)).norm();
}

CJsonValue userLandMarkJson(uint index, const CUserLandMark &lm)
{
	CJsonValue o = CJsonValue::object();
	o.set("index", index);
	o.set("title", lm.Title.toUtf8());
	o.set("type", userLandMarkTypeName(lm.Type));
	o.set("x", round2(lm.Pos.x));
	o.set("y", round2(lm.Pos.y));
	return o;
}

/// The continent the character is on, whose landmarks the map methods read and change; null with the call failed
CContinent *landMarkContinent(CCtrlCall &call)
{
	if (!requireInGame(call))
		return nullptr;
	CContinent *cont = ContinentMngr.cur();
	if (cont == nullptr)
		call.fail("no continent is loaded");
	return cont;
}

/// The map window's map while it shows the continent, else null (another continent, the world, the map window's map
/// missing)
CGroupMap *mapShowing(const CContinent *cont)
{
	CGroupMap *map = dynamic_cast<CGroupMap *>(findElement("ui:interface:map:content:map_content:actual_map"));
	if (map == nullptr || map->isInDeathMode() || map->getCurMap() == nullptr || map->getCurMap()->Name == "world")
		return nullptr;
	// as the map finds its continent (CGroupMap::setMap)
	return ContinentMngr.get(map->getCurMap()->ContinentName) == cont ? map : nullptr;
}

/** Whether the user landmarks of the character's continent may be changed; false with the call failed. Not in a Ring
 * session: the game does not write the file there while its list stays in memory, the far TP back merges the file into
 * that list without clearing it, and the next save on the mainland writes what was made in the session under the Ring's
 * continent, where no map shows it. With shown, also not on a continent that no map of the world sheet shows (the
 * interiors, the Ring's continents, the test rooms), where no map would ever show a landmark; a removal is left to
 * clear one made there.
 */
bool requireLandMarkChange(CCtrlCall &call, bool shown)
{
	if (ClientCfg.R2EDEnabled)
	{
		call.fail("the map methods change no user landmarks in a Ring session: the game does not save them there, and one made there would stay in memory "
		          "and be saved later under the Ring's continent, where no map shows it");
		return false;
	}
	if (!shown)
		return true;
	const std::string &name = ContinentMngr.getCurrentContinentSelectName();
	// as the selection of a continent finds its map (CContinentManager::select)
	const CWorldSheet *world = dynamic_cast<const CWorldSheet *>(SheetMngr.get(CSheetId("ryzom.world")));
	for (uint i = 0; world != nullptr && i < world->Maps.size(); ++i)
		if (world->Maps[i].ContinentName == name)
			return true;
	call.fail(toString("the continent %s has no map in the world sheet (ryzom.world): no map would show a user landmark there, so the map methods make "
	                   "and rename none",
	    name.c_str()));
	return false;
}

/// Where the game saves the user landmarks, into an answer. saved: whether the save of a change worked, as the direct
/// save says it; null for a change the map window's map made, as the map's methods do not report a failed write (the
/// client's log does), and for no change.
void landMarkFile(CJsonValue &r, const bool *saved)
{
	r.set("file", CInterfaceManager::getInstance()->getSaveFileName("landmarks", "xml"));
	if (ClientCfg.R2EDEnabled)
		r.set("saved", "not during a Ring session: the game writes the file on the mainland, where the map methods change user landmarks");
	else if (saved != nullptr && !*saved)
		r.set("save_failed", "the game could not write the file (the client's log says why): the change is in memory, and the next save that works writes it");
}

/// The flag of a user landmark on the map, into an answer, when the map window's map shows the continent
void landMarkFlag(CJsonValue &r, const CContinent *cont, uint index)
{
	CGroupMap *map = mapShowing(cont);
	CCtrlButton *flag = map != nullptr && index < cont->UserLandMarks.size() ? map->getLandmarkCtrl("user", index) : nullptr;
	if (flag != nullptr)
		r.set("flag", flag->getId());
	else
		r.set("flag", "none now: the map window's map shows another map, and puts the flag on when it shows this continent");
}

/** Whether the load of the saved landmarks takes two places for one, and keeps the first: it reads them as the save
 * writes them, to a hundredth of a metre, and drops one less than a hundredth from one before it, along both axes
 * (CContinentManager::writeTo, readFrom)
 */
bool samePlace(const CVector2f &a, const CVector2f &b)
{
	float ax = 0, ay = 0, bx = 0, by = 0;
	fromString(toString("%.2f", a.x), ax);
	fromString(toString("%.2f", a.y), ay);
	fromString(toString("%.2f", b.x), bx);
	fromString(toString("%.2f", b.y), by);
	uint xdiff = (uint)(fabs(ax - bx) * 100.f);
	uint ydiff = (uint)(fabs(ay - by) * 100.f);
	return xdiff == 0 && ydiff == 0;
}

/** The code points of text in strict UTF-8; false at bytes that are not UTF-8: a continuation byte without its lead, a
 * sequence cut short, a form longer than needed, a surrogate, a point beyond U+10FFFF. (The JSON parser passes the bytes
 * of a string as they come, and ucstring::makeFromUtf8 would turn bad ones into U+FFFD without a word.)
 */
bool decodeUtf8(const std::string &text, std::vector<uint32> &points)
{
	points.clear();
	uint i = 0;
	while (i < text.size())
	{
		uint8 c = (uint8)text[i];
		uint32 point;
		uint more;
		uint32 least;
		if (c < 0x80)
		{
			point = c;
			more = 0;
			least = 0;
		}
		else if ((c & 0xe0) == 0xc0)
		{
			point = c & 0x1f;
			more = 1;
			least = 0x80;
		}
		else if ((c & 0xf0) == 0xe0)
		{
			point = c & 0x0f;
			more = 2;
			least = 0x800;
		}
		else if ((c & 0xf8) == 0xf0)
		{
			point = c & 0x07;
			more = 3;
			least = 0x10000;
		}
		else
		{
			return false;
		}
		if (more > text.size() - i - 1)
			return false;
		for (uint k = 1; k <= more; ++k)
		{
			uint8 next = (uint8)text[i + k];
			if ((next & 0xc0) != 0x80)
				return false;
			point = (point << 6) | (next & 0x3f);
		}
		if (point < least || point > 0x10ffff || (point >= 0xd800 && point <= 0xdfff))
			return false;
		points.push_back(point);
		i += more + 1;
	}
	return true;
}

/// The title argument name as the map's name box takes a title, and as the landmarks file can hold it: one line of 1 to
/// 255 characters of UTF-8, without control characters nor U+FFFE and U+FFFF, which XML 1.0 does not allow; false with
/// the call failed
bool readLandMarkTitle(CCtrlCall &call, const char *name, std::string &title)
{
	const CJsonValue &arg = call.getArgs().get(name);
	if (!arg.isString())
	{
		call.fail(toString("%s is a text", name));
		return false;
	}
	title = arg.getString();
	std::vector<uint32> points;
	if (!decodeUtf8(title, points))
	{
		call.fail(toString("%s is not valid UTF-8", name));
		return false;
	}
	for (uint i = 0; i < points.size(); ++i)
	{
		if (points[i] < 0x20 || points[i] == 0x7f)
		{
			call.fail(toString("%s is one line of text without control characters, as the map's name box takes it", name));
			return false;
		}
		if (points[i] == 0xfffe || points[i] == 0xffff)
		{
			call.fail(toString("%s has U+%04X, which is not a character: the landmarks file (XML 1.0) cannot hold it", name, points[i]));
			return false;
		}
	}
	if (points.empty() || points.size() > s_LandMarkTitleMax)
	{
		call.fail(toString("%s has 1 to %u characters, as the map's name box takes it", name, s_LandMarkTitleMax));
		return false;
	}
	return true;
}

/// The user landmark type argument name into type: absent leaves it; false with the call failed for a name that is
/// not a type
bool readUserLandMarkType(CCtrlCall &call, const char *name, uint8 &type)
{
	const CJsonValue &arg = call.getArgs().get(name);
	if (arg.isNull())
		return true;
	for (uint t = 0; t < CUserLandMark::UserLandMarkTypeCount; ++t)
		if (arg.getString() == s_UserLandMarkTypes[t])
		{
			type = (uint8)t;
			return true;
		}
	call.fail(toString("%s is one of %s", name, userLandMarkTypeList(", ").c_str()));
	return false;
}

/** The user landmark of the continent that index, title or x and y name; when several are given, they must name the same
 * one. A title names the landmark of that title, the case aside, when it is the only one; x and y the nearest within
 * the within argument (1 m by default). False with the call failed.
 */
bool findUserLandMark(CCtrlCall &call, const CContinent *cont, uint &index)
{
	const CJsonValue &args = call.getArgs();
	const std::vector<CUserLandMark> &lms = cont->UserLandMarks;
	if (lms.empty())
	{
		call.fail("the continent has no user landmarks");
		return false;
	}
	bool found = false;
	// the landmark one selector named, and which
	std::string by;
	if (!args.get("index").isNull())
	{
		sint64 i = args.get("index").getInt(-1);
		if (!args.get("index").isNumber() || i < 0 || i >= (sint64)lms.size())
		{
			call.fail(toString("index is from 0 to %u: the continent has %u user landmarks (map.landmarks lists them)", (uint)lms.size() - 1, (uint)lms.size()));
			return false;
		}
		index = (uint)i;
		found = true;
		by = "index";
	}
	if (!args.get("title").isNull())
	{
		const std::string title = toLower(args.get("title").getString());
		std::vector<uint> matches;
		for (uint i = 0; i < lms.size(); ++i)
			if (toLower(lms[i].Title.toUtf8()) == title)
				matches.push_back(i);
		if (matches.empty())
		{
			call.fail(toString("no user landmark of the continent is titled '%s' (map.landmarks lists them)", args.get("title").getString().c_str()));
			return false;
		}
		if (matches.size() > 1)
		{
			std::string list;
			for (uint i = 0; i < matches.size(); ++i)
				list += toString("%s%u", i > 0 ? ", " : "", matches[i]);
			call.fail(toString("%u user landmarks are titled '%s' (indexes %s): give index, or x and y, instead", (uint)matches.size(), args.get("title").getString().c_str(),
			    list.c_str()));
			return false;
		}
		if (found && matches[0] != index)
		{
			call.fail(toString("the landmark titled '%s' is index %u, while %s names index %u", args.get("title").getString().c_str(), matches[0], by.c_str(), index));
			return false;
		}
		index = matches[0];
		found = true;
		by = "title";
	}
	bool hasPoint = !args.get("x").isNull() || !args.get("y").isNull();
	if (!hasPoint && !args.get("within").isNull())
	{
		call.fail("within goes with x and y: how far from that point the landmark may be");
		return false;
	}
	if (hasPoint)
	{
		double x = 0, y = 0, within = 1.0;
		if (!readPoint(call, args, x, y) || !readNumber(call, args, "within", s_MaxCoordinate, within))
			return false;
		if (within < 0)
		{
			call.fail("within is from 0 metres");
			return false;
		}
		sint nearest = -1;
		double nearestDistance = 0;
		for (uint i = 0; i < lms.size(); ++i)
		{
			double d = flatDistance2f(CVectorD(x, y, 0), lms[i].Pos);
			if (nearest < 0 || d < nearestDistance)
			{
				nearest = (sint)i;
				nearestDistance = d;
			}
		}
		if (nearestDistance > within)
		{
			call.fail(toString("no user landmark within %g m of %.2f, %.2f: the nearest is index %d, '%s', %.2f m away", within, x, y, nearest,
			    lms[nearest].Title.toUtf8().c_str(), nearestDistance));
			return false;
		}
		if (found && (uint)nearest != index)
		{
			call.fail(toString("the landmark nearest %.2f, %.2f is index %d, while %s names index %u", x, y, nearest, by.c_str(), index));
			return false;
		}
		index = (uint)nearest;
		found = true;
	}
	if (!found)
		call.fail("index, title, or x and y name the user landmark (map.landmarks lists them)");
	return found;
}

void methodLandMarks(CCtrlCall &call)
{
	CContinent *cont = landMarkContinent(call);
	if (cont == nullptr)
		return;
	const CJsonValue &args = call.getArgs();
	CVectorD centre = UserEntity->pos();
	if (!args.get("x").isNull() || !args.get("y").isNull())
	{
		double x = 0, y = 0;
		if (!readPoint(call, args, x, y))
			return;
		centre = CVectorD(x, y, 0);
	}
	bool hasRadius = !args.get("radius").isNull();
	double radius = 0;
	if (!readNumber(call, args, "radius", s_MaxCoordinate, radius))
		return;
	if (hasRadius && radius < 0)
	{
		call.fail("radius is from 0 metres");
		return;
	}
	const std::string contains = toLower(args.get("contains").getString());
	const std::string type = args.get("type").getString();
	if (!type.empty())
	{
		bool known = false;
		for (uint t = 0; t < CUserLandMark::UserLandMarkTypeCount; ++t)
			known = known || type == s_UserLandMarkTypes[t];
		for (uint t = 0; t < (uint)CContLandMark::Unknown; ++t)
			known = known || type == s_ContLandMarkTypes[t];
		if (!known)
		{
			call.fail(toString("type is a type of the continent's landmarks (capital, village, outpost, stable, region, place, street) or of the user's (%s)",
			    userLandMarkTypeList(", ").c_str()));
			return;
		}
	}
	const std::string which = args.get("which").getString("all");
	uint max = (uint)std::max((sint64)1, std::min((sint64)1000, args.get("max").getInt(100)));
	// distance and index
	typedef std::pair<double, uint> TFound;
	CJsonValue r = CJsonValue::object();
	r.set("continent", ContinentMngr.getCurrentContinentSelectName());
	r.set("centre", CJsonValue::object().set("x", round2(centre.x)).set("y", round2(centre.y)));
	if (which != "user")
	{
		std::vector<TFound> found;
		std::vector<std::string> titles(cont->ContLandMarks.size());
		for (uint i = 0; i < cont->ContLandMarks.size(); ++i)
		{
			const CContLandMark &lm = cont->ContLandMarks[i];
			double distance = flatDistance2f(centre, lm.Pos);
			if ((hasRadius && distance > radius) || (!type.empty() && type != contLandMarkTypeName(lm.Type)))
				continue;
			titles[i] = contLandMarkTitle(lm);
			if (!contains.empty() && toLower(titles[i]).find(contains) == std::string::npos)
				continue;
			found.push_back(TFound(distance, i));
		}
		std::sort(found.begin(), found.end());
		CJsonValue list = CJsonValue::array();
		for (uint i = 0; i < found.size() && i < max; ++i)
		{
			const CContLandMark &lm = cont->ContLandMarks[found[i].second];
			CJsonValue o = CJsonValue::object();
			o.set("title", titles[found[i].second]);
			o.set("type", contLandMarkTypeName(lm.Type));
			if (!lm.TitleTextID.empty())
				o.set("id", lm.TitleTextID);
			o.set("x", round2(lm.Pos.x));
			o.set("y", round2(lm.Pos.y));
			o.set("distance", round2(found[i].first));
			list.push(o);
		}
		r.set("continent_landmarks", list);
		r.set("continent_count", (uint32)found.size());
		r.set("continent_truncated", found.size() > max);
	}
	if (which != "continent")
	{
		std::vector<TFound> found;
		for (uint i = 0; i < cont->UserLandMarks.size(); ++i)
		{
			const CUserLandMark &lm = cont->UserLandMarks[i];
			double distance = flatDistance2f(centre, lm.Pos);
			if ((hasRadius && distance > radius) || (!type.empty() && type != userLandMarkTypeName(lm.Type)))
				continue;
			if (!contains.empty() && toLower(lm.Title.toUtf8()).find(contains) == std::string::npos)
				continue;
			found.push_back(TFound(distance, i));
		}
		std::sort(found.begin(), found.end());
		CJsonValue list = CJsonValue::array();
		for (uint i = 0; i < found.size() && i < max; ++i)
			list.push(userLandMarkJson(found[i].second, cont->UserLandMarks[found[i].second]).set("distance", round2(found[i].first)));
		r.set("user_landmarks", list);
		r.set("user_count", (uint32)found.size());
		r.set("user_truncated", found.size() > max);
		r.set("user_total", (uint32)cont->UserLandMarks.size());
		landMarkFile(r, nullptr);
	}
	call.reply(r);
}

void methodAddLandMark(CCtrlCall &call)
{
	CContinent *cont = landMarkContinent(call);
	if (cont == nullptr || !requireLandMarkChange(call, true))
		return;
	double x = 0, y = 0;
	std::string title;
	uint8 type = CUserLandMark::Misc;
	if (!readPoint(call, call.getArgs(), x, y) || !readLandMarkTitle(call, "title", title) || !readUserLandMarkType(call, "type", type))
		return;
	// the place as the save keeps it, to a hundredth of a metre; through the map window's map, the landmark gets the
	// place the map gives back for that point of the map (CGroupMap::addUserLandMark)
	CVector2f pos((float)round2(x), (float)round2(y));
	CGroupMap *map = mapShowing(cont);
	CVector2f mapPos;
	if (map != nullptr)
	{
		map->worldToMap(mapPos, pos);
		map->mapToWorld(pos, mapPos);
	}
	for (uint i = 0; i < cont->UserLandMarks.size(); ++i)
		if (samePlace(cont->UserLandMarks[i].Pos, pos))
		{
			call.fail(toString("user landmark %u, '%s', is at that place: the game keeps one landmark at a place (its load drops the others); rename that one, or give "
			                   "another place",
			    i, cont->UserLandMarks[i].Title.toUtf8().c_str()));
			return;
		}
	const ucstring ucTitle = ucstring::makeFromUtf8(title);
	bool saved = true;
	if (map != nullptr)
	{
		// as the map's name box ends (validate_user_landmark_name): the landmark at a point of the map, its flag, and the
		// save, which does not say whether it worked
		map->addUserLandMark(mapPos, ucTitle, (CUserLandMark::EUserLandMarkType)type);
		map->invalidateCoords();
	}
	else
	{
		CUserLandMark lm;
		lm.Pos = pos;
		lm.Title = ucTitle;
		lm.Type = type;
		cont->UserLandMarks.push_back(lm);
		saved = CInterfaceManager::getInstance()->saveLandmarks();
	}
	uint index = (uint)cont->UserLandMarks.size() - 1;
	CJsonValue r = CJsonValue::object();
	r.set("continent", ContinentMngr.getCurrentContinentSelectName());
	r.set("added", userLandMarkJson(index, cont->UserLandMarks[index]));
	r.set("user_total", (uint32)cont->UserLandMarks.size());
	landMarkFlag(r, cont, index);
	landMarkFile(r, map != nullptr ? nullptr : &saved);
	call.reply(r);
}

void methodRemoveLandMark(CCtrlCall &call)
{
	CContinent *cont = landMarkContinent(call);
	uint index = 0;
	if (cont == nullptr || !requireLandMarkChange(call, false) || !findUserLandMark(call, cont, index))
		return;
	const CUserLandMark removed = cont->UserLandMarks[index];
	const uint count = (uint)cont->UserLandMarks.size();
	CGroupMap *map = mapShowing(cont);
	bool saved = true;
	if (map != nullptr)
	{
		CCtrlButton *flag = map->getLandmarkCtrl("user", index);
		if (flag == nullptr)
		{
			call.fail(toString("the map window's map has no flag for user landmark %u, while it shows its continent: nothing was removed", index));
			return;
		}
		// the map's delete: the flag, the landmark and the save, which does not say whether it worked, and the name box
		// closed, which may be renaming it
		CAHManager::getInstance()->runActionHandler("remove_user_landmark", flag, std::string());
	}
	else
	{
		cont->UserLandMarks.erase(cont->UserLandMarks.begin() + index);
		saved = CInterfaceManager::getInstance()->saveLandmarks();
	}
	if (cont->UserLandMarks.size() != count - 1)
	{
		call.fail(toString("the map's delete did not remove user landmark %u", index));
		return;
	}
	CJsonValue r = CJsonValue::object();
	r.set("continent", ContinentMngr.getCurrentContinentSelectName());
	r.set("removed", userLandMarkJson(index, removed));
	r.set("user_total", (uint32)cont->UserLandMarks.size());
	if (index < cont->UserLandMarks.size())
		r.set("note", toString("the user landmarks after it moved down by one: index %u is now '%s'", index, cont->UserLandMarks[index].Title.toUtf8().c_str()));
	landMarkFile(r, map != nullptr ? nullptr : &saved);
	call.reply(r);
}

void methodRenameLandMark(CCtrlCall &call)
{
	CContinent *cont = landMarkContinent(call);
	uint index = 0;
	if (cont == nullptr || !requireLandMarkChange(call, true) || !findUserLandMark(call, cont, index))
		return;
	const CJsonValue &args = call.getArgs();
	if (args.get("new_title").isNull() && args.get("new_type").isNull())
	{
		call.fail("new_title, new_type or both say what changes");
		return;
	}
	const CUserLandMark before = cont->UserLandMarks[index];
	std::string title = before.Title.toUtf8();
	uint8 type = before.Type;
	if ((!args.get("new_title").isNull() && !readLandMarkTitle(call, "new_title", title)) || !readUserLandMarkType(call, "new_type", type))
		return;
	const ucstring ucTitle = ucstring::makeFromUtf8(title);
	CGroupMap *map = mapShowing(cont);
	bool saved = true;
	if (map != nullptr)
	{
		CCtrlButton *flag = map->getLandmarkCtrl("user", index);
		if (flag == nullptr)
		{
			call.fail(toString("the map window's map has no flag for user landmark %u, while it shows its continent: nothing was renamed", index));
			return;
		}
		// as the map's name box ends on a rename: the landmark, its flag's colour and tooltip, and the save, which does not
		// say whether it worked
		map->updateUserLandMark(flag, ucTitle, (CUserLandMark::EUserLandMarkType)type);
	}
	else
	{
		cont->UserLandMarks[index].Title = ucTitle;
		cont->UserLandMarks[index].Type = type;
		saved = CInterfaceManager::getInstance()->saveLandmarks();
	}
	CJsonValue r = CJsonValue::object();
	r.set("continent", ContinentMngr.getCurrentContinentSelectName());
	r.set("renamed", userLandMarkJson(index, cont->UserLandMarks[index]));
	r.set("before", userLandMarkJson(index, before));
	landMarkFlag(r, cont, index);
	landMarkFile(r, map != nullptr ? nullptr : &saved);
	call.reply(r);
}

} // anonymous namespace

std::string worldAttention()
{
	// as requireInGame: out of the game, in a far TP or a loading in the game, the entities are not to be read
	if (UserEntity == nullptr || !FarTP.isIngame() || FarTP.isFarTPInProgress() || !isInterfaceAvailable())
	{
		forgetTarget();
		return std::string();
	}
	std::string text;
	// dead counts the death in water too (CCharacterCL::isDead)
	if (UserEntity->isDead())
		text = "the character is dead";
	// what the target offers, once after a change and while it is a corpse
	CLFECOMMON::TCLEntityId target = UserEntity->selection();
	const std::string offers = targetAttention(target);
	// a dead target stays selected, while a fight or a spell on it goes nowhere (one that leaves is unselected by
	// CUserEntity::slotRemoved; the gone case is only a guard)
	if (target != CLFECOMMON::INVALID_SLOT)
	{
		CEntityCL *t = EntitiesMngr.entity(target);
		std::string about;
		if (target == UserEntity->slot())
		{
			if (!offers.empty())
				about = "the target, the character itself, offers " + offers;
		}
		else if (t == nullptr)
			about = toString("the target (slot %u) is gone", (uint)target);
		else
		{
			const std::string name = t->getDisplayName().empty() ? toString("(slot %u)", (uint)target) : t->getDisplayName();
			if (t->isDead())
				about = "the target " + name + " is dead" + (offers.empty() ? std::string() : ": " + offers);
			else if (!offers.empty())
				about = "the target " + name + " offers " + offers;
		}
		if (!about.empty())
			text += (text.empty() ? "" : "; ") + about;
	}
	// what fights the character: a creature hitting it from behind is otherwise only seen in its hit points
	std::vector<uint> attackerSlots;
	listAttackers(attackerSlots);
	std::string attackers;
	uint attackerCount = (uint)attackerSlots.size();
	for (uint i = 0; i < attackerCount && i < 3; ++i)
	{
		CEntityCL *e = EntitiesMngr.entity(attackerSlots[i]);
		attackers += (attackers.empty() ? "" : ", ") + (e->getDisplayName().empty() ? std::string("?") : e->getDisplayName())
		    + (hasDataset(e) ? toString(" (slot %u, dataset %u)", attackerSlots[i], (uint32)e->dataSetId()) : toString(" (slot %u)", attackerSlots[i]));
	}
	if (attackerCount > 3)
		attackers += toString(" and %u more", attackerCount - 3);
	if (!attackers.empty())
		text += std::string(text.empty() ? "" : "; ") + "attacked by " + attackers;
	// the hit points when they matter: under attack, or below three quarters
	CCDBNodeLeaf *hp = NLGUI::CDBManager::getInstance()->getDbProp("UI:VARIABLES:USER:HP", false);
	CCDBNodeLeaf *hpMax = NLGUI::CDBManager::getInstance()->getDbProp("SERVER:CHARACTER_INFO:SCORES0:Max", false);
	if (hp != nullptr && hpMax != nullptr && hpMax->getValue32() > 0 && !UserEntity->isDead())
	{
		sint32 value = hp->getValue32(), maximum = hpMax->getValue32();
		if (attackerCount > 0 || value * 4 < maximum * 3)
			text += (text.empty() ? "" : "; ") + toString("HP %d/%d", value, maximum);
	}
	return text;
}

void worldAttentionSet()
{
	// the answers counted from now on carry what changed in the target's actions, when the attention names it
	if (s_TargetBriefPending && s_TargetBriefInText && !s_TargetBriefArmed && getEndpoint() != nullptr)
	{
		s_TargetBriefMark = getEndpoint()->getAnswerCount();
		s_TargetBriefArmed = true;
	}
}

void registerWorldMethods(CCtrlEndpoint &endpoint)
{
	// the world methods check their arguments against their schemas (newMethod); what the target's actions are, for
	// world.self and world.target
	static const char *const s_TargetActionsText = " The target's actions are what the game offers on it now, the lines its context menu shows for it (the game decides them from the target's and "
	                                               "the character's state: quarter or loot a corpse, attack, an NPC's trade, training, missions and mission options, a player's tell, exchange, "
	                                               "team invite, duel, follow, the orders of the character's own animals): each with id (the menu line), text (as the menu shows it), method and "
	                                               "args that run it (ah.run with the line's action handler; npc.choose for an NPC's talk lines and mission options, which waits for the server's "
	                                               "answer; chat.send for a tell, with a text to add), and grayed when the menu shows it but a click runs nothing now (an animal too far away). ah.run "
	                                               "is privileged: a client started without --ctrl-trusted refuses it, and marks those actions privileged (list_methods says what it refuses); "
	                                               "npc.choose and chat.send run on any client, and so does ui.click on the line while the game context menu is open (a right-click on the entity "
	                                               "opens it). The menu shows an NPC's talk lines within 8 m only (npc.options lists those farther away), and no quartering or loot while the "
	                                               "character fights or rides; quartering a corpse is for its killer's team, before the corpse goes. actions_synced false: the server had not "
	                                               "answered the selection, so an NPC's talk lines and mission options are not in yet; strings_arrived false: the server's text of a line (a "
	                                               "mission option) is on its way. The attention names the actions once after they change, and while the target is a corpse; each change is a "
	                                               "target event (get_events: the target, its actions, added and removed).";
	endpoint.addMethod(newMethod("world.self",
	    std::string("The character: name, slot, dataset id, position, heading, mode, continent, autowalk, and its target (as world.entities gives an entity) "
	                "with its actions. walking_to while the game runs the character to its target for an action that waits until it is there (an attack with "
	                "a melee weapon, a context menu line on an entity farther away): slot, dataset and name of the entity, action (attack, talk to, loot, trade "
	                "with...; absent for a plain walk, as a double click makes), by world.go_to for the client's move of a go_to to an entity; following while "
	                "the character follows its target (follow mode), with the same entity. Both hold the character to their target over the autowalk and turns: "
	                "a movement key, world.go_to, world.stop and a world.face that turns the character end them (a note says when the target is out of vision: "
	                "the character then stands still).")
	        + s_TargetActionsText,
	    CCtrlSchema(), true, methodSelf));
	// how the methods that act on an entity name it
	static const char *const s_EntityIds = " An entity is named by dataset (the id world.entities gives, which stays with the entity while it exists), by slot (which the client gives to "
	                                       "another entity once this one leaves the vision: a slot listed a while ago may hold another entity now; with dataset too, a slot that changed hands "
	                                       "is refused), or by name (the nearest living entity of that name, or a corpse too with dead true); a name given with a slot or a dataset must be "
	                                       "the entity's. A dataset id is a row of the shard's mirror, which goes to another entity some time after this one is gone: it "
	                                       "names an entity seen lately, not one from long ago. An entity without a dataset (one of the Ring editor) is named by slot. "
	                                       "Vision ends about 100 m away, and those in another building or room are not in it.";
	endpoint.addMethod(newMethod("world.entities",
	    "The entities in vision, nearest first: slot, dataset (the id that stays with the entity, where a slot is given to another entity once it leaves "
	    "the vision: world.target, world.go_to and world.face take it), name (name_arrived false while its string is on its way), type (player, npc, fauna, "
	    "forage_source), x, y, distance on the ground; mode only when not NORMAL (DEATH: a corpse), z only when the entity is more than 2 m above or below "
	    "the character; no dataset for an entity without one. details adds z, mode, sheet and heading to each. count is how many matched, truncated is there when max "
	    "left some out (the nearest are kept): near a herd or a town, type, contains or a smaller radius give the ones wanted.",
	    CCtrlSchema()
	        .number("radius", "Metres around the character (100 by default).")
	        .choice("type", "player|npc|fauna|forage_source|corpse|entity", "Only this type; corpse: the dead of any type (the other types list their dead too, "
	                                                                        "with mode DEATH).")
	        .str("contains", "Only names containing this.")
	        .integer("max", "At most this many, the nearest (50 by default, 1000 at most).")
	        .boolean("details", "Each entity with z, mode, sheet and heading."),
	    true, methodEntities));
	endpoint.addMethod(newMethod("world.target",
	    std::string("Targets an entity, as a click on it does: only one a player can select, not the character's mount. none clears the target. Answers with "
	                "the target as world.entities gives it, with its actions, once the server answered the selection and the texts of its lines "
	                "arrived (3 s at most).")
	        + s_EntityIds + s_TargetActionsText,
	    CCtrlSchema()
	        .integer("dataset", "The entity's dataset id.")
	        .integer("slot", "Or its slot.")
	        .str("name", "Or its name.")
	        .boolean("dead", "With name: a corpse counts too (to loot or quarter one); without, the nearest living one.")
	        .boolean("none", "Clear the target."),
	    false, methodTarget, pollTarget));
	endpoint.addMethod(newMethod("world.go_to",
	    std::string(
	        "Moves the character to a point (x, y, and z to pick a floor) or an entity, along a planned path: PACS's path search over the surfaces of the "
	        "collision (around walls and cliffs, up the stairs of a building to the floor of the target), its points joined by the moves the character's "
	        "cylinder really makes (which meet the walls of buildings and the static primitives: sacks, barrels, stalls), with a grid search where a straight "
	        "one is held up. The character turns toward each point and walks (the autowalk), and plans again when it gains on no point for 2 s or a plan "
	        "ends short of its end: 4 replans at most for the whole move, then blocked. It also plans again (obstacle_replans, 30 at most, apart from "
	        "those 4) when something that holds the character up stands on the next 25 m of its path where the plan did not know it: NPCs, creatures "
	        "and props come into vision about 100 m away (fewer in a crowded town) and the collision of a place with its loading, so a plan made far "
	        "away does not know those near its end. Only the collision loaded around the character (400 m) is known: a "
	        "target farther than 250 m is reached in legs, each ending at the place toward the target that the path search reaches (100 to 250 m ahead, up "
	        "to 60 degrees aside). To a point, the last leg goes straight to the point itself, and the move ends within distance of it on the ground (2 m "
	        "by default; a teleport pad or another small trigger wants 0.3); with z, on its level too. To an entity, the path goes while a straight move "
	        "does not reach the entity on its level, then the client's own move takes over: the entity becomes the target, as a click makes it, and the "
	        "move stops where the client puts the character for that entity (its size and the character's reach away: distance_to_stop), or within "
	        "range when given. path false walks in a straight line, sliding along what it meets, and to an entity uses only the client's move. The path "
	        "does not go around creatures: stop_near ends the move (creature near, with the creature) when a living creature the character can attack "
	        "comes within that many metres of the character or of the next 40 m of its way (the path's points, or the straight line), before a fight "
	        "starts; stop_near_names keeps it to the creatures whose names hold one of the names given (the interface shows neither a creature's level "
	        "nor whether it attacks on sight until it is targeted or attacks: the caller picks the kinds to keep away from, such as \"Gingo\" or "
	        "\"Growling\"), and the creatures already that near the character as the move begins do not end it (a move away from them). A long trip "
	        "outside the walls is safer in shorter go_to calls with stop_near. One move at a time: a second go_to or world.stop ends the first. The move is the character's movement, as a "
	        "player's movement key makes it: as it begins it ends a walk to the target pending from an action (an attack with a melee weapon, a context "
	        "menu line on an entity farther away: world.self's walking_to), whose action is dropped, and follow mode, which the game would move the "
	        "character by instead (ended in the answer says which).")
	        + s_EntityIds
	        + " The answer: result, pos, distance (on the ground), walked (the metres the character covered on the ground, in all; with elapsed_ms its speed: "
	          "about 6 m/s running), ended (what the move ended as it began: the walk to attack, talk to, loot... an entity, or following one), entity (slot, "
	          "dataset and name of the one moved to), heights (of the character and the "
	          "target, for another floor), attacker and creature (as world.entities gives them), and path when one was planned: search (surfaces: PACS found a way; "
	          "straight: it did not, or the move needed none; none: no collision data), complete (the plan reaches its end), why (what stopped it short), "
	          "held_by (for wedged), length (of the last plan, from where the character was when it was made: after a replan or a leg it is only the rest of the "
	          "way; walked, beside path, is what the character covered in all), replans, obstacle_replans, legs_before, leg_end; details adds its points (x, y, and z where the floor counts) and how it was "
	          "made. The result: arrived; another floor (the move ended at the target's place on the ground, more than 2 m below or above it: no way up or "
	          "down was found); wedged (the moves of the character's size reach no farther than a step or two around where it stands, as when a teleport put it inside a prop or a structure: held_by says what holds it); blocked (no progress for 3 s, "
	          "or for a path its replans used up); attacked (something started fighting the character); creature near (stop_near); the character died; timed out; interrupted (a key "
	          "or another action ended the move); target changed; teleported (by the server: a lift or a teleporter the character walked into, which may "
	          "move it only a few metres, to another floor, or a GM); the entity left the vision; replaced by another world.go_to; stopped by "
	          "world.stop. A dead character does not move: the call fails.",
	    CCtrlSchema()
	        .integer("dataset", "The entity's dataset id.")
	        .integer("slot", "Or its slot.")
	        .str("name", "Or its name.")
	        .boolean("dead", "With name: a corpse counts too; without, the nearest living one.")
	        .number("x", "Or a point: x in metres.")
	        .number("y", "And y.")
	        .number("z", "With a point: its height, which picks the floor where floors lie over each other and makes the move end on that level (world.entities "
	                     "gives an entity's z with details). Without, the point is taken on the character's level.")
	        .number("distance", "To a point: how near to stop on the ground (2 m by default, 0.2 at least). To an entity: how near its stop place a move that something "
	                            "holds up counts as there.")
	        .number("range", "To an entity: stop as soon as the character is within this many metres of it, centre to centre on the ground (a spell's range), before the "
	                         "client's stop place; the answer's distance is the one to compare with it. 0 or absent: the client's stop place.")
	        .number("timeout_seconds", "How long at most (60 by default, 600 at most).")
	        .boolean("path", "Plan a path around what is in the way (true, the default) or go straight (false).")
	        .boolean("stop_when_attacked", "End the move with attacked when an NPC, a creature or a hostile player starts fighting the character (true, the default); "
	                                       "those fighting it when the move began, while they go on fighting, and the entity the move goes to do not end it. false: walk on "
	                                       "regardless.")
	        .number("stop_near", "End the move with creature near when a living creature the character can attack comes within this many metres of "
	                             "the character or of the next 40 m of its way (0, the default: never; 100 at most).")
	        .strings("stop_near_names", "With stop_near: only creatures whose names hold one of these (case ignored), such as [\"Gingo\", \"Goari\"].")
	        .boolean("details", "The path in the answer with its points and how it was made (fine_grid_detours: the detours found on the finer grid, "
	                            "through passages narrower than the plan's first grid goes)."),
	    false, methodGoTo, pollGoTo, cancelGoTo));
	endpoint.addMethod(newMethod("world.stop",
	    "Stops a move and the autowalk, and ends a world.go_to under way (ended_go_to), a walk to the target pending from an action (whose action is dropped) "
	    "and follow mode (ended says which).",
	    CCtrlSchema(), false, methodStop));
	endpoint.addMethod(newMethod("world.face",
	    std::string("Turns the character toward an entity, a point (x, y) or a heading in degrees, and the camera with it unless keep_camera. The turn takes "
	                "duration_ms (300 by default, eased in and out as a player's mouse turns it; 0 for at once) and the call answers when it is done. Another "
	                "world.face or camera.set ends it (interrupted); so do the player's mouse or keys turning the character or the camera, a walk to the target "
	                "or follow mode turning the character toward it, and a teleport; during a world.go_to the character's heading is the move's (the camera "
	                "still turns). Turning the character ends a walk to the target pending from an action (whose action is dropped) and follow mode, as a "
	                "player's turn key does (ended says which). Fails when the character leaves the game during the turn.")
	        + s_EntityIds,
	    CCtrlSchema()
	        .integer("dataset", "The entity's dataset id.")
	        .integer("slot", "Or its slot.")
	        .str("name", "Or its name.")
	        .boolean("dead", "With name: a corpse counts too; without, the nearest living one.")
	        .number("x", "Or a point.")
	        .number("y", "Its y.")
	        .number("heading", "Or a heading, degrees counterclockwise from east.")
	        .boolean("keep_camera", "Leave the camera where it looks.")
	        .number("duration_ms", "How long the turn takes: 300 by default, 0 for at once (a picture taken right after), 10000 at most."),
	    false, methodFace, pollTurn));
	endpoint.addMethod(newMethod("camera.get", "The camera: heading, its offset from the character's heading, pitch, distance, first person, position.", CCtrlSchema(), true,
	    methodCameraGet));
	endpoint.addMethod(newMethod("camera.set",
	    "Sets the camera as the player moves it: pitch (degrees, up positive), distance (metres), offset from the character's heading (degrees), look_at {x, y} (turns the character, "
	    "which ends a walk to the target and follow mode as world.face does: ended), or reset "
	    "(behind the character, level: for a camera that started pitched up). The distance follows the mouse wheel's rules: the view from behind, from the shortest the configuration allows "
	    "to the longest the place allows, and refused inside a building that keeps the view from the eyes. The change takes duration_ms (300 by default, eased in and out; 0 for at once) "
	    "and the call answers when it is done. Another world.face or camera.set ends it (interrupted: the axes it does not change are put where they were going); so do the player's "
	    "mouse or keys, and a teleport. Fails when the character leaves the game during the change.",
	    CCtrlSchema()
	        .number("pitch", "Degrees, -90 to 90 (the client stops just short of either).")
	        .number("distance", "Metres.")
	        .number("offset", "Degrees from the character's heading.")
	        .object("look_at", "x, y: a point to look at.")
	        .boolean("reset", "Behind the character, level.")
	        .number("duration_ms", "How long the change takes: 300 by default, 0 for at once (a picture taken right after), 10000 at most."),
	    false, methodCameraSet, pollTurn));
	endpoint.addMethod(newMethod("world.collision",
	    "A top-down picture of the collision around the character, what Ctrl+Alt+O draws, as SVG in world metres (north up): walls (red), boundaries between walkable surfaces (green), "
	    "water edges (blue), exterior mesh edges (orange), doors (magenta), and retriever cell borders (gray) only when types asks for them, as they never hold a move up; move "
	    "primitives (static red, moving yellow, triggers gray); entities with names; the character as a triangle along its heading. Only the retrievers loaded around the centre "
	    "are covered (the streamed zones, not the whole radius far from the character); exterior mesh edges and doors come for a whole retriever and are cut to the square here. "
	    "layers and types filter it. format json gives the lines with their heights where known instead of the picture, and the primitives (a static one says whether it stops "
	    "the character, as the move container tests two primitives) and the entities (slot, dataset, name, type, position) as lists, which details adds to the picture too. "
	    "The nearest to the centre come first and the farthest are left out: by default 100 edges of each kind with svg, 40 with json, and 40 primitives and 40 entities; "
	    "truncated and omitted (by kind) say what was left out, and max sets the bound. format summary gives no lines but what is near: the edges in the square counted by "
	    "kind, open (how far the ground is open from the centre to the north, north-east, east... up to the first wall or exterior mesh edge at the centre's level, within 3 m "
	    "of its height; null: none within the radius), the nearest walls and exterior mesh edges at that level, the nearest doors, the obstacles that stop the character and the "
	    "entities, each counted with the 5 nearest.",
	    CCtrlSchema()
	        .number("radius", "Metres around the centre (30 by default, 200 at most).")
	        .number("x", "The centre, x (the character by default).")
	        .number("y", "Its y.")
	        .strings("layers", "borders, primitives, entities (all by default).")
	        .any("types", "Edge types to keep: numbers 0-5 or names (wall, surface_boundary, cell_border, water_edge, exterior_edge, door); all but cell_border by default.")
	        .choice("format", "svg|json|summary", "svg (the default), json, or summary.")
	        .integer("max", "At most this many edges of each kind, and as many primitives and entities, the nearest first (100 edges of each kind with svg, 40 with json, "
	                        "40 primitives and entities by default; 50000 at most).")
	        .boolean("details", "With svg: the primitives and the entities as lists too."),
	    true, methodCollision));
	// the map methods check their arguments against their schemas (newMethod)
	const std::string typeChoice = userLandMarkTypeList("|");
	// what the answer of a change says, and where a change is refused
	static const char *const s_LandMarkChange = " The answer gives continent (an index points into the list of the continent the character is on, which a "
	                                            "teleport to another continent changes), file (where the game saves the landmarks), and save_failed when the game "
	                                            "could not write it; a change made through the map window's map, while it shows the continent, goes through the "
	                                            "map's own methods, which do not report a failed write (the client's log does). In a Ring session the game does "
	                                            "not save user landmarks, and the map methods change none.";
	static const char *const s_LandMarkFlag = " flag gives the id of the flag's button while the map window's map shows the continent (ui.get on it shows the "
	                                          "title as its tooltip); the map numbers its flags anew each time it makes them again (a filter of the map, a colour "
	                                          "change, another map shown), so the id holds until then.";
	static const char *const s_LandMarkNoMap = " It is refused on a continent that no map of the world sheet shows (an interior, a test room), as no map would show the "
	                                           "landmark.";
	endpoint.addMethod(newMethod("map.landmarks",
	    std::string("The landmarks of the continent the character is on, as its map shows them, nearest first. continent_landmarks are the continent's own, the named places "
	                "of the map from the game's data, the same for every player: title (in the client's language), type, id (the place's text id, the same in every "
	                "language), position. Their types: capital and village (a town: an icon and its name on the map), outpost, stable (an icon), region (the name of a "
	                "region), place (a named spot) and street (a street of a town); a region, a place and a street are names on the map without an icon, at the centre "
	                "of their zone. user_landmarks are the player's own, the flags put on the map with its menu, which the game saves for the character between "
	                "sessions, each continent its own (file says where; the game does not write it during a Ring session, where the map methods change no user "
	                "landmarks): index (in the continent's list: map.remove_landmark and map.rename_landmark take it, and the ones after a removed landmark move "
	                "down by one), title, type, position. Their type is the category the player gives the flag, which sets its colour: ")
	        + typeChoice
	        + " (as the map's name box lists them: fauna_excel a named creature, fauna_sup a boss creature, forage_excel excellent materials, forage_sup supreme "
	          "materials, nocive harmful, passage a portal). Positions are world metres (x east, y north), as world.self gives them; distance is from the character, "
	          "or from x, y when given. The game sets no limit on the number of user landmarks.",
	    CCtrlSchema()
	        .choice("which", "all|continent|user", "Both lists (the default), or only one.")
	        .number("radius", "Only landmarks within this many metres of the centre (all by default).")
	        .number("x", "The centre, x (the character by default).")
	        .number("y", "Its y.")
	        .str("contains", "Only titles containing this, the case aside.")
	        .str("type", "Only this type, of either list.")
	        .integer("max", "At most this many of each list (100 by default, 1000 at most); count and truncated say how many matched."),
	    true, methodLandMarks));
	endpoint.addMethod(newMethod("map.add_landmark",
	    std::string("Adds a user landmark at x, y (world metres) on the character's continent, as the map's menu and its name box do: the landmark goes at the "
	                "end of the continent's list, its flag on the map window's map, and the game saves the landmarks at once, which it keeps for the character "
	                "between sessions. The position is kept to a hundredth of a metre, as the save writes it, and as the map gives it back from a point of the map "
	                "while it shows the continent: the answer has the position kept. A place another user landmark has is refused, as the load of the save keeps "
	                "only one landmark at a place.")
	        + s_LandMarkNoMap + " Answers with what was added and its index." + s_LandMarkFlag + s_LandMarkChange,
	    CCtrlSchema()
	        .number("x", "x in world metres.", true)
	        .number("y", "y in world metres.", true)
	        .str("title", "Its title: one line of 1 to 255 characters of UTF-8, as the map's name box takes it.", true)
	        .choice("type", typeChoice.c_str(), "Its type, which sets the flag's colour (misc by default); map.landmarks says what they are."),
	    false, methodAddLandMark));
	endpoint.addMethod(newMethod("map.remove_landmark",
	    std::string("Removes a user landmark of the character's continent, as the map's delete does: the landmark, its flag, and the game saves the landmarks at "
	                "once. index, title (the only landmark of that title, the case aside), or x, y (the nearest landmark within within metres) name it; when "
	                "several are given they must name the same one. The landmarks after it move down by one in the list. A continent that no map shows takes no "
	                "new landmark, but one there is removed. Answers with what was removed.")
	        + s_LandMarkChange,
	    CCtrlSchema()
	        .integer("index", "Its index, as map.landmarks gives it.")
	        .str("title", "Or its title.")
	        .number("x", "Or a point near it: x in world metres.")
	        .number("y", "And y.")
	        .number("within", "How far from x, y it may be: 1 m by default; only with x and y."),
	    false, methodRemoveLandMark));
	endpoint.addMethod(newMethod("map.rename_landmark",
	    std::string("Renames a user landmark of the character's continent, or changes its type, as the map's rename and its name box do: its flag takes the "
	                "new title as its tooltip and the type's colour, and the game saves the landmarks at once. index, title or x, y name it, as for "
	                "map.remove_landmark.")
	        + s_LandMarkNoMap + " Answers with the landmark after and before." + s_LandMarkFlag + s_LandMarkChange,
	    CCtrlSchema()
	        .integer("index", "Its index, as map.landmarks gives it.")
	        .str("title", "Or its title now.")
	        .number("x", "Or a point near it: x in world metres.")
	        .number("y", "And y.")
	        .number("within", "How far from x, y it may be: 1 m by default; only with x and y.")
	        .str("new_title", "The new title: one line of 1 to 255 characters of UTF-8.")
	        .choice("new_type", typeChoice.c_str(), "The new type."),
	    false, methodRenameLandMark));
}

} // ClientCtrl

#endif // RYZOM_HAS_CLIENT_CTRL

/* End of client_ctrl_world.cpp */
