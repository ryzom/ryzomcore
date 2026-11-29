/**
 * \file project.cpp
 * \brief The project the editor works in: its root and its graphics folder.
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

#include "project.h"

#include <QDir>
#include <QFileInfo>

namespace {

/// The rule and the two ways out, for every message about a missing root.
const char *s_RootRule = "The project root is the nearest folder that contains a '.nel' folder, searched upward from "
                         "--root, else from the opened file or folder, else from the current directory. Start the "
                         "editor inside a project, pass --root <project folder>, or pass --graphics <graphics folder> "
                         "for a graphics folder outside a project.";

Qt::CaseSensitivity pathCase()
{
#ifdef Q_OS_WIN
	return Qt::CaseInsensitive;
#else
	return Qt::CaseSensitive;
#endif
}

/// Whether a path lies in a folder (the folder itself included), and where in it ("" for the folder).
bool insideFolder(const QString &folder, const QString &path, QString &relative)
{
	if (folder.isEmpty() || path.isEmpty())
		return false;
	const QString base = CProject::normalisePath(folder);
	const QString normalised = CProject::normalisePath(path);
	if (normalised.compare(base, pathCase()) == 0)
	{
		relative = QString("");
		return true;
	}
	const QString prefix = CProject::folderPrefix(base);
	if (!normalised.startsWith(prefix, pathCase()))
		return false;
	relative = normalised.mid(prefix.size());
	return true;
}

} // namespace

QString CProject::normalisePath(const QString &path)
{
	if (path.isEmpty())
		return QString();
	QString result = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
	// cleanPath keeps the slash of a drive or file system root only
	if (result.size() > 1 && result.endsWith('/') && !result.endsWith(":/"))
		result.chop(1);
	return result;
}

CProject::SFileSystem CProject::realFileSystem()
{
	SFileSystem fileSystem;
	fileSystem.CurrentDirectory = QDir::currentPath();
	fileSystem.Exists = [](const QString &path) { return QFileInfo::exists(path); };
	fileSystem.IsDirectory = [](const QString &path) { return QFileInfo(path).isDir(); };
	return fileSystem;
}

QString CProject::findRoot(const QString &start)
{
	return findRoot(start, realFileSystem());
}

QString CProject::findRoot(const QString &start, const SFileSystem &fileSystem)
{
	if (start.isEmpty())
		return QString();
	const QString path = normalisePath(QDir(fileSystem.CurrentDirectory).absoluteFilePath(start));
	QString dir = fileSystem.IsDirectory(path) ? path : normalisePath(QFileInfo(path).absolutePath());
	for (;;)
	{
		if (fileSystem.IsDirectory(QDir(dir).filePath(".nel")))
			return dir;
		// up by the names, where QDir::cdUp goes: not above the top of a drive, nor to a parent that is no folder
		const QString parent = normalisePath(QFileInfo(dir).absolutePath());
		if (QDir(dir).isRoot() || parent == dir || !fileSystem.IsDirectory(parent))
			return QString();
		dir = parent;
	}
}

CProject CProject::discover(const QString &openPath, const QString &rootOption, const QString &graphicsOption)
{
	return discover(openPath, rootOption, graphicsOption, realFileSystem());
}

CProject CProject::discover(const QString &openPath, const QString &rootOption, const QString &graphicsOption, const SFileSystem &fileSystem)
{
	const auto absolute = [&fileSystem](const QString &path) { return normalisePath(QDir(fileSystem.CurrentDirectory).absoluteFilePath(path)); };
	CProject project;
	QString startOption;
	if (!rootOption.isEmpty())
	{
		project.m_SearchStart = absolute(rootOption);
		startOption = "--root";
	}
	else if (!openPath.isEmpty())
	{
		project.m_SearchStart = absolute(openPath);
		startOption = "the opened path";
	}
	else
	{
		project.m_SearchStart = absolute(fileSystem.CurrentDirectory);
		startOption = "the current directory";
	}

	if (!fileSystem.Exists(project.m_SearchStart))
	{
		project.m_Problem = QString("'%1' (%2) does not exist. %3").arg(project.m_SearchStart, startOption, s_RootRule);
		return project;
	}
	project.m_Root = findRoot(project.m_SearchStart, fileSystem);

	if (!graphicsOption.isEmpty())
	{
		project.m_Graphics = absolute(graphicsOption);
		if (!fileSystem.IsDirectory(project.m_Graphics))
		{
			project.m_Problem = QString("The graphics folder '%1' given with --graphics is not a folder.").arg(project.m_Graphics);
			project.m_Graphics.clear();
		}
		return project;
	}

	if (project.m_Root.isEmpty())
	{
		project.m_Problem = QString("No project root above '%1': no folder from there upward contains a '.nel' folder. %2")
		                        .arg(project.m_SearchStart, s_RootRule);
		return project;
	}

	project.m_Graphics = graphicsOfRoot(project.m_Root);
	if (!fileSystem.IsDirectory(project.m_Graphics))
	{
		project.m_Problem = QString("The project root '%1' has no graphics folder: '%2' does not exist. Check out the graphics "
		                            "into it, or pass --graphics <graphics folder>.")
		                        .arg(project.m_Root, project.m_Graphics);
		project.m_Graphics.clear();
	}
	return project;
}

QString CProject::graphicsOfRoot(const QString &root)
{
	return root.isEmpty() ? QString() : normalisePath(childPath(root, "graphics"));
}

QString CProject::childPath(const QString &folder, const QString &name)
{
	// a folder at the top of a drive ('R:/') or of the file system ('/') ends with its separator
	return QDir(folder).filePath(name);
}

QString CProject::folderPrefix(const QString &folder)
{
	return folder.endsWith('/') ? folder : folder + "/";
}

QString CProject::relativeTo(const QString &folder, const QString &path)
{
	QString relative;
	return insideFolder(folder, path, relative) ? relative : QString();
}

CProject CProject::forFolders(const QString &root, const QString &graphics)
{
	CProject project;
	project.m_Root = normalisePath(root);
	project.m_Graphics = normalisePath(graphics);
	project.m_SearchStart = project.m_Root.isEmpty() ? project.m_Graphics : project.m_Root;
	return project;
}

bool CProject::containsPath(const QString &path) const
{
	QString relative;
	return insideFolder(m_Graphics, path, relative);
}

QString CProject::relativePath(const QString &path) const
{
	return relativeTo(m_Graphics, path);
}
