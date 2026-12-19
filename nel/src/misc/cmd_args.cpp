// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2022  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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
// Includes
//
#include "stdmisc.h"
#include "nel/misc/cmd_args.h"

#ifdef NL_OS_WINDOWS
#include <shellapi.h>
#endif

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#ifdef DEBUG_NEW
	#define new DEBUG_NEW
#endif

namespace NLMISC
{

CCmdArgs::CCmdArgs()
    : _Strict(false)
    , _UsageError(false)
{
#ifdef NL_VERSION
	_Version = NL_VERSION;
#endif

	// add help
	addArg("h", "help", "", "Display this help");

	// add version
	addArg("v", "version", "", "Display version of this program");
}

void CCmdArgs::addArg(const TArg &arg)
{
	_Args.push_back(arg);
}

void CCmdArgs::addArg(const std::string &shortName, const std::string &longName, const std::string &helpName, const std::string &helpDescription, bool onlyOnce)
{
	TArg arg;
	arg.shortName = shortName;
	arg.longName = longName;
	arg.helpName = helpName;
	arg.helpDescription = helpDescription;
	arg.onlyOnce = onlyOnce;
	arg.found = false;
	arg.required = false;
	arg.valueOnlyWithEquals = false;

	addArg(arg);
}

void CCmdArgs::addLongArgWithEquals(const std::string &longName, const std::string &helpName, const std::string &helpDescription, bool onlyOnce)
{
	TArg arg;
	arg.longName = longName;
	arg.helpName = helpName;
	arg.helpDescription = helpDescription;
	arg.onlyOnce = onlyOnce;
	arg.found = false;
	arg.required = false;
	arg.valueOnlyWithEquals = true;

	addArg(arg);
}

void CCmdArgs::addAdditionalArg(const std::string &helpName, const std::string &helpDescription, bool onlyOnce, bool required)
{
	TArg arg;
	arg.helpName = helpName;
	arg.helpDescription = helpDescription;
	arg.onlyOnce = onlyOnce;
	arg.found = false;
	arg.required = required;
	arg.valueOnlyWithEquals = false;

	addArg(arg);
}

bool CCmdArgs::haveArg(const std::string &argName) const
{
	// process each argument
	for(uint i = 0; i < _Args.size(); ++i)
	{
		const TArg &arg = _Args[i];

		// return true if long arg found
		if (arg.shortName == argName) return arg.found;
	}

	return false;
}

std::vector<std::string> CCmdArgs::getArg(const std::string &argName) const
{
	// process each argument
	for(uint i = 0; i < _Args.size(); ++i)
	{
		const TArg &arg = _Args[i];

		// return values if short arg found
		if (arg.shortName == argName && arg.found) return arg.values;
	}

	// return an empty vector
	return std::vector<std::string>();
}

bool CCmdArgs::haveLongArg(const std::string &argName) const
{
	// process each argument
	for(uint i = 0; i < _Args.size(); ++i)
	{
		const TArg &arg = _Args[i];

		// return true if long arg found
		if (arg.longName == argName) return arg.found;
	}

	return false;
}

std::vector<std::string> CCmdArgs::getLongArg(const std::string &argName) const
{
	// process each argument
	for(uint i = 0; i < _Args.size(); ++i)
	{
		const TArg &arg = _Args[i];

		// return values if long arg found
		if (arg.longName == argName && arg.found) return arg.values;
	}

	// return an empty vector
	return std::vector<std::string>();
}

bool CCmdArgs::needAdditionalArg() const
{
	// process each argument
	for(uint i = 0; i < _Args.size(); ++i)
	{
		const TArg &arg = _Args[i];

		// they don't have any short or long name, but need a name in help
		if (arg.shortName.empty() && arg.longName.empty() && !arg.helpName.empty() && arg.required && !arg.found)
			return true;
	}

	return false;
}

bool CCmdArgs::haveAdditionalArg() const
{
	// process each argument
	for(uint i = 0; i < _Args.size(); ++i)
	{
		const TArg &arg = _Args[i];

		// they don't have any short or long name, but need a name in help
		if (arg.shortName.empty() && arg.longName.empty() && !arg.helpName.empty() && arg.found)
			return true;
	}

	return false;
}

bool CCmdArgs::haveAdditionalArg(const std::string &name) const
{
	// process each argument
	for(uint i = 0; i < _Args.size(); ++i)
	{
		const TArg &arg = _Args[i];

		// they don't have any short or long name, but need a name in help
		if (arg.shortName.empty() && arg.longName.empty() && !arg.helpName.empty() && arg.helpName == name && arg.found)
			return true;
	}

	return false;
}

std::vector<std::string> CCmdArgs::getAdditionalArg(const std::string &name) const
{
	// process each argument
	for(uint i = 0; i < _Args.size(); ++i)
	{
		const TArg &arg = _Args[i];

		// they don't have any short or long name, but need a name in help
		if (arg.shortName.empty() && arg.longName.empty() && !arg.helpName.empty() && arg.helpName == name)
			return arg.values;
	}

	// return an empty vector
	return std::vector<std::string>();
}

bool CCmdArgs::parse(const std::string &args)
{
	std::vector<std::string> argv;

#ifdef NL_OS_WINDOWS
	wchar_t str[4096];
	uint len = GetModuleFileNameW(NULL, str, 4096);

	// first argument should be full path to executable
	if (len && len < 4096)
		argv.push_back(wideToUtf8(str));
#endif

	// convert string with arguments to array
	explodeArguments(args, argv);

	return parse(argv);
}

#ifdef NL_OS_WINDOWS
bool CCmdArgs::parseCommandLine()
{
	int argc = 0;
	LPWSTR *wargv = CommandLineToArgvW(GetCommandLineW(), &argc);
	if (wargv == NULL || argc < 1)
	{
		if (wargv != NULL)
			LocalFree(wargv);
		printf("Error: the command line of the process cannot be read: %s\n", formatErrorMessage(getLastError()).c_str());
		return false;
	}

	std::vector<std::string> argv;

	// the program is the executable with its full path, as parse(const std::string &) has it: the command line names it
	// as it was started, maybe without its path or its extension
	wchar_t str[4096];
	uint len = GetModuleFileNameW(NULL, str, 4096);
	if (len && len < 4096)
		argv.push_back(wideToUtf8(str));
	else
		argv.push_back(wideToUtf8(wargv[0]));

	for (int i = 1; i < argc; ++i)
		argv.push_back(wideToUtf8(wargv[i]));

	LocalFree(wargv);

	return parse(argv);
}
#endif

bool CCmdArgs::parse(int argc, char **argv)
{
	// convert C strings to STL strings
	std::vector<std::string> args;

	for(sint i = 0; i < argc; ++i)
	{
#ifdef NL_OS_MAC
		// get rid of -psn_* arguments under OS X
		if (strncmp(argv[i], "-psn_", 5) == 0) continue;
#endif

		args.push_back(argv[i]);
	}

	return parse(args);
}

bool CCmdArgs::parse(const std::vector<std::string> &argv)
{
	// no parameters
	if (argv.empty()) return false;

	// first argument is always the program name
	_ProgramName = CFile::getFilename(argv.front());
	_ProgramPath = CPath::makePathAbsolute(CPath::standardizePath(CFile::getPath(argv.front())), CPath::getCurrentPath(), true);

	// current path
	_StartupPath = CPath::standardizePath(CPath::getCurrentPath());

	// set process name for logs
	CLog::setProcessName(_ProgramName);

	// arguments count
	uint argc = argv.size();

	_UsageError = false;

	// process each argument
	for (uint i = 1; i < argc; i++)
	{
		std::string name = argv[i];
		const std::string given = argv[i];

#ifdef NL_OS_WINDOWS
		// support / and - under Windows, arguments should be at least 2 characters
		if (name.size() > 1 && (name[0] == '-' || name[0] == '/'))
#else
		if (name.size() > 1 && name[0] == '-')
#endif
		{
			// it's a long name if using --
			bool useLongName = name[0] == '-' && name[1] == '-';

			// extract argument name
			name = name.substr(useLongName ? 2:1);

			std::string value;
			// a value given with '=', even an empty one
			bool withEquals = false;

			if (useLongName)
			{
				// look if using = to define value
				std::string::size_type pos = name.find('=');

				if (pos != std::string::npos)
				{
					// value is second part, name the first one
					value = name.substr(pos+1);
					name = name.substr(0, pos);
					withEquals = true;
				}
			}
			else if (name.length() > 1)
			{
				value = name.substr(1);
				name = name.substr(0, 1);
			}

			bool found = false;

			// process each argument definition
			for(uint j = 0; j < _Args.size(); ++j)
			{
				TArg &arg = _Args[j];

				// only process arguments of the right type
				if ((useLongName && name != arg.longName) || (!useLongName && name != arg.shortName)) continue;

				// already get the only once argument
				if (arg.found && arg.onlyOnce)
				{
					// the last one is the only kept, so discard previous ones
					arg.values.clear();
				}

				// argument is found
				found = arg.found = true;

				// another argument is required
				if (!arg.helpName.empty())
				{
					// if the value hasn't be specified by =, and may be given without it
					if (value.empty() && !arg.valueOnlyWithEquals && i + 1 < argc)
					{
						// take next argument
						value = argv[++i];
					}

					// add argument value if not empty
					if (!value.empty())
					{
						arg.values.push_back(value);
					}
					else if (_Strict)
					{
						fprintf(stderr, "ERROR: the option '%s' is given without its value (%s --help lists what it takes)\n", given.c_str(), _ProgramName.c_str());
						_UsageError = true;
					}
				}
				else if (withEquals)
				{
					// a flag takes no value: one given to it with '=' is kept, so the program can refuse it rather than
					// read --flag=0 as the flag
					arg.values.push_back(value);
				}

				break;
			}

			if (!found)
			{
				if (_Strict)
				{
					fprintf(stderr, "ERROR: unknown option '%s' (%s --help lists what it takes)\n", given.c_str(), _ProgramName.c_str());
					_UsageError = true;
				}
				else
				{
					printf("Warning: Argument %s not recognized, skip it!\n", name.c_str());
				}
			}
		}
		else
		{
			bool taken = false;

			// process each argument definition
			for(uint j = 0, len = _Args.size(); j < len; ++j)
			{
				TArg &arg = _Args[j];

				// only process arguments that don't have a name
				if (!arg.shortName.empty() || !arg.longName.empty()) continue;

				// already get the only once argument
				if (arg.found && arg.onlyOnce) continue;

				arg.found = true;

				// in fact, if there are more than one required arguments, all arguments are added in first one to simplify
				arg.values.push_back(name);

				taken = true;
				break;
			}

			// an argument past those the program takes
			if (!taken && _Strict)
			{
				fprintf(stderr, "ERROR: unexpected argument '%s' (%s --help lists what it takes)\n", given.c_str(), _ProgramName.c_str());
				_UsageError = true;
			}
		}
	}

	// a command line refused, each fault said
	if (_UsageError)
		return false;

	// process version
	if (haveLongArg("version"))
	{
		displayVersion();
		return false;
	}

	// process help if requested or if required arguments are missing
	if (haveLongArg("help") || needAdditionalArg())
	{
		if (!haveLongArg("help") && _Strict)
		{
			for (uint j = 0; j < _Args.size(); ++j)
			{
				const TArg &arg = _Args[j];
				if (arg.shortName.empty() && arg.longName.empty() && !arg.helpName.empty() && arg.required && !arg.found)
					fprintf(stderr, "ERROR: the argument <%s> is missing (%s --help lists what it takes)\n", arg.helpName.c_str(), _ProgramName.c_str());
			}
			_UsageError = true;
		}
		displayHelp();
		return false;
	}

	return true;
}

void CCmdArgs::displayHelp()
{
	// display program name
	printf("Usage: %s ", _ProgramName.c_str());

	// display optional parameters
	for(uint i = 0; i < _Args.size(); ++i)
	{
		const TArg &arg = _Args[i];

		// only short argument is displayed
		if (!arg.shortName.empty())
		{
			printf("[-%s", arg.shortName.c_str());

			// a parameter is required
			if (!arg.helpName.empty())
			{
				printf("<%s>", arg.helpName.c_str());
			}

			printf("]");
		}
	}

	// display required arguments
	for(uint i = 0; i < _Args.size(); ++i)
	{
		const TArg &arg = _Args[i];

		// they don't have any short or long name, but need a name in help
		if (arg.shortName.empty() && arg.longName.empty() && !arg.helpName.empty())
		{
			printf(" %c%s", arg.required ? '<':'[', arg.helpName.c_str());

			// if support more than once argument
			if (!arg.onlyOnce) printf("...");

			printf("%c", arg.required ? '>':']');
		}
	}

	printf("\n");

	if (!_Description.empty())
	{
		printf("\n%s\n", _Description.c_str());
	}

	printf("\nWhere options are:\n");

	// display details on each argument
	for(uint i = 0; i < _Args.size(); ++i)
	{
		const TArg &arg = _Args[i];

		// not an optional argument
		if (arg.shortName.empty() && arg.longName.empty()) continue;

		// 2 spaces
		printf("  ");

		std::vector<std::string> syntaxes;

		// display short argument
		if (!arg.shortName.empty())
		{
			// and it's required argument
			if (!arg.helpName.empty())
			{
				syntaxes.push_back(toString("-%s <%s>", arg.shortName.c_str(), arg.helpName.c_str()));
			}
			else
			{
				syntaxes.push_back(toString("-%s", arg.shortName.c_str()));
			}
		}

		// display long argument
		if (!arg.longName.empty())
		{
			if (arg.valueOnlyWithEquals)
			{
				// the only syntax of an argument whose value is given with =, --arg=<value>
				syntaxes.push_back(toString("--%s=<%s>", arg.longName.c_str(), arg.helpName.c_str()));
			}
			else if (!arg.helpName.empty())
			{
				// display first syntax for long argument, --arg <value>
				syntaxes.push_back(toString("--%s <%s>", arg.longName.c_str(), arg.helpName.c_str()));
			}
			else
			{
				syntaxes.push_back(toString("--%s", arg.longName.c_str()));
			}
		}

		for(uint j = 0; j < syntaxes.size(); ++j)
		{
			if (j > 0)
			{
				printf("%s ", (j == syntaxes.size() - 1) ? " or":",");
			}

			printf("%s", syntaxes[j].c_str());
		}

		// display argument description
		if (!arg.helpDescription.empty())
		{
			printf(" : %s", arg.helpDescription.c_str());
		}

		printf("\n");
	}

	// process each argument
	for(uint i = 0; i < _Args.size(); ++i)
	{
		const TArg &arg = _Args[i];

		// only display required arguments
		if (arg.shortName.empty() && arg.longName.empty() && !arg.helpName.empty() && !arg.helpDescription.empty())
		{
			printf("  %s : %s\n", arg.helpName.c_str(), arg.helpDescription.c_str());
		}
	}
}

CUtf8Arguments::CUtf8Arguments(int &argc, char **&argv)
{
#ifdef NL_OS_WINDOWS
	int count = 0;
	LPWSTR *wargv = CommandLineToArgvW(GetCommandLineW(), &count);
	if (wargv == NULL || count < 1)
	{
		if (wargv != NULL)
			LocalFree(wargv);
		return;
	}
	std::vector<size_t> starts;
	for (int i = 0; i < count; ++i)
	{
		const std::string arg = wideToUtf8(wargv[i]);
		starts.push_back(m_Buffer.size());
		m_Buffer.insert(m_Buffer.end(), arg.begin(), arg.end());
		m_Buffer.push_back('\0');
	}
	LocalFree(wargv);
	for (size_t i = 0; i < starts.size(); ++i)
		m_Pointers.push_back(&m_Buffer[starts[i]]);
	m_Pointers.push_back(NULL);
	argc = (int)starts.size();
	argv = &m_Pointers[0];
#else
	nlunreferenced(argc);
	nlunreferenced(argv);
#endif
}

void CCmdArgs::displayVersion()
{
	// display a verbose version string
#ifdef BUILD_DATE
	printf("%s %s (built on %s)\n%s\n", _ProgramName.c_str(), _Version.c_str(), BUILD_DATE, COPYRIGHT);
#endif
}

}; // NAMESPACE NLMISC

