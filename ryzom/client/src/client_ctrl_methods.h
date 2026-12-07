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

#ifndef CL_CLIENT_CTRL_METHODS_H
#define CL_CLIENT_CTRL_METHODS_H

#include "client_ctrl.h"

#ifdef RYZOM_HAS_CLIENT_CTRL

#include "nel/misc/ctrl_endpoint.h"
#include "nel/misc/json.h"

#include <set>

namespace NLGUI {
class CInterfaceElement;
}

namespace ClientCtrl {

/// The methods of the client, by group; each group adds its own
void registerMethods(NLMISC::CCtrlEndpoint &endpoint);
/// Before the endpoint goes
void releaseMethods();
/// A frame is about to be shown (the back buffer holds it)
void frameShown();

void registerScriptMethods(NLMISC::CCtrlEndpoint &endpoint);
void registerInputMethods(NLMISC::CCtrlEndpoint &endpoint);
void registerLoginMethods(NLMISC::CCtrlEndpoint &endpoint);
void registerScreenMethods(NLMISC::CCtrlEndpoint &endpoint);
void registerUiMethods(NLMISC::CCtrlEndpoint &endpoint);
void registerChatMethods(NLMISC::CCtrlEndpoint &endpoint);
void registerWorldMethods(NLMISC::CCtrlEndpoint &endpoint);
void registerDataMethods(NLMISC::CCtrlEndpoint &endpoint);
void registerGameMethods(NLMISC::CCtrlEndpoint &endpoint);
void registerNetMethods(NLMISC::CCtrlEndpoint &endpoint);

/// Runs a Lua chunk in the interface's Lua state with the items of args as its ..., and gives what it returns as
/// JSON (tables followed to maxDepth, maxItems in all), or the error with a traceback
bool runLua(const std::string &code, const NLMISC::CJsonValue &args, uint maxDepth, uint maxItems, NLMISC::CJsonValue &results, std::string &error,
    bool *truncated = nullptr);

/// The frame hooks of the screen methods: before the swap, and before the interface is drawn
void screenFrameShown();
void screenSceneRendered();
void releaseScreenMethods();
/// Reports the windows that opened or closed, what the item slots of a window with a title and a few of them hold,
/// and the modal window that changed, as window events
void trackWindows();
/// The next update looks at the windows whatever the time since the last look, so the calls answered in it say what
/// the screen shows after their input, not what it showed up to a quarter of a second before
void lookAtWindowsInNextUpdate();
/// Looks at the windows now, so that the answer made next carries the attention of what the call that makes it changed;
/// nothing out of the interface (a loading screen)
void lookBeforeAnswer();
/// Whether the shown window windowId has a trade list loading, as the attention and the window events say it: a call that
/// waits for the list asks it at every frame of its wait, so that its answer and the attention of its answer agree
bool tradeListLoadingIn(const std::string &windowId);
/// The page of the action bar when it is not the first, for the attention of every answer: its slots s0..s19 then hold
/// the actions of that page; empty on the first page or out of the game (client_ctrl_ui.cpp)
std::string barAttention();

/// The windows shown and the modal window, looked at just before a pump posts input and again when a call is
/// answered, to tell what changed on the screen in between. It is not the change of one call alone: the calls whose
/// input goes in the same pump share the look before, and a call that waits a frame also sees what later input did.
struct CShownWindows
{
	std::set<std::string> Ids;
	std::string Modal;
};
/// The windows shown now, as the window events count them (client_ctrl_ui.cpp)
void lookAtWindows(CShownWindows &shown);
/// What changed from one look to the other, into the result of a call: opened (with the title shown), closed,
/// modal_closed and modal_opened; nothing when nothing changed
void setWindowChanges(NLMISC::CJsonValue &result, const CShownWindows &before, const CShownWindows &after);
/// What in the game world waits for the player, for the attention of every answer: the character dead, the target
/// dead or gone, what the target offers (once after it changed, and while the target is a corpse), what fights the
/// character and its hit points; a change of what the target offers is a target event too. Empty out of the game.
std::string worldAttention();
/// The attention with the text of worldAttention was set: what it names once after a change counts as said once an
/// answer is made from now on
void worldAttentionSet();
/// The player chat and server broadcasts not read yet with chat.unread, for the attention of every answer: "unread chat: 3
/// (broadcast 1, team 2), chat.unread reads it"; empty when there is none (client_ctrl_game.cpp)
std::string chatAttention();
/// A full journal, for the attention of every answer: "journal full (15/15): ..." while the character's 15 places are
/// taken, as it then takes no new mission; empty otherwise (client_ctrl_game.cpp)
std::string journalAttention();
/// The character's team, for the attention of every answer: "team: Brandal dead, Kaemonc joined, Kaemona 230 m away
/// (team.list)": the dead members while they are dead, the changes (joined, left, farther than 50 m) until an answer
/// carried them, and a team invitation while it waits; each change is a team event too. Empty when there is nothing to
/// say (client_ctrl_game.cpp)
std::string teamAttention();
/// The attention with the text of teamAttention was set: the changes it names count as said once an answer is made from
/// now on
void teamAttentionSet();
/// An event the client reports (a chat line, a system message): the game methods keep the player chat not read yet
/// and what an NPC they talk to says (client_ctrl_game.cpp)
void noteEvent(const std::string &kind, const NLMISC::CJsonValue &data);
/// The character left the game (to the character selection, or the client quits): the player chat not read yet was
/// said to it, and goes (client_ctrl_game.cpp)
void gameLeft();
void releaseDataMethods();

// *** input, shared by the methods that act through the mouse and keyboard ***

/// Posts mouse events at a window pixel: move, move_held (a move with the button held), down, up, click,
/// double_click, wheel (steps). The modifiers come from ctrl, shift, alt of the arguments.
bool postMouse(const std::string &action, double px, double py, const std::string &button, const NLMISC::CJsonValue &modifierArgs, sint steps, std::string &error);
/// Posts a key press
bool postKey(const std::string &key, std::string &error);
/// Answers the call after the next pump of the events, once the client has handled what was posted; the
/// method's poll function is pollAfterPump
void finishAfterPump(NLMISC::CCtrlCall &call, const NLMISC::CJsonValue &result);
void pollAfterPump(NLMISC::CCtrlCall &call);

// *** helpers for the methods ***

/// Fails the call and returns false when the interface does not handle events in this phase
bool requireInterface(NLMISC::CCtrlCall &call);
/// Fails the call and returns false when the character is not in the game, or is in a loading there (the update of a
/// loading screen, which has no interface)
bool requireInGame(NLMISC::CCtrlCall &call);

/// The database watches of a connection that closed are dropped (client_ctrl_data.cpp)
void dataConnectionClosed(uint32 connection);

/// A method whose arguments are checked against its schema before it runs: an argument the schema does not have, one
/// of another type (a number that is not finite, a string out of its choices), or a required one missing fails the call
/// (client_ctrl_input.cpp)
NLMISC::ICtrlMethod *newMethod(const std::string &name, const std::string &description, const NLMISC::CJsonValue &schema, bool readOnly,
    NLMISC::CCtrlFunctionMethod::TFunction callFunction, NLMISC::CCtrlFunctionMethod::TFunction pollFunction = nullptr,
    NLMISC::CCtrlFunctionMethod::TFunction cancelFunction = nullptr);
/// A check of what the input of a call did, run once the client has handled it and before the call is answered: it
/// adds what it found to the result, and returns false with the error when the input did not do what it was sent for.
/// before is the look at the windows just before the input was posted, null when there was none.
class IInputCheck
{
public:
	virtual ~IInputCheck() { }
	virtual bool check(const CShownWindows *before, NLMISC::CJsonValue &result, std::string &error) = 0;
};
/// As finishAfterPump, for input aimed at an element: the call fails when the interface did not take its press, and
/// when the check (which the call then owns) finds that it did not do what it was sent for
void finishAfterPumpOnElement(NLMISC::CCtrlCall &call, const NLMISC::CJsonValue &result, IInputCheck *check = nullptr);
/// For a key whose game action is run_shortcut (params, the slot): the check that says what the action of that slot of
/// the action bar did, as ui.click on the slot says it; null for an empty slot or a macro (client_ctrl_ui.cpp)
IInputCheck *newShortcutCheck(const std::string &params);
/// How many impulses of that name (msg.xml) the client sent since the endpoint started (client_ctrl_net.cpp)
uint32 sentImpulses(const std::string &name);
/// The trade with another player as its window shows it, into o: title (naming the partner), accepted,
/// partner_accepted, money_given, money_received; false when no such trade is open (client_ctrl_ui.cpp)
bool exchangeJson(NLMISC::CJsonValue &o);
/// (noteEvent) A system message, for the event of an exchange that ends to give the lines shown around its end
void noteExchangeLine(const std::string &text);
/// Drops the input that postMouse and postKey gathered for a call that fails before it is finished
void discardInput();
/// The input gathered so far for the call goes in one pump, and what is gathered after it in a later pump, once a
/// frame has been drawn with the first part handled (at the latest a second later): a drag the game sees across
/// frames, as a hand makes it. The call is answered after the second part. Once per call.
void splitInput();

/// The element of an id, or null; an id that is not there is the tool's question, not a fault of the interface, so it
/// leaves no warning behind (client_ctrl_ui.cpp)
NLGUI::CInterfaceElement *findElement(const std::string &id);
/// Whether an element is drawn: it and every parent up to its master group are active
bool isShown(const NLGUI::CInterfaceElement *e);

/// What a part of the interface shows that is still on its way, so that what it shows is not final yet: the texts the
/// server has not sent yet, the info of an item a window waits for, a web page loading, the list of a trade or of a
/// choice of missions loading (client_ctrl_ui.cpp)
class CPending
{
public:
	/// One thing on its way, said briefly ("text from the server", "item info of Basic Sword of Lightness"); many is
	/// how several of it are said after their count ("texts from the server"), empty for a thing that is named
	void add(const std::string &one, const std::string &many);
	bool empty() const { return m_Things.empty(); }
	/// What is on its way, the same things counted: ["2 texts from the server", "item info of ..."]
	NLMISC::CJsonValue json() const;
	/// The same in one line
	std::string text() const;

private:
	struct CThing
	{
		std::string One, Many;
		uint Count;
	};
	std::vector<CThing> m_Things;
};
/// What is on its way in the part of the interface below root, and in what holds root that waits for something (the
/// window that waits for the info of an item, the list or the browser view it is in); in every shown window for null
void findPending(const NLGUI::CInterfaceElement *root, CPending &pending);
/// How long a read waits for what is on its way, from its argument wait in seconds (2 by default, 0 to 10); false
/// with the call failed when it is out of range
bool readWait(NLMISC::CCtrlCall &call, NLMISC::TTime &ms);
/// ready, and when something is still on its way pending (CPending::json) with a note to read again, into the result
/// of a read
void setReadiness(NLMISC::CJsonValue &result, const CPending &pending);
/// Fails the call and returns false while a modal window takes the input, which a button behind it would not get
bool requireNoModal(NLMISC::CCtrlCall &call);

/// The system messages shown while it lives go to the list too, so a method returns what it showed
class CShownScope
{
public:
	CShownScope(std::vector<std::string> &shown);
	~CShownScope();

private:
	std::vector<std::string> *m_Previous;
};

} // ClientCtrl

#endif // RYZOM_HAS_CLIENT_CTRL

#endif // CL_CLIENT_CTRL_METHODS_H

/* End of client_ctrl_methods.h */
