/**
 * \file tool_args.h
 * \brief The command line of the export tools: their exit codes, --help, an option a tool does not know, an option given
 * without its value, an argument past those a tool takes. Each tool keeps its own loop over its arguments and calls these
 * for what the loop does not take.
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

#ifndef PIPELINE_MAX_EXPORT_COMMON_TOOL_ARGS_H
#define PIPELINE_MAX_EXPORT_COMMON_TOOL_ARGS_H

#include <nel/misc/types_nl.h>

#include <string>

namespace TOOLARGS {

/// The exit codes of the export tools, which the scripts and the build pipeline read
enum TExitCode
{
	/// The run did its work
	ExitOk = 0,
	/// The run failed, or a part of it did (its error lines say which): the files of the other parts are written
	ExitError = 1,
	/// The command line is not one the tool takes (an option it does not know, an option without its value, an input or an
	/// output missing, an argument too many): nothing is read or written
	ExitUsage = 2,
	/// The file has nothing of the kind the tool exports: nothing is written
	ExitNothing = 3
};

/// The line of the usage text of a tool that says its exit codes; withNothing: the tool ends with ExitNothing for a file
/// that has nothing of its kind
const char *exitCodesHelp(bool withNothing);

/// --help or -h: the tool prints its usage text on the standard output and ends with ExitOk
bool isHelp(const std::string &arg);

/// An option of the command line: an argument that starts with "--", or -h
bool isOption(const std::string &arg);

/// An argument the loop of a tool did not take as one of its options. An option (isOption) is refused: a line on the
/// standard error says that the tool does not know it, or, when valueOptions holds it (the options of the tool that take
/// a value, NULL at the end), that it was given without its value (as the last argument); the tool ends with ExitUsage.
/// False for any other argument, which the tool takes as an input or an output
bool refused(const char *tool, const std::string &arg, const char *const *valueOptions);

/// An option the tool does not know (for a tool that takes every argument that starts with '-' for an option), said on a
/// line of the standard error; the tool ends with ExitUsage
void sayUnknown(const char *tool, const std::string &arg);

/// An argument past the inputs and outputs the tool takes, said on a line of the standard error; the tool ends with
/// ExitUsage
void sayUnexpected(const char *tool, const std::string &arg);

/// The arguments after the options of a tool that takes its options before its inputs and outputs (count of them): an
/// option among them, or one more than count, is said on a line of the standard error, and the call returns true: the tool
/// ends with ExitUsage
bool refusedAfterOptions(const char *tool, int argc, char **argv, int first, int count);

/// The path of an input file as a tool reads it, names its outputs and finds the graphics folder from it: on Windows, where
/// '\' and '/' both separate the folders of a path, with '/' alone (NLMISC::CPath::standardizePath), so that the name of
/// the file is the part after the last separator of either kind (NLMISC::CFile::getFilename takes a '\' for one only in a
/// path without '/'); elsewhere as given, '\' being a character of a name. The tool has made its NeL context.
std::string inputPath(const std::string &arg);

/// Is the name of a file, without its extension, one the ligo export takes (nel_ligo_export.ms): zonematerial-<material>-
/// <cell>, zonetransition-<a>-<b>-<number> or zonespecial-<name>
bool isLigoBrickName(const std::string &stem);

/// The error line of the ligo mode of a tool (--ligo) given a file whose name is no name of a brick: nothing of it is
/// exported (the ligo export script passes such a file over), and the run fails (exit code 1)
std::string notALigoBrick(const std::string &file);

} /* namespace TOOLARGS */

#endif /* PIPELINE_MAX_EXPORT_COMMON_TOOL_ARGS_H */

/* end of file */
