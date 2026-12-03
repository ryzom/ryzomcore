// Ryzom - MMORPG Framework <https://wiki.ryzom.dev/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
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

#include "localization.h"

#include "cfg_file.h"
#include "startup.h"

#include "nel/misc/common.h"
#include "nel/misc/debug.h"
#include "nel/misc/i18n.h"
#include "nel/misc/path.h"
#include "nel/misc/ucstring.h"

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include <set>

using namespace NLMISC;

namespace CLIENT_CONFIG {

namespace {

/// The directories a relative data path of the configuration is looked for in, as the client has them (addPaths in
/// init.cpp): the directory it runs in first
void getDirectoryPrefixes(const CStartup &startup, std::vector<std::string> &prefixes)
{
	prefixes.push_back(getClientRunPath(startup));
	prefixes.push_back(startup.StartupPath);
#if defined(NL_OS_MAC)
	// in the bundle (installer), and beside the bundle (Steam)
	prefixes.push_back(CPath::makePathAbsolute("../Resources", startup.ProgramPath, true));
	prefixes.push_back(CPath::makePathAbsolute("../../..", startup.ProgramPath, true));
#else
	prefixes.push_back(startup.ProgramPath);
#if defined(NL_OS_UNIX) && defined(RYZOM_SHARE_PREFIX)
	if (CFile::isDirectory(RYZOM_SHARE_PREFIX))
		prefixes.push_back(CPath::standardizePath(RYZOM_SHARE_PREFIX));
#endif
#endif
}

void addDataPaths(const std::vector<std::string> &paths, const std::vector<std::string> &prefixes)
{
	std::set<std::string> added;
	for (size_t j = 0; j < prefixes.size(); ++j)
	{
		for (size_t i = 0; i < paths.size(); ++i)
		{
			std::string directory = expandEnvironmentVariables(paths[i]);
			if (!directory.empty() && !prefixes[j].empty() && !CPath::isAbsolutePath(directory))
				directory = prefixes[j] + directory;
			if (!CFile::isExists(directory) || !added.insert(directory).second)
				continue;
			CPath::addSearchPath(directory, true, false);
		}
	}
}

/// The LanguageName entry of the texts of a language, without loading them as the current language
bool readLanguageName(const std::string &code, std::string &name)
{
	std::string fileName = code + ".uxt";
	if (CPath::lookup(fileName, false, false).empty())
		return false;

	ucstring text;
	CI18N::readTextFile(fileName, text);
	CI18N::removeCComment(text);

	ucstring::const_iterator first(text.begin()), last(text.end());
	while (first != last)
	{
		CI18N::skipWhiteSpace(first, last);
		std::string label;
		ucstring value;
		if (!CI18N::parseLabel(first, last, label))
			return false;
		CI18N::skipWhiteSpace(first, last);
		if (!CI18N::parseMarkedString('[', ']', first, last, value))
			return false;
		if (label == "LanguageName")
		{
			name = value.toUtf8();
			return true;
		}
		CI18N::skipWhiteSpace(first, last);
	}
	return false;
}

} /* anonymous namespace */

void addTextSearchPaths(CCfgFile &config, const CStartup &startup)
{
	std::vector<std::string> prefixes;
	getDirectoryPrefixes(startup, prefixes);

	if (config.getOptionalInt("TestConfig", 0))
	{
		std::vector<std::string> workPaths;
		workPaths.push_back("translation/work");
		addDataPaths(workPaths, prefixes);
	}

	std::vector<std::string> preDataPaths;
	config.getOptionalStrings("PreDataPath", preDataPaths);
	addDataPaths(preDataPaths, prefixes);
}

const std::vector<CLanguage> &getLanguages()
{
	static std::vector<CLanguage> s_Languages;
	if (s_Languages.empty())
	{
		const std::vector<std::string> &codes = CI18N::getLanguageCodes();
		const std::vector<std::string> &names = CI18N::getLanguageNames();
		for (size_t i = 0; i < codes.size(); ++i)
		{
			CLanguage language;
			language.Code = codes[i];
			if (!readLanguageName(codes[i], language.Name) || language.Name.empty())
				language.Name = names[i];
			s_Languages.push_back(language);
		}
	}
	return s_Languages;
}

bool loadLanguage(CCfgFile &config, const std::string &languageCode, std::string &error)
{
	std::string code = languageCode;
#if !FINAL_VERSION
	// a variable of the development builds of the client (READ_BOOL_DEV in client_cfg.cpp): a final client does not
	// read it, and neither do the tools built with it
	if (config.getOptionalInt("ForceLanguage", 0))
		code = "en";
#endif

	if (code != "en" && CPath::lookup(code + ".uxt", false, false).empty())
	{
		nlwarning("The data has no texts in the language '%s' (%s.uxt is missing), the configuration tool is in English", code.c_str(), code.c_str());
		code = "en";
	}

	if (CPath::lookup(code + ".uxt", false, false).empty())
	{
		std::vector<std::string> preDataPaths;
		config.getOptionalStrings("PreDataPath", preDataPaths);
		std::string paths;
		for (size_t i = 0; i < preDataPaths.size(); ++i)
			paths += (i ? ", " : "") + preDataPaths[i];
		error = toString("Can't find the texts of the game (%s.uxt) in the data directories of the configuration (PreDataPath: %s). The configuration tool belongs in the directory of the game", code.c_str(), paths.c_str());
		return false;
	}

	if (CI18N::getCurrentLanguageCode() != code)
		CI18N::load(code);
	return true;
}

const std::string &getText(const char *key)
{
	return CI18N::get(key);
}

std::string getAboutVersionText()
{
#ifdef RYZOM_VERSION
	return CI18N::get("uiConfigTitle") + " " + RYZOM_VERSION;
#else
	return CI18N::get("uiConfigTitle");
#endif
}

std::string getAboutCopyrightText()
{
#ifdef COPYRIGHT
	return COPYRIGHT;
#else
	return std::string();
#endif
}

std::string getMissingVariablesText(const CCfgFile &config, const std::vector<std::string> &variables)
{
	std::string text = CI18N::get("uiConfigMissingVariables") + "\n";
	for (size_t i = 0; i < variables.size(); ++i)
		text += (i ? ", " : "") + variables[i];
	text += "\n\n" + config.getFileName() + "\n" + config.getDefaultFileName();
	return text;
}

} /* namespace CLIENT_CONFIG */

/* end of file */
