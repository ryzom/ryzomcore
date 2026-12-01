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

#include "nel/misc/app_context.h"
#include "nel/misc/common.h"
#include "nel/misc/debug.h"
#include "nel/misc/displayer.h"
#include "nel/misc/report.h"
#include "nel/misc/time_nl.h"
#include "nel/3d/driver.h"
#include "nel/3d/dru.h"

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
const char *const s_EndLine = "end";

/// How many of the last lines of the log of a probe are kept
const size_t s_MaxLastLines = 12;

/// The size of the display the driver is asked for: a window that is never shown
const uint16 s_ProbeWidth = 640;
const uint16 s_ProbeHeight = 480;

#if !FINAL_VERSION
/// For the tests of the tools, in a build that is not final: "OpenGL3:hang" has the program that probes that driver
/// do something else than probing it (hang: it never ends; crash: it crashes; exit: it ends without a report;
/// refuse: the driver is set so that it refuses its display, where it has the diagnostics for that), several are
/// separated by commas. And how long a probe may take, in milliseconds.
const char *const s_FaultVariable = "RYZOM_CONFIGURATION_PROBE_FAULT";
const char *const s_TimeoutVariable = "RYZOM_CONFIGURATION_PROBE_TIMEOUT";
#endif

/// Writes to the standard output of the program as the system has it: a program without a console has it too when
/// it was started with one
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
		std::string text = message ? message : "";
		while (!text.empty() && (text[text.size() - 1] == '\n' || text[text.size() - 1] == '\r' || text[text.size() - 1] == ' '))
			text.resize(text.size() - 1);
		writeOutput(std::string(s_LogLine) + "\t" + type + "\t" + NL3D::CDriverReport::escapeField(text) + "\n");
	}
};

/// Nothing of the program shows, whatever happens to it: no window of the report tool, no box of the system for a
/// crash or a missing library, no message of abort()
void quietProcess()
{
	setReportToolEnabled(false);
#ifdef NL_OS_WINDOWS
	SetErrorMode(SetErrorMode(0) | SEM_NOGPFAULTERRORBOX | SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
#ifndef NL_COMP_MINGW
	_set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
#endif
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

/// The fields of a line of the output of a probe, as they are written
void splitFields(const std::string &line, std::vector<std::string> &fields)
{
	fields.clear();
	std::string::size_type start = 0;
	for (;;)
	{
		std::string::size_type tab = line.find('\t', start);
		if (tab == std::string::npos)
		{
			fields.push_back(line.substr(start));
			return;
		}
		fields.push_back(line.substr(start, tab - start));
		start = tab + 1;
	}
}

#ifdef NL_OS_WINDOWS
/// The text of an error of the system, without the line break the system ends it with
std::string systemErrorText(uint error)
{
	std::string text = formatErrorMessage(error);
	while (!text.empty() && (text[text.size() - 1] == '\n' || text[text.size() - 1] == '\r' || text[text.size() - 1] == ' '))
		text.resize(text.size() - 1);
	return text;
}
#endif

void addLastLine(CDriverProbeResult &result, const std::string &line)
{
	if (line.empty())
		return;
	if (result.LastLines.size() == s_MaxLastLines)
		result.LastLines.erase(result.LastLines.begin());
	result.LastLines.push_back(line);
}

/// What an exit code of Windows that is the code of an exception means, empty for another one
const char *describeExitCode(uint32 exitCode)
{
	// clang-format off
	switch (exitCode)
	{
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

/// What the lines of a section of the text of a report are indented by, and those of a reason
const size_t s_LineIndent = 2;
const size_t s_ReasonIndent = 6;

/// The number of characters of a text in UTF-8
size_t countCharacters(const std::string &text)
{
	size_t count = 0;
	for (size_t i = 0; i < text.size(); ++i)
	{
		if (((uint8)text[i] & 0xC0) != 0x80)
			++count;
	}
	return count;
}

/// Adds a text to the text of a report, each of its lines broken between words into lines of at most
/// DriverReportLineLength characters, which start after indent spaces and continue after continuationIndent. A
/// word that is longer has a line of its own.
void addReportLines(std::string &text, const std::string &added, size_t indent, size_t continuationIndent)
{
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
			size_t wordLength = countCharacters(words[w]);
			if (!empty && length + 1 + wordLength > DriverReportLineLength)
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
			line += words[w];
			length += wordLength;
			empty = false;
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

	CApplicationContext applicationContext;
	// no log file
	createDebug(nullptr, false);

	// What the driver logs goes to the standard output in the lines of the probe, not as the log writes it there.
	// A fatal error writes no report file: the program ends on it, and the tool is told by its exit code.
	CLog *logs[5] = { DebugLog, InfoLog, WarningLog, ErrorLog, AssertLog };
	CProbeLogDisplayer logDisplayer;
	for (uint i = 0; i < 5; ++i)
	{
		logs[i]->removeDisplayer("DEFAULT_SD");
		logs[i]->removeDisplayer("DEFAULT_MBD");
		logs[i]->addDisplayer(&logDisplayer);
	}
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
		return 7;
	}
	else if (fault == "refuse")
	{
		// a context that has nothing to draw with (the diagnostics of the OpenGL 3 driver)
		diagnostics = NL3D::IDriver::DiagnosticNoSeparablePrograms | NL3D::IDriver::DiagnosticFailCombinedVertexProgram;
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
			failure = std::string("The driver is not installed: ") + e.what();
		}
	}

	if (driver != nullptr)
	{
#ifdef NL_OS_MAC
		// The OpenGL drivers put their window in front when they create it on macOS, also when they are asked not
		// to show it: the display is not started here, where nothing may show
		driver->getDriverReport(report);
		failure = "Not checked: on macOS the driver shows its window when it creates it";
#else
		std::string thrown;
		try
		{
			driver->setDiagnostics(diagnostics);
			// The window of the driver is never shown, and never activated. The driver is asked for a window of its
			// own, not shown: what the tests of the drivers do.
			driver->setWindowActivation(false);
			if (!driver->init())
				nlwarning("The driver does not reach the window system (init)");
			NL3D::GfxMode mode(s_ProbeWidth, s_ProbeHeight, 32, true);
			driver->setDisplay(EmptyWindow, mode, false, false);
		}
		catch (const Exception &e)
		{
			thrown = e.what();
		}
		driver->getDriverReport(report);
		if (report.DisplayState != NL3D::CDriverReport::DisplayStarted)
		{
			// the driver said why in its warnings, which the report has; what it threw is the same text or more
			report.DisplayState = NL3D::CDriverReport::DisplayRefused;
			if (!thrown.empty() && report.DisplayFailure.find(thrown) == std::string::npos)
				report.DisplayFailure += (report.DisplayFailure.empty() ? "" : "\n") + thrown;
		}
		try
		{
			driver->release();
			delete driver;
		}
		catch (const Exception &e)
		{
			nlwarning("The release of the driver: %s", e.what());
		}
#endif
	}

	if (!failure.empty())
	{
		report.DisplayState = NL3D::CDriverReport::DisplayRefused;
		report.DisplayFailure = failure;
	}

	// The lines of the log are no longer written between those of the report
	for (uint i = 0; i < 5; ++i)
		logs[i]->removeDisplayer(&logDisplayer);
	writeOutput(report.toText() + s_EndLine + "\n");
	return 0;
}

void readDriverProbeLine(CDriverProbeResult &result, const std::string &text)
{
	std::string line = text;
	while (!line.empty() && (line[line.size() - 1] == '\r' || line[line.size() - 1] == '\n'))
		line.resize(line.size() - 1);
	if (line.empty())
		return;

	std::vector<std::string> fields;
	splitFields(line, fields);
	if (fields[0] == s_HeaderLine)
		return;
	if (fields[0] == s_EndLine && fields.size() == 1)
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
	if (result.Report.addTextLine(line))
		return;
	// something else of the program wrote this
	addLastLine(result, line);
}

void endDriverProbe(CDriverProbeResult &result, bool exited, uint32 exitCode, bool timedOut, uint timeoutSeconds)
{
	if (result.Complete)
	{
		// the report is whole: what the program did after it does not matter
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

	result.State = CDriverProbeResult::DoesNotStart;
	if (timedOut)
	{
		result.Failure = toString("The check of the driver did not end within %u seconds and was stopped: the driver hangs when it starts its display, or takes that long", timeoutSeconds);
	}
	else if (exited)
	{
		const char *meaning = describeExitCode(exitCode);
		result.Failure = toString("The program that checks the driver ended before the driver had started, with the exit code %u (0x%08X)%s%s", exitCode, exitCode, meaning[0] ? ": " : "", meaning);
	}
	else
	{
		const char *meaning = describeSignal(exitCode);
		result.Failure = toString("The program that checks the driver was ended by the signal %u before the driver had started%s%s", exitCode, meaning[0] ? ": " : "", meaning);
	}
}

struct CDriverProbes::CProcess
{
	CProcess()
	    : Timeout(0)
	    , Started(0)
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
#ifdef NL_OS_WINDOWS
	HANDLE Process;
	HANDLE Job;
	HANDLE Output;
#else
	pid_t Pid;
	int Output;
#endif
};

CDriverProbes::CDriverProbes()
{
	for (sint i = 0; i < Driver3DCount; ++i)
		m_Processes[i] = nullptr;
}

CDriverProbes::~CDriverProbes()
{
	stop();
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
}

void CDriverProbes::startOne(TDriver3D driver, const std::string &program, const std::vector<std::string> &arguments, uint timeout)
{
	nlassert(driver > Driver3DAuto && driver < Driver3DCount);
	nlassert(m_Processes[driver] == nullptr);

	CDriverProbeResult &result = m_Results[driver];
	result = CDriverProbeResult();
	result.State = CDriverProbeResult::DoesNotStart;

	std::vector<std::string> allArguments = arguments;
	allArguments.push_back(std::string("--") + DriverProbeArg + "=" + getDriver3DConfigName(driver));

	CProcess *process = new CProcess();
	process->Timeout = timeout;
	process->Started = CTime::getLocalTime();

#ifdef NL_OS_WINDOWS
	// The output of the program comes through a pipe. The end the program writes to is the only handle made for it
	// to inherit, and is closed here once the program has it: the next program does not get it.
	SECURITY_ATTRIBUTES inherit;
	memset(&inherit, 0, sizeof(inherit));
	inherit.nLength = sizeof(inherit);
	inherit.bInheritHandle = TRUE;
	HANDLE readEnd = nullptr, writeEnd = nullptr;
	if (!CreatePipe(&readEnd, &writeEnd, &inherit, 0))
	{
		result.Failure = "The driver is not checked: no pipe for the program that checks it (" + systemErrorText(getLastError()) + ")";
		nlwarning("%s", result.Failure.c_str());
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
	if (job == nullptr)
		nlwarning("The program that checks the driver %s is not tied to the tool, and may outlive it (%s)", getDriver3DConfigName(driver), systemErrorText(getLastError()).c_str());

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
	std::wstring wideCommandLine = utf8ToWide(commandLine);

	// Nothing of the program is shown: should it show a window by the default of the system, that is hidden
	STARTUPINFOW startupInfo;
	memset(&startupInfo, 0, sizeof(startupInfo));
	startupInfo.cb = sizeof(startupInfo);
	startupInfo.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
	startupInfo.wShowWindow = SW_HIDE;
	startupInfo.hStdInput = input;
	startupInfo.hStdOutput = writeEnd;
	startupInfo.hStdError = writeEnd;
	std::wstring wideDesktop = utf8ToWide(m_Desktop);
	if (!wideDesktop.empty())
		startupInfo.lpDesktop = &wideDesktop[0];

	PROCESS_INFORMATION processInfo;
	memset(&processInfo, 0, sizeof(processInfo));
	BOOL created = CreateProcessW(wideProgram.c_str(), &wideCommandLine[0], nullptr, nullptr, TRUE, CREATE_SUSPENDED | CREATE_NO_WINDOW, nullptr, nullptr, &startupInfo, &processInfo);
	uint createError = created ? 0 : getLastError();
	CloseHandle(writeEnd);
	if (input)
		CloseHandle(input);
	if (!created)
	{
		result.Failure = "The driver is not checked: the program that checks it, '" + program + "', does not start (" + systemErrorText(createError) + ")";
		nlwarning("%s", result.Failure.c_str());
		CloseHandle(readEnd);
		if (job)
			CloseHandle(job);
		delete process;
		return;
	}
	if (job && !AssignProcessToJobObject(job, processInfo.hProcess))
		nlwarning("The program that checks the driver %s is not tied to the tool, and may outlive it (%s)", getDriver3DConfigName(driver), systemErrorText(getLastError()).c_str());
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

	int ends[2];
	if (pipe(ends) != 0)
	{
		result.Failure = std::string("The driver is not checked: no pipe for the program that checks it (") + strerror(errno) + ")";
		nlwarning("%s", result.Failure.c_str());
		delete process;
		return;
	}
	// the end that is read is not for the programs started after this one, and reading it does not wait
	fcntl(ends[0], F_SETFD, FD_CLOEXEC);
	fcntl(ends[0], F_SETFL, fcntl(ends[0], F_GETFL) | O_NONBLOCK);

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
		{
			dup2(input, STDIN_FILENO);
			close(input);
		}
		dup2(ends[1], STDOUT_FILENO);
		dup2(ends[1], STDERR_FILENO);
		close(ends[1]);
		execv(program.c_str(), &argv[0]);
		_exit(127);
	}
	int forkError = errno;
	close(ends[1]);
	if (pid < 0)
	{
		result.Failure = "The driver is not checked: the program that checks it, '" + program + "', does not start (" + strerror(forkError) + ")";
		nlwarning("%s", result.Failure.c_str());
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

void CDriverProbes::readOutput(TDriver3D driver, bool atEnd)
{
	CProcess *process = m_Processes[driver];
	char buffer[4096];
	for (;;)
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
		process->Pending.append(buffer, (size_t)got);
	}

	// the whole lines
	std::string::size_type start = 0;
	for (;;)
	{
		std::string::size_type end = process->Pending.find('\n', start);
		if (end == std::string::npos)
			break;
		readDriverProbeLine(m_Results[driver], process->Pending.substr(start, end - start));
		start = end + 1;
	}
	process->Pending.erase(0, start);
	if (atEnd && !process->Pending.empty())
	{
		readDriverProbeLine(m_Results[driver], process->Pending);
		process->Pending.clear();
	}
}

void CDriverProbes::endProcess(TDriver3D driver, bool exited, uint32 exitCode, bool timedOut)
{
	CProcess *process = m_Processes[driver];
	readOutput(driver, true);
#ifdef NL_OS_WINDOWS
	CloseHandle(process->Output);
	CloseHandle(process->Process);
	if (process->Job)
		CloseHandle(process->Job);
#else
	close(process->Output);
#endif
	endDriverProbe(m_Results[driver], exited, exitCode, timedOut, process->Timeout / 1000);
	if (m_Results[driver].State == CDriverProbeResult::DoesNotStart)
	{
		// on one line of the log
		std::string failure = m_Results[driver].Failure;
		std::string::size_type pos = 0;
		while ((pos = failure.find('\n', pos)) != std::string::npos)
			failure.replace(pos, 1, " / ");
		nlinfo("The 3D driver %s does not start on this computer: %s", getDriver3DConfigName(driver), failure.c_str());
	}
	else
		nlinfo("The 3D driver %s starts on this computer", getDriver3DConfigName(driver));
	delete process;
	m_Processes[driver] = nullptr;
}

bool CDriverProbes::update()
{
	bool changed = false;
	for (sint i = 0; i < Driver3DCount; ++i)
	{
		CProcess *process = m_Processes[i];
		if (process == nullptr)
			continue;
		TDriver3D driver = (TDriver3D)i;
		readOutput(driver, false);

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
		}
#endif
		if (ended)
		{
			endProcess(driver, exited, exitCode, false);
			changed = true;
		}
		else if (CTime::getLocalTime() - process->Started > (TTime)process->Timeout)
		{
#ifdef NL_OS_WINDOWS
			TerminateProcess(process->Process, 1);
			WaitForSingleObject(process->Process, 5000);
#else
			kill(process->Pid, SIGKILL);
			waitpid(process->Pid, nullptr, 0);
#endif
			endProcess(driver, true, 1, true);
			changed = true;
		}
	}
	return changed;
}

bool CDriverProbes::isFinished() const
{
	for (sint i = 0; i < Driver3DCount; ++i)
	{
		if (m_Processes[i] != nullptr)
			return false;
	}
	return true;
}

void CDriverProbes::wait()
{
	// update() ends the programs that run for too long
	while (!isFinished())
	{
		update();
		if (!isFinished())
			nlSleep(20);
	}
}

void CDriverProbes::stop()
{
	for (sint i = 0; i < Driver3DCount; ++i)
	{
		CProcess *process = m_Processes[i];
		if (process == nullptr)
			continue;
#ifdef NL_OS_WINDOWS
		TerminateProcess(process->Process, 1);
		WaitForSingleObject(process->Process, 5000);
		CloseHandle(process->Output);
		CloseHandle(process->Process);
		if (process->Job)
			CloseHandle(process->Job);
#else
		kill(process->Pid, SIGKILL);
		waitpid(process->Pid, nullptr, 0);
		close(process->Output);
#endif
		delete process;
		m_Processes[i] = nullptr;
		m_Results[i] = CDriverProbeResult();
	}
}

const CDriverProbeResult &CDriverProbes::getResult(TDriver3D driver) const
{
	static const CDriverProbeResult s_NotProbed;
	if (driver <= Driver3DAuto || driver >= Driver3DCount)
		return s_NotProbed;
	return m_Results[driver];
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

std::string getDriverReportText(const CDriverProbeResult &result)
{
	std::string text;
	if (result.State == CDriverProbeResult::NotProbed || result.State == CDriverProbeResult::Checking)
		return text;

	if (result.State == CDriverProbeResult::DoesNotStart)
	{
		text += getText("uiConfigDriverFailure") + "\n";
		addReportLines(text, result.Failure, s_LineIndent, s_ReasonIndent);
		// what the driver said last, when the program did not get to tell why itself
		if (!result.Complete && !result.LastLines.empty())
		{
			text += "\n" + getText("uiConfigDriverLastLines") + "\n";
			for (size_t i = 0; i < result.LastLines.size(); ++i)
				addReportLines(text, result.LastLines[i], s_LineIndent, s_ReasonIndent);
		}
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
		text += (text.empty() ? "" : "\n") + getText("uiConfigExtensions") + "\n";
		for (size_t i = 0; i < result.Report.Extensions.size(); ++i)
			text += std::string(s_LineIndent, ' ') + result.Report.Extensions[i] + "\n";
	}

	// no line break at the end
	while (!text.empty() && text[text.size() - 1] == '\n')
		text.resize(text.size() - 1);
	return text;
}

} /* namespace CLIENT_CONFIG */

/* end of file */
