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
#include "mission_manager/mission_solo.h"
#include "server_share/msg_ai_service.h"
#include "player_manager/player_manager.h"
#include "player_manager/player.h"
#include "player_manager/character.h"
#include "team_manager/team_manager.h"
#include "mission_manager/mission_manager.h"
#include "world_instances.h"
#include "zone_manager.h"
#include "creature_manager/creature_manager.h"
#include "primitives_parser.h"

using namespace std;
using namespace NLMISC;

NL_INSTANCE_COUNTER_IMPL(CMissionSolo);

//----------------------------------------------------------------------------
void CMissionSolo::updateUsersJournalEntry()
{
	CCharacter * user = PlayerManager.getChar( _Taker );
	if ( !user )
	{
		nlwarning( "<MISSIONS>cant find user %u", _Taker.getIndex() );
		return;
	}
	updateUserJournalEntry( *user, "" );

	// the CSR that monitors the missions of the character has them in its own journal, at the same entries
	CCharacter * csr = PlayerManager.getChar( user->getMonitoringCSR() );
	if ( csr )
		updateUserJournalEntry( *csr, "", true );
}

void CMissionSolo::clearUsersJournalEntry()
{
	// a mission hidden from the journal has no entry (0xFF)
	if ( _ClientIndex == 0xFF )
		return;

	CCharacter * user = PlayerManager.getChar( _Taker );
	if ( user )
	{
		clearJournalEntry( *user, _ClientIndex );

		// the CSR that monitors the missions of the character has them in its own journal, at the same entries
		CCharacter * csr = PlayerManager.getChar( user->getMonitoringCSR() );
		if ( csr )
			clearJournalEntry( *csr, _ClientIndex );
	}
}

//----------------------------------------------------------------------------
void CMissionSolo::clearJournalEntry( CCharacter & user, uint8 clientIndex )
{
	CBankAccessor_PLR::TMISSIONS::TArray &missionItem = CBankAccessor_PLR::getMISSIONS().getArray(clientIndex);
	missionItem.setTYPE(user._PropertyDatabase, 0);
	missionItem.setICON(user._PropertyDatabase, CSheetId::Unknown);
	missionItem.setTITLE(user._PropertyDatabase, 0);
	missionItem.setDETAIL_TEXT(user._PropertyDatabase, 0);
	missionItem.setEND_DATE(user._PropertyDatabase, 0);
	missionItem.setBEGIN_DATE(user._PropertyDatabase, 0);
	// the mission queue sets SLEEP but does not reset it when the mission leaves the queue
	missionItem.setSLEEP(user._PropertyDatabase, 0);
	for (uint i = 0; i < NB_JOURNAL_COORDS; i++)
	{
		CBankAccessor_PLR::TMISSIONS::TArray::TTARGET &targetItem = missionItem.getTARGET(i);
		targetItem.setTITLE(user._PropertyDatabase, 0);
		targetItem.setX(user._PropertyDatabase, 0);
		targetItem.setY(user._PropertyDatabase, 0);
	}
	for (uint i = 0; i < NB_STEP_PER_MISSION; i++)
	{
		missionItem.getGOALS().getArray(i).setTEXT(user._PropertyDatabase, 0);
	}
}


//----------------------------------------------------------------------------
void CMissionSolo::setupEscort(const std::vector<TAIAlias> & aliases)
{
	TDataSetRow row = TheDataset.getDataSetRow( CAIAliasTranslator::getInstance()->getEntityId( _Giver ) );
	if ( !TheDataset.isAccessible( row ) )
	{
		nlwarning("<MISSIONS> Cant setup escort : giver is invalid %s", CPrimitivesParser::aliasToString(_Giver).c_str() );
		return;
	}
	CCharacter* user = PlayerManager.getChar( _Taker );
	if ( !user )
	{
		nlwarning("<MISSIONS> Invalid user %u",_Taker.getIndex() );
		return;
	}

	CSetEscortTeamId msg;
	msg.Groups = aliases;
	CTeam * team = TeamManager.getRealTeam(	user->getTeamId() );
	if ( !team )
		TeamManager.addFakeTeam( user );
	msg.TeamId = user->getTeamId();
	
	CMirrorPropValueRO<uint32>	in(TheDataset, row, DSPropertyAI_INSTANCE);
	msg.InstanceNumber = in;
	CWorldInstances::instance().msgToAIInstance(in, msg);
}

//----------------------------------------------------------------------------
void CMissionSolo::getEntities(std::vector<TDataSetRow>& entities)
{
	entities.resize(1);
	entities[0] = _Taker;
}

//----------------------------------------------------------------------------
void CMissionSolo::stopChildren()
{
	CMissionTemplate * templ = CMissionManager::getInstance()->getTemplate( _Mission->getTemplateId() );
	nlassert(templ);
	// a child's failure actions can remove this mission (game_event_reset): nothing of it is read in the loop
	const TDataSetRow taker = _Taker;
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
				CMissionSolo *mission = dynamic_cast<CMissionSolo *>(instances[j]);
				if (mission && mission->_Taker == taker)
					mission->onFailure( true,false );
			}
		}
		else
			nlwarning("<MISSIONS> : invalid child template %u",templ->ChildrenMissions[i] );
	}
}

//----------------------------------------------------------------------------
void CMissionSolo::onFailure(bool ignoreJumps, bool sendMessage)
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

	if ( getProcessingState() == CMissionBaseBehaviour::Normal  )
	{
		CCharacter * user = PlayerManager.getChar( _Taker );
		if (user != NULL)
		{
			if (sendMessage && !templ->Tags.NoList && !templ->Tags.AutoRemove)
				CCharacter::sendDynamicSystemMessage(_Taker, "MISSION_FAILED");

			if ( templ->Tags.NoList || isChained() || templ->Tags.AutoRemove )
				user->removeMission(getTemplateId(), mr_fail);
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
void CMissionSolo::forceSuccess()
{
	CMissionTemplate * templ = CMissionManager::getInstance()->getTemplate( _Mission->getTemplateId() );
	nlassert(templ);
	CCharacter * user = PlayerManager.getChar( _Taker );
	if ( user )
	{
		_ProcessingState = Normal;
		CMissionEventMissionDone  event(templ->Alias);
		user->addSuccessfulMissions( *templ );
		if ( !templ->Tags.NoList && !templ->Tags.AutoRemove )
			CCharacter::sendDynamicSystemMessage( user->getId(), isChained()?"EGS_MISSION_STEP_SUCCESS":"EGS_MISSION_SUCCESS");
		// the failure actions of the other instances or of the children can remove this mission (game_event_reset) or
		// end it (fail_mission_cat, a nested success): the event is still processed, and nothing of this mission is used
		NLMISC::CRefPtr<CMissionBaseBehaviour> self = this;
		CMissionManager::getInstance()->missionDoneOnce(templ, this);
		if (self != nullptr)
			stopChildren();
		if (self == nullptr || getFinished())
		{
			user->processMissionEvent(event);
			return;
		}

		// only remove no list missions, other must be manually removed by user
		if ( templ->Tags.NoList || isChained() || templ->Tags.AutoRemove )
		{
			updateEncyclopedia();
			user->removeMission(getTemplateId(), mr_success);
		}
		else
		{
			setSuccessFlag();
		}

		// The mission is done before the event, as when its last step ends: the event can end a parent mission, which
		// removes its children, this one among them. Nothing of this mission is used from here
		user->processMissionEvent(event);
	}
	else
		nlwarning("<MISSIONS> alias %s : invalid user", CPrimitivesParser::aliasToString(templ->Alias).c_str());
}

CCharacter* CMissionSolo::getMainEntity()
{
	return PlayerManager.getChar(_Taker);
}
