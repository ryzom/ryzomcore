/**
 * \file workspace.h
 * \brief The build workspace of a project (<root>/leveldesign/workspace): the source folders each
 * project's directories.py names, read without running Python, and the texture folders from them, which
 * textures are looked up in by their names and the Select Texture dialog offers.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * Each directories.py is one workspace project, named by its folder below the workspace
 * ("common/construction"). The reader follows the assignments of the file in their order, as far as they
 * are strings and lists of strings: a string is string literals and names the file assigned before,
 * joined with + (in parentheses or not), a name having the value of its last assignment above the line;
 * a list is list literals of such strings, assigned (=) or appended (+=), and the list itself
 * (NAME = NAME + [...]). The one loop it follows is `for NAME in LIST:` over a list the file built, whose
 * body only appends to lists (OTHER += [ NAME ], or the variable in a concatenation). Escapes are decoded as
 * Python decodes them. Nothing runs: no function call, no % or method, no subscript, no import (a name of
 * `from module import *`, or imported by its name, is unknown, and a star import makes the names known
 * before it unknown). A name given a value the reader does not follow (in a block or another loop, one of
 * several targets, :=, `as NAME`, del) is unknown from there on; a list by two names (X = LIST) changed
 * through either is not followed for both. An entry of the source lists it knows that is not understood,
 * and a change of one of them the reader does not follow (a method call, a deletion, the list passed to a
 * function, another value in a block), is skipped and listed with its file, line and reason; the entries
 * taken before such a change stay listed. A string or a bracket that does not close stops the reader in
 * that file, with the line.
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

#ifndef NLMTLDOC_WORKSPACE_H
#define NLMTLDOC_WORKSPACE_H

#include <nel/misc/types_nl.h>

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <map>
#include <memory>
#include <vector>

namespace NLPIPELINE {
class CAssetPaths;
}

namespace NLMTLDOC {

/// The source lists of directories.py the reader takes.
enum TWorkspaceList
{
	/// MapSourceDirectories: textures the map process compresses.
	WorkspaceMap,
	/// MapUncompressedSourceDirectories: textures it keeps uncompressed.
	WorkspaceMapUncompressed,
	/// MapPanoplySourceDirectories: per panoply the two configuration files, the folder of the textures and
	/// the folder of the masks; the folder of the textures is taken.
	WorkspaceMapPanoply,
	/// WaterMapSourceDirectories: the folders the zone lighter puts the lit water maps into.
	WorkspaceWaterMap,
	/// The lists of .max files exported with their materials: ShapeSourceDirectories,
	/// VegetSourceDirectories, IgOtherSourceDirectories, IgLandSourceDirectories, ClodSourceDirectories.
	WorkspaceShape,
	WorkspaceVeget,
	WorkspaceIgOther,
	WorkspaceIgLand,
	WorkspaceClod,
	/// PsSourceDirectories: the folders whose .ps and .shape files the ps process copies into the game data, without
	/// their subfolders (doc/particle_system.h).
	WorkspacePs,
	WorkspaceListCount
};

/// A list of .max files (shape, veget, ig other, ig land, clod).
bool isMaxFileList(TWorkspaceList list);

/// The name of the list in directories.py ("MapSourceDirectories").
const char *workspaceListName(TWorkspaceList list);
/// The mark the dialog shows for a texture list ("map", "uncompressed", "panoply", "water"); the name of the
/// process for the others.
const char *workspaceListMark(TWorkspaceList list);
/// A list of texture folders (map, uncompressed, panoply, water): the one definition of what a texture folder of the
/// workspace is, for the lookup of a texture by its name and for the Select Texture dialog.
bool isTextureList(TWorkspaceList list);

/// A folder a project names.
struct SWorkspaceEntry
{
	/// As written, relative to the graphics folder, '/' separators, no trailing separator.
	QString Folder;
	TWorkspaceList List = WorkspaceMap;
	/// The line of directories.py, from 1.
	int Line = 0;
	/// A panoply (WorkspaceMapPanoply): every string of the entry as written, in its order (the two configuration
	/// files, the folder of the textures, the folder of the masks, as the map process reads them).
	QStringList Parts;
};

/// A change of a source list the reader does not evaluate.
struct SWorkspaceSkip
{
	/// directories.py, absolute.
	QString File;
	/// The project ("common/construction").
	QString Project;
	int Line = 0;
	/// The list it changes.
	QString List;
	/// The source text of the entry, its white space collapsed.
	QString Text;
	/// Why it is not taken.
	QString Reason;
	/// An entry of MapPanoplySourceDirectories that is a list of strings: its strings as far as they are understood,
	/// a null string for one that is not. False for any other skip.
	bool PanoplyEntry = false;
	QStringList Parts;
};

/// One directories.py.
struct SWorkspaceProject
{
	/// Its folder below the workspace, '/' separators ("common/construction").
	QString Name;
	/// directories.py, absolute.
	QString File;
	/// The folders of the lists the reader takes, in the order of the lines that write them (an assignment
	/// with = drops what the list held before, as Python does; a loop's copy has the line of its body).
	std::vector<SWorkspaceEntry> Entries;
	/// Why the reader stopped before the end of the file (an unterminated string); empty when it read it whole.
	QString Incomplete;
};

/// What the reader found in a workspace folder.
struct SWorkspace
{
	/// The workspace folder looked for ('<root>/leveldesign/workspace').
	QString Folder;
	bool Exists = false;
	/// By name.
	std::vector<SWorkspaceProject> Projects;
	std::vector<SWorkspaceSkip> Skipped;
	/// The directories.py files that are not read at all (they cannot be opened, or are larger than the bound): the
	/// project, the file and the reason.
	std::vector<SWorkspaceSkip> Unread;
	/// Files that cannot be read, and what stopped the reader in a file (an unterminated string).
	QStringList Errors;
	/// The time the reading took.
	qint64 ReadMs = 0;

	/// The folders of one kind over all projects.
	int count(TWorkspaceList list) const;
	/// The entries skipped over all projects, per list name.
	std::map<QString, int> skippedPerList() const;
};

/// Reads one directories.py (its text): the entries of the project and what was skipped (appended to skipped).
/// False with the reason in error when the reader cannot go on in the file (an unterminated string); what it
/// read before stays.
bool parseWorkspaceDirectories(const QByteArray &text, SWorkspaceProject &project, std::vector<SWorkspaceSkip> &skipped, QString &error);

/// The value a name of a file of the workspace holds at its end, as the reader follows it: a string (its literals
/// joined), a number literal as written, None, or what the reader does not follow (Reason says why, with the line).
struct SWorkspaceValue
{
	enum TKind
	{
		String,
		Number,
		None,
		Unknown
	};
	TKind Kind = Unknown;
	QString Text;
	QString Reason;
	int Line = 0;
};

/// What the process.py of a workspace project says of its panoply: the map process builds the panoply of
/// MapPanoplySourceDirectories when ProcessToComplete has "map" and MapPanoplyFileList is not None. Values: every name the
/// file sets, at the end of the file (the shape options of the shape export among them).
struct SWorkspaceProcess
{
	std::map<QString, SWorkspaceValue> Values;
	/// ProcessToComplete as the reader follows it; ProcessesKnown false with the reason when it does not.
	QStringList Processes;
	bool ProcessesKnown = false;
	QString ProcessesReason;
	enum TPanoplyList
	{
		/// MapPanoplyFileList names a file: the map process builds the panoply.
		PanoplyListSet,
		/// MapPanoplyFileList is None: it does not.
		PanoplyListNone,
		/// The file does not set it, or sets it to what the reader does not follow (PanoplyListReason).
		PanoplyListUnknown
	};
	TPanoplyList PanoplyList = PanoplyListUnknown;
	QString PanoplyListReason;
};

/// Reads one process.py (its text) with the reader of directories.py, within its bounds. False with the reason in
/// error when the reader cannot go on in the file; what it read before stays.
bool parseWorkspaceProcess(const QByteArray &text, SWorkspaceProcess &process, QString &error);

/// What the projects.py of a build workspace says of the projects the build runs (ProjectsToProcess).
struct SWorkspaceProjects
{
	/// ProjectsToProcess in its order, folders relative to the workspace as written; Known false with the reason when
	/// the reader does not follow it to the end of the file. Partial: the list as far as the reader follows it (before a
	/// change it does not follow, such as the `from projects_exedll import *` of Ryzom's projects.py, which reads a
	/// file of the build machine's configuration), in Projects.
	QStringList Projects;
	bool Known = false;
	bool Partial = false;
	QString Reason;
};

/// Reads the projects.py of a workspace (its text) as process.py is read. False with the reason in error when the
/// reader cannot go on in the file; what it read before stays.
bool parseWorkspaceProjects(const QByteArray &text, SWorkspaceProjects &projects, QString &error);

/// The bounds of the reader: a file larger than WorkspaceFileBytes is not read; a string value longer than
/// WorkspaceStringChars (no path is that long) makes its name unknown; a list keeps its first WorkspaceListEntries entries;
/// a file its first WorkspaceFileEntries entries in all, a workspace WorkspaceEntries; a loop of more than
/// WorkspaceLoopPasses passes, or past WorkspaceFilePasses passes in the file, is not followed. Each is said as a skip.
constexpr qint64 WorkspaceFileBytes = 1024 * 1024;
constexpr int WorkspaceStringChars = 4096;
constexpr int WorkspaceListEntries = 2000;
constexpr int WorkspaceFileEntries = 5000;
constexpr int WorkspaceEntries = 50000;
constexpr int WorkspaceLoopPasses = 2000;
constexpr int WorkspaceFilePasses = 10000;

/// Reads every directories.py below a workspace folder.
SWorkspace readWorkspace(const QString &workspaceFolder);

/// The workspace folder of a project root: '<root>/leveldesign/workspace'.
QString workspaceFolderOfRoot(const QString &root);
/// A path names a directories.py, by its file name.
bool isDirectoriesFile(const QString &path);

/// A folder the Select Texture dialog offers.
struct STextureFolderEntry
{
	/// The group: a workspace project, or empty for the folder of the model.
	QString Group;
	/// The workspace project lists the folder of the model in one of its lists of .max files.
	bool ModelProject = false;
	/// The folder of the model, offered besides the lists.
	bool ModelFolder = false;
	/// What the dialog shows: the folder relative to the graphics folder with a final '/', in the case of the
	/// disk when it exists.
	QString Display;
	/// The folder, absolute, without a final separator: in the case of the disk, or as written when it is
	/// missing.
	QString Absolute;
	/// The kinds of the lists that name it in the project ("map", "water"); "folder of the model" for that one.
	QStringList Marks;
	bool Missing = false;
	/// Why it is missing (the path rules' message).
	QString Reason;
	/// Where it is named ("common/construction/directories.py:52, MapSourceDirectories").
	QStringList Sources;
};

/// The folders of the dialog and what it says about them once.
struct STextureFolderList
{
	std::vector<STextureFolderEntry> Entries;
	/// What the dialog says above its folders: the workspace that is not there, entries it did not
	/// understand, files it could not read.
	QStringList Messages;
	/// Every entry not understood: "<file>:<line>: <list>: <text>: <reason>".
	QStringList Details;
};

/**
 * The texture folders of a project, those the texture lists (isTextureList) of the projects of its build workspace
 * name.
 *
 * A texture is looked up by its name in all of them (lookupFolders), whatever the model: the build copies the maps of
 * each project into the game's data, where a file is found by its name alone, so a shape gets a texture any project
 * exports. No project ranks before another, the one that exports the model neither: the build has no such rank.
 * Files of one name that differ are written to one name of the game's data, and which of them it holds depends on the
 * times of the files (the map process copies a file over an older copy), on the order of the lists and, for two
 * projects, on the names of the archives (the client keeps the first): a fault of the files, which
 * CAssetPaths::findTexture gives as an ambiguity and picks none of.
 *
 * The Select Texture dialog offers the same folders (list), the workspace projects that name the folder of the model
 * in a list of .max files first, the other projects with texture folders by name, then the folder of the model when no
 * entry is it.
 *
 * Without a workspace there is no texture folder (lookupProblem says why): nothing is looked up by its name, and the
 * dialog offers the folder of the model. The letter case of a folder is resolved by the path rules of the project
 * (CAssetPaths::resolveFolder); a folder that does not resolve is marked missing with the reason.
 */
class CWorkspaceFolders
{
public:
	CWorkspaceFolders();

	/// The project: root may be empty (a graphics folder given alone). The workspace is read when it is first asked
	/// for something, again after reload().
	void setProject(const QString &root, const QString &graphics);
	/// Reads the workspace again and resolves the folders again when it is next asked for something.
	void reload();
	/// A folder that was not on disk when it was resolved is there now: the folders that were not are resolved again when they are
	/// next asked for. False when there is none, and nothing changes. The workspace is not read for it.
	bool takeAppearedFolders();

	/// The folders a texture is looked up in by its name: every folder of a texture list that is on disk, once, absolute
	/// in the case of the disk, in the order of the projects (by name) and of their lines.
	const QStringList &lookupFolders();
	/// Why there is no workspace to take texture folders from: its path, the rule and the remedy; empty when there is one.
	QString lookupProblem();
	/// What of the workspace may name a texture folder the editor does not know: the entries of its texture lists that are
	/// not understood and the directories.py it cannot read, one line each; empty when everything is taken.
	QStringList lookupUnknown();
	/// The folders in a sentence: "the 71 texture folders of the build workspace".
	QString lookupText();
	/// Where a texture folder is added for a model (absolute path): "MapSourceDirectories of
	/// common/objects/directories.py", the project that exports the folder of the model, or of a project in general
	/// when none or several do.
	QString lookupAdvice(const QString &modelPath);
	/// The projects that export the folder of a model (absolute path), those that name it in a list of .max files.
	const QStringList &exportingProjects(const QString &modelPath);

	/// The folders the Select Texture dialog offers for a model (absolute path; empty for none).
	STextureFolderList list(const QString &modelPath);
	/// The workspace as read (reads it now when it was not).
	const SWorkspace &workspace();
	/// The time the last reading of the workspace and of the folders took, in milliseconds.
	qint64 resolveMs() const { return m_ResolveMs; }

private:
	struct SResolved
	{
		bool Ok = false;
		QString Absolute;
		QString Relative;
		QString Error;
	};
	void ensureRead();
	/// The workspace is there and has a project.
	bool usable();
	const SResolved &resolve(const QString &folder);
	/// The project lists the folder in one of its lists of .max files.
	bool exportsFolder(const SWorkspaceProject &project, const QString &folder);

	QString m_Root;
	QString m_Graphics;
	bool m_Read = false;
	SWorkspace m_Workspace;
	std::unique_ptr<NLPIPELINE::CAssetPaths> m_Paths;
	QString m_PathsError;
	std::map<QString, SResolved> m_Resolved;
	/// What the lookup was asked before, once per reading: the folders, and the projects that export a folder.
	bool m_LookupListed = false;
	QStringList m_LookupFolders;
	std::map<QString, QStringList> m_Exporting;
	qint64 m_ResolveMs = 0;
};

} /* namespace NLMTLDOC */

#endif /* NLMTLDOC_WORKSPACE_H */

/* end of file */
