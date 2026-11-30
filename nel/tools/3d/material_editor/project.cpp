/**
 * \file project.cpp
 * \brief The project the editor works in: its root and its graphics folder, found from the file that
 * is opened, or stated on the command line.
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

/// The rule and the ways out, for every message about a file without a project.
const char *s_RootRule = "The project root of a file is the nearest folder above it that holds a '.nel' folder, and the models of the project "
                         "lie in its graphics folder '<root>/graphics'. Open a file of a project's graphics folder, or start the editor with "
                         "--root <project folder> or --graphics <graphics folder> for a layout without '.nel'.";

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

QString native(const QString &path)
{
	return QDir::toNativeSeparators(path);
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

bool CProject::samePath(const QString &a, const QString &b)
{
	if (a.isEmpty() || b.isEmpty())
		return false;
	return normalisePath(a).compare(normalisePath(b), pathCase()) == 0;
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

CProject CProject::ofFile(const QString &file)
{
	return ofFile(file, realFileSystem());
}

CProject CProject::ofFile(const QString &file, const SFileSystem &fileSystem)
{
	CProject project;
	project.m_FoundFrom = normalisePath(QDir(fileSystem.CurrentDirectory).absoluteFilePath(file));
	const QString shown = native(project.m_FoundFrom);
	if (file.isEmpty() || !fileSystem.Exists(project.m_FoundFrom))
	{
		project.m_Problem = QString("'%1' does not exist.").arg(shown);
		return project;
	}
	const QString root = findRoot(project.m_FoundFrom, fileSystem);
	if (root.isEmpty())
	{
		project.m_Problem = QString("'%1' is in no project: no folder above it holds a '.nel' folder. %2").arg(shown, s_RootRule);
		return project;
	}
	const QString graphics = graphicsOfRoot(root);
	QString relative;
	if (!insideFolder(graphics, project.m_FoundFrom, relative))
	{
		project.m_Root = root;
		project.m_Problem = QString("'%1' is in the project '%2' (the folder above it that holds '.nel'), but not in its graphics folder '%3'%4: the "
		                            "editor opens the models of a project's graphics folder. %5")
		                        .arg(shown, native(root), native(graphics), fileSystem.IsDirectory(graphics) ? QString() : QString(", which does not exist"),
		                            s_RootRule);
		return project;
	}
	project.m_Root = root;
	project.m_Graphics = graphics;
	return project;
}

CProject CProject::stated(const QString &rootOption, const QString &graphicsOption)
{
	return stated(rootOption, graphicsOption, realFileSystem());
}

CProject CProject::stated(const QString &rootOption, const QString &graphicsOption, const SFileSystem &fileSystem)
{
	const auto absolute = [&fileSystem](const QString &path) { return normalisePath(QDir(fileSystem.CurrentDirectory).absoluteFilePath(path)); };
	CProject project;
	project.m_Stated = true;
	if (rootOption.isEmpty() && graphicsOption.isEmpty())
	{
		project.m_Problem = "No project is stated: give --root <project folder> or --graphics <graphics folder>.";
		return project;
	}
	if (!rootOption.isEmpty())
	{
		const QString start = absolute(rootOption);
		if (!fileSystem.Exists(start))
		{
			project.m_Problem = QString("The folder '%1' given with --root does not exist.").arg(native(start));
			return project;
		}
		project.m_Root = findRoot(start, fileSystem);
		if (project.m_Root.isEmpty() && graphicsOption.isEmpty())
		{
			project.m_Problem = QString("No folder from '%1' (--root) upward holds a '.nel' folder: the project root is the folder that holds '.nel'. Pass "
			                            "the project folder with --root, or the graphics folder with --graphics for a layout without '.nel'.")
			                        .arg(native(start));
			return project;
		}
	}
	if (!graphicsOption.isEmpty())
	{
		project.m_Graphics = absolute(graphicsOption);
		if (!fileSystem.IsDirectory(project.m_Graphics))
		{
			project.m_Problem = QString("The graphics folder '%1' given with --graphics is not a folder.").arg(native(project.m_Graphics));
			project.m_Graphics.clear();
			return project;
		}
		// the project the graphics folder lies in, for its build workspace; none for a bare checkout
		if (rootOption.isEmpty())
			project.m_Root = findRoot(project.m_Graphics, fileSystem);
		return project;
	}
	project.m_Graphics = graphicsOfRoot(project.m_Root);
	if (!fileSystem.IsDirectory(project.m_Graphics))
	{
		project.m_Problem = QString("The project root '%1' has no graphics folder: '%2' does not exist. Check out the graphics into it, or pass "
		                            "--graphics <graphics folder>.")
		                        .arg(native(project.m_Root), native(project.m_Graphics));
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
	return project;
}

bool CProject::sameAs(const CProject &other) const
{
	return m_Root.compare(other.m_Root, pathCase()) == 0 && m_Graphics.compare(other.m_Graphics, pathCase()) == 0;
}

bool CProject::admits(const QString &file, QString &reason) const
{
	if (!isValid())
	{
		reason = m_Problem.isEmpty() ? QString("There is no project to open '%1' in.").arg(native(file)) : m_Problem;
		return false;
	}
	if (containsPath(file))
		return true;
	if (m_Stated)
		reason = QString("'%1' is outside the graphics folder '%2' that --root or --graphics state for this run: every file the editor opens in "
		                 "this run lies there. Start the editor without --root and --graphics to open the files of other projects (the project of "
		                 "a file is then found from it).")
		             .arg(native(normalisePath(file)), native(m_Graphics));
	else
		reason = QString("'%1' is outside the graphics folder '%2' of the project.").arg(native(normalisePath(file)), native(m_Graphics));
	return false;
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

QString CProject::displayPath(const QString &path) const
{
	QString relative;
	if (insideFolder(m_Graphics, path, relative) && !relative.isEmpty())
		return native(relative);
	if (insideFolder(m_Root, path, relative) && !relative.isEmpty())
		return native(relative);
	return native(path);
}
