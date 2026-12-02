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

#include "driver_probe.h"

#include "localization.h"
#include "startup.h"

#include "nel/misc/algo.h"
#include "nel/misc/app_context.h"
#include "nel/misc/common.h"
#include "nel/misc/debug.h"
#include "nel/misc/displayer.h"
#include "nel/misc/dynloadlib.h"
#include "nel/misc/path.h"
#include "nel/misc/report.h"
#include "nel/misc/time_nl.h"
#include "nel/3d/driver.h"
#include "nel/3d/dru.h"
#include "nel/sound/driver/sound_driver.h"

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifdef NL_OS_WINDOWS
#ifndef NL_COMP_MINGW
#define NOMINMAX
#endif
#include <windows.h>
#ifndef NL_COMP_MINGW
#include <eh.h>
#endif
#else
#include <csignal>
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#include <sys/resource.h>
#include <sys/types.h>
#include <sys/wait.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif
#endif

using namespace NLMISC;

namespace CLIENT_CONFIG {

const char *const DriverProbeArg = "probe-driver";

const uint CDriverProbes::DefaultTimeout = 60 * 1000;

namespace {

const char *const s_HeaderLine = "ryzom_driver_probe";
const uint s_Format = 1;
const char *const s_LogLine = "log";
const char *const s_ModeLine = "mode";
const char *const s_ModesLine = "modes";
const char *const s_NotCheckedLine = "not_checked";
const char *const s_LibraryLine = "library";
const char *const s_LibraryLoads = "loads";
const char *const s_LibraryDoesNotLoad = "does_not_load";

/// Before the name of a sound driver, in the name a driver is probed by
const char *const s_SoundPrefix = "sound:";

/// How many of the last lines of the log of a probe are kept
const size_t s_MaxLastLines = 12;

/// How many video modes are read of a probe
const size_t s_MaxVideoModes = 4096;

/// The size of the display the driver is asked for: a window that is never shown
const uint16 s_ProbeWidth = 640;
const uint16 s_ProbeHeight = 480;

/// What is read of the output of a probe at a time, so that a program that writes without end does not keep the
/// tool from anything else; and how long a line of it may be: the rest of a longer one is left out
const size_t s_MaxReadAtOnce = 64 * 1024;
const size_t s_MaxLineLength = 64 * 1024;

/// How long a program the tool is done with is looked after until it is gone, in milliseconds: then it is ended,
/// and after as long again it is left to the system
const TTime s_LeaveTime = 10 * 1000;

#if !FINAL_VERSION
/// For the tests of the tools, in a build that is not final: "OpenGL3:hang" has the program that probes that driver
/// do something else than probing it (hang: it never ends; crash: it crashes; exit: it ends without a report;
/// refuse: the driver is set so that it refuses its display, where it has the diagnostics for that; slow: it waits
/// some seconds before it creates the driver), several are separated by commas. And how long a probe may take, in
/// milliseconds.
const char *const s_FaultVariable = "RYZOM_CONFIGURATION_PROBE_FAULT";
const char *const s_TimeoutVariable = "RYZOM_CONFIGURATION_PROBE_TIMEOUT";
const uint s_SlowFaultTime = 4000;
#endif

/// Writes to the standard output of the program as the system has it: a program without a console has it too when
/// it was started with one. Nothing is kept back: what is written is with the tool when this returns.
void writeOutput(const std::string &text)
{
	const char *data = text.c_str();
	size_t left = text.size();
#ifdef NL_OS_WINDOWS
	HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
	if (output == nullptr || output == INVALID_HANDLE_VALUE)
		return;
	while (left > 0)
	{
		DWORD written = 0;
		if (!WriteFile(output, data, (DWORD)left, &written, nullptr) || written == 0)
			return;
		data += written;
		left -= written;
	}
#else
	while (left > 0)
	{
		ssize_t written = write(STDOUT_FILENO, data, left);
		if (written < 0 && errno == EINTR)
			continue;
		if (written <= 0)
			return;
		data += written;
		left -= (size_t)written;
	}
#endif
}

/// What the driver logs goes to the standard output as it comes, so that the tool has the last of it when the
/// program does not get to its end
class CProbeLogDisplayer : public IDisplayer
{
public:
	CProbeLogDisplayer()
	    : IDisplayer("DRIVER_PROBE")
	{
	}

	/// What the system said of the last library that did not load, empty when every one did
	const std::string &getLoadError() const { return m_LoadError; }

protected:
	virtual void doDisplay(const CLog::TDisplayInfo &args, const char *message) NL_OVERRIDE
	{
		const char *type;
		// clang-format off
		switch (args.LogType)
		{
		case CLog::LOG_INFO:    type = "INF"; break;
		case CLog::LOG_WARNING: type = "WRN"; break;
		case CLog::LOG_ERROR:   type = "ERR"; break;
		case CLog::LOG_ASSERT:  type = "AST"; break;
		default: return;
		}
		// clang-format on
		std::string text = NL3D::CDriverReport::trimLineEnd(message ? message : "");
		writeOutput(std::string(s_LogLine) + "\t" + type + "\t" + NL3D::CDriverReport::escapeField(text) + "\n");

		// The warning of the loader of NeL that has the words of the system for a library that does not load
		// (dynloadlib.cpp)
#ifdef NL_OS_WINDOWS
		static const char *const s_LoaderWarning = "Load library '";
#else
		static const char *const s_LoaderWarning = "Loading library ";
#endif
		static const char *const s_Failed = " failed: ";
		if (args.LogType == CLog::LOG_WARNING && text.compare(0, strlen(s_LoaderWarning), s_LoaderWarning) == 0)
		{
			std::string::size_type pos = text.find(s_Failed);
			if (pos != std::string::npos)
				m_LoadError = text.substr(pos + strlen(s_Failed));
		}
	}

private:
	std::string m_LoadError;
};

#ifndef NL_STATIC
/// The file of the library of a driver, where NeL loads it from; empty when it is nowhere
std::string findDriverLibrary(TDriver3D driver)
{
	const char *name = nullptr;
	// clang-format off
	switch (driver)
	{
	case Driver3DOpenGL:    name = NL3D_GL_DLL_NAME; break;
	case Driver3DOpenGL3:   name = NL3D_GL3_DLL_NAME; break;
	case Driver3DOpenGLES3: name = NL3D_GLES3_DLL_NAME; break;
#ifdef NL_OS_WINDOWS
	case Driver3DDirect3D:  name = NL3D_D3D_DLL_NAME; break;
#endif
	default: break;
	}
	// clang-format on
	if (name == nullptr)
		return std::string();
#if defined(NL_OS_UNIX) && defined(NL_DRIVER_PREFIX)
	CLibrary::addLibPath(NL_DRIVER_PREFIX);
#endif
	return CLibrary::findLibraryFile(name, true, true);
}
#endif

/// Nothing of the program shows, whatever happens to it: no window of the report tool, no box of the system for a
/// crash or a missing library, no message of abort(). And a crash leaves nothing behind: no report of the system
/// with a window, no core file.
void quietProcess()
{
	setReportToolEnabled(false);
#ifdef NL_OS_WINDOWS
	SetErrorMode(SetErrorMode(0) | SEM_NOGPFAULTERRORBOX | SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
#ifndef NL_COMP_MINGW
	_set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
	// the error reporting of the system without its window, where the system has the function for it
	// (WerSetFlags, with WER_FAULT_REPORTING_NO_UI)
	typedef HRESULT(WINAPI * TWerSetFlags)(DWORD);
	const DWORD faultReportingNoUi = 0x20;
	HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
	TWerSetFlags werSetFlags = nullptr;
	if (kernel)
		werSetFlags = (TWerSetFlags)GetProcAddress(kernel, "WerSetFlags");
	if (werSetFlags)
		werSetFlags(faultReportingNoUi);
#else
	// A limit of 1 for the core file: none is written, and the system does not hand the crash to a program that
	// collects them either, which it does at a limit of 0. The limit can't go above the one the program was given:
	// where that is 0 already, the program is marked as one that is not dumped, which keeps those programs out too.
	struct rlimit noCore;
	if (getrlimit(RLIMIT_CORE, &noCore) != 0)
		noCore.rlim_max = 0;
	noCore.rlim_cur = noCore.rlim_max < 1 ? noCore.rlim_max : 1;
	setrlimit(RLIMIT_CORE, &noCore);
#ifdef __linux__
	if (noCore.rlim_cur == 0)
		prctl(PR_SET_DUMPABLE, 0);
#endif
#endif
}

/// Writes lines to the standard output one by one: a line is written whole, so that no other writer of the program
/// comes into the middle of it
void writeLines(const std::string &text)
{
	std::string::size_type start = 0;
	while (start < text.size())
	{
		std::string::size_type end = text.find('\n', start);
		if (end == std::string::npos)
			end = text.size() - 1;
		writeOutput(text.substr(start, end + 1 - start));
		start = end + 1;
	}
}

/// Ends the program that probes at once, with nothing of it torn down: all it has to tell is written by now, and
/// what a driver and the libraries do when a program ends in the usual way (the release of the display, which sets
/// the colours of the monitor again; the destructors) can only crash or hang after a good report
void quitProbe(int exitCode)
{
#ifdef NL_OS_WINDOWS
	TerminateProcess(GetCurrentProcess(), (UINT)exitCode);
#endif
	_exit(exitCode);
}

#if !FINAL_VERSION
/// The fault a test asks of the probe of a driver, empty when none
std::string getProbeFault(const std::string &driver)
{
	const char *value = getenv(s_FaultVariable);
	if (value == nullptr)
		return std::string();
	std::vector<std::string> faults;
	explode(std::string(value), std::string(","), faults, true);
	for (size_t i = 0; i < faults.size(); ++i)
	{
		std::string::size_type colon = faults[i].find(':');
		if (colon != std::string::npos && nlstricmp(faults[i].substr(0, colon), driver) == 0)
			return faults[i].substr(colon + 1);
	}
	return std::string();
}
#endif

/// The video modes the tools offer of those the driver tells, each on a line, and the line that tells that they are
/// all there
void writeVideoModes(NL3D::IDriver *driver)
{
	std::vector<NL3D::GfxMode> driverModes;
	if (!driver->getModes(driverModes) && driverModes.empty())
		nlwarning("The driver does not tell its video modes");
	std::vector<CVideoMode> modes;
	buildVideoModes(driverModes, modes);
	std::string text;
	uint count = 0;
	for (size_t i = 0; i < modes.size() && count < s_MaxVideoModes; ++i)
	{
		if (modes[i].isAuto())
			continue;
		text += toString("%s\t%u\t%u\t%u\n", s_ModeLine, modes[i].Width, modes[i].Height, modes[i].Frequency);
		++count;
	}
	text += toString("%s\t%u\n", s_ModesLine, count);
	writeLines(text);
}

#ifdef NL_OS_WINDOWS
/// The text of an error of the system, without the line break the system ends it with
std::string systemErrorText(uint error)
{
	return NL3D::CDriverReport::trimLineEnd(formatErrorMessage(error));
}
#endif

/// Why a library that is there does not load, for the reason of a result: where it is, and what the system said
std::string describeLoadFailure(const std::string &library, const std::string &systemError)
{
	std::string error = systemError;
	// (the system leaves the place of the name of the file open in some of its texts)
	strFindReplace(error, "%1", CFile::getFilename(library));
	// What the system says of a file that is found is said of a library that file needs: one that is missing, or
	// one that is there and lacks a function, which is another version than the one this was built with
	static const char *const s_Missing = " (a library it needs is missing)";
	static const char *const s_OtherVersion = " (a library it needs lacks a function: it is another version than the one this driver was built with)";
#ifdef NL_OS_WINDOWS
	if (systemError == systemErrorText(ERROR_MOD_NOT_FOUND))
		error += s_Missing;
	else if (systemError == systemErrorText(ERROR_PROC_NOT_FOUND))
		error += s_OtherVersion;
#else
	// (the loader names the file it could not open first: another one than the library itself)
	if (systemError.find("cannot open shared object file") != std::string::npos && systemError.compare(0, library.size(), library) != 0)
		error += s_Missing;
	else if (systemError.find("undefined symbol") != std::string::npos || (systemError.find("version `") != std::string::npos && systemError.find("not found") != std::string::npos))
		error += s_OtherVersion;
#endif
	return "The library of the driver is found at '" + library + "', and does not load: " + error;
}

/// The whole of the probe of a sound driver: its library is loaded, and no more. Tells the line of the result.
std::string probeSoundLibrary(const std::string &name, const CProbeLogDisplayer &logDisplayer)
{
#ifdef NL_STATIC
	// the drivers are part of the program
	(void)name;
	(void)logDisplayer;
	return toString("%s\t%s\n", s_LibraryLine, s_LibraryLoads);
#else
	NLSOUND::ISoundDriver::TDriver type = NLSOUND::ISoundDriver::DriverAuto;
	// clang-format off
	switch (getSoundDriverFromConfig(name))
	{
	case SoundDriverOpenAL:      type = NLSOUND::ISoundDriver::DriverOpenAl; break;
	case SoundDriverXAudio2:     type = NLSOUND::ISoundDriver::DriverXAudio2; break;
	case SoundDriverDirectSound: type = NLSOUND::ISoundDriver::DriverDSound; break;
	case SoundDriverFMod:        type = NLSOUND::ISoundDriver::DriverFMod; break;
	default: break;
	}
	// clang-format on
	std::string fileName = type != NLSOUND::ISoundDriver::DriverAuto ? NLSOUND::ISoundDriver::getDriverFileName(type) : std::string();
	std::string failure;
	if (fileName.empty())
	{
		failure = "'" + name + "' is not a sound driver of the game on this system";
	}
	else
	{
		// as ISoundDriver::createDriver loads it; nothing of the driver is asked for
#if defined(NL_OS_UNIX) && defined(NL_DRIVER_PREFIX)
		CLibrary::addLibPath(NL_DRIVER_PREFIX);
#endif
		std::string library = CLibrary::findLibraryFile(fileName, true, true);
		CLibrary driverLibrary;
		if (driverLibrary.loadLibrary(fileName, true, true, false))
			return toString("%s\t%s\n", s_LibraryLine, s_LibraryLoads);
		if (library.empty())
			failure = "The library of the driver is not found";
		else
			failure = describeLoadFailure(library, logDisplayer.getLoadError().empty() ? std::string("the system does not say why") : logDisplayer.getLoadError());
	}
	return toString("%s\t%s\t%s\n", s_LibraryLine, s_LibraryDoesNotLoad, NL3D::CDriverReport::escapeField(failure).c_str());
#endif
}

void addLastLine(CDriverProbeResult &result, const std::string &line)
{
	if (line.empty())
		return;
	if (result.LastLines.size() == s_MaxLastLines)
		result.LastLines.erase(result.LastLines.begin());
	result.LastLines.push_back(line);
}

/// What an exit code means, empty for one that tells nothing more
const char *describeExitCode(uint32 exitCode)
{
	// clang-format off
	switch (exitCode)
	{
	case 3:          return "the program ended itself on an error it could not go on from";
	case 127:        return "the program of the tool was not found, or could not be run";
	case 0x80000003: return "a check of the program did not hold, and stopped it";
	case 0xC0000005: return "access violation: the driver crashed";
	case 0xC000001D: return "illegal instruction: the driver crashed";
	case 0xC00000FD: return "stack overflow: the driver crashed";
	case 0xC0000094: return "division by zero: the driver crashed";
	case 0xC0000409: return "the program ended itself on an error it could not go on from";
	case 0xC0000135: return "a library the program needs was not found";
	case 0xC0000142: return "a library the program needs did not start";
	default: return "";
	}
	// clang-format on
}

/// What a signal that ended a program means, empty for another one
const char *describeSignal(uint32 signalNumber)
{
#ifndef NL_OS_WINDOWS
	// clang-format off
	switch ((int)signalNumber)
	{
	case SIGSEGV: return "segmentation fault: the driver crashed";
	case SIGBUS:  return "bus error: the driver crashed";
	case SIGILL:  return "illegal instruction: the driver crashed";
	case SIGFPE:  return "arithmetic error: the driver crashed";
	case SIGABRT: return "the program ended itself on an error it could not go on from";
	default: return "";
	}
	// clang-format on
#else
	(void)signalNumber;
	return "";
#endif
}

/// Tells if a result is the one of a sound driver, whose library is loaded, not one of a 3D driver
bool isSoundProbe(const CDriverProbeResult &result)
{
	return result.Driver.compare(0, strlen(s_SoundPrefix), s_SoundPrefix) == 0;
}

/// The driver of a result for the log: "3D driver OpenGL3", "sound driver XAudio2"
std::string describeDriver(const CDriverProbeResult &result)
{
	if (isSoundProbe(result))
		return "sound driver " + result.Driver.substr(strlen(s_SoundPrefix));
	return "3D driver " + result.Driver;
}

/// How the program that probes ended, for the reason of a result: "with the exit code 7 (0x00000007)", "by the
/// signal 11", each with what it means
std::string describeEnd(bool exited, uint32 exitCode)
{
	if (exited)
	{
		const char *meaning = describeExitCode(exitCode);
		return toString("with the exit code %u (0x%08X)%s%s", exitCode, exitCode, meaning[0] ? ": " : "", meaning);
	}
	const char *meaning = describeSignal(exitCode);
	return toString("by the signal %u%s%s", exitCode, meaning[0] ? ": " : "", meaning);
}

/// A time in milliseconds as seconds: "60 seconds", "1 second", "1.5 seconds"
std::string describeSeconds(uint milliseconds)
{
	if (milliseconds == 1000)
		return "1 second";
	if (milliseconds % 1000 == 0)
		return toString("%u seconds", milliseconds / 1000);
	return toString("%.1f seconds", (double)milliseconds / 1000.0);
}

/// What the lines of a section of the text of a report are indented by, and those of a reason
const size_t s_LineIndent = 2;
const size_t s_ReasonIndent = 6;

/// The columns a text in UTF-8 takes where the characters of the Latin script take one each: two for the wide
/// characters of East Asia
size_t countColumns(const std::string &text)
{
	size_t columns = 0;
	size_t i = 0;
	while (i < text.size())
	{
		// the character, and the bytes it has
		uint32 c = (uint8)text[i];
		size_t bytes = 1;
		if (c >= 0xF0)
		{
			c &= 0x07;
			bytes = 4;
		}
		else if (c >= 0xE0)
		{
			c &= 0x0F;
			bytes = 3;
		}
		else if (c >= 0xC0)
		{
			c &= 0x1F;
			bytes = 2;
		}
		for (size_t b = 1; b < bytes && i + b < text.size(); ++b)
			c = (c << 6) | ((uint8)text[i + b] & 0x3F);
		i += bytes;

		const bool wide = (c >= 0x1100 && c <= 0x115F) || (c >= 0x2E80 && c <= 0xA4CF) || (c >= 0xAC00 && c <= 0xD7A3) || (c >= 0xF900 && c <= 0xFAFF)
		    || (c >= 0xFE30 && c <= 0xFE4F) || (c >= 0xFF00 && c <= 0xFF60) || (c >= 0xFFE0 && c <= 0xFFE6) || (c >= 0x1F300 && c <= 0x1FAFF) || (c >= 0x20000 && c <= 0x3FFFD);
		columns += wide ? 2 : 1;
	}
	return columns;
}

/// Cuts a word that is longer than a line can be into pieces that are not: the first one of at most firstColumns
/// columns, the others of at most columns. A piece ends after the last separator of a path it can have, else where
/// it is full. For the path of a file, which has no spaces to break at.
void cutLongWord(const std::string &word, size_t firstColumns, size_t columns, std::vector<std::string> &pieces)
{
	size_t start = 0;
	size_t room = firstColumns;
	while (start < word.size())
	{
		// as many characters as the piece can have, and the place after the last separator among them
		size_t end = start;
		size_t afterSeparator = 0;
		size_t taken = 0;
		while (end < word.size())
		{
			size_t next = end + 1;
			while (next < word.size() && ((uint8)word[next] & 0xC0) == 0x80)
				++next;
			const size_t width = countColumns(word.substr(end, next - end));
			if (taken + width > room && end > start)
				break;
			const bool separator = word[end] == '\\' || word[end] == '/';
			end = next;
			taken += width;
			if (separator)
				afterSeparator = end;
		}
		if (end < word.size() && afterSeparator > start)
			end = afterSeparator;
		pieces.push_back(word.substr(start, end - start));
		start = end;
		room = columns;
	}
}

/// Adds a text to the text of a report, each of its lines broken between words into lines of at most
/// DriverReportLineLength columns, which start after indent spaces and continue after continuationIndent. A word
/// that is longer than a line is cut (cutLongWord), from the room that is left on the line it comes on where that is
/// worth it, so that no box has to break a line of the text again.
void addReportLines(std::string &text, const std::string &added, size_t indent, size_t continuationIndent)
{
	// the room of a line that a piece of a word is not put in: it starts a line of its own
	const size_t smallRoom = 16;

	std::vector<std::string> paragraphs;
	explode(added, std::string("\n"), paragraphs, true);
	for (size_t p = 0; p < paragraphs.size(); ++p)
	{
		std::vector<std::string> words;
		explode(paragraphs[p], std::string(" "), words, true);
		std::string line(indent, ' ');
		size_t length = indent;
		bool empty = true;
		for (size_t w = 0; w < words.size(); ++w)
		{
			const size_t wordLength = countColumns(words[w]);
			const size_t used = length + (empty ? 0 : 1);
			size_t room = used < DriverReportLineLength ? DriverReportLineLength - used : 0;
			if (wordLength > room && !empty && (wordLength <= DriverReportLineLength - continuationIndent || room < smallRoom))
			{
				// on the next line: the word fits a line, or this one has too little left for a piece of it
				text += line + "\n";
				line.assign(continuationIndent, ' ');
				length = continuationIndent;
				empty = true;
				room = DriverReportLineLength - continuationIndent;
			}
			if (wordLength <= room)
			{
				if (!empty)
				{
					line += ' ';
					++length;
				}
				line += words[w];
				length += wordLength;
				empty = false;
				continue;
			}

			// a word that no line holds: in pieces, the first one in the room of this line
			std::vector<std::string> pieces;
			cutLongWord(words[w], room, DriverReportLineLength - continuationIndent, pieces);
			for (size_t i = 0; i < pieces.size(); ++i)
			{
				if (i > 0)
				{
					text += line + "\n";
					line.assign(continuationIndent, ' ');
					length = continuationIndent;
					empty = true;
				}
				if (!empty)
				{
					line += ' ';
					++length;
				}
				line += pieces[i];
				length += countColumns(pieces[i]);
				empty = false;
			}
		}
		if (!empty)
			text += line + "\n";
	}
}

/// One line of the report in its text: "label: value", and the reason under it
void addReportEntry(std::string &text, const NL3D::CDriverReportEntry &entry)
{
	addReportLines(text, entry.Label + ": " + entry.Value, s_LineIndent, s_ReasonIndent);
	addReportLines(text, entry.Reason, s_ReasonIndent, s_ReasonIndent);
}

/// The text without the line breaks at its end
void trimLineBreaks(std::string &text)
{
	while (!text.empty() && text[text.size() - 1] == '\n')
		text.resize(text.size() - 1);
}

} /* anonymous namespace */

bool findDriverProbeArg(const std::vector<std::string> &arguments, std::string &driver)
{
	const std::string option = std::string("--") + DriverProbeArg;
	for (size_t i = 1; i < arguments.size(); ++i)
	{
		if (arguments[i] == option)
		{
			driver = i + 1 < arguments.size() ? arguments[i + 1] : std::string();
			return true;
		}
		if (arguments[i].compare(0, option.size() + 1, option + "=") == 0)
		{
			driver = arguments[i].substr(option.size() + 1);
			return true;
		}
	}
	return false;
}

int runDriverProbe(const std::string &driverName)
{
	quietProcess();

	// What something else of the program writes to its outputs is there at once, each piece whole: it does not come
	// later, in the middle of a line of the probe
	setvbuf(stdout, nullptr, _IONBF, 0);
	setvbuf(stderr, nullptr, _IONBF, 0);

	CApplicationContext applicationContext;
	// no log file
	createDebug(nullptr, false);
	addDriverLibraryPaths();

	// What the driver logs goes to the standard output in the lines of the probe, not as the log writes it there.
	// A fatal error writes no report file and asks nobody: it ends the program, and the tool is told by the exit
	// code.
	CLog *logs[5] = { DebugLog, InfoLog, WarningLog, ErrorLog, AssertLog };
	CProbeLogDisplayer logDisplayer;
	for (uint i = 0; i < 5; ++i)
	{
		logs[i]->removeDisplayer("DEFAULT_SD");
		logs[i]->removeDisplayer("DEFAULT_MBD");
		logs[i]->addDisplayer(&logDisplayer);
	}
	INelContext::getInstance().setAbortAfterError(true);
	// Nor does a crash: the handlers of NeL, which write a report file, are taken out again, and the program ends
	// as the system ends one that crashes
#ifdef NL_OS_WINDOWS
#ifndef NL_COMP_MINGW
	_set_se_translator(nullptr);
#endif
#else
	const int crashSignals[] = { SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT };
	for (size_t i = 0; i < sizeof(crashSignals) / sizeof(crashSignals[0]); ++i)
		signal(crashSignals[i], SIG_DFL);
#endif

	writeOutput(toString("%s\t%u\t%s\n", s_HeaderLine, s_Format, NL3D::CDriverReport::escapeField(driverName).c_str()));

	if (driverName.compare(0, strlen(s_SoundPrefix), s_SoundPrefix) == 0)
	{
		// a sound driver: whether its library loads
		std::string result = probeSoundLibrary(driverName.substr(strlen(s_SoundPrefix)), logDisplayer);
		for (uint i = 0; i < 5; ++i)
			logs[i]->removeDisplayer(&logDisplayer);
		writeOutput(result);
		writeOutput(std::string(NL3D::CDriverReport::getEndLine()) + "\n");
		quitProbe(0);
	}

	NL3D::CDriverReport report;
	TDriver3D driverId = getDriver3DFromConfig(driverName);
	uint32 diagnostics = 0;
#if !FINAL_VERSION
	std::string fault = getProbeFault(driverName);
	if (fault == "hang")
	{
		nlinfo("The probe hangs, as the test asks (%s)", s_FaultVariable);
		for (;;)
			nlSleep(1000);
	}
	else if (fault == "crash")
	{
		nlinfo("The probe crashes, as the test asks (%s)", s_FaultVariable);
		volatile int *nowhere = nullptr;
		*nowhere = 1;
	}
	else if (fault == "exit")
	{
		nlinfo("The probe ends without a report, as the test asks (%s)", s_FaultVariable);
		quitProbe(7);
	}
	else if (fault == "refuse")
	{
		// a context that has nothing to draw with (the diagnostics of the OpenGL 3 driver)
		diagnostics = NL3D::IDriver::DiagnosticNoSeparablePrograms | NL3D::IDriver::DiagnosticFailCombinedVertexProgram;
	}
	else if (fault == "slow")
	{
		nlinfo("The probe waits before it creates the driver, as the test asks (%s)", s_FaultVariable);
		nlSleep(s_SlowFaultTime);
	}
#endif

	NL3D::IDriver *driver = nullptr;
	std::string failure;
	if (driverId == Driver3DOther || driverId == Driver3DAuto)
	{
		failure = "'" + driverName + "' is not a 3D driver of the game";
	}
	else
	{
		try
		{
			// clang-format off
			switch (driverId)
			{
			case Driver3DOpenGL:    driver = NL3D::CDRU::createGlDriver(); break;
			case Driver3DOpenGL3:   driver = NL3D::CDRU::createGl3Driver(); break;
			case Driver3DOpenGLES3: driver = NL3D::CDRU::createGlEs3Driver(); break;
#ifdef NL_OS_WINDOWS
			case Driver3DDirect3D:  driver = NL3D::CDRU::createD3DDriver(); break;
#endif
			default: break;
			}
			// clang-format on
			if (driver == nullptr)
				failure = "The driver is not part of this build of the game, or of this system";
		}
		catch (const Exception &e)
		{
			failure = std::string("The driver cannot be created: ") + e.what();
#ifndef NL_STATIC
			// A library that is there and does not load (it needs a library the system does not have, or is built
			// for another processor): where it is, and what the system says of it
			std::string library = findDriverLibrary(driverId);
			if (!library.empty() && !logDisplayer.getLoadError().empty())
				failure = describeLoadFailure(library, logDisplayer.getLoadError());
#endif
		}
	}

	if (driver != nullptr)
	{
		std::string thrown;
		bool displayed = false;
		try
		{
			driver->setDiagnostics(diagnostics);
			// The window of the driver is never shown, and never activated. The driver is asked for a window of its
			// own, not shown: what the tests of the drivers do with a window of theirs.
			driver->setWindowActivation(false);
			if (!driver->init())
				nlwarning("The driver does not reach the window system (init)");

			// The video modes first: the tool has them while the display starts, which may take long
			writeVideoModes(driver);

#ifndef NL_OS_MAC
			NL3D::GfxMode mode(s_ProbeWidth, s_ProbeHeight, 32, true);
			displayed = driver->setDisplay(EmptyWindow, mode, false, false);
#endif
		}
		catch (const Exception &e)
		{
			thrown = e.what();
		}

#ifdef NL_OS_MAC
		// The OpenGL drivers put their window in front when they create it on macOS, also when they are asked not
		// to show it: the display is not started here, where nothing may show
		(void)displayed;
		if (!thrown.empty())
			nlwarning("%s", thrown.c_str());
		writeOutput(toString("%s\t%s\n%s\n", s_NotCheckedLine, "on macOS a driver shows its window when it creates it, and a check may show nothing",
		    NL3D::CDriverReport::getEndLine()));
		quitProbe(0);
#endif

		driver->getDriverReport(report);
		if (displayed != (report.DisplayState == NL3D::CDriverReport::DisplayStarted))
			nlwarning("The driver %s that its display is set, and its report has the display as '%s'", displayed ? "tells" : "does not tell",
			    NL3D::CDriverReport::getDisplayStateName(report.DisplayState));
		if (report.DisplayState != NL3D::CDriverReport::DisplayStarted)
		{
			// the driver said why in its warnings, which the report has; what it threw is the same text or more
			report.DisplayState = NL3D::CDriverReport::DisplayRefused;
			if (!thrown.empty() && report.DisplayFailure.find(thrown) == std::string::npos)
				report.DisplayFailure += (report.DisplayFailure.empty() ? "" : "\n") + thrown;
		}
	}

	if (!failure.empty())
	{
		report.DisplayState = NL3D::CDriverReport::DisplayRefused;
		report.DisplayFailure = failure;
	}

	// The report, whose last line tells the tool that all is written. Nothing of the log comes into it any more.
	// Nothing is released: the display goes with the program (see quitProbe).
	for (uint i = 0; i < 5; ++i)
		logs[i]->removeDisplayer(&logDisplayer);
	writeLines(report.toText());
	quitProbe(0);
	return 0;
}

void readDriverProbeLine(CDriverProbeResult &result, const std::string &text)
{
	// what the program writes after its last line is not looked at
	if (result.Complete)
		return;
	std::string line = NL3D::CDriverReport::trimLineEnd(text);
	if (line.empty())
		return;

	std::vector<std::string> fields;
	explode(line, std::string("\t"), fields, false);
	if (fields[0] == s_HeaderLine)
	{
		// a program of another version of the tool, or one that answers for another driver, is not read
		std::string driver = fields.size() > 2 ? NL3D::CDriverReport::unescapeField(fields[2]) : std::string();
		if (fields.size() < 2 || fields[1] != toString("%u", s_Format))
			result.ProtocolError = toString("the program that checks the driver writes the format '%s', and this tool reads the format %u",
			    fields.size() > 1 ? fields[1].c_str() : "", s_Format);
		else if (!result.Driver.empty() && nlstricmp(driver, result.Driver) != 0)
			result.ProtocolError = "the program that checks the driver answers for the driver '" + driver + "'";
		result.Answered = true;
		return;
	}
	if (!result.Answered)
	{
		// what a program writes that did not say it is a probe is not read as the lines of one
		addLastLine(result, line);
		return;
	}
	if (!result.ProtocolError.empty())
		return;
	if (line == NL3D::CDriverReport::getEndLine())
	{
		result.Complete = true;
		return;
	}
	if (fields[0] == s_LogLine && fields.size() >= 3)
	{
		// the warnings and the errors with their kind, as they are what tells why
		std::string logText = NL3D::CDriverReport::unescapeField(fields[2]);
		if (fields[1] != "INF")
			logText = fields[1] + " " + logText;
		addLastLine(result, logText);
		return;
	}
	if (fields[0] == s_ModeLine)
	{
		uint32 width = 0, height = 0, frequency = 0;
		if (!result.HasVideoModes && result.PendingVideoModes.size() < s_MaxVideoModes && fields.size() >= 4
		    && fromString(fields[1], width) && fromString(fields[2], height) && fromString(fields[3], frequency) && width > 0 && height > 0)
			result.PendingVideoModes.push_back(CVideoMode(width, height, frequency));
		return;
	}
	if (fields[0] == s_ModesLine)
	{
		// all of them, or none: a list with a line missing is not one of the driver
		uint32 count = 0;
		if (!result.HasVideoModes && fields.size() >= 2 && fromString(fields[1], count) && count == result.PendingVideoModes.size())
		{
			result.VideoModes = result.PendingVideoModes;
			std::sort(result.VideoModes.begin(), result.VideoModes.end());
			result.VideoModes.erase(std::unique(result.VideoModes.begin(), result.VideoModes.end()), result.VideoModes.end());
			result.VideoModes.insert(result.VideoModes.begin(), CVideoMode());
			result.HasVideoModes = true;
		}
		result.PendingVideoModes.clear();
		return;
	}
	if (fields[0] == s_LibraryLine && fields.size() >= 2)
	{
		// of a sound driver: its library loads as the display of a 3D driver starts
		if (fields[1] == s_LibraryLoads)
		{
			result.Report.DisplayState = NL3D::CDriverReport::DisplayStarted;
		}
		else
		{
			result.Report.DisplayState = NL3D::CDriverReport::DisplayRefused;
			result.Report.DisplayFailure = fields.size() > 2 ? NL3D::CDriverReport::unescapeField(fields[2]) : std::string("The library of the driver does not load");
		}
		return;
	}
	if (fields[0] == s_NotCheckedLine)
	{
		result.NotChecked = fields.size() > 1 ? NL3D::CDriverReport::unescapeField(fields[1]) : std::string();
		if (result.NotChecked.empty())
			result.NotChecked = "the program that checks the driver does not start its display on this system";
		return;
	}
	if (result.Report.addTextLine(line))
		return;
	// something else of the program wrote this
	addLastLine(result, line);
}

void endDriverProbe(CDriverProbeResult &result, bool exited, uint32 exitCode, bool timedOut, uint timeout)
{
	result.PendingVideoModes.clear();
	if (!result.ProtocolError.empty())
	{
		result.State = CDriverProbeResult::NotProbed;
		result.Failure = "Not checked: " + result.ProtocolError;
		return;
	}
	if (!result.Answered)
	{
		// The program never said that it is a probe: it did not get that far, or it is something else. (127 is how
		// a program that could not be run ends where the system starts it from a copy of the tool.)
		result.State = CDriverProbeResult::NotProbed;
		if (timedOut)
			result.Failure = "Not checked: the program that checks the driver did not answer within " + describeSeconds(timeout) + ", and was stopped";
		else if (exited && exitCode == 127)
			result.Failure = "Not checked: the program that checks the driver did not start, " + describeEnd(exited, exitCode);
		else
			result.Failure = std::string("Not checked: the program that checks the driver did not answer as one: it ") + (exited ? "ended " : "was ended ") + describeEnd(exited, exitCode);
		return;
	}
	if (result.Complete && !result.NotChecked.empty())
	{
		result.State = CDriverProbeResult::NotProbed;
		result.Failure = "Not checked: " + result.NotChecked;
		return;
	}
	if (result.Complete || result.Report.DisplayState == NL3D::CDriverReport::DisplayRefused)
	{
		// The report is whole: what became of the program after it does not matter. And a driver that refused its
		// display did, whatever is missing of what it told after that.
		if (result.Report.DisplayState == NL3D::CDriverReport::DisplayStarted)
		{
			result.State = CDriverProbeResult::Started;
			result.Failure.clear();
		}
		else
		{
			result.State = CDriverProbeResult::DoesNotStart;
			result.Failure = result.Report.DisplayFailure.empty() ? std::string("The driver refused its display and gave no reason") : result.Report.DisplayFailure;
		}
		return;
	}

	if (result.Report.DisplayState == NL3D::CDriverReport::DisplayStarted)
	{
		// The driver had its display, and the program did not get to the end of its report: what is there is cut
		// somewhere, and is not shown as the report of a driver that starts
		result.State = CDriverProbeResult::NotProbed;
		if (timedOut)
			result.Failure = "Not checked: the program that checks the driver was stopped after " + describeSeconds(timeout) + ", before its report was whole";
		else
			result.Failure = "Not checked: the program that checks the driver ended before its report was whole, " + describeEnd(exited, exitCode);
		return;
	}

	result.State = CDriverProbeResult::DoesNotStart;
	const bool sound = isSoundProbe(result);
	if (timedOut)
		result.Failure = "The check of the driver did not end within " + describeSeconds(timeout) + " and was stopped: "
		    + (sound ? "the library of the driver hangs when it is loaded, or takes that long" : "the driver hangs when it starts its display, or takes that long");
	else
		result.Failure = std::string("The program that checks the driver ") + (exited ? "ended" : "was ended") + " before "
		    + (sound ? "the library of the driver was loaded, " : "the driver had started, ") + describeEnd(exited, exitCode);
}

struct CDriverProbes::CProcess
{
	CProcess()
	    : Timeout(0)
	    , Started(0)
	    , Skipping(false)
	    , Left(0)
	    , Ended(false)
#ifdef NL_OS_WINDOWS
	    , Process(nullptr)
	    , Job(nullptr)
	    , Output(nullptr)
#else
	    , Pid(-1)
	    , Output(-1)
#endif
	{
	}

	/// In milliseconds
	uint Timeout;
	TTime Started;
	/// What was read of the output and is no whole line yet
	std::string Pending;
	/// The line that is being read is longer than a line may be: the rest of it is left out
	bool Skipping;
	/// When the tool was done with the program, which may still run; and whether it was told to end
	TTime Left;
	bool Ended;
#ifdef NL_OS_WINDOWS
	HANDLE Process;
	HANDLE Job;
	HANDLE Output;
#else
	/// -1 once the system has told how the program ended
	pid_t Pid;
	int Output;
#endif
};

CDriverProbes::CDriverProbes()
{
	for (sint i = 0; i < SlotCount; ++i)
		m_Processes[i] = nullptr;
}

CDriverProbes::~CDriverProbes()
{
	stop();
	// the programs the tool is done with are not waited for: they are ended, as they are when the tool ends
	for (size_t i = 0; i < m_Leaving.size(); ++i)
		closeProcess(m_Leaving[i], true);
	m_Leaving.clear();
}

void CDriverProbes::setDesktop(const std::string &desktop)
{
	m_Desktop = desktop;
}

void CDriverProbes::start(const CStartup &startup, const CHardware &hardware)
{
	std::string program;
#ifdef NL_OS_WINDOWS
	// the file of the program as the system has it
	wchar_t fileName[4096];
	DWORD length = GetModuleFileNameW(nullptr, fileName, 4096);
	if (length > 0 && length < 4096)
		program = wideToUtf8(fileName);
#endif
	if (program.empty())
		program = startup.ProgramPath + startup.ProgramName;

	uint timeout = DefaultTimeout;
#if !FINAL_VERSION
	const char *testTimeout = getenv(s_TimeoutVariable);
	if (testTimeout != nullptr && atoi(testTimeout) > 0)
		timeout = (uint)atoi(testTimeout);
#endif

	static const TDriver3D s_Drivers[] = { Driver3DOpenGL, Driver3DOpenGL3, Driver3DDirect3D, Driver3DOpenGLES3 };
	for (size_t i = 0; i < sizeof(s_Drivers) / sizeof(s_Drivers[0]); ++i)
	{
		if (hardware.isDriver3DInstalled(s_Drivers[i]))
			startOne(s_Drivers[i], program, std::vector<std::string>(), timeout);
	}

#ifndef NL_STATIC
	// the sound drivers that are installed: whether their libraries load (linked in, they are part of the tool)
	for (sint i = SoundDriverAuto + 1; i < SoundDriverCount; ++i)
	{
		if (hardware.isSoundDriverInstalled((TSoundDriver)i))
			startOneSound((TSoundDriver)i, program, std::vector<std::string>(), timeout);
	}
#endif
}

std::string getSoundProbeName(TSoundDriver driver)
{
	return std::string(s_SoundPrefix) + getSoundDriverConfigName(driver);
}

void CDriverProbes::startOne(TDriver3D driver, const std::string &program, const std::vector<std::string> &arguments, uint timeout)
{
	nlassert(driver > Driver3DAuto && driver < Driver3DCount);
	startSlot((uint)driver, getDriver3DConfigName(driver), program, arguments, timeout);
}

void CDriverProbes::startOneSound(TSoundDriver driver, const std::string &program, const std::vector<std::string> &arguments, uint timeout)
{
	nlassert(driver > SoundDriverAuto && driver < SoundDriverCount);
	startSlot((uint)Driver3DCount + (uint)driver, getSoundProbeName(driver), program, arguments, timeout);
}

void CDriverProbes::startSlot(uint driver, const std::string &name, const std::string &program, const std::vector<std::string> &arguments, uint timeout)
{
	nlassert(m_Processes[driver] == nullptr);

	// a driver whose program does not start is not checked
	CDriverProbeResult &result = m_Results[driver];
	result = CDriverProbeResult();
	result.Driver = name;

	std::vector<std::string> allArguments = arguments;
	allArguments.push_back(std::string("--") + DriverProbeArg + "=" + name);

	CProcess *process = new CProcess();
	process->Timeout = timeout;
	process->Started = CTime::getLocalTime();

#ifdef NL_OS_WINDOWS
	// The output of the program comes through a pipe. The end the program writes to and its empty input are the
	// only handles it is given, where the system can be told so (since Windows Vista); they are the only ones this
	// makes for a program to inherit, and are closed here once the program has them.
	SECURITY_ATTRIBUTES inherit;
	memset(&inherit, 0, sizeof(inherit));
	inherit.nLength = sizeof(inherit);
	inherit.bInheritHandle = TRUE;
	HANDLE readEnd = nullptr, writeEnd = nullptr;
	if (!CreatePipe(&readEnd, &writeEnd, &inherit, 0))
	{
		result.Failure = "Not checked: no pipe for the program that checks the driver (" + systemErrorText(getLastError()) + ")";
		nlwarning("The %s: %s", describeDriver(result).c_str(), result.Failure.c_str());
		delete process;
		return;
	}
	SetHandleInformation(readEnd, HANDLE_FLAG_INHERIT, 0);
	HANDLE input = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr);
	if (input == INVALID_HANDLE_VALUE)
		input = nullptr;

	// The program ends with this one, however this one ends
	HANDLE job = CreateJobObjectW(nullptr, nullptr);
	if (job)
	{
		JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits;
		memset(&limits, 0, sizeof(limits));
		limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
		if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
		{
			CloseHandle(job);
			job = nullptr;
		}
	}

	// the command line, each argument quoted as the run-time library takes it apart
	std::string commandLine = "\"" + program + "\"";
	for (size_t i = 0; i < allArguments.size(); ++i)
	{
		const std::string &argument = allArguments[i];
		commandLine += " \"";
		size_t backslashes = 0;
		for (size_t j = 0; j < argument.size(); ++j)
		{
			if (argument[j] == '\\')
			{
				++backslashes;
			}
			else if (argument[j] == '"')
			{
				// the backslashes before a quote count double, and the quote has one of its own
				commandLine.append(backslashes + 1, '\\');
				backslashes = 0;
			}
			else
			{
				backslashes = 0;
			}
			commandLine += argument[j];
		}
		// as do those before the quote that ends the argument
		commandLine.append(backslashes, '\\');
		commandLine += "\"";
	}
	std::wstring wideProgram = utf8ToWide(program);
	std::wstring wideDesktop = utf8ToWide(m_Desktop);

	// Nothing of the program is shown: should it show a window by the default of the system, that is hidden, and
	// the pointer does not tell that a program starts
	STARTUPINFOW startupInfo;
	memset(&startupInfo, 0, sizeof(startupInfo));
	startupInfo.cb = sizeof(startupInfo);
	startupInfo.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW | STARTF_FORCEOFFFEEDBACK;
	startupInfo.wShowWindow = SW_HIDE;
	startupInfo.hStdInput = input;
	startupInfo.hStdOutput = writeEnd;
	startupInfo.hStdError = writeEnd;
	if (!wideDesktop.empty())
		startupInfo.lpDesktop = &wideDesktop[0];
	STARTUPINFOW *startupPointer = &startupInfo;
	DWORD creationFlags = CREATE_SUSPENDED | CREATE_NO_WINDOW;

#ifdef PROC_THREAD_ATTRIBUTE_HANDLE_LIST
	// the list of the handles the program inherits, by functions that the system may not have
	typedef BOOL(WINAPI * TInitializeList)(LPPROC_THREAD_ATTRIBUTE_LIST, DWORD, DWORD, PSIZE_T);
	typedef BOOL(WINAPI * TUpdateList)(LPPROC_THREAD_ATTRIBUTE_LIST, DWORD, DWORD_PTR, PVOID, SIZE_T, PVOID, PSIZE_T);
	typedef VOID(WINAPI * TDeleteList)(LPPROC_THREAD_ATTRIBUTE_LIST);
	TInitializeList initializeList = nullptr;
	TUpdateList updateList = nullptr;
	TDeleteList deleteList = nullptr;
	HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
	if (kernel)
	{
		initializeList = (TInitializeList)GetProcAddress(kernel, "InitializeProcThreadAttributeList");
		updateList = (TUpdateList)GetProcAddress(kernel, "UpdateProcThreadAttribute");
		deleteList = (TDeleteList)GetProcAddress(kernel, "DeleteProcThreadAttributeList");
	}
	HANDLE inherited[2];
	DWORD inheritedCount = 0;
	inherited[inheritedCount++] = writeEnd;
	if (input)
		inherited[inheritedCount++] = input;
	STARTUPINFOEXW startupInfoEx;
	LPPROC_THREAD_ATTRIBUTE_LIST attributeList = nullptr;
	bool listInitialized = false;
	if (initializeList && updateList && deleteList)
	{
		SIZE_T listSize = 0;
		initializeList(nullptr, 1, 0, &listSize);
		if (listSize > 0)
			attributeList = (LPPROC_THREAD_ATTRIBUTE_LIST)malloc(listSize);
		if (attributeList && initializeList(attributeList, 1, 0, &listSize))
		{
			listInitialized = true;
			if (updateList(attributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited, inheritedCount * sizeof(HANDLE), nullptr, nullptr))
			{
				memset(&startupInfoEx, 0, sizeof(startupInfoEx));
				startupInfoEx.StartupInfo = startupInfo;
				startupInfoEx.StartupInfo.cb = sizeof(startupInfoEx);
				startupInfoEx.lpAttributeList = attributeList;
				startupPointer = &startupInfoEx.StartupInfo;
				creationFlags |= EXTENDED_STARTUPINFO_PRESENT;
			}
		}
	}
#endif

	// The program is tied to the job before it runs. A tool that is itself in a job that takes no other job in it
	// starts the program outside of that one; where that is not allowed either, the program is not tied to the
	// tool.
	PROCESS_INFORMATION processInfo;
	memset(&processInfo, 0, sizeof(processInfo));
	bool created = false;
	uint createError = 0;
	for (uint attempt = 0; attempt < 3 && !created; ++attempt)
	{
		if (attempt == 2 && job)
		{
			CloseHandle(job);
			job = nullptr;
		}
		std::wstring wideCommandLine = utf8ToWide(commandLine);
		memset(&processInfo, 0, sizeof(processInfo));
		if (!CreateProcessW(wideProgram.c_str(), &wideCommandLine[0], nullptr, nullptr, TRUE, creationFlags | (attempt == 1 ? CREATE_BREAKAWAY_FROM_JOB : 0), nullptr, nullptr,
		        startupPointer, &processInfo))
		{
			createError = getLastError();
			// outside of the job of the tool it may not be allowed: then as at first, and not tied
			if (attempt == 1)
				continue;
			break;
		}
		if (job == nullptr || AssignProcessToJobObject(job, processInfo.hProcess))
		{
			created = true;
			break;
		}
		// not tied: this one is given up, and another one started
		createError = getLastError();
		TerminateProcess(processInfo.hProcess, 1);
		CloseHandle(processInfo.hThread);
		CloseHandle(processInfo.hProcess);
	}
#ifdef PROC_THREAD_ATTRIBUTE_HANDLE_LIST
	if (listInitialized)
		deleteList(attributeList);
	free(attributeList);
#endif
	CloseHandle(writeEnd);
	if (input)
		CloseHandle(input);
	if (!created)
	{
		result.Failure = "Not checked: the program that checks the driver, '" + program + "', does not start (" + systemErrorText(createError) + ")";
		nlwarning("The %s: %s", describeDriver(result).c_str(), result.Failure.c_str());
		CloseHandle(readEnd);
		if (job)
			CloseHandle(job);
		delete process;
		return;
	}
	if (job == nullptr)
		nlwarning("The program that checks the 3D driver %s is not tied to the tool: it is ended by the tool, or after its time", result.Driver.c_str());
	ResumeThread(processInfo.hThread);
	CloseHandle(processInfo.hThread);

	process->Process = processInfo.hProcess;
	process->Job = job;
	process->Output = readEnd;
#else
	// The arguments are made before the fork: between the fork and the exec only what a signal handler may call
	std::vector<char *> argv;
	argv.push_back(const_cast<char *>(program.c_str()));
	for (size_t i = 0; i < allArguments.size(); ++i)
		argv.push_back(const_cast<char *>(allArguments[i].c_str()));
	argv.push_back(nullptr);
	// the files of the tool, which the program is not to have: every one above its outputs
	long maxFiles = sysconf(_SC_OPEN_MAX);
	if (maxFiles < 0 || maxFiles > 65536)
		maxFiles = 65536;

	int ends[2];
	if (pipe(ends) != 0)
	{
		result.Failure = std::string("Not checked: no pipe for the program that checks the driver (") + strerror(errno) + ")";
		nlwarning("The %s: %s", describeDriver(result).c_str(), result.Failure.c_str());
		delete process;
		return;
	}
	// reading does not wait, and the end the tool reads from is not handed on to a program it starts (the client)
	fcntl(ends[0], F_SETFL, fcntl(ends[0], F_GETFL) | O_NONBLOCK);
	fcntl(ends[0], F_SETFD, fcntl(ends[0], F_GETFD) | FD_CLOEXEC);

	pid_t parent = getpid();
	pid_t pid = fork();
	if (pid == 0)
	{
#ifdef __linux__
		// the program ends with the tool, however the tool ends
		prctl(PR_SET_PDEATHSIG, SIGKILL);
		if (getppid() != parent)
			_exit(127);
#else
		(void)parent;
#endif
		int input = open("/dev/null", O_RDONLY);
		if (input >= 0)
			dup2(input, STDIN_FILENO);
		dup2(ends[1], STDOUT_FILENO);
		dup2(ends[1], STDERR_FILENO);
		for (int file = STDERR_FILENO + 1; file < (int)maxFiles; ++file)
			close(file);
		execv(program.c_str(), &argv[0]);
		_exit(127);
	}
	int forkError = errno;
	close(ends[1]);
	if (pid < 0)
	{
		result.Failure = "Not checked: the program that checks the driver, '" + program + "', does not start (" + strerror(forkError) + ")";
		nlwarning("The %s: %s", describeDriver(result).c_str(), result.Failure.c_str());
		close(ends[0]);
		delete process;
		return;
	}
	process->Pid = pid;
	process->Output = ends[0];
#endif

	result.State = CDriverProbeResult::Checking;
	m_Processes[driver] = process;
}

/// Reads what the program wrote, no more at a time than the tool has the time for. Returns whether there was
/// something. At the end of the program, what it wrote last without ending the line is taken as a line of its log.
bool CDriverProbes::readOutput(uint driver, bool atEnd)
{
	CProcess *process = m_Processes[driver];
	CDriverProbeResult &result = m_Results[driver];

	char buffer[4096];
	size_t total = 0;
	while (total < s_MaxReadAtOnce)
	{
#ifdef NL_OS_WINDOWS
		DWORD available = 0;
		if (!PeekNamedPipe(process->Output, nullptr, 0, nullptr, &available, nullptr) || available == 0)
			break;
		DWORD got = 0;
		if (!ReadFile(process->Output, buffer, std::min((DWORD)sizeof(buffer), available), &got, nullptr) || got == 0)
			break;
#else
		ssize_t got = read(process->Output, buffer, sizeof(buffer));
		if (got < 0 && errno == EINTR)
			continue;
		if (got <= 0)
			break;
#endif
		total += (size_t)got;

		// the whole lines; a line that is longer than a line may be is cut there
		size_t start = 0;
		for (size_t i = 0; i < (size_t)got; ++i)
		{
			if (buffer[i] != '\n')
				continue;
			if (!process->Skipping)
				process->Pending.append(buffer + start, i - start);
			readDriverProbeLine(result, process->Pending);
			process->Pending.clear();
			process->Skipping = false;
			start = i + 1;
		}
		if (!process->Skipping)
		{
			process->Pending.append(buffer + start, (size_t)got - start);
			if (process->Pending.size() > s_MaxLineLength)
			{
				process->Pending.resize(s_MaxLineLength);
				process->Skipping = true;
			}
		}
	}

	// a line that is not ended is none of a report: it may be cut anywhere
	if (atEnd && !process->Pending.empty())
	{
		if (!result.Complete && result.ProtocolError.empty())
			addLastLine(result, NL3D::CDriverReport::trimLineEnd(process->Pending));
		process->Pending.clear();
	}
	return total > 0;
}

void CDriverProbes::closeProcess(CProcess *process, bool end)
{
#ifdef NL_OS_WINDOWS
	if (end)
		TerminateProcess(process->Process, 1);
	if (process->Output)
		CloseHandle(process->Output);
	CloseHandle(process->Process);
	// (this ends what is left of the program)
	if (process->Job)
		CloseHandle(process->Job);
#else
	if (process->Pid > 0)
	{
		if (end)
			kill(process->Pid, SIGKILL);
		// not waited for: a program that is not gone by now is left to the system
		waitpid(process->Pid, nullptr, WNOHANG);
	}
	if (process->Output >= 0)
		close(process->Output);
#endif
	delete process;
}

void CDriverProbes::leaveProcess(uint driver, bool end)
{
	// The tool is done with the program, and does not wait for it: it is looked after by the next updates, until
	// it is gone
	CProcess *process = m_Processes[driver];
	m_Processes[driver] = nullptr;
#ifdef NL_OS_WINDOWS
	if (end)
		TerminateProcess(process->Process, 1);
	CloseHandle(process->Output);
	process->Output = nullptr;
#else
	if (end)
		kill(process->Pid, SIGKILL);
	close(process->Output);
	process->Output = -1;
#endif
	process->Left = CTime::getLocalTime();
	process->Ended = end;
	m_Leaving.push_back(process);
}

void CDriverProbes::updateLeaving()
{
	for (size_t i = 0; i < m_Leaving.size();)
	{
		CProcess *process = m_Leaving[i];
		bool gone;
#ifdef NL_OS_WINDOWS
		gone = WaitForSingleObject(process->Process, 0) != WAIT_TIMEOUT;
#else
		pid_t waited = waitpid(process->Pid, nullptr, WNOHANG);
		gone = waited == process->Pid || (waited < 0 && errno != EINTR);
		if (gone)
			process->Pid = -1;
#endif
		const bool late = !gone && CTime::getLocalTime() - process->Left > s_LeaveTime;
		if (late && !process->Ended)
		{
			// a program that wrote all it had and does not go by itself is ended
#ifdef NL_OS_WINDOWS
			TerminateProcess(process->Process, 1);
#else
			kill(process->Pid, SIGKILL);
#endif
			process->Ended = true;
			process->Left = CTime::getLocalTime();
			++i;
		}
		else if (gone || late)
		{
			// (one that does not go when it is ended is left to the system)
			closeProcess(process, false);
			m_Leaving.erase(m_Leaving.begin() + i);
		}
		else
		{
			++i;
		}
	}
}

void CDriverProbes::finishResult(uint driver, bool exited, uint32 exitCode, bool timedOut)
{
	CDriverProbeResult &result = m_Results[driver];
	endDriverProbe(result, exited, exitCode, timedOut, m_Processes[driver]->Timeout);

	// on one line of the log
	std::string failure = result.Failure;
	std::string::size_type pos = 0;
	while ((pos = failure.find('\n', pos)) != std::string::npos)
		failure.replace(pos, 1, " / ");
	const std::string name = describeDriver(result);
	if (result.State != CDriverProbeResult::Started && result.State != CDriverProbeResult::DoesNotStart)
		nlinfo("The %s: %s", name.c_str(), failure.c_str());
	else if (isSoundProbe(result))
		nlinfo("The library of the %s %s on this computer%s%s", name.c_str(), result.State == CDriverProbeResult::Started ? "loads" : "does not load", failure.empty() ? "" : ": ", failure.c_str());
	else
		nlinfo("The %s %s on this computer%s%s", name.c_str(), result.State == CDriverProbeResult::Started ? "starts" : "does not start", failure.empty() ? "" : ": ", failure.c_str());
}

bool CDriverProbes::update()
{
	updateLeaving();

	bool changed = false;
	for (sint i = 0; i < SlotCount; ++i)
	{
		CProcess *process = m_Processes[i];
		if (process == nullptr)
			continue;
		uint driver = (uint)i;
		CDriverProbeResult &result = m_Results[i];

		// whether the program ended is asked before its output is read, so that all it wrote is read when it did
		bool ended = false;
		bool exited = true;
		uint32 exitCode = 0;
#ifdef NL_OS_WINDOWS
		if (WaitForSingleObject(process->Process, 0) == WAIT_OBJECT_0)
		{
			DWORD code = 0;
			GetExitCodeProcess(process->Process, &code);
			exitCode = code;
			ended = true;
		}
#else
		int status = 0;
		pid_t waited = waitpid(process->Pid, &status, WNOHANG);
		if (waited == process->Pid || (waited < 0 && errno != EINTR))
		{
			ended = true;
			if (waited == process->Pid && WIFSIGNALED(status))
			{
				exited = false;
				exitCode = (uint32)WTERMSIG(status);
			}
			else if (waited == process->Pid && WIFEXITED(status))
			{
				exitCode = (uint32)WEXITSTATUS(status);
			}
			process->Pid = -1;
		}
#endif
		const bool hadVideoModes = result.HasVideoModes;
		readOutput(driver, false);
		if (result.HasVideoModes && !hadVideoModes)
		{
			nlinfo("The 3D driver %s told its video modes (%u)", result.Driver.c_str(), (uint)result.VideoModes.size() - 1);
			changed = true;
		}

		if (result.Complete || !result.ProtocolError.empty())
		{
			// All is told (or the program is none this tool reads): the result is there, whatever becomes of the
			// program from here on
			finishResult(driver, true, 0, false);
			if (ended)
			{
				m_Processes[i] = nullptr;
				closeProcess(process, false);
			}
			else
			{
				leaveProcess(driver, !result.Complete);
			}
			changed = true;
		}
		else if (ended)
		{
			// what is left of its output, as much of it as a program that probes can have
			for (uint pass = 0; pass < 16 && !result.Complete; ++pass)
			{
				if (!readOutput(driver, false))
					break;
			}
			readOutput(driver, true);
			finishResult(driver, exited, exitCode, false);
			m_Processes[i] = nullptr;
			closeProcess(process, false);
			changed = true;
		}
		else if (CTime::getLocalTime() - process->Started > (TTime)process->Timeout)
		{
			// stopped, and not waited for
			readOutput(driver, true);
			finishResult(driver, true, 1, true);
			leaveProcess(driver, true);
			changed = true;
		}
	}
	return changed;
}

bool CDriverProbes::isFinished() const
{
	for (sint i = 0; i < SlotCount; ++i)
	{
		if (m_Processes[i] != nullptr)
			return false;
	}
	return true;
}

bool CDriverProbes::isIdle() const
{
	return isFinished() && m_Leaving.empty();
}

void CDriverProbes::wait()
{
	// update() stops the programs that run for too long
	while (!isFinished())
	{
		update();
		if (!isFinished())
			nlSleep(20);
	}
}

void CDriverProbes::stop()
{
	// ended, and not waited for
	for (sint i = 0; i < SlotCount; ++i)
	{
		if (m_Processes[i] == nullptr)
			continue;
		leaveProcess((uint)i, true);
		m_Results[i] = CDriverProbeResult();
	}
	updateLeaving();
}

const CDriverProbeResult &CDriverProbes::getResult(TDriver3D driver) const
{
	static const CDriverProbeResult s_NotProbed;
	if (driver <= Driver3DAuto || driver >= Driver3DCount)
		return s_NotProbed;
	return m_Results[driver];
}

const CDriverProbeResult &CDriverProbes::getSoundResult(TSoundDriver driver) const
{
	static const CDriverProbeResult s_NotProbed;
	if (driver <= SoundDriverAuto || driver >= SoundDriverCount)
		return s_NotProbed;
	return m_Results[Driver3DCount + driver];
}

const CDriverProbeResult &CDriverProbes::getVideoModeResult(TDriver3D driver, const CHardware &hardware) const
{
	if (driver <= Driver3DAuto || driver >= Driver3DCount)
		driver = hardware.getAutoDriver3D();
	return getResult(driver);
}

void CDriverProbes::getGameVideoDevice(const CHardware &hardware, CGameVideoDevice &device) const
{
	// The driver the client takes for Auto, then the others that are installed: the OpenGL drivers first, which
	// name what they draw with, where Direct3D names an adapter
	static const TDriver3D s_Order[] = { Driver3DOpenGL3, Driver3DOpenGL, Driver3DDirect3D, Driver3DOpenGLES3 };
	std::vector<std::pair<TDriver3D, const CDriverProbeResult *> > results;
	TDriver3D autoDriver = hardware.getAutoDriver3D();
	if (autoDriver != Driver3DAuto)
		results.push_back(std::make_pair(autoDriver, &getResult(autoDriver)));
	for (size_t i = 0; i < sizeof(s_Order) / sizeof(s_Order[0]); ++i)
	{
		if (s_Order[i] != autoDriver && hardware.isDriver3DInstalled(s_Order[i]))
			results.push_back(std::make_pair(s_Order[i], &getResult(s_Order[i])));
	}
	buildGameVideoDevice(hardware.getSystemInfo(), results, device);
}

/// The name of the adapter in the name of a device: of a renderer of ANGLE, "ANGLE (vendor, adapter Direct3D11 vs_5_0
/// ps_5_0, D3D11)", the adapter; else the name as it is. In lower case, with its spaces collapsed.
std::string getAdapterName(const std::string &name)
{
	std::string adapter = toLowerAscii(collapseSpaces(name));
	static const char *const s_Angle = "angle (";
	if (adapter.compare(0, strlen(s_Angle), s_Angle) != 0)
		return adapter;
	std::vector<std::string> fields;
	explode(adapter.substr(strlen(s_Angle)), std::string(", "), fields, false);
	if (fields.size() < 2)
		return adapter;
	// (after the adapter, what ANGLE draws through)
	adapter = fields[1];
	static const char *const s_Backends[] = { " direct3d", " opengl", " vulkan", " metal" };
	for (size_t i = 0; i < sizeof(s_Backends) / sizeof(s_Backends[0]); ++i)
	{
		std::string::size_type pos = adapter.rfind(s_Backends[i]);
		if (pos != std::string::npos && pos > 0)
			adapter.resize(pos);
	}
	return adapter;
}

bool isSameVideoDevice(const std::string &name, const std::string &other)
{
	std::string shorter = getAdapterName(name);
	std::string longer = getAdapterName(other);
	if (shorter.size() > longer.size())
		shorter.swap(longer);
	if (shorter.empty() || longer.compare(0, shorter.size(), shorter) != 0)
		return false;
	// the same name, or with more after it that is not more of the name
	std::string rest = longer.substr(shorter.size());
	return rest.empty() || rest[0] == '/' || rest[0] == ',' || rest.compare(0, 2, " (") == 0;
}

bool isSoftwareRenderer(const std::string &name)
{
	static const char *const s_Names[] = { "gdi generic", "llvmpipe", "softpipe", "swiftshader", "microsoft basic display adapter", "microsoft basic render driver" };
	std::string lower = toLowerAscii(name);
	for (size_t i = 0; i < sizeof(s_Names) / sizeof(s_Names[0]); ++i)
	{
		if (lower.find(s_Names[i]) != std::string::npos)
			return true;
	}
	return false;
}

void buildGameVideoDevice(const CHardware::CSystemInfo &system, const std::vector<std::pair<TDriver3D, const CDriverProbeResult *> > &results, CGameVideoDevice &device)
{
	device = CGameVideoDevice();

	const CDriverProbeResult *direct3D = nullptr;
	for (size_t i = 0; i < results.size(); ++i)
	{
		if (results[i].first == Driver3DDirect3D)
			direct3D = results[i].second;
	}

	for (size_t i = 0; i < results.size(); ++i)
	{
		const TDriver3D driver = results[i].first;
		const CDriverProbeResult &result = *results[i].second;
		if (result.State == CDriverProbeResult::Checking)
		{
			device.Checking = true;
			device.Device = getText("uiConfigDriverChecking");
			return;
		}
		// a driver that does not start, or that was not checked, tells nothing of the card the game renders on
		if (result.State != CDriverProbeResult::Started)
			continue;
		std::string name = result.Report.getValue(driver == Driver3DDirect3D ? "adapter" : "renderer");
		if (name.empty())
			continue;

		device.Device = name;
		if (driver == Driver3DDirect3D)
		{
			device.DriverVersion = getDriverPageRowValue(Driver3DDirect3D, result, 2);
		}
		else
		{
			// the version of the driver as the system has it, which Direct3D tells, when that is of this device
			if (direct3D != nullptr && isSameVideoDevice(direct3D->Report.getValue("adapter"), name))
				device.DriverVersion = getDriverPageRowValue(Driver3DDirect3D, *direct3D, 2);
			if (device.DriverVersion.empty())
				device.DriverVersion = result.Report.getValue("version");
		}
		break;
	}

	if (device.Device.empty())
	{
		// No probe tells: the card of the game is not known, as no driver started; or nothing was checked (no driver
		// is installed, or the display is not started on this system). What the system has is its primary display
		// adapter, which is told as that.
		bool tried = false;
		for (size_t i = 0; i < results.size(); ++i)
		{
			if (results[i].second->State == CDriverProbeResult::DoesNotStart)
				tried = true;
		}
		device.Device = getText(tried ? "uiConfigSystemInfoVideoNotKnown" : "uiConfigDriverNotChecked");
		device.PrimaryAdapter = system.VideoDevice;
		return;
	}
	if (!system.VideoDevice.empty() && !isSameVideoDevice(system.VideoDevice, device.Device))
		device.PrimaryAdapter = system.VideoDevice;
	if (isSoftwareRenderer(device.Device))
	{
		// (the text has the place of the name in it, with the marks of the language around the note)
		std::string noted = getText("uiConfigSystemInfoSoftwareRenderer");
		strFindReplace(noted, "%s", device.Device);
		device.Device = noted;
	}
}

void buildVideoModeList(const CDriverProbeResult &result, const CVideoMode &mode, CVideoModeList &list)
{
	list.Modes.clear();
	list.Selected = -1;
	list.Pending = false;
	if (result.HasVideoModes)
	{
		list.Modes = result.VideoModes;
	}
	else
	{
		list.Modes.push_back(CVideoMode());
		if (result.State == CDriverProbeResult::Checking)
		{
			list.Pending = true;
			if (!mode.isAuto())
				list.Modes.push_back(mode);
		}
	}
	// (the first one is the mode the client chooses, which a mode without a width or a height is)
	if (mode.isAuto())
	{
		list.Selected = 0;
		return;
	}
	for (size_t i = 0; i < list.Modes.size(); ++i)
	{
		if (list.Modes[i] == mode)
		{
			list.Selected = (sint)i;
			break;
		}
	}
}

void logVideoModeList(TDriver3D driver, const CVideoModeList &list)
{
	const char *name = driver > Driver3DOther && driver < Driver3DCount ? getDriver3DConfigName(driver) : "(none)";
	std::string selected = "none is selected";
	if (list.Selected >= 0 && list.Selected < (sint)list.Modes.size())
	{
		const CVideoMode &mode = list.Modes[list.Selected];
		selected = mode.isAuto() ? std::string("the mode the client chooses is selected") : toString("%ux%u %u Hz is selected", mode.Width, mode.Height, mode.Frequency);
	}
	nlinfo("Display page: video mode list of the driver %s (%u)%s, %s", name, (uint)list.Modes.size(),
	    list.Pending ? ", which has not told its modes yet" : "", selected.c_str());
}

std::string getDriverStateText(const CDriverProbeResult &result)
{
	// clang-format off
	switch (result.State)
	{
	case CDriverProbeResult::Checking:     return getText("uiConfigDriverChecking");
	case CDriverProbeResult::Started:      return getText("uiConfigDriverStarts");
	case CDriverProbeResult::DoesNotStart: return getText("uiConfigDriverDoesNotStart");
	default: break;
	}
	// clang-format on
	return getText("uiConfigDriverNotChecked");
}

const char *getDriverPageRowKey(TDriver3D driver, uint row)
{
	nlassert(row < DriverPageRowCount);
	static const char *const s_OpenGLKeys[DriverPageRowCount] = { "uiConfigVendor", "uiConfigRenderer", "uiConfigVersion" };
	static const char *const s_Direct3DKeys[DriverPageRowCount] = { "uiConfigDescription", "uiConfigDriverDesc", "uiConfigDriverVersion" };
	return driver == Driver3DDirect3D ? s_Direct3DKeys[row] : s_OpenGLKeys[row];
}

std::string getDriverPageRowValue(TDriver3D driver, const CDriverProbeResult &result, uint row)
{
	nlassert(row < DriverPageRowCount);
	static const char *const s_OpenGLEntries[DriverPageRowCount] = { "vendor", "renderer", "version" };
	static const char *const s_Direct3DEntries[DriverPageRowCount] = { "adapter", "adapter_driver", "adapter_driver_version" };
	std::string value = result.Report.getValue(driver == Driver3DDirect3D ? s_Direct3DEntries[row] : s_OpenGLEntries[row]);
	if (driver == Driver3DDirect3D && row == 2 && !value.empty())
	{
		// as the system information page tells the version of the video driver
		uint numbers[4] = { 0, 0, 0, 0 };
		if (sscanf(value.c_str(), "%u.%u.%u.%u", &numbers[0], &numbers[1], &numbers[2], &numbers[3]) == 4)
		{
			uint64 version = ((uint64)numbers[0] << 48) | ((uint64)(numbers[1] & 0xffff) << 32) | ((uint64)(numbers[2] & 0xffff) << 16) | (uint64)(numbers[3] & 0xffff);
			value = getVideoDriverVersionText(result.Report.getValue("adapter"), version);
		}
	}
	return value;
}

std::string getSoundDriverLabel(TSoundDriver driver, const CDriverProbeResult &result)
{
	std::string label = getSoundDriverText(driver);
	if (result.State == CDriverProbeResult::DoesNotStart)
	{
		// (the text has the place of the name in it, with the marks of the language around the note)
		std::string noted = getText("uiConfigSoundDriverDoesNotLoad");
		strFindReplace(noted, "%s", label);
		label = noted;
	}
	return label;
}

std::string getDriverReportText(const CDriverProbeResult &result)
{
	std::string text;
	if (result.State == CDriverProbeResult::Checking)
		return text;

	if (result.State == CDriverProbeResult::NotProbed)
	{
		// why not, when something was tried
		addReportLines(text, result.Failure, 0, s_LineIndent);
	}
	else if (result.State == CDriverProbeResult::DoesNotStart)
	{
		text += getText("uiConfigDriverFailure") + "\n";
		addReportLines(text, result.Failure, s_LineIndent, s_ReasonIndent);
	}
	// what the driver said last, when the program did not get to tell all itself
	if (result.State != CDriverProbeResult::Started && !result.Complete && !result.LastLines.empty())
	{
		text += (text.empty() ? "" : "\n") + getText("uiConfigDriverLastLines") + "\n";
		for (size_t i = 0; i < result.LastLines.size(); ++i)
			addReportLines(text, result.LastLines[i], s_LineIndent, s_ReasonIndent);
	}
	// a report that is not whole is not shown as one
	if (result.State == CDriverProbeResult::NotProbed)
	{
		trimLineBreaks(text);
		return text;
	}

	static const char *const s_SectionKeys[NL3D::CDriverReportEntry::KindCount] = {
		"uiConfigDriverIdentity", "uiConfigDriverFeatures", "uiConfigDriverCapabilities", "uiConfigDriverLimits", "uiConfigDriverDecisions"
	};
	for (sint kind = 0; kind < NL3D::CDriverReportEntry::KindCount; ++kind)
	{
		bool titled = false;
		for (size_t i = 0; i < result.Report.Entries.size(); ++i)
		{
			const NL3D::CDriverReportEntry &entry = result.Report.Entries[i];
			if (entry.Kind != kind)
				continue;
			if (!titled)
			{
				text += (text.empty() ? "" : "\n") + getText(s_SectionKeys[kind]) + "\n";
				titled = true;
			}
			addReportEntry(text, entry);
		}
	}

	if (!result.Report.Extensions.empty())
	{
		text += (text.empty() ? "" : "\n") + getText("uiConfigDriverExtensions") + "\n";
		for (size_t i = 0; i < result.Report.Extensions.size(); ++i)
			text += std::string(s_LineIndent, ' ') + result.Report.Extensions[i] + "\n";
	}

	trimLineBreaks(text);
	return text;
}

} /* namespace CLIENT_CONFIG */

/* end of file */
