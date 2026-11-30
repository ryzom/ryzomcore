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
	const QString given = QDir::fromNativeSeparators(path);
	// a network share or a device namespace ('\\server\share', '\\.\COM1', '\\?\C:\...'): never, also as the reference
	// of a model joined to its folder ('<folder>///server/share/...')
	if (given.contains("//"))
	{
		reason = "a network or device path is never read; the files of a model lie beside it, or in the graphics folder of its project";
		return false;
	}
	// a device name as a part (CON, NUL, COM1, ... with any extension), an alternate data stream ('file:stream')
	static const QRegularExpression device("^(con|prn|aux|nul|conin\\$|conout\\$|com[0-9]|lpt[0-9])(\\..*)?$", QRegularExpression::CaseInsensitiveOption);
	const QStringList parts = given.split('/', Qt::SkipEmptyParts);
	for (int i = 0; i < parts.size(); ++i)
	{
		const QString part = parts[i].trimmed();
		if (device.match(part).hasMatch())
		{
			reason = QString("'%1' is a device name, never read").arg(parts[i]);
			return false;
		}
		// the drive of an absolute path is the only colon
		if (part.contains(':') && !(i == 0 && part.size() == 2 && part[1] == ':'))
		{
			reason = QString("'%1' names a stream of a file or another drive, never read").arg(parts[i]);
			return false;
		}
	}
	// where the path ends once '.' and '..' are resolved (a relative one from the folder of the model)
	const QString absolute = QDir::isAbsolutePath(given) ? given : m_Folder + '/' + given;
	const QString clean = QDir::cleanPath(absolute);
	if (inFolder(clean, m_Folder) || inFolder(clean, m_Graphics))
		return true;
	reason = m_Graphics.isEmpty()
	    ? QString("it lies outside the folder of the model ('%1'), and only files in that folder or below it are read").arg(QDir::toNativeSeparators(m_Folder))
	    : QString("it lies outside the folder of the model and the graphics folder of the project ('%1'), and only files in these are read")
	          .arg(QDir::toNativeSeparators(m_Graphics));
	return false;
}

} // namespace NLMTLDOC
