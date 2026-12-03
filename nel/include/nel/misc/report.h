// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2015  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
// Copyright (C) 2015  Laszlo KIS-ADAM (dfighter) <dfighter1985@gmail.com>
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

#ifndef NL_REPORT_H
#define NL_REPORT_H

#include "types_nl.h"

namespace NLMISC {

#if FINAL_VERSION
#define NL_REPORT_SYNCHRONOUS false
#define NL_REPORT_DEFAULT NLMISC::ReportAbort
#else
#define NL_REPORT_SYNCHRONOUS true
#define NL_REPORT_DEFAULT NLMISC::ReportBreak
#endif

enum TReportResult
{
	// See also crash_report_widget.h EReturnValue
	ReportAlwaysIgnore = 21,
	ReportIgnore = 22,
	ReportAbort = 23,
	ReportBreak = 24
};

/** Display a crash report
 *
 * \param title set the title of the report. If empty, it'll display "NeL report"
 * \param subject extended title of the report
 * \param body message displayed in the edit text box. This string will be sent to the crash report tool
 * \param synchronous use system() and wait for the crash tool exit code, passes -dev flag; otherwise return defaultResult immediately
 * \param sendReport tick the 'send report' checkbox of the -dev window (the first report of a run); ignored by a final
 *        build, whose player always chooses. Not sending is always offered.
 *
 * A report carries the body only. The crash dump (NL_CRASH_DUMP_FILE) is not part of it and stays on the machine.
 * The body is written to a file in the log directory first; when that file cannot be created, the body goes to the
 * standard error output and the log says so.
 *
 * \return the button clicked or defaultResult
 */
TReportResult report(const std::string &title, const std::string &subject, const std::string &body, bool synchronous, bool sendReport, TReportResult defaultResult);

/// Set the Url of the web service used to post crash reports to. String is copied
void setReportPostUrl(const char *postUrl);

/// Whether report() starts the crash report tool, a window of its own, for an application with windows (true by
/// default). Off, a report is the file in the log directory only: for an application whose windows must not show on
/// the desktop shown. A fatal error then ends the program after its report, as it does wherever the tool does not ask,
/// and an error or a failed assert is not copied to the clipboard. Kept in the environment, as the report post url is,
/// so that the modules of the process share it; a program that launchProgram starts on Windows does not inherit it
/// (on Unix it does).
void setReportToolEnabled(bool enabled);
bool isReportToolEnabled();

} // NLMISC

#endif // NL_REPORT_H

/* End of report.h */
