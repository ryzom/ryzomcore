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

#include <nel/misc/cmd_args.h>
#include <nel/misc/string_common.h>

#ifdef NL_OS_WINDOWS
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

// The arguments of main() as the system has them, in UTF-8: on Windows those of the command line of the process (which the
// tools of the material editor get paths in any script through), elsewhere the ones main() was given
TEST(CUTMiscCmdArgs, utf8ArgumentsAreTheCommandLineOfTheProcess)
{
	char program[] = "not_the_program";
	char *given[] = { program, NULL };
	int argc = 1;
	char **argv = given;
	{
		NLMISC::CUtf8Arguments arguments(argc, argv);
#ifdef NL_OS_WINDOWS
		int count = 0;
		LPWSTR *wide = CommandLineToArgvW(GetCommandLineW(), &count);
		ASSERT_TRUE(wide != NULL);
		EXPECT_EQ(count, argc);
		EXPECT_NE(given, argv);
		for (int i = 0; i < count && i < argc; ++i)
		{
			EXPECT_EQ(NLMISC::wideToUtf8(wide[i]), std::string(argv[i])) << i;
			EXPECT_TRUE(NLMISC::utf8ToWide(argv[i]) == std::wstring(wide[i])) << i;
		}
		LocalFree(wide);
#else
		EXPECT_EQ(1, argc);
		EXPECT_EQ(given, argv);
#endif
		// as main() has them: the list ends with a null
		ASSERT_GE(argc, 1);
		EXPECT_TRUE(argv[argc] == NULL);
	}
}
