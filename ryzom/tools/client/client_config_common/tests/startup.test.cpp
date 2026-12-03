// Ryzom - MMORPG Framework <https://wiki.ryzom.dev/>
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

#include <gtest/gtest.h>

#include "test_files.h"

#include "client_config_common/cfg_file.h"
#include "client_config_common/startup.h"

#include "nel/misc/file.h"
#include "nel/misc/path.h"

using namespace CLIENT_CONFIG;

namespace /* anonymous */ {

/// A tool started from a directory of the game: the directory has client_default.cfg, and is where the client runs
CStartup makeGameDirectory(const std::string &name)
{
	std::string directory = makeTestDirectory(name);
	writeTestFile(directory + "client_default.cfg", getTestDefaultConfig());
	CStartup startup;
	startup.StartupPath = directory;
	startup.ProgramPath = directory;
	return startup;
}

} /* anonymous namespace */

TEST(Startup, TheConfigurationIsWhereTheToolIsStartedFromWhenTheDefaultOneIsThere)
{
	CStartup startup = makeGameDirectory("startup_location");
	EXPECT_EQ(getClientRunPath(startup), startup.StartupPath);
	EXPECT_EQ(getConfigFileName(startup), startup.StartupPath + "client.cfg");

	std::string defaultFileName;
	std::string error;
	ASSERT_TRUE(findDefaultConfigFile(startup, defaultFileName, error)) << error;
	EXPECT_EQ(defaultFileName, startup.StartupPath + "client_default.cfg");

	// with a profile it is the directory of the profile, under the Ryzom directory of the user
	startup.HasProfile = true;
	startup.Profile = "5";
	std::string runPath = getClientRunPath(startup);
	EXPECT_NE(runPath, startup.StartupPath);
	EXPECT_EQ(runPath.substr(runPath.size() - 3), "/5/");
}

TEST(Startup, TheClientIsStartedWithTheProfileAndTheDesktopOfTheTool)
{
	CLIENT_CONFIG::CStartup startup;
	EXPECT_TRUE(CLIENT_CONFIG::getClientArguments(startup).empty());

	startup.HasProfile = true;
	startup.Profile = "2";
	std::vector<std::string> arguments = CLIENT_CONFIG::getClientArguments(startup);
	ASSERT_EQ(2u, arguments.size());
	EXPECT_EQ("-p", arguments[0]);
	EXPECT_EQ("2", arguments[1]);

	startup.HasDesktop = true;
	startup.Desktop = "Desktop of the tests";
	arguments = CLIENT_CONFIG::getClientArguments(startup);
	ASSERT_EQ(3u, arguments.size());
	EXPECT_EQ("--desktop=Desktop of the tests", arguments[2]);

	startup.HasProfile = false;
	startup.Desktop = "2";
	arguments = CLIENT_CONFIG::getClientArguments(startup);
	ASSERT_EQ(1u, arguments.size());
	EXPECT_EQ("--desktop=2", arguments[0]);
}

TEST(Startup, AMissingConfigurationIsMade)
{
	CStartup startup = makeGameDirectory("startup_create");
	std::string fileName = getConfigFileName(startup);
	NLMISC::CFile::deleteFile(fileName + ".lock");
	ASSERT_FALSE(NLMISC::CFile::fileExists(fileName));

	CCfgFile config;
	std::string error;
	ASSERT_TRUE(openConfig(startup, config, error)) << error;
	EXPECT_TRUE(NLMISC::CFile::fileExists(fileName));
	EXPECT_EQ(config.getFileName(), fileName);
	EXPECT_EQ(config.getDefaultFileName(), startup.StartupPath + "client_default.cfg");
	EXPECT_EQ(config.getInt("MaxTrack"), 32);
}

TEST(Startup, ReadOnlyWritesNothing)
{
	CStartup startup = makeGameDirectory("startup_read_only");
	std::string fileName = getConfigFileName(startup);
	NLMISC::CFile::deleteFile(fileName + ".lock");

	// no configuration: none is made
	CCfgFile config;
	std::string error;
	EXPECT_FALSE(openConfig(startup, config, error, true));
	EXPECT_NE(error.find("client.cfg"), std::string::npos) << error;
	EXPECT_FALSE(NLMISC::CFile::fileExists(fileName));

	// a configuration: it is read, without the lock file beside it
	writeTestFile(fileName, "RootConfigFilename = \"" + startup.StartupPath + "client_default.cfg\";\nWidth = 1024;\n");
	error.clear();
	ASSERT_TRUE(openConfig(startup, config, error, true)) << error;
	EXPECT_EQ(config.getInt("Width"), 1024);
	EXPECT_FALSE(NLMISC::CFile::fileExists(fileName + ".lock"));

	std::vector<std::string> files;
	NLMISC::CPath::getPathContent(startup.StartupPath, false, false, true, files);
	EXPECT_EQ(files.size(), 2u);
}

/* end of file */
