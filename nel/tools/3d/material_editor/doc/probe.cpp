/**
 * \file probe.cpp
 * \brief See probe.h.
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

#include "probe.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTimer>
#include <QVariant>

#include <cstdio>

#include <nel/misc/path.h>
#include <nel/3d/material.h>

#include "document.h"
#include "session.h"
#include "user_folders.h"

#ifdef NL_MTLED_WITH_MAX
#include "../../pipeline_max_export_common/max_load.h"
#endif

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <stdlib.h>
#endif

namespace NLMTLDOC {

const char *ProbeLinePrefix = "PROBE";
const char *ProbeUsesPrefix = "PROBEUSES";
const char *ProbeStopVariable = "NL_MTLED_PROBE_STOP";

namespace {

const char *s_RecordHeader = "nl_material_editor probe 2";

QString stampText(const QString &path)
{
	QFileInfo info(path);
	if (!info.exists())
		return "absent";
	return QString("%1 %2").arg(info.size()).arg(info.lastModified().toMSecsSinceEpoch());
}

QString escapeLine(const QString &text)
{
	QString r = text;
	r.replace('\\', "\\\\");
	r.replace('\n', "\\n");
	r.replace('\r', "\\r");
	r.replace('\t', "\\t");
	return r;
}

QString unescapeLine(const QString &text)
{
	QString r;
	for (int i = 0; i < text.size(); ++i)
	{
		if (text[i] != '\\' || i + 1 >= text.size())
		{
			r += text[i];
			continue;
		}
		const QChar c = text[++i];
		if (c == 'n')
			r += '\n';
		else if (c == 'r')
			r += '\r';
		else if (c == 't')
			r += '\t';
		else
			r += c;
	}
	return r;
}

const char *outcomeName(SProbeResult::TOutcome outcome)
{
	switch (outcome)
	{
	case SProbeResult::Ok:
		return "ok";
	case SProbeResult::Failed:
		return "failed";
	case SProbeResult::Crashed:
		return "crashed";
	case SProbeResult::TimedOut:
		return "timedout";
	case SProbeResult::NotStarted:
		return "notstarted";
	}
	return "?";
}

bool outcomeFromName(const QString &name, SProbeResult::TOutcome &outcome)
{
	const SProbeResult::TOutcome all[] = { SProbeResult::Ok, SProbeResult::Failed, SProbeResult::Crashed };
	for (size_t i = 0; i < sizeof(all) / sizeof(all[0]); ++i)
	{
		if (name == outcomeName(all[i]))
		{
			outcome = all[i];
			return true;
		}
	}
	return false;
}

/// The last line of a text that is not empty.
QString lastLine(const QString &text)
{
	const QStringList lines = text.split('\n');
	for (int i = lines.size() - 1; i >= 0; --i)
	{
		const QString line = lines[i].trimmed();
		if (!line.isEmpty())
			return line;
	}
	return QString();
}

} // namespace

CProbe::CProbe(QObject *parent)
    : QObject(parent)
    , m_CacheUsable(true)
{
}

CProbe::~CProbe()
{
	for (std::map<QString, QProcess *>::iterator it = m_Running.begin(); it != m_Running.end(); ++it)
	{
		QProcess *process = it->second;
		process->disconnect(this);
		process->kill();
		process->waitForFinished(5000);
		delete process;
	}
	m_Running.clear();
}

void CProbe::setSettings(const SProbeSettings &settings)
{
	m_Settings = settings;
}

void CProbe::setCacheFolder(const QString &folder)
{
	m_CacheFolder = folder;
	m_CacheError.clear();
	m_CacheUsable = true;
}

QString CProbe::normalised(const QString &file) const
{
	QString path = QDir::cleanPath(QFileInfo(file).absoluteFilePath());
#ifdef Q_OS_WIN
	path = path.toLower();
#endif
	return path;
}

QString CProbe::cacheKey(const QString &file) const
{
	return QStringList({ normalised(file), stampText(file), QDir::cleanPath(m_Settings.Executable), stampText(m_Settings.Executable),
	                       m_Settings.Root, m_Settings.Graphics, m_Settings.AllGeometryNodes ? "all" : "exported" })
	    .join('\t');
}

QString CProbe::recordPath(const QString &file) const
{
	const QByteArray hash = QCryptographicHash::hash(normalised(file).toUtf8(), QCryptographicHash::Sha1).toHex();
	return QDir(m_CacheFolder).filePath(QString::fromLatin1(hash) + ".probe");
}

bool CProbe::usesUnchanged(const QStringList &uses, const QStringList &stamps)
{
	if (uses.size() != stamps.size())
		return false;
	for (int i = 0; i < uses.size(); ++i)
	{
		if (stampText(uses[i]) != stamps[i])
			return false;
	}
	return true;
}

QString CProbe::workingFolder() const
{
	if (!m_WorkingFolder.isEmpty())
		return m_WorkingFolder;
	// a folder of its own, not the cache: the editor clears the cache, and what a child leaves there is to be read
	return probeWorkingFolder();
}

bool CProbe::cachedResult(const QString &file, SProbeResult &result) const
{
	if (!QFileInfo(file).isFile())
		return false;
	const QString key = cacheKey(file);
	std::map<QString, SMemoryRecord>::const_iterator it = m_Memory.find(normalised(file));
	if (it != m_Memory.end())
	{
		if (it->second.Key != key || !usesUnchanged(it->second.Result.Uses, it->second.UseStamps))
			return false;
		result = it->second.Result;
		result.FromCache = true;
		result.Output.clear();
		return true;
	}
	if (m_CacheFolder.isEmpty() || !m_CacheUsable)
		return false;
	QFile record(recordPath(file));
	if (!record.open(QIODevice::ReadOnly))
		return false;
	// the header, the key, the outcome, the exit code, the message, the number of used files, then
	// each used file and its stamp
	const QStringList lines = QString::fromUtf8(record.readAll()).split('\n');
	if (lines.size() < 6 || lines[0] != s_RecordHeader || unescapeLine(lines[1]) != key)
		return false;
	SProbeResult r;
	bool exitOk = false;
	if (!outcomeFromName(lines[2], r.Outcome))
		return false;
	r.ExitCode = lines[3].toInt(&exitOk);
	if (!exitOk)
		return false;
	r.Message = unescapeLine(lines[4]);
	bool countOk = false;
	const int uses = lines[5].toInt(&countOk);
	if (!countOk || uses < 0 || lines.size() < 6 + 2 * uses)
		return false;
	QStringList stamps;
	for (int i = 0; i < uses; ++i)
	{
		r.Uses << unescapeLine(lines[6 + 2 * i]);
		stamps << unescapeLine(lines[7 + 2 * i]);
	}
	if (!usesUnchanged(r.Uses, stamps))
		return false;
	r.FromCache = true;
	SMemoryRecord memory;
	memory.Key = key;
	memory.Result = r;
	memory.UseStamps = stamps;
	const_cast<CProbe *>(this)->m_Memory[normalised(file)] = memory;
	result = r;
	return true;
}

void CProbe::forget(const QString &file)
{
	m_Memory.erase(normalised(file));
	if (!m_CacheFolder.isEmpty())
		QFile::remove(recordPath(file));
}

void CProbe::reportCacheError(const QString &message)
{
	if (!m_CacheUsable)
		return;
	m_CacheUsable = false;
	m_CacheError = message;
	emit cacheProblem(message);
}

void CProbe::store(const QString &file, const SProbeResult &result)
{
	// A result that says nothing about the file is not kept
	if (result.Outcome == SProbeResult::TimedOut || result.Outcome == SProbeResult::NotStarted)
		return;
	SMemoryRecord memory;
	memory.Key = cacheKey(file);
	memory.Result = result;
	memory.Result.Output.clear();
	for (int i = 0; i < result.Uses.size(); ++i)
		memory.UseStamps << stampText(result.Uses[i]);
	m_Memory[normalised(file)] = memory;
	// A failure is kept for this session only: its cause may pass (a file locked by a backup or a
	// scan, a child that was stopped), and a later session tries again
	if (!result.ok() || m_CacheFolder.isEmpty() || !m_CacheUsable)
		return;
	if (!QDir().mkpath(m_CacheFolder))
	{
		reportCacheError(QString("The folder '%1', where the editor keeps the results of checking files before they load, cannot be created: "
		                         "each file is checked again after every start of the editor. Check the rights of the per-user NeL folder.")
		        .arg(QDir::toNativeSeparators(m_CacheFolder)));
		return;
	}
	QSaveFile record(recordPath(file));
	bool ok = record.open(QIODevice::WriteOnly);
	if (ok)
	{
		QString text = QString(s_RecordHeader) + "\n" + escapeLine(memory.Key) + "\n" + outcomeName(result.Outcome) + "\n"
		    + QString::number(result.ExitCode) + "\n" + escapeLine(result.Message) + "\n" + QString::number(result.Uses.size()) + "\n";
		for (int i = 0; i < result.Uses.size(); ++i)
			text += escapeLine(result.Uses[i]) + "\n" + escapeLine(memory.UseStamps[i]) + "\n";
		ok = record.write(text.toUtf8()) >= 0 && record.commit();
	}
	if (!ok)
		reportCacheError(QString("The results of checking files before they load cannot be saved in '%1' (%2): each file is checked again after "
		                         "every start of the editor. Check the rights of the folder and the free space.")
		        .arg(QDir::toNativeSeparators(m_CacheFolder), record.errorString()));
}

QStringList CProbe::arguments(const QString &file) const
{
	QStringList args;
	args << "--probe" << file;
	if (!m_Settings.Root.isEmpty())
		args << "--root" << m_Settings.Root;
	if (!m_Settings.Graphics.isEmpty())
		args << "--graphics" << m_Settings.Graphics;
	if (m_Settings.AllGeometryNodes)
		args << "--probe-all-nodes";
	return args;
}

static void prepareProcess(QProcess &process, const SProbeSettings &settings, const QStringList &args, const QString &workingFolder)
{
	QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
	// The child shows nothing: no crash report tool, no window system
	env.insert("NL_REPORT_TOOL", "0");
	env.insert("QT_QPA_PLATFORM", "offscreen");
	process.setProcessEnvironment(env);
	process.setProgram(settings.Executable);
	process.setArguments(args);
	// What the libraries write when they stop (their dump and report files) goes into the current
	// folder of the child: a folder of the probe's own, never the editor's current folder
	QDir().mkpath(workingFolder);
	process.setWorkingDirectory(workingFolder);
}

SProbeResult CProbe::resultOf(QProcess &process, bool timedOut) const
{
	SProbeResult r;
	const QString out = QString::fromUtf8(process.readAllStandardOutput());
	const QString err = QString::fromUtf8(process.readAllStandardError());
	r.Output = out + err;
	const QString file = process.arguments().size() > 1 ? process.arguments()[1] : QString();
	if (process.error() == QProcess::FailedToStart)
	{
		r.Outcome = SProbeResult::NotStarted;
		r.Message = QString("'%1' cannot be started: %2").arg(QDir::toNativeSeparators(m_Settings.Executable), process.errorString());
		return r;
	}
	if (timedOut)
	{
		r.Outcome = SProbeResult::TimedOut;
		r.Message = QString("Loading '%1' did not finish within %2 s, so it is not opened.").arg(file, QString::number(m_Settings.TimeoutMs / 1000));
		return r;
	}
	r.ExitCode = process.exitCode();
	// The probe's own line, the last one, and the files the load read before it
	const QString prefix = QString(ProbeLinePrefix) + "\t";
	const QString usesPrefix = QString(ProbeUsesPrefix) + "\t";
	// a carriage return alone ends a line too: what the libraries print to the console before the probe's lines (a
	// progress line rewritten in place) may end with one and no line feed
	static const QRegularExpression lineEnd("[\r\n]");
	const QStringList lines = out.split(lineEnd);
	for (int i = 0; i < lines.size(); ++i)
	{
		const QString &line = lines[i];
		if (line.startsWith(usesPrefix))
			r.Uses << line.mid(usesPrefix.size());
	}
	for (int i = lines.size() - 1; i >= 0; --i)
	{
		const QString &line = lines[i];
		if (!line.startsWith(prefix))
			continue;
		const QStringList parts = line.split('\t');
		const QString status = parts.size() > 1 ? parts[1] : QString();
		const QString message = parts.size() > 2 ? parts.mid(2).join(' ') : QString();
		if (status == "ok" && process.exitStatus() == QProcess::NormalExit && r.ExitCode == ProbeExitOk)
		{
			r.Outcome = SProbeResult::Ok;
			r.Message = message;
			return r;
		}
		if (status == "failed")
		{
			r.Outcome = SProbeResult::Failed;
			r.Message = message;
			return r;
		}
		break;
	}
	r.Outcome = SProbeResult::Crashed;
	QString last = lastLine(err);
	if (last.isEmpty())
		last = lastLine(out);
	if (process.exitStatus() == QProcess::CrashExit)
		r.Message = "it crashed";
	else if ((uint)r.ExitCode > 255)
		r.Message = QString("exit code %1 (0x%2)").arg(r.ExitCode).arg((uint)r.ExitCode, 8, 16, QChar('0'));
	else
		r.Message = QString("exit code %1").arg(r.ExitCode);
	if (!last.isEmpty())
		r.Message += QString(", last output: %1").arg(last);
	return r;
}

bool CProbe::running(const QString &file) const
{
	return m_Running.find(normalised(file)) != m_Running.end();
}

void CProbe::start(const QString &file)
{
	if (running(file))
		return;
	SProbeResult cached;
	if (cachedResult(file, cached))
	{
		QPointer<CProbe> self(this);
		QTimer::singleShot(0, this, [self, file, cached]() {
			if (self)
				emit self->finished(file, cached);
		});
		return;
	}
	QProcess *process = new QProcess(this);
	prepareProcess(*process, m_Settings, arguments(file), workingFolder());
	m_Running[normalised(file)] = process;
	QTimer *timer = new QTimer(process);
	timer->setSingleShot(true);
	process->setProperty("nlmtled_timed_out", false);
	connect(timer, &QTimer::timeout, process, [process]() {
		process->setProperty("nlmtled_timed_out", true);
		process->kill();
	});
	connect(process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
	    [this, process, file](int, QProcess::ExitStatus) { onFinished(process, file, process->property("nlmtled_timed_out").toBool()); });
	connect(process, &QProcess::errorOccurred, this, [this, process, file](QProcess::ProcessError e) {
		if (e == QProcess::FailedToStart)
			onFinished(process, file, false);
	});
	process->start();
	timer->start(m_Settings.TimeoutMs);
}

void CProbe::onFinished(QProcess *process, const QString &file, bool timedOut)
{
	std::map<QString, QProcess *>::iterator it = m_Running.find(normalised(file));
	if (it == m_Running.end() || it->second != process)
		return;
	m_Running.erase(it);
	SProbeResult result = resultOf(*process, timedOut);
	store(file, result);
	process->disconnect(this);
	process->deleteLater();
	emit finished(file, result);
}

SProbeResult CProbe::run(const QString &file)
{
	SProbeResult result;
	if (cachedResult(file, result))
		return result;
	QProcess process;
	prepareProcess(process, m_Settings, arguments(file), workingFolder());
	process.start();
	if (!process.waitForStarted(30000))
		return resultOf(process, false);
	bool timedOut = false;
	if (!process.waitForFinished(m_Settings.TimeoutMs))
	{
		timedOut = true;
		process.kill();
		process.waitForFinished(5000);
	}
	result = resultOf(process, timedOut);
	store(file, result);
	return result;
}

// ---------------------------------------------------------------------------------------------
// The child

namespace {

void printProbeLine(bool ok, const QString &text)
{
	QString clean = text;
	clean.replace('\t', ' ');
	clean.replace('\r', ' ');
	clean.replace('\n', ' ');
	fprintf(stdout, "%s\t%s\t%s\n", ProbeLinePrefix, ok ? "ok" : "failed", clean.toUtf8().constData());
	fflush(stdout);
}

} // namespace

int runProbeMode(const QString &file, const QString &root, const QString &graphics, bool allGeometryNodes)
{
#ifdef Q_OS_WIN
	// A stop of the libraries ends the process without a dialog
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
	_set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
	if (file.isEmpty())
	{
		printProbeLine(false, "No file to probe.");
		return ProbeExitUsage;
	}
	if (graphics.isEmpty())
	{
		printProbeLine(false, QString("No graphics folder for '%1': pass --root or --graphics.").arg(file));
		return ProbeExitFailed;
	}
	CSession session;
	session.setProbing(false);
	SDocumentOptions options;
	options.AllGeometryNodes = allGeometryNodes;
	session.setOptions(options);
	QString error;
	if (!session.useProject(root, graphics, &error))
	{
		printProbeLine(false, error);
		return ProbeExitFailed;
	}
	if (!QFileInfo(file).isFile())
	{
		printProbeLine(false, QString("'%1' does not exist.").arg(file));
		return ProbeExitFailed;
	}
	CDocument *doc = session.open(file, OpenBlocking, &error);
	if (!doc)
	{
		printProbeLine(false, error);
		return ProbeExitFailed;
	}
	// For the tests of a child the libraries stop (the editor never sets it): the stop of the libraries after the
	// load, as an assertion of NeL on the file would give
	if (qEnvironmentVariableIsSet(ProbeStopVariable))
		nlerror("%s is set: the probe stops here", ProbeStopVariable);
	if (!doc->isLoaded())
	{
		printProbeLine(false, doc->lastMessage());
		return ProbeExitFailed;
	}
	// The materials are built as the view builds them
	const std::vector<TNodeId> ids = doc->nodeIds();
	uint built = 0;
	for (size_t i = 0; i < ids.size(); ++i)
	{
		NL3D::CMaterial material;
		if (doc->buildMaterial(ids[i], TexturesAsExported, material))
			++built;
	}
	uint shapes = 0;
	for (size_t i = 0; i < doc->shapes().size(); ++i)
		if (doc->shapes()[i].Shape)
			++shapes;
	// What the load read besides the file: a change there changes what loading the file does (an XRef
	// scene the libraries stop on, another sidecar)
	QStringList uses;
	if (!doc->sidecarPath().isEmpty())
		uses << doc->sidecarPath();
#ifdef NL_MTLED_WITH_MAX
	std::vector<std::string> cached;
	PMAXLOAD::cachedFiles(cached);
	for (size_t i = 0; i < cached.size(); ++i)
		uses << QString::fromUtf8(cached[i].c_str());
#endif
	for (int i = 0; i < uses.size(); ++i)
		fprintf(stdout, "%s\t%s\n", ProbeUsesPrefix, uses[i].toUtf8().constData());
	printProbeLine(true, QString("%1 shapes, %2 materials, %3 built").arg(shapes).arg(ids.size()).arg(built));
	return ProbeExitOk;
}

} /* namespace NLMTLDOC */

/* end of file */
