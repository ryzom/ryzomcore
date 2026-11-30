/**
 * \file project.h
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

#ifndef NL_MATERIAL_EDITOR_PROJECT_H
#define NL_MATERIAL_EDITOR_PROJECT_H

#include <QString>

#include <functional>

/**
 * The project root is the nearest folder above a file that contains a directory named `.nel`; the
 * graphics folder is `<root>/graphics`, and the files the editor opens lie in it. Each file that is
 * opened finds its project so (ofFile); the editor switches to it when it is another one. For a layout
 * without `.nel` the command line states the project (stated: --root, --graphics), which then holds
 * for every file of the run. Nothing is created: a missing `.nel` is reported, never made, and no root
 * is guessed.
 *
 * Paths are absolute, with forward slashes and without a trailing slash, but for a folder at the top
 * of a drive ('R:/', the project root at NeL level) or of the file system ('/').
 */
class CProject
{
public:
	/// What the search reads from the process and the disk: the current directory (relative paths are
	/// relative to it), whether a path exists and whether it is a folder.
	struct SFileSystem
	{
		QString CurrentDirectory;
		std::function<bool(const QString &)> Exists;
		std::function<bool(const QString &)> IsDirectory;
	};
	/// The current directory of the process and its disk.
	static SFileSystem realFileSystem();

	/// The project of a file: the nearest folder above it that holds `.nel` is the root, `<root>/graphics`
	/// the graphics folder, and the file lies in it. Not valid otherwise, the problem naming the file, the
	/// rule and the remedy (a file in no project, one beside the graphics folder of its project, a root
	/// without a graphics folder, a file that does not exist).
	static CProject ofFile(const QString &file);
	static CProject ofFile(const QString &file, const SFileSystem &fileSystem);
	/// The project the command line states: --root (the nearest folder from there upward that holds
	/// `.nel`) and --graphics (the graphics folder; `<root>/graphics` without it); either may be empty, not
	/// both. Not valid, with the reason, when the folders are not there.
	static CProject stated(const QString &rootOption, const QString &graphicsOption);
	static CProject stated(const QString &rootOption, const QString &graphicsOption, const SFileSystem &fileSystem);
	/// A project of these folders as given, without looking at the disk (for a caller that found them
	/// already, and for the tests of the path functions on roots that cannot be made here).
	static CProject forFolders(const QString &root, const QString &graphics);

	/// The nearest folder from `start` upward that contains a `.nel` directory; empty when there is none.
	static QString findRoot(const QString &start);
	static QString findRoot(const QString &start, const SFileSystem &fileSystem);

	/// Absolute, forward slashes, no trailing slash (but for the root of a drive, 'X:/', or of the file
	/// system, '/').
	static QString normalisePath(const QString &path);
	/// Whether two paths name the same file or folder, compared as normalisePath gives them, without regard
	/// to case on Windows; false when either is empty.
	static bool samePath(const QString &a, const QString &b);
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

	/// A project with a graphics folder (a file can be opened in it); problem() says why not otherwise.
	/// A default project (no file opened yet, nothing stated) is not valid and has no problem.
	bool isValid() const { return m_Problem.isEmpty() && !m_Graphics.isEmpty(); }
	/// What is wrong, the rule and the remedy; empty for a valid project.
	const QString &problem() const { return m_Problem; }
	/// The project comes from the command line (--root, --graphics): it holds for every file of the run.
	bool isStated() const { return m_Stated; }
	/// The file the project was found from (ofFile); empty for a stated one.
	const QString &foundFrom() const { return m_FoundFrom; }

	/// The project root (the folder with `.nel`); empty for --graphics outside a project.
	const QString &root() const { return m_Root; }
	/// The graphics folder.
	const QString &graphics() const { return m_Graphics; }
	/// The same folders (without regard to case on Windows).
	bool sameAs(const CProject &other) const;

	/// Whether a file can be opened in this project: it lies in the graphics folder. False with the
	/// reason (the file, the folder, where the project comes from, the remedy).
	bool admits(const QString &file, QString &reason) const;
	/// Whether a path lies in the graphics folder (the folder itself included).
	bool containsPath(const QString &path) const;
	/// A path inside the graphics folder relative to it ("" for the folder itself); empty when outside.
	QString relativePath(const QString &path) const;
	/// A path for a message: relative to the graphics folder inside it, to the root inside the root,
	/// else as it is (native separators).
	QString displayPath(const QString &path) const;

	// The project configuration, graphics/nel.cfg, is not read here: NLMTLDOC::CSession::useProject reads
	// its DatabaseTextureSearchPaths through NLPIPELINE::CProjectConfig (and releases it at once), the
	// texture dialog and the loaders take the folders from the session, and what the file lacks is a
	// message of every load (CSession::configurationMessages).

private:
	QString m_Root;
	QString m_Graphics;
	QString m_FoundFrom;
	QString m_Problem;
	bool m_Stated = false;
};

#endif // NL_MATERIAL_EDITOR_PROJECT_H
