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

#ifndef RY_MISSION_BASE_BEHAVIOUR_H
#define RY_MISSION_BASE_BEHAVIOUR_H

#include "game_share/string_manager_sender.h"
#include "mission_manager/mission_event.h"
#include "game_share/season.h"
#include "nel/misc/smart_ptr.h"

namespace EGSPD
{
	class CGuildMemberPD;
	class CGuildPD;
	class CGuildContainerPD;
	class CActiveStepStatePD;
	class CActiveStepPD;
	class CDoneStepPD;
	class CMissionCompassPD;
	class CMissionPD;
	class CMissionGuildPD;
	class CMissionTeamPD;
	class CMissionSoloPD;
	
	void init(uint32 overrideDbId);
};

class CMissionActionSetTeleport;
class CCharacter;
class CMissionTemplate;
class CGameItemPtr;

/**
 * Base gameplay implementations for missions
 * \author Nicolas Brigand
 * \author Nevrax France
 * \date 2004
 */
class CMissionBaseBehaviour : public NLMISC::CRefCount
{
public:
	/// struct representing a mission bot chat
	struct CBotChat
	{
		/// true if a gift is needed
		bool Gift;
		/// index of the involved step
		uint StepIndex;
	};
	
	/// the mission processing state
	enum TProcessingState
	{
		Normal = 0,
		InJump,			// jump instruction encountered : we must proceed with jumps special cleanup and stop action processing
		Complete,		// have to bail out from the current sequence and make the mission complete
		Failed,			// have to bail out from the current sequence and make the mission fail
		ActionFailed,   // have to bail out from the current sequence and make the mission step fail
		Init,			// Init state during instance initialization (activation of step disabled)
	};

	// constructor
	CMissionBaseBehaviour()
	{
		// will be inited
		_Mission = NULL;
	}

	/// init the mission members
	void onCreation(TAIAlias giver);
	/// init the mission members
	void onLoad();
	/// put the mission ingame
	void putInGame();

	///\name text/database related methods
	//@{
	/// send the mission current context menu. fill the textInfos vector. Each pair of this vector contains:
	/// - a bool set to true if the optiion needs a gift
	/// - the text Id of the menu option
	void sendContextTexts(const TDataSetRow& user, const TDataSetRow& interlocutor, std::vector< std::pair<bool,uint32> >& textInfos);
	/// fill a vector of bool. each entry is set to true if the option is a bot gift
	void getBotChatOptions(const TDataSetRow& interlocutor, std::vector<CBotChat> & botChats);
	/// override the mission description
	void overrideDesc( uint32 descIndex );
	/// send the mission description text
	uint32 sendDesc( const TDataSetRow & user );
	/// add a target to the missin compass. targetId is either the bot /place id
	void addCompassTarget( uint32 targetId, bool isBot );
	/// remove a bot from the compass
	void removeCompassBot( TAIAlias bot );
	/// remove a place from the compass
	void removeCompassPlace( uint16 placeId );
	//@}

	
	///\name event processing methods
	//@{
	/// retur the processing state of the mission
	TProcessingState getProcessingState(){ return _ProcessingState; }
	/// set the mission current processing state
	void setProcessingState(TProcessingState state){ _ProcessingState = state;}
	/// process a game event. It process the first event of  the list. All events triggered during the process are added to the list to be processed later
	/// we process in two passes because event processing can lead to the deletion of the mission, among other things
	CMissionEvent::TResult processEvent( const TDataSetRow & userRow, std::list< CMissionEvent* > & eventList,uint32 stepIndex );
	/// test if the generic contrainsts are met (time...)
	bool checkConstraints( bool logForProcessingEvent=true, const std::string dbgPrefix=std::string() ) const;
	/// jump to a specific point of the mission
	void jump( uint32 step, uint32 action, std::list< CMissionEvent * > & eventList);
	/// set the mission timer
	void setTimer( NLMISC::TGameCycle cycle );
	/// activate mission steps
	void activateInitialSteps(std::list< CMissionEvent * > & eventList);
	// flag the mission as finished
	void setSuccessFlag();
	void setFailureFlag();
	//@}
	
	/// setup an escort state
	virtual void setupEscort(const std::vector<TAIAlias> & aliases) = 0;
	/// fill a vector with all the entities that can achive the mission
	virtual void getEntities(std::vector<TDataSetRow>& entities) = 0;
	/// return the mission main character ( user, group leader,...)
	virtual CCharacter* getMainEntity() = 0;
	/// clear the users journal entry corresponding to this mission
	virtual void clearUsersJournalEntry() = 0;
	/// clear one entry of a user's team and guild missions (GROUP:MISSIONS), for a mission or for a user who leaves
	static void clearGroupJournalEntry(CCharacter &user, uint8 clientIndex);
	/// update the users journal entry corresponding to this mission
	virtual void updateUsersJournalEntry() = 0;
	/// stop all children missions that have the same taker
	virtual void stopChildren() = 0;
	/// On failure processing: the failure actions (launchFailureActions), the processing state they leave, then the
	/// events they left (processHandlerEvents)
	virtual void onFailure(bool ignoreJumps, bool sendMessage = true) = 0;
	/// take the entity that waits for the mission out of the queue the mission is in (between its queue_start and
	/// queue_end steps), when the mission fails or is removed. owner is the character of a solo mission: while the
	/// character is loaded, it is not the main entity yet.
	void leaveWaitingQueue(const NLMISC::CEntityId &owner = NLMISC::CEntityId::Unknown);

	///\name dynamic teleport methods methods
	//@{
	void addTeleport(uint32 idx);
	void removeTeleport(uint32 idx);
	void teleport(CCharacter * user,uint tpIndex);
	TAIAlias getTeleportBot(uint32 tpIndex);
	//@}

	/// force mission success
	virtual void forceSuccess() = 0;
	void checkEscortFailure(bool groupWiped);

	/// an gift to a bot was done
	bool itemGiftDone( CCharacter * user,const std::vector< CGameItemPtr > & itemsGiven,uint32 stepIndex, std::vector<uint32> & result );

	const std::vector<uint32>& getStepState(uint32 idx);
	uint8 getClientIndex(){ return _ClientIndex; }
	void setClientIndex( uint8 idx ){ _ClientIndex = idx; }

	/// update taker compass. return the number of entries
	uint updateCompass(CCharacter & user, const std::string & dbPrefix );

	/// apply the consequences of a crash to this mission: a restart of this service (EGSCrash), or the crash of the AI
	/// service that had the AI instances named
	void applyCrashHandler(bool EGSCrash, const std::vector<std::string> & AIInstanceNames );
	
	/// apply the consequences of a player reconnection
	void applyPlayerReconnectHandler();

	/// return true if the mission is consistent with the template
	bool checkConsistencyWithTemplate();

	/// the mission ended successfully so we must check if it unlock some encyclopedia steps
	void updateEncyclopedia();
	
protected:
	/// launch the failure actions of the mission and the failure of its steps. The failure block is disarmed before they
	/// are launched: a jump among them can arm the failure block of the part it jumps to, which stays armed. When they
	/// leave the processing state Normal their events are processed; a fail among them, or an action that fails, leaves
	/// it Normal: the mission fails already. After a jump or an end the events (of the actions, and of the activation of
	/// the steps jumped to) stay in the list, to be processed once the caller has handled the processing state:
	/// processEvent launches the actions of a step of this mission only in the state Normal
	void launchFailureActions(bool ignoreJumps, std::list<CMissionEvent *> &eventList);
	/// the character who processes the events of the actions of the handlers of this mission (failure, crash, player
	/// reconnect): the main entity, or for a guild mission a member online. NULL when there is none
	CCharacter *getHandlerEventsUser();
	/// process those events (allocated on the heap) with that character, each on its own, or free them with a warning
	/// when there is none. Nothing of the mission is used: the events can remove it. The list is empty after the call
	static void processHandlerEvents(CCharacter *user, std::list<CMissionEvent *> &eventList, TAIAlias missionAlias);

	/// monitoring: the user is not of the mission, but the CSR that monitors the missions of the character who has it.
	/// Its entry has no compass, and its texts are made for the CSR as if the mission were its own: a text with the
	/// name of the player has the name of the CSR.
	void updateUserJournalEntry( CCharacter & user, const std::string & dbPrefix, bool monitoring = false );
	template <class DBType>
	void _updateUserJournalEntry( CCharacter & user, DBType &missionDb, bool monitoring);

	template <class DBType>
	uint _updateCompass(CCharacter & user, DBType &missionDb);

	/// The name of a target that was sent to a character for one of the TARGET entries of the mission. Each character of
	/// a team or guild mission has its own, and an entry shows another target once one before it is removed.
	struct CSentTargetName
	{
		CSentTargetName()
			: BotId(0)
			, Place(0)
			, BotName(0)
			, TitleId(0)
		{
		}

		/// the target, as in CMissionCompassPD
		uint32 BotId;
		uint32 Place;
		/// the name the bot had (its NAME_STRING_ID), 0 for a place
		uint32 BotName;
		/// the dynamic string the name was sent as, 0 when no name was sent
		uint32 TitleId;
	};
	typedef std::map<NLMISC::CEntityId, std::vector<CSentTargetName> > TSentTargetNames;

	CMissionEvent::TResult processEventForStep( const TDataSetRow & userRow,  EGSPD::CActiveStepPD & step, CMissionEvent & event );
	EGSPD::CMissionPD*	_Mission;
	TProcessingState	_ProcessingState;
	uint8				_ClientIndex;

private:
	/// for each character whose compass is updated, what the TARGET entries were given
	TSentTargetNames	m_SentTargetNames;
};

#endif // RY_MISSION_BASE_BEHAVIOUR_H

/* End of mission_base_behaviour.h */

