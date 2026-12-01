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

#ifndef CLIENT_CONFIG_COMMON_TEST_FILES_H
#define CLIENT_CONFIG_COMMON_TEST_FILES_H

#include "nel/misc/types_nl.h"

#include <string>

namespace CLIENT_CONFIG {
class CCfgFile;
}

/// An empty directory of that name for the files of a test, under the scratch directory of the build tree; with a
/// slash at the end
std::string makeTestDirectory(const std::string &name);

void writeTestFile(const std::string &fileName, const std::string &content);
std::string readTestFile(const std::string &fileName);

/// A default configuration with every variable the tools read (the values are those of the tests, not the ones
/// the game ships)
std::string getTestDefaultConfig();

/// Makes client_default.cfg (getTestDefaultConfig) and a client.cfg that refers to it, followed by the lines given,
/// in a new directory of that name. Returns the name of client.cfg.
std::string makeTestConfig(const std::string &name, const std::string &clientLines);

/// The same, loaded
void loadTestConfig(CLIENT_CONFIG::CCfgFile &config, const std::string &name, const std::string &clientLines);

/// Saves the configuration and loads it again from its file, into another object
void reloadTestConfig(CLIENT_CONFIG::CCfgFile &config, CLIENT_CONFIG::CCfgFile &reloaded);

#endif /* #ifndef CLIENT_CONFIG_COMMON_TEST_FILES_H */

/* end of file */
