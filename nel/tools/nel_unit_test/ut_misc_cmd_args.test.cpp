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
#include <vector>

#include <nel/misc/app_context.h>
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

namespace {

/// A command line of a program that takes -d <dir>, --out <file>, a flag --quiet and one input
struct SParsed
{
	bool Parsed;
	bool UsageError;
	NLMISC::CCmdArgs Args;
};

void parseLine(const std::vector<std::string> &line, bool strict, SParsed &parsed)
{
	// the parser reads the current folder through NeL's path functions
	ASSERT_TRUE(NLMISC::INelContext::getInstance().isContextInitialised());
	parsed.Args.addArg("d", "dst", "dir", "Destination");
	parsed.Args.addArg("", "out", "file", "Output");
	parsed.Args.addArg("", "quiet", "", "Quiet");
	parsed.Args.addAdditionalArg("input", "Input");
	parsed.Args.setStrict(strict);
	// the name of this program: the parser makes it the name of the process in the log
#ifdef NL_OS_WINDOWS
	std::vector<std::string> argv(1, "nel_misc_test.exe");
#else
	std::vector<std::string> argv(1, "nel_misc_test");
#endif
	argv.insert(argv.end(), line.begin(), line.end());
	parsed.Parsed = parsed.Args.parse(argv);
	parsed.UsageError = parsed.Args.usageError();
}

std::vector<std::string> lineOf(const char *a0 = NULL, const char *a1 = NULL, const char *a2 = NULL, const char *a3 = NULL)
{
	std::vector<std::string> line;
	const char *all[] = { a0, a1, a2, a3 };
	for (size_t i = 0; i < 4 && all[i]; ++i)
		line.push_back(all[i]);
	return line;
}

} // namespace

// Strict: an option the program did not add, an option without its value, an argument past those the program takes and a
// missing required argument are refused (parse false, usageError true); the help asked for is no usage error; a line the
// program takes parses as without it
TEST(CUTMiscCmdArgs, strictRefusesWhatTheProgramDoesNotTake)
{
	const std::vector<std::string> refused[] = { lineOf("--bogus", "in"), lineOf("-x", "in"), lineOf("in", "--out"), lineOf("in", "-d"),
		lineOf("in", "other"), lineOf("--quiet") };
	for (size_t i = 0; i < sizeof(refused) / sizeof(refused[0]); ++i)
	{
		SParsed strict;
		parseLine(refused[i], true, strict);
		EXPECT_FALSE(strict.Parsed) << i;
		EXPECT_TRUE(strict.UsageError) << i;
	}
	{
		SParsed help;
		parseLine(lineOf("--help"), true, help);
		EXPECT_FALSE(help.Parsed);
		EXPECT_FALSE(help.UsageError);
	}
	SParsed good;
	parseLine(lineOf("--quiet", "--out", "o.txt", "in"), true, good);
	EXPECT_TRUE(good.Parsed);
	EXPECT_FALSE(good.UsageError);
	EXPECT_TRUE(good.Args.haveLongArg("quiet"));
	ASSERT_EQ(1u, good.Args.getLongArg("out").size());
	EXPECT_EQ("o.txt", good.Args.getLongArg("out")[0]);
	ASSERT_EQ(1u, good.Args.getAdditionalArg("input").size());
	EXPECT_EQ("in", good.Args.getAdditionalArg("input")[0]);
}

// Not strict (the default): what the program does not take is passed over, as before
TEST(CUTMiscCmdArgs, notStrictPassesOverWhatTheProgramDoesNotTake)
{
	const std::vector<std::string> passed[] = { lineOf("--bogus", "in"), lineOf("in", "--out"), lineOf("in", "other") };
	for (size_t i = 0; i < sizeof(passed) / sizeof(passed[0]); ++i)
	{
		SParsed loose;
		parseLine(passed[i], false, loose);
		EXPECT_TRUE(loose.Parsed) << i;
		EXPECT_FALSE(loose.UsageError) << i;
		ASSERT_EQ(1u, loose.Args.getAdditionalArg("input").size()) << i;
		EXPECT_EQ("in", loose.Args.getAdditionalArg("input")[0]) << i;
	}
}
