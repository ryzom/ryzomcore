// Ryzom Core - MMORPG Framework <https://wiki.ryzom.dev/>
// Copyright (C) 2026  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as
// published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.

#ifndef SERVDASH_SHARD_LOCK_H
#define SERVDASH_SHARD_LOCK_H

#include <QString>

/// The lock that keeps a shard from being launched twice, shared with servdash_cli: a file next
/// to the ini, `<stem>.servdash.lock`, that the dashboard of the shard keeps locked while it runs,
/// with a lock of the system, so two dashboards cannot both hold it however they race, and the
/// lock goes with its process, a crashed one included. On Windows it is an exclusive LockFileEx of
/// one byte far past the content, the same byte in both tools, so the lines stay readable to
/// others; elsewhere it is an exclusive flock of the file. The holder writes three lines into the
/// file, its pid, its tool name and its host name, which only name it in messages. The file is
/// never removed: a dashboard that removed it could leave another one holding the lock of a file
/// that has no name, while a third one locks a new file under it.
class CShardLock
{
public:
	CShardLock();
	~CShardLock();

	/// Takes the lock for this process; on failure `error` says who has it, or why the lock
	/// cannot be taken.
	bool acquire(const QString &iniPath, QString &error);
	void release();

	static QString lockPath(const QString &iniPath);

private:
	CShardLock(const CShardLock &) = delete;
	CShardLock &operator=(const CShardLock &) = delete;

	QString m_Path;
	/// The open lock file, which holds the lock: a HANDLE on Windows, a file descriptor elsewhere.
	qintptr m_File = -1;
};

#endif // SERVDASH_SHARD_LOCK_H
