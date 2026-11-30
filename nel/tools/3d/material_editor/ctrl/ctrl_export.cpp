/**
 * \file ctrl_export.cpp
 * \brief The methods of the control endpoint for Save As glTF, the place of the NeL data with a save, and
 * Export Scene (with its lightmaps): what an export would run, the export, its state, its cancel.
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

// before the NeL headers, which bring the X11 ones on Linux
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>

#include "ctrl/ctrl_method.h"
#include "ctrl/editor_ctrl.h"

#include "doc/export_tools.h"
#include "doc/scene_export.h"
#include "project.h"
#include "ui/main_window.h"
#include "ui/scene_file_commands.h"
#include "ui/session_controller.h"

using NLMISC::CCtrlCall;
using NLMISC::CJsonValue;
using namespace NLMTLDOC;

namespace NLMTLCTRL {

namespace {

CSceneFileCommands *commandsOf(CEditorCtrl &ctrl, CCtrlCall &call)
{
	CSceneFileCommands *commands = ctrl.window() ? ctrl.window()->fileCommands() : nullptr;
	if (!commands || !ctrl.controller())
		call.fail("the window has no session");
	return commands;
}

const char *statusName(SStepResult::TStatus status)
{
	switch (status)
	{
	case SStepResult::Written: return "written";
	case SStepResult::Nothing: return "nothing";
	case SStepResult::Failed: return "failed";
	case SStepResult::Cancelled: return "cancelled";
	default: return "not_run";
	}
}

/// A folder or file as the caller may see it: as it is for a trusted endpoint; for another one, relative to the graphics
/// folder of the project in use when it lies there, else empty (null in the answers)
QString visiblePath(CEditorCtrl &ctrl, const QString &path)
{
	if (path.isEmpty())
		return QString();
	if (ctrl.isTrusted())
		return QDir::toNativeSeparators(path);
	const CProject &project = ctrl.window()->project();
	const QString clean = QDir::cleanPath(QDir::fromNativeSeparators(path));
	if (!project.isValid() || !project.containsPath(clean))
		return QString();
	const QString relative = project.relativePath(clean);
	return relative.isEmpty() ? QString(".") : relative;
}

CJsonValue pathJson(CEditorCtrl &ctrl, const QString &path)
{
	const QString shown = visiblePath(ctrl, path);
	return shown.isEmpty() ? CJsonValue() : toJson(shown);
}

/// A text for the caller: for an untrusted endpoint, the folder of the export and the folder of the editor's program
/// (where the tools are) are named without their place on disk
QString visibleText(CEditorCtrl &ctrl, const QString &text, const QString &folder)
{
	if (ctrl.isTrusted() || text.isEmpty())
		return text;
#ifdef Q_OS_WIN
	const Qt::CaseSensitivity cs = Qt::CaseInsensitive;
#else
	const Qt::CaseSensitivity cs = Qt::CaseSensitive;
#endif
	QString r = text;
	const QString shownFolder = visiblePath(ctrl, folder);
	const std::pair<QString, QString> places[] = { std::make_pair(folder, shownFolder.isEmpty() ? QString("<the export folder>") : shownFolder),
		std::make_pair(exportToolFolder(), QString("<the folder of the editor>")) };
	for (const std::pair<QString, QString> &p : places)
	{
		if (p.first.isEmpty())
			continue;
		const QString clean = QDir::cleanPath(QDir::fromNativeSeparators(p.first));
		r.replace(QDir::toNativeSeparators(clean), p.second, cs);
		r.replace(clean, p.second, cs);
	}
	return r;
}

/// An argument of a tool as the caller may see it: for an untrusted endpoint, a path relative to the graphics folder, or
/// '<a folder outside the graphics folder>' (the placeholders of the staging folder as the plan writes them)
QString visibleArgument(CEditorCtrl &ctrl, const QString &argument)
{
	if (ctrl.isTrusted() || !QDir::isAbsolutePath(argument))
		return argument;
	const QString shown = visiblePath(ctrl, argument);
	return shown.isEmpty() ? QString("<a folder outside the graphics folder>") : shown;
}

CJsonValue visibleLines(CEditorCtrl &ctrl, const QStringList &list, int max, const QString &folder)
{
	CJsonValue a = CJsonValue::array();
	for (int i = 0; i < list.size() && i < max; ++i)
		a.push(toJson(visibleText(ctrl, list[i], folder)));
	return a;
}

CJsonValue lines(const QStringList &list, int max)
{
	CJsonValue a = CJsonValue::array();
	for (int i = 0; i < list.size() && i < max; ++i)
		a.push(toJson(list[i]));
	return a;
}

CJsonValue planJson(CEditorCtrl &ctrl, const SExportContent &content, const SExportPlan &plan)
{
	CJsonValue r = CJsonValue::object();
	r.set("source", toJson(relativeToGraphics(ctrl, content.File)));
	r.set("kind", content.Kind == DocumentMax ? "max" : (content.ConverterGltf ? "converter_gltf" : "assimp"));
	r.set("lightmaps", plan.Lightmaps);
	r.set("snapshot", plan.Snapshot);
	CJsonValue options = CJsonValue::object();
	options.set("project", toJson(plan.Options.Project));
	options.set("file", ctrl.isTrusted() ? toJson(plan.Options.File) : pathJson(ctrl, plan.Options.File));
	options.set("export_lighting", plan.Options.ExportLighting);
	options.set("shadow", plan.Options.Shadow);
	options.set("lighting_limit", (sint32)plan.Options.LightingLimit);
	options.set("lumel_size", toJson(plan.Options.LumelSize));
	options.set("oversampling", (sint32)plan.Options.Oversampling);
	options.set("lightmap_log", plan.Options.LightmapLog);
	options.set("lightmapper_arguments", toJson(lightmapperArguments(plan.Options)));
	options.set("notes", toJson(plan.Options.Notes));
	r.set("options", options);
	CJsonValue kinds = CJsonValue::array();
	for (const SExportKind &k : plan.Kinds)
	{
		CJsonValue j = CJsonValue::object();
		j.set("id", toJson(k.Id));
		j.set("title", toJson(k.Title));
		j.set("folder", toJson(k.Folder));
		j.set("runs", k.Runs);
		j.set("reason", toJson(k.Reason));
		kinds.push(j);
	}
	r.set("kinds", kinds);
	CJsonValue steps = CJsonValue::array();
	for (const SToolStep &s : plan.Steps)
	{
		CJsonValue j = CJsonValue::object();
		j.set("id", toJson(s.Id));
		j.set("title", toJson(s.Title));
		j.set("tool", toJson(s.Tool));
		QString path, missing;
		j.set("installed", findExportTool(s.Tool, path, missing));
		// where the editor's program lies: for a trusted endpoint
		if (ctrl.isTrusted())
			j.set("tool_path", toJson(path));
		if (!missing.isEmpty())
			j.set("missing", toJson(visibleText(ctrl, missing, QString())));
		QStringList arguments;
		for (const QString &a : s.Arguments)
			arguments << visibleArgument(ctrl, a);
		j.set("arguments", toJson(arguments));
		steps.push(j);
	}
	r.set("steps", steps);
	r.set("notes", toJson(plan.Notes));
	return r;
}

/// The command line of a step as the caller may see it: the whole line for a trusted endpoint; else the tool's name and
/// its arguments as the plan writes them, without the places on disk outside the graphics folder
QString visibleCommand(CEditorCtrl &ctrl, const SToolStep &step, const SStepResult &result)
{
	if (ctrl.isTrusted() || result.Command.isEmpty())
		return result.Command;
	QStringList parts;
	parts << step.Tool;
	for (const QString &a : step.Arguments)
	{
		const QString shown = visibleArgument(ctrl, a);
		parts << (shown.contains(' ') || shown.isEmpty() ? QString("\"%1\"").arg(shown) : shown);
	}
	return parts.join(' ');
}

} // namespace

CJsonValue exportStateJson(CEditorCtrl &ctrl)
{
	CSceneFileCommands *commands = ctrl.window() ? ctrl.window()->fileCommands() : nullptr;
	CJsonValue r = CJsonValue::object();
	const CToolJob *job = commands ? commands->job() : nullptr;
	if (!commands || !job)
	{
		r.set("kind", "none");
		r.set("running", false);
		return r;
	}
	r.set("kind", commands->jobKind() == CSceneFileCommands::JobExport ? "export" : "save_as");
	r.set("running", job->running());
	r.set("source", toJson(relativeToGraphics(ctrl, commands->lastSource())));
	// the folder the tools wrote into: the export's, or the folder of the glTF of a Save As (its staging folder is there)
	const QString folder = commands->jobKind() == CSceneFileCommands::JobExport ? commands->lastFolder() : job->target();
	if (commands->jobKind() == CSceneFileCommands::JobExport)
	{
		r.set("folder", pathJson(ctrl, commands->lastFolder()));
		r.set("lightmaps", commands->lastPlan().Lightmaps);
	}
	else
	{
		r.set("target", toJson(relativeToGraphics(ctrl, commands->saveAsTarget())));
		if (!commands->saveAsError().isEmpty())
			r.set("error", toJson(visibleText(ctrl, commands->saveAsError(), folder)));
		r.set("notes", visibleLines(ctrl, commands->saveAsNotes(), 200, folder));
	}
	const int current = job->currentStep();
	r.set("steps_total", (sint32)job->steps().size());
	if (current >= 0)
	{
		r.set("step", toJson(job->steps()[current].Id));
		r.set("step_title", toJson(job->steps()[current].Title));
		r.set("step_index", (sint32)current);
		r.set("last_line", toJson(visibleText(ctrl, job->lastLine(), folder)));
	}
	const SToolJobResult &result = job->result();
	if (!result.Finished)
		return r;
	r.set("cancelled", result.Cancelled);
	if (!result.Error.isEmpty())
		r.set("job_error", toJson(visibleText(ctrl, result.Error, folder)));
	r.set("milliseconds", (sint64)result.Milliseconds);
	r.set("failed", (sint32)result.failedCount());
	r.set("files", lines(result.Files, 5000));
	CJsonValue steps = CJsonValue::array();
	for (size_t i = 0; i < result.Steps.size() && i < job->steps().size(); ++i)
	{
		const SStepResult &s = result.Steps[i];
		CJsonValue j = CJsonValue::object();
		j.set("id", toJson(job->steps()[i].Id));
		j.set("status", statusName(s.Status));
		if (s.Partial)
			j.set("partial", true);
		if (!s.Error.isEmpty())
			j.set("error", toJson(visibleText(ctrl, s.Error, folder)));
		j.set("exit_code", (sint32)s.ExitCode);
		j.set("milliseconds", (sint64)s.Milliseconds);
		j.set("command", toJson(visibleCommand(ctrl, job->steps()[i], s)));
		j.set("files", lines(s.Files, 5000));
		j.set("errors", visibleLines(ctrl, s.Errors, 200, folder));
		j.set("warnings", visibleLines(ctrl, s.Warnings, 200, folder));
		j.set("undone", visibleLines(ctrl, s.Undone, 200, folder));
		steps.push(j);
	}
	r.set("results", steps);
	r.set("not_moved", toJson(result.NotMoved));
	r.set("removed", toJson(result.Removed));
	r.set("not_removed", toJson(result.NotRemoved));
	if (commands->jobKind() == CSceneFileCommands::JobExport)
	{
		// the folders an export that did not finish left: by their place for a trusted endpoint, by name otherwise
		QStringList leftovers;
		for (const QString &l : job->leftovers())
			leftovers << (ctrl.isTrusted() ? QDir::toNativeSeparators(l) : QFileInfo(l).fileName());
		r.set("leftovers", toJson(leftovers));
		const QString shown = visiblePath(ctrl, commands->lastFolder());
		r.set("text", toJson(ctrl.isTrusted() ? commands->resultText() : visibleText(ctrl, exportResultText(commands->lastSource(), commands->lastPlan(), result, shown.isEmpty() ? QString("<the export folder>") : shown, job->leftovers()), folder)));
	}
	return r;
}

namespace {

struct SWait
{
	qint64 TimeoutMs = 0;
	QElapsedTimer Timer;
	QString Target;
	bool Job = false;
	/// The job the call started (doc.export): its answer is about that one.
	const CToolJob *Started = nullptr;
};

void methodExportPlan(CEditorCtrl &ctrl, CCtrlCall &call)
{
	CSceneFileCommands *commands = commandsOf(ctrl, call);
	if (!commands)
		return;
	SExportContent content;
	SExportPlan plan;
	QString error;
	if (!commands->exportPlan(argBool(call, "lightmaps", false), content, plan, error))
	{
		call.fail(toUtf8(error));
		return;
	}
	call.reply(planJson(ctrl, content, plan));
}

void pollExport(CEditorCtrl &ctrl, CCtrlCall &call)
{
	SWait &state = callState<SWait>(call);
	CSceneFileCommands *commands = ctrl.window() ? ctrl.window()->fileCommands() : nullptr;
	if (!commands)
		return;
	if (commands->job() != state.Started)
	{
		// another job took its place (it ended, and a caller started one before this answer)
		call.fail("the export ended and another one started before this answer: its result is gone; follow export_finished, or doc.export_state");
		return;
	}
	if (!commands->running() || state.Timer.elapsed() >= state.TimeoutMs)
		call.reply(exportStateJson(ctrl));
}

void methodExport(CEditorCtrl &ctrl, CCtrlCall &call)
{
	CSceneFileCommands *commands = commandsOf(ctrl, call);
	if (!commands)
		return;
	const QString folder = argText(call, "folder");
	if (!QDir::isAbsolutePath(folder))
	{
		call.fail(toUtf8(QString("folder must be an absolute path: '%1' is not").arg(folder)));
		return;
	}
	QString error;
	if (!commands->startExport(folder, argBool(call, "lightmaps", false), true, error))
	{
		call.fail(toUtf8(error));
		return;
	}
	SWait &state = callState<SWait>(call);
	state.Timer.start();
	state.TimeoutMs = argInt(call, "timeout_ms", 0);
	state.Started = commands->job();
	if (state.TimeoutMs == 0)
		call.reply(exportStateJson(ctrl));
}

void methodExportState(CEditorCtrl &ctrl, CCtrlCall &call)
{
	call.reply(exportStateJson(ctrl));
}

void methodExportCancel(CEditorCtrl &ctrl, CCtrlCall &call)
{
	CSceneFileCommands *commands = commandsOf(ctrl, call);
	if (!commands)
		return;
	if (!commands->running())
	{
		call.fail("no export or Save As glTF runs");
		return;
	}
	commands->cancel();
	call.reply(CJsonValue::object().set("cancelling", true));
}

void pollSaveAs(CEditorCtrl &ctrl, CCtrlCall &call)
{
	SWait &state = callState<SWait>(call);
	CSceneFileCommands *commands = ctrl.window() ? ctrl.window()->fileCommands() : nullptr;
	CSessionController *controller = ctrl.controller();
	if (!commands || !controller || state.Target.isEmpty())
		return;
	CJsonValue r = CJsonValue::object();
	r.set("target", toJson(relativeToGraphics(ctrl, state.Target)));
	if (state.Job && commands->running())
	{
		if (state.Timer.elapsed() >= state.TimeoutMs)
			call.fail(toUtf8(QString("the conversion did not end within %1 ms; it goes on: follow its saved_as or save_as_failed event, or doc.export_state").arg(state.TimeoutMs)));
		return;
	}
	if (state.Job && !commands->saveAsError().isEmpty())
	{
		call.fail(toUtf8(visibleText(ctrl, commands->saveAsError(), QFileInfo(state.Target).absolutePath())));
		return;
	}
	// what the conversion said of the file
	r.set("notes", visibleLines(ctrl, commands->saveAsNotes(), 200, QFileInfo(state.Target).absolutePath()));
	// a question of the window (asked by the user's own command meanwhile): its answer decides
	if (CEditorCtrl::modalDialog())
		return;
	if (!commands->saveAsNotOpened().isEmpty())
	{
		r.set("opened", false);
		r.set("reason", toJson(commands->saveAsNotOpened()));
		call.reply(r);
		return;
	}
	const bool ours = CProject::samePath(controller->scenePath(), state.Target);
	if (ours && controller->sceneState() == CSessionController::SceneOpen && controller->activeDocument())
	{
		r.set("opened", true);
		r.set("dirty", controller->activeDocument()->isDirty());
		call.reply(r);
		return;
	}
	if (ours && controller->sceneState() == CSessionController::SceneFailed)
	{
		call.fail(toUtf8(QString("'%1' was written but failed to open: %2").arg(relativeToGraphics(ctrl, state.Target), controller->sceneDetail())));
		return;
	}
	if (!ours && controller->sceneState() != CSessionController::SceneLoading && (!state.Job || !commands->running()))
	{
		r.set("opened", false);
		r.set("reason", "the scene shown is another file now: the glTF was written and not opened");
		call.reply(r);
		return;
	}
	if (state.Timer.elapsed() >= state.TimeoutMs)
		call.fail(toUtf8(QString("'%1' was written and did not finish opening within %2 ms; the load goes on").arg(relativeToGraphics(ctrl, state.Target)).arg(state.TimeoutMs)));
}

void methodSaveAs(CEditorCtrl &ctrl, CCtrlCall &call)
{
	CSceneFileCommands *commands = commandsOf(ctrl, call);
	if (!commands)
		return;
	QString target, error;
	if (!filePath(ctrl, argText(call, "path"), target, error))
	{
		call.fail(toUtf8(error));
		return;
	}
	SWait &state = callState<SWait>(call);
	state.Timer.start();
	state.TimeoutMs = argInt(call, "timeout_ms", 120000);
	const CSceneFileCommands::TStart start = commands->saveAsGltf(target, argBool(call, "overwrite", false), error, true);
	if (start == CSceneFileCommands::StartRefused)
	{
		call.fail(toUtf8(error));
		return;
	}
	state.Target = QDir::cleanPath(QDir::fromNativeSeparators(target));
	state.Job = start == CSceneFileCommands::StartRunning;
}

void methodSaveNelData(CEditorCtrl &ctrl, CCtrlCall &call)
{
	CSceneFileCommands *commands = commandsOf(ctrl, call);
	if (!commands)
		return;
	const bool inFile = argText(call, "place") == "file";
	QString error;
	if (!commands->saveNelData(inFile, error, true))
	{
		call.fail(toUtf8(error));
		return;
	}
	IEditorDocument *document = ctrl.controller()->activeDocument();
	CJsonValue r = CJsonValue::object();
	r.set("place", inFile ? "file" : "sidecar");
	r.set("dirty", document && document->isDirty());
	CJsonValue notes = CJsonValue::array();
	if (document)
	{
		for (const QString &line : document->saveNotes())
			notes.push(toJson(line));
	}
	r.set("notes", notes);
	call.reply(r);
}

} // namespace

void registerExportMethods(CEditorCtrl &ctrl)
{
	CEditorCtrl *c = &ctrl;
	addMethod(ctrl, "doc.export_plan",
	    "What File > Export Scene (lightmaps: Export Scene and Lightmaps) would run for the scene: the kinds of output and whether each applies (the reason "
	    "when not), the folder of the chosen folder each goes into, the tools with their arguments and whether they are installed beside the editor (the "
	    "path of each for a trusted endpoint; an untrusted one gets the arguments without places outside the graphics folder), the shape options of the "
	    "lightmaps and the workspace project they come from, and the notes (what is needed beside the outputs to look at them).",
	    CSchema().boolean("lightmaps", "The plan of Export Scene and Lightmaps."), MethodReadOnly, [c](CCtrlCall &call) { methodExportPlan(*c, call); });
	addMethod(ctrl, "doc.export", "Exports the scene as File > Export Scene does, into folder (absolute, existing), each kind of output into its folder there; lightmaps also runs "
	                              "the lightmapper as Export Scene and Lightmaps. Refused while the scene has unsaved edits (the tools read the file: doc.save first), while its "
	                              "files changed on disk (doc.revert first), when names of its parts cannot name their files, and while another export or Save As glTF runs. It runs in the background: the answer is its state (doc.export_state) at once, or when it ended within "
	                              "timeout_ms; the events export_started, export_progress and export_finished follow it. Privileged: it writes files.",
	    CSchema().str("folder", "The folder: absolute, existing.", true, 1024).boolean("lightmaps", "Calculate the lightmaps too (Export Scene and Lightmaps).").integer("timeout_ms", "How long to wait for the end, 0 to 3600000 ms (0 by default: answer at once).", 0, 3600000), MethodPrivileged, [c](CCtrlCall &call) { methodExport(*c, call); }, [c](CCtrlCall &call) { pollExport(*c, call); });
	addMethod(ctrl, "doc.export_state",
	    "The export or Save As glTF that runs or ran last: what it is, the step that runs and its last line, and at the end per step its status (written, "
	    "nothing, failed with the reason and the tool's error lines, cancelled, not_run), the files written (relative to the folder), what the tools said "
	    "and left undone, and the result in words as the result window shows it. An untrusted endpoint gets the folder relative to the graphics folder "
	    "(null outside it), the commands with the tool's name and no place outside the graphics folder, and the leftover folders by name.",
	    CSchema(), MethodReadOnly, [c](CCtrlCall &call) { methodExportState(*c, call); });
	addMethod(ctrl, "doc.export_cancel", "Cancels the export or Save As glTF that runs: the tool is stopped and nothing of it is written. Privileged.", CSchema(),
	    MethodPrivileged, [c](CCtrlCall &call) { methodExportCancel(*c, call); });
	addMethod(ctrl, "doc.save_as", "Save As glTF: writes the scene as a glTF with its NeL data inside at path (absolute, or relative to the graphics folder; a .gltf, a .glb for a "
	                               ".glb model) and opens it in place of the scene, whose undo history does not carry over. A .max file is converted from the file on disk "
	                               "(refused while it has unsaved edits: doc.save first), a glTF is copied with the edits of its materials. Refused: a scene whose files "
	                               "changed on disk, an existing file without overwrite, the open file itself, a file the editor would not open, a read-only target, a "
	                               "sidecar beside the target. Answers when the new file is open (with notes: what the conversion said of the file), or after "
	                               "timeout_ms. Privileged: it writes files.",
	    CSchema().str("path", "The glTF to write: absolute, or relative to the graphics folder of the project in use.", true, 1024).boolean("overwrite", "Replace the file when it exists.").integer("timeout_ms", "How long to wait for the converter and the opening, 0 to 3600000 ms (120000 by default).", 0, 3600000), MethodPrivileged, [c](CCtrlCall &call) { methodSaveAs(*c, call); }, [c](CCtrlCall &call) { pollSaveAs(*c, call); });
	addMethod(ctrl, "doc.save_nel_data",
	    "Save NeL Data in Sidecar (place sidecar) or in Model File (place file), as the File menu: the NeL data selector of the Material panel set to the "
	    "place (one undo step, the document only) and a save, as doc.save. Refused where the selector cannot take the place (with its reason) and where "
	    "there is nothing to save. Privileged: it writes the model files.",
	    CSchema().choice("place", "file|sidecar", "Where the NeL data goes.", true), MethodPrivileged, [c](CCtrlCall &call) { methodSaveNelData(*c, call); });

	// the events of the jobs
	CSceneFileCommands *commands = ctrl.window() ? ctrl.window()->fileCommands() : nullptr;
	if (!commands)
		return;
	QObject::connect(commands, &CSceneFileCommands::jobStarted, &ctrl, [c, commands]() {
		CJsonValue e = CJsonValue::object();
		e.set("kind", commands->jobKind() == CSceneFileCommands::JobExport ? "export" : "save_as");
		e.set("source", toJson(relativeToGraphics(*c, commands->lastSource())));
		if (commands->jobKind() == CSceneFileCommands::JobExport)
			e.set("folder", pathJson(*c, commands->lastFolder()));
		else
			e.set("target", toJson(relativeToGraphics(*c, commands->saveAsTarget())));
		c->addEvent("export_started", e);
	});
	std::shared_ptr<int> lastStep(new int(-1));
	QObject::connect(commands, &CSceneFileCommands::jobProgress, &ctrl, [c, commands, lastStep](int step, const QString &) {
		// one event per step, not per line
		if (step == *lastStep || !commands->job() || step < 0 || step >= (int)commands->job()->steps().size())
			return;
		*lastStep = step;
		CJsonValue e = CJsonValue::object();
		e.set("step", toJson(commands->job()->steps()[step].Id));
		e.set("title", toJson(commands->job()->steps()[step].Title));
		e.set("index", (sint32)step);
		e.set("total", (sint32)commands->job()->steps().size());
		c->addEvent("export_progress", e);
	});
	QObject::connect(commands, &CSceneFileCommands::jobFinished, &ctrl, [c, commands, lastStep]() {
		*lastStep = -1;
		const CToolJob *job = commands->job();
		CJsonValue e = CJsonValue::object();
		e.set("kind", commands->jobKind() == CSceneFileCommands::JobExport ? "export" : "save_as");
		if (job)
		{
			e.set("cancelled", job->result().Cancelled);
			e.set("failed", (sint32)job->result().failedCount());
			e.set("files", (sint32)job->result().Files.size());
		}
		c->addEvent("export_finished", e);
	});
	QObject::connect(commands, &CSceneFileCommands::savedAs, &ctrl,
	    [c](const QString &target) { c->addEvent("saved_as", CJsonValue::object().set("path", toJson(relativeToGraphics(*c, target)))); });
	QObject::connect(commands, &CSceneFileCommands::saveAsFailed, &ctrl, [c, commands](const QString &error) {
		c->addEvent("save_as_failed", CJsonValue::object().set("error", toJson(visibleText(*c, error, QFileInfo(commands->saveAsTarget()).absolutePath()))));
	});
}

} // namespace NLMTLCTRL

/* end of file */
