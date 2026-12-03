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

#ifndef CLIENT_CONFIG_COMMON_LOCALIZATION_H
#define CLIENT_CONFIG_COMMON_LOCALIZATION_H

#include "nel/misc/types_nl.h"

#include <string>
#include <vector>

namespace CLIENT_CONFIG {

class CCfgFile;
struct CStartup;

/**
 * The texts of the configuration tools are those of the game: the uiConfig* entries of <language>.uxt, read through
 * CI18N from the data of the game. The tools are in the language of the game (LanguageCode) and change with it as
 * soon as the player chooses another one.
 */

/// A language of the game
struct CLanguage
{
	std::string Code;
	/// In the language itself (the LanguageName of its texts); the English name when the data has no texts in it
	std::string Name;
};

/// Adds the directories of PreDataPath to the search paths, as the client does before it loads its texts: each one
/// under the directory the client runs in, the directory the tool is started from and the directory of the program.
/// With TestConfig, translation/work as well (the texts being translated).
void addTextSearchPaths(CCfgFile &config, const CStartup &startup);

/// The languages of the game. The search paths are needed for their names.
const std::vector<CLanguage> &getLanguages();

/**
 * Loads the texts of a language: English with ForceLanguage (in a build that is not final, as the client), and English
 * with a warning in the log when the data has no texts in the language (as the client). False when the data has no
 * texts at all; the error is in English.
 */
bool loadLanguage(CCfgFile &config, const std::string &languageCode, std::string &error);

/// A text of the language that is loaded, in UTF-8
const std::string &getText(const char *key);

/// The lines of the About box: the name of the tool with the version of the game, and its copyright
std::string getAboutVersionText();
std::string getAboutCopyrightText();

/// The message for variables that neither client.cfg nor its default configuration has (CCfgFile), in the language
/// that is loaded
std::string getMissingVariablesText(const CCfgFile &config, const std::vector<std::string> &variables);

} /* namespace CLIENT_CONFIG */

#endif /* #ifndef CLIENT_CONFIG_COMMON_LOCALIZATION_H */

/* end of file */
