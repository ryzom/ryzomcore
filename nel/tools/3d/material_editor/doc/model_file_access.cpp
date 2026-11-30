/**
 * \file model_file_access.cpp
 * \brief The files an import of a model may open besides the model file: the folder of the model and below it, the
 * project's graphics folder.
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

#include "doc/model_file_access.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace NLMTLDOC {

namespace {

/// Absolute, '/' separators, '.' and '..' resolved, no trailing slash.
QString cleanFolder(const QString &folder)
{
	QString clean = QDir::cleanPath(QDir::fromNativeSeparators(folder));
	if (clean.size() > 1 && clean.endsWith('/') && !clean.endsWith(":/"))
		clean.chop(1);
	return clean;
}

/// Where a file or a folder that exists really is, '/' separators: its links resolved and, on Windows, its short (8.3)
/// names long (GetFinalPathNameByHandle); empty when it is not there or cannot be opened to ask.
QString realPath(const QString &path)
{
#ifdef Q_OS_WIN
	const std::wstring wide = QDir::toNativeSeparators(path).toStdWString();
	// no access asked: the handle only names the file
	const HANDLE handle = CreateFileW(wide.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
	    FILE_FLAG_BACKUP_SEMANTICS, nullptr);
	if (handle == INVALID_HANDLE_VALUE)
		return QString();
	wchar_t buffer[32768];
	const DWORD length = GetFinalPathNameByHandleW(handle, buffer, (DWORD)(sizeof(buffer) / sizeof(buffer[0])), FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
	CloseHandle(handle);
	if (length == 0 || length >= sizeof(buffer) / sizeof(buffer[0]))
		return QString();
	QString real = QDir::fromNativeSeparators(QString::fromWCharArray(buffer, (int)length));
	// '\\?\C:\...' and '\\?\UNC\server\...'
	if (real.startsWith("//?/UNC/", Qt::CaseInsensitive))
		real = "//" + real.mid(8);
	else if (real.startsWith("//?/"))
		real = real.mid(4);
	return QDir::cleanPath(real);
#else
	return QFileInfo(path).canonicalFilePath();
#endif
}

/// Whether a clean path lies in a clean folder (the folder itself included).
bool inFolder(const QString &path, const QString &folder)
{
#ifdef Q_OS_WIN
	const Qt::CaseSensitivity sensitivity = Qt::CaseInsensitive;
#else
	const Qt::CaseSensitivity sensitivity = Qt::CaseSensitive;
#endif
	if (folder.isEmpty())
		return false;
	if (path.compare(folder, sensitivity) == 0)
		return true;
	const QString prefix = folder.endsWith('/') ? folder : folder + '/';
	return path.startsWith(prefix, sensitivity);
}

} // namespace

CModelFileAccess::CModelFileAccess(const QString &model, const QString &graphics)
    : m_Folder(cleanFolder(QFileInfo(model).absolutePath()))
    , m_Graphics(graphics.isEmpty() ? QString() : cleanFolder(graphics))
{
	m_RealFolder = realPath(m_Folder);
	m_RealGraphics = m_Graphics.isEmpty() ? QString() : realPath(m_Graphics);
}

bool CModelFileAccess::allowFile(const std::string &path, std::string &reason) const
{
	QString why;
	if (allowed(QString::fromUtf8(path.c_str()), why))
		return true;
	reason = why.toUtf8().constData();
	return false;
}

bool CModelFileAccess::allowed(const QString &path, QString &reason) const
{
	// a network share or a device namespace ('\\server\share', '\\.\COM1', '\\?\C:\...'): two separators at the start
	// (white space before them aside), looked at before anything changes the path; two inside a path are one, as the
	// system takes them
	int lead = 0;
	while (lead < path.size() && path[lead].isSpace())
		++lead;
	const QString start = path.mid(lead, 2);
	const auto separator = [](QChar c) { return c == '/' || c == '\\'; };
	if (start.size() == 2 && separator(start[0]) && separator(start[1]))
	{
		reason = "a network or device path is never read; the files of a model lie beside it, or in the graphics folder of its project";
		return false;
	}
	const QString given = QDir::fromNativeSeparators(path);
	// the parts as the system takes them: no empty one; on Windows without trailing dots and spaces
	static const QRegularExpression device("^(con|prn|aux|nul|conin\\$|conout\\$|com[0-9\\x{00b9}\\x{00b2}\\x{00b3}]|lpt[0-9\\x{00b9}\\x{00b2}\\x{00b3}])$",
	    QRegularExpression::CaseInsensitiveOption);
	const QStringList parts = given.split('/', Qt::SkipEmptyParts);
	QStringList taken;
	for (int i = 0; i < parts.size(); ++i)
	{
		QString part = parts[i];
#ifdef Q_OS_WIN
		if (part != "." && part != "..")
		{
			while (!part.isEmpty() && (part.endsWith('.') || part.endsWith(' ')))
				part.chop(1);
			if (part.isEmpty())
			{
				reason = QString("'%1' names nothing once the system drops its trailing dots and spaces, never read").arg(parts[i]);
				return false;
			}
		}
#endif
		// a device name before the first dot, its trailing spaces dropped ('nul', 'NUL.bin', 'nul .bin')
		QString base = part.section('.', 0, 0);
		while (!base.isEmpty() && base.endsWith(' '))
			base.chop(1);
		if (device.match(base).hasMatch())
		{
			reason = QString("'%1' is a device name, never read").arg(parts[i]);
			return false;
		}
		// the drive of an absolute path is the only colon ('C:name' is relative to the folder of drive C)
		if (part.contains(':') && !(i == 0 && part.size() == 2 && part[1] == ':' && QDir::isAbsolutePath(given)))
		{
			reason = QString("'%1' names a stream of a file or another drive, never read").arg(parts[i]);
			return false;
		}
		taken << part;
	}
	QString joined = taken.join('/');
	if (given.startsWith('/'))
		joined.prepend('/');
	// where the path ends once '.' and '..' are resolved (a relative one from the folder of the model)
	const QString absolute = QDir::isAbsolutePath(joined) ? joined : m_Folder + '/' + joined;
	const QString clean = QDir::cleanPath(absolute);
	// a file that is there by where it really is (a short name, a link), one that is not by its path
	const QString real = QFileInfo::exists(clean) ? realPath(clean) : QString();
	const bool inside = real.isEmpty() ? (inFolder(clean, m_Folder) || inFolder(clean, m_Graphics))
	                                   : (inFolder(real, m_RealFolder) || inFolder(real, m_RealGraphics));
	if (inside)
		return true;
	reason = m_Graphics.isEmpty()
	    ? QString("it lies outside the folder of the model ('%1'), and only files in that folder or below it are read").arg(QDir::toNativeSeparators(m_Folder))
	    : QString("it lies outside the folder of the model and the graphics folder of the project ('%1'), and only files in these are read")
	          .arg(QDir::toNativeSeparators(m_Graphics));
	return false;
}

} // namespace NLMTLDOC
