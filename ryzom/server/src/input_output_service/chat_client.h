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



#ifndef CHAT_CLIENT_H
#define CHAT_CLIENT_H



// game share
#include "game_share/chat_group.h"
#include "game_share/base_types.h"
#include "game_share/chat_translation.h"
#include "game_share/dyn_chat.h"

// std
#include <algorithm>
#include <string>
#include <vector>
#include <set>


typedef uint8 TFilter;


/// Validated per-player chat-translation settings (see CChatClient). Memory-only for the session,
/// exactly like the ignore list; CChatTranslationSettingsMsg is the untrusted wire form of this.
struct CChatTranslationSettingsState
{
	bool						Enabled;
	std::string					TargetLanguage; // whitelist code
	std::vector<std::string>	OptOut;			// whitelist codes, at most 6, no duplicates

	CChatTranslationSettingsState()
		: Enabled(false)
		, TargetLanguage("en")
	{
	}
};

/// Validates an untrusted settings message before anything is stored: an empty target keeps
/// currentTarget, a target outside the whitelist becomes "en", more than 6 opt-out codes or one
/// longer than 3 characters refuses the whole message, non-ASCII and unsupported opt-out codes
/// are dropped, duplicates are dropped. Returns false with a plain error on refusal.
bool validateChatTranslationSettings(const CChatTranslationSettingsMsg &msg, const std::string &currentTarget, CChatTranslationSettingsState &out, std::string &error);


/**
 * CChatClient
 * \author Stephane Coutelas
 * \author Nevrax France
 * \date 2002
 */
class CChatClient 
{
public :
	
	/**
	 *	Constructor
	 */
	CChatClient( const TDataSetRow& id ); 
	/************************************************************************/
	/* Destructor                                                                */
	/************************************************************************/
	~CChatClient();

	/**
	 * Get the id of this client
	 */
	const NLMISC::CEntityId &getId() const { return _Id; }
	/**
	 * Get the dataset row of this client
	 */
	const TDataSetRow &getDataSetIndex() const { return _DataSetIndex; }

	/** 
	 * Mute or unmute this client, nobody will received chat from him
	 * the player can be muted for a fixed period of time
	 * If the player is unmuted, the delay is not taken into account
	 * \param delay is the mute delay
	 */
	/// DEPRECATED
	void mute( sint32 delay );

	/**
	 *	Get the mute state of this client
	 * 
	 * \return true if this client is muted
	 */
	bool isMuted();

	/**
	 * Add or remove a character from the ignore list of this client
	 *
	 * \param id is the id of the character to be add/remove in the ignore list
	 */
	void setIgnoreStatus( const NLMISC::CEntityId &id, bool ignored);

	// Set the ignore list
	void setIgnoreList(const std::vector<NLMISC::CEntityId> &ignoreList);

	/**
	 * Return true if the character is in the ignore list of this client
	 *
	 * \return true if the character is in the ignore list, false else
	 */
	bool isInIgnoreList( const NLMISC::CEntityId &id );
	bool isInIgnoreList( const TDataSetRow &id );

	/**
	 * Seed the translation settings from the login language (target falls back to "en", off, empty opt-out)
	 */
	void initChatTranslationSettings(const std::string &loginLanguage);

	/// Replace the translation settings with an already validated state
	void setChatTranslationSettings(const CChatTranslationSettingsState &state);

	bool chatTranslationEnabled() const { return _TranslationEnabled; }
	const std::string &chatTranslationTargetLanguage() const { return _TranslationTargetLanguage; }
	const std::vector<std::string> &chatTranslationOptOut() const { return _TranslationOptOut; }
	bool chatTranslationOptOutContains(const std::string &code) const
	{
		return std::find(_TranslationOptOut.begin(), _TranslationOptOut.end(), code) != _TranslationOptOut.end();
	}

	/**
	 * Add or remove a string filter
	 * \param filterId the filter
	 */
	void filter( TFilter filterId );
	
	/**
	 * Return true if the filter is on
	 * \param filterId the filter
	 */
	bool isFilterOn( TFilter filterId ) const;

	/**
	 * Set the chat mode	 
	 * \param mode the chat mode
	 * \param dynChatChan If mode is dyn chat, then gives the channel
	 */
	void setChatMode( CChatGroup::TGroupType mode, TChanID dynChatChan = NLMISC::CEntityId::Unknown);

	/**
	 * Get the chat mode
	 * \return the chat mode
	 */
	CChatGroup::TGroupType getChatMode() const { return _ChatMode; }

	/**
     * Get dyn chat channel. Relevant only if chat mode is CChatGroup::dyn_chat
	 */
	TChanID	getDynChatChan() const { return _DynChatChan; }

	/**
	 * Set the chat group
	 * \param gId the group's id
	 */
//	void setChatGroup( TGroupId gId) { _ChatGroup = gId; }

	void setTeamChatGroup( TGroupId gId)	
	{ 
		_TeamChat = gId;
	}
	void setGuildChatGroup( TGroupId gId)	
	{ 
		_GuildChat = gId;
	}
	void setRegionChatGroup( TGroupId gId)	
	{ 
		_RegionChat = gId;
	}

	TGroupId getTeamChatGroup()	
	{ 
		return _TeamChat;
	}
	TGroupId getGuildChatGroup()	
	{ 
		return _GuildChat;
	}
	TGroupId getRegionChatGroup()	
	{ 
		return _RegionChat;
	}
	
	/**
	 * Get the chat group
	 * \return the group's id
	 */
//	TGroupId getChatGroup() const { return _ChatGroup; }

	/**
	 * Update the audience of this client
	 */
	void updateAudience();

	/**
	 * Get the dynamic chat group
	 * \return the dynamic chat group
	 */
	CChatGroup& getAudience();

	/**
	 * Get the say dynamic chat group
	 * \return the say dynamic chat group
	 */
	CChatGroup& getSayAudience( bool updateAudience = false );

	TGroupId getSayAudienceId()	{ return _SayAudienceId; }

	/**
	 * Get the shout dynamic chat group
	 * \return the shout dynamic chat group
	 */
	CChatGroup& getShoutAudience( bool updateAudience = false );

	TGroupId getShoutAudienceId()	{ return _ShoutAudienceId; }

	/**
	 * The client now know the string
	 * \param index is the index of the string
	 * \return true if the string was already known by the client
	 */
	bool knowString( uint32 index );

	// store chat group subscribe
	void subscribeInChatGroup(TGroupId groupId);
	// store chat group unsubscribe
	void unsubscribeInChatGroup(TGroupId groupId);

	// unsubscribe to all chat group
	void unsubscribeAllChatGroup();

	/// Result of takeChatLine
	enum TChatLineCheck
	{
		ChatLineAccepted,
		ChatLineRefused,
		ChatLineFirstRefused // the first line refused since one was accepted
	};

	/**
	 * Take one line from the client's chat allowance: lineBurst lines at once (at least 1), and one more each
	 * lineInterval ms. A refused line is not sent.
	 */
	TChatLineCheck takeChatLine(NLMISC::TTime now, uint32 lineBurst, uint32 lineInterval);

private :
	
	// clang-format off
	/// CLient datasetrow
	TDataSetRow			_DataSetIndex;
	/// client character id
	NLMISC::CEntityId	_Id;

	/// if true : nobody will see chat message incoming from this client
	bool				_Muted;

	/// mute start time
	NLMISC::TTime		_MuteStartTime;

	/// mute delay (in min)
	sint32				_MuteDelay;

	typedef std::set<NLMISC::CEntityId>	TIgnoreListCont;
	/// this client won't see chat incoming from these characters
//	std::set<NLMISC::CEntityId> _IgnoreList;
	TIgnoreListCont		_IgnoreList;

	/// string filters
	std::set<TFilter>	_Filters;

	/// chat translation settings for the session (memory-only, like the ignore list)
	bool						_TranslationEnabled;
	std::string					_TranslationTargetLanguage;
	std::vector<std::string>	_TranslationOptOut;

	/// current chat mode
	CChatGroup::TGroupType _ChatMode;
	TChanID				   _DynChatChan; // if _ChatMode == dyn_chta, gives the unique ID of the channel

	/// Team chat
	TGroupId			_TeamChat;
	/// Guild chat
	TGroupId			_GuildChat;
	/// region chat
	TGroupId			_RegionChat;

	/// The subscribed chat group (including team and guild chat)
	typedef std::set<TGroupId>	TSubscribedGroupCont;
	TSubscribedGroupCont		_SubscribedGroups;


	/// current chat group
//	TGroupId _ChatGroup;

	/// say audience
//	CChatGroup _SayAudience;
	/// Say audience group id
	NLMISC::CEntityId	_SayAudienceId;

	/// shout audience
//	CChatGroup _ShoutAudience;
	/// Shout audience group id
	NLMISC::CEntityId	_ShoutAudienceId;

	/// Time of the last say audience update
	NLMISC::TTime		_SayLastAudienceUpdateTime;

	/// Time of the last shout audience update
	NLMISC::TTime		_ShoutLastAudienceUpdateTime;

	/// time period between 2 audience update
	NLMISC::TTime		_AudienceUpdatePeriod;

	/// keep infos about which string has been received by the client
	std::vector<bool>	_KnownStrings;

	/// When the chat allowance is full again: each line accepted moves it lineInterval later (see takeChatLine)
	NLMISC::TTime		m_ChatAllowanceTime;
	/// A line was refused since the last one accepted
	bool				m_ChatLineRefused;
	// clang-format on

	/**
	 * Update the audience of this client
	 */
	void updateAudience( NLMISC::CEntityId &audienceId, sint maxDist, NLMISC::TTime& lastAudienceUpdateTime );
};


#endif // CHAT_CLIENT_H

/* End of chat_client.h */

