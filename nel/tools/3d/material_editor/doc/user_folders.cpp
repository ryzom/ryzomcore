/**
 * \file user_folders.cpp
 * \brief Where the editor keeps its per-user files.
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

#include "user_folders.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>

#include <nel/misc/path.h>

#include <algorithm>
#include <vector>

namespace NLMTLDOC {

const char *const UserFolderVariable = "NL_MTLED_USER_DIR";

bool userFolderNamed()
{
	return !qEnvironmentVariableIsEmpty(UserFolderVariable);
}

QString userFolder(QString *error)
{
	if (userFolderNamed())
	{
		const QString named = QDir::fromNativeSeparators(qEnvironmentVariable(UserFolderVariable));
		if (!QDir::isAbsolutePath(named))
		{
			if (error)
				*error = QString("%1 is '%2', which is no absolute folder: name the folder for the editor's settings, log and caches with its "
				                 "full path.")
				             .arg(UserFolderVariable, named);
			return QString();
		}
		QString folder = QDir::cleanPath(named);
		if (!folder.endsWith('/'))
			folder += '/';
		return folder;
	}
	const std::string local = NLMISC::CPath::getApplicationDirectory("NeL", true);
	if (local.empty())
	{
		if (error)
			*error = QString("The per-user NeL application directory is not known on this system: set %1 to the folder for the editor's "
			                 "settings, log and caches.")
			             .arg(UserFolderVariable);
		return QString();
	}
	QString folder = QString::fromUtf8(local.c_str());
	if (!folder.endsWith('/'))
		folder += '/';
	return folder;
}

namespace {

QString inUserFolder(const char *relative, QString *error)
{
	const QString folder = userFolder(error);
	return folder.isEmpty() ? QString() : folder + QString::fromLatin1(relative);
}

} // namespace

QString userLogFile(QString *error)
{
	return inUserFolder("nl_material_editor.log", error);
}

QString userSettingsFile(QString *error)
{
	return userFolderNamed() ? inUserFolder("nl_material_editor.ini", error) : QString();
}

QString probeCacheFolder(QString *error)
{
	return inUserFolder("cache/probe/", error);
}

QString thumbnailCacheFolder(QString *error)
{
	return inUserFolder("cache/thumbnails/", error);
}

QString probeWorkingFolder(QString *error)
{
	return inUserFolder("nl_material_editor_probe/", error);
}

QString saveAsCacheFolder(QString *error)
{
	return inUserFolder("cache/save_as/", error);
}

QRegularExpression probeCacheNames()
{
	return QRegularExpression("^[0-9a-f]{40}\\.probe(\\..*)?$");
}

QRegularExpression thumbnailCacheNames()
{
	return QRegularExpression("^[0-9a-f]{40}\\.png(\\..*)?$");
}

SCacheEviction evictCache(const QString &folder, const QRegularExpression &names, qint64 maxBytes, int maxDays, const QDateTime &now)
{
	SCacheEviction result;
	if (folder.isEmpty() || !QFileInfo(folder).isDir())
		return result;
	struct SEntry
	{
		QString Path;
		qint64 Bytes;
		QDateTime Modified;
	};
	std::vector<SEntry> entries;
	QDirIterator it(folder, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot);
	while (it.hasNext())
	{
		it.next();
		const QFileInfo info = it.fileInfo();
		if (!names.match(info.fileName()).hasMatch())
			continue;
		entries.push_back(SEntry { info.absoluteFilePath(), info.size(), info.lastModified() });
	}
	// the oldest first
	std::sort(entries.begin(), entries.end(), [](const SEntry &a, const SEntry &b) { return a.Modified < b.Modified; });
	qint64 total = 0;
	for (const SEntry &entry : entries)
		total += entry.Bytes;
	const QDateTime oldest = now.addDays(-maxDays);
	for (const SEntry &entry : entries)
	{
		if (entry.Modified >= oldest && total <= maxBytes)
		{
			++result.Kept;
			result.KeptBytes += entry.Bytes;
			continue;
		}
		if (!QFile::remove(entry.Path))
		{
			result.Errors << QDir::toNativeSeparators(entry.Path);
			++result.Kept;
			result.KeptBytes += entry.Bytes;
			continue;
		}
		++result.Removed;
		result.RemovedBytes += entry.Bytes;
		total -= entry.Bytes;
	}
	return result;
}

SCacheEviction evictFolders(const QString &folder, int maxDays, const QDateTime &now)
{
	SCacheEviction result;
	if (folder.isEmpty() || !QFileInfo(folder).isDir())
		return result;
	const QDateTime oldest = now.addDays(-maxDays);
	const QFileInfoList folders = QDir(folder).entryInfoList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot);
	for (const QFileInfo &info : folders)
	{
		qint64 bytes = 0;
		QDirIterator it(info.absoluteFilePath(), QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
		while (it.hasNext())
		{
			it.next();
			bytes += it.fileInfo().size();
		}
		if (info.lastModified() >= oldest)
		{
			++result.Kept;
			result.KeptBytes += bytes;
			continue;
		}
		if (!QDir(info.absoluteFilePath()).removeRecursively())
		{
			result.Errors << QDir::toNativeSeparators(info.absoluteFilePath());
			++result.Kept;
			result.KeptBytes += bytes;
			continue;
		}
		++result.Removed;
		result.RemovedBytes += bytes;
	}
	return result;
}

} /* namespace NLMTLDOC */

/* end of file */
