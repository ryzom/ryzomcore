/**
 * \file export_tools.h
 * \brief The export tools of the build pipeline run as child processes of the editor (File > Export
 * Scene, Save As glTF of a .max scene): where the tools are, and a job that runs their steps one after
 * the other into a staging folder inside the chosen folder, then moves what they wrote into place.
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

#ifndef NLMTLDOC_EXPORT_TOOLS_H
#define NLMTLDOC_EXPORT_TOOLS_H

#include <nel/misc/types_nl.h>

#include <QElapsedTimer>
#include <QObject>
#include <QString>
#include <QStringList>

#include <memory>
#include <vector>

class QProcess;

namespace NLMTLDOC {

/// The folder the editor runs the export tools from: the folder of its own executable, where the tools
/// package and the build put them beside it. No other place is searched.
QString exportToolFolder();
/// Another folder for the tools (the tests); empty goes back to the folder of the executable.
void setExportToolFolder(const QString &folder);
/// The file of a tool in exportToolFolder(): its name with the suffix of the system's programs.
QString exportToolPath(const QString &tool);
/// The file of a tool when it is there; false with the reason (the path it is expected at, the remedy).
bool findExportTool(const QString &tool, QString &path, QString &error);

/// Whether the tools read the paths they are given whatever letters they hold: their command line comes in the code page
/// of the system, which on Windows is UTF-8 only when the system is set so. False there otherwise: a path with a letter
/// outside ASCII does not reach them as it is.
bool exportToolsTakeAnyPath();
/// For the tests: 1 or 0 decides exportToolsTakeAnyPath, -1 goes back to the system.
void setExportToolsTakeAnyPath(int take);
/// A path the tools cannot be given (exportToolsTakeAnyPath): false with the reason and the remedy.
bool exportToolPathUsable(const QString &path, QString &error);

/// One folder a step writes into (inside its staging folder) and where its files go in the target folder.
struct SStepOutput
{
	/// Relative to the staging folder of the step.
	QString Staged;
	/// Relative to the target folder ("" for the folder itself); empty Keep: the files are an input of a
	/// later step only and are never moved into place (a lightmap scene).
	QString Destination;
	bool Keep = true;
	/// The extensions of the files it takes ("shape", lower case); empty: every file. A folder a tool writes several
	/// kinds into is listed once per kind.
	QStringList Extensions;
};

/// One run of a tool.
struct SToolStep
{
	/// What it makes, as the endpoint names it ("shape", "lightmap", "skel", ...).
	QString Id;
	/// What it makes, for the user ("Shapes", "Skeleton").
	QString Title;
	/// The program, without folder or suffix ("pipeline_max_export_shape").
	QString Tool;
	/// Its arguments; "{stage:<folder>}" stands for that folder of the step's staging folder (created
	/// before the run), "{stage-of:<step>:<folder>}" for one of an earlier step's (its outputs that are
	/// kept only as an input).
	QStringList Arguments;
	std::vector<SStepOutput> Outputs;
	/// The exit code that means "nothing of this kind in the file" (3 for the tools that have one): no
	/// failure, nothing written. -1: none.
	int NothingCode = -1;
	/// When not empty, NothingCode means nothing only when the output holds this text (the code is also the one
	/// of a program that stops); else it is a failure.
	QString NothingLine;
	/// The step runs only when this earlier step (its index) wrote something; -1 for none.
	int After = -1;
	/// A file the step reads (an argument form, "{stage-of:<step>:<file>}"): without it the step writes nothing
	/// (RequiresMissing says why) and is not run.
	QString Requires;
	QString RequiresMissing;
	/// The tool writes the files of the nodes that succeed completely and ends with an error code when some fail
	/// (it says which): its files are moved into place all the same, the failures listed. A tool that stops (crashes)
	/// keeps none.
	bool KeepOnFailure = false;
	/// A file of the step's staging folder whose lines are a part of the tool's messages (mesh_export's error.log).
	QString Log;
	/// The files of the lightmapper: once the lightmapped shape of an object is in place, the older lightmaps of that
	/// object go ('<p>_<object>_0.tga' to '<p>_<object>_255.tga' that the step did not write, <object> the shape's name
	/// with '_' for its spaces), as the lightmapper takes them out of its own output folder. An object whose lightmapped
	/// shape cannot be put in place keeps its shape and its lightmaps as they were (the new lightmaps are not moved either),
	/// and the files of other names stay.
	bool LightmapFiles = false;
};

/// What a step did.
struct SStepResult
{
	enum TStatus
	{
		/// Not run (the job stopped before it, or the step it follows wrote nothing).
		NotRun,
		/// Ran and wrote its files (they are in place when the job finished).
		Written,
		/// Ran and found nothing of its kind in the file.
		Nothing,
		/// The tool failed (Error says why); its files were not moved into place.
		Failed,
		/// The job was cancelled while it ran.
		Cancelled
	};
	TStatus Status = NotRun;
	/// Why it failed, or why it did not run or wrote nothing.
	QString Error;
	/// Failed, and its files moved into place all the same (SToolStep::KeepOnFailure: the nodes that failed are in
	/// Errors).
	bool Partial = false;
	/// The command line, for the log.
	QString Command;
	int ExitCode = 0;
	/// The files moved into place, relative to the target folder ('/' separators).
	QStringList Files;
	/// Its files that could not be put in place, with the reason (also in SToolJobResult::NotMoved).
	QStringList NotMoved;
	/// The lines of the tool that say what went wrong or what it left out (errors first), what it left undone (the
	/// objects the lightmapper does not calculate), and the rest of its output (bounded). The lines name the scene and
	/// the export folder where the tool read and wrote their staged copies.
	QStringList Errors;
	QStringList Warnings;
	QStringList Undone;
	QString Output;
	qint64 Milliseconds = 0;
};

/// What a job did.
struct SToolJobResult
{
	bool Finished = false;
	bool Cancelled = false;
	/// Why it stopped before it ran its steps (no staging folder, a tool that is not installed); empty
	/// otherwise.
	QString Error;
	std::vector<SStepResult> Steps;
	/// Files that could not be moved into place (with the reason), relative to the target folder.
	QStringList NotMoved;
	/// Older lightmaps of the objects whose lightmapped shapes were put in place, taken out of the target folder; those
	/// that could not be removed, with the reason.
	QStringList Removed;
	QStringList NotRemoved;
	/// Every file moved into place, relative to the target folder, each once (a later step that wrote
	/// the same file replaced the earlier one's).
	QStringList Files;
	qint64 Milliseconds = 0;
	/// Steps that failed.
	int failedCount() const;
};

/**
 * Runs the steps of an export one after the other, each tool a child process (the editor never waits
 * for it: the job lives in the event loop of the thread that starts it). Each step writes into a folder
 * of its own inside the staging folder '<target>/.nl_material_editor_export_<pid>_<n>' (the current
 * folder of the tool and its temporary folder are there too: nothing is written outside the target
 * folder; a job that moves nothing into place may have it made elsewhere, setStagingParent). When every
 * step has run, the files of the steps that succeeded are moved into the target
 * folder, each replacing the file of that name (a move inside one folder, so a file is either the old
 * one or the complete new one), and the staging folder goes. A cancel stops the tool that runs and
 * removes the staging folder: nothing is moved into place. A step that fails leaves the other steps'
 * files to be moved; its own are not. A staging folder an editor that stopped left behind is never
 * taken: the result names it (leftovers()).
 */
class CToolJob : public QObject
{
	Q_OBJECT

public:
	CToolJob(const QString &target, const std::vector<SToolStep> &steps, QObject *parent = nullptr);
	~CToolJob() override;

	const QString &target() const { return m_Target; }
	const std::vector<SToolStep> &steps() const { return m_Steps; }
	/// The file the steps read, "{source}" in their arguments. With snapshot it is copied into the staging folder
	/// (under its own name) when the job starts and the steps read the copy: every step reads the same version,
	/// whatever is saved meanwhile (for a file that names its other parts by absolute paths only, a .max file).
	void setSource(const QString &file, bool snapshot);
	/// Nothing is moved into place: the staging folder stays when the job ends, for the caller to take what the
	/// steps wrote (stagePath) and to remove it (discardStaging). A cancel removes it all the same.
	void setKeepStaging(bool keep) { m_KeepStaging = keep; }
	/// The staging folder is made in folder (made when missing) instead of the target: for a job that moves nothing into
	/// place (setKeepStaging), whose staging folder holds what does not belong beside the target (the copy of a scene);
	/// leftovers() lists the target's all the same. A folder that cannot be made refuses the start with the reason.
	void setStagingParent(const QString &folder) { m_StagingParent = folder; }
	void discardStaging();
	/// A folder or file of a step's staging folder (absolute).
	QString stagePath(int step, const QString &folder) const;
	/// Creates the staging folder and starts the first step; false with the reason (nothing was written).
	bool start(QString &error);
	/// Stops the tool that runs and removes the staging folder; finished() follows from the event loop.
	void cancel();
	bool running() const { return m_Running; }
	/// The step that runs now (an index of steps()), -1 when none.
	int currentStep() const { return m_Current; }
	/// The last line the tool of the current step wrote.
	const QString &lastLine() const { return m_LastLine; }
	const SToolJobResult &result() const { return m_Result; }
	/// The staging folders of earlier exports into the target folder that an editor that stopped left
	/// behind (absolute); the job does not touch them.
	const QStringList &leftovers() const { return m_Leftovers; }
	/// The staging folder of this job (absolute); empty before start.
	const QString &staging() const { return m_Staging; }

	/// The folder name prefix of the staging folders.
	static QString stagingPrefix();

signals:
	/// A step started or wrote a line: the step (an index of steps()), and what it said last.
	void progress(int step, const QString &line);
	void finished();

private:
	void startStep(int index);
	void onReadyRead();
	void onStepFinished(int exitCode, bool crashed);
	void finish();
	void commit();
	QString argument(int step, const QString &argument) const;
	/// A line of a tool with the scene and the export folder in place of their staged copies.
	QString presentable(int step, const QString &line) const;

	QString m_Target;
	std::vector<SToolStep> m_Steps;
	QString m_Source;
	bool m_Snapshot = false;
	/// The file the steps read: the source, or its copy in the staging folder.
	QString m_Read;
	bool m_KeepStaging = false;
	QString m_StagingParent;
	QString m_Staging;
	QStringList m_Leftovers;
	SToolJobResult m_Result;
	QProcess *m_Process = nullptr;
	int m_Current = -1;
	bool m_Running = false;
	bool m_Cancelling = false;
	QString m_LastLine;
	QByteArray m_Partial;
	QElapsedTimer m_Timer;
	QElapsedTimer m_StepTimer;
};

/// The form in which the lightmapper's light list log names the folder of its lightmaps (the folder it is given, '/'
/// separators and a final '/'): the log of a lightmapping step is moved into place with the destination folder in it.
QString lightmapLogFolder(const QString &folder);

/// The lines of a tool's output that report a problem, in order: errors ("ERROR", "FATAL", "FAIL", and the NeL log's
/// "ERR" and "AST" lines), warnings ("WARNING", "WARN", "SKIP", the log's "WRN" lines), and what it left undone
/// ("DEFERRED"). A line of the log is given as "ERROR: " or "WARNING: " and its message, without the place in the
/// sources it was written from.
void classifyToolOutput(const QString &output, QStringList &errors, QStringList &warnings, QStringList &undone);

} /* namespace NLMTLDOC */

#endif /* NLMTLDOC_EXPORT_TOOLS_H */

/* end of file */
