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

#include "shard_lock.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSysInfo>
#include <QThread>

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace {

const char *const s_ToolName = "servdash_gui";

#ifdef Q_OS_WIN
/// The byte that is locked, 2^62, far past the lines: servdash_cli locks the same one.
const DWORD s_LockOffsetHigh = 0x40000000;
#endif

struct CHolder
{
	qint64 Pid = 0;
	QString Tool;
	QString Host;
};

bool parseHolder(const QByteArray &bytes, CHolder &holder)
{
	const QStringList lines = QString::fromUtf8(bytes).split('\n');
	if (lines.isEmpty())
		return false;
	bool ok = false;
	holder.Pid = lines[0].trimmed().toLongLong(&ok);
	if (!ok)
		return false;
	holder.Tool = lines.value(1).trimmed();
	holder.Host = lines.value(2).trimmed();
	return true;
}

/// The lines of the dashboard that holds the lock, read again for a moment when it has not
/// written them yet (it locks the file, then writes them).
QString describeHolder(const QString &path)
{
	for (int attempt = 0; attempt < 25; ++attempt)
	{
		QFile file(path);
		CHolder holder;
		if (file.open(QIODevice::ReadOnly) && parseHolder(file.readAll(), holder))
			return QString("%1 (pid %2) on %3").arg(holder.Tool.isEmpty() ? QString("an unknown dashboard") : holder.Tool).arg(holder.Pid).arg(holder.Host);
		QThread::msleep(20);
	}
	return QString("a dashboard that has not written its name into '%1' yet").arg(QDir::toNativeSeparators(path));
}

/// The lock file, opened for reading and writing and made when missing; -1 with the reason in
/// error when it cannot be.
qintptr openLockFile(const QString &path, QString &error)
{
#ifdef Q_OS_WIN
	// shared as servdash_cli opens it, so either tool can read the lines of the other
	const QString native = QDir::toNativeSeparators(path);
	HANDLE handle = CreateFileW(reinterpret_cast<LPCWSTR>(native.utf16()), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
	    nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (handle == INVALID_HANDLE_VALUE)
	{
		error = qt_error_string((int)GetLastError());
		return -1;
	}
	return (qintptr)handle;
#else
	// readable by this user only: another account that could open it could hold the lock shared, and no dashboard
	// could then take the shard
	const int fd = ::open(QFile::encodeName(path).constData(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
	if (fd < 0)
		error = qt_error_string(errno);
	return fd;
#endif
}

void closeLockFile(qintptr file)
{
#ifdef Q_OS_WIN
	CloseHandle((HANDLE)file);
#else
	::close((int)file);
#endif
}

/// Takes the exclusive lock without waiting: 1 when taken, 0 when another holds it, -1 with the
/// reason in error when the file cannot be locked.
int tryLock(qintptr file, QString &error)
{
#ifdef Q_OS_WIN
	OVERLAPPED overlapped = {};
	overlapped.OffsetHigh = s_LockOffsetHigh;
	if (LockFileEx((HANDLE)file, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &overlapped))
		return 1;
	const DWORD code = GetLastError();
	if (code == ERROR_LOCK_VIOLATION)
		return 0;
	error = qt_error_string((int)code);
	return -1;
#else
	for (;;)
	{
		if (flock((int)file, LOCK_EX | LOCK_NB) == 0)
			return 1;
		if (errno == EINTR)
			continue;
		if (errno == EWOULDBLOCK)
			return 0;
		error = qt_error_string(errno);
		return -1;
	}
#endif
}

/// Replaces the content of the lock file with lines; false when it cannot be written.
bool writeLines(qintptr file, const QByteArray &lines)
{
#ifdef Q_OS_WIN
	LARGE_INTEGER start;
	start.QuadPart = 0;
	DWORD written = 0;
	return SetFilePointerEx((HANDLE)file, start, nullptr, FILE_BEGIN) && SetEndOfFile((HANDLE)file)
	    && (lines.isEmpty() || (WriteFile((HANDLE)file, lines.constData(), (DWORD)lines.size(), &written, nullptr) && written == (DWORD)lines.size()));
#else
	return ftruncate((int)file, 0) == 0 && (lines.isEmpty() || pwrite((int)file, lines.constData(), (size_t)lines.size(), 0) == (ssize_t)lines.size());
#endif
}

} // namespace

CShardLock::CShardLock()
{
}

CShardLock::~CShardLock()
{
	release();
}

QString CShardLock::lockPath(const QString &iniPath)
{
	QFileInfo info(iniPath);
	return info.dir().filePath(info.completeBaseName() + ".servdash.lock");
}

bool CShardLock::acquire(const QString &iniPath, QString &error)
{
	release();
	const QString path = lockPath(iniPath);
	const QString name = QFileInfo(iniPath).fileName();
	QString reason;
	const qintptr file = openLockFile(path, reason);
	if (file == -1)
	{
		error = QString("Cannot open the lock '%1' of the shard: %2").arg(QDir::toNativeSeparators(path), reason);
		return false;
	}
	// a look of servdash_cli holds the byte shared for a moment: tried again a few times
	for (int attempt = 0; attempt < 5; ++attempt)
	{
		const int locked = tryLock(file, reason);
		if (locked < 0)
		{
			closeLockFile(file);
			error = QString("Cannot lock '%1': %2. The dashboard holds a file lock there while it runs, so the folder of the shard's ini file "
			                "must be on a file system that supports file locks (a local disk does; some network and FUSE mounts do not)")
			            .arg(QDir::toNativeSeparators(path), reason);
			return false;
		}
		if (locked > 0)
		{
			const QByteArray lines = QString("%1\n%2\n%3\n").arg(QCoreApplication::applicationPid()).arg(s_ToolName, QSysInfo::machineHostName()).toUtf8();
			if (!writeLines(file, lines))
			{
				closeLockFile(file);
				error = QString("Cannot write '%1'").arg(QDir::toNativeSeparators(path));
				return false;
			}
			m_Path = path;
			m_File = file;
			return true;
		}
		QThread::msleep(10);
	}
	closeLockFile(file);
	error = QString("'%1' is already open in %2.").arg(name, describeHolder(path));
	return false;
}

void CShardLock::release()
{
	if (m_File == -1)
		return;
	// the lines go while the lock is still held; the lock goes when the file closes, the file stays
	writeLines(m_File, QByteArray());
	closeLockFile(m_File);
	m_File = -1;
	m_Path.clear();
}
