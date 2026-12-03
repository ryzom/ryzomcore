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

#ifndef NL_DRIVER_REPORT_H
#define NL_DRIVER_REPORT_H

#include "nel/misc/types_nl.h"

#include <string>
#include <vector>

namespace NL3D {

/**
 * One line of the report of a 3D driver (see CDriverReport)
 */
struct CDriverReportEntry
{
	enum TKind
	{
		/// What the driver draws through: the driver, the device and its software, with their versions
		Identity = 0,
		/// What the application gets with this driver: a part of the rendering that is there or not, or that is
		/// done another way. The reason says why when it is missing or slower.
		Feature,
		/// What the device and the driver can do
		Capability,
		/// A number that bounds what is drawn
		Limit,
		/// What the driver chose for its display where it has more than one way, also to go around a fault of a
		/// device, with the reason of the choice
		Decision,
		KindCount
	};

	CDriverReportEntry()
	    : Kind(Capability)
	{
	}

	TKind Kind;
	/// Names the line for programs, and stays the same between versions: lower case words with underscores
	/// ("buffer_mode")
	std::string Key;
	/// What the line is about, in English
	std::string Label;
	/// In English. A line that says whether something is there has "yes" or "no".
	std::string Value;
	/// Why the value is what it is, in English; may be empty
	std::string Reason;
};

/**
 * What a 3D driver tells of itself, for the user and for those who help them: what it draws through, what the
 * application gets with it, what the device can do, its limits, and what the driver chose for its display with the
 * reason of each choice. IDriver::getDriverReport fills it.
 *
 * The texts are English, as the log of the driver is. The keys are what a program reads.
 *
 * The report has a text form of one line for each of its lines, with tabs between the fields, which stays readable
 * by later versions: toText and fromText.
 */
class CDriverReport
{
public:
	enum TDisplayState
	{
		/// No display was set since the driver was created or released
		DisplayNotSet = 0,
		/// The display is set: the driver draws
		DisplayStarted,
		/// The driver refused the display it was last asked for; DisplayFailure says why
		DisplayRefused,
		DisplayStateCount
	};

	CDriverReport();

	void clear();

	/// \name What the report has
	// @{
	TDisplayState DisplayState;
	/// Why the display was refused, in English. Empty when the driver only said so in its log.
	std::string DisplayFailure;
	/// In the order they were added: by kind, then as the driver tells them
	std::vector<CDriverReportEntry> Entries;
	/// The extensions of the graphics API that the context of the display has, sorted, each once. Empty for a
	/// driver whose API has none.
	std::vector<std::string> Extensions;
	// @}

	/// \name Filling
	// @{
	/// Adds a line. A line that has the key already is replaced where it is.
	void add(CDriverReportEntry::TKind kind, const char *key, const char *label, const std::string &value, const std::string &reason = std::string());
	/// Adds a line that says whether something is there: "yes" or "no"
	void addYesNo(CDriverReportEntry::TKind kind, const char *key, const char *label, bool value, const std::string &reason = std::string());
	/// Adds a line with a number
	void addNumber(CDriverReportEntry::TKind kind, const char *key, const char *label, uint value, const std::string &reason = std::string());
	/// Gives the line of a key its reason. Nothing happens when there is no such line.
	void setReason(const char *key, const std::string &reason);
	/// Sets the extensions from lists of names separated by spaces; they are sorted, and each is kept once
	void setExtensions(const std::vector<std::string> &lists);
	// @}

	/// \name Reading
	// @{
	/// The line of a key, nullptr when there is none
	const CDriverReportEntry *find(const std::string &key) const;
	/// The value of the line of a key, empty when there is none
	std::string getValue(const std::string &key) const;
	/// True when the line of the key says "yes"
	bool isYes(const std::string &key) const;
	// @}

	/// \name Text form
	// @{
	/** The report as text, one line for each line of the report:
	 *
	 *     display <tab> not_set | started | refused <tab> why it was refused
	 *     identity | feature | capability | limit | decision <tab> key <tab> label <tab> value <tab> reason
	 *     extension <tab> name
	 *     driver_report_end
	 *
	 * A tab, a line break and a backslash inside a field are written \t, \n and \\. The last line tells that the
	 * report is whole.
	 */
	std::string toText() const;
	/// Adds what a text of toText has to the report. A line of a kind this version does not know is left out, and
	/// so is a display state it does not know. Returns true for a whole report: a text with its display line and
	/// its last line. A text that was cut is not one, whatever it has.
	bool fromText(const std::string &text);
	/// Reads one line of the text form. False for a line that is not one of a report, or that this version does not
	/// know. No more lines are taken than a report can have (MaxTextEntries, MaxTextExtensions).
	bool addTextLine(const std::string &line);
	/// The last line of the text form
	static const char *getEndLine();
	enum
	{
		MaxTextEntries = 1024,
		MaxTextExtensions = 8192
	};

	/// "identity", "feature", "capability", "limit", "decision"
	static const char *getKindName(CDriverReportEntry::TKind kind);
	/// "not_set", "started", "refused"
	static const char *getDisplayStateName(TDisplayState state);
	/// A field of the text form: with the tabs, the line breaks and the backslashes written out
	static std::string escapeField(const std::string &field);
	static std::string unescapeField(const std::string &field);
	/// A line of text without the line end and the spaces at its end
	static std::string trimLineEnd(const std::string &line);
	// @}

private:
	CDriverReportEntry *findEntry(const std::string &key);
};

} // NL3D

#endif // NL_DRIVER_REPORT_H

/* end of driver_report.h */
