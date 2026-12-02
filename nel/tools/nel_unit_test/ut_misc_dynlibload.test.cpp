// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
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

#include <gtest/gtest.h>

#include <string>

#include <nel/misc/app_context.h>
#include <nel/misc/dynloadlib.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>

using std::string;

class CUTMiscDynLibLoadTest : public testing::Test
{
protected:
	void SetUp() override
	{
		// (the paths of the files are asked of the context)
		ASSERT_TRUE(NLMISC::INelContext::getInstance().isContextInitialised());
	}
};

TEST_F(CUTMiscDynLibLoadTest, libraryNameDecoration)
{
	string libName = "libmylib_with_dll_so_some_very_bad_rd_df_tag_inside_df";
	string fileName = "some/path/to/add/difficulties/" + NLMISC::CLibrary::makeLibName(libName);
	string cleanedName = NLMISC::CLibrary::cleanLibName(fileName);

	ASSERT_TRUE(cleanedName == libName);
}

TEST_F(CUTMiscDynLibLoadTest, findLibraryFile)
{
	// a library of the system, by the name the system loads it with: its file is found where the system has it
#if defined(NL_OS_WINDOWS)
	string systemLibrary = "kernel32.dll";
#elif defined(__GLIBC__)
	string systemLibrary = "libc.so.6";
#else
	// (not every system has its libraries in files, or tells where it looks for them)
	string systemLibrary;
#endif
	if (!systemLibrary.empty())
	{
		string found = NLMISC::CLibrary::findLibraryFile(systemLibrary, false, false);
		EXPECT_FALSE(found.empty());
		EXPECT_TRUE(NLMISC::CFile::isExists(found)) << found;
		EXPECT_EQ(NLMISC::toLowerAscii(NLMISC::CFile::getFilename(found)), systemLibrary);
	}

	// one that is nowhere
	EXPECT_TRUE(NLMISC::CLibrary::findLibraryFile("nel_no_such_library_anywhere", true, true).empty());
	EXPECT_TRUE(NLMISC::CLibrary::findLibraryFile("nel_no_such_library_anywhere", false, false).empty());

	// a file in a path the application added, by the name of the library without its decoration: found as
	// loadLibrary finds it, and nothing of it is loaded (this file is no library)
	string directory = NLMISC::CPath::standardizePath(NLMISC::CPath::getTemporaryDirectory()) + "nel_find_library_test/";
	ASSERT_TRUE(NLMISC::CFile::isDirectory(directory) || NLMISC::CFile::createDirectoryTree(directory));
	string fileName = NLMISC::CLibrary::makeLibName("nel_find_library_test");
	{
		NLMISC::COFile file;
		ASSERT_TRUE(file.open(directory + fileName));
		file.serialBuffer((uint8 *)"not a library", 13);
	}
	EXPECT_TRUE(NLMISC::CLibrary::findLibraryFile("nel_find_library_test", true, true).empty());
	NLMISC::CLibrary::addLibPath(directory);
	EXPECT_EQ(NLMISC::CLibrary::findLibraryFile("nel_find_library_test", true, true), directory + fileName);
	// not without the paths of the application
	EXPECT_TRUE(NLMISC::CLibrary::findLibraryFile("nel_find_library_test", true, false).empty());
	// a name with a directory is that file
	EXPECT_EQ(NLMISC::CLibrary::findLibraryFile(directory + fileName, false, false), directory + fileName);
	EXPECT_TRUE(NLMISC::CLibrary::findLibraryFile(directory + "other_" + fileName, false, false).empty());

	// a path that is removed is not looked in any more
	NLMISC::CLibrary::removeLibPath(directory);
	EXPECT_TRUE(NLMISC::CLibrary::findLibraryFile("nel_find_library_test", true, true).empty());
	NLMISC::CFile::deleteFile(directory + fileName);
}
