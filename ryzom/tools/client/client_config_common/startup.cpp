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

#include "startup.h"

#include "cfg_file.h"

#include "nel/misc/cmd_args.h"
#include "nel/misc/common.h"
#include "nel/misc/debug.h"
#include "nel/misc/path.h"

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#ifdef NL_OS_WINDOWS
#ifndef NL_COMP_MINGW
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/stat.h>
#endif

using namespace NLMISC;

namespace CLIENT_CONFIG {

namespace {

const char *s_ConfigFileName = "client.cfg";
const char *s_DefaultConfigFileName = "client_default.cfg";

/// The directory of the user where the client keeps its files when it does not run from the directory of the game
std::string getUserRyzomPath()
{
	return CPath::standardizePath(CPath::getApplicationDirectory("Ryzom"));
}

} /* anonymous namespace */

void addArgs(CCmdArgs &args)
{
	args.addArg("p", "profile", "id", "Use this profile to determine what directory to use by default");
}

void readArgs(const CCmdArgs &args, CStartup &startup)
{
	startup.HasProfile = args.haveArg("p") && !args.getArg("p").empty();
	if (startup.HasProfile)
		startup.Profile = args.getArg("p").front();
	startup.StartupPath = args.getStartupPath();
	startup.ProgramPath = args.getProgramPath();
}

std::string getClientRunPath(const CStartup &startup)
{
	// the rules of the client (main() in client.cpp)
	if (startup.HasProfile)
		return CPath::standardizePath(getUserRyzomPath() + startup.Profile);
	if (!CFile::isExists(startup.StartupPath + s_DefaultConfigFileName))
		return getUserRyzomPath();
	return startup.StartupPath;
}

std::string getConfigFileName(const CStartup &startup)
{
	return getClientRunPath(startup) + s_ConfigFileName;
}

bool findDefaultConfigFile(const CStartup &startup, std::string &fileName, std::string &error)
{
	// the order of the client (CClientConfig::getDefaultConfigLocation)
	std::vector<std::string> directories;
	directories.push_back(getClientRunPath(startup));
	directories.push_back(startup.StartupPath);
#ifdef NL_OS_MAC
	// in the bundle, beside the directory of the programs
	directories.push_back(CPath::makePathAbsolute("../Resources", startup.ProgramPath, true));
#else
	directories.push_back(startup.ProgramPath);
#endif
#ifdef RYZOM_ETC_PREFIX
	std::string etcPath = RYZOM_ETC_PREFIX;
	if (!etcPath.empty())
		directories.push_back(etcPath);
#endif

	std::string searched;
	for (size_t i = 0; i < directories.size(); ++i)
	{
		std::string directory = CPath::standardizePath(directories[i]);
		if (CFile::isExists(directory + s_DefaultConfigFileName))
		{
			fileName = directory + s_DefaultConfigFileName;
			return true;
		}
		if (searched.find("'" + directory + "'") == std::string::npos)
		{
			if (!searched.empty())
				searched += ", ";
			searched += "'" + directory + "'";
		}
	}

	error = toString("Can't find %s, the default configuration of the game, in %s. The configuration tool belongs in the directory of the game", s_DefaultConfigFileName, searched.c_str());
	return false;
}

bool openConfig(const CStartup &startup, CCfgFile &config, std::string &error, bool readOnly)
{
	std::string fileName = getConfigFileName(startup);
	if (!CFile::fileExists(fileName))
	{
		if (readOnly)
		{
			error = toString("There is no configuration file '%s', and none is made when the pages are only shown: start the game or the configuration tool once", fileName.c_str());
			return false;
		}
		std::string defaultFileName;
		if (!findDefaultConfigFile(startup, defaultFileName, error))
			return false;
		if (!CCfgFile::create(fileName, defaultFileName, error))
			return false;
	}
	return config.load(fileName, error, !readOnly);
}

bool canLaunchClient()
{
#ifdef RZ_USE_STEAM
	return false;
#else
	return true;
#endif
}

std::string getClientFileName(const CStartup &startup)
{
#ifdef RYZOM_CLIENT_FILE_NAME
	// the file name of the client of this build, in this configuration (CMakeLists.txt): with its suffixes, and
	// the name of the program in the bundle on macOS
	return startup.ProgramPath + RYZOM_CLIENT_FILE_NAME;
#else
	// A build without the client (the MFC tool with the level design tools): the name ryzom/client/src/CMakeLists.txt
	// gives the client of the same kind of build
	std::string name = "ryzom_client";
#if !FINAL_VERSION
	name += "_dev";
#endif
#if defined(NL_OS_WINDOWS)
#ifdef NL_DEBUG
	name += "_d.exe";
#else
	name += "_r.exe";
#endif
#endif
	return startup.ProgramPath + name;
#endif
}

bool launchClient(const CStartup &startup)
{
	std::string clientFileName = getClientFileName(startup);

	std::vector<std::string> arguments;
	if (startup.HasProfile)
	{
		arguments.push_back("-p");
		arguments.push_back(startup.Profile);
	}

#ifndef NL_OS_WINDOWS
	// a client that was unpacked without its permissions
	struct stat st;
	if (stat(clientFileName.c_str(), &st) == 0)
		chmod(clientFileName.c_str(), st.st_mode | S_IXUSR | S_IXGRP | S_IXOTH);
#endif

	if (!CFile::fileExists(clientFileName))
	{
		nlwarning("The client '%s' does not exist", clientFileName.c_str());
		return false;
	}

	return launchProgramArray(clientFileName, arguments);
}

CSingleInstance::CSingleInstance()
#ifdef NL_OS_WINDOWS
    : m_Mutex(NULL)
#endif
{
}

CSingleInstance::~CSingleInstance()
{
#ifdef NL_OS_WINDOWS
	if (m_Mutex)
		CloseHandle((HANDLE)m_Mutex);
#endif
}

bool CSingleInstance::acquire()
{
#ifdef NL_OS_WINDOWS
	if (m_Mutex)
		return true;
	HANDLE mutex = CreateMutexW(NULL, FALSE, L"RyzomConfig");
	if (mutex && GetLastError() == ERROR_ALREADY_EXISTS)
	{
		CloseHandle(mutex);
		return false;
	}
	if (!mutex)
		nlwarning("Can't create the mutex RyzomConfig (%s): a second configuration tool would not be noticed", formatErrorMessage(getLastError()).c_str());
	m_Mutex = mutex;
	return true;
#else
	if (m_Lock.isLocked())
		return true;
	std::string directory = getUserRyzomPath();
	if (!CFile::isDirectory(directory))
		CFile::createDirectoryTree(directory);
	std::string lockFileName = directory + "ryzom_configuration.lock";
	CFileLock::TResult result = m_Lock.tryLock(lockFileName);
	if (result == CFileLock::Held)
		return false;
	if (result == CFileLock::Failed)
		nlwarning("Can't lock '%s' (%s): a second configuration tool would not be noticed", lockFileName.c_str(), m_Lock.getError().c_str());
	return true;
#endif
}

} /* namespace CLIENT_CONFIG */

/* end of file */
