// Ryzom - MMORPG Framework <http://dev.ryzom.com/projects/ryzom/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2023  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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

#include <set>

#include "session_browser_server.h"
#include "nel/misc/command.h"


#include "game_share/singleton_registry.h"
#include "game_share/ring_session_manager_itf.h"
#include "game_share/character_sync_itf.h"
#include "game_share/utils.h"
#include "server_share/mysql_wrapper.h"
#include "game_share/shard_names.h"
#include "game_share/r2_share_itf.h"

using namespace std;
using namespace NLMISC;
using namespace NLNET;
using namespace RSMGR;
using namespace MSW;
using namespace CHARSYNC;
using namespace R2;


CVariable<string>	MaxRingPoints("sbs", "MaxRingPoints", "A string that contains the maximum ring points in each ecosystem (e.g A3:D8:F5:J9:L2:R4)", "A1:D9:F9:J9:L9:R9", 0, true);
CVariable<uint32> SBSAuthTimeout("sbs", "SBSAuthTimeout", "Seconds a client connection has to authenticate before it is dropped", 30, 0, true);
CVariable<uint32> SBSAuthCheckPeriod("sbs", "SBSAuthCheckPeriod", "Seconds between two checks of the authenticated users against the ring database: a connection whose user has logged in again or out is dropped", 60, 0, true);

// A message of more than 1 MB is dropped by the client (DefaultMaxExpectedBlockSize), and its send asserts here
// (DefaultMaxSentBlockSize): a list of sessions stops before that, with a warning
static const uint32 s_MaxSessionListBytes = 900 * 1024;

#ifndef UNIT_TEST_ENV
// force admin module and command executor to link in
extern void admin_modules_forceLink();

void foo()
{
	admin_modules_forceLink();
}
#else
void session_browser_force_link()
{
}
#endif

#define	CHECK_AUTH_WITH_USERID(from, userId)	\
{ \
	const uint32 *puserId = _ClientAuths.getB(from); \
	if (puserId == NULL || *puserId != userId) \
	{ \
		nlwarning("Unauthorised access from %s, with user %u, disconnect", from->getTcpSock()->remoteAddr().asString().c_str(), userId); \
		CSessionBrowserServerWebItf::_CallbackServer->disconnect(from); \
		return; \
	} \
} \

#define	CHECK_AUTH_WITH_CHARID(from, charId)	\
{ \
	uint32 userId = charId >> 4; \
	CHECK_AUTH_WITH_USERID(from, userId); \
} \

// for a request that names no user: the connection is one of an authenticated user
#define CHECK_AUTH(from)                                                                                                                  \
	{                                                                                                                                     \
		if (_ClientAuths.getB(from) == NULL)                                                                                              \
		{                                                                                                                                 \
			nlwarning("Unauthorised access from %s, not authenticated, disconnect", from->getTcpSock()->remoteAddr().asString().c_str()); \
			CSessionBrowserServerWebItf::_CallbackServer->disconnect(from);                                                               \
			return;                                                                                                                       \
		}                                                                                                                                 \
	}

/// The size a session takes in a list sent to a client, near enough: its texts and room for the rest of it
static uint32 sessionDescSize(const TSessionDesc &sd)
{
	return (uint32)(sd.getOwnerName().size() + sd.getTitle().size() + sd.getDescription().size() + sd.getLanguage().size()) + 128;
}


// The session browser module
class CSessionBrowserServerMod 
	:	public CEmptyModuleServiceBehav<CEmptyModuleCommBehav<CEmptySocketBehav<CModuleBase> > >,
		public CSessionBrowserServerWebItf,
		public CRingSessionManagerWebClientItf
{

	typedef uint32	TUserId;

	// Ring database connection
	MSW::CConnection		_RingDB;

	/// Address of the SU server
	CInetHost	_ServerAddress;

	// date of last SU connection attempt
	time_t		_LastConnAttempt;

	/// flag stating the connection state with SU
	bool		_ServerConnected;

//	typedef map<TSockId, CLoginCookie>	TClientAuths;
	typedef CTwinMap<TSockId, TUserId>	TClientAuths;
	/// client auth info
	TClientAuths	_ClientAuths;

	typedef std::map<TSockId, CLoginCookie> TAuthCookies;
	/// The cookie each authenticated connection authenticated with, checked against the database every SBSAuthCheckPeriod
	TAuthCookies m_AuthCookies;

	typedef std::map<TSockId, time_t> TPendingAuths;
	/// The date of each connection that has not authenticated yet, dropped after SBSAuthTimeout
	TPendingAuths m_PendingAuths;

	/// The date of the last check of the authenticated users
	time_t m_LastAuthCheck;

	// Proxy to ServerEditionModule
	NLNET::TModuleProxyPtr	_ServerEditionProxy;

public:
	CSessionBrowserServerMod()
	    : _LastConnAttempt(0)
	    , _ServerConnected(false)
	    , m_LastAuthCheck(0)
	{
	}

	bool initModule(const TParsedCommandLine &initInfo)
	{
		// recall base class
		bool ret = CModuleBase::initModule(initInfo);

		const TParsedCommandLine *sa = initInfo.getParam("suAddr");
		BOMB_IF(sa == NULL, "Failed to find param 'suAddr' in init param", return false);

		_ServerAddress = CInetHost(sa->ParamValue);
		nldebug("Initializing module, SU at %s", _ServerAddress.toStringLong().c_str());
		BOMB_IF(!_ServerAddress.isValid(), "Invalid server address in '"<<sa->ParamValue<<"'", return false);

		const TParsedCommandLine *lp = initInfo.getParam("listenPort");
		BOMB_IF(lp == NULL, "Failed to find param 'listenPort' in init param", return false);

		uint16 port;
		NLMISC::fromString(lp->ParamValue, port);
		BOMB_IF(port == 0, "Invalid listen port '"<<lp->ParamValue<<"'", return false);

		// open the server on all network interfaces: the clients connect to this port (the port of their frontend plus
		// SBSPortOffset), the BindAddress setting of the service only applies to the service ports
		CInetAddress anyAddress; // the dual stack any address
		anyAddress.setPort(port);
		openItf(anyAddress);

		// init ring db
		const TParsedCommandLine *initRingDb = initInfo.getParam("ring_db");
		if (initRingDb  == NULL)
		{
			nlwarning("RSM : missing ring db connection information");
			return false;
		}
		
		// connect to the database
		if (!_RingDB.connect(*initRingDb))
		{
			nlwarning("Failed to connect to database using %s", initRingDb->toString().c_str());
			return false;
		}
		
		CShardNames::getInstance().init(IService::getInstance()->ConfigFile);

		return ret;
	}

	void onModuleUpdate()
	{
		time_t now = CTime::getSecondsSince1970();
		// check connection with the SU server
		if (!CRingSessionManagerWebClientItf::_CallbackClient->connected() && now - _LastConnAttempt > 5)
		{
			// time to try a connection
			_LastConnAttempt = now;

			try
			{
				nldebug("Connecting to SU at %s...", _ServerAddress.toStringLong().c_str());
				CRingSessionManagerWebClientItf::connectItf(_ServerAddress);
			}
			catch(...)
			{
				nldebug("Connection failed");
				// failed to connect :(
			}
			_ServerConnected = CRingSessionManagerWebClientItf::_CallbackClient->connected();
		}
		else
		{
			// just update the interfaces
			CRingSessionManagerWebClientItf::update();
			CSessionBrowserServerWebItf::update();

			checkClientAuths(now);
		}
	}

	/// Drop the client connections that do not authenticate in time, and the authenticated ones whose user has a
	/// cookie other than the one it authenticated with (it logged in again, or out, which clears it) or is no longer
	/// logged in
	void checkClientAuths(time_t now)
	{
		for (TPendingAuths::iterator it(m_PendingAuths.begin()); it != m_PendingAuths.end();)
		{
			if (now - it->second > (time_t)SBSAuthTimeout.get())
			{
				TSockId from = it->first;
				nlinfo("SBS : connection %s did not authenticate within %u seconds, disconnect", from->getTcpSock()->remoteAddr().asString().c_str(), SBSAuthTimeout.get());
				m_PendingAuths.erase(it++);
				CSessionBrowserServerWebItf::_CallbackServer->disconnect(from);
			}
			else
			{
				++it;
			}
		}

		if (now - m_LastAuthCheck < (time_t)SBSAuthCheckPeriod.get())
			return;
		m_LastAuthCheck = now;
		if (m_AuthCookies.empty())
			return;

		// one request for all the authenticated users
		CSString query;
		query << "SELECT user_id, cookie, current_status FROM ring_users WHERE user_id IN (";
		for (TAuthCookies::const_iterator it(m_AuthCookies.begin()); it != m_AuthCookies.end(); ++it)
		{
			const TUserId *userId = _ClientAuths.getB(it->first);
			if (it != m_AuthCookies.begin())
				query << ",";
			query << (userId != NULL ? *userId : 0);
		}
		query << ")";
		if (!_RingDB.query(query))
		{
			nlwarning("SBS : failed to read the ring users of the authenticated connections, they are checked again in %u seconds", SBSAuthCheckPeriod.get());
			return;
		}

		// the cookie and the status of each user
		typedef std::map<TUserId, std::pair<std::string, std::string>> TUserStates;
		TUserStates users;
		{
			CUniquePtr<CStoreResult> result(_RingDB.storeResult());
			for (uint32 i = 0; i < result->getNumRows(); ++i)
			{
				result->fetchRow();
				TUserId userId;
				std::pair<std::string, std::string> cookieAndStatus;
				result->getField(0, userId);
				result->getField(1, cookieAndStatus.first);
				result->getField(2, cookieAndStatus.second);
				users[userId] = cookieAndStatus;
			}
		}

		std::vector<TSockId> dropped;
		for (TAuthCookies::const_iterator it(m_AuthCookies.begin()); it != m_AuthCookies.end(); ++it)
		{
			const TUserId *userId = _ClientAuths.getB(it->first);
			TUserStates::const_iterator user(userId != NULL ? users.find(*userId) : users.end());
			const char *reason = NULL;
			if (user == users.end())
			{
				reason = "has no ring user";
			}
			else
			{
				CLoginCookie cookie;
				cookie.setFromString(user->second.first);
				if (!cookie.isValid() || cookie != it->second)
					reason = "has logged in again or out since";
				else if (user->second.second != "cs_online" && user->second.second != "cs_logged")
					reason = "is no longer logged in";
			}
			if (reason != NULL)
			{
				nlinfo("SBS : the user %u of connection %s %s, disconnect", userId != NULL ? *userId : 0, it->first->getTcpSock()->remoteAddr().asString().c_str(), reason);
				dropped.push_back(it->first);
			}
		}
		for (uint i = 0; i < dropped.size(); ++i)
		{
			m_AuthCookies.erase(dropped[i]);
			if (_ClientAuths.getB(dropped[i]) != NULL)
				_ClientAuths.removeWithA(dropped[i]);
			CSessionBrowserServerWebItf::_CallbackServer->disconnect(dropped[i]);
		}
	}
	 
	void onModuleUp(NLNET::IModuleProxy *moduleProxy)
	{
		std::string moduleName = moduleProxy->getModuleClassName();
		if (moduleName == "ServerEditionModule")
		{
			_ServerEditionProxy = moduleProxy;
		}
	}

	void onModuleDown(NLNET::IModuleProxy *moduleProxy)
	{
		std::string moduleName = moduleProxy->getModuleClassName();
		if (moduleName == "ServerEditionModule")
		{
			_ServerEditionProxy = NULL;
		}
	}


	///////////////////////////////////////////////////////////////////////
	// CRingSessionManagerWebItf implementation
	///////////////////////////////////////////////////////////////////////

	/// Connection callback : a new interface client connect
	virtual void on_CRingSessionManagerWeb_Connection(NLNET::TSockId from)
	{
		if (!_ServerConnected)
		{
			// the server is out, disconnect the client
			CSessionBrowserServerWebItf::_CallbackServer->disconnect(from);
		}
	}
	/// Disconnection callback : one of the interface client disconnect
	virtual void on_CRingSessionManagerWeb_Disconnection(NLNET::TSockId from)
	{
		// TODO : remove any pending request for this client

		// erase the free trial info (if any)
		const TUserId *puid = _ClientAuths.getB(from);
		if (puid != NULL)
		{
			// erase auth info
			_ClientAuths.removeWithA(from);
		}
	}
	virtual void on_setSessionStartParams(NLNET::TSockId from, uint32 charId, TSessionId sessionId, const std::string& initialIslandLocation, const std::string & initialEntryPoint, const std::string& initialSeason)
	{
		CHECK_AUTH_WITH_CHARID(from, charId);
		CRingSessionManagerWebClientItf::setSessionStartParams(charId, sessionId, initialIslandLocation, initialEntryPoint, initialSeason);			
	}


	// Create or schedule a new session (edit or anim)
	virtual void on_scheduleSession(NLNET::TSockId from, uint32 charId, const TSessionType &sessionType, const std::string &sessionTitle, const std::string &sessionDesc, const TSessionLevel &sessionLevel, /*const TAccessType &accessType, */const TRuleType &ruleType, const TEstimatedDuration &estimatedDuration, uint32 subscriptionSlot, const TAnimMode &animMode, const TRaceFilter &raceFilter, const TReligionFilter &religionFilter, const TGuildFilter &guildFilter, const TShardFilter &shardFilter, const TLevelFilter &levelFilter, const std::string &language, const TSessionOrientation &orientation, bool subscriptionClosed, bool autoInvite)
	{
		CHECK_AUTH_WITH_CHARID(from, charId);
		CRingSessionManagerWebClientItf::scheduleSession(charId, sessionType, sessionTitle, sessionDesc, sessionLevel, /*accessType, */ruleType, estimatedDuration, subscriptionSlot, animMode, raceFilter, religionFilter, guildFilter, shardFilter, levelFilter, language, orientation, subscriptionClosed, autoInvite);
	}

	// get session info
	virtual void on_getSessionInfo(NLNET::TSockId from, uint32 charId, TSessionId sessionId)
	{
		CHECK_AUTH_WITH_CHARID(from, charId);
		CRingSessionManagerWebClientItf::getSessionInfo(charId, sessionId);
	}


	// Update the information of a planned or running session
	// Return 'invokeResult' : 0 : ok, session updated
	//                         1 : unknown character
	//                         2 : unknown session
	//                         3 : char don't own the session
	//                         4 : session is closed, no update allowed
	//                         5 : invalid parameter (level, duration or language)
	//                         6 : the session could not be updated
	virtual void on_updateSessionInfo(NLNET::TSockId from, uint32 charId, TSessionId sessionId, const std::string &sessionTitle, uint32 plannedDate, const std::string &sessionDesc, const R2::TSessionLevel &sessionLevel, /*const TAccessType &accessType, */const TEstimatedDuration &estimatedDuration, uint32 subscriptionSlot, const TRaceFilter &raceFilter, const TReligionFilter &religionFilter, const TGuildFilter &guildFilter, const TShardFilter &shardFilter, const TLevelFilter &levelFilter, bool subscriptionClosed, bool autoInvite, const std::string &language, const TSessionOrientation &orientation)
	{
		CHECK_AUTH_WITH_CHARID(from, charId);
		CRingSessionManagerWebClientItf::updateSessionInfo(charId, sessionId, sessionTitle, plannedDate, sessionDesc, sessionLevel, /*accessType, */estimatedDuration, subscriptionSlot, raceFilter, religionFilter, guildFilter, shardFilter, levelFilter, subscriptionClosed, autoInvite, language, orientation);
	}

	// Cancel a plannified session
	// Return 'invokeResult' : 0 : ok, session canceled
	//                         1 : unknown char
	//                         2 : unknown session
	//                         3 : char don't own the session
	//                         4 : session not in planned state
	//                         5 : the session is being started
	virtual void on_cancelSession(NLNET::TSockId from, uint32 charId, TSessionId sessionId)
	{
		CHECK_AUTH_WITH_CHARID(from, charId);
		CRingSessionManagerWebClientItf::cancelSession(charId, sessionId);
	}

	// start a planned session
	// Return 'invokeResult' : 0 : ok, session started
	//                         1 : char not found
	//                         2 : session not found
	//                         3 : session not own by user
	//                         4 : user is already have a running session of this type
	//                         5 : session server failure
	virtual void on_startSession(NLNET::TSockId from, uint32 charId, TSessionId sessionId)
	{
		CHECK_AUTH_WITH_CHARID(from, charId);
		CRingSessionManagerWebClientItf::startSession(charId, sessionId);
	}

	// Close a running session
	// Return 'invokeResult' : 0 : ok, session closed (or about to close)
	//                         1 : session not found
	//                         2 : char don't own the session
	//                         3 : session not open
	//                         4 : failed to close the session, internal error
	virtual void on_closeSession(NLNET::TSockId from, uint32 charId, TSessionId sessionId)
	{
		CHECK_AUTH_WITH_CHARID(from, charId);
		CRingSessionManagerWebClientItf::closeSession(charId, sessionId);
	}

	// Close the current edit session of the character
	// Return 'invokeResult' : 0 : ok, session closed (or about to close), or the removal of its saved file asked for
	//                         2 : the edit session could not be looked up, database error
	//                         3 : no session server to remove the saved file of a session that does not run
	//                         4 : the character has no edit session
	//                         5 : the edit session could not be loaded
	virtual void on_closeEditSession(NLNET::TSockId from, uint32 charId)
	{
		CHECK_AUTH_WITH_CHARID(from, charId);
		CRingSessionManagerWebClientItf::closeEditSession(charId);
	}

	// Close the animation sessions that the character owns and that are open, and nothing else
	// Return 'invokeResult' : 0 : ok, sessions closed (or about to close)
	//                         1 : char not found
	//                         2 : failed to close the sessions, internal error
	//                         3 : the character owns no open animation session
	virtual void on_closeAnimSessions(NLNET::TSockId from, uint32 charId)
	{
		CHECK_AUTH_WITH_CHARID(from, charId);
		CRingSessionManagerWebClientItf::closeAnimSessions(charId);
	}

	// Hibernat an edit session (if open)
	// Return 'invokeResult' : 0 : ok
	//                         1 : not ok
	virtual void on_hibernateEditSession(NLNET::TSockId from, uint32 charId)
	{
		CHECK_AUTH_WITH_CHARID(from, charId);
		CRingSessionManagerWebClientItf::hibernateEditSession(charId);
	}

	// Add a character in a user friend list
	// Return 'invokeResult' : 0 : ok
	//                         1 : user not found
	//                         2 : friend char not found
	//                         3 : char already friend
	virtual void on_addFriendCharacter(NLNET::TSockId from, uint32 userId, uint32 friendCharId)
	{
		CHECK_AUTH_WITH_USERID(from, userId);
		CRingSessionManagerWebClientItf::addFriendCharacter(userId, friendCharId);
	}

	// Repove a character from a user friend list
	// Return 'invokeResult' : 0 : ok
	//                         1 : user not found
	//                         2 : friend char not found
	//                         3 : char not friend
	virtual void on_removeFriendCharacter(NLNET::TSockId from, uint32 userId, uint32 friendCharId)
	{
		CHECK_AUTH_WITH_USERID(from, userId);
		CRingSessionManagerWebClientItf::removeFriendCharacter(userId, friendCharId);
	}

	// Add a character to a user ban list. This ban the user that own the character
	// Return 'invokeResult' : 0 : ok
	//                         1 : user not found
	//                         2 : banned char not found
	//                         3 : char already banned by user
	virtual void on_addBannedCharacter(NLNET::TSockId from, uint32 userId, uint32 bannedCharId)
	{
		CHECK_AUTH_WITH_USERID(from, userId);
		CRingSessionManagerWebClientItf::addBannedCharacter(userId, bannedCharId);
	}

	// Remove a character from a user ban list.
	// Return 'invokeResult' : 0 : ok
	//                         1 : user not found
	//                         2 : banned char not found
	//                         3 : char not banned by user
	virtual void on_removeBannedCharacter(NLNET::TSockId from, uint32 userId, uint32 bannedCharId)
	{
		CHECK_AUTH_WITH_USERID(from, userId);
		CRingSessionManagerWebClientItf::removeBannedCharacter(userId, bannedCharId);
	}

	// Add a character in a DM user friend list
	// Return 'invokeResult' : 0 : ok
	//                         1 : user not found
	//                         2 : friend char not found
	//                         3 : char already DM friend
	virtual void on_addFriendDMCharacter(NLNET::TSockId from, uint32 userId, uint32 friendDMCharId)
	{
		CHECK_AUTH_WITH_USERID(from, userId);
		CRingSessionManagerWebClientItf::addFriendDMCharacter(userId, friendDMCharId);
	}

	// Remove a character from a DM user friend list
	// Return 'invokeResult' : 0 : ok
	//                         1 : user not found
	//                         2 : friend char not found
	//                         3 : char not friend
	virtual void on_removeFriendDMCharacter(NLNET::TSockId from, uint32 userId, uint32 friendDMCharId)
	{
		CHECK_AUTH_WITH_USERID(from, userId);
		CRingSessionManagerWebClientItf::removeFriendDMCharacter(userId, friendDMCharId);
	}

	// Set the comment associated to a known character entry
	// Return 'invokeResult' : 0 : ok
	//                         1 : user not found
	//                         2 : known character entry not found
	//                         3 : character relation don't match the set comments relation
	//                         4 : internal error
	virtual void on_setKnownCharacterComments(NLNET::TSockId from, uint32 userId, uint32 charId, const std::string &relation, const std::string &comments)
	{
		CHECK_AUTH_WITH_USERID(from, userId);
		CRingSessionManagerWebClientItf::setKnownCharacterComments(userId, charId, relation, comments);
	}

	// A user invite a character to help or play in his session
	// charRole is from enum TSessionPartStatus
	// invokeReturn : 0 : ok, character invited
	//                1 : char not found
	//                2 : session not found
	//                3 : invited char not found
	//                4 : char not own the session
	//                5 : char already invited
	//                6 : char role and session type don't match (edit/editor, anim/animator)
	//                7 : charRole is invalid (must be sps_play_invited, sps_edit_invited or sps_anim_invited)
	//                8 : database failure
	//               11 : owner char is not animator in the session
	//               15 : owner char is an animator kicked from the session
	virtual void on_inviteCharacter(NLNET::TSockId from, uint32 ownerCharId, TSessionId sessionId, uint32 invitedCharId, const TSessionPartStatus &charRole)
	{
		CHECK_AUTH_WITH_CHARID(from, ownerCharId);
		CRingSessionManagerWebClientItf::inviteCharacter(ownerCharId, sessionId, invitedCharId, charRole);
	}

	// A user remove an invitation in a session
	// invokeReturn : 0 : ok, character invited
	//                1 : removed char not found
	//                2 : session not found
	//                3 : character already entered in session
	//                4 : invitation not found
	//                5 : owner char don't own the session
	virtual void on_removeInvitedCharacter(NLNET::TSockId from, uint32 ownerCharId, TSessionId sessionId, uint32 removedCharId)
	{
		CHECK_AUTH_WITH_CHARID(from, ownerCharId);
		CRingSessionManagerWebClientItf::removeInvitedCharacter(ownerCharId, sessionId, removedCharId);
	}

	// A character subscribe to a public animation session
	// invokeReturn : 0 : ok, subscription accepted
	//                1 : char not found
	//                2 : session not found
	//                3 : character already subscribed to or invited in the session
	//                4 : session not public (not an animation session, not of public access, or its subscription is closed)
	//                5 : character banned, or a character of its account is kicked from the session
	//                6 : no place left, session is full
	//                7 : session owner not found
	//                8 : internal error
	virtual void on_subscribeSession(NLNET::TSockId from, uint32 charId, TSessionId sessionId)
	{
		CHECK_AUTH_WITH_CHARID(from, charId);
		CRingSessionManagerWebClientItf::subscribeSession(charId, sessionId);
	}

	// A character unsubscribe to a public animation session
	// The character must not join the session in order to unsubscribe
	// invokeReturn : 0 : ok, unsubscription accepted
	//                1 : char not found
	//                2 : session not found
	//                3 : character has not subscribed in the session
	virtual void on_unsubscribeSession(NLNET::TSockId from, uint32 charId, TSessionId sessionId)
	{
		CHECK_AUTH_WITH_CHARID(from, charId);
		CRingSessionManagerWebClientItf::unsubscribeSession(charId, sessionId);
	}

	// A character asks to join (or enter) a running session.
	// It must have been subscribed or invited to the session to be allowed
	virtual void on_joinSession(NLNET::TSockId from, uint32 charId, TSessionId sessionId, const std::string &clientApplication)
	{
		nldebug("joinSession for char %u", charId);
		CHECK_AUTH_WITH_CHARID(from, charId);
		nldebug("  forwarded to SU");
		CRingSessionManagerWebClientItf::joinSession(charId, sessionId, clientApplication);
	}

	// A character asks to join a shard.
	// charId: userId << 4 & charSlot
	// If ingame, charSlot in [0..14], otherwise 15 if outgame
	// The actual shard will be chosen according to current load.
	// Will return a joinSessionResult.
	virtual void on_joinMainland(NLNET::TSockId from, uint32 charId, const std::string &clientApplication)
	{
		nldebug("joinMainland for char %u", charId);
		CHECK_AUTH_WITH_CHARID(from, charId);
		nldebug("  forwarded to SU");
		CRingSessionManagerWebClientItf::joinMainland(charId, clientApplication);
	}

	// Ask to join the edit session for the specified character.
	// If the edit session do not exist, then the SU
	// create it before internally calling the join session request
	// the SU.
	// Return joinSessionResult.
	virtual void on_joinEditSession(NLNET::TSockId from, uint32 charId, const std::string &clientApplication)
	{
		nldebug("joinEditSession for char %u", charId);
		CHECK_AUTH_WITH_CHARID(from, charId);
		nldebug("  forwarded to SU");
		CRingSessionManagerWebClientItf::joinEditSession(charId, clientApplication);
	}

	// Request to have the list of accessible shards with their attributes.
	// This is a dev feature only.
	virtual void on_getShards(NLNET::TSockId from, uint32 charId)
	{
		CHECK_AUTH_WITH_CHARID(from, charId);
		CRingSessionManagerWebClientItf::getShards(charId);
	}

	// Kick a character from a session
	// charId must be the owner of a DM in the session
	// invokeReturn : 0 : ok, character kicked
	//                1 : char not found
	//                2 : session not found
	//                3 : kicked character has no participation in the session
	//                4 : internal error
	//                5 : owner char don't own the session
	//                6 : the owner of the session can't be kicked
	virtual void on_kickCharacter(NLNET::TSockId from, uint32 ownerCharId, TSessionId sessionId, uint32 kickedCharId)
	{
		CHECK_AUTH_WITH_CHARID(from, ownerCharId);
		CRingSessionManagerWebClientItf::kickCharacter(ownerCharId, sessionId, kickedCharId);
	}

	// Unkick a character from a session
	// charId must be the owner of a DM in the session
	// invokeReturn : 0 : ok, character kicked
	//                1 : char not found
	//                2 : session not found
	//                3 : kicked character has no participation in the session
	//                4 : internal error
	//                5 : owner char don't own the session
	virtual void on_unkickCharacter(NLNET::TSockId from, uint32 ownerCharId, TSessionId sessionId, uint32 unkickedCharId)
	{
		CHECK_AUTH_WITH_CHARID(from, ownerCharId);
		CRingSessionManagerWebClientItf::unkickCharacter(ownerCharId, sessionId, unkickedCharId);
	}

	// A user invite a guild to play in a session
	// invokeReturn : 0 : ok, guild invited
	//                1 : guild not found
	//                2 : char not found
	//                3 : session not found
	//                4 : guild already invited
	//                5 : char don't own the session
	virtual void on_inviteGuild(NLNET::TSockId from, uint32 charId, TSessionId sessionId, uint32 guildId)
	{
		CHECK_AUTH_WITH_CHARID(from, charId);
		CRingSessionManagerWebClientItf::inviteGuild(charId, sessionId, guildId);
	}

	// Remove a guild invitation in a session
	// invokeReturn : 0 : ok, guild invited
	//                1 : guild not found
	//                2 : char not found
	//                3 : session not found
	//                4 : guild not invited
	//                5 : char don't own the session
	virtual void on_removeInvitedGuild(NLNET::TSockId from, uint32 charId, TSessionId sessionId, uint32 guildId)
	{
		CHECK_AUTH_WITH_CHARID(from, charId);
		CRingSessionManagerWebClientItf::removeInvitedGuild(charId, sessionId, guildId);
	}

	// Set the additionnal scenario info
	// playType is the enumerated type TPlayType
	// invokeReturn : 0 : ok, info setted
	//                1 : scenario not found
	//                2 : char not owner of session
	//                3 : char not found
	virtual void on_setScenarioInfo(NLNET::TSockId from, uint32 charId, TSessionId sessionId, const std::string &title, uint32 numPlayer, const std::string &playType)
	{
		CHECK_AUTH_WITH_CHARID(from, charId);
		CRingSessionManagerWebClientItf::setScenarioInfo(charId, sessionId, title, numPlayer, playType);
	}

	// Add an entry in the session journal
	// invokeReturn : 0 : ok, entry added
	//                1 : scenario not found
	//                2 : user can't post in this journal
	virtual void on_addJournalEntry(NLNET::TSockId from, uint32 charId, TSessionId sessionId, const std::string &entryType, const std::string &text)
	{
		CHECK_AUTH_WITH_CHARID(from, charId);
		CRingSessionManagerWebClientItf::addJournalEntry(charId, sessionId, entryType, text);
	}

	// Set the rating for a scenario
	// invokeReturn : 0 : ok, rating set
	//                1 : scenario not found
	//                2 : char is not found
	//                3 : char is not a participant of session
	//                4 : no session log for the session
	//                5 : char is banned from session
	//                6 : session not found
	//                7 : scenario not found
	//                8 : internal error
	virtual void on_setPlayerRating(NLNET::TSockId from, uint32 charId, TSessionId sessionId, 
		uint32 rateFun, 
		uint32 rateDifficulty, 
		uint32 rateAccessibility, 
		uint32 rateOriginality, 
		uint32 rateDirection)
	{
		CHECK_AUTH_WITH_CHARID(from, charId);
		CRingSessionManagerWebClientItf::setPlayerRating(charId, sessionId, rateFun, rateDifficulty, rateAccessibility, rateOriginality, rateDirection);
	}


	///////////////////////////////////////////////////////////////////////
	// CSessionBrowserServerWebItf implementation
	///////////////////////////////////////////////////////////////////////
	/// Connection callback : a new interface client connect
	virtual void on_CSessionBrowserServerWeb_Connection(NLNET::TSockId from)
	{
		// the client authenticates first (see checkClientAuths)
		m_PendingAuths[from] = CTime::getSecondsSince1970();
	}

	/// Disconnection callback : one of the interface client disconnect
	virtual void on_CSessionBrowserServerWeb_Disconnection(NLNET::TSockId from)
	{
		// remove auth info
		const TUserId *puid = _ClientAuths.getB(from);
		if (puid != NULL)
		{
			_ClientAuths.removeWithA(from);
		}
		m_AuthCookies.erase(from);
		m_PendingAuths.erase(from);
	}

	// The client send it's cookie information to
	// authenticate himself.
	// The cookie value is checked against the value stored.
	// in the database.
	// Furthermore, the server will check
	// evenly the database to see if the user is still
	// online and still have the same cookie
	virtual void on_authenticate(NLNET::TSockId from, uint32 userId, const NLNET::CLoginCookie &cookie)
	{
		// the cookie is a credential: the logs name the user and the address, never the cookie
		nldebug("on_authenticate : connection %s : user %u sent a cookie", from->getTcpSock()->remoteAddr().asString().c_str(), userId);

		// a connection authenticates once, for one user
		const TUserId *authenticatedUserId = _ClientAuths.getB(from);
		if (authenticatedUserId != NULL)
		{
			nlwarning("on_authenticate : connection %s is authenticated for user %u already, its authentication for user %u is ignored",
			    from->getTcpSock()->remoteAddr().asString().c_str(), *authenticatedUserId, userId);
			return;
		}

		// check with the database
		CSString query;
		query << "SELECT cookie, current_status FROM ring_users WHERE user_id = "<<userId;

		if (!_RingDB.query(query))
		{
			nlinfo("Client from '%s' submited an auth cookie for user %u, but DB request failed", from->getTcpSock()->remoteAddr().asString().c_str(), userId);

			// close the connection
			_CallbackServer->disconnect(from);

			return;
		}
		CUniquePtr<CStoreResult> result(_RingDB.storeResult());
		if (result->getNumRows() != 1)
		{
			nlinfo("Client from '%s' submited an auth cookie for user %u, but DB return %u row instead of 1", from->getTcpSock()->remoteAddr().asString().c_str(), userId, result->getNumRows());

			// close the connection
			_CallbackServer->disconnect(from);

			return;
		}

		result->fetchRow();
		string cookieStr;
		string connStatus;
		result->getField(0, cookieStr);
		result->getField(1, connStatus);
		CLoginCookie realCookie;
		realCookie.setFromString(cookieStr);
		if ((!realCookie.isValid()) || (realCookie != cookie))
		{
			nlinfo("Client from '%s' submited an auth cookie for user %u, but it is not the cookie in DB", from->getTcpSock()->remoteAddr().asString().c_str(), userId);

			// close the connection
			_CallbackServer->disconnect(from);

			return;
		}
		if (connStatus != "cs_online")
		{	
			nlinfo("Client from '%s' submited an auth cookie for user %u, but user is not online", from->getTcpSock()->remoteAddr().asString().c_str(), userId);

			// close the connection
			_CallbackServer->disconnect(from);

			return;
		}

		// ok, all check are done
		// The user authenticated with another connection before: that one is dropped (the client opens a new one when
		// it has lost the old one, which can still look open here), and the answers of the session manager, which go
		// by user, come to this one from now on
		const TSockId *previousConnection = _ClientAuths.getA(userId);
		if (previousConnection != NULL)
		{
			TSockId previous = *previousConnection;
			nlinfo("on_authenticate : user %u authenticates with connection %s, its previous connection %s is disconnected",
			    userId, from->getTcpSock()->remoteAddr().asString().c_str(), previous->getTcpSock()->remoteAddr().asString().c_str());
			_ClientAuths.removeWithA(previous);
			m_AuthCookies.erase(previous);
			CSessionBrowserServerWebItf::_CallbackServer->disconnect(previous);
		}

		// store the auth info
		_ClientAuths.add(from, userId);
		m_AuthCookies[from] = cookie;
		m_PendingAuths.erase(from);
	}
	
	// Ask for the list of session that are available
	// for the requesting character.
	virtual void on_getSessionList(NLNET::TSockId from, uint32 charId)
	{
		nldebug("on_getSessionList : getting sessions for char %u (new version)", charId); 
		CHECK_AUTH_WITH_CHARID(from, charId);

		// check for unit test
		if (charId == 0xfffffff0)
		{
			// do not respond to the client
			return;
		}

		// verify session at which the player can connect
		std::set<uint32> allowedSessions;
		std::set<uint32> kickedSessions;

		{

			// The participations of the character say where it is invited. A kick holds for the account, as at the
			// join of the session manager: the kicks are those of every character of the account of the requester
			// (the sixteen ids that follow its user id shifted by four bits). The answer goes to the requester
			// alone.
			uint32 firstCharIdOfAccount = (charId >> 4) << 4;
			CSString query;
			query << "SELECT session_id, kicked, char_id";
			query << " FROM session_participant WHERE char_id >= " << firstCharIdOfAccount << " AND char_id <= " << (firstCharIdOfAccount + 15);
			BOMB_IF(!_RingDB.query(query), "error", CSessionBrowserServerWebItf::_CallbackServer->disconnect(from); return);
			CUniquePtr<CStoreResult> result(_RingDB.storeResult());	
			uint32 row = result->getNumRows();
			uint32 index = 0;

			for (; index != row; ++index)
			{
				uint32 session_id;
				uint32 kicked;
				
				result->fetchRow();
				uint32 partCharId;
				result->getField(0, session_id);
				result->getField(1, kicked);
				result->getField(2, partCharId);
				if (kicked == 0)
				{
					if (partCharId == charId)
						allowedSessions.insert(session_id);
				}
				else
				{
					kickedSessions.insert(session_id);
				}
			}
		}


		// read the character info
		CSString query;
		//					0			1					2					3		4			5		6
		query << "SELECT guild_id, best_combat_level, home_mainland_session_id, race, civilisation, cult, newcomer";
		query << " FROM characters WHERE char_id = "<<charId;

		BOMB_IF(!_RingDB.query(query), "error", CSessionBrowserServerWebItf::_CallbackServer->disconnect(from); return);
		CUniquePtr<CStoreResult> result(_RingDB.storeResult());
		BOMB_IF(result->getNumRows() != 1, "error", CSessionBrowserServerWebItf::_CallbackServer->disconnect(from); return);
		result->fetchRow();
		uint32 guildId;
		uint32 bestCombatLevel;
		uint32 homeMainlandSessionId;
		bool newcomer;
		CHARSYNC::TRace race;
		CHARSYNC::TCivilisation civ;
		CHARSYNC::TCult cult;
		string s;

		result->getField(0, guildId);
		result->getField(1, bestCombatLevel);
		result->getField(2, homeMainlandSessionId);
		result->getField(3, s);
		race = TRace(s);
		result->getField(4, s);
		civ = TCivilisation(s);
		result->getField(5, s);
		cult = TCult(s);
		result->getField(6, newcomer);
		cult = TCult(s);

		uint32 shardIndex = CShardNames::getInstance().getShardIndex((TSessionId)homeMainlandSessionId);
		STOP_IF(shardIndex == 0xffffffff, "Invalid shard name");

		// issue the request in the session table (only Animation Sessions)
		//                     0                    1					2          
		query = "SELECT home_mainland_session_id, guild_id, sessions.session_id,";
		//			3				4         5						6					7
		query << " sessions.title, sessions.owner, start_date, sessions.description, sessions.orientation,";
		// 						8			9				10			11		12		13				14
		query << " sessions.anim_mode, char_name, sessions.level, session_type, lang, access_type, subscription_closed";
		//					15				16					17						18						19					20
		query << ", COUNT(rate_fun), AVG(rate_fun), AVG(rate_difficulty), AVG(rate_accessibility), AVG(rate_originality), AVG(rate_direction)";
		//					21							22
		query << ", scenario.rrp_total, scenario.allow_free_trial";
		query << " FROM sessions LEFT JOIN characters ON sessions.owner = char_id";
		query << " LEFT JOIN session_log ON sessions.session_id = session_log.id";
		query << " LEFT JOIN player_rating ON session_log.scenario_id = player_rating.scenario_id";
		query << " LEFT JOIN scenario ON session_log.scenario_id = scenario.id";
		
		query << " WHERE session_type = 'st_anim'";

		query << " AND state = 'ss_open'";
		query << " AND sessions.newcomer = "<<newcomer;

		// apply guild filter
		query << " AND (guild_filter = 'gf_any_player' OR guild_id = "<<guildId<<")";
		// apply civilisation filter
		if ((civ == TCivilisation::c_neutral) || (civ == TCivilisation::invalid_val))
			query << " AND (FIND_IN_SET('rf_"<<race.toString().substr(2)<<"', race_filter) > 0) ";
		else
			query << " AND (FIND_IN_SET('rf_"<<civ.toString().substr(2)<<"', race_filter) > 0) ";

		// apply religion filter
		query << " AND (FIND_IN_SET('rf_"<<cult.toString().substr(2)<<"', religion_filter) > 0) ";
		// apply shard filter
		query << " AND (FIND_IN_SET('sf_shard"<<toString("%02u", shardIndex)<<"', shard_filter) > 0) ";
		// apply combat level filter
//		const char levelLeter[]="abcdeeeeeeee";
		TSessionLevel combatLevel;
		combatLevel.fromCharacterLevel(bestCombatLevel);
		query << " AND (FIND_IN_SET('lf_"<<combatLevel.toString().substr(3)<<"', level_filter) > 0) ";
//		query << " AND level = 'sl_"<<levelLeter[min(uint32(sizeofarray(levelLeter)-1), (bestCombatLevel-1)/50)]<<"'";
		// apply closed subscription filter
//		query << " AND subscription_closed = 0";

		// A final group by clause to group the player rating for each session record
		query << " GROUP BY sessions.session_id";


		BOMB_IF(!_RingDB.query(query), "error", CSessionBrowserServerWebItf::_CallbackServer->disconnect(from); return);
		CUniquePtr<CStoreResult> result2(_RingDB.storeResult());
//		BOMB_IF(result->getNumFields() != 1, "error", CSessionBrowserServerWebItf::_CallbackServer->disconnect(from); return);

		// parse the result set and build the return vector
		vector<TSessionDesc>	sessionDescs;
		sessionDescs.reserve(result2->getNumRows());
		uint32 listBytes = 0;

		nlinfo("---- sessions ----");
		for (uint i=0; i<result2->getNumRows(); ++i)
		{
			result2->fetchRow();
			TSessionDesc sd;
			uint32 homeSessionId;
//			uint32 guild;
			uint32 sessionNum;
			TAccessType accessType;
			bool	subscriptionClosed;
			bool	autoInvite;
			uint32 nbRating, rateFun, rateDiff, rateAcc, rateOri, rateDir;
			uint32 rrpTotal;
			bool	allowFreeTrial;
			string s;

			// read the data
			result2->getField(2, sessionNum);
			TSessionId sessionId(sessionNum);

//			nlinfo("Session: %d",sessionNum);
			sd.setSessionId(sessionId);
			result2->getField(0, homeSessionId);
			result2->getField(9, s);
			s = CShardNames::getInstance().makeFullName(s, homeSessionId);
//			nlinfo("- Owner: %s",s.c_str());
			sd.setOwnerName(s);
			result2->getField(3, s);
//			nlinfo("- Title: %s",s.c_str());
			sd.setTitle(s);
			result2->getField(6, s);
			sd.setDescription(s);
			result2->getField(7, s);
			sd.setOrientation(TSessionOrientation(s));
//			nlinfo("- Orientation: %s",s.c_str());
			result2->getField(8, s);
			sd.setAnimMode(TAnimMode(s));
			result2->getField(10, s);
			sd.setSessionLevel(TSessionLevel(s));
			result2->getField(12, s);
//			nlinfo("- Language: %s",s.c_str());
			sd.setLanguage(s);
			result2->getField(13, s);
			accessType = TAccessType(s);
			autoInvite = (accessType == TAccessType::at_public);
			result2->getField(14, s);
			NLMISC::fromString(s, subscriptionClosed);

			result2->getField(15, nbRating);
			sd.setNbRating(nbRating);
			result2->getField(16, rateFun);
			sd.setRateFun(rateFun);
			result2->getField(17, rateDiff);
			sd.setRateDifficulty(rateDiff);
			result2->getField(18, rateAcc);
			sd.setRateAccessibility(rateAcc);
			result2->getField(19, rateOri);
			sd.setRateOriginality(rateOri);
			result2->getField(20, rateDir);
			sd.setRateDirection(rateDir);
			result2->getField(21, rrpTotal);
			sd.setScenarioRRPTotal(rrpTotal);
			result2->getField(22, allowFreeTrial);
			sd.setAllowFreeTrial(allowFreeTrial);
			

			uint32 startDate;
			result2->getDateField(5, startDate);
			sd.setLaunchDate(startDate);
			
			sd.setRequesterCharInvited(allowedSessions.find(sessionNum) != allowedSessions.end() || accessType == TAccessType::at_public || autoInvite);
			// (the owner of a session is not held back by a kick of another character of its account)
			uint32 ownerCharId;
			result2->getField(4, ownerCharId);
			sd.setRequesterCharKicked(ownerCharId != charId && kickedSessions.find(sessionNum) != kickedSessions.end());
			
			// Calculate number of connected players
			// TODO : do this a bit faster
			query =  "SELECT COUNT(*) FROM ring_users";
			query << " WHERE current_status='cs_online'";
			query << " AND current_session="<< sd.getSessionId();
			BOMB_IF(!_RingDB.query(query), "error", CSessionBrowserServerWebItf::_CallbackServer->disconnect(from); return);
			CUniquePtr<CStoreResult> result3(_RingDB.storeResult());
			BOMB_IF(result3->getNumRows()<1,"Expected 1 result from SQL nbPlayers request but retrieved none",return);
			uint32 nbPlayers;
			result3->fetchRow();
			result3->getField(0, nbPlayers);
			sd.setNbConnectedPlayer(nbPlayers);

			// check for closed subscription
			if (!subscriptionClosed || allowedSessions.find(sessionNum) != allowedSessions.end())
			{
				// only display session with subscription open or where the player is invited
				if (listBytes + sessionDescSize(sd) > s_MaxSessionListBytes)
				{
					nlwarning("SBS : getSessionList : the list for char %u stops at %u of %u sessions, it would not fit in a message to the client",
					    charId, (uint32)sessionDescs.size(), result2->getNumRows());
					break;
				}
				listBytes += sessionDescSize(sd);
				sessionDescs.push_back(sd);
			}
		}

		sessionList(from, charId, sessionDescs);
	}

	// Ask for the list of the edit sessions of other characters
	// that the requesting character is invited to as an editor.
	virtual void on_getEditSessionList(NLNET::TSockId from, uint32 charId)
	{
		nldebug("on_getEditSessionList : getting the edit sessions char %u is invited to", charId);
		CHECK_AUTH_WITH_CHARID(from, charId);

		// The edit session of another character is listed for the editors its owner invited: the session is open,
		// the character has an editor's participation in it and no character of its account is kicked from it,
		// which is what the session manager asks of the join (_joinSessionCommon). The edit session of the
		// character itself is not listed: its owner enters it with the editor button, which also opens it again
		// when it is closed. The filters of an animation session (newcomer, race, religion, guild, shard, level)
		// are not for an edit session: the invitation is the access.
		CSString query;
		//                      0                1                   2                  3
		query << "SELECT sessions.session_id, sessions.title, sessions.description, start_date,";
		//                 4             5                   6                  7                   8
		query << " sessions.lang, sessions.anim_mode, sessions.level, sessions.orientation, char_name,";
		//                    9
		query << " home_mainland_session_id";
		query << " FROM sessions LEFT JOIN characters ON sessions.owner = char_id";
		query << " WHERE session_type = 'st_edit'";
		query << " AND state = 'ss_open'";
		query << " AND sessions.owner <> " << charId;
		query << " AND EXISTS (SELECT * FROM session_participant WHERE session_participant.session_id = sessions.session_id";
		query << " AND session_participant.char_id = " << charId << " AND session_participant.kicked = 0";
		query << " AND session_participant.status IN ('sps_edit_invited', 'sps_editing'))";
		query << " AND NOT EXISTS (SELECT * FROM session_participant WHERE session_participant.session_id = sessions.session_id";
		query << " AND session_participant.char_id >= " << ((charId >> 4) << 4) << " AND session_participant.char_id <= " << (((charId >> 4) << 4) + 15);
		query << " AND session_participant.kicked <> 0)";

		BOMB_IF(!_RingDB.query(query), "getEditSessionList : error executing request in database", editSessionList(from, charId, vector<TSessionDesc>()); return);
		CUniquePtr<CStoreResult> result(_RingDB.storeResult());

		vector<TSessionDesc> sessionDescs;
		sessionDescs.resize(result->getNumRows());
		uint32 listBytes = 0;
		for (uint i = 0; i < result->getNumRows(); ++i)
		{
			result->fetchRow();
			TSessionDesc &sd = sessionDescs[i];
			uint32 sessionNum;
			uint32 homeSessionId;
			uint32 startDate;
			string s;

			result->getField(0, sessionNum);
			sd.setSessionId(TSessionId(sessionNum));
			result->getField(9, homeSessionId);
			result->getField(8, s);
			sd.setOwnerName(CShardNames::getInstance().makeFullName(s, homeSessionId));
			result->getField(1, s);
			sd.setTitle(s);
			result->getField(2, s);
			sd.setDescription(s);
			result->getDateField(3, startDate);
			sd.setLaunchDate(startDate);
			result->getField(4, s);
			sd.setLanguage(s);
			// (what the session was scheduled with: an edit session has no use for these three)
			result->getField(5, s);
			sd.setAnimMode(TAnimMode(s));
			result->getField(6, s);
			sd.setSessionLevel(TSessionLevel(s));
			result->getField(7, s);
			sd.setOrientation(TSessionOrientation(s));

			sd.setRequesterCharInvited(true);
			sd.setRequesterCharKicked(false);
			// the session manager holds a free trial account back from an animation session only
			sd.setAllowFreeTrial(true);
			sd.setNbRating(0);
			sd.setRateFun(0);
			sd.setRateDifficulty(0);
			sd.setRateAccessibility(0);
			sd.setRateOriginality(0);
			sd.setRateDirection(0);
			sd.setScenarioRRPTotal(0);
			sd.setNbConnectedPlayer(0);

			listBytes += sessionDescSize(sd);
			if (listBytes > s_MaxSessionListBytes)
			{
				nlwarning("SBS : getEditSessionList : the list for char %u stops at %u of %u sessions, it would not fit in a message to the client",
				    charId, i, result->getNumRows());
				sessionDescs.resize(i);
				break;
			}
		}

		// the number of characters in each session (a request of its own, as for the animation sessions: the
		// result of the list is read to its end first)
		for (uint i = 0; i < sessionDescs.size(); ++i)
		{
			CSString countQuery;
			countQuery << "SELECT COUNT(*) FROM ring_users";
			countQuery << " WHERE current_status='cs_online'";
			countQuery << " AND current_session=" << sessionDescs[i].getSessionId();
			BOMB_IF(!_RingDB.query(countQuery), "getEditSessionList : error executing the count request in database", editSessionList(from, charId, vector<TSessionDesc>()); return);
			CUniquePtr<CStoreResult> countResult(_RingDB.storeResult());
			BOMB_IF(countResult->getNumRows() < 1, "getEditSessionList : the count request has no result", editSessionList(from, charId, vector<TSessionDesc>()); return);
			uint32 nbPlayers;
			countResult->fetchRow();
			countResult->getField(0, nbPlayers);
			sessionDescs[i].setNbConnectedPlayer(nbPlayers);
		}

		editSessionList(from, charId, sessionDescs);
	}

	// Ask for the list of players that are available
	// for the requesting session.
	virtual void on_getCharList(NLNET::TSockId from, uint32 charId, TSessionId sessionId)
	{
		CHECK_AUTH_WITH_CHARID(from, charId);

		// The list is for the characters of the session: its owner, a character that has a participation in it and
		// is not kicked from it, and a character that is in it (an account that enters by its privilege has no
		// participation). The session id is the one the client names, so it is checked against the character.
		// A participation counts as it does for the join of the session manager, when its role is one of the type
		// of the session: an editor's in an edit session, an animator's or a player's in an animation session.
		CSString check;
		check << "SELECT COUNT(*) FROM sessions WHERE sessions.session_id = " << sessionId.asInt();
		check << " AND (sessions.owner = " << charId;
		check << " OR EXISTS (SELECT * FROM session_participant WHERE session_participant.session_id = sessions.session_id";
		check << " AND session_participant.char_id = " << charId << " AND session_participant.kicked = 0";
		check << " AND ((sessions.session_type = 'st_edit' AND session_participant.status IN ('sps_edit_invited', 'sps_editing'))";
		check << " OR (sessions.session_type = 'st_anim' AND session_participant.status NOT IN ('sps_edit_invited', 'sps_editing'))";
		check << " OR sessions.session_type NOT IN ('st_edit', 'st_anim'))";
		// (a kick holds for the account, as at the join: no character of the account of the requester is kicked)
		check << " AND NOT EXISTS (SELECT * FROM session_participant AS account_kick WHERE account_kick.session_id = sessions.session_id";
		check << " AND account_kick.char_id >= " << ((charId >> 4) << 4) << " AND account_kick.char_id <= " << (((charId >> 4) << 4) + 15);
		check << " AND account_kick.kicked <> 0))";
		check << " OR EXISTS (SELECT * FROM characters WHERE characters.char_id = " << charId;
		check << " AND characters.current_session = sessions.session_id))";
		BOMB_IF(!_RingDB.query(check), "getCharList : error executing the access request in database", charList(from, charId, sessionId, vector<TCharDesc>()); return);
		CUniquePtr<CStoreResult> checkResult(_RingDB.storeResult());
		uint32 nbAllowed = 0;
		if (checkResult->getNumRows() == 1)
		{
			checkResult->fetchRow();
			checkResult->getField(0, nbAllowed);
		}
		if (nbAllowed == 0)
		{
			nlwarning("SBS : getCharList : char %u asks for the characters of session %u and is not one of them, an empty list is sent",
			    charId, sessionId.asInt());
			charList(from, charId, sessionId, vector<TCharDesc>());
			return;
		}

		// do the 'request of the death' !
		CSString query;
		//                             0                                                                                                      1
		query << "SELECT characters.char_id, (characters.current_session = "<<sessionId<<" AND ring_users.current_status = 'cs_online') AS connected,";
		//                       2                     3                4
		query << " characters.char_name, characters.guild_id, guilds.guild_name,";
		//                              5                     6                   7
		query << " characters.best_combat_level, characters.race, characters.civilisation, ";
		//                     8                          9                   10
		query << " characters.cult, session_participant.status, characters.home_mainland_session_id, ";
		//                    11
		query << " session_participant.kicked";
		// the comma joined tables go in parentheses: an outer join binds tighter than a comma, so its ON clause
		// could only name ring_users and guilds, and the database refuses the request
		query << " FROM (sessions, session_participant, characters, ring_users) LEFT JOIN guilds ON characters.guild_id = guilds.guild_id";
		query << " WHERE sessions.session_id = "<<sessionId;
		query << " AND sessions.session_id = session_participant.session_id";
		query << " AND characters.char_id = session_participant.char_id";
		query << " AND ring_users.user_id = characters.user_id";

		BOMB_IF(!_RingDB.query(query), "getCharList : error executing request in database", charList(from, charId, sessionId, vector <TCharDesc>()); return);
		CUniquePtr<CStoreResult> result(_RingDB.storeResult());

		vector <TCharDesc> charDescs;
		charDescs.resize(result->getNumRows());

		for (uint i=0; i<result->getNumRows(); ++i)
		{
			result->fetchRow();
			TCharDesc &cd = charDescs[i];

			uint32	charId;
			uint8	connected;
			string	charName;
			uint32	guildId;
			string	guildName;
			uint32	bestCombatLevel;
			uint32	shardId;
			uint32	kicked;
//			TRace	race;
//			TCivilisation civ;
//			TCult	cult;
//			TSessionPartStatus partStatus;
			string	temp;

			// read the database field
			result->getField(0, charId);
			result->getField(1, connected);
			result->getField(2, charName);
			result->getField(3, guildId);
			if (guildId != 0)
				result->getField(4, guildName);
			result->getField(5, bestCombatLevel);
			TSessionLevel level;
			level.fromCharacterLevel(bestCombatLevel);
			result->getField(6, temp);
			TRace race(temp);
			result->getField(7, temp);
			TCivilisation civ(temp);
			result->getField(8, temp);
			TCult cult(temp);
			result->getField(9, temp);
			TSessionPartStatus partStatus(temp);
			result->getField(10, shardId);
			result->getField(11, kicked);


			cd.setCharId(charId);
			cd.setConnected(connected != 0);
			cd.setCharName(charName);
			cd.setGuildName(guildName);
			cd.setLevel(level);
			cd.setRace(race);
			cd.setCivilisation(civ);
			cd.setCult(cult);
			cd.setPartStatus(partStatus);
			cd.setShardId(shardId);
			cd.setKicked(kicked != 0);
		}

		charList(from, charId, sessionId, charDescs);
	}

	// Invite a player in a session given it's name
	// This method make a certain number of asumption :
	// The sessionId is deducted from the current session id of
	// the requester character.
	// The invited char id is deducted from the name by using.
	// the full name rules for shard resolution.
	// Return invoke_result with the following error codes :
	//   0   : no error
	//   100 : unknown player
	//   101 : player already invited
	//   102 : no current session
	virtual void on_inviteCharacterByName(NLNET::TSockId from, uint32 charId, std::string invitedCharName)
	{
		CHECK_AUTH_WITH_CHARID(from, charId);

		nldebug("SBS : inviteCharacterByName : char %u invite character '%s' in his session",
		    charId, textForLog(invitedCharName).c_str());

		// we first need to retrieve the host character infos
		CSString query;
		query << "SELECT home_mainland_session_id, current_session FROM characters WHERE char_id = "<<charId;
		BOMB_IF(!_RingDB.query(query), "invitedCharacterByName : failed request in database", invokeResult(from, charId >> 4, 103, "Database request failed"); return);
		CUniquePtr<CStoreResult> result(_RingDB.storeResult());

		BOMB_IF (result->getNumRows() == 0, "invitedCharacterByName : can't find char "<<charId<<" in the characters table", invokeResult(from, charId >> 4, 100, "Owner requester character"); return);
		result->fetchRow();
		uint32 homeSessionId;
		result->getField(0, homeSessionId);
		uint32 sessionNum;
		result->getField(1, sessionNum);
		TSessionId sessionId(sessionNum);

		// Use the shard names singleton to resolve the user name
		TSessionId invitedCharHome;
		string shortName;
		CShardNames::getInstance().parseRelativeName(TSessionId(homeSessionId), invitedCharName, shortName, invitedCharHome);

		// request the database to retrieve the invited character Id
		query="";
		query << "SELECT char_id FROM characters WHERE char_name = '"<<MSW::escapeString(shortName, _RingDB)<<"' AND home_mainland_session_id = "<<invitedCharHome.asInt();

		BOMB_IF(!_RingDB.query(query), "invitedCharacterByName : failed request 2 in database", invokeResult(from, charId >> 4, 103, "Database request failed"); return);
		result = CUniquePtr<CStoreResult>(_RingDB.storeResult());

		BOMB_IF(result->getNumRows() == 0, "invitedCharacterByName : can't find invited char '" << textForLog(shortName) << "' from shard " << invitedCharHome.asInt() << " in the characters table", invokeResult(from, charId >> 4, 104, "Invited char not found"); return);
		result->fetchRow();
		uint32 invitedCharId;
		result->getField(0, invitedCharId);

		// The requester names no role: an edit session takes editors (the session manager only lets its owner
		// invite them), any other session takes players
		TSessionPartStatus role(TSessionPartStatus::sps_play_invited);
		query = "";
		query << "SELECT session_type FROM sessions WHERE session_id = " << sessionId.asInt();
		BOMB_IF(!_RingDB.query(query), "invitedCharacterByName : failed request 3 in database", invokeResult(from, charId >> 4, 103, "Database request failed"); return);
		result = CUniquePtr<CStoreResult>(_RingDB.storeResult());
		if (result->getNumRows() != 0)
		{
			string sessionType;
			result->fetchRow();
			result->getField(0, sessionType);
			if (TSessionType(sessionType) == TSessionType::st_edit)
				role = TSessionPartStatus::sps_edit_invited;
		}

		// do the real invitation with the SU (which answers "session not found" when the requester is in none)
		CRingSessionManagerWebClientItf::inviteCharacter(charId, sessionId, invitedCharId, role);

		// the return is done with SU return
	}

	// Ask for character existing rating for the current session scenario
	// return playerRatings.
	virtual void on_getMyRatings(NLNET::TSockId from, uint32 charId, uint32 sessionId)
	{
		CHECK_AUTH_WITH_CHARID(from, charId);

		// retrieve the rating (if any) sets by this player regarding a scenario in the
		// specified session

		CSString query;
		//					0			1					2				3					4
		query << "SELECT rate_fun, rate_difficulty, rate_accessibility, rate_originality, rate_direction";
		query << " FROM sessions";
		query << " LEFT JOIN characters ON char_id = author";
		query << " LEFT JOIN session_log ON sessions.session_id = session_log.id";
		query << " LEFT JOIN player_rating ON player_rating.scenario_id = session_log.scenario_id";

		query << " WHERE char_id = "<<charId<<" AND session_log.id = "<<sessionId;

		BOMB_IF(!_RingDB.query(query), "getRingRatings : failed request in database", playerRatings(from, charId, false, 0,0,0,0,0); return);
		CUniquePtr<CStoreResult> result(_RingDB.storeResult());

		if (result->getNumRows() == 0)
		{
			// no rating from this character
			playerRatings(from, charId, false, 0,0,0,0,0);
			return;
		}

		result->fetchRow();
		uint32 rateFun, rateDiff, rateAcc, rateOri, rateDir;
		result->getField(0, rateFun);
		result->getField(1, rateDiff);
		result->getField(2, rateAcc);
		result->getField(3, rateOri);
		result->getField(4, rateDir);

		// send the result back to the client
		playerRatings(from, charId, true, rateFun, rateDiff, rateAcc, rateOri, rateDir);
	}

	// Ask the average scores of a session
	// return sessionAverageScores.
	virtual void on_getSessionAverageScores(NLNET::TSockId from, uint32 sessionId)
	{
		CHECK_AUTH(from);

		CSString query;
		//					0				1						2						3						4						5			6
		query << "SELECT COUNT(rate_fun), AVG(rate_fun), AVG(rate_difficulty), AVG(rate_accessibility), AVG(rate_originality), AVG(rate_direction), rrp_scored";
		query << " FROM sessions";
		query << " LEFT JOIN session_log ON sessions.session_id = session_log.id";
		query << " LEFT JOIN player_rating ON player_rating.scenario_id = session_log.scenario_id";

		query << " WHERE session_log.id = "<<sessionId;
		query << " GROUP BY session_log.id";

		BOMB_IF(!_RingDB.query(query), "getScessionAverageScores : failed request in database", sessionAverageScores(from, false, 0,0,0,0,0, 0); return);
		CUniquePtr<CStoreResult> result(_RingDB.storeResult());

		if (result->getNumRows() == 0)
		{
			sessionAverageScores(from, false, 0,0,0,0,0, 0);
			return;	
		}
		
		result->fetchRow();

		uint32 ratesNb;
		result->getField(0, ratesNb);
		if (ratesNb == 0)
		{
			// no rating from this scenario
			sessionAverageScores(from, false, 0,0,0,0,0, 0);
			return;
		}

		uint32 rateFun, rateDiff, rateAcc, rateOri, rateDir, rrpScored;
		result->getField(1, rateFun);
		result->getField(2, rateDiff);
		result->getField(3, rateAcc);
		result->getField(4, rateOri);
		result->getField(5, rateDir);
		result->getField(6, rrpScored);
		
		// send the result back to the client
		sessionAverageScores(from, true, rateFun, rateDiff, rateAcc, rateOri, rateDir, rrpScored);
	}

	// Ask for average scores of a scenario
	// return scessionAverageScores.
	virtual void on_getScenarioAverageScores(NLNET::TSockId from, const std::string &md5)
	{
		CHECK_AUTH(from);

		CSString query;
		//					0				1					2						3						4						5				6
		query << "SELECT COUNT(rate_fun), AVG(rate_fun), AVG(rate_difficulty), AVG(rate_accessibility), AVG(rate_originality), AVG(rate_direction), rrp_total";
		query << " FROM scenario";
		query << " LEFT JOIN player_rating ON player_rating.scenario_id = scenario.id";

		query << " WHERE scenario.md5 = '"<< MSW::escapeString(md5, _RingDB) << "'";
		query << " GROUP BY scenario.id";

		BOMB_IF(!_RingDB.query(query), "getScenarioAverageScores : failed request in database", scenarioAverageScores(from, false, 0,0,0,0,0,0); return);
		CUniquePtr<CStoreResult> result(_RingDB.storeResult());
		
		if (result->getNumRows() == 0)
		{
			scenarioAverageScores(from, false, 0,0,0,0,0, 0);
			return;	
		}

		result->fetchRow();

		uint32 ratesNb;
		result->getField(0, ratesNb);
		if (ratesNb == 0)
		{
			// no rating from this scenario
			scenarioAverageScores(from, false, 0,0,0,0,0, 0);
			return;
		}

		uint32 rateFun, rateDiff, rateAcc, rateOri, rateDir, rrpTotal;
		result->getField(1, rateFun);
		result->getField(2, rateDiff);
		result->getField(3, rateAcc);
		result->getField(4, rateOri);
		result->getField(5, rateDir);
		result->getField(6, rrpTotal);
		
		// send the result back to the client
		scenarioAverageScores(from, true, rateFun, rateDiff, rateAcc, rateOri, rateDir, rrpTotal);
	}


	// Ask for the author rating, the AM rating and the Masterless rating
	// for the requesting character.
	virtual void on_getRingRatings(NLNET::TSockId from, uint32 charId)
	{
		CHECK_AUTH_WITH_CHARID(from, charId);

		CSString query;
		query << "SELECT rrp_am, rrp_masterless, rrp_author FROM characters WHERE char_id = "<<charId;
		BOMB_IF(!_RingDB.query(query), "getRingRatings : failed request in database", ringRatings(from, charId, 0, 0, 0); return);
		CUniquePtr<CStoreResult> result(_RingDB.storeResult());

		BOMB_IF (result->getNumRows() == 0, "getRingRatings : can't find char "<<charId<<" in the characters table", ringRatings(from, charId, 0, 0, 0); return);
		result->fetchRow();
		uint32 rrpAm, rrpMasterless, rrpAuthor;
		result->getField(0, rrpAm);
		result->getField(1, rrpMasterless);
		result->getField(2, rrpAuthor);

		// send the result back to the client
		ringRatings(from, charId, rrpAuthor, rrpAm, rrpMasterless);
	}

	// Ask for ring points of the character
	virtual void on_getRingPoints(NLNET::TSockId from, uint32 charId)
	{
		CHECK_AUTH_WITH_CHARID(from, charId);

		CSString query;
		query << "SELECT ring_access FROM characters WHERE char_id = "<<charId;
		BOMB_IF(!_RingDB.query(query), "on_getRingPoints: failed request in database", ringPoints(from, charId, "", MaxRingPoints); return);
		CUniquePtr<CStoreResult> result(_RingDB.storeResult());

		BOMB_IF (result->getNumRows() == 0, "on_getRingPoints : can't find char "<<charId<<" in the characters table", ringPoints(from, charId, "", MaxRingPoints); return);
		result->fetchRow();
		string ringAccess;
		result->getField(0, ringAccess);

		// send the result back to the client
		ringPoints(from, charId, ringAccess, MaxRingPoints);
	}




	// Read the character that a part of a multi-part message for the DSS is for (its first field).
	// Returns false if the message is not such a part.
	static bool readMultiPartCharId(const NLNET::CMessage &msg, uint32 &msgCharId)
	{
		std::string name = msg.getName();
		if (name != "DSS_HEAD" && name != "DSS_MSG" && name != "DSS_FOOT")
			return false;

		NLNET::CMessage body(msg);
		if (!body.isReading())
			body.invert();
		try
		{
			body.serial(msgCharId);
		}
		catch (const NLMISC::EStream &)
		{
			return false;
		}
		return true;
	}

	// Send the Footer message of a multi-part message that will be forwarded to DSS via sbs
	void on_forwardToDss(NLNET::TSockId from, uint32 charId, const NLNET::CMessage& msg)
	{		
		CHECK_AUTH_WITH_CHARID(from, charId);
		BOMB_IF(_ServerEditionProxy == NULL, "Server Edition Module not connected", return);	

		// The edition module takes the character of a multi-part message from the message itself, and gives the
		// complete message to its handlers as sent by that character. Only the parts of a multi-part message are
		// forwarded, and only for the character this connection is authenticated for.
		uint32 msgCharId = 0;
		if (!readMultiPartCharId(msg, msgCharId) || msgCharId != charId)
		{
			nlwarning("forwardToDss: %s (char %u) sent the message '%s' for char %u, only the parts of its own multi-part messages are forwarded, message refused",
				from->getTcpSock()->remoteAddr().asString().c_str(), charId, msg.getName().c_str(), msgCharId);
			return;
		}

		NLNET::CMessage message(msg);		
		/*
		if (!message.isReading())
		{
			message.invert();
		}
		*/
		_ServerEditionProxy->sendModuleMessage(this, message);
		
		
	}



	///////////////////////////////////////////////////////////////////////
	// CRingSessionManagerWebClientItf implementation
	///////////////////////////////////////////////////////////////////////
	/// Disconnection callback : the connection to the server is lost
	virtual void on_CRingSessionManagerWebClient_Disconnection(NLNET::TSockId from)
	{
		// we have lost conn with the SU, we need to disconnect all
		// connected clients, discard all pending request, and 
		// wait for reconnection to the SU

		// disconnect all clients
		CSessionBrowserServerWebItf::_CallbackServer->disconnect(InvalidSockId);

		_ServerConnected = false;

		// TODO : remove all pending request

	}


	// Generic response to invoke.
	// result contains 0 if no error, more than 0 in case of error
	virtual void on_invokeResult(NLNET::TSockId from, uint32 userId, uint32 resultCode, const std::string &resultString)
	{
		// forward to the appropriate client
		const TSockId *psock = _ClientAuths.getA(userId);
		if (psock == NULL)
		{
			nlwarning("Can't find user %u to send it invoke result", userId);
			return;
		}

		invokeResult(*psock, userId, resultCode, resultString);
	}

	// result is : 0 : session have been created fine
	//             1 : invalid session type
	//             2 : invalid level
	//             3 : unknown character
	//             4 : not used
	//             5 : invalid access type
	//             6 : invalid rule type
	//             7 : invalid duration
	//             8 : invalid user
	//            10 : user banned from ring animation sessions
	//            11 : invalid language (a code of ASCII letters, digits, '_' and '-', 11 at most)
	//            12 : the session could not be stored
	virtual void on_scheduleSessionResult(NLNET::TSockId from, uint32 charId, TSessionId sessionId, uint8 result, const std::string &resultString)
	{
		// forward to the appropriate client
		const TSockId *psock = _ClientAuths.getA(charId >> 4);
		if (psock == NULL)
		{
			nlwarning("Can't find user %u to send it invoke result", charId>>4);
			return;
		}

		scheduleSessionResult(*psock, charId, sessionId, result, resultString);
	}

	//
	virtual void on_sessionInfoResult(NLNET::TSockId from, uint32 charId, TSessionId sessionId, const RSMGR::TRaceFilter &raceFilter, const RSMGR::TReligionFilter &religionFilter, 
		const RSMGR::TGuildFilter &guildFilter, const RSMGR::TShardFilter &shardFilter, const RSMGR::TLevelFilter &levelFilter, bool subscriptionClosed, bool autoInvite, const std::string &language, const TSessionOrientation &orientation, const std::string &description)
	{
		// forward to the appropriate client
		const TSockId *psock = _ClientAuths.getA(charId >> 4);
		if (psock == NULL)
		{
			nlwarning("Can't find user %u to send it invoke result", charId>>4);
			return;
		}

		sessionInfoResult(*psock, charId, sessionId, raceFilter, religionFilter, guildFilter, 
			shardFilter, levelFilter, subscriptionClosed, autoInvite, language, orientation, description);
	}

	// Return the result of the session joining attempt
	// If join is ok, the shardAddr contain <ip:port> of the
	// Front end that waits for the player to come in and the.
	// participation mode for the character (editor, animator or player).
	// If ok, the web must return a page with a lua script.
	// that trigger the action handler 'on_connect_to_shard' :
	// <lua>runAH(nul, "on_connect_to_shard", "cookie=cookieValue|fsAddr=shardAddr|mode=participantStatus");<lua>
	// result : 0 : ok the client can join the session
	//          1 : char not found
	//          2 : session not found
	//          3 : no session participant for this character (not used for a mainland shard)
	//          4 : can't find session server (not used for a mainland shard)
	//          5 : shard hosting session is not reachable
	//          6 : nel user info not found
	//          7 : ring user not found
	//          8 : welcome service rejected connection request
	//          9 : session service shutdown (not used for a mainland shard)
	//         10 : no mainland shard found (joinMainland only)
	//         11 : internal error
	//         12 : failed to request for access permission
	//         13 : can't find access permission for user and domain
	//         14 : Welcome service is closed for you
	//		   15 : ??
	virtual void on_joinSessionResult(NLNET::TSockId from, uint32 userId, TSessionId sessionId, uint32 result, const std::string &shardAddr, const TSessionPartStatus &participantStatus)
	{
		// forward to the appropriate client
		const TSockId *psock = _ClientAuths.getA(userId);
		if (psock == NULL)
		{
			nlwarning("Can't find user %u to send it joinSessionResult", userId);
			return;
		}

		joinSessionResult(*psock, userId, sessionId, result, shardAddr, participantStatus);
	}

	// See joinSessionResult.
	// Adds a security code.
	virtual void on_joinSessionResultExt(NLNET::TSockId from, uint32 userId, TSessionId sessionId, uint32 result, const std::string &shardAddr, const TSessionPartStatus &participantStatus, const CSecurityCode& securityCheckForFastDisconnection)
	{
		// forward to the appropriate client
		const TSockId *psock = _ClientAuths.getA(userId);
		if (psock == NULL)
		{
			nlwarning("Can't find user %u to send it joinSessionResultExt", userId);
			return;
		}

		joinSessionResultExt(*psock, userId, sessionId, result, shardAddr, participantStatus, securityCheckForFastDisconnection);
	}

	// Return the list of online shards on which the user is allowed to connect,
	// and their current dynamic attributes. Other attributes (e.g. names)
	// can be queried from the database. Offline shards are the ones in the database
	// of the same domain but not listed in the result.
	// Then the client will have to call joinShard to connect on an online shard.
	virtual void on_getShardsResult(NLNET::TSockId from, uint32 userId, const std::string &result)
	{
		// forward to the appropriate client
		const TSockId *psock = _ClientAuths.getA(userId);
		if (psock == NULL)
		{
			nlwarning("Can't find user %u to send it invoke result", userId);
			return;
		}

		getShardsResult(*psock, userId, result);

	}

};

NLNET_REGISTER_MODULE_FACTORY(CSessionBrowserServerMod, "SessionBrowserServerMod");



NLNET::TUnifiedCallbackItem cbArraySU[] = 
{ 
	{"", NULL}
};

// declare the serice
NLNET_SERVICE_MAIN(CSessionBrowserServer, "SBS", "session_browser_server", 0, cbArraySU, "", "");



void CSessionBrowserServer::init()
{
	CSingletonRegistry::getInstance()->init();
}

bool CSessionBrowserServer::update()
{
	CSingletonRegistry::getInstance()->serviceUpdate();
	
	return true;
}

void CSessionBrowserServer::release()
{
	CSingletonRegistry::getInstance()->release();
}


