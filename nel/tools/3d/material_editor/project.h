/**
 * \file project.h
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

#ifndef NL_MATERIAL_EDITOR_PROJECT_H
#define NL_MATERIAL_EDITOR_PROJECT_H

#include <QString>

#include <functional>

/**
 * The project root is the nearest folder, from the start of the search upward, that contains a
 * directory named `.nel`; the graphics folder is `<root>/graphics`. The search starts at --root when
 * given, else at the opened file or folder, else at the current directory. --graphics names the
 * graphics folder of a layout without a project root (a bare graphics checkout, a test tree) and is
 * the only other way to set it. Nothing is created: a missing `.nel` is reported, never made.
 *
 * Paths are absolute, with forward slashes and without a trailing slash, but for a folder at the top
 * of a drive ('R:/', the project root at NeL level) or of the file system ('/').
 */
class CProject
{
public:
	/// Finds the project. `openPath` is the file or folder the editor was asked to open (may be empty),
	/// `rootOption` and `graphicsOption` are --root and --graphics (may be empty).
	static CProject discover(const QString &openPath, const QString &rootOption, const QString &graphicsOption);

	/// The nearest folder from `start` upward that contains a `.nel` directory; empty when there is none.
	static QString findRoot(const QString &start);

	/// Absolute, forward slashes, no trailing slash (but for the root of a drive, 'X:/', or of the file
	/// system, '/').
	static QString normalisePath(const QString &path);
	/// The graphics folder of a project root: '<root>/graphics', 'R:/graphics' for the root 'R:/'.
	static QString graphicsOfRoot(const QString &root);
	/// A name inside a folder: '<folder>/<name>', with one separator also for a folder at the top of a
	/// drive or of the file system ('X:/' and 'name' give 'X:/name'). Nothing looks at the disk.
	static QString childPath(const QString &folder, const QString &name);
	/// The folder with one final separator, the start of every path inside it ('X:/' stays 'X:/').
	static QString folderPrefix(const QString &folder);
	/// A path inside a folder relative to it ("" for the folder itself); a null string when it is
	/// outside. Both are compared as normalisePath gives them, without regard to case on Windows.
	static QString relativeTo(const QString &folder, const QString &path);
	/// A project of these folders as given, without looking at the disk (for a caller that found them
	/// already, and for the tests of the path functions on roots that cannot be made here).
	static CProject forFolders(const QString &root, const QString &graphics);

	/// True when there is a graphics folder to browse; problem() says why not otherwise.
	bool canBrowse() const { return m_Problem.isEmpty(); }
	/// What is missing, the rule, and the two remedies; empty when the project can be browsed.
	const QString &problem() const { return m_Problem; }

	/// The project root (the folder with `.nel`); empty with --graphics outside a project.
	const QString &root() const { return m_Root; }
	/// The graphics folder.
	const QString &graphics() const { return m_Graphics; }
	/// Where the search for the root started.
	const QString &searchStart() const { return m_SearchStart; }

	/// Whether a path lies in the graphics folder (the folder itself included).
	bool containsPath(const QString &path) const;
	/// A path inside the graphics folder relative to it ("" for the folder itself); empty when outside.
	QString relativePath(const QString &path) const;

	/// What the search reads from the process and the disk: the current directory, whether a path exists
	/// and whether it is a folder.
	struct SFileSystem
	{
		QString CurrentDirectory;
		std::function<bool(const QString &)> Exists;
		std::function<bool(const QString &)> IsDirectory;
	};
	/// The current directory of the process and its disk, what discover() and findRoot() read.
	static SFileSystem realFileSystem();
	/// discover() and findRoot() on folders given as values (relative paths are relative to its current
	/// directory): for the tests, on a root at the top of a drive that cannot be made here.
	static CProject discover(const QString &openPath, const QString &rootOption, const QString &graphicsOption, const SFileSystem &fileSystem);
	static QString findRoot(const QString &start, const SFileSystem &fileSystem);

	// The project configuration, graphics/nel.cfg, is not read here: NLMTLDOC::CSession::init reads its
	// DatabaseTextureSearchPaths through NLPIPELINE::CProjectConfig (and releases it at once), the
	// texture dialog and the loaders take the folders from the session, and what the file lacks is a
	// message of every load (CSession::configurationMessages).

private:
	QString m_Root;
	QString m_Graphics;
	QString m_SearchStart;
	QString m_Problem;
};

#endif // NL_MATERIAL_EDITOR_PROJECT_H
