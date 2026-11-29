/**
 * \file app_log.cpp
 * \brief The log of the editor: a file in the per-user NeL application directory.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 */

/*
 * Copyright (C) 2026 by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE. If not, see
 * <http://www.gnu.org/licenses/>.
 */

#include "app_log.h"

#include <nel/misc/common.h>
#include <nel/misc/debug.h>
#include <nel/misc/displayer.h>
#include <nel/misc/log.h>
#include <nel/misc/path.h>

#include <cstdio>

bool setupApplicationLog(std::string &logPath, std::string &error)
{
	// no log file of the default kind: it lands in the current directory
	NLMISC::createDebug(nullptr, false);

	const std::string directory = NLMISC::CPath::getApplicationDirectory("NeL", true);
	if (directory.empty())
	{
		error = "The per-user NeL application directory is not known on this system: the editor runs without a log file.";
		return false;
	}
	if (!NLMISC::CFile::isDirectory(directory) && !NLMISC::CFile::createDirectoryTree(directory))
	{
		error = NLMISC::toString("Cannot create the per-user NeL application directory '%s' for the log: the editor runs without a log "
		                         "file. Check the permissions of its parent.",
		    directory.c_str());
		return false;
	}
	logPath = directory + "nl_material_editor.log";
	// the displayer opens its file on the first line; check here that it can
	FILE *probe = NLMISC::nlfopen(logPath, "a");
	if (!probe)
	{
		error = NLMISC::toString("Cannot write the log '%s': the editor runs without a log file. Check the permissions of the file.",
		    logPath.c_str());
		logPath.clear();
		return false;
	}
	fclose(probe);

	static NLMISC::CFileDisplayer s_FileDisplayer;
	s_FileDisplayer.setParam(logPath, true);
	NLMISC::DebugLog->addDisplayer(&s_FileDisplayer);
	NLMISC::InfoLog->addDisplayer(&s_FileDisplayer);
	NLMISC::WarningLog->addDisplayer(&s_FileDisplayer);
	NLMISC::AssertLog->addDisplayer(&s_FileDisplayer);
	NLMISC::ErrorLog->addDisplayer(&s_FileDisplayer);
	return true;
}
