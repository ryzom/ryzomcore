/**
 * \file user_folders.h
 * \brief Where the editor keeps its per-user files: the log, the caches of the probe and of the thumbnails, the
 * current folder of the probe children, and the settings when one folder is named for all of them.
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

#ifndef NLMTLDOC_USER_FOLDERS_H
#define NLMTLDOC_USER_FOLDERS_H

#include <nel/misc/types_nl.h>

#include <QDateTime>
#include <QRegularExpression>
#include <QString>
#include <QStringList>

namespace NLMTLDOC {

/// The environment variable that names one folder for every per-user file of the editor (the tests, the script runs) but
/// the record of its control endpoint, which stays in the registry of the control endpoints (NEL_CTRL_REGISTRY moves it).
extern const char *const UserFolderVariable;

/// Whether UserFolderVariable is set.
bool userFolderNamed();

/**
 * The folder of the per-user files, with a final '/': the folder UserFolderVariable names (absolute), else the local
 * per-user NeL application directory (NLMISC::CPath::getApplicationDirectory("NeL", true): on Windows the local
 * application data, which does not roam with the profile). Empty, with the reason, when the variable names no
 * absolute folder or the system has no such directory.
 */
QString userFolder(QString *error = nullptr);

/// '<user folder>nl_material_editor.log'.
QString userLogFile(QString *error = nullptr);
/// '<user folder>nl_material_editor.ini' when UserFolderVariable is set; empty otherwise (the settings are then the
/// user's own store, CEditorSettings::createUserStore).
QString userSettingsFile(QString *error = nullptr);
/// '<user folder>cache/probe/': the results of the probe children.
QString probeCacheFolder(QString *error = nullptr);
/// '<user folder>cache/thumbnails/': the thumbnails of the Select Texture dialog.
QString thumbnailCacheFolder(QString *error = nullptr);
/// '<user folder>nl_material_editor_probe/': the current folder of the probe children, where what the libraries write
/// when they stop (dumps, reports) lands; never a cache folder, which the editor clears.
QString probeWorkingFolder(QString *error = nullptr);
/// '<user folder>cache/save_as/': the staging folders of Save As glTF of a .max file (the copy of the scene the converter
/// reads, its glTF), each removed when its Save As ends; one an editor that stopped left goes after a day (evictFolders).
QString saveAsCacheFolder(QString *error = nullptr);
/// The age past which the folders of cache/save_as and cache/zone_light go at a start.
constexpr int CacheFolderDays = 1;

/// The bounds of the caches, applied at each start (evictCache): the probe results, the thumbnails, and the age of
/// a file of either.
constexpr qint64 ProbeCacheBytes = 64ll * 1024 * 1024;
constexpr qint64 ThumbnailCacheBytes = 512ll * 1024 * 1024;
constexpr int CacheFileDays = 90;

/// The names of the files of the probe cache and of the thumbnail cache ('<SHA-1>.probe', '<SHA-1>.png', and the
/// temporary files of their writes): only these are ever removed from those folders.
QRegularExpression probeCacheNames();
QRegularExpression thumbnailCacheNames();

/// What an eviction did.
struct SCacheEviction
{
	int Removed = 0;
	qint64 RemovedBytes = 0;
	int Kept = 0;
	qint64 KeptBytes = 0;
	/// The files that could not be removed, with the path.
	QStringList Errors;
};

/// Removes the files of a cache folder whose names match names: those older than maxDays (their modification time),
/// then the oldest of the others until the rest is at most maxBytes. Other files and the subfolders are not touched;
/// a folder that does not exist is no error.
SCacheEviction evictCache(const QString &folder, const QRegularExpression &names, qint64 maxBytes, int maxDays, const QDateTime &now);
/// Removes the subfolders of folder (with what they hold) whose modification time is older than maxDays: what editors
/// that stopped left in a folder of work; the files of folder itself are not touched. The counts are of folders and of
/// the bytes they held; a folder that does not exist is no error.
SCacheEviction evictFolders(const QString &folder, int maxDays, const QDateTime &now);

} /* namespace NLMTLDOC */

#endif /* NLMTLDOC_USER_FOLDERS_H */

/* end of file */
