/**
 * \file export_tools.cpp
 * \brief The export tools of the build pipeline run as child processes of the editor.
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

#include "export_tools.h"

#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QTimer>

#include <algorithm>
#include <map>
#include <set>

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace NLMTLDOC {

namespace {

QString s_ToolFolder;
int s_TakeAnyPath = -1;
/// The staging folders of this process so far (their names are made unique with it).
uint s_StagingSerial = 0;
/// What a step keeps of the output of its tool.
const int s_MaxOutput = 4 * 1024 * 1024;

QString native(const QString &path)
{
	return QDir::toNativeSeparators(path);
}

/// A file moved over another (or into a free place), inside one folder tree; false with the reason. A read-only file
/// there stays as it is.
bool moveReplacing(const QString &from, const QString &to, QString &error)
{
	const QFileInfo target(to);
	if (target.exists() && !target.isWritable())
	{
		error = "the file there is read-only: make it writable, then export again";
		return false;
	}
	if (NLMISC::CFile::replaceFile(to.toUtf8().constData(), from.toUtf8().constData()))
		return true;
	error = "the file there cannot be replaced (another program may hold it): close it, then export again";
	return false;
}

/// The command line as a user would type it, for the log and the result.
QString commandLine(const QString &program, const QStringList &arguments)
{
	QStringList parts;
	parts << native(program);
	for (const QString &a : arguments)
		parts << (a.contains(' ') || a.isEmpty() ? QString("\"%1\"").arg(native(a)) : native(a));
	return parts.join(' ');
}

} // namespace

QString lightmapLogFolder(const QString &folder)
{
	// NLMISC::CPath::standardizePath(folder, true) of the native path the tool is given: '/' separators, a final '/'
	QString path = QDir::fromNativeSeparators(QDir::toNativeSeparators(folder));
	if (!path.endsWith('/'))
		path += '/';
	return path;
}

QString exportToolFolder()
{
	return s_ToolFolder.isEmpty() ? QCoreApplication::applicationDirPath() : s_ToolFolder;
}

void setExportToolFolder(const QString &folder)
{
	s_ToolFolder = folder;
}

QString exportToolPath(const QString &tool)
{
#ifdef Q_OS_WIN
	return QDir::cleanPath(exportToolFolder() + "/" + tool + ".exe");
#else
	return QDir::cleanPath(exportToolFolder() + "/" + tool);
#endif
}

bool findExportTool(const QString &tool, QString &path, QString &error)
{
	path = exportToolPath(tool);
	if (QFileInfo(path).isFile())
		return true;
	error = QString("The export tool %1 is missing: the editor looks for it at '%2'. Install the NeL tools with the editor, then try again.").arg(tool, native(path));
	return false;
}

bool exportToolsTakeAnyPath()
{
	if (s_TakeAnyPath >= 0)
		return s_TakeAnyPath != 0;
#ifdef Q_OS_WIN
	return GetACP() == CP_UTF8;
#else
	return true;
#endif
}

void setExportToolsTakeAnyPath(int take)
{
	s_TakeAnyPath = take;
}

bool exportToolPathUsable(const QString &path, QString &error)
{
	if (exportToolsTakeAnyPath())
		return true;
	for (const QChar c : path)
	{
		if (c.unicode() >= 0x80)
		{
			error = QString("The export tools cannot read the path '%1': on this system they get their paths in its code page, which has no room for "
			                "the letter '%2'. Use folders whose names hold only ASCII letters, or set Windows to use UTF-8 for programs (Region "
			                "settings, 'Beta: Use Unicode UTF-8 for worldwide language support').")
			            .arg(native(path), QString(c));
			return false;
		}
	}
	return true;
}

int SToolJobResult::failedCount() const
{
	int n = 0;
	for (const SStepResult &s : Steps)
		n += s.Status == SStepResult::Failed ? 1 : 0;
	return n;
}

void classifyToolOutput(const QString &output, QStringList &errors, QStringList &warnings, QStringList &undone)
{
	// a line of the NeL log: its kind, the thread, the place in the sources and the program, then " : " and the message
	static const QRegularExpression logLine("^(ERR|AST|WRN)\\s+[0-9a-fA-F]+\\s.*? : (.*)$");
	// a line of a tool's error log: its kind, the file, the time and the message, between tabs
	static const QRegularExpression errorLogLine("^(ERROR|WARNING)\\t[^\\t]*\\t[^\\t]*\\t(.*)$");
	static const QRegularExpression lineEnd("[\r\n]");
	const QStringList lines = output.split(lineEnd);
	QStringList found[3];
	for (QString line : lines)
	{
		const QRegularExpressionMatch errorLog = errorLogLine.match(line);
		line = line.trimmed();
		if (line.isEmpty())
			continue;
		const QRegularExpressionMatch log = logLine.match(line);
		if (log.hasMatch() || errorLog.hasMatch())
		{
			const bool warning = log.hasMatch() ? log.captured(1) == "WRN" : errorLog.captured(1) == "WARNING";
			const QString message = (log.hasMatch() ? log.captured(2) : errorLog.captured(2)).trimmed();
			found[warning ? 1 : 0] << (warning ? "WARNING: " : "ERROR: ") + message;
			continue;
		}
		const QString upper = line.left(12).toUpper();
		if (upper.startsWith("ERROR") || upper.startsWith("FATAL") || upper.startsWith("FAIL"))
			found[0] << line;
		else if (upper.startsWith("WARNING") || upper.startsWith("WARN ") || upper.startsWith("WARN:") || upper.startsWith("SKIP"))
			found[1] << line;
		else if (upper.startsWith("DEFERRED"))
			found[2] << line;
	}
	// a message the tool both logs and writes as an error (into its error log) is the error once
	for (const QString &e : found[0])
	{
		if (e.startsWith("ERROR: "))
			found[1].removeAll("WARNING: " + e.mid(7));
	}
	errors << found[0];
	warnings << found[1];
	undone << found[2];
}

CToolJob::CToolJob(const QString &target, const std::vector<SToolStep> &steps, QObject *parent)
    : QObject(parent)
    , m_Target(QDir::cleanPath(QDir::fromNativeSeparators(target)))
    , m_Steps(steps)
{
	m_Result.Steps.resize(m_Steps.size());
}

CToolJob::~CToolJob()
{
	if (m_Process)
	{
		m_Process->disconnect(this);
		m_Process->kill();
		m_Process->waitForFinished(10000);
		delete m_Process;
		m_Process = nullptr;
	}
	// what ran when the editor goes is cancelled: nothing of it is moved into place
	if (!m_Staging.isEmpty() && QFileInfo(m_Staging).isDir())
		QDir(m_Staging).removeRecursively();
}

void CToolJob::setSource(const QString &file, bool snapshot)
{
	m_Source = QDir::cleanPath(QDir::fromNativeSeparators(file));
	m_Snapshot = snapshot;
}

QString CToolJob::stagingPrefix()
{
	return ".nl_material_editor_export_";
}

bool CToolJob::start(QString &error)
{
	if (m_Running || m_Result.Finished)
	{
		error = "This export has started already.";
		return false;
	}
	const QFileInfo target(m_Target);
	if (!target.isDir())
	{
		error = QString("The folder '%1' does not exist: choose an existing folder (the folder dialog can make a new one).").arg(native(m_Target));
		return false;
	}
	if (!target.isWritable())
	{
		error = QString("The folder '%1' is read-only: choose a folder you can write into.").arg(native(m_Target));
		return false;
	}
	// every tool before anything is written
	QStringList missing;
	for (const SToolStep &step : m_Steps)
	{
		QString path, why;
		if (!findExportTool(step.Tool, path, why) && !missing.contains(native(path)))
			missing << native(path);
	}
	if (missing.size() == 1)
	{
		QString path;
		for (const SToolStep &step : m_Steps)
		{
			if (native(exportToolPath(step.Tool)) == missing.first())
				findExportTool(step.Tool, path, error);
		}
		return false;
	}
	if (!missing.isEmpty())
	{
		error = QString("%1 export tools are missing: the editor looks for them at '%2'. Install the NeL tools with the editor, then try again.")
		            .arg(missing.size())
		            .arg(missing.join("', '"));
		return false;
	}
	// every path the tools are given, as they can read it (the staging folder is inside the target, or the folder set for it)
	{
		static const QRegularExpression placeholder("\\{(source|stage:[^}]*|stage-of:\\d+:[^}]*)\\}");
		QStringList paths;
		paths << m_Target << m_Source << exportToolFolder();
		if (!m_StagingParent.isEmpty())
			paths << m_StagingParent;
		for (const SToolStep &step : m_Steps)
		{
			for (const QString &a : step.Arguments)
				paths << QString(a).remove(placeholder);
		}
		for (const QString &p : paths)
		{
			if (!exportToolPathUsable(p, error))
				return false;
		}
	}
	// what stopped exports left behind: named, never taken
	const QStringList entries = QDir(m_Target).entryList(QStringList() << (stagingPrefix() + "*"), QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot);
	for (const QString &entry : entries)
		m_Leftovers << QDir(m_Target).filePath(entry);
	const QString parent = m_StagingParent.isEmpty() ? m_Target : QDir::cleanPath(QDir::fromNativeSeparators(m_StagingParent));
	do
	{
		m_Staging = QDir(parent).filePath(QString("%1%2_%3").arg(stagingPrefix(), QString::number(QCoreApplication::applicationPid()), QString::number(++s_StagingSerial)));
	} while (QFileInfo::exists(m_Staging));
	if (!QDir().mkpath(m_Staging))
	{
		error = m_StagingParent.isEmpty()
		    ? QString("The folder '%1' cannot be written into (a staging folder could not be made there): check its rights and the free space.").arg(native(m_Target))
		    : QString("The folder '%1' of the editor's per-user cache cannot be written into: check its rights and the free space.").arg(native(parent));
		m_Staging.clear();
		return false;
	}
	m_Read = m_Source;
	if (m_Snapshot && !m_Source.isEmpty())
	{
		m_Read = m_Staging + "/source/" + QFileInfo(m_Source).fileName();
		if (!QDir().mkpath(m_Staging + "/source") || !QFile::copy(m_Source, m_Read))
		{
			error = QString("'%1' cannot be read for the export (a copy of it could not be made in '%2'): check that it is not locked and that the "
			                "folder has free space.")
			            .arg(native(m_Source), native(m_Target));
			QDir(m_Staging).removeRecursively();
			m_Staging.clear();
			return false;
		}
	}
	m_Running = true;
	m_Timer.start();
	QTimer::singleShot(0, this, [this]() { startStep(0); });
	return true;
}

QString CToolJob::stagePath(int step, const QString &folder) const
{
	// joined, not formatted: a folder may hold '%1'
	const QString base = m_Staging + "/" + QString::number(step) + "_" + m_Steps[step].Id;
	return folder.isEmpty() ? base : base + "/" + folder;
}

QString CToolJob::argument(int step, const QString &a) const
{
	// one pass over the argument as the plan wrote it: a path put in its place is never read for placeholders again
	static const QRegularExpression placeholder("\\{(source|stage:([^}]*)|stage-of:(\\d+):([^}]*))\\}");
	QString r;
	int from = 0;
	QRegularExpressionMatchIterator it = placeholder.globalMatch(a);
	while (it.hasNext())
	{
		const QRegularExpressionMatch m = it.next();
		r += a.mid(from, m.capturedStart() - from);
		if (m.captured(1) == "source")
			r += native(m_Read);
		else if (m.capturedStart(3) >= 0)
			r += native(stagePath(m.captured(3).toInt(), m.captured(4)));
		else
			r += native(stagePath(step, m.captured(2)));
		from = m.capturedEnd();
	}
	return r + a.mid(from);
}

QString CToolJob::presentable(int step, const QString &line) const
{
	if (line.isEmpty() || m_Staging.isEmpty())
		return line;
#ifdef Q_OS_WIN
	const Qt::CaseSensitivity cs = Qt::CaseInsensitive;
#else
	const Qt::CaseSensitivity cs = Qt::CaseSensitive;
#endif
	// the staged folders of the step's outputs are their folders of the target, the copy of the scene is the scene
	std::vector<std::pair<QString, QString>> places;
	for (const SStepOutput &o : m_Steps[step].Outputs)
	{
		if (o.Keep)
			places.push_back(std::make_pair(stagePath(step, o.Staged), o.Destination.isEmpty() ? m_Target : m_Target + "/" + o.Destination));
	}
	if (m_Read != m_Source && !m_Read.isEmpty())
		places.push_back(std::make_pair(m_Read, m_Source));
	// the longest first: a folder whose name starts with another's
	std::sort(places.begin(), places.end(),
	    [](const std::pair<QString, QString> &a, const std::pair<QString, QString> &b) { return a.first.size() > b.first.size(); });
	QString r = line;
	for (const std::pair<QString, QString> &p : places)
	{
		r.replace(native(p.first), native(p.second), cs);
		r.replace(p.first, p.second, cs);
	}
	return r;
}

void CToolJob::startStep(int index)
{
	if (m_Cancelling)
	{
		finish();
		return;
	}
	if (index >= (int)m_Steps.size())
	{
		if (!m_KeepStaging)
			commit();
		finish();
		return;
	}
	m_Current = index;
	const SToolStep &step = m_Steps[index];
	SStepResult &result = m_Result.Steps[index];
	if (step.After >= 0 && m_Result.Steps[step.After].Status != SStepResult::Written && !m_Result.Steps[step.After].Partial)
	{
		result.Status = SStepResult::NotRun;
		result.Error = QString("It follows %1, which wrote nothing.").arg(m_Steps[step.After].Title.toLower());
		QTimer::singleShot(0, this, [this, index]() { startStep(index + 1); });
		return;
	}
	if (!step.Requires.isEmpty() && !QFileInfo::exists(QDir::fromNativeSeparators(argument(index, step.Requires))))
	{
		result.Status = SStepResult::Nothing;
		result.Error = step.RequiresMissing;
		QTimer::singleShot(0, this, [this, index]() { startStep(index + 1); });
		return;
	}
	// its folders: the outputs, the current folder of the tool and its temporary folder
	QDir().mkpath(stagePath(index, "work"));
	QDir().mkpath(stagePath(index, "tmp"));
	for (const SStepOutput &o : step.Outputs)
		QDir().mkpath(stagePath(index, o.Staged));
	for (const QString &a : step.Arguments)
	{
		static const QRegularExpression stage("\\{stage:([^}]*)\\}");
		QRegularExpressionMatchIterator it = stage.globalMatch(a);
		while (it.hasNext())
			QDir().mkpath(stagePath(index, it.next().captured(1)));
	}
	QString program, error;
	if (!findExportTool(step.Tool, program, error))
	{
		result.Status = SStepResult::Failed;
		result.Error = error;
		QTimer::singleShot(0, this, [this, index]() { startStep(index + 1); });
		return;
	}
	QStringList arguments;
	for (const QString &a : step.Arguments)
		arguments << argument(index, a);
	result.Command = commandLine(program, arguments);
	nlinfo("Material editor export: %s", result.Command.toUtf8().constData());

	m_Process = new QProcess(this);
	QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
	// the tool runs as the pipeline runs it: it translates its structured exceptions itself (NEL_SE_TRANS says that
	// the editor does, for the editor alone), and none of the exporters' switches of experiments that change what
	// they write (PMB_*) reaches it
	env.remove("NEL_SE_TRANS");
	const QStringList keys = env.keys();
	for (const QString &key : keys)
	{
		if (key.startsWith("PMB_", Qt::CaseInsensitive))
			env.remove(key);
	}
	// it shows nothing (no crash report tool) and writes its temporary files into the staging folder
	env.insert("NL_REPORT_TOOL", "0");
	const QString tmp = native(stagePath(index, "tmp"));
	env.insert("TMP", tmp);
	env.insert("TEMP", tmp);
	env.insert("TMPDIR", tmp);
	m_Process->setProcessEnvironment(env);
	m_Process->setProgram(program);
	m_Process->setArguments(arguments);
	m_Process->setWorkingDirectory(stagePath(index, "work"));
	m_Process->setProcessChannelMode(QProcess::MergedChannels);
	connect(m_Process, &QProcess::readyRead, this, &CToolJob::onReadyRead);
	connect(m_Process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
	    [this](int code, QProcess::ExitStatus status) { onStepFinished(code, status == QProcess::CrashExit); });
	connect(m_Process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
		if (e == QProcess::FailedToStart)
			onStepFinished(-1, true);
	});
	m_Partial.clear();
	m_LastLine.clear();
	m_StepTimer.start();
	emit progress(index, QString());
#ifdef Q_OS_WIN
	// a tool that stops shows no dialog of the system (the child takes the error mode of the editor while it starts)
	const UINT previous = GetErrorMode();
	SetErrorMode(previous | SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
	m_Process->start();
	SetErrorMode(previous);
#else
	m_Process->start();
#endif
}

void CToolJob::onReadyRead()
{
	if (!m_Process || m_Current < 0)
		return;
	SStepResult &result = m_Result.Steps[m_Current];
	const QByteArray data = m_Process->readAll();
	if (result.Output.size() < s_MaxOutput)
		result.Output += QString::fromUtf8(data);
	m_Partial += data;
	const int end = m_Partial.lastIndexOf('\n');
	if (end < 0)
		return;
	const QList<QByteArray> lines = m_Partial.left(end).split('\n');
	m_Partial = m_Partial.mid(end + 1);
	for (int i = lines.size() - 1; i >= 0; --i)
	{
		const QString line = QString::fromUtf8(lines[i]).trimmed();
		if (!line.isEmpty())
		{
			m_LastLine = line;
			emit progress(m_Current, line);
			break;
		}
	}
}

void CToolJob::onStepFinished(int exitCode, bool crashed)
{
	if (!m_Process || m_Current < 0)
		return;
	onReadyRead();
	const int index = m_Current;
	const SToolStep &step = m_Steps[index];
	SStepResult &result = m_Result.Steps[index];
	const bool failedToStart = m_Process->error() == QProcess::FailedToStart;
	const QString startError = m_Process->errorString();
	m_Process->disconnect(this);
	m_Process->deleteLater();
	m_Process = nullptr;
	result.Milliseconds = m_StepTimer.elapsed();
	result.ExitCode = exitCode;
	if (result.Output.size() >= s_MaxOutput)
		result.Output += "\n(the rest of the output is left out)";
	if (!step.Log.isEmpty())
	{
		QFile log(stagePath(index, step.Log));
		if (log.open(QIODevice::ReadOnly))
		{
			const QString text = QString::fromUtf8(log.read(s_MaxOutput));
			if (!text.trimmed().isEmpty())
				result.Output += "\n" + text;
		}
	}
	classifyToolOutput(result.Output, result.Errors, result.Warnings, result.Undone);
	for (QStringList *list : { &result.Errors, &result.Warnings, &result.Undone })
	{
		for (QString &line : *list)
			line = presentable(index, line);
	}
	if (m_Cancelling)
	{
		result.Status = SStepResult::Cancelled;
		finish();
		return;
	}
	QString last = presentable(index, m_LastLine);
	if (failedToStart)
	{
		result.Status = SStepResult::Failed;
		result.Error = QString("the tool could not be started: %1").arg(startError);
	}
	else if (crashed)
	{
		result.Status = SStepResult::Failed;
		result.Error = QString("the tool stopped before it ended (it crashed)%1, so nothing of it is written.")
		                   .arg(last.isEmpty() ? QString() : QString("; its last line: %1").arg(last));
	}
	else if (step.NothingCode >= 0 && exitCode == step.NothingCode && (step.NothingLine.isEmpty() || result.Output.contains(step.NothingLine)))
	{
		result.Status = SStepResult::Nothing;
		// the tool's own words
		for (const QString &w : result.Warnings)
			result.Error = result.Error.isEmpty() ? w : result.Error;
	}
	else
	{
		// what it wrote into the folders that are kept decides
		bool any = false;
		for (const SStepOutput &o : step.Outputs)
		{
			QDirIterator it(stagePath(index, o.Staged), QDir::Files, QDirIterator::Subdirectories);
			while ((o.Keep || m_KeepStaging) && it.hasNext() && !any)
			{
				const QString file = it.next();
				any = o.Extensions.isEmpty() || o.Extensions.contains(QFileInfo(file).suffix().toLower());
			}
		}
		if (exitCode != 0)
		{
			result.Status = SStepResult::Failed;
			const QString first = result.Errors.isEmpty() ? last : result.Errors.first();
			result.Error = QString("the tool failed (exit code %1)%2").arg(exitCode).arg(first.isEmpty() ? QString(".") : QString(": %1").arg(first));
			result.Partial = step.KeepOnFailure && any;
		}
		else if (any)
		{
			result.Status = SStepResult::Written;
		}
		else if (!result.Errors.isEmpty())
		{
			// the tool says what went wrong without an error code (the shape tool on a file it cannot write)
			result.Status = SStepResult::Failed;
			result.Error = QString("the tool reported errors and wrote nothing: %1").arg(result.Errors.first());
		}
		else
		{
			result.Status = SStepResult::Nothing;
		}
	}
	m_Current = -1;
	QTimer::singleShot(0, this, [this, index]() { startStep(index + 1); });
}

void CToolJob::commit()
{
	// files written by an earlier step and replaced by a later one are listed once
	std::map<QString, int> owner;
	for (size_t s = 0; s < m_Steps.size(); ++s)
	{
		const SToolStep &step = m_Steps[s];
		SStepResult &result = m_Result.Steps[s];
		if (result.Status != SStepResult::Written && !result.Partial)
			continue;
		// the lightmapper: the objects whose lightmapped shapes are put in place, and the lightmaps it wrote of each
		// object ('<p>_<object>_<n>.tga', <object> the shape's name with '_' for its spaces, as the lightmapper names them)
		struct SLightmaps
		{
			QString Folder;
			QString Base;
			QString Object;
			std::set<int> Written;
		};
		std::set<QString> replaced, kept;
		std::map<QString, SLightmaps> lightmaps;
		for (const SStepOutput &o : step.Outputs)
		{
			if (!o.Keep)
				continue;
			const QString from = stagePath((int)s, o.Staged);
			const QString destination = o.Destination.isEmpty() ? m_Target : m_Target + "/" + o.Destination;
			QDirIterator it(from, QDir::Files, QDirIterator::Subdirectories);
			while (it.hasNext())
			{
				const QString file = it.next();
				if (!o.Extensions.isEmpty() && !o.Extensions.contains(QFileInfo(file).suffix().toLower()))
					continue;
				const QString relative = QDir(from).relativeFilePath(file);
				const QString to = destination + "/" + relative;
				const QString shown = QDir(m_Target).relativeFilePath(to);
				QDir().mkpath(QFileInfo(to).absolutePath());
				if (step.LightmapFiles && QFileInfo(file).suffix().compare("txt", Qt::CaseInsensitive) == 0)
				{
					// the light list log names each lightmap by its path in the folder the lightmapper wrote into: as written
					// directly into the destination
					QFile log(file);
					if (log.open(QIODevice::ReadOnly))
					{
						QByteArray text = log.readAll();
						log.close();
						text.replace(lightmapLogFolder(from).toUtf8(), lightmapLogFolder(destination).toUtf8());
						if (log.open(QIODevice::WriteOnly | QIODevice::Truncate))
							log.write(text);
					}
				}
				// a lightmap the step wrote is never taken as an older one, also when it could not be put in place
				const QString suffix = QFileInfo(file).suffix().toLower();
				if (step.LightmapFiles && suffix == "tga" && !relative.contains('/'))
				{
					static const QRegularExpression lightmap("^(.)_(.+)_(\\d{1,3})\\.tga$", QRegularExpression::CaseInsensitiveOption);
					const QRegularExpressionMatch m = lightmap.match(relative);
					if (m.hasMatch())
					{
						const QString base = m.captured(1) + "_" + m.captured(2) + "_";
						SLightmaps &l = lightmaps[destination + "/" + base];
						l.Folder = destination;
						l.Base = base;
						l.Object = m.captured(2);
						l.Written.insert(m.captured(3).toInt());
						// the lightmaps of a shape that stays as it was stay as they were with it
						if (kept.count(l.Object))
						{
							const QString why = "its lightmapped shape could not be put in place, so the lightmap there stays the one that shape uses";
							m_Result.NotMoved << shown + ": " + why;
							result.NotMoved << shown + ": " + why;
							continue;
						}
					}
				}
				// the name of a lightmapped shape as the lightmapper puts it into the names of its lightmaps
				QString object;
				if (step.LightmapFiles && suffix == "shape")
				{
					object = QFileInfo(file).completeBaseName();
					for (QChar &c : object)
					{
						if (c.unicode() == ' ')
							c = QChar('_');
						else if (c.unicode() >= 'A' && c.unicode() <= 'Z')
							c = QChar(c.unicode() + ('a' - 'A'));
					}
				}
				QString why;
				if (!moveReplacing(file, to, why))
				{
					m_Result.NotMoved << shown + ": " + why;
					result.NotMoved << shown + ": " + why;
					if (!object.isEmpty())
						kept.insert(object);
					continue;
				}
				if (!object.isEmpty())
					replaced.insert(object);
				std::map<QString, int>::iterator was = owner.find(shown.toLower());
				if (was != owner.end())
					m_Result.Steps[was->second].Files.removeAll(shown);
				owner[shown.toLower()] = (int)s;
				result.Files << shown;
			}
		}
		// the older lightmaps of the objects whose shapes are in place go; a shape left as it was keeps its own
		for (std::map<QString, SLightmaps>::const_iterator l = lightmaps.begin(); l != lightmaps.end(); ++l)
		{
			if (!replaced.count(l->second.Object))
				continue;
			for (int n = 0; n < 256; ++n)
			{
				if (l->second.Written.count(n))
					continue;
				const QString old = l->second.Folder + "/" + l->second.Base + QString::number(n) + ".tga";
				if (!QFileInfo::exists(old))
					continue;
				const QString shown = QDir(m_Target).relativeFilePath(old);
				if (QFile::remove(old))
					m_Result.Removed << shown;
				else
					m_Result.NotRemoved << shown + ": it cannot be removed (it is read-only, or another program holds it); its shape no longer uses it";
			}
		}
	}
	for (const SStepResult &r : m_Result.Steps)
		m_Result.Files << r.Files;
}

void CToolJob::cancel()
{
	if (!m_Running || m_Cancelling)
		return;
	m_Cancelling = true;
	m_Result.Cancelled = true;
	if (m_Process)
		m_Process->kill();
	else
		QTimer::singleShot(0, this, [this]() { finish(); });
}

void CToolJob::discardStaging()
{
	if (!m_Staging.isEmpty() && QFileInfo(m_Staging).isDir() && !QDir(m_Staging).removeRecursively())
		nlwarning("Material editor export: the staging folder '%s' could not be removed entirely", m_Staging.toUtf8().constData());
}

void CToolJob::finish()
{
	if (!m_Running)
		return;
	m_Running = false;
	m_Current = -1;
	if (!m_KeepStaging || m_Cancelling)
		discardStaging();
	m_Result.Finished = true;
	m_Result.Milliseconds = m_Timer.elapsed();
	emit finished();
}

} /* namespace NLMTLDOC */

/* end of file */
