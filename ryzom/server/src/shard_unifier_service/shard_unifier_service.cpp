// Ryzom - MMORPG Framework <http://dev.ryzom.com/projects/ryzom/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2014-2021  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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
#include <string>
#include "shard_unifier_service.h"
#include "nel/misc/command.h"

#include "game_share/singleton_registry.h"
#include "server_share/mail_forum_validator.h"
#include <time.h>
//#include <sys/utime.h>

#ifdef NL_OS_WINDOWS
#	ifndef NL_COMP_MINGW
#		define NOMINMAX
#	endif
#	include <windows.h>
#endif // NL_OS_WINDOWS

using namespace std;
using namespace NLMISC;
using namespace NLNET;

// force admin module and command executor to link in
extern void admin_modules_forceLink();
extern void commandExecutor_forcelink();

void foo()
{
	admin_modules_forceLink();
	commandExecutor_forcelink();
}

// force module linking
extern void forceCharSyncLink();
extern void forceEntityLocatorLink();
extern void forceMailForumFwdLink();
extern void forceChatUnifierLink();



NLNET::TUnifiedCallbackItem cbArraySU[] = 
{ 
	{"", NULL}
};

// declare the serive
NLNET_SERVICE_MAIN(CShardUnifier, "SU", "shard_unifier_service", 50505, cbArraySU, "", "");



void CShardUnifier::init()
{
	CSingletonRegistry::getInstance()->init();

	// the name manager moves the mail and forum files of a renamed character (MFSHost names the mail forum service of
	// the domain): the connection is made now, so that it is there for the first rename
	if (!CMailForumValidator::init())
	{
		nlwarning("SU : no mail forum service: MFSHost is not set in the configuration of the shard unifier. The mail and "
		          "forum files of a renamed character stay in the folder of its old name, where the next character to take "
		          "that name reads them");
	}
}

bool CShardUnifier::update()
{
	CSingletonRegistry::getInstance()->serviceUpdate();

	return true;
}

void CShardUnifier::release()
{
	CSingletonRegistry::getInstance()->release();
}


// force modules linking
void forceModuleLink()
{
	forceCharSyncLink();
	forceEntityLocatorLink();
	forceMailForumFwdLink();
	forceChatUnifierLink();
}

