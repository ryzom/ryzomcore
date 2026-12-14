// Ryzom - MMORPG Framework <http://dev.ryzom.com/projects/ryzom/>
// Copyright (C) 2010-2019  Winch Gate Property Limited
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




// client
#include "stdpch.h"

#include "game_share/shard_names.h"

#include "../r2/editor.h"

#include "chat_window.h"
#include "chat_text_manager.h"
#include "../user_entity.h"
#include "people_interraction.h"
#include "../connection.h"
//
#include "nel/gui/group_container.h"
#include "nel/gui/group_editbox.h"
#include "nel/gui/group_tab.h"
#include "interface_manager.h"
#include "nel/gui/action_handler.h"
#include "../client_chat_manager.h"
#include "../client_ctrl.h"
//
#include "../session_browser_impl.h"

#include "../r2/editor.h"
#include "../r2/dmc/client_edition_module.h"

using namespace NLMISC;
using namespace std;

////////////
// STATIC //
////////////

CChatWindow *CChatWindow::_ChatWindowLaunchingCommand = nullptr;


////////////
// EXTERN //
////////////

extern NLMISC::CLog	g_log;
extern CClientChatManager		ChatMngr;

/////////////////////
// CChatWindowDesc //
/////////////////////

CChatWindowDesc::CChatWindowDesc() :	InsertPosition(-1),
										ParentBlink(false),
										Savable(false),
										Localize(false),
										Listener(nullptr)
{
}

/////////////////
// CChatWindow //
/////////////////

//=================================================================================
CChatWindow::CChatWindow() : _Listener(nullptr)
    , _Chat(nullptr)
    , _EB(nullptr)
    , _ParentBlink(false)
{
}

//=================================================================================
bool CChatWindow::create(const CChatWindowDesc &desc, const std::string &chatId)
{
	deleteContainer();
	CInterfaceManager *im = CInterfaceManager::getInstance();

	// get the father container
	CGroupContainer *fatherContainer = nullptr;
	if (!desc.FatherContainer.empty())
	{
		if (desc.FatherContainer != "ui:interface" )
		{
			fatherContainer = dynamic_cast<CGroupContainer *>(CWidgetManager::getInstance()->getElementFromId(desc.FatherContainer));
			if (!fatherContainer)
			{
				nlwarning("<CChatWindow::create> Can't get father group, or bad type");
				return false;
			}
		}
	}

	// get the good template
	std::string chatTemplate;
	if (desc.ChatTemplate.empty())
	{
		// no chat template provided : use default
		chatTemplate = "chat_id";
	}
	else
	{
		chatTemplate = desc.ChatTemplate;
	}

	// build params
	CChatWindowDesc::TTemplateParams	params;
	params.push_back(make_pair(string("id"), chatId));
	params.insert(params.end(), desc.ChatTemplateParams.begin(), desc.ChatTemplateParams.end());

	// create a chat container from the template
	CInterfaceGroup *chatGroup = CWidgetManager::getInstance()->getParser()->createGroupInstance(chatTemplate, "ui:interface", params);
	if (chatGroup)
	{
		_Chat = dynamic_cast<CGroupContainer *>(chatGroup);
		if (!_Chat)
		{
			nlwarning("<CChatWindow::create> Bad type for chat group");
			delete chatGroup;
			return false;
		}
		_Chat->setLocalize (desc.Localize);
		_Chat->setTitle(desc.Title);
		_Chat->setSavable(desc.Savable);

		// groups like system info don't have edit box.
		_EB = dynamic_cast<CGroupEditBox *>(_Chat->getGroup("eb"));
		if (_EB)
		{
			_EB->setAHOnEnter("chat_box_entry");
		}

		CInterfaceGroup *pRoot = dynamic_cast<CInterfaceGroup*>(CWidgetManager::getInstance()->getElementFromId("ui:interface"));

		if (fatherContainer)
		{
			fatherContainer->attachContainer(_Chat, desc.InsertPosition);
		}

		// If root container
		if (desc.FatherContainer == "ui:interface")
		{
			CWidgetManager::getInstance()->addWindowToMasterGroup("ui:interface", _Chat);
			_Chat->setParent(pRoot);
			_Chat->setMovable(true);
			_Chat->setActive(false);
			_Chat->setOpen(true);
		}

		_ParentBlink  = desc.ParentBlink;
		_Listener     = desc.Listener;

		pRoot->addGroup (_Chat);
		return true;
	}
	else
	{
		return false;
	}
}


//=================================================================================
bool CChatWindow::isVisible() const
{
	if (!_Chat) return false;
	if (_Chat->isOpen())
	{
		CInterfaceGroup *ig = _Chat;
		do
		{
			if (ig->isGroupContainer())
			{
				if (!static_cast<CGroupContainer *>(ig)->isOpen()) break;
			}
			if (!ig->getActive()) break;
			ig = ig->getParent();
		}
		while(ig);
		return ig == nullptr; // all parent windows must be open & visible
	}
	else
	{
		return false;
	}
}

//=================================================================================
NLGUI::CViewBase *CChatWindow::displayMessage(const string &msg, NLMISC::CRGBA col, CChatGroup::TGroupType gt, uint32 dynamicChatDbIndex, uint numBlinks /* = 0*/, bool *windowVisible /*= NULL*/, const CChatLineRecordContext *recordContext /*= nullptr*/)
{
	if (!_Chat)
	{
		if (msg != "WRN: <CChatWindow::displayMessage> There's no global chat")
			nlwarning("<CChatWindow::displayMessage> There's no global chat");
		return nullptr;
	}
	CGroupList *gl;

	CChatTextManager &ctm = getChatTextMngr();

	gl = dynamic_cast<CGroupList *>(_Chat->getGroup("cb:text_list"));
	NLGUI::CViewBase *child = nullptr;
	if (gl)
	{
		child = ctm.createMsgText(msg, col);
		gl->addChild(child);
		if (recordContext != nullptr)
			registerChatLine(child, gl, msg, col, *recordContext);
	}

	// if the group is closed, make it blink
	if (!_Chat->isOpen())
	{
		if (numBlinks) _Chat->enableBlink(numBlinks);
	}
	if (_ParentBlink)
	{
		CGroupContainer *father = dynamic_cast<CGroupContainer *>(_Chat->getParent());
		if (father && !father->isOpen())
		{
			father->enableBlink(numBlinks);
		}
	}
	if (windowVisible != nullptr)
	{
		*windowVisible = isVisible();
	}
	/*for(std::vector<IObserver *>::iterator it = _Observers.begin(); it != _Observers.end(); ++it)
	{
		(*it)->displayMessage(this, msg, col, numBlinks);
	}*/
	return child;
}


//=================================================================================
void CChatWindow::registerChatLine(NLGUI::CViewBase *child, NLGUI::CGroupList *list, const string &finalString, const NLMISC::CRGBA &col, const CChatLineRecordContext &context)
{
	CChatLineRecord record;
	record.Child = child;
	record.List = list;
	record.FinalString = finalString;
	record.DisplayContent = context.DisplayContent;
	record.Color = col;
	record.TextHash = context.TextHash;
	record.CompressedIndex = context.CompressedIndex;
	record.ChatMode = context.ChatMode;
	record.DynChatChanID = context.DynChatChanID;
	record.LineSerial = context.LineSerial;
	_ChatLineRecords.push_back(record);
	while (_ChatLineRecords.size() > 32)
		_ChatLineRecords.pop_front();

	// a translation of this line may already have arrived (cached translations overtake the broadcast)
	applyPendingTranslation(_ChatLineRecords.back());
}


//=================================================================================
bool CChatWindow::applyPendingTranslation(CChatLineRecord &record)
{
	if (_PendingTranslations.empty())
		return false;
	const uint32 now = NLMISC::CTime::getSecondsSince1970();
	for (std::deque<CPendingTranslation>::iterator it = _PendingTranslations.begin(); it != _PendingTranslations.end();)
	{
		if (now > it->Stamp + 10)
		{
			it = _PendingTranslations.erase(it);
			continue;
		}
		if (it->Msg.CompressedIndex != record.CompressedIndex
			|| it->Msg.ChatMode != (uint8)record.ChatMode
			|| it->Msg.DynChatChanID != record.DynChatChanID
			|| it->Msg.TextHash != record.TextHash)
		{
			++it;
			continue;
		}

		const CPendingTranslation pending = *it;
		// the same line is registered once per list that shows it (tab list and user chat list): keep
		// the entry for the other copies of that line, drop it once a different line took it
		if (it->AppliedSerial != 0 && it->AppliedSerial != record.LineSerial)
			it = _PendingTranslations.erase(it);
		else
		{
			it->AppliedSerial = record.LineSerial;
			++it;
		}
		nldebug("ChatTranslation: applied a translation that arrived before its line, hash %llx", record.TextHash);
		return rewriteChatLine(record, pending.DisplayMode, pending.Translated, pending.Msg.SourceLanguage);
	}
	return false;
}


//=================================================================================
bool CChatWindow::rewriteChatLine(CChatLineRecord &record, uint32 displayMode, const string &translatedDisplayContent, const string &sourceTag)
{
	if (record.Child == nullptr || record.List == nullptr || record.DisplayContent.empty())
		return false;
	const sint32 index = record.List->getElementIndex(record.Child);
	if (index < 0)
		return false; // the line scrolled out of the list (or the list was cleared)
	const uint oldOrder = record.List->getOrder((uint)index); // addChildAtIndex would reset it to 0

	// the content is the tail of the rendered line (color tags are only inserted into the sender
	// part), so anchor at the suffix: a forward search could hit the same text inside the sender
	// name or an earlier repetition and rewrite the wrong place
	if (record.FinalString.size() < record.DisplayContent.size()
		|| record.FinalString.compare(record.FinalString.size() - record.DisplayContent.size(), record.DisplayContent.size(), record.DisplayContent) != 0)
		return false;
	const string::size_type contentPos = record.FinalString.size() - record.DisplayContent.size();

	// the language marker is a chat-text colour tag of its own: colour it, then restore the colour
	// the content had at that position so the translated text keeps its channel colour
	string translated = translatedDisplayContent;
	if (!sourceTag.empty())
	{
		string prefix = "@{6CFF}[" + sourceTag + "]";
		const string::size_type tagAt = contentPos > 0 ? record.FinalString.rfind("@{", contentPos - 1) : string::npos;
		if (tagAt != string::npos && tagAt + 6 < contentPos && record.FinalString[tagAt + 6] == '}')
			prefix += record.FinalString.substr(tagAt, 7);
		else
			encodeColorTag(record.Color, prefix, true);
		prefix += ' ';
		translated = prefix + translated;
	}

	string newFinalString;
	if (displayMode == 1)
		newFinalString = record.FinalString + " " + translated;
	else if (displayMode == 2)
		newFinalString = translated;
	else
		newFinalString = record.FinalString.substr(0, contentPos) + translated + record.FinalString.substr(contentPos + record.DisplayContent.size());

	// keep the reading position: remember the scroll value, swap the child, relayout, restore.
	// Known limitation (accepted, VERIFICATION-2 F-5): restoring the same absolute value is only
	// layout-correct when the wrapped height is unchanged (the common replace case and at-bottom
	// reading); in append mode an extra wrapped line shifts the visible window by that line.
	// A height-delta adjustment needs the scroll widget's value semantics verified in game first.
	CCtrlScroll *scroll = _Chat != nullptr ? dynamic_cast<CCtrlScroll *>(_Chat->getCtrl("channel_scroll")) : nullptr;
	const sint32 scrollValue = scroll != nullptr ? scroll->getValue() : 0;

	CChatTextManager &ctm = getChatTextMngr();
	NLGUI::CViewBase *newChild = ctm.createMsgText(newFinalString, record.Color);
	record.List->delChild((uint)index);
	record.List->addChildAtIndex(newChild, (uint)index);
	record.List->setOrder((uint)index, oldOrder);
	record.List->updateCoords();
	if (scroll != nullptr)
		scroll->setValue(scrollValue);

	record.Child = newChild;
	record.FinalString = newFinalString;
	if (displayMode != 1)
		record.DisplayContent = translated;
	record.Claimed = true;
	return true;
}


//=================================================================================
bool CChatWindow::applyChatTranslation(const CChatTranslationMsg &msg, uint32 displayMode, const string &translatedDisplayContent)
{
	// newest unclaimed matching line first; repeated identical lines resolve against the newest
	sint32 found = -1;
	for (sint32 i = (sint32)_ChatLineRecords.size() - 1; i >= 0; --i)
	{
		const CChatLineRecord &record = _ChatLineRecords[(std::deque<CChatLineRecord>::size_type)i];
		if (record.Claimed)
			continue;
		if (record.CompressedIndex == msg.CompressedIndex
			&& (uint8)record.ChatMode == msg.ChatMode
			&& record.DynChatChanID == msg.DynChatChanID
			&& record.TextHash == msg.TextHash)
		{
			found = i;
			break;
		}
	}
	if (found < 0)
	{
		// the line is not displayed yet: keep the translation and let registerChatLine apply it
		CPendingTranslation pending;
		pending.Msg = msg;
		pending.Translated = translatedDisplayContent;
		pending.DisplayMode = displayMode;
		pending.Stamp = NLMISC::CTime::getSecondsSince1970();
		_PendingTranslations.push_back(pending);
		while (_PendingTranslations.size() > 32)
			_PendingTranslations.pop_front();
		return false;
	}

	// every copy of that same line in this window (tab list and user chat list) is rewritten too
	const uint64 serial = _ChatLineRecords[(std::deque<CChatLineRecord>::size_type)found].LineSerial;
	bool rewritten = false;
	for (std::deque<CChatLineRecord>::iterator it = _ChatLineRecords.begin(); it != _ChatLineRecords.end(); ++it)
	{
		if (!it->Claimed && it->LineSerial == serial)
			rewritten = rewriteChatLine(*it, displayMode, translatedDisplayContent, msg.SourceLanguage) || rewritten;
	}
	return rewritten;
}

//=================================================================================
void CChatWindow::setMenu(const std::string &menuName)
{
	if (!_Chat) return;
	if (_Chat->getHeaderOpened())
	{
		_Chat->getHeaderOpened()->setRightClickHandler("active_menu");
		_Chat->getHeaderOpened()->setRightClickHandlerParams("menu=" + menuName);
	}
	if (_Chat->getHeaderClosed())
	{
		_Chat->getHeaderClosed()->setRightClickHandler("active_menu");
		_Chat->getHeaderClosed()->setRightClickHandlerParams("menu=" + menuName);
	}
}

//=================================================================================
void CChatWindow::setPrompt(const string &prompt)
{
	if (!_Chat) return;
	CGroupEditBox *eb = dynamic_cast<CGroupEditBox *>(_Chat->getGroup("eb"));
	if (!eb) return;
	eb->setPrompt(prompt);
}

void CChatWindow::setPromptColor(NLMISC::CRGBA col)
{
	if (!_Chat)
		return;

	CGroupEditBox *eb = dynamic_cast<CGroupEditBox *>(_Chat->getGroup("eb"));
	if (!eb)
		return;

	eb->setColor(col);
}

//=================================================================================
void CChatWindow::deleteContainer()
{
	if (!_Chat) return;
	CGroupContainer *proprietaryContainer = _Chat->getProprietaryContainer();
	if (proprietaryContainer)
	{
		if (_Chat->isPopuped())
		{
			_Chat->popin(-1, false); // popin & detach
		}
		else
		{
			proprietaryContainer->detachContainer(_Chat); // just detach
		}
		CInterfaceManager *im = CInterfaceManager::getInstance();
		CInterfaceGroup *pRoot = dynamic_cast<CInterfaceGroup*>(CWidgetManager::getInstance()->getElementFromId("ui:interface"));
		pRoot->delGroup (_Chat);
	}
	else
	{
		CWidgetManager::getInstance()->unMakeWindow(_Chat);
		if (_Chat->getParent())
		{
			_Chat->getParent()->delGroup(_Chat);
		}
	}
	// Removes from parent group

	_Chat = nullptr;
}

//=================================================================================
bool CChatWindow::rename(const string &newName, bool newNameLocalize)
{
	return getChatWndMgr().rename(getTitle(), newName, newNameLocalize);
}

//=================================================================================
void CChatWindow::setKeyboardFocus()
{
	if (!_EB || !_Chat) return;
	CWidgetManager::getInstance()->setCaptureKeyboard(_EB);
	if (!_Chat->isOpenable() || _Chat->isOpenWhenPopup())
	{
		if (_Chat->isPopable() && !_Chat->isPopuped())
		{
			_Chat->popup();
			if (_Chat->getPopupW() != -1) // restore previous popup position if there's one
			{
				_Chat->setX(_Chat->getPopupX());
				_Chat->setY(_Chat->getPopupY());
				_Chat->setW(_Chat->getPopupW());
				// must resize the children to get correct height
				//_Chat->setChildrenH(_Chat->getPopupChildrenH());
			}
		}
	}
}

//=================================================================================
void CChatWindow::enableBlink(uint numBlinks)
{
	if (!_Chat) return;
	_Chat->enableBlink(numBlinks);
}


//=================================================================================
void CChatWindow::setCommand(const std::string &command, bool execute)
{
	if (!_EB) return;
	_EB->setCommand(command, execute);
}

//=================================================================================
void CChatWindow::setEntry(const string &entry)
{
	if (!_EB) return;
	_EB->setInputString(entry);
}

//=================================================================================
string CChatWindow::getTitle() const
{
	if (!_Chat)
	{
		return string();
	}
	else
	{
		return _Chat->getTitle();
	}
}

//=================================================================================
void CChatWindow::addObserver(IObserver *obs)
{
	if (!obs)
	{
		nlwarning("NULL observer is invalid");
		return;
	}
	if (isObserver(obs))
	{
		nlwarning("Observer added twice");
		return;
	}
	_Observers.push_back(obs);
}

//=================================================================================
void CChatWindow::removeObserver(IObserver *obs)
{
	std::vector<IObserver *>::iterator it = std::find(_Observers.begin(), _Observers.end(), obs);
	if (it == _Observers.end())
	{
		nlwarning("Observer doesn't belong to this chatbox");
		return;
	}
	_Observers.erase(it);
}

//=================================================================================
bool CChatWindow::isObserver(const IObserver *obs) const
{
	std::vector<IObserver *>::const_iterator it = std::find(_Observers.begin(), _Observers.end(), obs);
	return it != _Observers.end();
}

//=================================================================================
CChatWindow::~CChatWindow()
{
	for(std::vector<IObserver *>::iterator it = _Observers.begin(); it != _Observers.end(); ++it)
	{
		(*it)->chatWindowRemoved(this);
	}
	if (this == _ChatWindowLaunchingCommand)
	{
		_ChatWindowLaunchingCommand = nullptr;
	}
}

//=================================================================================
void CChatWindow::setAHOnActive(const std::string &n)
{
	if (_Chat) _Chat->setOnActiveHandler(n);
}

//=================================================================================
void CChatWindow::setAHOnActiveParams(const std::string &n)
{
	if (_Chat) _Chat->setOnActiveParams(n);
}

//=================================================================================
void CChatWindow::setAHOnDeactive(const std::string &n)
{
	if (_Chat) _Chat->setOnDeactiveHandler(n);
}

//=================================================================================
void CChatWindow::setAHOnDeactiveParams(const std::string &n)
{
	if (_Chat) _Chat->setOnDeactiveParams(n);
}

//=================================================================================
void CChatWindow::setAHOnCloseButton(const std::string &n)
{
	if (_Chat) _Chat->setOnCloseButtonHandler(n);
}

//=================================================================================
void CChatWindow::setAHOnCloseButtonParams(const std::string &n)
{
	if (_Chat) _Chat->setOnCloseButtonParams(n);
}

//=================================================================================
void CChatWindow::setHeaderColor(const std::string &n)
{
	if (_Chat) _Chat->setHeaderColor(n);
}

//=================================================================================
void CChatWindow::displayLocalPlayerTell(const string &receiver, const string &msg, uint numBlinks /*= 0*/)
{
	string finalMsg;
	CInterfaceProperty prop;
	prop.readRGBA("UI:SAVE:CHAT:COLORS:SPEAKER"," ");
	encodeColorTag(prop.getRGBA(), finalMsg, false);

	string csr(CHARACTER_TITLE::isCsrTitle(UserEntity->getTitleRaw()) ? "(CSR) " : "");
	finalMsg += csr + CI18N::get("youTell") + ": ";
	prop.readRGBA("UI:SAVE:CHAT:COLORS:TELL"," ");
	encodeColorTag(prop.getRGBA(), finalMsg, true);
	finalMsg += msg;

	string s = CI18N::get("youTellPlayer");
	strFindReplace(s, "%name", receiver);
	strFindReplace(finalMsg, CI18N::get("youTell"), s);
	displayMessage(finalMsg, prop.getRGBA(), CChatGroup::tell, 0, numBlinks);
	CInterfaceManager::getInstance()->log(finalMsg, CChatGroup::groupTypeToString(CChatGroup::tell));
}

void CChatWindow::encodeColorTag(const NLMISC::CRGBA &color, std::string &text, bool append)
{
	// WARNING : The lookup table MUST contains 17 element (with the last doubled)
	// because we add 7 to the 8 bit color before shifting to right in order to match color
	// more accurately.
	// Have 17 entry remove the need for a %16 for each color component.
	// By the way, this comment is more longer to type than to add the %16...
	//
	static char ConvTable[] = {'0', '1', '2', '3', '4', '5', '6', '7', '8', '9', 'A', 'B', 'C', 'D', 'E', 'F', 'F'};
	string str;
	if (append)
	{
		str.reserve(7 + str.size());
		str = text;
	}
	else
		str.reserve(7);

	str += "@{";
	str += ConvTable[(uint(color.R)+7)>>4];
	str += ConvTable[(uint(color.G)+7)>>4];
	str += ConvTable[(uint(color.B)+7)>>4];
	str += ConvTable[(uint(color.A)+7)>>4];
	str += '}';

	text.swap(str);
}


//=================================================================================
void CChatWindow::clearMessages(CChatGroup::TGroupType /* gt */, uint32 /* dynamicChatDbIndex */)
{
	// if not correctly init, abort
	if(!_Chat)
		return;

	// get the group list
	CGroupList *gl = dynamic_cast<CGroupList *>(_Chat->getGroup("cb:text_list"));
	if (gl)	gl->deleteAllChildren();
	// the deleted children are gone: drop only this list's translation records (they would dangle)
	for (std::deque<CChatLineRecord>::iterator it = _ChatLineRecords.begin(); it != _ChatLineRecords.end();)
	{
		if (it->List == gl)
			it = _ChatLineRecords.erase(it);
		else
			++it;
	}
}


//////////////////////
// CChatGroupWindow //
//////////////////////

NLGUI::CViewBase *CChatGroupWindow::displayMessage(const string &msg, NLMISC::CRGBA col, CChatGroup::TGroupType gt, uint32 dynamicChatDbIndex, uint numBlinks, bool *windowVisible, const CChatLineRecordContext *recordContext)
{
	if (!_Chat)
	{
		if (msg != "WRN: <CChatGroupWindow::displayMessage> There's no global chat")
			nlwarning("<CChatGroupWindow::displayMessage> There's no global chat");
		return nullptr;
	}

	CChatTextManager &ctm = getChatTextMngr();

	if (_Chat->getHeaderOpened() == nullptr)
		return nullptr;


	// *** Display the message in the correct tab window
	// get the gl and tab according to filter
	CGroupList *gl;
	CCtrlTabButton *tab;
	getAssociatedSubWindow(gt, dynamicChatDbIndex, gl, tab);

	// on a new message, change the Tab color
	CInterfaceManager	*pIM= CInterfaceManager::getInstance();
	CRGBA	newMsgColor= CRGBA::stringToRGBA(CWidgetManager::getInstance()->getParser()->getDefine("chat_group_tab_color_newmsg").c_str());

	string newmsg = msg;
	string prefix;

	NLGUI::CViewBase *createdChild = nullptr;
	if (gl != nullptr)
	{
		createdChild = ctm.createMsgText(newmsg, col);
		gl->addChild(createdChild);
		if (recordContext != nullptr)
			registerChatLine(createdChild, gl, newmsg, col, *recordContext);
		if (!gl->getParent()->getActive())
			if (tab != nullptr)
				tab->setTextColorNormal(newMsgColor);
	}

	// *** Display the message in the UserChat (special case)
	{
		tab = dynamic_cast<CCtrlTabButton*>(_Chat->getCtrl("header_opened:channel_select:tab5"));
		gl = nullptr;
		CGroupList *gl2 = dynamic_cast<CGroupList *>(_Chat->getGroup("content:cb:user:text_list"));

		CChatWindow *cw = PeopleInterraction.TheUserChat.Window;
		CChatStdInput &ci = PeopleInterraction.ChatInput;

		switch(gt)
		{
			default:
			case CChatGroup::arround:
			case CChatGroup::say:		if (ci.AroundMe.isListeningWindow(cw))		gl = gl2;	break;
			case CChatGroup::region:	if (ci.Region.isListeningWindow(cw))		gl = gl2;	break;
			case CChatGroup::team:		if (ci.Team.isListeningWindow(cw))			gl = gl2;	break;
			case CChatGroup::guild:		if (ci.Guild.isListeningWindow(cw))			gl = gl2;	break;
			case CChatGroup::system:	if (ci.SystemInfo.isListeningWindow(cw))	gl = gl2;	break;
			case CChatGroup::universe:	if (ci.Universe.isListeningWindow(cw))		gl = gl2;	break;
			case CChatGroup::dyn_chat:	
				if (ci.DynamicChat[dynamicChatDbIndex].isListeningWindow(cw))
				{
					gl = gl2;

					// Add dyn chan number before string
					string prefix = "[" + NLMISC::toString(dynamicChatDbIndex) + "]";
					// Find position to put the new string
					// After timestamp?
					size_t pos = newmsg.find("]");
					size_t colonpos = newmsg.find(": @{");
					// If no ] found or if found but after the colon (so part of the user chat)
					if (pos == string::npos || (colonpos < pos))
					{
						// No timestamp, so put it right after the color and add a space
						pos = newmsg.find("}");
						prefix += " ";
					}
					
					if (pos == string::npos)
						newmsg = prefix + newmsg;
					else
						newmsg = newmsg.substr(0, pos + 1) + prefix + newmsg.substr(pos + 1);

					// Add dynchannel number and optionally name before text if user channel
					CCDBNodeLeaf* node = NLGUI::CDBManager::getInstance()->getDbProp("UI:SAVE:CHAT:SHOW_DYN_CHANNEL_NAME_IN_CHAT_CB", false);
					if (node && node->getValueBool())
					{
						uint32 textId = ChatMngr.getDynamicChannelNameFromDbIndex(dynamicChatDbIndex);
						string title;
						STRING_MANAGER::CStringManagerClient::instance()->getDynString(textId, title);
						prefix = (title.empty() ? "" : " ") + title;
						pos = newmsg.find("] ");

						if (pos == string::npos)
							newmsg = prefix + newmsg;
						else
							newmsg = newmsg.substr(0, pos) + prefix + newmsg.substr(pos);
					}
				}
				break;
		}

		if (gl != nullptr)
		{
			NLGUI::CViewBase *userChild = ctm.createMsgText(newmsg, col);
			gl->addChild(userChild);
			if (recordContext != nullptr)
				registerChatLine(userChild, gl, newmsg, col, *recordContext);
			if (!gl->getParent()->getActive())
				if (tab != nullptr)
					tab->setTextColorNormal(newMsgColor);
		}
	}


	// *** Blink and visibility event
	// if the group is closed, make it blink
	if (!_Chat->isOpen())
	{
		if (numBlinks) _Chat->enableBlink(numBlinks);
	}
	if (_ParentBlink)
	{
		CGroupContainer *father = dynamic_cast<CGroupContainer *>(_Chat->getParent());
		if (father && !father->isOpen())
		{
			father->enableBlink(numBlinks);
		}
	}
	if (windowVisible != nullptr)
	{
		*windowVisible = isVisible();
	}
	return createdChild;
}

//=================================================================================
void CChatGroupWindow::displayTellMessage(const string &msg, NLMISC::CRGBA col, const string &sender)
{
	// If we are here with a tell message this is because the teller doesn't belong to any people list
	CGroupContainer *gcChat = createFreeTeller(sender);
	if (gcChat == nullptr)
	{
		nlwarning("<CChatGroupWindow::displayTellMessage> cannot open chat.");
		return;
	}

	gcChat->requireAttention();

	CWidgetManager::getInstance()->setTopWindow(gcChat);

	// add the text to this window
	CGroupList *gl = dynamic_cast<CGroupList *>(gcChat->getGroup("text_list"));
	if (gl == nullptr)
	{
		nlwarning("<CChatGroupWindow::displayTellMessage> can't get text_list.");
		return;
	}

	gl->addChild(getChatTextMngr().createMsgText(msg, col));
}

//=================================================================================
sint32 CChatGroupWindow::getTabIndex()
{
	CGroupTab *pTab = dynamic_cast<CGroupTab*>(_Chat->getGroup("header_opened:channel_select"));
	if (pTab != nullptr)
		return pTab->getSelection();
	else
		return -1;
}

//=================================================================================
void CChatGroupWindow::setTabIndex(sint32 n)
{
	CGroupTab *pTab = dynamic_cast<CGroupTab*>(_Chat->getGroup("header_opened:channel_select"));
	if (pTab != nullptr)
	{
		pTab->select(n);
		// if the current button is hidden, select default not hid
		pTab->selectDefaultIfCurrentHid();
	}
}

//=================================================================================
const string CChatGroupWindow::getValidUiStringId(const string &stringId)
{
	string validStringId;

	for (uint32 i=0; i < stringId.length(); i++)
	{
		if ((stringId[i] < 'a') || (stringId[i] > 'z'))
			validStringId += '_';
		else
			validStringId += stringId[i];
	}
	return validStringId;
}

//=================================================================================
// The title of the window of a free teller, from the name of the entity
static string getFreeTellerTitle(const string &winNameIn)
{
	// must parse the entity name, and eventually make it Full with shard name (eg: 'ani.yoyo' becomes 'yoyo(Aniro)')
	string winNameFull= CShardNames::getInstance().makeFullNameFromRelative(PlayerSelectedMainland, winNameIn);

	// remove shard name if necessary
	return CEntityCL::removeShardFromName(winNameFull);
}

//=================================================================================
uint CChatGroupWindow::getFreeTellerIndex(const string &winNameIn) const
{
	uint i;
	string sWinName = toLower(getFreeTellerTitle(winNameIn));
	for (i = 0; i < _FreeTellers.size(); ++i)
	{
		CGroupContainer *pGC = _FreeTellers[i];
		if (toLower(pGC->getTitle()) == sWinName)
			break;
	}
	return i;
}

//=================================================================================
CGroupContainer *CChatGroupWindow::findFreeTeller(const string &winName) const
{
	uint i = getFreeTellerIndex(winName);
	return i < _FreeTellers.size() ? _FreeTellers[i] : NULL;
}

//=================================================================================
// True when the user owns the animation session of the Ring he is in, from the load of its scenario on: a
// tell window has its INVITE button then.
static bool userCanInviteToRingSession()
{
	R2::CEditor::TMode mode = R2::getEditor().getMode();
	if (mode == R2::CEditor::NotInitialized)
		return false;
	return R2::getEditor().getDMC().getEditionModule().isSessionOwner()
		&& uint32(R2::CEditor::AnimationModeLoading) <= uint32(mode)
		&& uint32(mode) <= uint32(R2::CEditor::AnimationModeGoingToPlay);
}

//=================================================================================
CGroupContainer *CChatGroupWindow::createFreeTeller(const string &winNameIn, const string &winColor)
{
	string winName = getFreeTellerTitle(winNameIn);

	// get the color
	string sWinColor = winColor;
	if (sWinColor.empty())
		sWinColor = "UI:SAVE:WIN:COLORS:COM";

	// Look if the free teller do not already exists
	string sWinName = toLower(winName);
	uint i = getFreeTellerIndex(winNameIn);
	// Create container if not present
	if (i == _FreeTellers.size())
	{
		// Corresponding Chat not created -> create and open
		vector<pair<string ,string> > properties;
		properties.push_back(make_pair(string("posparent"), string("parent")));
		properties.push_back(make_pair(string("id"), "free_chat_" + getValidUiStringId(sWinName)));
		properties.push_back(make_pair(string("title"), std::string("")));
		properties.push_back(make_pair(string("header_color"), sWinColor));

		std::string templateName = "contact_chat_friend";

		CInterfaceManager *pIM = CInterfaceManager::getInstance();
		CInterfaceGroup *pIG = CWidgetManager::getInstance()->getParser()->createGroupInstance(templateName, "ui:interface", properties);
		if (!pIG) return nullptr;
		CGroupContainer *pGC = dynamic_cast<CGroupContainer *>(pIG);
		if (!pGC)
		{
			delete pIG;
			nlwarning("<CChatGroupWindow::createFreeTeller> group is not a container.(%s)", winName.c_str());
			return nullptr;
		}
		// set title from the name
		pGC->setTitle(winName);
		//
		pGC->setSavable(true);
		pGC->setEscapable(true);

		CInterfaceGroup *pRoot = dynamic_cast<CInterfaceGroup*>(CWidgetManager::getInstance()->getElementFromId("ui:interface"));
		pRoot->addGroup (pGC);
		pGC->setParent(pRoot); // must be done before makeWindow
		CWidgetManager::getInstance()->makeWindow(pGC);
		pGC->open();
		pGC->updateCoords();
		pGC->center();
		_FreeTellers.push_back(pGC);

		// The INVITE button of this window. (It was looked up from the root of the interface, by its short
		// id: that finds the first control named 'invite' of all the windows, and the Invite button of the
		// Ring's list of characters comes before any tell window. The button of this window stayed hidden
		// until a contact list changed.)
		// The FRIEND and IGNORE buttons are set with it: they were set only when a contact list changed, so the
		// tell window of a friend had a FRIEND button to press until then (in an animation, where the lists
		// rarely change, for as long as the window was there).
		updateFreeTellerHeader(*pGC);

		// the group is only active on the current desktop
		pGC->setActive(true);
	}

	if (!winColor.empty())
		_FreeTellers[i]->setHeaderColor(winColor);

//	updateFreeTellerHeader(*_FreeTellers[i]);
	return _FreeTellers[i];
}

//=================================================================================
void CChatGroupWindow::updateAllFreeTellerHeaders()
{
	for(uint k = 0; k < _FreeTellers.size(); ++k)
	{
		if (_FreeTellers[k])
		{
			updateFreeTellerHeader(*_FreeTellers[k]);
		}
	}
}

//=================================================================================
void CChatGroupWindow::updateFreeTellerHeader(CGroupContainer &ft)
{
	string name = ft.getTitle();
	CCtrlBaseButton *newFriendBut = dynamic_cast<CCtrlBaseButton *>(ft.getCtrl("new_friend"));
	CCtrlBaseButton *ignoreBut = dynamic_cast<CCtrlBaseButton *>(ft.getCtrl("ignore"));
	CCtrlBaseButton *inviteBut = dynamic_cast<CCtrlBaseButton *>(ft.getCtrl("invite"));
	if (newFriendBut)
	{
		newFriendBut->setFrozen(PeopleInterraction.isContactInList(name, 0));
	}
	if (ignoreBut)
	{
		ignoreBut->setFrozen(PeopleInterraction.isContactInList(name, 1));
	}

	if (inviteBut)
	{
		bool isDM = userCanInviteToRingSession();

		inviteBut->setActive(isDM);
		if (isDM)
		{
			inviteBut->setFrozen(false); // TODO Boris : true if player is already invited in anim + do
										 // PeopleInterraction.updateAllFreeTellerHeaders() when list is updated
		}
	}
}

//=================================================================================
void CChatGroupWindow::setActiveFreeTeller(const string &winName, bool bActive)
{
	CGroupContainer *pGC = createFreeTeller(winName);
	if (pGC != nullptr)
		pGC->setActive(bActive);
}

//=================================================================================
string CChatGroupWindow::getFreeTellerName(const std::string &containerID)
{
	uint32 i;
	for (i = 0; i < _FreeTellers.size(); ++i)
	{
		CGroupContainer *pGC = _FreeTellers[i];
		if (pGC->getId() == containerID)
			break;
	}
	if (i == _FreeTellers.size())
		return string();
	return _FreeTellers[i]->getTitle();
}

//=================================================================================
bool CChatGroupWindow::removeFreeTeller(const std::string &containerID)
{
	uint32 i;
	for (i = 0; i < _FreeTellers.size(); ++i)
	{
		CGroupContainer *pGC = _FreeTellers[i];
		if (pGC->getId() == containerID)
			break;
	}
	if (i == _FreeTellers.size())
		return false;
	CInterfaceManager *pIM = CInterfaceManager::getInstance();
	pIM->removeGroupContainerImageFromDesktops(_FreeTellers[i]->getId());

	CInterfaceGroup *pRoot = dynamic_cast<CInterfaceGroup*>(CWidgetManager::getInstance()->getElementFromId("ui:interface"));
	CWidgetManager::getInstance()->unMakeWindow(_FreeTellers[i]);
	pRoot->delGroup (_FreeTellers[i]);
	_FreeTellers[i] = nullptr;
	_FreeTellers.erase(_FreeTellers.begin()+i);
	return true;
}

//=================================================================================
void CChatGroupWindow::removeAllFreeTellers()
{
	while (!_FreeTellers.empty())
	{
		if (_FreeTellers[0])
		{
			removeFreeTeller(_FreeTellers[0]->getId());
		}
		else
		{
			_FreeTellers.erase(_FreeTellers.begin());
		}
	}
}

//=================================================================================
void CChatGroupWindow::saveFreeTeller(NLMISC::IStream &f)
{
	f.serialVersion(3);

	// Save the free teller only if it is present in the friend list to avoid the only-growing situation
	// because free tellers are never deleted in game if we save/load all the free tellers, we just create more
	// and more container.

	uint32 i, nNbFreeTellerSaved = 0;
	for (i = 0; i < _FreeTellers.size(); ++i)
		if (PeopleInterraction.FriendList.getIndexFromName(_FreeTellers[i]->getTitle()) != -1)
			nNbFreeTellerSaved++;

	f.serial(nNbFreeTellerSaved);

	for (i = 0; i < _FreeTellers.size(); ++i)
	{
		CGroupContainer *pGC = _FreeTellers[i];

		if (PeopleInterraction.FriendList.getIndexFromName(pGC->getTitle()) != -1)
		{
			string sTitle = pGC->getTitle();
			f.serial(sTitle);
		}
	}
}

//=================================================================================
void CChatGroupWindow::loadFreeTeller(NLMISC::IStream &f)
{
	sint ver = f.serialVersion(3);

	if (ver == 1)
	{
		// Old serialized FreeTellIdCounter (deprecated with v2).
		uint32 tmp;
		f.serial(tmp);
	}

	uint32 i, nNbFreeTellerSaved = 0;
	f.serial(nNbFreeTellerSaved);

	for (i = 0; i < nNbFreeTellerSaved; ++i)
	{
		if (ver == 1)
		{
			// Old serialized sID (deprecated with v2).
			string sID;
			f.serial(sID);
		}
		string title;
		if (ver < 3)
		{
			ucstring sTitle; // Old UTF-16 serial
			f.serial(sTitle);
			title = sTitle.toUtf8();
		}
		else
			f.serial(title);

		CGroupContainer *pGC = createFreeTeller(title, "");

		// With version 1 all tells are active because windows information have "title based" ids and no "sID based".
		if ((ver == 1) && (pGC != nullptr))
			pGC->setActive(false);
	}
}

//=================================================================================
void CChatGroupWindow::clearMessages(CChatGroup::TGroupType gt, uint32 dynamicChatDbIndex)
{
	// if not correctly init, abort
	if(!_Chat)
		return;

	// get the gl and tab according to filter
	CGroupList *gl;
	CCtrlTabButton *tab;
	getAssociatedSubWindow(gt, dynamicChatDbIndex, gl, tab);

	// delete all text lines
	if(gl != nullptr)
	{
		gl->deleteAllChildren();
	}
	// drop only this tab list's records; other tabs keep theirs
	for (std::deque<CChatLineRecord>::iterator it = _ChatLineRecords.begin(); it != _ChatLineRecords.end();)
	{
		if (it->List == gl)
			it = _ChatLineRecords.erase(it);
		else
			++it;
	}
}

//=================================================================================
void CChatGroupWindow::getAssociatedSubWindow(CChatGroup::TGroupType gt, uint32 dynamicChatDbIndex, CGroupList *&gl, CCtrlTabButton *&tab)
{
	nlassert(_Chat);
	gl = nullptr;
	tab = nullptr;

	switch(gt)
	{
	default:
	case CChatGroup::say:
		gl = dynamic_cast<CGroupList *>(_Chat->getGroup("content:cb:around:text_list"));
		tab = dynamic_cast<CCtrlTabButton*>(_Chat->getCtrl("header_opened:channel_select:tab0"));
		break;
	case CChatGroup::team:
		gl = dynamic_cast<CGroupList *>(_Chat->getGroup("content:cb:team:text_list"));
		tab = dynamic_cast<CCtrlTabButton*>(_Chat->getCtrl("header_opened:channel_select:tab2"));
		break;
	case CChatGroup::guild:
		gl = dynamic_cast<CGroupList *>(_Chat->getGroup("content:cb:guild:text_list"));
		tab = dynamic_cast<CCtrlTabButton*>(_Chat->getCtrl("header_opened:channel_select:tab3"));
		break;
	case CChatGroup::system:
		gl = dynamic_cast<CGroupList *>(_Chat->getGroup("content:cb:sysinfo:text_list"));
		tab = dynamic_cast<CCtrlTabButton*>(_Chat->getCtrl("header_opened:channel_select:tab4"));
		break;
	case CChatGroup::region:
		gl = dynamic_cast<CGroupList *>(_Chat->getGroup("content:cb:region:text_list"));
		tab = dynamic_cast<CCtrlTabButton*>(_Chat->getCtrl("header_opened:channel_select:tab1"));
		break;
	case CChatGroup::dyn_chat:
		{
			// use dynamicChatDbIndex to get the wanted tab button/group
			gl = dynamic_cast<CGroupList *>(_Chat->getGroup(toString("content:cb:dyn_chat%d:text_list", dynamicChatDbIndex)));
			tab = dynamic_cast<CCtrlTabButton*>(_Chat->getCtrl(toString("header_opened:channel_select:tab_array0_%d",dynamicChatDbIndex)));
		}
		break;
	case CChatGroup::universe:
		gl = dynamic_cast<CGroupList *>(_Chat->getGroup("content:cb:universe:text_list"));
		tab = dynamic_cast<CCtrlTabButton*>(_Chat->getCtrl("header_opened:channel_select:tab6"));
		break;
	}
}


////////////////////////
// CChatWindowManager //
////////////////////////

//=================================================================================
CChatWindowManager::CChatWindowManager() : _WindowID(0)
{
}

//=================================================================================
CChatWindowManager::~CChatWindowManager()
{
	for(TChatWindowMap::iterator it = _ChatWindowMap.begin(); it != _ChatWindowMap.end(); ++it)
	{
		delete it->second;
	}
}

//=================================================================================
CChatWindow *CChatWindowManager::createChatWindow(const CChatWindowDesc &desc)
{
	if (getChatWindow(desc.Title))
	{
		return nullptr; // duplicate name encountered
	}
	CChatWindow *w;
	w = new CChatWindow;
	string zeId;
	if (desc.Id.empty())
		zeId = NLMISC::toString("chat_window_id_%d", (int) _WindowID);
	else
		zeId = desc.Id;

	if (w->create(desc, zeId))
	{
		if (desc.Id.empty())
			_WindowID++;

		_ChatWindowMap[desc.Title] = w;

		w->setAHOnActive(desc.AHOnActive);
		w->setAHOnActiveParams(desc.AHOnActiveParams);
		w->setAHOnDeactive(desc.AHOnDeactive);
		w->setAHOnDeactiveParams(desc.AHOnDeactiveParams);
		w->setAHOnCloseButton(desc.AHOnCloseButton);
		w->setAHOnCloseButtonParams(desc.AHOnCloseButtonParams);
		if (!desc.HeaderColor.empty())
			w->setHeaderColor(desc.HeaderColor);

		return w;
	}
	else
	{
		return nullptr;
	}
}

//=================================================================================
CChatWindow *CChatWindowManager::createChatGroupWindow(const CChatWindowDesc &desc)
{
	if (getChatWindow(desc.Title))
	{
		return nullptr; // duplicate name encountered
	}
	CChatGroupWindow *w;
	w = new CChatGroupWindow;
	string zeId;
	if (desc.Id.empty())
		zeId = NLMISC::toString("chat_window_id_%d", (int) _WindowID);
	else
		zeId = desc.Id;

	if (w->create(desc, zeId))
	{
		if (desc.Id.empty())
			_WindowID++;

		_ChatWindowMap[desc.Title] = w;

		w->setAHOnActive(desc.AHOnActive);
		w->setAHOnActiveParams(desc.AHOnActiveParams);
		w->setAHOnDeactive(desc.AHOnDeactive);
		w->setAHOnDeactiveParams(desc.AHOnDeactiveParams);
		w->setAHOnCloseButton(desc.AHOnCloseButton);
		w->setAHOnCloseButtonParams(desc.AHOnCloseButtonParams);
		if (!desc.HeaderColor.empty())
			w->setHeaderColor(desc.HeaderColor);


		// because root group was created from template, element from scrollbar target attribute was not created yet
		CInterfaceGroup *pIG = w->getContainer()->getGroup("header_opened:channel_select");
		if (pIG)
		{
			CCtrlScroll *sb = dynamic_cast<CCtrlScroll*>(w->getContainer()->getCtrl("channel_scroll"));
			if (sb) sb->setTarget(pIG);
		}

		return w;
	}
	else
	{
		return nullptr;
	}
}

//=================================================================================
CChatWindow *CChatWindowManager::getChatWindow(const string &title)
{
	TChatWindowMap::iterator it = _ChatWindowMap.find(title);
	if (it == _ChatWindowMap.end())
		return nullptr;
	else
	{
		nlassert(it->second != NULL);
		return it->second;
	}
}

//=================================================================================
void CChatWindowManager::removeChatWindow(const string &title)
{
	TChatWindowMap::iterator it = _ChatWindowMap.find(title);
	if (it == _ChatWindowMap.end())
	{
		nlwarning("Unknown chat window '%s'", title.c_str());
		return;
	}
	it->second->deleteContainer();
	delete it->second;
	_ChatWindowMap.erase(it);
}

//=================================================================================
CChatWindowManager &CChatWindowManager::getInstance()
{
	static CChatWindowManager instance;
	return instance;
}

//=================================================================================
CChatWindow *CChatWindowManager::getChatWindowFromCaller(CCtrlBase *caller)
{
	// retrieve pointer on the CChatWindow instance associated with the ui
	// find first enclosing group container
	CGroupContainer *father = nullptr;
	while (caller)
	{
		father = dynamic_cast<CGroupContainer *>(caller);
		if (father) break;
		caller = caller->getParent();
	}
	if (!father) return nullptr;

	return  getChatWindow(father->getTitle());
}

//=================================================================================
bool CChatWindowManager::rename(const string &oldName, const string &newName, bool newNameLocalize)
{
	// if (oldName == newName) return true;
	CChatWindow *newWin = getChatWindow(newName);
	if (newWin != nullptr) return false; // target window exists
	TChatWindowMap::iterator it = _ChatWindowMap.find(oldName);
	if (it == _ChatWindowMap.end()) return false;
	_ChatWindowMap[newName] = it->second;
	it->second->getContainer()->setLocalize(newNameLocalize);
	it->second->getContainer()->setTitle(newName);
	_ChatWindowMap.erase(it);
	return true;
}

//=================================================================================
CGroupEditBox *CChatWindow::getEditBox() const
{
	if (!_Chat) return nullptr;
	return dynamic_cast<CGroupEditBox *>(_Chat->getGroup("eb"));
}

//=================================================================================
void CChatWindowManager::removeChatWindow(CChatWindow *cw)
{
	if (!cw) return;
	removeChatWindow(cw->getTitle());
}

//=================================================================================
CChatWindow *CChatWindowManager::getChatWindowByIndex(uint index)
{
	TChatWindowMap::iterator it = _ChatWindowMap.begin();
	while (index--) { ++it; }
	return it->second;
}

/////////////////////
// ACTION HANDLERS //
/////////////////////


// ***************************************************************************************
class CHandlerChatBoxEntry : public IActionHandler
{
public:
	void execute (CCtrlBase *pCaller, const std::string &/* sParams */) NL_OVERRIDE
	{
		CGroupEditBox *pEB = dynamic_cast<CGroupEditBox*>(pCaller);
		if (pEB == nullptr) return;
		string text = pEB->getInputString();
		// If the line is empty, do nothing
		if(text.empty())
			return;


		CChatWindow *chat = getChatWndMgr().getChatWindowFromCaller(pCaller);
		if (!chat)
		{
			nlwarning("No chat box associated with %s", pEB->getId().c_str());
			return;
		}

		// if, it s a command, execute it and don't send the command to the server
		if(text[0] == '/')
		{
			CChatWindow::_ChatWindowLaunchingCommand = chat;
			string cmdWithArgs = text.substr(1);

			// a control tool that drives a client whose content is not trusted may type what it read there: the command
			// would do what the privileged methods of the endpoint are refused for
			if (ClientCtrl::refuseTypedCommand(cmdWithArgs))
			{
				// the warning and the system message say why
			}
			else
			{
				// The line is split into its commands first; the values of the tokens go into the split commands
				std::vector<NLMISC::CParsedCommand> commands;
				if (!CInterfaceManager::parseCommandLineWithTokens(cmdWithArgs, commands, g_log))
				{
					pEB->setInputString(std::string());
					return;
				}

				// The command name is the name of the first command of the line
				string cmd = commands.empty() ? string() : commands[0].CommandName;
				if (NLMISC::ICommand::exists(cmd))
				{
					for (uint i = 0; i < commands.size(); ++i)
						NLMISC::ICommand::executeParsed(commands[i], g_log);
				}
				else
				{
					CInterfaceManager *im = CInterfaceManager::getInstance();
					im->displaySystemInfo(cmd + ": " + CI18N::get("uiCommandNotExists"));
				}
			}
		}
		else
		{
			// Parse any tokens in the text, unless it is a command line: the listener splits it first
			if (!(chat->getListener() && chat->getListener()->msgIsCommandLine()) && !CInterfaceManager::parseTokens(text))
			{
				pEB->setInputString(std::string());
				return;
			}

			if (chat->getListener())
			{
				chat->getListener()->msgEntered(text, chat);
			}
		}
		// Clear input string
		pEB->setInputString (std::string());
		CGroupContainer *gc = static_cast< CGroupContainer* >( pEB->getEnclosingContainer() );

		if (gc)
		{
			// Restore position of enclosing container if it hasn't been moved/scaled/poped by the user
			if (!gc->getTouchFlag(true))
			{
				gc->restorePosition();
			}
		}
	}
};
REGISTER_ACTION_HANDLER(CHandlerChatBoxEntry, "chat_box_entry");



static string getFreeTellerName(CInterfaceElement *pCaller)
{
	if (!pCaller) return string();
	CChatGroupWindow *cgw = PeopleInterraction.getChatGroupWindow();
	if (!cgw) return string();
	CInterfaceGroup *freeTeller = pCaller->getParentContainer();
	if (!freeTeller) return string();
	return cgw->getFreeTellerName( freeTeller->getId() );
}

// ***************************************************************************************
class CHandlerAddTellerToFriendList : public IActionHandler
{
public:
	void execute (CCtrlBase *pCaller, const std::string &/* sParams */) NL_OVERRIDE
	{
		string playerName = ::getFreeTellerName(pCaller);
		if (!playerName.empty())
		{
			sint playerIndex = PeopleInterraction.IgnoreList.getIndexFromName(playerName);
			// if already in friend list, ask to move rather than add
			if (playerIndex != -1)
			{
				PeopleInterraction.askMoveContact(playerIndex, &PeopleInterraction.IgnoreList, &PeopleInterraction.FriendList);
			}
			else
			{
				PeopleInterraction.askAddContact(playerName, &PeopleInterraction.FriendList);
			}
		}
	}
};
REGISTER_ACTION_HANDLER(CHandlerAddTellerToFriendList, "add_teller_to_friend_list");


// ***************************************************************************************
class CHandlerAddTellerToIgnoreList : public IActionHandler
{
public:
	void execute (CCtrlBase *pCaller, const std::string &sParams) NL_OVERRIDE
	{
		CInterfaceManager *im = CInterfaceManager::getInstance();
		std::string callerId = getParam(sParams, "id");
		CInterfaceElement *prevCaller = CWidgetManager::getInstance()->getElementFromId(callerId);
		string playerName = ::getFreeTellerName(prevCaller);
		if (!playerName.empty())
		{
			// if already in friend list, ask to move rather than add
			sint playerIndex = PeopleInterraction.FriendList.getIndexFromName(playerName);
			if (playerIndex != -1)
			{
				PeopleInterraction.askMoveContact(playerIndex, &PeopleInterraction.FriendList, &PeopleInterraction.IgnoreList);
			}
			else
			{
				PeopleInterraction.askAddContact(playerName, &PeopleInterraction.IgnoreList);
			}
			if (pCaller)
			{
				CInterfaceGroup *win = prevCaller->getParentContainer();
				if (win)
				{
					static_cast< CGroupContainer* >( win )->setActive(false);
				}
			}
		}
	}
};
REGISTER_ACTION_HANDLER(CHandlerAddTellerToIgnoreList, "add_teller_to_ignore_list");

// ***************************************************************************************
class CHandlerInviteToRingSession : public IActionHandler
{
public:
	void execute (CCtrlBase *pCaller, const std::string &/* sParams */) NL_OVERRIDE
	{
		string playerName = ::getFreeTellerName(pCaller);
		if (!playerName.empty())
		{
			// ask the SBS to invite the character in the session, and wait for the answer: the session manager
			// can refuse (the character is already invited, a newcomer or free trial rule, a scenario that is
			// not started). The player is told a refusal, and the other player is told nothing. An invitation
			// that is granted is told to both, and the list of the characters of the session is asked for again.
			CSessionBrowserImpl::getInstance().inviteCharacterByNameAndWait(playerName, pCaller);
		}
	}
};
REGISTER_ACTION_HANDLER(CHandlerInviteToRingSession, "invite_to_ring_session");

// ***************************************************************************************
// The buttons in the header of the tell windows are set again: the INVITE button depends on the mode of the
// Ring editor, whose scripts run this at each change of mode (r2:onModeChanged).
class CHandlerUpdateFreeTellerHeaders : public IActionHandler
{
public:
	void execute (CCtrlBase * /* pCaller */, const std::string &/* sParams */) NL_OVERRIDE
	{
		PeopleInterraction.updateAllFreeTellerHeaders();
	}
};
REGISTER_ACTION_HANDLER(CHandlerUpdateFreeTellerHeaders, "update_free_teller_headers");

