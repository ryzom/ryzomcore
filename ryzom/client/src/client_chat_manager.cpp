// Ryzom - MMORPG Framework <http://dev.ryzom.com/projects/ryzom/>
// Copyright (C) 2010-2017  Winch Gate Property Limited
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



#include "stdpch.h"

#include "game_share/generic_xml_msg_mngr.h"
#include "game_share/msg_client_server.h"

#include "client_chat_manager.h"
#include "net_manager.h"
#include "nel/gui/group_paragraph.h"
#include "nel/gui/group_list.h"
#include "interface_v3/interface_manager.h"
#include "interface_v3/people_interraction.h"
#include "interface_v3/chat_text_manager.h"
#include "interface_v3/chat_link_ui.h"
#include "string_manager_client.h"
#include "entity_cl.h"
#include "nel/gui/action_handler.h"
#include "entities.h"
#include "nel/gui/group_editbox.h"
#include "permanent_ban.h"
#include "global.h"
#include "nel/gui/ctrl_text_button.h"
#include "nel/gui/group_tab.h"
#include "string_manager_client.h"

#include "game_share/generic_xml_msg_mngr.h"
#include "game_share/msg_client_server.h"
#include "game_share/chat_group.h"
#include "interface_v3/skill_manager.h"

#include "misc.h"
#include "client_cfg.h"
#include "client_ctrl.h"
#include "commands.h"

using namespace std;
using namespace NLMISC;






extern CGenericXmlMsgHeaderManager GenericMsgHeaderMngr;
extern CClientChatManager	ChatMngr;
extern CLog					g_log;
extern CEntityManager		EntitiesMngr;

// ***************************************************************************
static bool readChatMessageTrailer(CBitMemStream &stream, CChatMessageTrailer &trailer)
{
	// Legacy impulses may end with padding bits; a trailer needs a full version byte.
	if (stream.getPosInBit() + 8 > stream.length() * 8)
		return false;
	try
	{
		stream.serial(trailer);
		return trailer.Message.isValid();
	}
	catch (const NLMISC::Exception &)
	{
		return false;
	}
}


//#ifdef OLD_STRING_SYSTEM
//
//bool CNetworkString::getString (ucstring &result, CClientChatManager *mng) // OLD
//{
//	result = StaticString + " / ";
//	for (uint i = 0; i < Args.size(); i++)
//	{
//		result += " ";
//		result += toString (Args[i]);
//
//		CDynamicStringInfos *res = mng->getDynamicDB().getDynamicStringInfos ((uint32)Args[i]);
//		if (res != NULL)
//		{
//			result += " ";
//			result += res->Str;
//		}
//	}
//
//	//nlinfo ("%s", result.c_str());
//
//	return mng->getString (result, Args, StaticString);
//}
//
//void CNetworkString::setString (const ucstring &staticStringId, CClientChatManager *mng) // OLD
//{
//	CBitMemStream bms;
//	mng->getStaticDB().getInfos(staticStringId, StaticString, bms);
//}
//
////-----------------------------------------------
////	add
////
////-----------------------------------------------
//uint32 CChatDynamicDatabase::add( uint32 index, ucstring& ucstr, vector<bool>& code ) // OLD
//{
//	nlinfo ("receive dynamic string association '%d' '%s'", index, ucstr.toString().c_str());
//
//	map<ucstring, uint32>::iterator itIdx = _StringToIndex.find( ucstr ); // OLD
//	if( itIdx == _StringToIndex.end() )
//	{
//		map<uint32,CDynamicStringInfos *>::iterator itStr = _Data.find( index );
//		if( itStr == _Data.end() )
//		{
//			CDynamicStringInfos * dynInfosTmp = new CDynamicStringInfos();
//			dynInfosTmp->Index = index;
//			dynInfosTmp->Associated = true;
//
//			// display the index number
//			//dynInfosTmp->Str = toString((uint32)index);
//			//dynInfosTmp->Str += " ";
//			dynInfosTmp->Str = ucstr;
//
//			if( !code.empty() )
//			{
//				_Huffman.add( ucstr, code );
//				dynInfosTmp->IsHuffman = true;
//			}
//			else
//			{
//				dynInfosTmp->IsHuffman = false;
//			}
//
//			_Data.insert( make_pair(index,dynInfosTmp) );
//			_StringToIndex.insert( make_pair(ucstr,index) );
//
//			return index;
//		}
//		else
//		{
//			// we already insert a fake entry usign getInfos(), now we set the good value
//
//			// display the index number
//			//(*itStr).second->Str = toString((uint32)index);
//			//(*itStr).second->Str += " ";
//			(*itStr).second->Str = ucstr;
//			(*itStr).second->Associated = true;
//
//			if( !code.empty() )
//			{
//				_Huffman.add( ucstr, code );
//			}
//			return index;
//		}
//	}
//	else
//	{
//		nlwarning("<CChatDynamicDatabase::add> the entry %s already exists",ucstr.toString().c_str());
//		return 0;
//	}
//
//} // add //
//
//
//
//
////-----------------------------------------------
////	decodeString
////
////-----------------------------------------------
//void CChatDynamicDatabase::decodeString( ucstring& str, CBitMemStream& bms ) // OLD
//{
//	_Huffman.getId( str, bms );
//
//} // decodeString //
//
////-----------------------------------------------
////	getDynamicStringInfos
////
////-----------------------------------------------
//CDynamicStringInfos * CChatDynamicDatabase::getDynamicStringInfos( uint32 index )
//{
//	if( index == 0 )
//	{
//		nldebug("<CChatDynamicDatabase::getInfos> The index 0 is not a valid index");
//		return NULL;
//	}
//	map< uint32, CDynamicStringInfos *>::iterator itData = _Data.find( index );
//	if( itData != _Data.end() )
//	{
//		return (*itData).second;
//	}
//	else
//	{
//		CDynamicStringInfos * infos = new CDynamicStringInfos();
//		if( infos )
//		{
//			_Data.insert( make_pair(index,infos) );
//			return infos;
//		}
//		else
//		{
//			nlwarning("<CChatDynamicDatabase::getInfos> new infos allocation failed for string %d",index);
//			return NULL;
//		}
//	}
//
//} // getDynamicStringInfos //
//
//
//
//
////-----------------------------------------------
////	~CChatDynamicDatabase
////
////-----------------------------------------------
//CChatDynamicDatabase::~CChatDynamicDatabase()
//{
//	map< uint32, CDynamicStringInfos *>::iterator itData;
//	for( itData = _Data.begin(); itData != _Data.end(); ++itData )
//	{
//		delete (*itData).second;
//	}
//
//} // ~CChatDynamicDatabase //
//
//#endif

//-----------------------------------------------
//	ctor
//
//-----------------------------------------------
CClientChatManager::CClientChatManager()
{
	_ChatMode = (uint8) CChatGroup::nbChatMode;
	_ChatDynamicChannelId = 0;
	_NumTellPeople = 0;
	_MaxNumTellPeople = 5;

	// default to NULL
	for(uint i=0;i<CChatGroup::MaxDynChanPerPlayer;i++)
	{
		_DynamicChannelNameLeaf[i] = nullptr;
		_DynamicChannelIdLeaf[i] = nullptr;
		_DynamicChannelIdCache[i]= DynamicChannelEmptyId;
	}
}

//-------------------------------------------------------
const string *CClientChatManager::cycleLastTell()
{
	if (_TellPeople.empty()) return nullptr;
	_TellPeople.push_front(_TellPeople.back());
	_TellPeople.pop_back();
	return &(_TellPeople.front());
}

//-------------------------------------------------------
void CClientChatManager::setTellListSize(uint numPeople)
{
	if (numPeople <= _NumTellPeople)
	{
		for(uint k = 0; k < (_NumTellPeople - numPeople); ++k)
		{
			_TellPeople.pop_front();
		}
		_NumTellPeople = numPeople;
	}
	_MaxNumTellPeople = numPeople;
}

//-----------------------------------------------
//	init
//
//-----------------------------------------------
void CClientChatManager::init( const string& /* staticDBFileName */ )
{
//#ifdef OLD_STRING_SYSTEM //
//// temp
//	_StaticDB.load( staticDBFileName );
//#endif

} // init //



//-----------------------------------------------
//	chat
//
//-----------------------------------------------
void CClientChatManager::chat( const string& strIn, bool isChatTeam )
{
	// Truncate to what the server accepts
	ucstring str = NLMISC::truncateUtf16(ucstring(strIn), CChatGroup::MaxClientTextLength); // FIXME: UTF-8 (serial)

	// send str to IOS
	CBitMemStream bms;
	const char *msgType;

	if (isChatTeam)
	{
		if (NLGUI::CDBManager::getInstance()->getDbProp("SERVER:GROUP:0:PRESENT")->getValueBool())
			msgType = "STRING:CHAT_TEAM";
		else
			return;		// don't display team chat message if there is no team chat
	}
	else
		msgType = "STRING:CHAT";

	if( GenericMsgHeaderMngr.pushNameToStream(msgType,bms) )
	{
		bms.serial( str ); // FIXME: UTF-8 (serial)
		NetMngr.push( bms );
		//nlinfo("impulseCallBack : %s %s sent", msgType.c_str(), str.toString().c_str());
	}
	else
	{
		nlwarning("<CClientChatManager::chat> unknown message name : %s", msgType);
	}

	if (UserEntity != nullptr) UserEntity->setAFK(false);

} // chat //

//-----------------------------------------------
//	chat
//
//-----------------------------------------------
bool CClientChatManager::chat(const CChatMessageRequest &request, bool isChatTeam)
{
	CChatGroup::TGroupType group = isChatTeam ? CChatGroup::team :
		static_cast<CChatGroup::TGroupType>(_ChatMode);
	TChanID dynamicChannelId = group == CChatGroup::dyn_chat ?
		_ChatDynamicChannelId : NLMISC::CEntityId::Unknown;
	return chat(request, group, dynamicChannelId);
}

//-----------------------------------------------
//	chat
//
//-----------------------------------------------
bool CClientChatManager::chat(const CChatMessageRequest &request,
	CChatGroup::TGroupType group, TChanID dynamicChannelId)
{
	if (!request.isValid())
		return false;
	if (group == CChatGroup::arround)
		group = CChatGroup::say;
	if (group == CChatGroup::team &&
		!NLGUI::CDBManager::getInstance()->getDbProp("SERVER:GROUP:0:PRESENT")->getValueBool())
		return false;
	std::string receiver;
	if (!CHAT_MESSAGE::isValidTarget(group, dynamicChannelId, receiver))
		return false;
	if (!sendChatShare(group, dynamicChannelId, receiver, request))
		return false;

	if (UserEntity != nullptr) UserEntity->setAFK(false);
	return true;
}

//-----------------------------------------------
//	sendChatShare
//
//-----------------------------------------------
bool CClientChatManager::sendChatShare(CChatGroup::TGroupType group, TChanID dynamicChannelId,
	string receiver, const CChatMessageRequest &request)
{
	CBitMemStream bms;
	if (!GenericMsgHeaderMngr.pushNameToStream("STRING:CHAT_SHARE", bms))
	{
		nlwarning("<CClientChatManager::sendChatShare> unknown message name: STRING:CHAT_SHARE");
		return false;
	}
	uint8 targetGroup = (uint8)group;
	bms.serial(targetGroup);
	bms.serial(dynamicChannelId);
	bms.serial(receiver);
	CChatMessageRequest message = request;
	bms.serial(message);
	NetMngr.push(bms);

	getChatTextMngr().clearSentInput(request.ClientRequestId);
	return true;
}


//-----------------------------------------------
//	tell
//
//-----------------------------------------------
void CClientChatManager::tell( const string& receiverIn, const string& strIn )
{
	// Truncate the receiver to 255 chars max, and the text to what the server accepts
	string		receiver= receiverIn.substr(0,255); // FIXME: UTF-8 (serial)
	ucstring str = NLMISC::truncateUtf16(ucstring(strIn), CChatGroup::MaxClientTextLength); // FIXME: UTF-8 (serial)

	// *** send str
	CBitMemStream bms;
	const char *msgType = "STRING:TELL";
	if( GenericMsgHeaderMngr.pushNameToStream(msgType,bms) )
	{
		bms.serial( receiver );
		bms.serial( str ); // FIXME: UTF-8
		NetMngr.push( bms );
		//nlinfo("impulseCallBack : %s %s %s sent", msgType.c_str(), receiver.c_str(), str.toString().c_str());
	}
	else
	{
		nlwarning("<CClientChatManager::tell> unknown message name : STRING:TELL");
	}


	updateTellList(receiver);

	// tell => the user is no more AFK.
	if (UserEntity != nullptr) UserEntity->setAFK(false);

} // tell //

//-----------------------------------------------
//	tell
//
//-----------------------------------------------
bool CClientChatManager::tell(const string &receiverIn, const CChatMessageRequest &request)
{
	if (!request.isValid())
		return false;
	string receiver = receiverIn.substr(0, CHAT_MESSAGE::MaxReceiverLength);
	CChatGroup::TGroupType group = CChatGroup::tell;
	TChanID dynamicChannelId = NLMISC::CEntityId::Unknown;
	if (!CHAT_MESSAGE::isValidTarget(group, dynamicChannelId, receiver))
		return false;
	if (!sendChatShare(group, dynamicChannelId, receiver, request))
		return false;

	updateTellList(receiver);
	if (UserEntity != nullptr) UserEntity->setAFK(false);
	return true;
}

//-----------------------------------------------
//	tellShared
//
//-----------------------------------------------
bool CClientChatManager::tellShared(const string &receiver, const string &text)
{
	// A banned client does not show what the server sends, so its own line would be missing
	if (ClientCfg.Local || PermanentlyBanned)
		return false;
	CChatMessageRequest request;
	request.Text.fromUtf8(text);
	if (request.Text.size() > CHAT_MESSAGE::MaxTextLength)
	{
		// Same limit as the plain tell, without cutting a surrogate pair in two
		const bool splitsPair = (request.Text[CHAT_MESSAGE::MaxTextLength - 1] & 0xFC00) == 0xD800;
		request.Text.resize(CHAT_MESSAGE::MaxTextLength - (splitsPair ? 1 : 0));
	}
	return tell(receiver, request);
}

//-----------------------------------------------
//	updateTellList
//
//-----------------------------------------------
void CClientChatManager::updateTellList(const string &receiver)
{
	// *** manage list of last telled people
	// remove the telled people from list (if present)
	std::list<string>::iterator it = _TellPeople.begin();
	while(it != _TellPeople.end())
	{
		if (*it == receiver)
		{
			it = _TellPeople.erase(it);
			nlassert(_NumTellPeople != 0);
			-- _NumTellPeople;
		}
		else
		{
			++it;
		}
	}

	// readd to back of the list (most recent telled people)
	_TellPeople.push_back(receiver);
	++ _NumTellPeople;

	// if too much people, remove the older one
	if (_NumTellPeople > _MaxNumTellPeople)
	{
		-- _NumTellPeople;
		_TellPeople.pop_front();
	}

}



//-----------------------------------------------
//	filter
//
//-----------------------------------------------
void CClientChatManager::filter( uint8 filter )
{
	CBitMemStream bms;
	const char *msgType = "STRING:FILTER";
	if( GenericMsgHeaderMngr.pushNameToStream(msgType,bms) )
	{
		bms.serial( filter );
		NetMngr.push( bms );
		//nlinfo("impulseCallBack : %s %d sent", msgType.c_str(), filter);
	}
	else
	{
		nlwarning("<CClientChatManager::filter> unknown message name : STRING:FILTER");
	}

	if (UserEntity != nullptr) UserEntity->setAFK(false);

} // filter //



//-----------------------------------------------
//	setChatMode
//
//-----------------------------------------------
void CClientChatManager::setChatMode(CChatGroup::TGroupType group, TChanID dynamicChannelId)
{
	uint8 mode = group;
	 // mode really changed ?
	if (mode == _ChatMode && dynamicChannelId==_ChatDynamicChannelId) return;

	// Chat team don't need swap mode
	if (group != CChatGroup::team)
	{
		CBitMemStream bms;
		const char *msgType = "STRING:CHAT_MODE";
		if( GenericMsgHeaderMngr.pushNameToStream(msgType,bms) )
		{
			bms.serial( mode );
			bms.serial( dynamicChannelId );
			NetMngr.push( bms );
			//nlinfo("impulseCallBack : %s %d sent", msgType.c_str(), mode);
		}
		else
		{
			nlwarning("<CClientChatManager::setChatMode> unknown message name : STRING:CHAT_MODE");
		}
	}

	// update cache
	_ChatMode = mode;
	_ChatDynamicChannelId = dynamicChannelId;

	if (UserEntity != nullptr) UserEntity->setAFK(false);

} // filter //

/// Reset the chat mode to force the client to resend it. Used during far TP.
void CClientChatManager::resetChatMode()
{
	_ChatMode = (uint8)CChatGroup::nbChatMode;
}


// ***************************************************************************
void CClientChatManager::processTellString(NLMISC::CBitMemStream& bms, IChatDisplayer &chatDisplayer)
{
	CChatMsg chatMsg;

	// Serial. For tell message, there is no chat mode, coz we know we are in tell mode !
	bms.serial (chatMsg.CompressedIndex);
	bms.serial (chatMsg.SenderNameId);
	bms.serial (chatMsg.Content); // FIXME: UTF-8 (serial)

	if (PermanentlyBanned) return;
	CChatMessageTrailer trailer;
	if (readChatMessageTrailer(bms, trailer) &&
		(trailer.OwnTell ? !trailer.TellTarget.empty() : trailer.TellTarget.empty()))
	{
		const string sender = trailer.OwnTell ? trailer.TellTarget.toUtf8() : trailer.Message.SenderName.toUtf8();
		displayOrBufferChatMessage(CChatMsgNode(chatMsg.CompressedIndex, sender, CChatGroup::tell,
			CEntityId::Unknown, trailer.OwnTell, trailer.Message), chatDisplayer);
		return;
	}

	chatMsg.ChatMode = (uint8) CChatGroup::tell;

	// If !complete, wait
	string senderStr;
	bool	complete = true;
	complete &= STRING_MANAGER::CStringManagerClient::instance()->getString(chatMsg.SenderNameId, senderStr);
	if (!complete)
	{
		_ChatBuffer.push_back(CChatMsgNode(chatMsg, true));
		nldebug("<impulseTell> Received TELL, put in buffer : waiting association");
		return;
	}

	// display
	string	ucstr;
	buildTellSentence(senderStr, chatMsg.Content.toUtf8(), ucstr);
	chatDisplayer.displayTell(/*chatMsg.CompressedIndex, */ucstr, senderStr, chatMsg.Content.toUtf8());
}

// ***************************************************************************
void CClientChatManager::processFarTellString(NLMISC::CBitMemStream& bms, IChatDisplayer &chatDisplayer)
{
	CFarTellMsg farTellMsg;

	// Serial. For far tell message, there is no chat mode nor sender index, and the sender is a string literal!
	farTellMsg.serial(bms);

	if (PermanentlyBanned) return;
	CChatMessageTrailer trailer;
	if (readChatMessageTrailer(bms, trailer) && !trailer.OwnTell && trailer.TellTarget.empty())
	{
		displayOrBufferChatMessage(CChatMsgNode(0xFFFFF, farTellMsg.SenderName.toUtf8(), CChatGroup::tell,
			CEntityId::Unknown, false, trailer.Message), chatDisplayer);
		return;
	}

	// display
	string	ucstr;
	buildTellSentence(farTellMsg.SenderName.toUtf8(), farTellMsg.Text.toUtf8(), ucstr);
	chatDisplayer.displayTell(/*chatMsg.CompressedIndex, */ucstr, farTellMsg.SenderName.toUtf8(), farTellMsg.Text.toUtf8());
}


// ***************************************************************************
void	CClientChatManager::processChatString( NLMISC::CBitMemStream& bms, IChatDisplayer &chatDisplayer)
{
	// before displaying anything, must ensure dynamic channels are up to date
	// NB: only processChatString() have to do this. Other methods cannot be in dyn_chat mode
	updateDynamicChatChannels(chatDisplayer);

	// serial
	CChatMsg chatMsg;
	bms.serial( chatMsg );
	CChatMessageTrailer trailer;
	if (readChatMessageTrailer(bms, trailer) && !trailer.OwnTell && trailer.TellTarget.empty())
	{
		const CChatGroup::TGroupType trailerMode = (CChatGroup::TGroupType)chatMsg.ChatMode;
		if (trailerMode < CChatGroup::nbChatMode &&
			CHAT_MESSAGE::isValidTarget(trailerMode, chatMsg.DynChatChanID, string()))
		{
			if (PermanentlyBanned) return;
			displayOrBufferChatMessage(CChatMsgNode(chatMsg.CompressedIndex, trailer.Message.SenderName.toUtf8(),
				trailerMode, chatMsg.DynChatChanID, false, trailer.Message), chatDisplayer);
			return;
		}
	}
	CChatGroup::TGroupType	type = static_cast<CChatGroup::TGroupType>(chatMsg.ChatMode);
	string	senderStr;

	bool complete = true;
	complete &= STRING_MANAGER::CStringManagerClient::instance()->getString(chatMsg.SenderNameId, senderStr);

	if (type == CChatGroup::dyn_chat)
	{
		// retrieve the DBIndex from the dynamic chat id
		sint32 dbIndex = ChatMngr.getDynamicChannelDbIndexFromId(chatMsg.DynChatChanID);
		// if the client database is not yet up to date, put the chat message in buffer
		if (dbIndex < 0)
			complete = false;
	}

	// if !complete, wait
	if (!complete)
	{
		_ChatBuffer.push_back(CChatMsgNode(chatMsg, false));
		//nldebug("<impulseChat> Received CHAT, put in buffer : waiting association");
		return;
	}

	// display
	string	ucstr;
	buildChatSentence(chatMsg.CompressedIndex, senderStr, chatMsg.Content.toUtf8(), type, ucstr);
	chatDisplayer.displayChat(chatMsg.CompressedIndex, ucstr, chatMsg.Content.toUtf8(), type, chatMsg.DynChatChanID, senderStr);
}

// ***************************************************************************
bool CClientChatManager::isChatMessageReady(const CChatMsgNode &chatMessage)
{
	if (chatMessage.ChatMode == CChatGroup::dyn_chat &&
		getDynamicChannelDbIndexFromId(chatMessage.DynChatChanID) < 0)
		return false;

	const CChatMessage &message = chatMessage.SharedMessage;
	if (CHAT_MESSAGE::isReaction(message))
	{
		// A reaction waits for its message, which may still wait for an item name.
		for (std::list<CChatMsgNode>::const_iterator it = _ChatBuffer.begin(); it != _ChatBuffer.end(); ++it)
			if (it->UseSharedMessage && it->SharedMessage.MessageId == message.Parts[0].ReactionValue.MessageId)
				return false;
		return true;
	}

	// Shared items carry receiver string ids; wait until their names are known.
	STRING_MANAGER::CStringManagerClient *stringManager = STRING_MANAGER::CStringManagerClient::instance();
	const std::vector<CChatMessagePart> *partLists[] = { &message.Parts, &message.TranslatedParts, &message.Quote.Parts };
	std::string value;
	for (uint list = 0; list < 3; ++list)
	{
		for (std::vector<CChatMessagePart>::const_iterator it = partLists[list]->begin(); it != partLists[list]->end(); ++it)
		{
			if (it->Type != CChatMessagePart::Item)
				continue;
			if (it->ItemValue.NameId != 0 && !stringManager->getDynString(it->ItemValue.NameId, value))
				return false;
			if (it->ItemValue.Info.CreatorName != 0 &&
				!stringManager->getString(it->ItemValue.Info.CreatorName, value))
				return false;
		}
	}
	return true;
}

// ***************************************************************************
void CClientChatManager::displayOrBufferChatMessage(const CChatMsgNode &chatMessage, IChatDisplayer &chatDisplayer)
{
	if (isChatMessageReady(chatMessage))
		displayChatMessage(chatMessage, chatDisplayer);
	else
		_ChatBuffer.push_back(chatMessage);
}

// ***************************************************************************
void CClientChatManager::displayChatMessage(const CChatMsgNode &chatMessage, IChatDisplayer &chatDisplayer)
{
	if (CHAT_MESSAGE::isReaction(chatMessage.SharedMessage))
	{
		getChatTextMngr().applyReaction(chatMessage.SharedMessage);
		return;
	}
	const CChatGroup::TGroupType chatMode = (CChatGroup::TGroupType)chatMessage.ChatMode;
	std::string prefix;
	if (chatMode == CChatGroup::tell)
	{
		if (chatMessage.OwnTell)
		{
			// The chat log gets this prefix, with the marker the client's own tell lines always had
			prefix = string(CHARACTER_TITLE::isCsrTitle(UserEntity->getTitleRaw()) ? "(CSR) " : "") + CI18N::get("youTellPlayer");
			strFindReplace(prefix, "%name", CEntityCL::removeTitleAndShardFromName(chatMessage.Sender));
			prefix += ": ";
		}
		else
			buildTellSentence(chatMessage.Sender, std::string(), prefix);
		chatDisplayer.displayTellMessage(prefix, chatMessage.SharedMessage, chatMessage.Sender, chatMessage.OwnTell);
	}
	else
	{
		buildChatSentence(chatMessage.CompressedIndex, chatMessage.Sender, std::string(), chatMode, prefix);
		std::string sender = chatMessage.Sender;
		chatDisplayer.displayChatMessage(chatMessage.CompressedIndex, prefix, chatMessage.SharedMessage,
			chatMode, chatMessage.DynChatChanID, sender);
	}
}


// ***************************************************************************
void CClientChatManager::processTellString2(NLMISC::CBitMemStream& bms, IChatDisplayer &chatDisplayer)
{
	// serial
	CChatMsg2 chatMsg;
	chatMsg.ChatMode = CChatGroup::tell;
	bms.serial(chatMsg.CompressedIndex);
	bms.serial(chatMsg.SenderNameId);
	bms.serial(chatMsg.PhraseId);

	// if !complete, wait
	string senderStr;
	string rawMessage;
	bool	complete = true;
	complete &= STRING_MANAGER::CStringManagerClient::instance()->getString(chatMsg.SenderNameId, senderStr);
	complete &= STRING_MANAGER::CStringManagerClient::instance()->getDynString(chatMsg.PhraseId, rawMessage);
	if (!complete)
	{
		_ChatBuffer.push_back(CChatMsgNode(chatMsg, true));
		nldebug("<impulseTell> Received TELL, put in buffer : waiting association");
		return;
	}

	// display
	string	ucstr;
	buildTellSentence(senderStr, rawMessage, ucstr);
	chatDisplayer.displayTell(/*chatMsg.CompressedIndex, */ucstr, senderStr, rawMessage);
}


// ***************************************************************************
void CClientChatManager::processChatString2(NLMISC::CBitMemStream& bms, IChatDisplayer &chatDisplayer)
{
	CChatMsg2 chatMsg;
	bms.serial( chatMsg );
	if (PermanentlyBanned) return;
	CChatGroup::TGroupType	type = static_cast<CChatGroup::TGroupType>(chatMsg.ChatMode);
	string	senderStr;
	string	rawMessage;

	// here, the type cannot be dyn_chat (no DynChatId in the message) => discard
	if(type==CChatGroup::dyn_chat)
	{
		nlwarning("Client don't support dyn_chat with CChatMsg2 messages => '%x' aborted", chatMsg.PhraseId);
		return;
	}

	// if !complete, wait
	bool	complete = true;
	complete &= STRING_MANAGER::CStringManagerClient::instance()->getString(chatMsg.SenderNameId, senderStr);
	complete &= STRING_MANAGER::CStringManagerClient::instance()->getDynString(chatMsg.PhraseId, rawMessage);
	if (!complete)
	{
		_ChatBuffer.push_back(CChatMsgNode(chatMsg, false));
		//nldebug("<impulseChat> Received CHAT, put in buffer : waiting association");
		return;
	}

	rawMessage += " ";
	rawMessage += chatMsg.CustomTxt.toUtf8();

	// display
	string	ucstr;
	buildChatSentence(chatMsg.CompressedIndex, senderStr, rawMessage, type, ucstr);
	chatDisplayer.displayChat(chatMsg.CompressedIndex, ucstr, rawMessage, type, CEntityId::Unknown, senderStr);
}

// ***************************************************************************
void CClientChatManager::processChatStringWithNoSender( NLMISC::CBitMemStream& bms, CChatGroup::TGroupType type, IChatDisplayer &chatDisplayer)
{
	nlassert(type!=CChatGroup::dyn_chat);

	// serial
	CChatMsg2 chatMsg;
	uint32 phraseID;
	bms.serial(phraseID);
	if (PermanentlyBanned) return;
	chatMsg.CompressedIndex = INVALID_DATASET_INDEX;
	chatMsg.SenderNameId = 0;
	chatMsg.ChatMode = type;
	chatMsg.PhraseId = phraseID;
	string ucstr;

	// if !complete, wait
	bool	complete = STRING_MANAGER::CStringManagerClient::instance()->getDynString(chatMsg.PhraseId, ucstr);
	if (!complete)
	{
		_ChatBuffer.push_back(CChatMsgNode(chatMsg, false));
		//nldebug("<impulseDynString> Received CHAT, put in buffer : waiting association");
		return;
	}

	// diplay
	string senderName;
	chatDisplayer.displayChat(INVALID_DATASET_INDEX, ucstr, ucstr, type, CEntityId::Unknown, senderName);
}

// ***************************************************************************
void CClientChatManager::flushBuffer(IChatDisplayer &chatDisplayer)
{
	// before displaying anything, must ensure dynamic channels are up to date
	updateDynamicChatChannels(chatDisplayer);

	// **** Process waiting messages
	{
		list<CChatMsgNode>::iterator itMsg;
		for( itMsg = _ChatBuffer.begin(); itMsg != _ChatBuffer.end(); )
		{
			if (itMsg->UseSharedMessage)
			{
				if (!isChatMessageReady(*itMsg))
				{
					++itMsg;
					continue;
				}
				displayChatMessage(*itMsg, chatDisplayer);
				list<CChatMsgNode>::iterator itTmp = itMsg++;
				_ChatBuffer.erase(itTmp);
				continue;
			}

			CChatGroup::TGroupType	type = static_cast<CChatGroup::TGroupType>(itMsg->ChatMode);
			string sender, content;

			// all strings received?
			bool complete = true;
			if (itMsg->SenderNameId != 0)
				complete &= STRING_MANAGER::CStringManagerClient::instance()->getString(itMsg->SenderNameId, sender);
			if(itMsg->UsePhraseId)
				complete &= STRING_MANAGER::CStringManagerClient::instance()->getDynString(itMsg->PhraseId, content);
			else
				content= itMsg->Content.toUtf8();

			if (type == CChatGroup::dyn_chat)
			{
				// retrieve the DBIndex from the dynamic chat id
				sint32 dbIndex = ChatMngr.getDynamicChannelDbIndexFromId(itMsg->DynChatChanID);
				// if the client database is not yet up to date, leave the chat message in buffer
				if (dbIndex < 0)
					complete = false;
			}

			// if complete, process
			if (complete)
			{
				string ucstr;
				if (itMsg->SenderNameId == 0)
				{
					ucstr = content;
				}
				else
				{
					if(itMsg->DisplayAsTell)
						buildTellSentence(sender, content, ucstr);
					else
						buildChatSentence(itMsg->CompressedIndex, sender, content, type, ucstr);
				}

				// display
				if(itMsg->DisplayAsTell)
					chatDisplayer.displayTell(/*itMsg->CompressedIndex, */ucstr, sender, content);
				else
					chatDisplayer.displayChat(itMsg->CompressedIndex, ucstr, content, type, itMsg->DynChatChanID, sender);

				list<CChatMsgNode>::iterator itTmp = itMsg++;
				_ChatBuffer.erase( itTmp );
			}
			else
			{
				++itMsg;
			}
		}
	}
} // flushBuffer //




//-----------------------------------------------
//	getString
//
//-----------------------------------------------
string CClientChatManager::getString( CBitMemStream& bms, string& ucstr )
{

	// deal with parameters
	uint32 dynParamIdx = 0;
	bool dynParamSearch = true;
	char chTmp[1024];
	while( dynParamSearch )
	{
		// search if a parameter exists in the string
		sprintf(chTmp,"$%d",dynParamIdx);
		string ucstrTmp( chTmp );
		string::size_type idx = ucstr.find(ucstrTmp);

		// if there's a parameter in the string
		if( idx != string::npos )
		{
			char c = (char)ucstr[idx+ucstrTmp.size()];
			switch( c )
			{
				// parameter is an entry in the dynamic database
				case 'e':
				{
					bool huff;
					bms.serialBit(huff);
					const string dynStr("???");
					if( huff )
					{
						nldebug("<CClientChatManager::getString> receiving huffman dynamic parameter in static string");
//						#ifdef OLD_STRING_SYSTEM
//							_DynamicDB.decodeString( dynStr, bms );
//						#endif
					}
					else
					{
						//if( (sint32)bms.length()*8 - bms.getPosInBit() >= 32 )
						{
							uint32 nameIndex;
							bms.serial(nameIndex);
//							#ifdef OLD_STRING_SYSTEM
//								dynStr = _DynamicDB.getDynamicStringInfos(nameIndex)->Str;
//							#endif
						}
					}
					ucstr.replace( idx, ucstrTmp.size()+1, dynStr );
				}
				break;

				// parameter is a string
				case 's':
				{
					string dynStr;
					bms.serial( dynStr );
					ucstr.replace( idx, ucstrTmp.size()+1, dynStr );
				}
				break;

				// parameter is an unsigned integer
				case 'u':
				{
					uint32 nb;
					bms.serial( nb );
					ucstr.replace( idx, ucstrTmp.size()+1, toString(nb) );
				}
				break;
				/*
				case 'u':
				{
					uint i = idx + strTmp.size() + 1;
					string bitCountStr;
					while( isdigit(str[i]) )
					{
						bitCountStr += str[i];
						i++;
					}
					nlassert( !bitCountStr.empty() );
					uint32 bitCount;
					fromString(bitCountStr, bitCount);
					nlassert( bitCount <= 64 );
					uint64 nb;
					bms.serial( nb, bitCount );
					str.replace( idx, strTmp.size() + 1 + bitCountStr.size(), toString(nb) );
				}
				break;
				*/
				// parameter is a signed integer
				case 'i':
				{
					sint32 nb;
					bms.serial( nb );
					ucstr.replace( idx, ucstrTmp.size()+1, toString(nb) );
				}
				break;
				/*
				case 'i':
				{
					uint i = idx + strTmp.size() + 1;
					string bitCountStr;
					while( isdigit(str[i]) )
					{
						bitCountStr += str[i];
						i++;
					}
					nlassert( !bitCountStr.empty() );
					uint32 bitCount;
					fromString(bitCountStr, bitCount);
					nlassert( bitCount <= 64 );
					uint64 nb;
					bms.serial( nb, bitCount );
					str.replace( idx, strTmp.size() + 1 + bitCountStr.size(), toString(nb) );
				}
				break;
				*/

				// parameter is a float
				case 'f':
				{
					float nb;
					bms.serial( nb );
					ucstr.replace( idx, ucstrTmp.size()+1, toString(nb) );
				}
				break;

				// parameter type is unknown
				default :
				{
					nlwarning("<CClientChatManager::getString> The dynamic type %c is unknown",c);
				}
			}
			dynParamIdx++;
		}
		else
		{
			dynParamSearch = false;
		}
	};

	return ucstr;

} // getString //

//-----------------------------------------------
//	getString
//
//-----------------------------------------------
bool CClientChatManager::getString( string &result, std::vector<uint64>& args, const string &ucstrbase )
{
	result = ucstrbase;

	bool finalString = true;

	// deal with parameters
	uint32 dynParamIdx = 0;
	bool dynParamSearch = true;
	char chTmp[1024];
	while( dynParamSearch )
	{
		// search if a parameter exists in the string
		sprintf(chTmp,"$%d",dynParamIdx);
		string ucstrTmp( chTmp );
		string::size_type idx = result.find(ucstrTmp);

		// if there's a parameter in the string
		if( idx != string::npos )
		{
			string rep;
			rep = "???";
			if (dynParamIdx >= args.size())
			{
				nlwarning ("Missing args for string '%s', only %d args, need arg %d", ucstrbase.c_str(), args.size(), dynParamIdx);
			}
			else
			{
				char c = (char)result[idx+ucstrTmp.size()];
				switch( c )
				{
					// parameter is an entry in the dynamic database
					case 'e':
					{
//							#ifdef OLD_STRING_SYSTEM
//								CDynamicStringInfos *res = _DynamicDB.getDynamicStringInfos ((uint32)args[dynParamIdx]);
//								if (!res->Associated)
//							#endif
							finalString = false;
//							#ifdef OLD_STRING_SYSTEM
//								rep = res->Str;
//							#endif
					}
					break;

					// parameter is a string
					case 's':
					{
						nlwarning ("string param not implemented in the vector<uint64> decoding");
					}
					break;

					// parameter is an unsigned integer
					case 'u':
					{
						uint32 nb = (uint32) args[dynParamIdx];
						rep = toString(nb);
					}
					break;

					// parameter is a signed integer
					case 'i':
					{
						sint32 nb = (sint32) args[dynParamIdx];
						rep = toString(nb);
					}
					break;

					// parameter is a float
					case 'f':
					{
						float nb = *(float *) &(args[dynParamIdx]);
						rep = toString(nb);
					}
					break;

					// parameter type is unknown
					default :
					{
						nlwarning("<CClientChatManager::getString> The dynamic type %c is unknown",c);
					}
					break;
				}
			}
			result.replace( idx, ucstrTmp.size()+1, rep );

			dynParamIdx++;
		}
		else
		{
			dynParamSearch = false;
		}
	};

	return finalString;

} // getString //

// ***************************************************************************
void CClientChatManager::buildTellSentence(const string &sender, const string &msg, string &result)
{
	// If no sender name was provided, show only the msg
	if ( sender.empty() )
		result = msg;
	else
	{
		string name = CEntityCL::removeTitleAndShardFromName(sender);
		string csr;

		// special case where there is only a title, very rare case for some NPC
		if (name.empty())
		{
			// we need the gender to display the correct title
			CCharacterCL *entity = dynamic_cast<CCharacterCL*>(EntitiesMngr.getEntityByName(sender, true, true));
			bool bWoman = entity && entity->getGender() == GSGENDER::female;

			name = STRING_MANAGER::CStringManagerClient::getTitleLocalizedName(CEntityCL::getTitleFromName(sender), bWoman);
			{
				// Sometimes translation contains another title
				string::size_type pos = name.find('$');
				if (pos != string::npos)
				{
					name = STRING_MANAGER::CStringManagerClient::getTitleLocalizedName(CEntityCL::getTitleFromName(name), bWoman);
				}
			}
		}
		else
		{
			// Does the char have a CSR title?
			csr = CHARACTER_TITLE::isCsrTitle(CEntityCL::getTitleFromName(sender)) ? "(CSR) " : "";
		}

		result = csr + name + " " + CI18N::get("tellsYou") + ": " + msg;
	}
}


// ***************************************************************************
void CClientChatManager::buildChatSentence(TDataSetIndex /* compressedSenderIndex */, const string &sender, const string &msg, CChatGroup::TGroupType type, string &result)
{
	// if its a tell, then use buildTellSentence
	if(type==CChatGroup::tell)
	{
		buildTellSentence(sender, msg, result);
		return;
	}

	// If no sender name was provided, show only the msg
	if ( sender.empty() )
	{
		result = msg;
		return;
	}

	// get the category if any. Note, in some case (chat from other player), there is not categories
	// and we do not want getStringCategory to return 'SYS' category.
	string finalMsg;
	string catStr = getStringCategory(msg, finalMsg, false);
	string cat;
	if (!catStr.empty())
		cat = "&" + catStr + "&";

	if (!cat.empty())
	{
		result = msg;
		return;
	}

	// Format the sentence with the provided sender name
	string senderName = CEntityCL::removeTitleAndShardFromName(sender);

	string csr;
	// Does the char have a CSR title?
	csr = CHARACTER_TITLE::isCsrTitle(CEntityCL::getTitleFromName(sender)) ? "(CSR) " : "";

	if (UserEntity && senderName == UserEntity->getDisplayName())
	{
		// The player talks
		switch(type)
		{
			case CChatGroup::shout:
				result = cat + csr + CI18N::get("youShout") + ": " + finalMsg;
			break;
			default:
				result = cat + csr + CI18N::get("youSay") + ": " + finalMsg;
			break;
		}
	}
	else
	{
		// Special case where there is only a title, very rare case for some NPC
		if (senderName.empty())
		{
			CCharacterCL *entity = dynamic_cast<CCharacterCL*>(EntitiesMngr.getEntityByName(sender, true, true));
			// We need the gender to display the correct title
			bool bWoman = entity && entity->getGender() == GSGENDER::female;

			senderName = STRING_MANAGER::CStringManagerClient::getTitleLocalizedName(CEntityCL::getTitleFromName(sender), bWoman);
			{
				// Sometimes translation contains another title
				string::size_type pos = senderName.find('$');
				if (pos != string::npos)
				{
					senderName = STRING_MANAGER::CStringManagerClient::getTitleLocalizedName(CEntityCL::getTitleFromName(senderName), bWoman);
				}
			}
		}

		senderName = STRING_MANAGER::CStringManagerClient::getLocalizedName(senderName);
		switch(type)
		{
			case CChatGroup::shout:
				result = cat + csr + senderName + " " + CI18N::get("heShout") + ": " + finalMsg;
			break;
			default:
				result = cat + csr + senderName + " " + CI18N::get("heSays") + ": " + finalMsg;
			break;
		}
	}
}

// ***************************************************************************
void	CClientChatManager::initInGame()
{
	CInterfaceManager	*pIM= CInterfaceManager::getInstance();

	for(uint i=0;i<CChatGroup::MaxDynChanPerPlayer;i++)
	{
		// default
		_DynamicChannelNameLeaf[i] = nullptr;
		_DynamicChannelIdLeaf[i] = nullptr;
		_DynamicChannelIdCache[i]= DynamicChannelEmptyId;
		// get
		CCDBNodeLeaf	*name= NLGUI::CDBManager::getInstance()->getDbProp(toString("SERVER:DYN_CHAT:CHANNEL%d:NAME", i), false);
		CCDBNodeLeaf	*id= NLGUI::CDBManager::getInstance()->getDbProp(toString("SERVER:DYN_CHAT:CHANNEL%d:ID", i), false);
		if(name && id)
		{
			_DynamicChannelNameLeaf[i]= name;
			_DynamicChannelIdLeaf[i]= id;
		}
	}
}

// ***************************************************************************
void	CClientChatManager::releaseInGame()
{
	for(uint i=0;i<CChatGroup::MaxDynChanPerPlayer;i++)
	{
		_DynamicChannelNameLeaf[i] = nullptr;
		_DynamicChannelIdLeaf[i] = nullptr;
		_DynamicChannelIdCache[i]= DynamicChannelEmptyId;
	}
}

// ***************************************************************************
TChanID	CClientChatManager::getDynamicChannelIdFromDbIndex(uint32 dbIndex)
{
	if(dbIndex>=CChatGroup::MaxDynChanPerPlayer || _DynamicChannelIdLeaf[dbIndex] == nullptr)
		return CEntityId::Unknown;
	else
		return TChanID(uint64(_DynamicChannelIdLeaf[dbIndex]->getValue64()));
}

// ***************************************************************************
sint32	CClientChatManager::getDynamicChannelDbIndexFromId(TChanID channelId)
{
	for(uint i=0;i<CChatGroup::MaxDynChanPerPlayer;i++)
	{
		if(_DynamicChannelIdLeaf[i] != nullptr)
		{
			if(uint64(_DynamicChannelIdLeaf[i]->getValue64()) == channelId.getRawId())
				return i;
		}
	}

	return -1;
}

// ***************************************************************************
bool	CClientChatManager::isDynamicChannelExist(TChanID channelId)
{
	sint32	dbid= getDynamicChannelDbIndexFromId(channelId);
	return dbid>=0 && dbid<CChatGroup::MaxDynChanPerPlayer;
}

// ***************************************************************************
uint32	CClientChatManager::getDynamicChannelNameFromDbIndex(uint32 dbIndex)
{
	if(dbIndex>=CChatGroup::MaxDynChanPerPlayer || _DynamicChannelNameLeaf[dbIndex] == nullptr)
		return 0;
	else
		return _DynamicChannelNameLeaf[dbIndex]->getValue32();
}


// ***************************************************************************
void	CClientChatManager::updateDynamicChatChannels(IChatDisplayer &chatDisplayer)
{
	// For all channels
	for(uint i=0;i<CChatGroup::MaxDynChanPerPlayer;i++)
	{
		// if the NAME is 0, force also an "empty id". because server may not release Id to 0 while NAME is.
		sint32	curActualChannelId= DynamicChannelEmptyId;
		if(_DynamicChannelIdLeaf[i] && _DynamicChannelNameLeaf[i])
		{
			if(_DynamicChannelNameLeaf[i]->getValue32()!=0)
				curActualChannelId= _DynamicChannelIdLeaf[i]->getValue32();
		}

		// if different from precend, clear the channel
		if(curActualChannelId !=(sint32)_DynamicChannelIdCache[i])
		{
			_DynamicChannelIdCache[i]= curActualChannelId;
			// flush
			chatDisplayer.clearChannel(CChatGroup::dyn_chat, i);
		}
	}
}



// ***************************************************************************

class CHandlerTell : public IActionHandler
{
	void execute (CCtrlBase *pCaller, const string &sParams) NL_OVERRIDE
	{
		string receiver = getParam (sParams, "player");
		string message;
		message = getParam (sParams, "text");

		if (CHAT_SHARE::sendRequest(CChatGroup::tell, CEntityId::Unknown, receiver, true))
			return;

		if (receiver.empty() || message.empty())
			return;

		if (ChatMngr.tellShared(receiver, message))
			return;

		// Get the chat window (if any)
		CChatWindow *cw = nullptr;
		CGroupEditBox *eb = pCaller?dynamic_cast<CGroupEditBox *>(pCaller) : nullptr;
		if (eb)
			cw = getChatWndMgr().getChatWindowFromCaller(eb);

		// Send the message.
		ChatMngr.tell(receiver, message);

		// display in the good window
		CInterfaceProperty prop;
		prop.readRGBA("UI:SAVE:CHAT:COLORS:SPEAKER"," ");
		string finalMsg;
		CChatWindow::encodeColorTag(prop.getRGBA(), finalMsg, false);

		string csr(CHARACTER_TITLE::isCsrTitle(UserEntity->getTitleRaw()) ? "(CSR) " : "");
		finalMsg += csr + CI18N::get("youTell") + ": ";
		prop.readRGBA("UI:SAVE:CHAT:COLORS:TELL"," ");
		CChatWindow::encodeColorTag(prop.getRGBA(), finalMsg, true);
		finalMsg += message;
		// display msg with good color
//		TDataSetIndex dsi; // not used ....
		PeopleInterraction.ChatInput.Tell.displayTellMessage(/*dsi, */finalMsg, receiver, prop.getRGBA());

		string s = CI18N::get("youTellPlayer");
		strFindReplace(s, "%name", receiver);
		strFindReplace(finalMsg, CI18N::get("youTell"), s);
		CInterfaceManager::getInstance()->log(finalMsg, CChatGroup::groupTypeToString(CChatGroup::tell));
	}
};
REGISTER_ACTION_HANDLER( CHandlerTell, "tell");

// ***************************************************************************

class CHandlerEnterTell : public IActionHandler
{
	void execute (CCtrlBase *pCaller, const string &sParams) NL_OVERRIDE
	{
		CInterfaceManager *im = CInterfaceManager::getInstance();
		const bool fromChatMessage = sParams == "from_chat_message";
		string receiver = fromChatMessage ? getChatTextMngr().getSelectedPlayerName() : getParam (sParams, "player");
		if (fromChatMessage)
		{
			CGroupParagraph *pGP = dynamic_cast<CGroupParagraph *>(pCaller);
			if (pGP) pGP->disableTempOver();
			CWidgetManager::getInstance()->disableModalWindow();
		}
		if (receiver.empty())
			return;

		CChatGroupWindow *pCGW = PeopleInterraction.getChatGroupWindow();
		if (pCGW != nullptr)
		{
			CGroupContainer *pGC = pCGW->createFreeTeller(receiver);
			if (pGC != nullptr)
			{
				pGC->setActive(true);
				if (fromChatMessage)
				{
					pGC->open();
					CWidgetManager::getInstance()->setTopWindow(pGC);
				}
				CGroupEditBox *eb = dynamic_cast<CGroupEditBox *>(pGC->getGroup("eb"));
				if (eb)
				{
					CWidgetManager::getInstance()->setCaptureKeyboard(eb);
				}
			}
		}
	}
};
REGISTER_ACTION_HANDLER( CHandlerEnterTell, "enter_tell");


//-----------------------------------------------
//	updateChatModeAndButton
//
//-----------------------------------------------
void CClientChatManager::updateChatModeAndButton(uint mode, uint32 dynamicChannelDbIndex)
{
	// Check if USER chat is active
	bool userActive = false;
	CChatGroupWindow *pCGW = PeopleInterraction.getChatGroupWindow();
	if (pCGW)
	{
		CInterfaceGroup* pIG = pCGW->getContainer()->getGroup("content:cb:user");
		if (pIG)
		userActive = pIG->getActive();
	}

	CChatGroup::TGroupType m = (CChatGroup::TGroupType)mode;

	if (userActive)
	{
		// Change the button of the user chat to the corresponding chat target
		if (pCGW)
		{
			CCtrlTextButton *pUserBut = dynamic_cast<CCtrlTextButton*>(pCGW->getContainer()->getCtrl("content:but_user"));
			CCtrlTextButton *pEmoteBut = dynamic_cast<CCtrlTextButton*>(pCGW->getContainer()->getCtrl("content:but_emote"));
			CInterfaceGroup *pEditBox = dynamic_cast<CInterfaceGroup*>(pCGW->getContainer()->getGroup("content:ebw"));

			CInterfaceManager *pIM = CInterfaceManager::getInstance();
			const bool teamActive = NLGUI::CDBManager::getInstance()->getDbProp("SERVER:GROUP:0:PRESENT")->getValueBool();
			const bool guildActive = NLGUI::CDBManager::getInstance()->getDbProp("SERVER:GUILD:NAME")->getValueBool();

			if (m == CChatGroup::team && ! teamActive)
				m = PeopleInterraction.TheUserChat.Filter.getTargetGroup();

			if (m == CChatGroup::guild && ! guildActive)
				m = PeopleInterraction.TheUserChat.Filter.getTargetGroup();

			if (pUserBut)
			{
				switch(m)
				{
					default:
					case CChatGroup::arround:
					case CChatGroup::say:		pUserBut->setHardText("uiFilterAround");	break;
					case CChatGroup::region:	pUserBut->setHardText("uiFilterRegion");	break;
					case CChatGroup::universe:	pUserBut->setHardText("uiFilterUniverse");	break;
					case CChatGroup::team:		if (teamActive) pUserBut->setHardText("uiFilterTeam");		break;
					case CChatGroup::guild:		if (guildActive) pUserBut->setHardText("uiFilterGuild");	break;
					case CChatGroup::dyn_chat:
						uint32 textId = ChatMngr.getDynamicChannelNameFromDbIndex(dynamicChannelDbIndex);
						string title;
						STRING_MANAGER::CStringManagerClient::instance()->getDynString(textId, title);
						if (title.empty())
						{
							// Dyn channel does not exist, don't change
							m = PeopleInterraction.TheUserChat.Filter.getTargetGroup();
							dynamicChannelDbIndex = PeopleInterraction.TheUserChat.Filter.getTargetDynamicChannelDbIndex();
						}
						else
						{
							pUserBut->setHardText(title);
						}
						break;
				}

				pUserBut->setActive(true);
				pUserBut->getParent()->updateCoords();
				pUserBut->updateCoords();
			}

			if (pEmoteBut)
			{
				pEmoteBut->setActive(true);
				pEmoteBut->updateCoords();
			}

			if (pEditBox && pUserBut && pEmoteBut)
			{
				pEditBox->setW(-pUserBut->getWReal()-pEmoteBut->getWReal()-8);
				pEditBox->setX(pUserBut->getWReal()+4);
			}

			PeopleInterraction.TheUserChat.Filter.setTargetGroup(m, dynamicChannelDbIndex);
			PeopleInterraction.ChatGroup.Filter.setTargetGroup(m, dynamicChannelDbIndex);
		}
	}
}

// ***************************************************************************

class CHandlerTalk : public IActionHandler
{
	void execute (CCtrlBase * /* pCaller */, const string &sParams) NL_OVERRIDE
	{
		// Param
		uint mode;
		fromString(getParam (sParams, "mode"), mode);
		string text = getParam (sParams, "text");

		if (CHAT_SHARE::getCurrentRequest())
		{
			uint32 channel = 0;
			fromString(getParam(sParams, "channel"), channel);
			const TChanID channelId = mode == CChatGroup::dyn_chat ?
				ChatMngr.getDynamicChannelIdFromDbIndex(channel) : CEntityId::Unknown;
			if (CHAT_SHARE::sendRequest((CChatGroup::TGroupType)mode, channelId, string(), true))
				return;
		}

		// The text of a macro or of a key may be a command. The text an interface command (/say and the
		// others) gives is what it was told to say, put together from its arguments: it is never a command.
		const bool isCommand = !text.empty() && text[0] == '/' && !CUserCommand::isRunningAction();

		// Parse any tokens in the text; those of a command go into its split commands, below
		if (!isCommand && !CInterfaceManager::parseTokens(text))
		{
			return;
		}

		// Find the base group
		if ((mode<CChatGroup::nbChatMode) && !text.empty())
		{
			if (isCommand)
			{
				string cmdWithArgs = text.substr(1);

				// as in the chat box (CHandlerChatBoxEntry): no command while a control tool drives a client whose content is
				// not trusted; a macro's talk action brings typed text here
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
				if (mode == CChatGroup::dyn_chat)
				{
					uint channel;
					fromString(getParam (sParams, "channel"), channel);
					if (channel < CChatGroup::MaxDynChanPerPlayer)
					{
						PeopleInterraction.talkInDynamicChannel(channel, text);
					}
					else
					{
						nlwarning("/ah talk: invalid dyn_chat channel %d\n", channel);
					}
				}
				else
				{
					ChatMngr.setChatMode((CChatGroup::TGroupType)mode);
					ChatMngr.chat(text, mode == CChatGroup::team);
				}
			}
		}
	}
};
REGISTER_ACTION_HANDLER( CHandlerTalk, "talk");

// ***************************************************************************

class CHandlerEnterTalk : public IActionHandler
{
	void execute (CCtrlBase * /* pCaller */, const string &sParams) NL_OVERRIDE
	{
		// Param
		uint mode;
		uint channel = 0;

		fromString(getParam (sParams, "mode"), mode);

		if (mode == CChatGroup::dyn_chat)
		{
			fromString(getParam(sParams, "channel"), channel);

			if (channel >= CChatGroup::MaxDynChanPerPlayer)
			{
				channel = 0;
			}
		}

		ChatMngr.updateChatModeAndButton(mode, channel);
	}
};
REGISTER_ACTION_HANDLER( CHandlerEnterTalk, "enter_talk");

// ***************************************************************************

class CHandlerTalkMessage : public IActionHandler
{
	void execute (CCtrlBase * /* pCaller */, const string &sParams) NL_OVERRIDE
	{
		// Param
		string text = CI18N::get ("uiTalkMemMsg"+sParams);

		// Find the base group
		if (!text.empty())
		{
			ChatMngr.setChatMode (CChatGroup::say);
			ChatMngr.chat(text);
		}
	}
};
REGISTER_ACTION_HANDLER( CHandlerTalkMessage, "talk_message");

// ***************************************************************************

class CHandlerSwapChatMode : public IActionHandler
{
	void execute (CCtrlBase * /* pCaller */, const string &sParams) NL_OVERRIDE
	{
		CInterfaceManager	*pIM= CInterfaceManager::getInstance();
		bool	updateCapture= getParam(sParams, "update_capture")=="1";

		CCDBNodeLeaf	*node= NLGUI::CDBManager::getInstance()->getDbProp("UI:SAVE:CHAT:ENTER_DONT_QUIT_CB", false);
		if(node)
		{
			// if "chatmode" is active
			if(node->getValue32())
			{
				// leave it (enter quit CB)
				node->setValue32(0);
				// also leave Chat Focus (important if comes from command)
				if (updateCapture)
					CWidgetManager::getInstance()->setCaptureKeyboard(nullptr);
			}
			else
			{
				// enter chat mode (enter dont quit CB)
				node->setValue32(1);
				// enter Chat focus if '/c' entered
				if (updateCapture && !CWidgetManager::getInstance()->getCaptureKeyboard())
				{
					// reset to the old captured keyboard (should be the one that have launched the command)
					if(CWidgetManager::getInstance()->getOldCaptureKeyboard())
						CWidgetManager::getInstance()->setCaptureKeyboard(CWidgetManager::getInstance()->getOldCaptureKeyboard());
				}
			}
		}
	}
};
REGISTER_ACTION_HANDLER( CHandlerSwapChatMode, "swap_chat_mode");

