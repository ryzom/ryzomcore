/**
 * \file ut_pipeline_scratch.h
 * \brief Scratch directory trees for the pipeline tests: created under the build tree, removed
 * after each test.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 */

/*
 * Copyright (C) 2026  by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE.  If not, see
 * <http://www.gnu.org/licenses/>.
 */

#ifndef NL_UT_PIPELINE_SCRATCH_H
#define NL_UT_PIPELINE_SCRATCH_H

#include <nel/misc/types_nl.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#ifndef NL_OS_WINDOWS
#include <sys/wait.h>
#endif

#ifndef NEL_UNIT_SCRATCH
#error NEL_UNIT_SCRATCH must name a scratch directory under the build tree
#endif

namespace NLUTPIPELINE {

/// Removes a directory and everything under it.
inline void removeTree(const std::string &dir)
{
	if (!NLMISC::CFile::isDirectory(dir))
		return;
	std::vector<std::string> files, dirs;
	NLMISC::CPath::getPathContent(dir, true, false, true, files, nullptr, true);
	for (size_t i = 0; i < files.size(); ++i)
		NLMISC::CFile::deleteFile(files[i]);
	NLMISC::CPath::getPathContent(dir, true, true, false, dirs, nullptr, true);
	// Deepest first
	std::sort(dirs.begin(), dirs.end());
	for (size_t i = dirs.size(); i > 0; --i)
		NLMISC::CFile::deleteDirectory(dirs[i - 1]);
	NLMISC::CFile::deleteDirectory(dir);
}

/// The nearest folder above dir that holds a '.nel' folder or a 'nel.cfg' file (with a final
/// slash), empty when there is none. A build tree inside a project root puts the scratch folders
/// inside that project: what a test expects of a folder outside every project does not hold there.
inline std::string enclosingProject(const std::string &dir)
{
	std::string current = NLMISC::CPath::standardizePath(dir, true);
	for (;;)
	{
		const std::string parent = NLMISC::CFile::getPath(current.substr(0, current.size() - 1));
		if (parent.empty() || parent.size() >= current.size())
			return std::string();
		if (NLMISC::CFile::isDirectory(parent + ".nel") || NLMISC::CFile::fileExists(parent + "nel.cfg"))
			return parent;
		current = parent;
	}
}

/// A fresh scratch directory NEL_UNIT_SCRATCH/<name>/, removed by the destructor.
class CScratchDir
{
public:
	explicit CScratchDir(const std::string &name)
	{
		m_Dir = NLMISC::CPath::standardizePath(std::string(NEL_UNIT_SCRATCH) + name, true);
		removeTree(m_Dir);
		NLMISC::CFile::createDirectoryTree(m_Dir);
	}
	~CScratchDir() { removeTree(m_Dir); }

	/// With a final slash.
	const std::string &dir() const { return m_Dir; }

	/// Creates a directory (and its parents) under the scratch directory; returns its path.
	std::string mkdir(const std::string &rel) const
	{
		std::string p = NLMISC::CPath::standardizePath(m_Dir + rel, true);
		NLMISC::CFile::createDirectoryTree(p);
		return p;
	}

	/// Writes a file (its directories are created); returns its path.
	std::string write(const std::string &rel, const std::string &content) const
	{
		std::string p = m_Dir + rel;
		NLMISC::CFile::createDirectoryTree(NLMISC::CFile::getPath(p));
		FILE *f = NLMISC::nlfopen(p, "wb");
		if (f)
		{
			if (!content.empty())
				fwrite(content.data(), 1, content.size(), f);
			fclose(f);
		}
		return p;
	}

private:
	std::string m_Dir;
};

/// Runs a program (the path of a tool) with arguments as one command line; returns its exit code, output receives
/// what it wrote (stdout and stderr).
inline int runProgram(const std::string &program, const std::string &arguments, std::string &output)
{
#ifdef NL_OS_WINDOWS
	const std::string command = "\"\"" + program + "\" " + arguments + " 2>&1\"";
	FILE *child = _popen(command.c_str(), "r");
#else
	const std::string command = "'" + program + "' " + arguments + " 2>&1";
	FILE *child = popen(command.c_str(), "r");
#endif
	if (!child)
		return -1;
	char buffer[512];
	while (fgets(buffer, sizeof(buffer), child))
		output += buffer;
#ifdef NL_OS_WINDOWS
	return _pclose(child);
#else
	const int status = pclose(child);
	return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}

} /* namespace NLUTPIPELINE */

#endif /* NL_UT_PIPELINE_SCRATCH_H */

/* end of file */
