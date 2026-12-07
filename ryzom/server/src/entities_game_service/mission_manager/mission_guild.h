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

#ifndef RY_MISSION_GUILD_H
#define RY_MISSION_GUILD_H

#include "egs_pd.h"

/**
 * <Class description>
 * \author Nicolas Brigand
 * \author Nevrax France
 * \date 2004
 */
class CMissionGuild : public EGSPD::CMissionGuildPD
{
	NL_INSTANCE_COUNTER_DECL(CMissionGuild);
public:

	CMissionGuild() : _Chained(false) { }

	inline void setGuild( uint32 guildId );
	uint32 getGuildId() const { return _GuildId; }
	/// the member who took the mission. Guild missions are not saved (neither is their guild): it lives as long as the
	/// mission
	void setTaker(const NLMISC::CEntityId &taker) { _Taker = taker; }
	const NLMISC::CEntityId &getTaker() const { return _Taker; }
	/// the member whose event the guild processes for this mission, set while it is processed (Unknown otherwise)
	void setActingMember(const NLMISC::CEntityId &member) { _ActingMember = member; }
	/// The one member that receives what an action gives without its group or guild option: the member whose event ended
	/// the step, else the member who took the mission, when online. NULL when neither is online
	CCharacter *getReceivingMember();
	/// override
	void updateUsersJournalEntry() NL_OVERRIDE;
	/// override
	void clearUsersJournalEntry() NL_OVERRIDE;
	/// override
	void setupEscort(const std::vector<TAIAlias> & aliases) NL_OVERRIDE;
	/// override
	void getEntities(std::vector<TDataSetRow>& entities) NL_OVERRIDE;
	/// override
	void stopChildren() NL_OVERRIDE;
	/// override
	void onFailure(bool ignoreJumps,bool sendMessage = true) NL_OVERRIDE;
	/// force mission success
	void forceSuccess() NL_OVERRIDE;
	/// return the mission main character ( user, group leader,...)
	CCharacter* getMainEntity() NL_OVERRIDE;
	/// during the execution of the mission does the compiler encounter a 'chain_mission' ?
	bool isChained() { return _Chained; }
	/// when executing a 'chain_mission' set this flag to let know that we have chained
	void setChained(bool b=true) { _Chained = b; }

private:
	uint32 _GuildId;
	bool _Chained;
	NLMISC::CEntityId _Taker;
	NLMISC::CEntityId _ActingMember;
};

void CMissionGuild::setGuild( uint32 guildId )
{
	_GuildId = guildId;
}

#endif // RY_MISSION_GUILD_H

/* End of mission_guild.h */
