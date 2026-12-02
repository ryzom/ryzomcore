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
#include <utility>
#include <vector>

namespace CLIENT_CONFIG {

struct CStartup;

/**
 * What a 3D driver of the game does on this computer: the video modes it tells, whether it starts, what the game
 * gets with it, what the device can do, and what the driver chose for its display (NL3D::CDriverReport, which the
 * driver fills).
 *
 * A driver may crash, hang or end the program on a computer it does not get along with, so a tool neither loads nor
 * creates one itself. It starts its own program again, once for each driver that is installed, with the option
 * --probe-driver=<driver>: that program creates the driver, writes its video modes, starts its display on a window
 * that is never shown, writes the report of the driver, all to its standard output, and ends. The tool reads this in
 * the background, and has every probe ended after a time.
 *
 * The program that probes writes lines of fields separated by tabs (a tab, a line break and a backslash inside a
 * field are written \t, \n and \\):
 *
 *     ryzom_driver_probe <tab> 1 <tab> driver             first, 1 is the version of the format
 *     log <tab> INF | WRN | ERR | AST <tab> text          what the driver logs, as it comes
 *     mode <tab> width <tab> height <tab> frequency       a video mode the tools offer (buildVideoModes)
 *     modes <tab> count                                   the video modes are all there: written before the
 *                                                         display is started, which may take long
 *     not_checked <tab> reason                            the display is not started on this system
 *     display, identity, feature, ... <tab> ...           the report (NL3D::CDriverReport::toText)
 *     driver_report_end                                   last: all is written (the last line of the report)
 *
 * The sound drivers follow the rule of the 3D drivers: a tool loads none. Whether the library of a sound driver
 * loads is asked of a program as well, started with --probe-driver=sound:<driver>: it loads the library, and no
 * more (no driver is created, no device is opened), and writes instead of the report of a driver:
 *
 *     library <tab> loads | does_not_load <tab> reason    whether the library of the sound driver loads
 *     driver_report_end
 *
 * A line of another kind is what something else of the program wrote there, and is kept as a line of the log; so is
 * what the program wrote last without ending the line. A program that does not write the first line, or that tells
 * another version of the format or another driver than the one it was asked for, is not read.
 */

/// The name of the option, without its dashes: "probe-driver"
extern const char *const DriverProbeArg;

/// Tells if the arguments of the program (the first one is the program) have --probe-driver=<driver> or
/// --probe-driver <driver>, and the driver it names. To ask before the tool does anything else.
bool findDriverProbeArg(const std::vector<std::string> &arguments, std::string &driver);

/// The name a sound driver is probed by: "sound:" and its name of getSoundDriverConfigName
std::string getSoundProbeName(TSoundDriver driver);

/**
 * The whole of a program that was started with --probe-driver: creates the driver (a name of
 * getDriver3DConfigName), writes its video modes, starts its display, writes its report to the standard output, and
 * ends the program: it does not return. For the name of a sound driver (getSoundProbeName) it loads the library of
 * that driver, and writes whether it loads. No window is shown, no message box, and no file is written: no log, no
 * configuration, no lock. Nothing is released at the end: the program ends as it is once all is written, so that
 * nothing of the end of a driver can spoil what it told.
 * To call first in the program, before anything of NeL is used.
 */
int runDriverProbe(const std::string &driver);

struct CGameVideoDevice;

/// What is known of a driver on this computer
struct CDriverProbeResult
{
	enum TState
	{
		/// Nothing tells whether the driver starts: it is not installed, nothing was started for it, or the check
		/// could not be done; Failure says why when there is a reason ("Not checked: ...")
		NotProbed = 0,
		/// The program that probes it runs
		Checking,
		/// The driver set its display: Report is what it told. For a sound driver: its library loads.
		Started,
		/// The driver refused its display, or the program that probes it ended before the driver had its display
		/// or was stopped: Failure says which, and Report and LastLines have what is known. For a sound driver:
		/// its library does not load.
		DoesNotStart
	};

	CDriverProbeResult()
	    : State(NotProbed)
	    , Complete(false)
	    , HasVideoModes(false)
	    , Answered(false)
	{
	}

	TState State;
	/// The driver that was asked for (getDriver3DConfigName), empty when any driver is taken (the tests)
	std::string Driver;
	/// What the driver told. After a display that was refused, what it chose before it gave up.
	NL3D::CDriverReport Report;
	/// Why the driver does not start, or why it was not checked, in English: what the driver said, or what became
	/// of the program that probed it
	std::string Failure;
	/// The last lines the driver logged, for a program that ended without a report
	std::vector<std::string> LastLines;
	/// The program wrote its last line: all it has to tell is there
	bool Complete;
	/// The video modes of the driver are known: VideoModes has them, the mode the client chooses first
	/// (buildVideoModes). They come long before the rest, and stay when the driver then does not start.
	bool HasVideoModes;
	std::vector<CVideoMode> VideoModes;

	/// \name What is read of the program, until it is done
	// @{
	/// The program wrote its first line, which tells that it is a probe: what a program writes without it is not
	/// read as the lines of one
	bool Answered;
	/// The program is not one this tool reads: why
	std::string ProtocolError;
	/// The program tells that it does not start the display on this system: why
	std::string NotChecked;
	/// The modes read so far
	std::vector<CVideoMode> PendingVideoModes;
	// @}
};

/// \name What the program that probes wrote, for CDriverProbes and for the tests
// @{
/// Takes one line of the output of the program
void readDriverProbeLine(CDriverProbeResult &result, const std::string &line);
/// The program ended (with an exit code, or by a signal of the system: exited is false and exitCode the signal), or
/// was stopped after timeout milliseconds: sets the state and the failure. With a result that is complete, what
/// became of the program does not matter.
void endDriverProbe(CDriverProbeResult &result, bool exited, uint32 exitCode, bool timedOut, uint timeout);
// @}

/**
 * The probes of the drivers that are installed, each a program of its own that runs in the background.
 * update() is called now and then (a timer of the tool) and tells when something new is known. It never waits for a
 * program, nor does anything else here but wait(): a program that does not end when it is told to is left to the
 * system. The programs that still run when this object goes are ended, and so are they when the tool ends in any
 * other way (Windows, Linux).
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

	/// Starts the program of the tool once for each 3D driver that is installed, and once for each sound driver
	/// that is installed, where the drivers are libraries
	void start(const CStartup &startup, const CHardware &hardware);
	/// Starts a program for one driver, with the arguments it takes before the option of the probe. For the tests.
	void startOne(TDriver3D driver, const std::string &program, const std::vector<std::string> &arguments, uint timeout);
	void startOneSound(TSoundDriver driver, const std::string &program, const std::vector<std::string> &arguments, uint timeout);

	/// Reads what the programs wrote, and looks whether they ended or run for too long. Does not wait.
	/// True when something new is known: the video modes of a driver, or its result.
	bool update();
	/// No program is read any more: every result is there
	bool isFinished() const;
	/// Nothing is left for update() to do: every result is there, and every program the tool was done with is gone.
	/// The timer of a tool stops then.
	bool isIdle() const;
	/// Waits until every result is there: at most as long as a probe may take. For a tool that needs every result
	/// before it goes on (the pages rendered into pictures).
	void wait();
	/// Ends the programs that run, without waiting for them; their drivers are told as not probed
	void stop();

	/// For Driver3DAuto and Driver3DOther, a result that is not probed
	const CDriverProbeResult &getResult(TDriver3D driver) const;
	/// Whether the library of a sound driver loads: started when it does, does not start with the reason when it
	/// does not. For SoundDriverAuto and SoundDriverOther, and in a build that has the drivers linked in, a result
	/// that is not probed.
	const CDriverProbeResult &getSoundResult(TSoundDriver driver) const;
	/// The result that has the video modes the display page offers for a driver: its own, and for Auto, or without
	/// a driver (Driver3DOther), the one of the driver the client takes for Auto
	const CDriverProbeResult &getVideoModeResult(TDriver3D driver, const CHardware &hardware) const;
	/// The graphics card the game renders on, as the probes tell it (buildGameVideoDevice): the one of the driver
	/// the client takes for Auto first, then those of the other drivers that are installed
	void getGameVideoDevice(const CHardware &hardware, CGameVideoDevice &device) const;

private:
	CDriverProbes(const CDriverProbes &);
	CDriverProbes &operator=(const CDriverProbes &);

	struct CProcess;

	/// The programs are kept by slots: those of the 3D drivers first, then those of the sound drivers
	enum
	{
		SlotCount = Driver3DCount + SoundDriverCount
	};

	void startSlot(uint slot, const std::string &name, const std::string &program, const std::vector<std::string> &arguments, uint timeout);
	bool readOutput(uint slot, bool atEnd);
	void finishResult(uint slot, bool exited, uint32 exitCode, bool timedOut);
	void leaveProcess(uint slot, bool end);
	void updateLeaving();
	static void closeProcess(CProcess *process, bool end);

	CDriverProbeResult m_Results[SlotCount];
	CProcess *m_Processes[SlotCount];
	/// The programs the tool is done with, and that may still run
	std::vector<CProcess *> m_Leaving;
	std::string m_Desktop;
};

/**
 * The video modes the display page lists for the driver that is selected, and the place of the mode of the settings
 * among them. The same in both tools:
 * - while the driver is checked and has not told its modes: the mode the client chooses (Auto) and the mode of the
 *   settings, which is selected;
 * - once it has: its modes; the mode of the settings is selected when the driver has it, else nothing is;
 * - a driver that does not get to tell them has the mode the client chooses alone.
 * The mode of the settings is not changed by any of this: it stays until the player selects another one.
 */
struct CVideoModeList
{
	CVideoModeList()
	    : Selected(-1)
	    , Pending(false)
	{
	}

	std::vector<CVideoMode> Modes;
	/// The place in Modes of the mode of the settings, -1 when it is not one of them
	sint Selected;
	/// The modes of the driver are not known yet
	bool Pending;
};
void buildVideoModeList(const CDriverProbeResult &result, const CVideoMode &mode, CVideoModeList &list);
/// Tells in the log what the display page lists for a driver. The tools call it when the list they show changes.
void logVideoModeList(TDriver3D driver, const CVideoModeList &list);

/**
 * The graphics card the game renders on, for the system information page. The probes run on the card the game runs
 * on, so the probe of the driver the client takes for Auto tells it: the adapter and the version of its driver for
 * Direct3D, the renderer for an OpenGL driver, with the version of the driver as the Direct3D probe has it when that
 * one names the same device, else as the OpenGL driver tells it. While that probe runs, the device is the text of
 * that state. A driver that does not start tells nothing: the next probe that names a card does, those of the OpenGL
 * drivers before the one of Direct3D. Without any, the card of the game is not known, and the primary display adapter
 * of the system is told as that, not as the card of the game.
 */
struct CGameVideoDevice
{
	CGameVideoDevice()
	    : Checking(false)
	{
	}

	/// The probe that tells runs still: Device is "Checking..." in the language that is loaded
	bool Checking;
	/// The card as a probe names it, with "(software renderer)" after it for a renderer that is no card; when no
	/// probe names one, the text that says that it is not known (a driver was tried and did not start), or that
	/// nothing was checked
	std::string Device;
	std::string DriverVersion;
	/// The primary display adapter of the system, when it is another device than the one the game renders on (a
	/// computer with two graphics cards), or when the card of the game is not known; empty when it is the same one,
	/// and while the probe runs
	std::string PrimaryAdapter;
};
/// Tells if two names are of the same device, whatever the case and the spaces: the same name, or one is the other
/// with more after it that starts with "/", " (" or "," (a renderer of OpenGL is the name of the adapter with more
/// after it; "RTX 3060 Ti" is not "RTX 3060"). Of a renderer of ANGLE, the adapter it names is compared.
bool isSameVideoDevice(const std::string &name, const std::string &other);
/// Tells if a name is one of a renderer that draws on the processor
bool isSoftwareRenderer(const std::string &name);
/// What the probes tell of the card, in the order they are asked
void buildGameVideoDevice(const CHardware::CSystemInfo &system, const std::vector<std::pair<TDriver3D, const CDriverProbeResult *> > &results, CGameVideoDevice &device);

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
/// it does not (or why it was not checked), then under a title each: what the driver draws through, what the game
/// gets, what the device can do, its limits, what the driver chose, and the extensions. A line of the report is
/// "label: value", with the reason under it. The lines are broken here, at a length that fits the box of the pages
/// (DriverReportLineLength columns: a wide character of East Asia takes two), so that the two tools have the same lines.
std::string getDriverReportText(const CDriverProbeResult &result);
const uint DriverReportLineLength = 52;
/// The label of a sound driver on the sound page: its name, with a note after it when its library does not load
std::string getSoundDriverLabel(TSoundDriver driver, const CDriverProbeResult &result);
// @}

} /* namespace CLIENT_CONFIG */

#endif /* #ifndef CLIENT_CONFIG_COMMON_DRIVER_PROBE_H */

/* end of file */
