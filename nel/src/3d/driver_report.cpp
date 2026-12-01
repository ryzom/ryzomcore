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

#include "std3d.h"
#include "nel/3d/driver_report.h"

#include <algorithm>

#include "nel/misc/common.h"
#include "nel/misc/string_common.h"

#ifdef DEBUG_NEW
#define new DEBUG_NEW
#endif

namespace NL3D {

namespace {

const char *const s_KindNames[CDriverReportEntry::KindCount] = { "identity", "feature", "capability", "limit", "decision" };
const char *const s_DisplayStateNames[CDriverReport::DisplayStateCount] = { "not_set", "started", "refused" };
const char *const s_DisplayLine = "display";
const char *const s_ExtensionLine = "extension";

/// The fields of a line of the text form, as they are written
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

} // anonymous namespace

// ***************************************************************************
CDriverReport::CDriverReport()
    : DisplayState(DisplayNotSet)
{
}

// ***************************************************************************
void CDriverReport::clear()
{
	DisplayState = DisplayNotSet;
	DisplayFailure.clear();
	Entries.clear();
	Extensions.clear();
}

// ***************************************************************************
CDriverReportEntry *CDriverReport::findEntry(const std::string &key)
{
	for (size_t i = 0; i < Entries.size(); ++i)
	{
		if (Entries[i].Key == key)
			return &Entries[i];
	}
	return nullptr;
}

// ***************************************************************************
const CDriverReportEntry *CDriverReport::find(const std::string &key) const
{
	for (size_t i = 0; i < Entries.size(); ++i)
	{
		if (Entries[i].Key == key)
			return &Entries[i];
	}
	return nullptr;
}

// ***************************************************************************
std::string CDriverReport::getValue(const std::string &key) const
{
	const CDriverReportEntry *entry = find(key);
	return entry ? entry->Value : std::string();
}

// ***************************************************************************
bool CDriverReport::isYes(const std::string &key) const
{
	const CDriverReportEntry *entry = find(key);
	return entry != nullptr && entry->Value == "yes";
}

// ***************************************************************************
void CDriverReport::add(CDriverReportEntry::TKind kind, const char *key, const char *label, const std::string &value, const std::string &reason)
{
	CDriverReportEntry *entry = findEntry(key);
	if (entry == nullptr)
	{
		Entries.push_back(CDriverReportEntry());
		entry = &Entries.back();
		entry->Key = key;
	}
	entry->Kind = kind;
	entry->Label = label;
	entry->Value = value;
	entry->Reason = reason;
}

// ***************************************************************************
void CDriverReport::addYesNo(CDriverReportEntry::TKind kind, const char *key, const char *label, bool value, const std::string &reason)
{
	add(kind, key, label, value ? "yes" : "no", reason);
}

// ***************************************************************************
void CDriverReport::addNumber(CDriverReportEntry::TKind kind, const char *key, const char *label, uint value, const std::string &reason)
{
	add(kind, key, label, NLMISC::toString("%u", value), reason);
}

// ***************************************************************************
void CDriverReport::setReason(const char *key, const std::string &reason)
{
	CDriverReportEntry *entry = findEntry(key);
	if (entry != nullptr)
		entry->Reason = reason;
}

// ***************************************************************************
void CDriverReport::setExtensions(const std::vector<std::string> &lists)
{
	Extensions.clear();
	for (size_t i = 0; i < lists.size(); ++i)
	{
		std::vector<std::string> names;
		NLMISC::explode(lists[i], std::string(" "), names, true);
		Extensions.insert(Extensions.end(), names.begin(), names.end());
	}
	std::sort(Extensions.begin(), Extensions.end());
	Extensions.erase(std::unique(Extensions.begin(), Extensions.end()), Extensions.end());
}

// ***************************************************************************
const char *CDriverReport::getKindName(CDriverReportEntry::TKind kind)
{
	nlassert(kind >= 0 && kind < CDriverReportEntry::KindCount);
	return s_KindNames[kind];
}

// ***************************************************************************
const char *CDriverReport::getDisplayStateName(TDisplayState state)
{
	nlassert(state >= 0 && state < DisplayStateCount);
	return s_DisplayStateNames[state];
}

// ***************************************************************************
std::string CDriverReport::escapeField(const std::string &field)
{
	std::string result;
	result.reserve(field.size());
	for (size_t i = 0; i < field.size(); ++i)
	{
		// clang-format off
		switch (field[i])
		{
		case '\\': result += "\\\\"; break;
		case '\t': result += "\\t"; break;
		case '\n': result += "\\n"; break;
		case '\r': break;
		default:   result += field[i]; break;
		}
		// clang-format on
	}
	return result;
}

// ***************************************************************************
std::string CDriverReport::unescapeField(const std::string &field)
{
	std::string result;
	result.reserve(field.size());
	for (size_t i = 0; i < field.size(); ++i)
	{
		if (field[i] != '\\' || i + 1 == field.size())
		{
			result += field[i];
			continue;
		}
		++i;
		// clang-format off
		switch (field[i])
		{
		case 't': result += '\t'; break;
		case 'n': result += '\n'; break;
		default:  result += field[i]; break;
		}
		// clang-format on
	}
	return result;
}

// ***************************************************************************
std::string CDriverReport::toText() const
{
	std::string text;
	text += s_DisplayLine;
	text += '\t';
	text += getDisplayStateName(DisplayState);
	text += '\t';
	text += escapeField(DisplayFailure);
	text += '\n';
	for (size_t i = 0; i < Entries.size(); ++i)
	{
		const CDriverReportEntry &entry = Entries[i];
		text += getKindName(entry.Kind);
		text += '\t';
		text += escapeField(entry.Key);
		text += '\t';
		text += escapeField(entry.Label);
		text += '\t';
		text += escapeField(entry.Value);
		text += '\t';
		text += escapeField(entry.Reason);
		text += '\n';
	}
	for (size_t i = 0; i < Extensions.size(); ++i)
	{
		text += s_ExtensionLine;
		text += '\t';
		text += escapeField(Extensions[i]);
		text += '\n';
	}
	return text;
}

// ***************************************************************************
bool CDriverReport::addTextLine(const std::string &line)
{
	std::string text = line;
	while (!text.empty() && (text[text.size() - 1] == '\r' || text[text.size() - 1] == '\n'))
		text.resize(text.size() - 1);

	std::vector<std::string> fields;
	splitFields(text, fields);
	if (fields[0] == s_DisplayLine)
	{
		if (fields.size() < 2)
			return false;
		for (sint i = 0; i < DisplayStateCount; ++i)
		{
			if (fields[1] == s_DisplayStateNames[i])
			{
				DisplayState = (TDisplayState)i;
				DisplayFailure = fields.size() > 2 ? unescapeField(fields[2]) : std::string();
				return true;
			}
		}
		return false;
	}
	if (fields[0] == s_ExtensionLine)
	{
		if (fields.size() < 2 || fields[1].empty())
			return false;
		std::string name = unescapeField(fields[1]);
		std::vector<std::string>::iterator it = std::lower_bound(Extensions.begin(), Extensions.end(), name);
		if (it == Extensions.end() || *it != name)
			Extensions.insert(it, name);
		return true;
	}
	for (sint i = 0; i < CDriverReportEntry::KindCount; ++i)
	{
		if (fields[0] != s_KindNames[i])
			continue;
		if (fields.size() < 4 || fields[1].empty())
			return false;
		std::string key = unescapeField(fields[1]);
		std::string label = unescapeField(fields[2]);
		add((CDriverReportEntry::TKind)i, key.c_str(), label.c_str(), unescapeField(fields[3]), fields.size() > 4 ? unescapeField(fields[4]) : std::string());
		return true;
	}
	return false;
}

// ***************************************************************************
bool CDriverReport::fromText(const std::string &text)
{
	bool hasDisplay = false;
	std::string::size_type start = 0;
	while (start < text.size())
	{
		std::string::size_type end = text.find('\n', start);
		if (end == std::string::npos)
			end = text.size();
		std::string line = text.substr(start, end - start);
		if (line.compare(0, strlen(s_DisplayLine) + 1, std::string(s_DisplayLine) + "\t") == 0)
			hasDisplay = addTextLine(line) || hasDisplay;
		else
			addTextLine(line);
		start = end + 1;
	}
	return hasDisplay;
}

} // NL3D
