// NeL - MMORPG Framework <https://wiki.ryzom.dev/>
// Copyright (C) 2015  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2016  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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

#ifndef NLPIPELINE_PROJECT_CONFIG_H
#define NLPIPELINE_PROJECT_CONFIG_H
#include <nel/misc/types_nl.h>
#include <vector>

namespace NLMISC {
	class CConfigFile;
}

#ifdef NL_OS_WINDOWS
#include <nel/misc/sstring.h>
typedef NLMISC::CSString TPathString;
#else
typedef std::string TPathString;
#endif

namespace NLPIPELINE {

/// Asset project configuration. Used to configure lookup directories for tools and buildsite specific setup. Do not use for pipeline build settings
class CProjectConfig
{
public:
	enum Flags
	{
		DatabaseTextureSearchPaths =  0x0001,
		DatabaseMaterialSearchPaths = 0x0002,
		RuntimeTextureSearchPaths =   0x0100,
		RuntimeShapeSearchPaths =     0x0200,
	};

public:
	~CProjectConfig();

	/// Searches for the configuration for the specified asset path by recursively going through all parent directories looking for 'nel.cfg', matches it to a project cfg if partial is not set, initializes and applies the configuration.
	/// The nearest parent directory that holds a 'nel.cfg' file or a '.nel' directory decides, the asset's own directory and the root of the file system
	/// included (the rule of CAssetPaths::findProjectRoot); with '.nel' the configuration is '<that directory>/graphics/nel.cfg'.
	/// With DatabaseTextureSearchPaths, the entries of that variable are added as alternative NLMISC::CPath search paths; nothing else of NLMISC::CPath is changed.
	/// False when no configuration is found: the previous one is released then (release), its search paths and roots included. An exception of a file
	/// it loads (NLMISC::EConfigFile) leaves the same released state and is passed on: a later init of the same file loads it again.
	static bool init(const std::string &asset, Flags flags, bool partial = false);
	/// Undo init: removes the alternative search paths init added (and only those) and unloads the configuration.
	/// An entry of DatabaseTextureSearchPaths that names a file instead of a directory was indexed into the CPath file map, which has no removal of single files: it stays until the caller clears CPath.
	/// The environment variables named by the configurations' Identifier keep their values.
	static void release();

	/// The directory of the asset configuration 'nel.cfg' (with a final slash), the asset root: '<root>/graphics/' in the '.nel' layout. Empty before init.
	static std::string getAssetRoot();
	/// The project root of the last init: the nearest parent directory of the asset that holds a '.nel' directory (with a final slash). Empty when the asset has none (a 'nel.cfg' layout without '.nel').
	static std::string getProjectRoot();
	/// The entries of DatabaseTextureSearchPaths of every loaded configuration, in order, as absolute standardized directories (relative entries are relative to the directory of their 'nel.cfg'), each once. Whether init was given the DatabaseTextureSearchPaths flag does not matter.
	static void getDatabaseTextureSearchPaths(std::vector<std::string> &paths);
	/// What the last init found in the loaded configurations and could not use, one line per problem naming the file and the remedy:
	/// a 'nel.cfg' without a string Identifier is used for everything else, but sets no environment variable and is merged with no other configuration. Empty after release.
	static void getProblems(std::vector<std::string> &problems);

private:
	/// init without the release of its failures
	static bool initFrom(const std::string &asset, Flags flags, bool partial);
	static void cleanup();
	static void searchDirectories(const char *var);
	static void getSearchPaths(std::vector<std::string> &paths, const char *var);

	static CProjectConfig s_Instance;

	static uint32 s_AssetConfigModification;
	static uint32 s_ProjectConfigModification;

	static TPathString s_AssetConfigPath;
	static TPathString s_ProjectConfigPath;
	static std::string s_ProjectRoot;

	static std::string s_ProjectName;
	static CProjectConfig::Flags s_InitFlags;

	static std::vector<TPathString> s_ConfigPaths;
	static std::vector<NLMISC::CConfigFile *> s_ConfigFiles;
	static std::vector<std::string> s_Problems;

};

} /* namespace NLPIPELINE */

#endif /* #ifndef NLPIPELINE_PROJECT_CONFIG_H */

/* end of file */
