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

#ifndef CLIENT_CONFIG_COMMON_CFG_FILE_H
#define CLIENT_CONFIG_COMMON_CFG_FILE_H

#include "nel/misc/types_nl.h"
#include "nel/misc/config_file.h"

#include <set>
#include <string>
#include <vector>

namespace CLIENT_CONFIG {

/**
 * client.cfg with its root configuration file (client_default.cfg), for the configuration tools.
 *
 * A value is read from client.cfg, or from the root file when client.cfg does not have it. A value that is set goes
 * into client.cfg at the next save, and only when it differs from the value read: what the player never changed
 * stays with the root file, and follows it when a later version of the game changes it.
 *
 * A variable that neither file has is a fault of the installation. It is logged, read as 0 or as an empty string,
 * never created by a set, and kept in a list (takeMissingVariables) for the tool to show.
 */
class CCfgFile
{
public:
	CCfgFile();
	~CCfgFile();

	/// Creates a client.cfg that refers to the root file, with the language of the system when the game has it
	static bool create(const std::string &fileName, const std::string &defaultFileName, std::string &error);

	/// Reads client.cfg and its root file, under the lock the clients of the directory share for it (useLock; without
	/// it, nothing is written beside the file, the lock file neither). The error is in English: the texts of the
	/// game are found through this file. Loading again, the same file or another one, forgets what was loaded.
	bool load(const std::string &fileName, std::string &error, bool useLock = true);

	/// Writes client.cfg, under the same lock
	bool save(std::string &error);

	/// Gives every variable of client.cfg the value of the root file (HDTextureInstalled stays). Nothing is saved.
	void revertToDefault();

	const std::string &getFileName() const { return m_FileName; }
	const std::string &getDefaultFileName() const { return m_DefaultFileName; }

	/// \name Variables every installation has
	// @{
	sint32 getInt(const char *key);
	float getFloat(const char *key);
	std::string getString(const char *key);
	void setInt(const char *key, sint32 value);
	void setFloat(const char *key, float value);
	void setString(const char *key, const std::string &value);
	// @}

	/// \name Variables a file may leave out
	// @{
	bool exists(const char *key);
	sint32 getOptionalInt(const char *key, sint32 defaultValue);
	void getOptionalStrings(const char *key, std::vector<std::string> &values);
	// @}

	/// The variables asked for since the last call that neither file has, each once, in the order they were asked for
	std::vector<std::string> takeMissingVariables();

private:
	CCfgFile(const CCfgFile &);
	CCfgFile &operator=(const CCfgFile &);

	NLMISC::CConfigFile::CVar *getVar(const char *key);

	/// A CConfigFile keeps its variables when it loads again: each load has new ones
	NLMISC::CConfigFile *m_File;
	NLMISC::CConfigFile *m_Default;
	std::string m_FileName;
	std::string m_DefaultFileName;
	std::vector<std::string> m_Missing;
	std::set<std::string> m_MissingSet;
};

} /* namespace CLIENT_CONFIG */

#endif /* #ifndef CLIENT_CONFIG_COMMON_CFG_FILE_H */

/* end of file */
