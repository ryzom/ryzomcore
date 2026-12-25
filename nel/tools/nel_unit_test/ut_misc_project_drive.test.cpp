// NeL - MMORPG Framework <https://wiki.ryzom.dev/>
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

#include <string>

#include <nel/misc/path.h>

using NLMISC::CFile;
using NLMISC::CPath;
using std::string;

namespace {

// Runs in a project: the one around the tests, or a folder with a .nel folder made for them
class CUTMiscProjectDrive : public testing::Test
{
protected:
	virtual void SetUp()
	{
		m_Before = CPath::getCurrentPath();
		if (CPath::getProjectRoot().empty())
		{
			m_Made = CPath::standardizePath(m_Before) + "nel_misc_test_project";
			ASSERT_TRUE(CFile::createDirectoryTree(m_Made + "/.nel"));
			ASSERT_TRUE(CPath::setCurrentPath(m_Made));
		}
		m_Root = CPath::getProjectRoot();
		ASSERT_FALSE(m_Root.empty());
	}

	virtual void TearDown()
	{
		CPath::setCurrentPath(m_Before);
		if (!m_Made.empty())
		{
			CFile::deleteDirectory(m_Made + "/.nel");
			CFile::deleteDirectory(m_Made);
		}
	}

	string m_Before;
	string m_Made;
	string m_Root;
};

} // namespace

TEST_F(CUTMiscProjectDrive, isAbsolute)
{
	EXPECT_TRUE(CPath::isAbsolutePath("R:/leveldesign/translation/translated"));
	EXPECT_TRUE(CPath::isAbsolutePath("R:\\pipeline\\install"));
	EXPECT_TRUE(CPath::isAbsolutePath("r:/graphics"));
	EXPECT_TRUE(CPath::isAbsolutePath("R:"));

	EXPECT_FALSE(CPath::isAbsolutePath("R:graphics")); // relative to the current directory of the drive
	EXPECT_FALSE(CPath::isAbsolutePath("R"));
	EXPECT_FALSE(CPath::isAbsolutePath("Rock/stone.max"));
	EXPECT_FALSE(CPath::isAbsolutePath("data"));
	EXPECT_FALSE(CPath::isAbsolutePath(""));
}

#ifndef NL_OS_WINDOWS
TEST_F(CUTMiscProjectDrive, otherDrivesAreRelative)
{
	EXPECT_FALSE(CPath::isAbsolutePath("C:/graphics"));
}

TEST_F(CUTMiscProjectDrive, makeAbsolute)
{
	EXPECT_EQ(CPath::standardizePath(m_Root + "/graphics/fonts"), CPath::makePathAbsolute("R:/graphics/fonts", "/somewhere"));
	EXPECT_EQ(CPath::standardizePath(m_Root + "/graphics/fonts"), CPath::makePathAbsolute("R:\\graphics\\fonts", "/somewhere", true));
	EXPECT_EQ("/somewhere/data/", CPath::makePathAbsolute("data", "/somewhere"));
}
#endif

// What a program does with the folders of its configuration: a prefix for the relative ones, and only the ones that exist
TEST_F(CUTMiscProjectDrive, namesTheFolderOfTheProject)
{
	const string folder = "R:/.nel";
	ASSERT_TRUE(CPath::isAbsolutePath(folder));
	EXPECT_TRUE(CFile::isExists(folder));
	EXPECT_TRUE(CFile::isDirectory(folder));
}
