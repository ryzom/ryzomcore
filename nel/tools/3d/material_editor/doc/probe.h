/**
 * \file probe.h
 * \brief Loading a model file in a child process before the editor loads it: the .max library and
 * assimp stop the process on input they do not expect, and such a file must not take the editor
 * down. The child is the editor itself with --probe; it loads and builds the file as the document
 * backends do and prints one line. Results are cached by path, size and modification time.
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

#ifndef NLMTLDOC_PROBE_H
#define NLMTLDOC_PROBE_H

#include <nel/misc/types_nl.h>

#include <QMetaType>
#include <QObject>
#include <QString>
#include <QStringList>

#include <map>

class QProcess;

namespace NLMTLDOC {

/// The line the child prints, then a tab, "ok" or "failed", a tab and the summary or the reason:
/// "PROBE\tok\t3 shapes, 5 materials" / "PROBE\tfailed\t<message>".
extern const char *ProbeLinePrefix; // "PROBE"
/// Before it, one line per file the load read besides the opened one: "PROBEUSES\t<path>".
extern const char *ProbeUsesPrefix; // "PROBEUSES"
/// The environment variable the tests set to have the child stop as a stop of the libraries does, after the
/// load (nlerror): "NL_MTLED_PROBE_STOP". The editor never sets it.
extern const char *ProbeStopVariable;

/// Exit codes of the --probe mode; any other code is the libraries stopping the process.
const int ProbeExitOk = 0;
const int ProbeExitFailed = 1;
const int ProbeExitUsage = 2;

struct SProbeResult
{
	enum TOutcome
	{
		/// The child loaded and built the file.
		Ok,
		/// The child reported that the file does not load (Message says why).
		Failed,
		/// The child ended without its line: the libraries stopped it (ExitCode), or it crashed.
		Crashed,
		/// The child did not finish in time and was stopped.
		TimedOut,
		/// The child could not be started (Message says why).
		NotStarted
	};

	TOutcome Outcome;
	int ExitCode;
	/// The child's summary or reason; for a crash the last line it printed and the exit code.
	QString Message;
	/// Everything the child printed (standard output, then standard error). Empty for a cached result.
	QString Output;
	/// The files the load read besides the opened one (the XRef and interface scenes of a .max file,
	/// the sidecar of a generic model, also when it does not exist), as the child listed them: a
	/// cached result holds while they are as they were.
	QStringList Uses;
	/// The result came from the cache.
	bool FromCache;

	SProbeResult()
	    : Outcome(NotStarted)
	    , ExitCode(-1)
	    , FromCache(false)
	{
	}
	bool ok() const { return Outcome == Ok; }
};

/// What the child is started with; part of the cache key, so that a result holds for one way of
/// building the file and one build of the editor.
struct SProbeSettings
{
	/// The editor's executable.
	QString Executable;
	/// --root and --graphics of the child.
	QString Root;
	QString Graphics;
	/// --probe-all-nodes (SDocumentOptions::AllGeometryNodes).
	bool AllGeometryNodes;
	/// The child is stopped after this many milliseconds.
	int TimeoutMs;

	SProbeSettings()
	    : AllGeometryNodes(false)
	    , TimeoutMs(300000)
	{
	}
};

class CProbe : public QObject
{
	Q_OBJECT

public:
	explicit CProbe(QObject *parent = nullptr);
	~CProbe() override;

	void setSettings(const SProbeSettings &settings);
	const SProbeSettings &settings() const { return m_Settings; }

	/// The folder of the cache records (one small file per probed file). Empty: memory only. A folder
	/// that cannot be created or written is reported once (cacheProblem, cacheError) and the results
	/// are then kept in memory.
	void setCacheFolder(const QString &folder);
	const QString &cacheFolder() const { return m_CacheFolder; }
	const QString &cacheError() const { return m_CacheError; }
	/// The working folder of the child, where what the libraries write when they stop (their crash
	/// files) goes; never the editor's current folder, which may be the graphics folder. Empty: the
	/// per-user NeL application directory's 'cache/probe/'.
	void setWorkingFolder(const QString &folder) { m_WorkingFolder = folder; }
	QString workingFolder() const;

	/// The cached result for a file whose path, size and modification time (and the settings and the
	/// executable) are those of the record, and whose used files are as they were. A load that
	/// succeeded is kept on disk; a failure for the session only (in memory), since its cause may pass
	/// (a file locked for a moment), and timeouts and children that did not start not at all.
	bool cachedResult(const QString &file, SProbeResult &result) const;
	/// Drops the result of a file (memory and disk).
	void forget(const QString &file);

	/// Starts the child for a file and returns; finished() follows from the event loop, also for a
	/// cached result. A file whose child runs already is not started twice.
	void start(const QString &file);
	bool running(const QString &file) const;
	/// Probes a file and waits (the cache first).
	SProbeResult run(const QString &file);

signals:
	void finished(const QString &file, const NLMTLDOC::SProbeResult &result);
	void cacheProblem(const QString &message);

private:
	QString normalised(const QString &file) const;
	QString cacheKey(const QString &file) const;
	QString recordPath(const QString &key) const;
	QStringList arguments(const QString &file) const;
	SProbeResult resultOf(QProcess &process, bool timedOut) const;
	void store(const QString &file, const SProbeResult &result);
	void reportCacheError(const QString &message);
	void onFinished(QProcess *process, const QString &file, bool timedOut);

	struct SMemoryRecord
	{
		QString Key;
		SProbeResult Result;
		/// The stamps of Result.Uses when it was stored.
		QStringList UseStamps;
	};
	/// Whether the used files of a record are as they were.
	static bool usesUnchanged(const QStringList &uses, const QStringList &stamps);

	SProbeSettings m_Settings;
	QString m_CacheFolder;
	QString m_WorkingFolder;
	QString m_CacheError;
	bool m_CacheUsable;
	std::map<QString, SMemoryRecord> m_Memory;
	std::map<QString, QProcess *> m_Running;
};

/// The --probe mode of the editor: loads and builds one file in this process exactly as the document
/// backends do, without a window or a 3D driver, prints the ProbeLinePrefix line and returns
/// ProbeExitOk or ProbeExitFailed. root may be empty; graphics is the graphics folder (from --graphics,
/// or '<root>/graphics'). A file the libraries stop on ends the process with their exit code.
int runProbeMode(const QString &file, const QString &root, const QString &graphics, bool allGeometryNodes);

} /* namespace NLMTLDOC */

Q_DECLARE_METATYPE(NLMTLDOC::SProbeResult)

#endif /* NLMTLDOC_PROBE_H */

/* end of file */
