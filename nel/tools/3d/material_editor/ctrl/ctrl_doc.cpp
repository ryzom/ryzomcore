/**
 * \file ctrl_doc.cpp
 * \brief The doc methods of the control endpoint: opening, closing and showing models, saving,
 * reverting, a file changed on disk, undo and redo, and what a document can do.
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
#include <QAction>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QUndoStack>

#include "ctrl/ctrl_method.h"
#include "ctrl/editor_ctrl.h"

#include "doc/document.h"
#include "doc/session.h"
#include "project.h"
#include "ui/main_window.h"
#include "ui/model_formats.h"
#include "ui/session_controller.h"

using NLMISC::CCtrlCall;
using NLMISC::CJsonValue;

namespace NLMTLCTRL {

CJsonValue messagesJson(CEditorCtrl &ctrl, const std::vector<NLMTLDOC::SProblem> &messages)
{
	CJsonValue list = CJsonValue::array();
	for (const NLMTLDOC::SProblem &problem : messages)
	{
		CJsonValue m = CJsonValue::object();
		m.set("severity", problem.Severity == NLMTLDOC::SeverityError ? "error" : (problem.Severity == NLMTLDOC::SeverityWarning ? "warning" : "info"));
		m.set("text", windowJson(ctrl, problem.Text));
		if (!problem.Remedy.isEmpty())
			m.set("remedy", windowJson(ctrl, problem.Remedy));
		if (problem.HasKey)
			m.set("key", keyName(problem.Key));
		if (!problem.File.isEmpty())
			m.set("file", windowJson(ctrl, problem.File));
		if (!problem.Node.isEmpty())
			m.set("node", windowJson(ctrl, problem.Node));
		list.push(m);
	}
	return list;
}

namespace {

const char *loadStateName(NLMTLDOC::TLoadState state)
{
	switch (state)
	{
	case NLMTLDOC::LoadProbing: return "probing";
	case NLMTLDOC::LoadLoading: return "loading";
	case NLMTLDOC::LoadLoaded: return "loaded";
	case NLMTLDOC::LoadFailed: return "failed";
	default: return "none";
	}
}

/// Answers with the stack of the document as it is now
CJsonValue stackJson(CEditorCtrl &ctrl, IEditorDocument *document, uint maxEntries)
{
	QUndoStack *stack = document->undoStack();
	CJsonValue r = CJsonValue::object();
	if (!stack)
		return r;
	r.set("count", (sint32)stack->count());
	r.set("index", (sint32)stack->index());
	r.set("clean_index", (sint32)stack->cleanIndex());
	r.set("clean", stack->isClean());
	r.set("can_undo", stack->canUndo());
	r.set("can_redo", stack->canRedo());
	r.set("undo_text", windowJson(ctrl, stack->undoText()));
	r.set("redo_text", windowJson(ctrl, stack->redoText()));
	CJsonValue entries = CJsonValue::array();
	// the newest ones, as the stack grows from its start
	const int first = qMax(0, stack->count() - (int)maxEntries);
	for (int i = first; i < stack->count(); ++i)
	{
		CJsonValue e = CJsonValue::object();
		e.set("index", (sint32)(i + 1));
		e.set("text", windowJson(ctrl, stack->text(i)));
		e.set("done", i < stack->index());
		entries.push(e);
	}
	r.set("entries", entries);
	r.set("truncated", first > 0);
	return r;
}

/// The state of an open (call)
struct SOpen
{
	QString Path;
	qint64 TimeoutMs = 0;
	QElapsedTimer Timer;
};

void replyOpened(CEditorCtrl &ctrl, CCtrlCall &call, IEditorDocument *document, const SOpen &state)
{
	CJsonValue r = CJsonValue::object();
	r.set("path", toJson(relativeToGraphics(ctrl, document->path())));
	r.set("loaded", true);
	r.set("active", ctrl.controller() && ctrl.controller()->activeDocument() == document);
	r.set("materials", (uint32)document->materials()->topLevel().size());
	r.set("all_materials", (uint32)document->materials()->allMaterials().size());
	if (IEditorScene *scene = document->scene())
		r.set("nodes", (uint32)scene->nodeIds().size());
	r.set("project", toJson(ctrl.window()->project().root().isEmpty() ? ctrl.window()->project().graphics() : ctrl.window()->project().root()));
	if (!document->loadSummary().isEmpty())
		r.set("summary", windowJson(ctrl, document->loadSummary()));
	if (NLMTLDOC::CDocument *doc = docOf(ctrl, document))
	{
		r.set("kind", doc->kind() == NLMTLDOC::DocumentMax ? "max" : "assimp");
		r.set("messages", messagesJson(ctrl, doc->messages()));
		if (doc->readOnly())
			r.set("read_only", windowJson(ctrl, doc->readOnlyReason()));
	}
	r.set("waited_ms", (sint64)state.Timer.elapsed());
	call.reply(r);
}

/// How the call wants the unsaved edits of the scene: discard (privileged, it drops unsaved work), else the
/// call is refused while there are some; false after failing the call
bool unsavedEdits(CEditorCtrl &ctrl, CCtrlCall &call, CSessionController::TUnsavedEdits &unsaved)
{
	unsaved = CSessionController::UnsavedRefuse;
	if (!argBool(call, "discard", false))
		return true;
	if (!ctrl.isContentTrusted())
	{
		call.fail("discard drops unsaved work: only while the content of the endpoint is trusted (--ctrl-trusted); save the edits (by the user), or undo them "
		          "(doc.undo) first");
		return false;
	}
	unsaved = CSessionController::UnsavedDiscard;
	return true;
}

void methodOpen(CEditorCtrl &ctrl, CCtrlCall &call)
{
	SOpen &state = callState<SOpen>(call);
	state.Timer.start();
	QString error;
	const QString given = argText(call, "path");
	const bool trustedContent = ctrl.isContentTrusted();
	// a network share or a device namespace: never while the content is untrusted
	if (!trustedContent && (QDir::fromNativeSeparators(given).startsWith("//") || given.startsWith("\\\\")))
	{
		call.fail("an endpoint with untrusted content opens no network or device path: give a file of a project");
		return;
	}
	if (!filePath(ctrl, given, state.Path, error))
	{
		failCall(ctrl, call, error);
		return;
	}
	// outside the graphics folder of the project in use, while the content is untrusted, one answer for a file that is not
	// there, one that is no model and one in no project: nothing of the disk beyond the project
	const CProject &project = ctrl.window()->project();
	const bool told = trustedContent || (project.isValid() && project.containsPath(state.Path));
	const QString unopenable = QString("'%1' is no model file of a project that the editor opens (%2 files in a project's graphics folder)")
	                               .arg(given, modelFileExtensions().join(", "));
	const QFileInfo info(state.Path);
	QString why;
	if (!info.isFile())
		why = told ? QString("'%1' is not a file").arg(QDir::toNativeSeparators(state.Path)) : unopenable;
	else if (!isModelFileName(info.fileName()))
		why = told ? QString("'%1' is not a model file: the editor opens %2 files").arg(given, modelFileExtensions().join(", ")) : unopenable;
	else if (!told && ctrl.controller()->projectResolver() && !ctrl.controller()->projectResolver()->checkFile(state.Path, error))
		why = unopenable;
	if (!why.isEmpty())
	{
		failCall(ctrl, call, why);
		return;
	}
	CSessionController::TUnsavedEdits unsaved;
	if (!unsavedEdits(ctrl, call, unsaved))
		return;
	state.TimeoutMs = argInt(call, "timeout_ms", 50000);
	// as File > Open: in place of the scene, its project found from the file (or the one the command line states); the
	// recent files are the user's, and an opening that untrusted content may have steered leaves nothing there
	if (!ctrl.controller()->openScene(state.Path, unsaved, &error, trustedContent ? CSessionController::RecentFilesAdd : CSessionController::RecentFilesKeep))
	{
		CJsonValue details = CJsonValue::object().set("path", toJson(QDir::toNativeSeparators(state.Path)));
		const QStringList dirty = ctrl.controller()->dirtyFiles();
		if (!dirty.isEmpty())
			details.set("unsaved", toJson(dirty));
		failCall(ctrl, call, error.isEmpty() ? QString("'%1' was not opened").arg(argText(call, "path")) : error, details);
	}
}

void pollOpen(CEditorCtrl &ctrl, CCtrlCall &call)
{
	SOpen &state = callState<SOpen>(call);
	CSessionController *controller = ctrl.controller();
	if (state.Path.isEmpty() || !controller)
		return;
	const bool ours = CProject::samePath(controller->scenePath(), state.Path);
	IEditorDocument *document = controller->activeDocument();
	if (ours && document && controller->sceneState() == CSessionController::SceneOpen)
	{
		replyOpened(ctrl, call, document, state);
		return;
	}
	if (!ours)
	{
		failCall(ctrl, call, QString("'%1' was replaced by another scene before it opened (%2)").arg(QDir::toNativeSeparators(state.Path), controller->scenePath().isEmpty() ? QString("none is open") : relativeToGraphics(ctrl, controller->scenePath())));
		return;
	}
	if (controller->sceneState() == CSessionController::SceneFailed)
	{
		CJsonValue details = CJsonValue::object();
		details.set("path", toJson(relativeToGraphics(ctrl, state.Path)));
		if (NLMTLDOC::CDocument *doc = ctrl.documents()->document(state.Path))
			details.set("messages", messagesJson(ctrl, doc->messages()));
		failCall(ctrl, call, QString("'%1' failed to open: %2").arg(relativeToGraphics(ctrl, state.Path), controller->sceneDetail()), details);
		return;
	}
	if (state.Timer.elapsed() >= state.TimeoutMs)
	{
		const QString stage = controller->sceneDetail();
		failCall(ctrl, call, QString("'%1' did not finish loading within %2 ms%3; the load goes on: wait for its document_opened or document_failed event (ctrl.events with "
		                             "kinds and wait_ms), or call doc.open again with a longer timeout_ms")
		                         .arg(relativeToGraphics(ctrl, state.Path), QString::number(state.TimeoutMs), stage.isEmpty() ? QString() : " (" + stage + ")"));
	}
}

void methodClose(CEditorCtrl &ctrl, CCtrlCall &call)
{
	CSessionController *controller = ctrl.controller();
	if (!controller || controller->scenePath().isEmpty())
	{
		call.fail("no scene is open");
		return;
	}
	const QString given = argText(call, "path");
	if (!given.isEmpty())
	{
		QString path;
		QString error;
		if (!filePath(ctrl, given, path, error))
		{
			failCall(ctrl, call, error);
			return;
		}
		if (!CProject::samePath(controller->scenePath(), path))
		{
			failCall(ctrl, call, QString("'%1' is not the open scene (%2 is)").arg(given, relativeToGraphics(ctrl, controller->scenePath())));
			return;
		}
	}
	CSessionController::TUnsavedEdits unsaved;
	if (!unsavedEdits(ctrl, call, unsaved))
		return;
	const QString path = controller->scenePath();
	QString error;
	if (!controller->closeScene(unsaved, &error))
	{
		failCall(ctrl, call, error, CJsonValue::object().set("unsaved", toJson(controller->dirtyFiles())));
		return;
	}
	call.reply(CJsonValue::object().set("closed", toJson(relativeToGraphics(ctrl, path))));
}

/// Where the NeL data is kept, as the selector of the Material panel shows it
CJsonValue storageJson(CEditorCtrl &ctrl, IEditorDocument *document)
{
	const IEditorDocument::SStorageState storage = document->storageState();
	CJsonValue s = CJsonValue::object().set("shown", storage.Shown);
	if (storage.Shown)
	{
		s.set("place", storage.InFile ? "file" : "sidecar");
		s.set("can_switch", storage.Enabled);
		if (!storage.Enabled && !storage.Reason.isEmpty())
			s.set("reason", windowJson(ctrl, storage.Reason));
		if (!storage.Note.isEmpty())
			s.set("note", windowJson(ctrl, storage.Note));
	}
	return s;
}

/// What the last save said besides its result (IEditorDocument::saveNotes), one line each
CJsonValue saveNotesJson(CEditorCtrl &ctrl, IEditorDocument *document)
{
	return windowJson(ctrl, document->saveNotes());
}

CJsonValue savedJson(CEditorCtrl &ctrl, IEditorDocument *document, bool wasDirty)
{
	CJsonValue r = CJsonValue::object();
	r.set("path", toJson(relativeToGraphics(ctrl, document->path())));
	r.set("written", wasDirty);
	r.set("dirty", document->isDirty());
	r.set("notes", saveNotesJson(ctrl, document));
	if (NLMTLDOC::CDocument *doc = docOf(ctrl, document))
	{
		// the files the save wrote (or removed: a sidecar left with nothing), as the backend names them: the
		// .max file itself, a generic model's NeL metadata sidecar, a glTF model whose NeL data is in it
		CJsonValue files = CJsonValue::array();
		if (wasDirty && doc->backend())
		{
			for (const QString &file : doc->backend()->writtenFiles())
				files.push(toJson(relativeToGraphics(ctrl, file)));
		}
		r.set("files", files);
		const NLMTLDOC::SMetadataStorage storage = doc->metadataStorage();
		if (storage.Applies)
			r.set("storage", storage.InFile ? "file" : "sidecar");
		if (!doc->sidecarPath().isEmpty())
			r.set("sidecar", toJson(relativeToGraphics(ctrl, doc->sidecarPath())));
	}
	return r;
}

void methodSave(CEditorCtrl &ctrl, CCtrlCall &call)
{
	IEditorDocument *document = callDocument(ctrl, call);
	if (!document)
		return;
	QString reason;
	if (!document->canSave(reason))
	{
		failCall(ctrl, call, QString("'%1' cannot be saved: %2").arg(relativeToGraphics(ctrl, document->path()), reason));
		return;
	}
	const bool wasDirty = document->isDirty();
	QString error;
	// the scene, as File > Save
	const bool ok = ctrl.controller()->saveActive(error);
	if (!ok)
	{
		CJsonValue details = CJsonValue::object().set("changed_on_disk", document->isChangedOnDisk()).set("notes", saveNotesJson(ctrl, document));
		if (document->isChangedOnDisk())
			error += " The file changed on disk since it was loaded: doc.resolve_disk_change reloads it or writes over it.";
		failCall(ctrl, call, error, details);
		return;
	}
	call.reply(savedJson(ctrl, document, wasDirty));
}

/// The state of a revert (call): it loads in the background as an open does
struct SRevert
{
	QString Path;
	bool WasDirty = false;
	int FailuresBefore = 0;
	qint64 TimeoutMs = 0;
	QElapsedTimer Timer;
};

void methodRevert(CEditorCtrl &ctrl, CCtrlCall &call, bool needChange)
{
	SRevert &state = callState<SRevert>(call);
	state.Timer.start();
	IEditorDocument *document = callDocument(ctrl, call);
	if (!document)
		return;
	if (needChange && !document->isChangedOnDisk())
	{
		call.fail("the file did not change on disk since it was loaded (doc.check_disk looks again): there is nothing to decide");
		return;
	}
	// unsaved edits are dropped only when the call says so (discard), else refused: the endpoint never asks
	const bool discard = argBool(call, "discard", false);
	const QString path = document->path();
	state.WasDirty = document->isDirty();
	state.FailuresBefore = ctrl.failureCount(path);
	state.TimeoutMs = argInt(call, "timeout_ms", 50000);
	QString error;
	if (ctrl.controller()->revertActive(discard ? CSessionController::UnsavedDiscard : CSessionController::UnsavedRefuse, error) != CSessionController::RevertLoading)
	{
		if (state.WasDirty && !discard)
			error += ": discard: true drops them";
		failCall(ctrl, call, error, CJsonValue::object().set("unsaved", state.WasDirty));
		return;
	}
	// the call waits for the load (pollRevert)
	state.Path = path;
}

/// View > Show Frame 0 (CSessionController::showFrame0Active): the scene loaded again at frame 0, or at the frame its file
/// was saved at; the call waits for the load as doc.revert does (pollRevert)
void methodShowFrame0(CEditorCtrl &ctrl, CCtrlCall &call)
{
	SRevert &state = callState<SRevert>(call);
	state.Timer.start();
	IEditorDocument *document = callDocument(ctrl, call);
	if (!document)
		return;
	const bool on = argBool(call, "on", true);
	const QString path = document->path();
	if (document->showsFrame0() == on)
	{
		CJsonValue r = CJsonValue::object();
		r.set("path", toJson(relativeToGraphics(ctrl, path)));
		r.set("at_frame_0", on);
		r.set("waited_ms", (sint64)0);
		call.reply(r);
		return;
	}
	state.FailuresBefore = ctrl.failureCount(path);
	state.TimeoutMs = argInt(call, "timeout_ms", 50000);
	QString error;
	if (!ctrl.controller()->showFrame0Active(on, error))
	{
		failCall(ctrl, call, error, CJsonValue::object().set("unsaved", document->isDirty()));
		return;
	}
	state.Path = path;
}

void pollRevert(CEditorCtrl &ctrl, CCtrlCall &call)
{
	SRevert &state = callState<SRevert>(call);
	if (state.Path.isEmpty())
		return;
	if (ctrl.failureCount(state.Path) > state.FailuresBefore)
	{
		CJsonValue details = CJsonValue::object();
		details.set("path", toJson(relativeToGraphics(ctrl, state.Path)));
		if (NLMTLDOC::CDocument *doc = ctrl.documents()->document(state.Path))
			details.set("messages", messagesJson(ctrl, doc->messages()));
		failCall(ctrl, call, QString("'%1' was not loaded again: %2").arg(relativeToGraphics(ctrl, state.Path), ctrl.failureReason(state.Path)), details);
		return;
	}
	IEditorDocument *document = ctrl.session()->document(state.Path);
	if (document && !ctrl.session()->isLoading(state.Path))
	{
		CJsonValue r = CJsonValue::object();
		r.set("path", toJson(relativeToGraphics(ctrl, document->path())));
		r.set("dropped_edits", state.WasDirty);
		r.set("at_frame_0", document->showsFrame0());
		// the material ids start again after a reload
		r.set("materials", (uint32)document->materials()->topLevel().size());
		r.set("waited_ms", (sint64)state.Timer.elapsed());
		call.reply(r);
		return;
	}
	if (state.Timer.elapsed() >= state.TimeoutMs)
		failCall(ctrl, call, QString("'%1' did not finish loading again within %2 ms; the load goes on: wait for its document_reloaded or document_failed event, "
		                             "or call app.state to see the state of the scene")
		                         .arg(relativeToGraphics(ctrl, state.Path), QString::number(state.TimeoutMs)));
}

/// What an overwrite does to the version on disk now, for a model whose file changed on disk (CDocument::overwriteConsequence)
void setOverwriteConsequence(CEditorCtrl &ctrl, CJsonValue &r, IEditorDocument *document)
{
	if (!document->isChangedOnDisk() || document->isWritableAgain())
		return;
	const QString consequence = document->overwriteConsequence();
	if (consequence.isEmpty())
		return;
	r.set("overwrite_consequence", windowJson(ctrl, consequence));
	r.set("overwrite_without_copy", document->overwriteWithoutCopy());
}

void methodResolveDisk(CEditorCtrl &ctrl, CCtrlCall &call)
{
	const QString action = argText(call, "action");
	if (action == "reload")
	{
		methodRevert(ctrl, call, true);
		return;
	}
	callState<SRevert>(call).Path.clear();
	IEditorDocument *document = callDocument(ctrl, call);
	if (!document)
		return;
	if (!document->isChangedOnDisk())
	{
		call.fail("the file did not change on disk since it was loaded (doc.check_disk looks again): there is nothing to decide");
		return;
	}
	QString error;
	// what it does to the version on disk now, said before it is done
	CJsonValue consequence = CJsonValue::object();
	setOverwriteConsequence(ctrl, consequence, document);
	// the scene, as Overwrite of the notice above the view
	if (!ctrl.controller()->overwriteActive(error))
	{
		failCall(ctrl, call, error, consequence);
		return;
	}
	CJsonValue r = savedJson(ctrl, document, true);
	if (consequence.has("overwrite_consequence"))
	{
		r.set("overwrite_consequence", consequence.get("overwrite_consequence"));
		r.set("overwrite_without_copy", consequence.get("overwrite_without_copy"));
	}
	call.reply(r);
}

void methodCheckDisk(CEditorCtrl &ctrl, CCtrlCall &call)
{
	IEditorDocument *document = callDocument(ctrl, call);
	if (!document)
		return;
	document->checkDisk();
	CJsonValue r = CJsonValue::object()
	                   .set("path", toJson(relativeToGraphics(ctrl, document->path())))
	                   .set("changed_on_disk", document->isChangedOnDisk())
	                   .set("writable_again", document->isWritableAgain())
	                   .set("read_only_on_disk", !document->readOnlyFile().isEmpty());
	setOverwriteConsequence(ctrl, r, document);
	call.reply(r);
}

void methodUndoRedo(CEditorCtrl &ctrl, CCtrlCall &call, bool undo)
{
	IEditorDocument *document = callDocument(ctrl, call);
	if (!document)
		return;
	const int steps = (int)argInt(call, "steps", 1);
	int done = 0;
	for (; done < steps; ++done)
	{
		// Edit > Undo and Edit > Redo of the window, as the toolbar and the shortcuts
		QAction *action = undo ? ctrl.window()->undoAction() : ctrl.window()->redoAction();
		if (!action->isEnabled())
			break;
		action->trigger();
	}
	if (done == 0)
	{
		call.fail(undo ? "there is nothing to undo" : "there is nothing to redo", stackJson(ctrl, document, 20));
		return;
	}
	CJsonValue r = stackJson(ctrl, document, 20);
	r.set("steps", (sint32)done);
	r.set("dirty", document->isDirty());
	call.reply(r);
}

void methodCapabilities(CEditorCtrl &ctrl, CCtrlCall &call)
{
	IEditorDocument *document = callDocument(ctrl, call);
	if (!document)
		return;
	CJsonValue r = CJsonValue::object();
	r.set("path", toJson(relativeToGraphics(ctrl, document->path())));
	QString reason;
	const bool canSave = document->canSave(reason);
	r.set("can_save", canSave);
	if (!canSave)
		r.set("save_unavailable", windowJson(ctrl, reason));
	r.set("dirty", document->isDirty());
	r.set("changed_on_disk", document->isChangedOnDisk());
	if (NLMTLDOC::CDocument *doc = docOf(ctrl, document))
	{
		const NLMTLDOC::SBackendCapabilities &c = doc->capabilities();
		r.set("kind", doc->kind() == NLMTLDOC::DocumentMax ? "max" : "assimp");
		if (!doc->sidecarPath().isEmpty())
			r.set("sidecar", toJson(relativeToGraphics(ctrl, doc->sidecarPath())));
		r.set("read_only", doc->readOnly());
		if (doc->readOnly())
			r.set("read_only_reason", windowJson(ctrl, doc->readOnlyReason()));
		struct SCapability
		{
			const char *Name;
			bool Can;
			const QString *Reason;
		};
		const SCapability capabilities[] = { { "backend_save", c.CanSave, &c.SaveUnavailable }, { "rename", c.CanRename, &c.RenameUnavailable },
			{ "edit_sub_materials", c.CanEditSubMaterials, &c.SubMaterialsUnavailable }, { "add_material", c.CanAddMaterial, &c.AddMaterialUnavailable },
			{ "convert_standard", c.CanConvertStandard, &c.ConvertStandardUnavailable }, { "choose_storage", c.CanChooseStorage, &c.ChooseStorageUnavailable } };
		CJsonValue list = CJsonValue::object();
		for (const SCapability &capability : capabilities)
		{
			CJsonValue e = CJsonValue::object().set("available", capability.Can);
			if (!capability.Can && !capability.Reason->isEmpty())
				e.set("reason", windowJson(ctrl, *capability.Reason));
			list.set(capability.Name, e);
		}
		r.set("capabilities", list);
		r.set("messages", messagesJson(ctrl, doc->messages()));
	}
	r.set("storage", storageJson(ctrl, document));
	call.reply(r);
}

void methodStorage(CEditorCtrl &ctrl, CCtrlCall &call)
{
	IEditorDocument *document = callDocument(ctrl, call);
	if (!document)
		return;
	const bool inFile = argText(call, "place") == "file";
	QString error;
	// the scene, one undo step as its selector makes; the default of the next glTF stays the user's
	const bool chosen = ctrl.controller()->chooseStorage(inFile, CSessionController::StorageChosenByEndpoint, error);
	if (!chosen)
	{
		failCall(ctrl, call, error.isEmpty() ? QString("the place of the NeL data was not changed") : error, CJsonValue::object().set("storage", storageJson(ctrl, document)));
		return;
	}
	CJsonValue r = CJsonValue::object();
	r.set("path", toJson(relativeToGraphics(ctrl, document->path())));
	r.set("storage", storageJson(ctrl, document));
	r.set("dirty", document->isDirty());
	call.reply(r);
}

} // namespace

CJsonValue sceneJson(CEditorCtrl &ctrl)
{
	CSessionController *controller = ctrl.controller();
	if (!controller || controller->scenePath().isEmpty())
		return CJsonValue();
	const char *states[] = { "none", "loading", "open", "failed" };
	CJsonValue d = CJsonValue::object();
	d.set("path", toJson(relativeToGraphics(ctrl, controller->scenePath())));
	d.set("state", states[controller->sceneState()]);
	if (controller->sceneState() == CSessionController::SceneLoading)
		d.set("stage", windowJson(ctrl, controller->sceneDetail()));
	if (controller->sceneState() == CSessionController::SceneFailed)
		d.set("error", windowJson(ctrl, controller->sceneDetail()));
	if (NLMTLDOC::CDocument *doc = ctrl.documents()->document(controller->scenePath()))
	{
		d.set("kind", doc->kind() == NLMTLDOC::DocumentMax ? "max" : "assimp");
		d.set("load_state", loadStateName(doc->loadState()));
		d.set("dirty", doc->isDirty());
		if (doc->readOnly())
			d.set("read_only_reason", windowJson(ctrl, doc->readOnlyReason()));
		if (!doc->sidecarPath().isEmpty())
			d.set("sidecar", toJson(relativeToGraphics(ctrl, doc->sidecarPath())));
		// the time the file was saved at (a .max file), and the frame the scene is shown at (View > Show Frame 0):
		// {"ticks": 8000, "text": "frame 50", "at_frame_0": false, "shown_ticks": 8000, "shown_text": "frame 50"}; a file that
		// stores no time has no ticks nor text
		if (doc->kind() == NLMTLDOC::DocumentMax && (doc->timeKnown() || doc->shownAtFrame0()))
		{
			CJsonValue time = CJsonValue::object();
			if (doc->timeKnown())
			{
				time.set("ticks", (sint32)doc->timeTicks());
				time.set("text", toJson(doc->timeText()));
			}
			time.set("at_frame_0", doc->shownAtFrame0());
			time.set("shown_ticks", doc->shownAtFrame0() ? (sint32)0 : (sint32)doc->timeTicks());
			time.set("shown_text", toJson(doc->shownAtFrame0() ? QString("frame 0") : doc->timeText()));
			QString why;
			time.set("can_show_frame_0", doc->canReadAtFrame0(&why));
			d.set("time", time);
		}
	}
	if (IEditorDocument *document = controller->activeDocument())
	{
		d.set("changed_on_disk", document->isChangedOnDisk());
		setOverwriteConsequence(ctrl, d, document);
		d.set("materials", (uint32)document->materials()->topLevel().size());
		d.set("all_materials", (uint32)document->materials()->allMaterials().size());
		if (IEditorScene *scene = document->scene())
			d.set("nodes", (uint32)scene->nodeIds().size());
	}
	return d;
}

void registerDocMethods(CEditorCtrl &ctrl)
{
	CEditorCtrl *c = &ctrl;
	addMethod(ctrl, "doc.open", "Opens a model file as File > Open does, in place of the scene that is open (one scene at a time): its project is found from the file (the "
	                            "folder above it that holds .nel; a project the command line states holds every file instead, and a file outside it is refused with the "
	                            "reason), and the session switches to it when it is another one. Refused while the scene has unsaved edits, unless discard (privileged: it "
	                            "drops them); never a dialog. Without --ctrl-trusted: no network or device path, and outside the graphics folder of the project in use one answer "
	                            "for a file that is not there, one that is no model and one in no project, and the file does not go into File > Open Recent. Answers when the file is shown or failed, with the messages of its load, or after timeout_ms with the load still "
	                            "going (it is not cancelled; its document_opened or document_failed event follows). The scene that is open already answers at once.",
	    CSchema().str("path", "The file: absolute, or relative to the graphics folder of the project in use.", true, 1024).boolean("discard", "Drop the unsaved edits of the scene that is open (privileged).").integer("timeout_ms", "How long to wait for the load, 0 to 600000 ms (50000 by default; give nel_mcp's wait_seconds more).", 0, 600000), 0, [c](CCtrlCall &call) { methodOpen(*c, call); }, [c](CCtrlCall &call) { pollOpen(*c, call); });
	addMethod(ctrl, "doc.close",
	    "Closes the scene, as File > Close Scene (also one that loads: its load goes on unseen and is dropped). Refused while it has unsaved edits, unless "
	    "discard (privileged); path, when given, must name it.",
	    documentArgs(CSchema().boolean("discard", "Drop the unsaved edits (privileged).")), 0, [c](CCtrlCall &call) { methodClose(*c, call); });
	addMethod(ctrl, "doc.save",
	    "Saves a model as Save does: a .max file in place (its .bak on the first save of the session), a generic model's NeL metadata sidecar beside it, a glTF's NeL "
	    "data in the glTF itself or in its sidecar as the storage selector has it (doc.capabilities storage; doc.storage changes it, one undo step); "
	    "written and read back, the files the backend wrote or removed in the answer (files) with the place of the NeL data (storage) where a choice applies. "
	    "The answer (or the details of a refusal) has the notes of the save, as the Material panel lists them: what it kept as it was and why, what it could not keep in "
	    "step, where the NeL data moved. Refused with the reason when the model cannot be saved, when its file changed on disk since the load (then "
	    "doc.resolve_disk_change), for a .max file while another model loads in the background (save again when it has opened), and for a model while its export "
	    "reads it where it is (save again when it has ended). Privileged: it writes the model "
	    "files.",
	    documentArgs(), MethodPrivileged, [c](CCtrlCall &call) { methodSave(*c, call); });
	addMethod(ctrl, "doc.revert", "Loads a model again from disk as Revert does, dropping its edits and its undo history: in the background as an open (the probe child, then a thread of "
	                              "its own; the window stays alive and shows the last load read-only meanwhile), and answers when it is loaded again or failed (a failed reload leaves "
	                              "the model as one that failed to open), or after timeout_ms with the load still going; its material ids start again. Unsaved edits are dropped only with "
	                              "discard, else the call is refused; never a dialog. Privileged.",
	    documentArgs().boolean("discard", "Drop the unsaved edits of the scene; without it a scene with unsaved edits is refused.").integer("timeout_ms", "How long to wait for the load, 0 to 600000 ms (50000 by default).", 0, 600000), MethodPrivileged, [c](CCtrlCall &call) { methodRevert(*c, call, false); }, [c](CCtrlCall &call) { pollRevert(*c, call); });
	addMethod(ctrl, "doc.show_frame_0", "Shows the scene at frame 0 instead of the frame its .max file was saved at (on, the default), or at that frame again (on: false), as View > Show "
	                                    "Frame 0: the file is loaded again in the background, at that frame, and the call answers when it is loaded (at_frame_0) or failed, or after "
	                                    "timeout_ms with the load still going. Refused with the reason for a file saved at frame 0, a model that is no .max file, one that loads and one "
	                                    "with unsaved edits (save or revert them first: the load would drop them). app.state's scene.time says the frame shown. The scene exports run the "
	                                    "tools with --frame 0 while it is shown at frame 0.",
	    documentArgs().boolean("on", "Show frame 0 (true, the default) or the frame the file was saved at (false).").integer("timeout_ms", "How long to wait for the load, 0 to 600000 ms (50000 by default).", 0, 600000), 0, [c](CCtrlCall &call) { methodShowFrame0(*c, call); }, [c](CCtrlCall &call) { pollRevert(*c, call); });
	addMethod(ctrl, "doc.resolve_disk_change", "The answer to a model whose file changed on disk since it was loaded, as the notice above the view: reload (drop the edits, read the file again, as "
	                                           "doc.revert; its unsaved edits only with discard, else refused) or overwrite (write the edited model over the file; the answer says what it did "
	                                           "to the version on disk then, overwrite_consequence, as doc.check_disk said it before); never a dialog. Privileged: it "
	                                           "writes the model files or drops unsaved work.",
	    documentArgs().choice("action", "reload|overwrite", "What to do with the file that changed.", true).boolean("discard", "reload: drop the unsaved edits of the scene; without it a scene with unsaved edits is refused.").integer("timeout_ms", "reload: how long to wait for the load, 0 to 600000 ms (50000 by default).", 0, 600000), MethodPrivileged, [c](CCtrlCall &call) { methodResolveDisk(*c, call); }, [c](CCtrlCall &call) { pollRevert(*c, call); });
	addMethod(ctrl, "doc.check_disk",
	    "Looks again whether the file of a model changed on disk since it was loaded, as the window does when it gets the focus back; a change shows a notice above the "
	    "view (notices of app.state), and overwrite_consequence says what an overwrite would do to the version on disk now (overwrite_without_copy: it would be replaced without a "
	    "copy, which the notice says). writable_again: the file did not change, but it was read-only on disk when it was loaded and can be written now; the notice offers Reload "
	    "(doc.resolve_disk_change reload), which opens it for editing. read_only_on_disk: the file a save writes (the model, or its sidecar) is read-only on disk now, "
	    "which the notice readOnlyNotice says: a note while there is nothing to save, a warning while the scene has edits that cannot be saved.",
	    documentArgs(), 0, [c](CCtrlCall &call) { methodCheckDisk(*c, call); });
	addMethod(ctrl, "doc.undo",
	    "Undoes the last edits of the scene, as Edit > Undo; answers with the stack after, and whether the model has "
	    "unsaved edits.",
	    documentArgs().integer("steps", "How many steps, 1 to 1000 (1 by default).", 1, 1000), 0, [c](CCtrlCall &call) { methodUndoRedo(*c, call, true); });
	addMethod(ctrl, "doc.redo", "Redoes edits of a model, as Edit > Redo; answers with the stack after.",
	    documentArgs().integer("steps", "How many steps, 1 to 1000 (1 by default).", 1, 1000), 0, [c](CCtrlCall &call) { methodUndoRedo(*c, call, false); });
	addMethod(ctrl, "doc.undo_stack",
	    "The undo stack of a model: its commands with their text and whether they are done (the newest max_entries), the index, the clean index (the saved state), "
	    "and the texts of Edit > Undo and Redo.",
	    documentArgs().integer("max_entries", "The newest commands to list, 0 to 1000 (200 by default).", 0, 1000), MethodReadOnly | MethodWithDialog,
	    [c](CCtrlCall &call) {
		    IEditorDocument *document = callDocument(*c, call);
		    if (document)
			    call.reply(stackJson(*c, document, (uint)argInt(call, "max_entries", 200)));
	    });
	addMethod(ctrl, "doc.capabilities",
	    "What a model can do, each with the reason when it cannot: saving, renaming materials, editing sub-materials, adding materials, converting Standard materials, "
	    "choosing where the NeL data is kept (choose_storage: the backend's, a .max file holds its materials itself; storage says it per model, a glTF that is "
	    "not one of the .max converter can switch); whether it is read-only and why, its kind "
	    "and NeL metadata sidecar, the messages of its load, and the storage selector of the Material panel (shown, the place the next save writes to: file or "
	    "sidecar, whether it can switch and why not, its note: what a save moves, and the values of sidecar entries nobody edited that the next save of "
	    "the sidecar replaces, each with the value in the file and the value written; doc.storage switches it).",
	    documentArgs(), MethodReadOnly | MethodWithDialog, [c](CCtrlCall &call) { methodCapabilities(*c, call); });
	addMethod(ctrl, "doc.storage",
	    "Chooses where a glTF keeps the NeL data of its materials, as the storage selector of the Material panel: in the glTF file itself or in its sidecar. One undo "
	    "step; the next save moves the data (its notes say so). The default of the next glTF that holds none stays what the user chose in the panel. "
	    "Refused with the reason where the model cannot switch (not a glTF, a glTF of the .max converter, a material the sidecar cannot bind by "
	    "name, a file the editor cannot write); answers with the storage state of doc.capabilities.",
	    documentArgs().choice("place", "file|sidecar", "Where the NeL data goes.", true), 0, [c](CCtrlCall &call) { methodStorage(*c, call); });
}

} // namespace NLMTLCTRL
