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

#include "nel/misc/file.h"
#include "nel/misc/path.h"

using namespace CLIENT_CONFIG;

namespace /* anonymous */ {

bool hasVariable(const std::string &fileName, const std::string &variable)
{
	// a variable starts its line in a file CConfigFile wrote
	std::string content = "\n" + readTestFile(fileName);
	return content.find("\n" + variable + " ") != std::string::npos;
}

} /* anonymous namespace */

TEST(CfgFile, CreateRefersToTheDefaultFile)
{
	std::string directory = makeTestDirectory("cfg_create");
	writeTestFile(directory + "client_default.cfg", getTestDefaultConfig());

	std::string error;
	ASSERT_TRUE(CCfgFile::create(directory + "profile/client.cfg", directory + "client_default.cfg", error)) << error;
	EXPECT_TRUE(hasVariable(directory + "profile/client.cfg", "RootConfigFilename"));

	CCfgFile config;
	ASSERT_TRUE(config.load(directory + "profile/client.cfg", error)) << error;
	EXPECT_EQ(config.getString("Driver3D"), "Auto");
	EXPECT_EQ(config.getInt("MaxTrack"), 32);
	EXPECT_TRUE(config.takeMissingVariables().empty());
}

TEST(CfgFile, LoadSaysWhenTheDefaultFileIsNotNamed)
{
	std::string directory = makeTestDirectory("cfg_no_root");
	writeTestFile(directory + "client.cfg", "Width = 1024;\n");

	CCfgFile config;
	std::string error;
	EXPECT_FALSE(config.load(directory + "client.cfg", error));
	EXPECT_NE(error.find("RootConfigFilename"), std::string::npos) << error;
}

TEST(CfgFile, LoadSaysWhenAFileIsMissing)
{
	std::string directory = makeTestDirectory("cfg_missing_file");
	CCfgFile config;
	std::string error;
	EXPECT_FALSE(config.load(directory + "client.cfg", error));
	EXPECT_NE(error.find("client.cfg"), std::string::npos) << error;

	// the root file it names does not exist
	writeTestFile(directory + "client.cfg", "RootConfigFilename = \"" + directory + "nothing.cfg\";\n");
	CCfgFile second;
	error.clear();
	EXPECT_FALSE(second.load(directory + "client.cfg", error));
	EXPECT_FALSE(error.empty());
}

TEST(CfgFile, AValueOfTheDefaultFileStaysThere)
{
	CCfgFile config;
	loadTestConfig(config, "cfg_same_value", "");

	// set to what the default file says: nothing to write
	config.setInt("Width", 0);
	config.setString("Driver3D", "Auto");
	config.setFloat("Vision", 500.0f);

	CCfgFile reloaded;
	reloadTestConfig(config, reloaded);
	EXPECT_FALSE(hasVariable(config.getFileName(), "Width"));
	EXPECT_FALSE(hasVariable(config.getFileName(), "Driver3D"));
	EXPECT_FALSE(hasVariable(config.getFileName(), "Vision"));
	EXPECT_TRUE(hasVariable(config.getFileName(), "RootConfigFilename"));
}

TEST(CfgFile, AChangedValueIsWritten)
{
	CCfgFile config;
	loadTestConfig(config, "cfg_changed_value", "");

	config.setInt("Width", 1280);
	config.setString("Driver3D", "OpenGL3");
	config.setFloat("Vision", 650.0f);

	CCfgFile reloaded;
	reloadTestConfig(config, reloaded);
	EXPECT_EQ(reloaded.getInt("Width"), 1280);
	EXPECT_EQ(reloaded.getString("Driver3D"), "OpenGL3");
	EXPECT_FLOAT_EQ(reloaded.getFloat("Vision"), 650.0f);
	// and nothing else
	EXPECT_FALSE(hasVariable(config.getFileName(), "Height"));
}

TEST(CfgFile, AValueOfAnotherTypeIsReplaced)
{
	// written by hand: a real number for an integer, a number for a string
	CCfgFile config;
	loadTestConfig(config, "cfg_other_type", "Width = 1024.5;\nDriver3D = 1;\n");
	EXPECT_EQ(config.getInt("Width"), 1024);

	config.setInt("Width", 800);
	config.setString("Driver3D", "OpenGL");

	CCfgFile reloaded;
	reloadTestConfig(config, reloaded);
	EXPECT_EQ(reloaded.getInt("Width"), 800);
	EXPECT_EQ(reloaded.getString("Driver3D"), "OpenGL");
}

TEST(CfgFile, AMissingVariableIsToldOnceAndNeverMade)
{
	CCfgFile config;
	loadTestConfig(config, "cfg_missing_variable", "");

	EXPECT_EQ(config.getInt("NotAVariable"), 0);
	EXPECT_EQ(config.getString("NotAVariable"), "");
	EXPECT_EQ(config.getFloat("NorThisOne"), 0.0f);
	config.setInt("NotAVariable", 5);

	std::vector<std::string> missing = config.takeMissingVariables();
	ASSERT_EQ(missing.size(), 2u);
	EXPECT_EQ(missing[0], "NotAVariable");
	EXPECT_EQ(missing[1], "NorThisOne");
	EXPECT_TRUE(config.takeMissingVariables().empty());

	CCfgFile reloaded;
	reloadTestConfig(config, reloaded);
	EXPECT_FALSE(hasVariable(config.getFileName(), "NotAVariable"));

	// the variables a file may leave out are not told
	EXPECT_EQ(config.getOptionalInt("ForceLanguage", 0), 0);
	EXPECT_EQ(config.getOptionalInt("MaxTrack", 0), 32);
	EXPECT_TRUE(config.takeMissingVariables().empty());
}

TEST(CfgFile, OptionalStrings)
{
	CCfgFile config;
	loadTestConfig(config, "cfg_optional_strings", "");

	std::vector<std::string> values;
	config.getOptionalStrings("PreDataPath", values);
	ASSERT_EQ(values.size(), 4u);
	EXPECT_EQ(values[0], "user");
	EXPECT_EQ(values[3], "examples");

	config.getOptionalStrings("NotAVariable", values);
	EXPECT_TRUE(values.empty());
	EXPECT_TRUE(config.takeMissingVariables().empty());
}

TEST(CfgFile, LoadingAgainForgetsWhatWasLoaded)
{
	CCfgFile config;
	loadTestConfig(config, "cfg_load_first", "Width = 1024;\nOnlyHere = 7;\n");
	EXPECT_EQ(config.getInt("Width"), 1024);
	EXPECT_EQ(config.getInt("NotAVariable"), 0);

	// another file into the same object
	std::string second = makeTestConfig("cfg_load_second", "Height = 768;\n");
	std::string error;
	ASSERT_TRUE(config.load(second, error)) << error;
	EXPECT_EQ(config.getFileName(), second);
	EXPECT_TRUE(config.takeMissingVariables().empty());
	EXPECT_EQ(config.getInt("Width"), 0);
	EXPECT_EQ(config.getInt("Height"), 768);
	EXPECT_EQ(config.getOptionalInt("OnlyHere", -1), -1);

	// and the same file again, after a change that is not saved
	config.setInt("Height", 600);
	ASSERT_TRUE(config.load(second, error)) << error;
	EXPECT_EQ(config.getInt("Height"), 768);

	// what is saved is the file that is loaded
	config.setInt("Height", 600);
	ASSERT_TRUE(config.save(error)) << error;
	EXPECT_NE(readTestFile(second).find("600"), std::string::npos);
	EXPECT_EQ(readTestFile(second).find("1024"), std::string::npos);
}

TEST(CfgFile, RevertToDefault)
{
	CCfgFile config;
	loadTestConfig(config, "cfg_revert",
	    "Width = 1024;\n"
	    "LanguageCode = \"fr\";\n"
	    // an integer written by hand where the default file has a real number
	    "Vision = 800;\n"
	    "HDTextureInstalled = 0;\n"
	    "PreDataPath = { \"elsewhere\" };\n"
	    "OnlyHere = 7;\n");

	config.revertToDefault();

	EXPECT_EQ(config.getInt("Width"), 0);
	EXPECT_EQ(config.getString("LanguageCode"), "en");
	EXPECT_FLOAT_EQ(config.getFloat("Vision"), 500.0f);
	// bound to what is installed
	EXPECT_EQ(config.getInt("HDTextureInstalled"), 0);
	// a variable the default file does not have
	EXPECT_EQ(config.getInt("OnlyHere"), 7);
	std::vector<std::string> values;
	config.getOptionalStrings("PreDataPath", values);
	ASSERT_EQ(values.size(), 4u);
	EXPECT_EQ(values[0], "user");

	// nothing is saved by it
	EXPECT_NE(readTestFile(config.getFileName()).find("1024"), std::string::npos);

	CCfgFile reloaded;
	reloadTestConfig(config, reloaded);
	EXPECT_EQ(reloaded.getInt("Width"), 0);
	EXPECT_FLOAT_EQ(reloaded.getFloat("Vision"), 500.0f);
	EXPECT_EQ(reloaded.getInt("HDTextureInstalled"), 0);
	EXPECT_EQ(reloaded.getInt("OnlyHere"), 7);
}

/* end of file */
