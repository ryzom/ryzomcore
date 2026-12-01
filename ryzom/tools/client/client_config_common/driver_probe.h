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

#ifndef CLIENT_CONFIG_COMMON_DRIVER_PROBE_H
#define CLIENT_CONFIG_COMMON_DRIVER_PROBE_H

#include "nel/misc/types_nl.h"
#include "nel/3d/driver_report.h"

#include "hardware.h"

#include <string>
#include <vector>

namespace CLIENT_CONFIG {

struct CStartup;

/**
 * What a 3D driver of the game does on this computer: whether it starts, what the game gets with it, what the device
 * can do, and what the driver chose for its display (NL3D::CDriverReport, which the driver fills).
 *
 * A driver that starts its display may crash or hang on a computer it does not get along with, so a tool does not
 * start it itself. It starts its own program again, once for each driver that is installed, with the option
 * --probe-driver=<driver>: that program starts the display of the driver on a window that is never shown, writes the
 * report of the driver to its standard output, and ends. The tool reads the reports in the background, and has every
 * probe ended after a time.
 *
 * The program that probes writes lines of fields separated by tabs (a tab, a line break and a backslash inside a
 * field are written \t, \n and \\):
 *
 *     ryzom_driver_probe <tab> 1 <tab> driver             first, 1 is the version of the format
 *     log <tab> INF | WRN | ERR | AST <tab> text          what the driver logs, as it comes
 *     display, identity, feature, ... <tab> ...           the report (NL3D::CDriverReport::toText)
 *     end                                                 last: the report is whole
 *
 * A line of another kind is what something else of the program wrote there, and is kept as a line of the log.
 */

/// The name of the option, without its dashes: "probe-driver"
extern const char *const DriverProbeArg;

/// Tells if the arguments of the program (the first one is the program) have --probe-driver=<driver> or
/// --probe-driver <driver>, and the driver it names. To ask before the tool does anything else.
bool findDriverProbeArg(const std::vector<std::string> &arguments, std::string &driver);

/**
 * The whole of a program that was started with --probe-driver: starts the display of the driver (a name of
 * getDriver3DConfigName), writes its report to the standard output and returns the exit code of the program. No
 * window is shown, no message box, and no file is written: no log, no configuration, no lock.
 * To call first in the program, before anything of NeL is used.
 */
int runDriverProbe(const std::string &driver);

/// What is known of a driver on this computer
struct CDriverProbeResult
{
	enum TState
	{
		/// The driver is not installed, or nothing was started for it
		NotProbed = 0,
		/// The program that probes it runs
		Checking,
		/// The driver set its display: Report is what it told
		Started,
		/// The driver refused its display, or the program that probes it ended without a report or was stopped:
		/// Failure says which, and Report and LastLines have what is known
		DoesNotStart
	};

	CDriverProbeResult()
	    : State(NotProbed)
	    , Complete(false)
	{
	}

	TState State;
	/// What the driver told. After a display that was refused, what it chose before it gave up.
	NL3D::CDriverReport Report;
	/// Why the driver does not start, in English: what the driver said, or what became of the program that probed it
	std::string Failure;
	/// The last lines the driver logged, for a program that ended without a report
	std::vector<std::string> LastLines;
	/// The program wrote its last line: the report is whole
	bool Complete;
};

/// \name What the program that probes wrote, for CDriverProbes and for the tests
// @{
/// Takes one line of the output of the program
void readDriverProbeLine(CDriverProbeResult &result, const std::string &line);
/// The program ended (with an exit code, or by a signal of the system: exited is false and exitCode the signal), or
/// was stopped after timeoutSeconds: sets the state and the failure
void endDriverProbe(CDriverProbeResult &result, bool exited, uint32 exitCode, bool timedOut, uint timeoutSeconds);
// @}

/**
 * The probes of the drivers that are installed, each a program of its own that runs in the background.
 * update() is called now and then (a timer of the tool) and tells when a result changed. The programs that still run
 * when this object goes are ended, and so are they when the tool ends in any other way (Windows, Linux).
 */
class CDriverProbes
{
public:
	/// How long a probe may take, in milliseconds
	static const uint DefaultTimeout;

	CDriverProbes();
	~CDriverProbes();

	/// For a tool that is itself on a desktop of the system that is not the one of the user (the MFC tool while it
	/// renders its pages into pictures): the desktop the programs are started on, as "window station\desktop"
	/// (Windows). A driver starts its display as it does for the game only on the desktop of the user. To call
	/// before start().
	void setDesktop(const std::string &desktop);

	/// Starts the program of the tool once for each 3D driver that is installed
	void start(const CStartup &startup, const CHardware &hardware);
	/// Starts a program for one driver, with the arguments it takes before the option of the probe. For the tests.
	void startOne(TDriver3D driver, const std::string &program, const std::vector<std::string> &arguments, uint timeout);

	/// Reads what the programs wrote, and looks whether they ended or run for too long. Does not wait.
	/// True when a result changed.
	bool update();
	/// No program runs
	bool isFinished() const;
	/// Waits until no program runs: at most as long as a probe may take. For a tool that needs every result before
	/// it goes on (the pages rendered into pictures).
	void wait();
	/// Ends the programs that run; their drivers are told as not probed
	void stop();

	/// For Driver3DAuto and Driver3DOther, a result that is not probed
	const CDriverProbeResult &getResult(TDriver3D driver) const;

private:
	CDriverProbes(const CDriverProbes &);
	CDriverProbes &operator=(const CDriverProbes &);

	struct CProcess;

	void endProcess(TDriver3D driver, bool exited, uint32 exitCode, bool timedOut);
	void readOutput(TDriver3D driver, bool atEnd);

	CDriverProbeResult m_Results[Driver3DCount];
	CProcess *m_Processes[Driver3DCount];
	std::string m_Desktop;
};

/// \name The texts of the pages of the drivers, in the language that is loaded. What the driver says itself (its
/// labels, values and reasons, the names of its extensions) is English, as its log is.
// @{
/// "Starts on this computer", "Does not start on this computer", "Checking...", "Not checked"
std::string getDriverStateText(const CDriverProbeResult &result);
/// The lines above the report on the page of a driver, which name its device: for the OpenGL drivers the vendor, the
/// renderer and the version, for Direct3D the adapter, its driver and the version of that driver (for NVIDIA the
/// version NVIDIA gives it). The text key of the label of a line, and its value, which is empty until it is known.
const uint DriverPageRowCount = 3;
const char *getDriverPageRowKey(TDriver3D driver, uint row);
std::string getDriverPageRowValue(TDriver3D driver, const CDriverProbeResult &result, uint row);
/// The text of the report of a driver for a text box, with line breaks of one line feed: why it does not start if
/// it does not, then under a title each: what the driver draws through, what the game gets, what the device can do,
/// its limits, what the driver chose, and the extensions. A line of the report is "label: value", with the reason
/// under it. The lines are broken here, at a length that fits the box of the pages (DriverReportLineLength
/// characters), so that the two tools have the same lines.
std::string getDriverReportText(const CDriverProbeResult &result);
const uint DriverReportLineLength = 52;
// @}

} /* namespace CLIENT_CONFIG */

#endif /* #ifndef CLIENT_CONFIG_COMMON_DRIVER_PROBE_H */

/* end of file */
