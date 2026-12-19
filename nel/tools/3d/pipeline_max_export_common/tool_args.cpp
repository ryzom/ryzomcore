/**
 * \file tool_args.cpp
 * \brief The command line of the export tools (TOOLARGS).
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 */

/*
 * Copyright (C) 2026  by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE.  If not, see
 * <http://www.gnu.org/licenses/>.
 */

#include "tool_args.h"

#include <nel/misc/path.h>

#include <cstdio>
#include <vector>

namespace TOOLARGS {

const char *exitCodesHelp(bool withNothing)
{
	return withNothing ? "exit codes: 0 ok, 1 error, 2 usage error (nothing read or written), 3 nothing to export (no output written)\n"
	                   : "exit codes: 0 ok, 1 error, 2 usage error (nothing read or written)\n";
}

bool isHelp(const std::string &arg)
{
	return arg == "--help" || arg == "-h";
}

bool isOption(const std::string &arg)
{
	return (arg.size() > 2 && arg[0] == '-' && arg[1] == '-') || arg == "-h";
}

bool refused(const char *tool, const std::string &arg, const char *const *valueOptions)
{
	if (!isOption(arg))
		return false;
	for (const char *const *option = valueOptions; option && *option; ++option)
	{
		if (arg == *option)
		{
			fprintf(stderr, "ERROR: the option '%s' is given without its value (%s --help lists what it takes)\n", arg.c_str(), tool);
			return true;
		}
	}
	sayUnknown(tool, arg);
	return true;
}

void sayUnknown(const char *tool, const std::string &arg)
{
	fprintf(stderr, "ERROR: unknown option '%s' (%s --help lists what it takes)\n", arg.c_str(), tool);
}

void sayUnexpected(const char *tool, const std::string &arg)
{
	fprintf(stderr, "ERROR: unexpected argument '%s' (%s --help lists what it takes)\n", arg.c_str(), tool);
}

bool refusedAfterOptions(const char *tool, int argc, char **argv, int first, int count)
{
	for (int i = first; i < argc; ++i)
	{
		if (isOption(argv[i]))
		{
			fprintf(stderr, "ERROR: the option '%s' is given after the input: %s takes its options first (--help lists them)\n", argv[i], tool);
			return true;
		}
	}
	if (argc - first > count)
	{
		sayUnexpected(tool, argv[first + count]);
		return true;
	}
	return false;
}

std::string inputPath(const std::string &arg)
{
#ifdef NL_OS_WINDOWS
	return NLMISC::CPath::standardizePath(arg, false);
#else
	return arg;
#endif
}

bool isLigoBrickName(const std::string &stem)
{
	// the parts of the name between its dashes, as the export script splits it
	std::vector<std::string> tokens;
	std::string::size_type start = 0;
	for (std::string::size_type i = 0; i <= stem.size(); ++i)
	{
		if (i == stem.size() || stem[i] == '-')
		{
			tokens.push_back(stem.substr(start, i - start));
			start = i + 1;
		}
	}
	return (tokens.size() == 3 && tokens[0] == "zonematerial") || (tokens.size() == 4 && tokens[0] == "zonetransition")
	    || (tokens.size() == 2 && tokens[0] == "zonespecial");
}

std::string notALigoBrick(const std::string &file)
{
	return "ERROR: " + file + ": the ligo export takes a file by its name, and this is no name of a brick (zonematerial-<material>-<cell>, "
	                          "zonetransition-<a>-<b>-<number>, zonespecial-<name>): nothing of it is exported. Rename the file to one of these "
	                          "forms, or move it out of the folder of the bricks";
}

} /* namespace TOOLARGS */

/* end of file */
