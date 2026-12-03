// NeL - MMORPG Framework <https://wiki.ryzom.dev/>
// Copyright (C) 2015  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2016-2022  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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
//
// Author: Jan BOON (Kaetemi) <jan.boon@kaetemi.be>

#include <nel/misc/types_nl.h>
#include "nel/pipeline/project_config.h"

#ifdef NL_OS_WINDOWS
#	include <windows.h>
#else
#	include <stdlib.h>
#endif

#include <algorithm>

#include <nel/misc/common.h>
#include <nel/misc/debug.h>
#include <nel/misc/path.h>
#include <nel/misc/config_file.h>

#include "nel/pipeline/asset_paths.h"

using namespace std;
using namespace NLMISC;

namespace NLPIPELINE {

TPathString CProjectConfig::s_AssetConfigPath;
TPathString CProjectConfig::s_ProjectConfigPath;
std::string CProjectConfig::s_ProjectRoot;
std::vector<NLMISC::CConfigFile *> CProjectConfig::s_ConfigFiles;
std::vector<TPathString> CProjectConfig::s_ConfigPaths;
std::vector<std::string> CProjectConfig::s_Problems;
CProjectConfig CProjectConfig::s_Instance;
uint32 CProjectConfig::s_AssetConfigModification;
uint32 CProjectConfig::s_ProjectConfigModification;
CProjectConfig::Flags CProjectConfig::s_InitFlags = (CProjectConfig::Flags)0;
std::string CProjectConfig::s_ProjectName;

// The alternative CPath search paths this configuration added, and removes on release
static std::set<TPathString> s_SearchPaths;

void CProjectConfig::cleanup()
{
	for (std::vector<NLMISC::CConfigFile *>::iterator it(s_ConfigFiles.begin()), end(s_ConfigFiles.end()); it != end; ++it)
		delete *it;
	s_ConfigFiles.clear();
}

CProjectConfig::~CProjectConfig()
{
	cleanup();
}

// A name in a directory of the walk: "/" + name in the root of a POSIX file system, no "//"
static TPathString childOf(const TPathString &dir, const char *name)
{
	TPathString res = dir;
	if (res != "/")
		res += "/";
	res += name;
	return res;
}

bool CProjectConfig::init(const std::string &asset, Flags flags, bool partial)
{
	// A failed init leaves nothing of the previous one, and nothing of its own when a file it loads throws
	try
	{
		if (initFrom(asset, flags, partial))
			return true;
	}
	catch (...)
	{
		release();
		throw;
	}
	release();
	return false;
}

bool CProjectConfig::initFrom(const std::string &asset, Flags flags, bool partial)
{
	TPathString rootPath = NLMISC::CPath::standardizePath(asset, false);
	TPathString configPath = childOf(rootPath, "nel.cfg");
	TPathString projectPath = childOf(rootPath, ".nel");
	while (!CFile::fileExists(configPath) && !CFile::isDirectory(projectPath))
	{
		std::string::size_type sep = CFile::getLastSeparator(rootPath);
		if (sep == string::npos || rootPath == "/")
			return false;

		// the root of a POSIX file system is a directory of the walk too, as CAssetPaths::findProjectRoot takes it
		rootPath = sep == 0 ? TPathString("/") : TPathString(rootPath.substr(0, sep));
		if (rootPath.empty())
			return false;

		configPath = childOf(rootPath, "nel.cfg");
		projectPath = childOf(rootPath, ".nel");
	}
	if (CFile::fileExists(configPath))
	{
		rootPath = childOf(rootPath, "");
		projectPath = TPathString();
	}
	else
	{
		rootPath = childOf(rootPath, "graphics/");
		configPath = rootPath + "nel.cfg";
		if (!CFile::fileExists(configPath))
			return false;
	}
	uint32 configFileModification = CFile::getFileModificationDate(configPath);
	bool assetConfigSame = configPath == s_AssetConfigPath && s_AssetConfigModification == configFileModification && s_InitFlags == flags;
	
	std::vector<TPathString> configRootPaths;
	TPathString projectConfigPath;
	uint32 projectConfigModification = 0;
	std::string projectName;
	if (partial)
	{
		if (assetConfigSame && s_ProjectConfigPath.empty())
			return true; // Do not reload
	}
	else
	{
		if (assetConfigSame && !s_ProjectConfigPath.empty() && CFile::fileExists(s_ProjectConfigPath))
		{
			projectConfigModification = CFile::getFileModificationDate(s_ProjectConfigPath);

			if (s_ProjectConfigModification == projectConfigModification)
				return true; // Do not reload
		}

		// Search for project and load up all root paths
		std::vector<std::string> files;
		CPath::getPathContent(CPath::getApplicationDirectory("NeL", true) + "/projects", false, false, true, files);
		for (std::vector<std::string>::iterator it(files.begin()), end(files.end()); it != end; ++it)
		{
			const std::string& file = *it;
			if (file.length() >= 4 && (file.compare(file.length() - 4, 4, ".cfg") == 0))
			{
				CConfigFile project;
				project.load(file);
				CConfigFile::CVar &directories = project.getVar("Directories");
				bool isProject = false;
				for (uint i = 0; i < directories.size(); ++i)
				{
					if (rootPath == CPath::standardizePath(directories.asString(i), true))
					{
						isProject = true;
						break;
					}
				}
				if (isProject)
				{
					projectConfigModification = CFile::getFileModificationDate(file);
					projectConfigPath = file;

					for (uint i = 0; i < directories.size(); ++i)
					{
						std::string dir = CPath::standardizePath(directories.asString(i), true);
						std::string cfgPath = dir + "nel.cfg";
						if (CFile::fileExists(cfgPath))
							configRootPaths.push_back(dir);
					}

					projectName = project.getVar("ProjectName").asString();

					break;
				}
			}
		}
	}

	if (projectConfigPath.empty())
	{
		projectName = "NeL Project";
		configRootPaths.push_back(rootPath);
		projectConfigModification = 0;
	}

	nldebug("Initializing project config '%s'", projectConfigPath.empty() ? configPath.c_str() : projectConfigPath.c_str());
	release();

	s_InitFlags = flags;
	s_AssetConfigPath = configPath;
	s_AssetConfigModification = configFileModification;
	s_ProjectConfigPath = projectConfigPath;
	s_ProjectConfigModification = projectConfigModification;
	s_ProjectName = projectName;
	s_ConfigPaths = configRootPaths;

	// The project root: the nearest parent directory of the asset holding a '.nel' directory, independent of
	// where the walk above found 'nel.cfg' (in the '.nel' layout an asset under graphics finds graphics/nel.cfg first).
	// The one rule of CAssetPaths, the root of a POSIX file system included.
	s_ProjectRoot = CAssetPaths::findProjectRoot(asset);

	std::map<std::string, CConfigFile *> configFiles;
	for (std::vector<TPathString>::iterator it(configRootPaths.begin()), end(configRootPaths.end()); it != end; ++it)
	{
		const std::string &dir = *it;
		const std::string &cfgPath = *it + "nel.cfg";
		CConfigFile *cfgFile = new CConfigFile();
		try
		{
			cfgFile->load(cfgPath);
		}
		catch (...)
		{
			// not kept, and init releases the rest
			delete cfgFile;
			throw;
		}
		CConfigFile::CVar *identifierVar = cfgFile->getVarPtr("Identifier");
		std::string identifier;
		if (identifierVar && identifierVar->Type == CConfigFile::CVar::T_STRING && identifierVar->size() == 1)
			identifier = identifierVar->asString();
		if (identifier.empty())
		{
			// The rest of the file is used; only what the identifier is for cannot be done
			s_Problems.push_back(toString("'%s' has no Identifier, so the environment variable that names its folder is not set; "
			                              "add a line Identifier = \"<project name>\"; to the file",
			    cfgPath.c_str()));
			nlwarning("%s", s_Problems.back().c_str());
			s_ConfigFiles.push_back(cfgFile);
			continue;
		}
		if (configFiles.find(identifier) != configFiles.end()) // Identifier already exists
		{
			if (dir == rootPath)
			{
				// Replace config that was already added, asset root gets priority
				std::vector<NLMISC::CConfigFile *>::iterator old = std::find(s_ConfigFiles.begin(), s_ConfigFiles.end(), configFiles[identifier]);
				uint idx = old - s_ConfigFiles.begin();
				delete *old;
				s_ConfigFiles.erase(old);
				s_ConfigPaths.erase(s_ConfigPaths.begin() + idx);
			}
			else
			{
				// Skip, first listed config gets priority
				s_ConfigPaths.erase(s_ConfigPaths.begin() + s_ConfigFiles.size());
				delete cfgFile;
				continue;
			}
		}
#ifdef NL_OS_WINDOWS
		SetEnvironmentVariableA(identifier.c_str(), dir.c_str());
#else
		setenv(identifier.c_str(), dir.c_str(), 1);
#endif
		configFiles[identifier] = cfgFile;
		s_ConfigFiles.push_back(cfgFile);
	}

	nlassert(s_ConfigFiles.size() == s_ConfigPaths.size());

	if (flags & DatabaseTextureSearchPaths) 
	{
		searchDirectories("DatabaseTextureSearchPaths");
	}

	return true;
}

void CProjectConfig::searchDirectories(const char *var)
{
	for (uint i = 0; i < s_ConfigFiles.size(); ++i)
	{
		CConfigFile *cfg = s_ConfigFiles[i];
		const TPathString &dir = s_ConfigPaths[i];
		CConfigFile::CVar *pathvar = cfg->getVarPtr(var);
		if (pathvar)
		{
			for (uint j = 0; j < pathvar->size(); j++)
			{
				TPathString path = pathvar->asString(j);
				if (!CPath::isAbsolutePath(path)) path = dir + path;
				path = CPath::standardizePath(path);
				if (s_SearchPaths.find(path) == s_SearchPaths.end())
				{
					// Only a directory that was not an alternative search path before is ours to remove on release
					bool before = CPath::isAlternativeSearchPath(path);
					CPath::addSearchPath(path);
					if (!before && CPath::isAlternativeSearchPath(path))
						s_SearchPaths.insert(path);
				}
			}
		}
	}
}

void CProjectConfig::release()
{
	// Remove what init added, and nothing else: the search paths of other parts of the process stay
	for (std::set<TPathString>::iterator it(s_SearchPaths.begin()), end(s_SearchPaths.end()); it != end; ++it)
		CPath::removeAlternativeSearchPath(*it);
	s_SearchPaths.clear();
	cleanup();
	// Forget the loaded configuration, so the next init loads it again (and adds its paths again)
	s_AssetConfigPath = TPathString();
	s_AssetConfigModification = 0;
	s_ProjectConfigPath = TPathString();
	s_ProjectConfigModification = 0;
	s_InitFlags = (CProjectConfig::Flags)0;
	s_ProjectName.clear();
	s_ProjectRoot.clear();
	s_ConfigPaths.clear();
	s_Problems.clear();
}

void CProjectConfig::getProblems(std::vector<std::string> &problems)
{
	problems.insert(problems.end(), s_Problems.begin(), s_Problems.end());
}

std::string CProjectConfig::getAssetRoot()
{
	return CFile::getPath(s_AssetConfigPath);
}

std::string CProjectConfig::getProjectRoot()
{
	return s_ProjectRoot;
}

void CProjectConfig::getSearchPaths(std::vector<std::string> &paths, const char *var)
{
	std::set<std::string> deduplicate;
	for (uint i = 0; i < s_ConfigFiles.size(); ++i)
	{
		CConfigFile *cfg = s_ConfigFiles[i];
		const TPathString &dir = s_ConfigPaths[i];
		CConfigFile::CVar *pathvar = cfg->getVarPtr(var);
		if (pathvar)
		{
			for (uint j = 0; j < pathvar->size(); j++)
			{
				TPathString path = pathvar->asString(j);
				if (!CPath::isAbsolutePath(path)) path = dir + path;
				path = CPath::standardizePath(path);
				if (deduplicate.find(path) == deduplicate.end())
				{
					paths.push_back(path);
					deduplicate.insert(path);
				}
			}
		}
	}
}

void CProjectConfig::getDatabaseTextureSearchPaths(std::vector<std::string> &paths)
{
	getSearchPaths(paths, "DatabaseTextureSearchPaths");
}

} /* namespace NLPIPELINE */

/* end of file */
