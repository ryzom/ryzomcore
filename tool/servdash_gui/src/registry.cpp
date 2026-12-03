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

#include "registry.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>

#include <algorithm>

#ifndef Q_OS_WIN
#include <errno.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace Registry {

QString toolName()
{
	return "servdash_gui";
}

bool directory(QString &dir, bool create, QString &error)
{
#ifdef Q_OS_WIN
	const QString base = qEnvironmentVariable("LOCALAPPDATA");
	if (base.isEmpty())
	{
		error = "LOCALAPPDATA is not set, so there is no registry of running dashboards (%LOCALAPPDATA%\\servdash\\sessions); it is never put "
		        "elsewhere: run servdash_gui as a user with a profile, or set LOCALAPPDATA to the local application data folder of this user";
		return false;
	}
	dir = QDir(base).filePath("servdash/sessions");
	if (create && !QDir().mkpath(dir))
	{
		error = QString("Cannot create the registry of running dashboards '%1'").arg(QDir::toNativeSeparators(dir));
		return false;
	}
	return true;
#else
#ifdef Q_OS_MACOS
	// macOS has no XDG_RUNTIME_DIR: the temporary folder of the user that the system gives, the one in /var/folders
	char buffer[4096];
	const size_t size = confstr(_CS_DARWIN_USER_TEMP_DIR, buffer, sizeof(buffer));
	if (size == 0 || size > sizeof(buffer))
	{
		error = "macOS does not give the temporary folder of this user (confstr _CS_DARWIN_USER_TEMP_DIR), so there is no registry of running "
		        "dashboards; it is never put in /tmp, where another account could make it first: run servdash_gui in a session of the user that "
		        "logged in";
		return false;
	}
	const QString base = QFile::decodeName(buffer);
#else
	const QString base = qEnvironmentVariable("XDG_RUNTIME_DIR");
	if (base.isEmpty())
	{
		error = "XDG_RUNTIME_DIR is not set, so there is no registry of running dashboards ($XDG_RUNTIME_DIR/servdash.sessions); it is never put "
		        "in /tmp, where another account could make it first: log in through a session that sets XDG_RUNTIME_DIR (pam_systemd), or set it "
		        "to a folder of this user with mode 0700";
		return false;
	}
#endif
	dir = QDir(base).filePath("servdash.sessions");
	const QByteArray path = QFile::encodeName(dir);
	struct stat st;
	if (lstat(path.constData(), &st) != 0)
	{
		int code = errno;
		// nothing there yet: no record to read
		if (code == ENOENT && !create)
			return true;
		if (code != ENOENT || (mkdir(path.constData(), 0700) != 0 && errno != EEXIST) || lstat(path.constData(), &st) != 0)
		{
			error = QString("Cannot make the registry of running dashboards '%1': %2").arg(dir, QString::fromLocal8Bit(strerror(errno)));
			return false;
		}
	}
	// the records name the endpoints the tools connect to: nobody else may put one there
	if (!S_ISDIR(st.st_mode) || st.st_uid != geteuid() || (st.st_mode & 077) != 0)
	{
		error = QString("The registry of running dashboards '%1' must be a folder of this user with mode 0700, and it is not: another account "
		                "may have made it first. Remove it (or chmod 700 it, if it is yours)")
		            .arg(dir);
		return false;
	}
	return true;
#endif
}

QString idFor(const QString &iniPath)
{
	// the same key as servdash_cli: the canonical native path, lower cased on Windows
	QFileInfo info(iniPath);
	QString key = info.canonicalFilePath();
	if (key.isEmpty())
		key = info.absoluteFilePath();
	key = QDir::toNativeSeparators(key);
#ifdef Q_OS_WIN
	key = key.toLower();
#endif
	const QByteArray bytes = key.toUtf8();
	quint64 hash = Q_UINT64_C(0xcbf29ce484222325);
	for (char c : bytes)
	{
		hash ^= (quint64)(uchar)c;
		hash *= Q_UINT64_C(0x100000001b3);
	}
	return QString("%1").arg(hash, 16, 16, QChar('0'));
}

QString endpointName(const QString &what)
{
	const QString random = QString("%1").arg(QRandomGenerator::system()->generate64(), 16, 16, QChar('0'));
	return QString("servdash_gui.%1.").arg(QCoreApplication::applicationPid()) + what + "." + random;
}

bool write(const CRecord &record, QString &error)
{
	QString dir;
	if (!directory(dir, true, error))
		return false;
	QJsonObject o;
	o["id"] = record.Id;
	o["ini_path"] = record.IniPath;
	o["title"] = record.Title;
	o["endpoint"] = record.Endpoint;
	o["pid"] = record.Pid;
	o["started"] = record.Started;
	o["tool"] = record.Tool;
	QFile file(QDir(dir).filePath(record.Id + ".json"));
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
	{
		error = QString("Cannot write '%1': %2").arg(file.fileName(), file.errorString());
		return false;
	}
	file.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
	return true;
}

void remove(const QString &id)
{
	QString dir, error;
	if (directory(dir, false, error))
		QFile::remove(QDir(dir).filePath(id + ".json"));
}

bool read(QVector<CRecord> &records, QString &error)
{
	records.clear();
	QString path;
	if (!directory(path, false, error))
		return false;
	QDir dir(path);
	for (const QFileInfo &info : dir.entryInfoList(QStringList() << "*.json", QDir::Files))
	{
		QFile file(info.absoluteFilePath());
		if (!file.open(QIODevice::ReadOnly))
			continue;
		const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
		if (!doc.isObject())
			continue;
		const QJsonObject o = doc.object();
		CRecord record;
		record.Id = o.value("id").toString();
		record.IniPath = o.value("ini_path").toString();
		record.Title = o.value("title").toString();
		record.Endpoint = o.value("endpoint").toString();
		record.Pid = (qint64)o.value("pid").toDouble();
		record.Started = (qint64)o.value("started").toDouble();
		record.Tool = o.value("tool").toString();
		if (record.Tool.isEmpty())
			record.Tool = "servdash_cli";
		if (!record.Id.isEmpty() && !record.Endpoint.isEmpty())
			records.append(record);
	}
	std::sort(records.begin(), records.end(), [](const CRecord &a, const CRecord &b) { return a.Started != b.Started ? a.Started < b.Started : a.Id < b.Id; });
	return true;
}

} // namespace Registry
