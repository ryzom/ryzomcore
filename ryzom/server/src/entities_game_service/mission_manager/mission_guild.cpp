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

#include "stdpch.h"
#include "mission_manager/mission_guild.h"
#include "mission_manager/mission_manager.h"
#include "guild_manager/guild_manager.h"
#include "guild_manager/guild.h"
#include "primitives_parser.h"
#include "egs_mirror.h"
#include "player_manager/player_manager.h"
#include "player_manager/player.h"
#include "player_manager/character.h"

using namespace std;
using namespace NLMISC;

NL_INSTANCE_COUNTER_IMPL(CMissionGuild);

//----------------------------------------------------------------------------
void CMissionGuild::updateUsersJournalEntry()
{
	CGuild * guild = CGuildManager::getInstance()->getGuildFromId( _GuildId );
	if (!guild)
	{
		nlwarning( "<MISSIONS>cant find guild ID : %d", _GuildId );
		return;
	}

	for ( std::map<EGSPD::TCharacterId, EGSPD::CGuildMemberPD*>::iterator it = guild->getMembersBegin();
			it != guild->getMembersEnd();++it )
	{
		CCharacter * user = PlayerManager.getChar( it->first );
		if ( !user )
		{
			nlwarning( "<MISSIONS>cant find user %s", it->first.toString().c_str() );
			continue;
		}
		updateUserJournalEntry(*user,"GROUP:");
	}
}

//----------------------------------------------------------------------------
void CMissionGuild::clearUsersJournalEntry()
{
	// a mission hidden from the journal has no entry (0xFF)
	if ( _ClientIndex == 0xFF )
		return;

	CGuild * guild = CGuildManager::getInstance()->getGuildFromId( _GuildId );
	if (!guild)
	{
		nlwarning( "<MISSIONS>cant find guild ID : %d", _GuildId );
		return;
	}

	for ( std::map<EGSPD::TCharacterId, EGSPD::CGuildMemberPD*>::iterator it = guild->getMembersBegin();
		it != guild->getMembersEnd();++it )
	{
		CCharacter * user = PlayerManager.getChar( it->first );
		if ( !user )
		{
			nlwarning( "<MISSIONS>cant find user %s", it->first.toString().c_str() );
			continue;
		}

		clearGroupJournalEntry(*user, _ClientIndex);
	}
}


//----------------------------------------------------------------------------
void CMissionGuild::setupEscort(const std::vector<TAIAlias> & aliases)
{
	nlwarning( "<MISSIONS> DONT KNOW HOW TO SETUP ESCORTS FOR GUILDS" );
}

//----------------------------------------------------------------------------
void CMissionGuild::getEntities(std::vector<TDataSetRow>& entities)
{
	CGuild * guild = CGuildManager::getInstance()->getGuildFromId( _GuildId );
	if ( guild )
	{
		for ( std::map<EGSPD::TCharacterId, EGSPD::CGuildMemberPD*>::const_iterator it = guild->getMembersBegin(); it != guild->getMembersEnd(); ++it )
		{
			TDataSetRow row = TheDataset.getDataSetRow( (*it).first );
			if ( TheDataset.isAccessible( row ) )
				entities.push_back( TheDataset.getDataSetRow( (*it).first ) );
		}
	}
	else
		nlwarning("<MISSIONS> Invalid guild %u", _GuildId);
}

//----------------------------------------------------------------------------
void CMissionGuild::stopChildren()
{
	CMissionTemplate * templ = CMissionManager::getInstance()->getTemplate( _Mission->getTemplateId() );
	nlassert(templ);
	// a child's failure actions can remove this mission: nothing of it is read in the loop
	const uint32 guildId = _GuildId;
	for ( uint i = 0; i < templ->ChildrenMissions.size(); i++ )
	{
		const CMissionTemplate * child = CMissionManager::getInstance()->getTemplate( templ->ChildrenMissions[i] );
		if ( child )
		{
			// a failed instance leaves Instances (see CMissionTemplate::isInstance)
			const std::vector<CMission *> instances = child->Instances;
			for (uint j = 0; j < instances.size(); j++)
			{
				if (!child->isInstance(instances[j]))
					continue;
				CMissionGuild *mission = dynamic_cast<CMissionGuild *>(instances[j]);
				if (mission && mission->_GuildId == guildId)
					mission->onFailure( true,false );
			}
		}
		else
			nlwarning("<MISSIONS> : invalid child template %u",templ->ChildrenMissions[i] );
	}
}

//----------------------------------------------------------------------------
void CMissionGuild::onFailure(bool ignoreJumps, bool sendMessage)
{
	CMissionTemplate * templ = CMissionManager::getInstance()->getTemplate( _Mission->getTemplateId() );
	nlassert(templ);
	// the events of the failure actions can remove this mission. After a jump or an end they are left in the list, and
	// processed once the processing state is handled. The character is taken first: forceSuccess can remove the mission.
	// A fail among the failure actions leaves the state Normal: the mission fails below, once
	NLMISC::CRefPtr<CMissionBaseBehaviour> self = this;
	CCharacter *eventsUser = getHandlerEventsUser();
	std::list<CMissionEvent *> eventList;
	launchFailureActions(ignoreJumps, eventList);
	if (self == NULL)
	{
		processHandlerEvents(eventsUser, eventList, templ->Alias);
		return;
	}
	sendMessage = ( sendMessage && !templ->Tags.NoList );
	if ( getProcessingState() == CMissionBaseBehaviour::Normal  )
	{
		CGuild * guild = CGuildManager::getInstance()->getGuildFromId( _GuildId );
		if ( guild )
		{
			if (sendMessage && !templ->Tags.NoList && !templ->Tags.AutoRemove)
				guild->sendMessageToGuildMembers("MISSION_FAILED");

			if ( templ->Tags.NoList || isChained() || templ->Tags.AutoRemove )
				guild->removeMission(this, mr_fail);
			else
				setFailureFlag();
		}
		return;
	}
	if (_ProcessingState == CMissionBaseBehaviour::InJump)
		_ProcessingState = Normal;
	else if (_ProcessingState == CMissionBaseBehaviour::Complete)
		forceSuccess();
	processHandlerEvents(eventsUser, eventList, templ->Alias);
}

//----------------------------------------------------------------------------
void CMissionGuild::forceSuccess()
{
	CMissionTemplate * templ = CMissionManager::getInstance()->getTemplate( _Mission->getTemplateId() );
	nlassert(templ);
	CGuild * guild = CGuildManager::getInstance()->getGuildFromId( _GuildId );
	if ( guild )
	{
		_ProcessingState = Normal;
		CMissionEventMissionDone  event(templ->Alias);

		guild->addSuccessfulMission(templ);
		if ( !templ->Tags.NoList && !templ->Tags.AutoRemove )
			guild->sendMessageToGuildMembers(isChained()?"EGS_MISSION_STEP_SUCCESS":"EGS_MISSION_SUCCESS");

		// the failure actions of the other instances or of the children can remove this mission or end it: the event is
		// still processed, and nothing of this mission is used
		NLMISC::CRefPtr<CMissionBaseBehaviour> self = this;
		CMissionManager::getInstance()->missionDoneOnce(templ, this);
		if (self != nullptr)
			stopChildren();
		if (self == nullptr || getFinished())
		{
			guild->processMissionEvent(event);
			return;
		}

		// only remove no list missions, other must be manually removed by user
		if ( templ->Tags.NoList || isChained() || templ->Tags.AutoRemove )
		{
			updateEncyclopedia();
			guild->removeMission(this, mr_success);
		}
		else
		{
			setSuccessFlag();
		}

		// The mission is done before the event, as when its last step ends: the event can end a parent mission, which
		// removes its children, this one among them. Nothing of this mission is used from here
		guild->processMissionEvent(event);
	}
	else
		nlwarning("<MISSIONS> alias %s : invalid team", CPrimitivesParser::aliasToString(templ->Alias).c_str());
}

//----------------------------------------------------------------------------
CCharacter *CMissionGuild::getReceivingMember()
{
	CCharacter *user = (_ActingMember != NLMISC::CEntityId::Unknown) ? PlayerManager.getOnlineChar(_ActingMember) : NULL;
	if (user == NULL && _Taker != NLMISC::CEntityId::Unknown)
		user = PlayerManager.getOnlineChar(_Taker);
	return user;
}

//----------------------------------------------------------------------------
CCharacter* CMissionGuild::getMainEntity()
{
	CGuild * guild = CGuildManager::getInstance()->getGuildFromId( _GuildId );
	if ( guild )
		return PlayerManager.getChar( guild->getHighestGradeOnlineUser() );
	nlwarning( "<MISSIONS> invalid guild id '%u' ",_GuildId );
	return NULL;
}
