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
#include <QElapsedTimer>
#include <QFileInfo>
#include <QUndoStack>

#include "ctrl/ctrl_method.h"
#include "ctrl/editor_ctrl.h"

#include "doc/document.h"
#include "doc/session.h"
#include "ui/main_window.h"
#include "ui/model_formats.h"
#include "ui/session_controller.h"

using NLMISC::CCtrlCall;
using NLMISC::CJsonValue;

namespace NLMTLCTRL {

CJsonValue messagesJson(const std::vector<NLMTLDOC::SProblem> &messages)
{
	CJsonValue list = CJsonValue::array();
	for (const NLMTLDOC::SProblem &problem : messages)
	{
		CJsonValue m = CJsonValue::object();
		m.set("severity", problem.Severity == NLMTLDOC::SeverityError ? "error" : (problem.Severity == NLMTLDOC::SeverityWarning ? "warning" : "info"));
		m.set("text", toJson(problem.Text));
		if (!problem.Remedy.isEmpty())
			m.set("remedy", toJson(problem.Remedy));
		if (problem.HasKey)
			m.set("key", keyName(problem.Key));
		if (!problem.File.isEmpty())
			m.set("file", toJson(problem.File));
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
CJsonValue stackJson(IEditorDocument *document, uint maxEntries)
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
	r.set("undo_text", toJson(stack->undoText()));
	r.set("redo_text", toJson(stack->redoText()));
	CJsonValue entries = CJsonValue::array();
	// the newest ones, as the stack grows from its start
	const int first = qMax(0, stack->count() - (int)maxEntries);
	for (int i = first; i < stack->count(); ++i)
	{
		CJsonValue e = CJsonValue::object();
		e.set("index", (sint32)(i + 1));
		e.set("text", toJson(stack->text(i)));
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
	bool Activate = true;
	int FailuresBefore = 0;
	qint64 TimeoutMs = 0;
	QElapsedTimer Timer;
	/// The document came, and since when it waits to be shown
	qint64 LoadedAt = -1;
};

void replyOpened(CEditorCtrl &ctrl, CCtrlCall &call, IEditorDocument *document, const SOpen &state)
{
	CJsonValue r = CJsonValue::object();
	r.set("path", toJson(relativeToGraphics(ctrl, document->path())));
	r.set("loaded", true);
	r.set("active", ctrl.controller() && ctrl.controller()->activeDocument() == document);
	r.set("materials", (uint32)document->materials()->topLevel().size());
	if (!document->loadSummary().isEmpty())
		r.set("summary", toJson(document->loadSummary()));
	if (NLMTLDOC::CDocument *doc = docOf(ctrl, document))
	{
		r.set("kind", doc->kind() == NLMTLDOC::DocumentMax ? "max" : "assimp");
		r.set("messages", messagesJson(doc->messages()));
		if (doc->readOnly())
			r.set("read_only", toJson(doc->readOnlyReason()));
	}
	r.set("waited_ms", (sint64)state.Timer.elapsed());
	call.reply(r);
}

void methodOpen(CEditorCtrl &ctrl, CCtrlCall &call)
{
	SOpen &state = callState<SOpen>(call);
	state.Timer.start();
	QString error;
	if (!graphicsPath(ctrl, argText(call, "path"), state.Path, error))
	{
		call.fail(toUtf8(error));
		return;
	}
	const QFileInfo info(state.Path);
	if (!info.isFile())
	{
		call.fail(toUtf8(QString("'%1' is not a file: project.list shows the models of a folder").arg(argText(call, "path"))));
		return;
	}
	if (!isModelFileName(info.fileName()))
	{
		call.fail(toUtf8(QString("'%1' is not a model file: the editor opens %2 files").arg(argText(call, "path"), modelFileExtensions().join(", "))));
		return;
	}
	state.Activate = argBool(call, "activate", true);
	state.TimeoutMs = argInt(call, "timeout_ms", 50000);
	state.FailuresBefore = ctrl.failureCount(state.Path);
	if (state.Activate)
	{
		// as a user selects it in Browse and Models
		if (!ctrl.window()->openPath(state.Path, error))
		{
			call.fail(toUtf8(error));
			return;
		}
	}
	else if (!ctrl.session()->document(state.Path))
	{
		ctrl.session()->open(state.Path);
	}
}

void pollOpen(CEditorCtrl &ctrl, CCtrlCall &call)
{
	SOpen &state = callState<SOpen>(call);
	IEditorDocument *document = ctrl.session()->document(state.Path);
	if (document)
	{
		const bool shown = ctrl.controller() && ctrl.controller()->activeDocument() == document;
		if (!state.Activate || shown)
		{
			replyOpened(ctrl, call, document, state);
			return;
		}
		// the window shows it as soon as it is adopted; another model selected meanwhile keeps it hidden
		if (state.LoadedAt < 0)
			state.LoadedAt = state.Timer.elapsed();
		if (state.Timer.elapsed() - state.LoadedAt > 500)
		{
			replyOpened(ctrl, call, document, state);
			return;
		}
		return;
	}
	if (ctrl.failureCount(state.Path) > state.FailuresBefore)
	{
		CJsonValue details = CJsonValue::object();
		details.set("path", toJson(relativeToGraphics(ctrl, state.Path)));
		if (NLMTLDOC::CDocument *doc = ctrl.documents()->document(state.Path))
			details.set("messages", messagesJson(doc->messages()));
		call.fail(toUtf8(QString("'%1' failed to open: %2").arg(relativeToGraphics(ctrl, state.Path), ctrl.failureReason(state.Path))), details);
		return;
	}
	if (state.Timer.elapsed() >= state.TimeoutMs)
	{
		QString stage;
		if (NLMTLDOC::CDocument *doc = ctrl.documents()->document(state.Path))
			stage = doc->loadStageText();
		call.fail(toUtf8(QString("'%1' did not finish loading within %2 ms%3; the load goes on: wait for its document_opened or document_failed event (ctrl.events with "
		                         "kinds and wait_ms), or call doc.open again with a longer timeout_ms")
		        .arg(relativeToGraphics(ctrl, state.Path))
		        .arg(state.TimeoutMs)
		        .arg(stage.isEmpty() ? QString() : " (" + stage + ")")));
	}
}

void methodClose(CEditorCtrl &ctrl, CCtrlCall &call)
{
	QString path;
	QString error;
	if (!graphicsPath(ctrl, argText(call, "path"), path, error))
	{
		call.fail(toUtf8(error));
		return;
	}
	if (ctrl.session()->isLoading(path))
	{
		call.fail(toUtf8(QString("'%1' is still loading: it can be closed once it opened or failed").arg(argText(call, "path"))));
		return;
	}
	IEditorDocument *document = ctrl.session()->document(path);
	if (!document)
	{
		call.fail(toUtf8(QString("'%1' is not open (doc.list lists the open models)").arg(argText(call, "path"))));
		return;
	}
	if (document->isDirty())
	{
		call.fail(toUtf8(QString("'%1' has unsaved edits: save them (doc.save), drop them (doc.revert) or undo them (doc.undo) first").arg(argText(call, "path"))));
		return;
	}
	ctrl.session()->close(path);
	call.reply(CJsonValue::object().set("closed", toJson(relativeToGraphics(ctrl, path))));
}

void methodActivate(CEditorCtrl &ctrl, CCtrlCall &call)
{
	QString path;
	QString error;
	if (!graphicsPath(ctrl, argText(call, "path"), path, error))
	{
		call.fail(toUtf8(error));
		return;
	}
	IEditorDocument *document = ctrl.session()->document(path);
	if (!document)
	{
		call.fail(toUtf8(QString("'%1' is not open: doc.open opens and shows it").arg(argText(call, "path"))));
		return;
	}
	// as a user selects it in Models
	if (!ctrl.window()->openPath(path, error))
	{
		call.fail(toUtf8(error));
		return;
	}
	const bool shown = ctrl.controller() && ctrl.controller()->activeDocument() == document;
	call.reply(CJsonValue::object().set("active", shown).set("path", toJson(relativeToGraphics(ctrl, path))));
}

/// Where the NeL data is kept, as the selector of the Material panel shows it
CJsonValue storageJson(IEditorDocument *document)
{
	const IEditorDocument::SStorageState storage = document->storageState();
	CJsonValue s = CJsonValue::object().set("shown", storage.Shown);
	if (storage.Shown)
	{
		s.set("place", storage.InFile ? "file" : "sidecar");
		s.set("can_switch", storage.Enabled);
		if (!storage.Enabled && !storage.Reason.isEmpty())
			s.set("reason", toJson(storage.Reason));
		if (!storage.Note.isEmpty())
			s.set("note", toJson(storage.Note));
	}
	return s;
}

/// What the last save said besides its result (IEditorDocument::saveNotes), one line each
CJsonValue saveNotesJson(IEditorDocument *document)
{
	CJsonValue notes = CJsonValue::array();
	for (const QString &line : document->saveNotes())
		notes.push(toJson(line));
	return notes;
}

CJsonValue savedJson(CEditorCtrl &ctrl, IEditorDocument *document, bool wasDirty)
{
	CJsonValue r = CJsonValue::object();
	r.set("path", toJson(relativeToGraphics(ctrl, document->path())));
	r.set("written", wasDirty);
	r.set("dirty", document->isDirty());
	r.set("notes", saveNotesJson(document));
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
		call.fail(toUtf8(QString("'%1' cannot be saved: %2").arg(relativeToGraphics(ctrl, document->path()), reason)));
		return;
	}
	const bool wasDirty = document->isDirty();
	QString error;
	bool ok = true;
	if (ctrl.controller() && document == ctrl.controller()->activeDocument())
	{
		ok = ctrl.controller()->saveActive(error);
	}
	else if (wasDirty)
	{
		ok = document->save(error);
		if (!ok)
			error = QString("%1 was not saved: %2").arg(QFileInfo(document->path()).fileName(), error);
	}
	if (!ok)
	{
		CJsonValue details = CJsonValue::object().set("changed_on_disk", document->isChangedOnDisk()).set("notes", saveNotesJson(document));
		if (document->isChangedOnDisk())
			error += " The file changed on disk since it was loaded: doc.resolve_disk_change reloads it or writes over it.";
		call.fail(toUtf8(error), details);
		return;
	}
	call.reply(savedJson(ctrl, document, wasDirty));
}

void methodSaveAll(CEditorCtrl &ctrl, CCtrlCall &call)
{
	QStringList dirty;
	for (IEditorDocument *document : ctrl.session()->documents())
	{
		if (document->isDirty())
			dirty << relativeToGraphics(ctrl, document->path());
	}
	QString error;
	if (!ctrl.controller()->saveAll(error))
	{
		call.fail(toUtf8(error), CJsonValue::object().set("dirty_before", toJson(dirty)));
		return;
	}
	call.reply(CJsonValue::object().set("written", toJson(dirty)));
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
	state.Path = document->path();
	state.WasDirty = document->isDirty();
	state.FailuresBefore = ctrl.failureCount(state.Path);
	state.TimeoutMs = argInt(call, "timeout_ms", 50000);
	QString error;
	const bool ok = (ctrl.controller() && document == ctrl.controller()->activeDocument()) ? ctrl.controller()->revertActive(error) : document->revert(error);
	if (!ok)
		call.fail(toUtf8(error));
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
			details.set("messages", messagesJson(doc->messages()));
		call.fail(toUtf8(QString("'%1' was not loaded again: %2").arg(relativeToGraphics(ctrl, state.Path), ctrl.failureReason(state.Path))), details);
		return;
	}
	IEditorDocument *document = ctrl.session()->document(state.Path);
	if (document && !ctrl.session()->isLoading(state.Path))
	{
		CJsonValue r = CJsonValue::object();
		r.set("path", toJson(relativeToGraphics(ctrl, document->path())));
		r.set("dropped_edits", state.WasDirty);
		// the material ids start again after a reload
		r.set("materials", (uint32)document->materials()->topLevel().size());
		r.set("waited_ms", (sint64)state.Timer.elapsed());
		call.reply(r);
		return;
	}
	if (state.Timer.elapsed() >= state.TimeoutMs)
		call.fail(toUtf8(QString("'%1' did not finish loading again within %2 ms; the load goes on: wait for its document_reloaded or document_failed event, "
		                         "or call doc.list to see its state")
		        .arg(relativeToGraphics(ctrl, state.Path))
		        .arg(state.TimeoutMs)));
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
	const bool ok = (ctrl.controller() && document == ctrl.controller()->activeDocument()) ? ctrl.controller()->overwriteActive(error) : document->overwrite(error);
	if (!ok)
	{
		call.fail(toUtf8(error));
		return;
	}
	call.reply(savedJson(ctrl, document, true));
}

void methodCheckDisk(CEditorCtrl &ctrl, CCtrlCall &call)
{
	IEditorDocument *document = callDocument(ctrl, call);
	if (!document)
		return;
	document->checkDisk();
	call.reply(CJsonValue::object()
	        .set("path", toJson(relativeToGraphics(ctrl, document->path())))
	        .set("changed_on_disk", document->isChangedOnDisk())
	        .set("writable_again", document->isWritableAgain()));
}

void methodUndoRedo(CEditorCtrl &ctrl, CCtrlCall &call, bool undo)
{
	IEditorDocument *document = callDocument(ctrl, call);
	if (!document)
		return;
	QUndoStack *stack = document->undoStack();
	const int steps = (int)argInt(call, "steps", 1);
	const bool shown = ctrl.controller() && document == ctrl.controller()->activeDocument();
	int done = 0;
	for (; done < steps; ++done)
	{
		if (shown)
		{
			// Edit > Undo and Edit > Redo of the window, as the toolbar and the shortcuts
			QAction *action = undo ? ctrl.window()->undoAction() : ctrl.window()->redoAction();
			if (!action->isEnabled())
				break;
			action->trigger();
		}
		else
		{
			if (undo ? !stack->canUndo() : !stack->canRedo())
				break;
			if (undo)
				stack->undo();
			else
				stack->redo();
		}
	}
	if (done == 0)
	{
		call.fail(undo ? "there is nothing to undo" : "there is nothing to redo", stackJson(document, 20));
		return;
	}
	CJsonValue r = stackJson(document, 20);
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
		r.set("save_unavailable", toJson(reason));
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
			r.set("read_only_reason", toJson(doc->readOnlyReason()));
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
				e.set("reason", toJson(*capability.Reason));
			list.set(capability.Name, e);
		}
		r.set("capabilities", list);
		r.set("messages", messagesJson(doc->messages()));
	}
	r.set("storage", storageJson(document));
	call.reply(r);
}

void methodStorage(CEditorCtrl &ctrl, CCtrlCall &call)
{
	IEditorDocument *document = callDocument(ctrl, call);
	if (!document)
		return;
	const bool inFile = argText(call, "place") == "file";
	QString error;
	// the shown model as its selector does (the choice is also the default of the next glTF); another one
	// by its own document
	const bool shown = ctrl.controller() && document == ctrl.controller()->activeDocument();
	const bool chosen = shown ? ctrl.controller()->chooseStorage(inFile, error) : document->setStorageInFile(inFile, error);
	if (!chosen)
	{
		call.fail(toUtf8(error.isEmpty() ? QString("the place of the NeL data was not changed") : error), CJsonValue::object().set("storage", storageJson(document)));
		return;
	}
	CJsonValue r = CJsonValue::object();
	r.set("path", toJson(relativeToGraphics(ctrl, document->path())));
	r.set("storage", storageJson(document));
	r.set("dirty", document->isDirty());
	call.reply(r);
}

} // namespace

CJsonValue documentsJson(CEditorCtrl &ctrl)
{
	CJsonValue list = CJsonValue::array();
	IEditorDocument *active = ctrl.controller() ? ctrl.controller()->activeDocument() : nullptr;
	for (NLMTLDOC::CDocument *doc : ctrl.documents()->documents())
	{
		CJsonValue d = CJsonValue::object();
		d.set("path", toJson(relativeToGraphics(ctrl, doc->path())));
		d.set("kind", doc->kind() == NLMTLDOC::DocumentMax ? "max" : "assimp");
		d.set("state", loadStateName(doc->loadState()));
		if (doc->isLoading())
			d.set("stage", toJson(doc->loadStageText()));
		IEditorDocument *document = ctrl.session()->document(doc->path());
		d.set("active", document != nullptr && document == active);
		d.set("dirty", doc->isDirty());
		if (doc->readOnly())
			d.set("read_only_reason", toJson(doc->readOnlyReason()));
		if (document)
		{
			d.set("changed_on_disk", document->isChangedOnDisk());
			d.set("materials", (uint32)document->materials()->topLevel().size());
		}
		if (!doc->sidecarPath().isEmpty())
			d.set("sidecar", toJson(relativeToGraphics(ctrl, doc->sidecarPath())));
		if (doc->loadState() == NLMTLDOC::LoadFailed)
			d.set("error", toJson(doc->lastMessage()));
		list.push(d);
	}
	return list;
}

void registerDocMethods(CEditorCtrl &ctrl)
{
	CEditorCtrl *c = &ctrl;
	addMethod(ctrl, "doc.list",
	    "The models open in the session: path, kind (max or assimp), state (probing in the child process, loading, loaded, failed with its error), the shown one, "
	    "unsaved edits, why it is read-only, whether its file changed on disk, the number of top level materials, its NeL metadata sidecar.",
	    CSchema(), MethodReadOnly | MethodWithDialog, [c](CCtrlCall &call) { call.reply(CJsonValue::object().set("documents", documentsJson(*c))); });
	addMethod(ctrl, "doc.open", "Opens a model as a user selects it in Browse and Models (activate false: in the background, without showing it), and answers when it is shown or failed, with "
	                            "the messages of its load, or after timeout_ms with the load still going (it is not cancelled; its document_opened or document_failed event follows). A model "
	                            "open already is shown at once.",
	    documentArgs().boolean("activate", "Show it in the window (true, the default), or only open it.").integer("timeout_ms", "How long to wait for the load, 0 to 600000 ms (50000 by default; give nel_mcp's wait_seconds more).", 0, 600000), 0, [c](CCtrlCall &call) { methodOpen(*c, call); }, [c](CCtrlCall &call) { pollOpen(*c, call); });
	addMethod(ctrl, "doc.close",
	    "Closes an open model that has no unsaved edits (it refuses one that has: save, revert or undo them first); the window shows no model if it was the shown one.",
	    documentArgs(), 0, [c](CCtrlCall &call) {
		    if (argText(call, "path").isEmpty())
			    call.fail("doc.close needs the path of the model");
		    else
			    methodClose(*c, call);
	    });
	addMethod(ctrl, "doc.activate", "Shows an open model in the window, as a user selects it in Models.", documentArgs(), 0, [c](CCtrlCall &call) {
		if (argText(call, "path").isEmpty())
			call.fail("doc.activate needs the path of the model");
		else
			methodActivate(*c, call);
	});
	addMethod(ctrl, "doc.save",
	    "Saves a model as Save does: a .max file in place (its .bak on the first save of the session), a generic model's NeL metadata sidecar beside it, a glTF's NeL "
	    "data in the glTF itself or in its sidecar as the storage selector has it (doc.capabilities storage; doc.storage changes it, one undo step); "
	    "written and read back, the files the backend wrote or removed in the answer (files) with the place of the NeL data (storage) where a choice applies. "
	    "The answer (or the details of a refusal) has the notes of the save, as the Material panel lists them: what it kept as it was and why, what it could not keep in "
	    "step, where the NeL data moved. Refused with the reason when the model cannot be saved, when its file changed on disk since the load (then "
	    "doc.resolve_disk_change), and for a .max file while another model loads in the background (save again when it has opened). Privileged: it writes the model "
	    "files.",
	    documentArgs(), MethodPrivileged, [c](CCtrlCall &call) { methodSave(*c, call); });
	addMethod(ctrl, "doc.save_all", "Saves every model with unsaved edits, as Save All does; the answer lists them. Privileged: it writes the model files.", CSchema(),
	    MethodPrivileged, [c](CCtrlCall &call) { methodSaveAll(*c, call); });
	addMethod(ctrl, "doc.revert", "Loads a model again from disk as Revert does, dropping its edits and its undo history: in the background as an open (the probe child, then a thread of "
	                              "its own; the window stays alive and shows the last load read-only meanwhile), and answers when it is loaded again or failed (a failed reload leaves "
	                              "the model as one that failed to open), or after timeout_ms with the load still going; its material ids start again. Privileged: unsaved work is lost.",
	    documentArgs().integer("timeout_ms", "How long to wait for the load, 0 to 600000 ms (50000 by default).", 0, 600000), MethodPrivileged, [c](CCtrlCall &call) { methodRevert(*c, call, false); }, [c](CCtrlCall &call) { pollRevert(*c, call); });
	addMethod(ctrl, "doc.resolve_disk_change", "The answer to a model whose file changed on disk since it was loaded, as the bar of the Material panel: reload (drop the edits, read the file again, as "
	                                           "doc.revert) or overwrite (write the edited model over the file). Privileged: it writes the model files or drops unsaved work.",
	    documentArgs().choice("action", "reload|overwrite", "What to do with the file that changed.", true).integer("timeout_ms", "reload: how long to wait for the load, 0 to 600000 ms (50000 by default).", 0, 600000), MethodPrivileged, [c](CCtrlCall &call) { methodResolveDisk(*c, call); }, [c](CCtrlCall &call) { pollRevert(*c, call); });
	addMethod(ctrl, "doc.check_disk",
	    "Looks again whether the file of a model changed on disk since it was loaded, as the window does when it gets the focus back; a change shows the bar of the Material "
	    "panel. writable_again: the file did not change, but it was read-only on disk when it was loaded and can be written now; the bar offers Reload "
	    "(doc.resolve_disk_change reload), which opens it for editing.",
	    documentArgs(), 0, [c](CCtrlCall &call) { methodCheckDisk(*c, call); });
	addMethod(ctrl, "doc.undo",
	    "Undoes the last edits of a model, as Edit > Undo (the shown model) or its own stack (another one); answers with the stack after, and whether the model has "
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
			    call.reply(stackJson(document, (uint)argInt(call, "max_entries", 200)));
	    });
	addMethod(ctrl, "doc.capabilities",
	    "What a model can do, each with the reason when it cannot: saving, renaming materials, editing sub-materials, adding materials, converting Standard materials, "
	    "choosing where the NeL data is kept (choose_storage: the backend's, a .max file holds its materials itself; storage says it per model, a glTF that is "
	    "not one of the .max converter can switch); whether it is read-only and why, its kind "
	    "and NeL metadata sidecar, the messages of its load, and the storage selector of the Material panel (shown, the place the next save writes to: file or "
	    "sidecar, whether it can switch and why not, its note; doc.storage switches it).",
	    documentArgs(), MethodReadOnly | MethodWithDialog, [c](CCtrlCall &call) { methodCapabilities(*c, call); });
	addMethod(ctrl, "doc.storage",
	    "Chooses where a glTF keeps the NeL data of its materials, as the storage selector of the Material panel: in the glTF file itself or in its sidecar. One undo "
	    "step; the next save moves the data (its notes say so). For the shown model the choice is also the default of the next glTF that holds none, as the "
	    "selector's. Refused with the reason where the model cannot switch (not a glTF, a glTF of the .max converter, a material the sidecar cannot bind by "
	    "name, a file the editor cannot write); answers with the storage state of doc.capabilities.",
	    documentArgs().choice("place", "file|sidecar", "Where the NeL data goes.", true), 0, [c](CCtrlCall &call) { methodStorage(*c, call); });
}

} // namespace NLMTLCTRL
