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

#ifndef NL_CMD_ARGS_H
#define NL_CMD_ARGS_H

//
// Includes
//
#include <string>
#include <vector>

#include "nel/misc/types_nl.h"
#include "nel/misc/sstring.h"

namespace NLMISC
{

class CCmdArgs
{
public:
	CCmdArgs();

	struct TArg
	{
		std::string shortName; // short argument. Eg: o for -o
		std::string longName; // long argument. Eg: output for --output

		std::string helpName; // name of argument in help. Eg: <output directory>
		std::string helpDescription; // description of argument in help. Eg: Specifies the directory where to write generated files
		bool onlyOnce; // only one argument of this type is used, if several are provided, only the last one is kept
		bool required; // at least one argument of this type must be provided
		bool valueOnlyWithEquals; // the value is only given with =, as --output=dir: the next argument is never taken for it

		bool found; // all values for this argument
		std::vector<std::string> values; // all values for this argument
	};

	typedef std::vector<TArg> TArgs;

	/// Add a TArg structure to arguments list.
	void addArg(const TArg &arg);

	/// Add an full argument to arguments list.
	/// shortName is "p" of the argument is -p
	/// longName is "print" of the argument is --print
	/// helpName is the name that will be displayed in help if it's a required argument
	/// helpDescription is the description of the argument that will be displayed in help
	/// onlyOnce can be set to false, if we allows to use this argument more than once
	void addArg(const std::string &shortName, const std::string &longName, const std::string &helpName, const std::string &helpDescription, bool onlyOnce = true);

	/// Add a long argument whose value is only given with =, as --print=value. The argument after it is never taken
	/// for the value: --print alone has none, and the arguments that follow keep their places (a login stays the login).
	void addLongArgWithEquals(const std::string &longName, const std::string &helpName, const std::string &helpDescription, bool onlyOnce = true);

	/// Add a additional argument to arguments list.
	/// helpName is the name that will be displayed in help if it's a required argument
	/// helpDescription is the description of the argument that will be displayed in help
	/// onlyOnce can be set to false, if we allows to use this argument more than once
	/// required can be set to false, if this argument is required
	void addAdditionalArg(const std::string &name, const std::string &helpDescription, bool onlyOnce = true, bool required = true);

	/// Parse the command line from main() parameters argc and argv and process default arguments.
	bool parse(int argc, char **argv);

	/// Parse the command line from a std::string and process default arguments.
	bool parse(const std::string &args);

	/// Parse the command linefrom a std::vector<std::string> and process default arguments.
	bool parse(const std::vector<std::string> &args);

#ifdef NL_OS_WINDOWS
	/// Parse the command line of the process as the system has it (GetCommandLineW), in UTF-8 and split as the C runtime
	/// splits argv, and process default arguments; the program is the full path of the executable. For WinMain, whose
	/// command line is in the code page of the system and has lost the characters that page does not have.
	bool parseCommandLine();
#endif

	/// Returns arguments of the program pass from the user to the program using parameters (ie: "myprog param1 param2")
	const TArgs& getArgs() const { return _Args; }

	/// Returns true if the argument if present in the command line (ie: haveArg("p") will return true if -p is in the command line)
	bool haveArg(const std::string &argName) const;

	/** Returns the parameters linked to an option
	 * getArg("p") will return toto if -ptoto is in the command line
	 * getArg("p") will return C:\Documents and Settings\toto.tmp if -p"C:\Documents and Settings\toto.tmp" is in the command line
	 */
	std::vector<std::string> getArg(const std::string &argName) const;

	/// return true if named long arg is present on the commandline
	/// eg haveLongArg("toto") returns true if "--toto" or "--toto=xxx" can be found on commandline
	bool haveLongArg(const std::string &argName) const;

	/// returns values associated with the given named argument
	/// both "--toto=xxx" and "--toto xxx" are acceptable, only "--toto=xxx" for an argument added by addLongArgWithEquals
	/// quotes round arguments are stripped
	/// a flag (an argument without a help name) has the value given to it with '=', even an empty one, so a program
	/// can refuse it: --flag=0 still counts as the flag for haveLongArg
	std::vector<std::string> getLongArg(const std::string &argName) const;

	/// return true if there are arguments that are required
	bool needAdditionalArg() const;

	/// return true if any additional args are present on the commandline
	bool haveAdditionalArg() const;

	/// return true if a specific additional arg is present on the commandline
	bool haveAdditionalArg(const std::string &name) const;

	/// Returns values of a specific additional arg
	std::vector<std::string> getAdditionalArg(const std::string &name) const;

	/// Display help of the program.
	void displayHelp();

	/// Display version of the program.
	void displayVersion();

	/// Returns program name or path passed as first parameter to parse() method
	std::string getProgramName() const { return _ProgramName; }
	std::string getProgramPath() const { return _ProgramPath; }
	std::string getStartupPath() const { return _StartupPath; }

	/// Set or get description to display in help
	void setDescription(const std::string &description) { _Description = description; }
	std::string getDescription() const { return _Description; }

	/// Set or get version to display in -v
	void setVersion(const std::string &version) { _Version = version; }
	std::string getVersion() const { return _Version; }

	/// Refuse what parse otherwise passes over: an option the program did not add (parse warns and skips it), an option
	/// given without the value it takes, an argument past those the program takes, and a required argument that is
	/// missing. Parse then says each on a line of the standard error and returns false, and usageError() is true. Off by
	/// default: a program that others start with arguments of their own (the client, by its launcher) goes on past them.
	void setStrict(bool strict) { _Strict = strict; }

	/// After parse returned false: true when it refused the command line (setStrict), false when it showed the help or the
	/// version, which were asked for.
	bool usageError() const { return _UsageError; }

protected:
	// clang-format off
	std::string		_ProgramName;	// filename of the program
	std::string		_ProgramPath;	// full path of the program
	std::string		_StartupPath;	// initial startup path
	std::string		_Description;	// description of the program
	std::string		_Version;		// version of the program

	/// Array of arguments pass from the command line
	TArgs			_Args;

	/// See setStrict and usageError
	bool			_Strict;
	bool			_UsageError;
	// clang-format on
}; // class CCmdArgs

/**
 * The arguments of main() in UTF-8, whatever the code page of the system. On Windows main() gets them in that code page, which
 * loses every character it does not have (a path in a folder named in another script); NeL's file functions take UTF-8. Made
 * first thing in main(int argc, char **argv) with argc and argv, it points them to the arguments as the system has them
 * (GetCommandLineW, split as the C runtime splits argv), in UTF-8, for as long as it lives. Elsewhere the arguments are the
 * bytes the program was given, UTF-8 in practice, and it changes nothing. When the command line of the process cannot be read,
 * argc and argv stay as they were.
 */
class CUtf8Arguments
{
public:
	CUtf8Arguments(int &argc, char **&argv);

private:
	/// Every argument and its terminating null, one after the other, and where each starts
	std::vector<char> m_Buffer;
	std::vector<char *> m_Pointers;

	CUtf8Arguments(const CUtf8Arguments &);
	CUtf8Arguments &operator=(const CUtf8Arguments &);
}; // class CUtf8Arguments

}; // NAMESPACE NLMISC

#endif // NL_CMD_ARGS_H

