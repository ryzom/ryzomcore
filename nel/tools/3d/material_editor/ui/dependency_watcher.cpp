/**
 * \file dependency_watcher.cpp
 * \brief The files the view reads besides the model, watched on disk: a change is taken once the file has settled.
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

#include "ui/dependency_watcher.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>

const int CDependencyWatcher::SettleMs;

CDependencyWatcher::CDependencyWatcher(QObject *parent)
    : QObject(parent)
{
	m_Timer.setInterval(SettleMs);
	connect(&m_Timer, &QTimer::timeout, this, &CDependencyWatcher::check);
	connect(&m_Watcher, &QFileSystemWatcher::fileChanged, this, &CDependencyWatcher::onFileChanged);
	connect(&m_Watcher, &QFileSystemWatcher::directoryChanged, this, &CDependencyWatcher::onDirectoryChanged);
}

QString CDependencyWatcher::keyOf(const QString &path)
{
	const QString clean = QDir::cleanPath(QDir::fromNativeSeparators(path));
#ifdef Q_OS_WIN
	return clean.toLower();
#else
	return clean;
#endif
}

CDependencyWatcher::SStamp CDependencyWatcher::stampOf(const QString &path)
{
	SStamp stamp;
	const QFileInfo info(path);
	if (!info.isFile())
		return stamp;
	stamp.Exists = true;
	stamp.Size = info.size();
	stamp.Modified = info.lastModified().toMSecsSinceEpoch();
	return stamp;
}

bool CDependencyWatcher::readable(const QString &path)
{
	QFile file(path);
	return file.open(QIODevice::ReadOnly);
}

void CDependencyWatcher::setFiles(const QStringList &files, const QMap<QString, NLMTLDOC::SFileStamp> &read)
{
	QMap<QString, NLMTLDOC::SFileStamp> readByKey;
	for (QMap<QString, NLMTLDOC::SFileStamp>::const_iterator it = read.constBegin(); it != read.constEnd(); ++it)
		readByKey.insert(keyOf(it.key()), it.value());
	QMap<QString, SFile> kept;
	QStringList fromRead;
	for (const QString &path : files)
	{
		const QString key = keyOf(path);
		if (kept.contains(key))
			continue;
		QMap<QString, NLMTLDOC::SFileStamp>::const_iterator wasRead = readByKey.constFind(key);
		SStamp read;
		if (wasRead != readByKey.constEnd() && wasRead.value().Exists)
		{
			read.Exists = true;
			read.Size = wasRead.value().Size;
			read.Modified = wasRead.value().Modified;
		}
		QMap<QString, SFile>::const_iterator known = m_Files.constFind(key);
		if (known != m_Files.constEnd())
		{
			SFile file = known.value();
			// a file watched already that its reader read again (a revert, another model that reads it): a change the watch took
			// after that read went to what read it before, so the file is taken again once it has settled, from the stamp of the
			// read, where the two differ
			if (wasRead != readByKey.constEnd() && read != file.Taken)
			{
				file.Taken = read;
				fromRead << key;
			}
			kept.insert(key, file);
			continue;
		}
		SFile file;
		file.Path = QDir::cleanPath(QDir::fromNativeSeparators(path));
		if (wasRead != readByKey.constEnd())
		{
			// from the file as it was read, compared once it has settled, which is after the system watches it: a change made
			// between the read and the start of the watch, which no notification of the system tells, is taken then
			file.Taken = read;
			fromRead << key;
		}
		else
		{
			file.Taken = stampOf(file.Path);
		}
		kept.insert(key, file);
	}
	m_Files.swap(kept);
	for (QSet<QString>::iterator it = m_Pending.begin(); it != m_Pending.end();)
		it = m_Files.contains(*it) ? ++it : m_Pending.erase(it);
	for (const QString &key : fromRead)
		markPending(key);
	updateWatched();
	if (m_Pending.isEmpty())
		m_Timer.stop();
}

QStringList CDependencyWatcher::files() const
{
	QStringList list;
	for (const SFile &file : m_Files)
		list << file.Path;
	return list;
}

QStringList CDependencyWatcher::watchedPaths() const
{
	return m_Watcher.files() + m_Watcher.directories();
}

void CDependencyWatcher::updateWatched()
{
	// what the system watches: the files that are there, and the folder of each file that is missing (so that it is seen
	// when it comes back)
	QSet<QString> files, folders;
	for (const SFile &file : m_Files)
	{
		if (QFileInfo(file.Path).isFile())
			files.insert(keyOf(file.Path));
		else
			folders.insert(keyOf(QFileInfo(file.Path).absolutePath()));
	}
	QStringList removed;
	for (const QString &path : m_Watcher.files())
	{
		if (!files.remove(keyOf(path)))
			removed << path;
	}
	for (const QString &path : m_Watcher.directories())
	{
		if (!folders.remove(keyOf(path)))
			removed << path;
	}
	if (!removed.isEmpty())
		m_Watcher.removePaths(removed);
	QStringList added;
	for (const QString &key : files)
		added << m_Files.value(key).Path;
	for (const QString &folder : folders)
	{
		// (the folder's own spelling, from a file of it)
		for (const SFile &file : m_Files)
		{
			if (keyOf(QFileInfo(file.Path).absolutePath()) == folder)
			{
				if (QFileInfo(QFileInfo(file.Path).absolutePath()).isDir())
					added << QFileInfo(file.Path).absolutePath();
				break;
			}
		}
	}
	if (!added.isEmpty())
		m_Watcher.addPaths(added);
}

void CDependencyWatcher::markPending(const QString &key)
{
	if (!m_Files.contains(key))
		return;
	m_Pending.insert(key);
	// (a change seen during a check starts its settling again)
	m_Files[key].SeenOnce = false;
	if (!m_Timer.isActive())
		m_Timer.start();
}

void CDependencyWatcher::onFileChanged(const QString &path)
{
	markPending(keyOf(path));
}

void CDependencyWatcher::onDirectoryChanged(const QString &path)
{
	// a file of the folder may have come back
	const QString folder = keyOf(path);
	for (QMap<QString, SFile>::const_iterator it = m_Files.constBegin(); it != m_Files.constEnd(); ++it)
		if (keyOf(QFileInfo(it.value().Path).absolutePath()) == folder)
			markPending(it.key());
}

void CDependencyWatcher::check()
{
	QStringList changed, vanished;
	bool watch = false;
	for (QSet<QString>::iterator it = m_Pending.begin(); it != m_Pending.end();)
	{
		SFile &file = m_Files[*it];
		const SStamp now = stampOf(file.Path);
		// not settled: seen for the first time, other than at the check before, or kept by its writer
		if (!file.SeenOnce || now != file.Seen || (now.Exists && !readable(file.Path)))
		{
			file.Seen = now;
			file.SeenOnce = true;
			++it;
			continue;
		}
		if (now.Exists && now != file.Taken)
			changed << file.Path;
		else if (!now.Exists && file.Taken.Exists)
			vanished << file.Path;
		// (a file the system no longer watches after it was replaced or removed, or a folder to watch instead)
		watch = watch || now.Exists != file.Taken.Exists || (now.Exists && !m_Watcher.files().contains(file.Path, Qt::CaseInsensitive));
		file.Taken = now;
		file.SeenOnce = false;
		it = m_Pending.erase(it);
	}
	if (watch || !changed.isEmpty())
		updateWatched();
	if (m_Pending.isEmpty())
		m_Timer.stop();
	if (!changed.isEmpty() || !vanished.isEmpty())
		emit filesChanged(changed, vanished);
}
