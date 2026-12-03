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

#include "cfg_file.h"

#include "nel/misc/common.h"
#include "nel/misc/debug.h"
#include "nel/misc/file.h"
#include "nel/misc/i18n.h"
#include "nel/misc/path.h"

#include <cerrno>
#include <cmath>
#include <cstring>

using namespace NLMISC;

namespace CLIENT_CONFIG {

namespace {

/// How long a tool waits for the lock of client.cfg, which a client holds only while it reads or writes the file
const uint32 s_LockTimeoutMs = 10000;

/// The lock the clients of a directory take around their reads and writes of client.cfg (CClientConfig::init)
void lockConfigFile(CFileLock &lock, const std::string &fileName, const char *action)
{
	std::string lockFileName = fileName + ".lock";
	if (lock.lock(lockFileName, s_LockTimeoutMs) != CFileLock::Locked)
		nlwarning("'%s' is %s without its lock '%s' (%s): a client of the directory may be writing it", fileName.c_str(), action, lockFileName.c_str(), lock.getError().c_str());
}

bool isNumber(const CConfigFile::CVar &var)
{
	return var.Type == CConfigFile::CVar::T_INT || var.Type == CConfigFile::CVar::T_REAL;
}

} /* anonymous namespace */

CCfgFile::CCfgFile()
    : m_File(new CConfigFile())
    , m_Default(new CConfigFile())
{
}

CCfgFile::~CCfgFile()
{
	delete m_File;
	delete m_Default;
}

bool CCfgFile::create(const std::string &fileName, const std::string &defaultFileName, std::string &error)
{
	std::string directory = CFile::getPath(fileName);
	if (!directory.empty() && !CFile::isDirectory(directory) && !CFile::createDirectoryTree(directory))
	{
		error = toString("Can't create the directory '%s' for the configuration file '%s'", directory.c_str(), fileName.c_str());
		return false;
	}

	FILE *fp = nlfopen(fileName, "w");
	if (fp == nullptr)
	{
		error = toString("Can't create the configuration file '%s': %s", fileName.c_str(), strerror(errno));
		return false;
	}

	// the full path of the root file
	fprintf(fp, "RootConfigFilename   = \"%s\";\n", defaultFileName.c_str());

	// the language of the system, when the game has it (as the client does for a new file)
	std::string lang = CI18N::getSystemLanguageCode();
	if (CI18N::isLanguageCodeSupported(lang))
		fprintf(fp, "LanguageCode         = \"%s\";\n", lang.c_str());

	fclose(fp);
	nlinfo("Created '%s' with the root configuration file '%s'", fileName.c_str(), defaultFileName.c_str());
	return true;
}

bool CCfgFile::load(const std::string &fileName, std::string &error, bool useLock)
{
	m_FileName = fileName;
	m_DefaultFileName.clear();
	m_Missing.clear();
	m_MissingSet.clear();

	// nothing of an earlier load stays
	delete m_File;
	m_File = new CConfigFile();
	delete m_Default;
	m_Default = new CConfigFile();

	CFileLock lock;
	if (useLock)
		lockConfigFile(lock, fileName, "read");

	try
	{
		m_File->load(fileName);
	}
	catch (const Exception &e)
	{
		error = toString("Error reading the file '%s': %s", fileName.c_str(), e.what());
		return false;
	}

	// The root file a second time, by itself, for the values to go back to. It is found as CConfigFile finds it.
	CConfigFile::CVar *root = m_File->getVarPtr("RootConfigFilename");
	if (root == nullptr)
	{
		error = toString("The file '%s' does not say where the default configuration is: it has no RootConfigFilename. The game writes it when it starts: start the game once, or delete this file to have a new one made", fileName.c_str());
		return false;
	}
	std::string defaultFileName = root->asString();
	if (!CFile::fileExists(defaultFileName))
		defaultFileName = CPath::standardizePath(CFile::getPath(fileName)) + defaultFileName;
	defaultFileName = CPath::getFullPath(defaultFileName, false);

	try
	{
		m_Default->load(defaultFileName);
	}
	catch (const Exception &e)
	{
		error = toString("Error reading the file '%s', the default configuration of '%s': %s", defaultFileName.c_str(), fileName.c_str(), e.what());
		return false;
	}
	m_DefaultFileName = defaultFileName;
	return true;
}

bool CCfgFile::save(std::string &error)
{
	CFileLock lock;
	lockConfigFile(lock, m_FileName, "written");

	// CConfigFile::save only logs when it can't write the file
	FILE *fp = nlfopen(m_FileName, "a");
	if (fp == nullptr)
	{
		error = toString("'%s': %s", m_FileName.c_str(), strerror(errno));
		return false;
	}
	fclose(fp);

	try
	{
		m_File->save();
	}
	catch (const Exception &e)
	{
		error = toString("'%s': %s", m_FileName.c_str(), e.what());
		return false;
	}
	return true;
}

void CCfgFile::revertToDefault()
{
	// The loop of the original tool: every variable client.cfg has, whose value is a number or a string in both
	// files, gets the value of the root file
	uint count = m_File->getNumVar();
	for (uint i = 0; i < count; ++i)
	{
		CConfigFile::CVar *dst = m_File->getVar(i);
		if (dst->Root)
			continue;

		// bound to the texture set that is installed
		if (dst->Name == "HDTextureInstalled")
			continue;

		CConfigFile::CVar *src = m_Default->getVarPtr(dst->Name);
		if (src == nullptr)
			continue;

		if (src->Comp || dst->Comp)
		{
			// a list goes back whole (the original tool changed its first value only)
			if (!(*dst == *src))
			{
				dst->Type = src->Type;
				dst->Comp = src->Comp;
				dst->IntValues = src->IntValues;
				dst->RealValues = src->RealValues;
				dst->StrValues = src->StrValues;
				dst->Root = false;
			}
		}
		else if (isNumber(*src) && isNumber(*dst))
		{
			// with the type of the root file: an integer written by hand where the game has a real number goes too
			if (src->Type == CConfigFile::CVar::T_INT)
			{
				if (dst->Type != src->Type || dst->asInt() != src->asInt())
					dst->forceAsInt(src->asInt());
			}
			else
			{
				if (dst->Type != src->Type || dst->asDouble() != src->asDouble())
					dst->forceAsDouble(src->asDouble());
			}
		}
		else if (src->Type == CConfigFile::CVar::T_STRING && dst->Type == CConfigFile::CVar::T_STRING)
		{
			if (dst->asString() != src->asString())
				dst->setAsString(src->asString());
		}
	}
}

CConfigFile::CVar *CCfgFile::getVar(const char *key)
{
	CConfigFile::CVar *var = m_File->getVarPtr(key);
	if (var == nullptr || var->Comp)
	{
		nlwarning("The variable '%s' is neither in '%s' nor in its default configuration '%s'", key, m_FileName.c_str(), m_DefaultFileName.c_str());
		if (m_MissingSet.insert(key).second)
			m_Missing.push_back(key);
		return nullptr;
	}
	return var;
}

sint32 CCfgFile::getInt(const char *key)
{
	CConfigFile::CVar *var = getVar(key);
	return var ? var->asInt() : 0;
}

float CCfgFile::getFloat(const char *key)
{
	CConfigFile::CVar *var = getVar(key);
	return var ? var->asFloat() : 0.0f;
}

std::string CCfgFile::getString(const char *key)
{
	CConfigFile::CVar *var = getVar(key);
	return var ? var->asString() : std::string();
}

void CCfgFile::setInt(const char *key, sint32 value)
{
	CConfigFile::CVar *var = getVar(key);
	if (var == nullptr)
		return;
	if (var->Type != CConfigFile::CVar::T_INT)
		var->forceAsInt(value);
	else if (var->asInt() != value)
		var->setAsInt(value);
}

void CCfgFile::setFloat(const char *key, float value)
{
	CConfigFile::CVar *var = getVar(key);
	if (var == nullptr)
		return;
	if (var->Type != CConfigFile::CVar::T_REAL)
		var->forceAsDouble(value);
	else if (fabs(var->asFloat() - value) > 0.000001f)
		var->setAsFloat(value);
}

void CCfgFile::setString(const char *key, const std::string &value)
{
	CConfigFile::CVar *var = getVar(key);
	if (var == nullptr)
		return;
	if (var->Type != CConfigFile::CVar::T_STRING)
		var->forceAsString(value);
	else if (var->asString() != value)
		var->setAsString(value);
}

bool CCfgFile::exists(const char *key)
{
	return m_File->getVarPtr(key) != nullptr;
}

sint32 CCfgFile::getOptionalInt(const char *key, sint32 defaultValue)
{
	CConfigFile::CVar *var = m_File->getVarPtr(key);
	return (var && !var->Comp) ? var->asInt() : defaultValue;
}

void CCfgFile::getOptionalStrings(const char *key, std::vector<std::string> &values)
{
	values.clear();
	CConfigFile::CVar *var = m_File->getVarPtr(key);
	if (var == nullptr)
		return;
	for (uint i = 0; i < var->size(); ++i)
		values.push_back(var->asString(i));
}

std::vector<std::string> CCfgFile::takeMissingVariables()
{
	std::vector<std::string> missing;
	missing.swap(m_Missing);
	m_MissingSet.clear();
	return missing;
}

} /* namespace CLIENT_CONFIG */

/* end of file */
