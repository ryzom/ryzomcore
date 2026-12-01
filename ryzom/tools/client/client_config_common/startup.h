// Ryzom - MMORPG Framework <https://wiki.ryzom.dev/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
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

#ifndef CLIENT_CONFIG_COMMON_STARTUP_H
#define CLIENT_CONFIG_COMMON_STARTUP_H

#include "nel/misc/types_nl.h"
#include "nel/misc/file.h"

#include <string>

namespace NLMISC {
class CCmdArgs;
}

namespace CLIENT_CONFIG {

class CCfgFile;

/// How a configuration tool was started. The directories end with a slash.
struct CStartup
{
	CStartup()
	    : HasProfile(false)
	{
	}

	/// -p <profile>, the profile of the installer
	bool HasProfile;
	std::string Profile;
	/// The directory the tool was started from
	std::string StartupPath;
	/// The directory of the tool, which is the one of the client
	std::string ProgramPath;
};

/// Declares the options of both tools (-p <profile>)
void addArgs(NLMISC::CCmdArgs &args);

/// Reads them once the arguments are parsed
void readArgs(const NLMISC::CCmdArgs &args, CStartup &startup);

/**
 * Where client.cfg is, also when it does not exist yet. It is in the directory the client runs in, chosen as the
 * client chooses it:
 * - with a profile, the directory of the profile, under the Ryzom directory of the user;
 * - when the directory the tool is started from has no client_default.cfg (an installed game, the bundle on macOS),
 *   the Ryzom directory of the user;
 * - otherwise the directory the tool is started from.
 */
std::string getConfigFileName(const CStartup &startup);

/// The directory the client runs in when it uses that client.cfg, with a slash at the end
std::string getClientRunPath(const CStartup &startup);

/// client_default.cfg for a client.cfg that is made, looked for where the client looks for it: the directory the
/// client runs in, the directory the tool is started from, the directory of the program (the Resources of the bundle
/// on macOS), the configuration directory of the installation
bool findDefaultConfigFile(const CStartup &startup, std::string &fileName, std::string &error);

/// Reads client.cfg, which is made first when it is missing. The error is in English (see CCfgFile::load).
/// With readOnly nothing is written where the configuration is: a missing client.cfg is an error, and the file is
/// read without its lock file (for a tool that only shows its pages).
bool openConfig(const CStartup &startup, CCfgFile &config, std::string &error, bool readOnly = false);

/// The tools start the game themselves, except in a build for Steam, which starts it
bool canLaunchClient();

/// The client beside the tool, under the file name the build gives it
std::string getClientFileName(const CStartup &startup);

/// Starts the client, with the profile of the tool
bool launchClient(const CStartup &startup);

/**
 * One configuration tool per user, the Qt one or the MFC one: on Windows the named mutex "RyzomConfig" of the
 * original tool, elsewhere the lock of ryzom_configuration.lock in the Ryzom directory of the user.
 */
class CSingleInstance
{
public:
	CSingleInstance();
	~CSingleInstance();

	/// False when another tool runs. The instance is held until this object goes.
	bool acquire();

private:
	CSingleInstance(const CSingleInstance &);
	CSingleInstance &operator=(const CSingleInstance &);

#ifdef NL_OS_WINDOWS
	void *m_Mutex;
#else
	NLMISC::CFileLock m_Lock;
#endif
};

} /* namespace CLIENT_CONFIG */

#endif /* #ifndef CLIENT_CONFIG_COMMON_STARTUP_H */

/* end of file */
