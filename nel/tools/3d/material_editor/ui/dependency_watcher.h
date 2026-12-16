/**
 * \file dependency_watcher.h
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

#ifndef NL_MATERIAL_EDITOR_DEPENDENCY_WATCHER_H
#define NL_MATERIAL_EDITOR_DEPENDENCY_WATCHER_H

#include <QFileSystemWatcher>
#include <QMap>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QTimer>

#include "doc/doc_types.h"

/**
 * Watches files the view read from disk (the textures of the materials, the particle systems and their textures) through
 * the notifications of the system (QFileSystemWatcher): no file is polled while nothing happens. The system notifies per
 * folder (one handle for every watched file of a folder on Windows), and the watcher compares the files of that folder.
 * While a folder is watched its handle is open: on Windows the parents of the folder cannot be renamed meanwhile (the
 * rename is refused, access denied), and a rename of the watched folder itself, which goes through, gives no notification,
 * so the view keeps what it read of its files and they are no longer followed.
 *
 * A notification makes a file pending; it is taken once it has settled: the same size and time at two checks a check
 * apart (SettleMs) and readable, and several writes in a row give one change. That a file being written is not taken half
 * written rests on when the system notifies and on that check: on a local NTFS disk the change of a file is notified when
 * its writer closes it, so a writer that writes the file in one go is never taken in the middle; a writer that closes and
 * opens the file again between its parts, or a network drive, whose notifications may come at any time, can give a file
 * half written, which is then read as it is (a particle system that does not load keeps the one read last). A change
 * that keeps the time of a file is not seen, whatever its size, unless another change of the file is pending: the system
 * tells a change of a file by its time (on Windows QFileSystemWatcher compares its modification time, not its size), and
 * a write in the same tick of the file times as the state the system last saw keeps it. A file that was replaced
 * (written to another name and renamed over it, as image editors save) or deleted and created again is watched again;
 * while a file is missing, its folder is watched, so that it is taken when it comes back. filesChanged gives every file
 * that settled at a check, the files that are there (written, replaced, back) and those that are gone.
 */
class CDependencyWatcher : public QObject
{
	Q_OBJECT

public:
	/// The interval of the checks of a pending file, in milliseconds: a file is taken when it is the same at two checks.
	static const int SettleMs = 250;

	explicit CDependencyWatcher(QObject *parent = nullptr);

	/// The files to watch, absolute (any separators); a file no longer in the list is no longer watched. The state of a file
	/// watched already stays: what changed meanwhile is taken at its settling. A file new to the watch that read gives (by any
	/// spelling of its path), as it was when it was read, starts from that and is pending at once: when it differs from it once
	/// it has settled (written, replaced, gone or there since the read, before or after the system watches it), it is taken as
	/// changed, as its reader did not see it so. A file read does not give starts from how it is now. A file watched already
	/// that read gives otherwise than the watch last took it (read again, and changed since by a change the watch took for
	/// what had read it before: a revert, another model that reads the file) is taken the same way, from the stamp of the read.
	void setFiles(const QStringList &files, const QMap<QString, NLMTLDOC::SFileStamp> &read = QMap<QString, NLMTLDOC::SFileStamp>());
	/// The files watched, with '/' separators.
	QStringList files() const;
	/// Files with a change that has not settled yet.
	bool hasPending() const { return !m_Pending.isEmpty(); }
	/// The folders the system is asked to watch for missing files, and the files it is asked to watch (the tests).
	QStringList watchedPaths() const;
	/// A file as the watch knows it, by any spelling of its path: cleaned, with '/' separators, and in lower case where the
	/// system compares paths so (Windows).
	static QString keyOf(const QString &path);

signals:
	/// Files whose change settled: those that are there (written, replaced, created again) and those that are gone.
	void filesChanged(const QStringList &changed, const QStringList &vanished);

private:
	struct SStamp
	{
		bool Exists = false;
		qint64 Size = -1;
		qint64 Modified = 0;
		bool operator==(const SStamp &o) const { return Exists == o.Exists && Size == o.Size && Modified == o.Modified; }
		bool operator!=(const SStamp &o) const { return !(*this == o); }
	};
	struct SFile
	{
		QString Path;
		/// As the last change taken left it.
		SStamp Taken;
		/// As the last check of a pending change saw it.
		SStamp Seen;
		bool SeenOnce = false;
	};

	static SStamp stampOf(const QString &path);
	/// The file can be opened for reading (a writer that keeps it to itself is not done).
	static bool readable(const QString &path);
	void onFileChanged(const QString &path);
	void onDirectoryChanged(const QString &path);
	void markPending(const QString &key);
	void check();
	/// Asks the system for what it should watch now: each file that is there, the folder of each that is missing.
	void updateWatched();

	QFileSystemWatcher m_Watcher;
	QTimer m_Timer;
	/// By key (the path as the system compares paths)
	QMap<QString, SFile> m_Files;
	QSet<QString> m_Pending;
};

#endif // NL_MATERIAL_EDITOR_DEPENDENCY_WATCHER_H
