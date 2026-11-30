/**
 * \file ctrl_project.cpp
 * \brief The project methods of the control endpoint: the folders and models of the graphics
 * folder, a search by name, the texture folders, and the folder of Browse.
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
#include <QRegularExpression>

#include "ctrl/ctrl_method.h"
#include "ctrl/editor_ctrl.h"

#include "doc/document.h"
#include "doc/session.h"
#include "project.h"
#include "ui/folder_tree_model.h"
#include "ui/main_window.h"
#include "ui/model_formats.h"
#include "ui/model_list_model.h"
#include "ui/session_controller.h"

#include <algorithm>
#include <deque>

using NLMISC::CCtrlCall;
using NLMISC::CJsonValue;

namespace NLMTLCTRL {

namespace {

/// What the session and the Models panel say of a model file
CJsonValue modelJson(CEditorCtrl &ctrl, const QString &path)
{
	CJsonValue m = CJsonValue::object();
	m.set("name", toJson(QFileInfo(path).fileName()));
	m.set("path", toJson(relativeToGraphics(ctrl, path)));
	QString state = "closed";
	QString detail;
	if (NLMTLDOC::CDocument *doc = ctrl.documents()->document(path))
	{
		switch (doc->loadState())
		{
		case NLMTLDOC::LoadProbing: state = "probing"; break;
		case NLMTLDOC::LoadLoading: state = "loading"; break;
		case NLMTLDOC::LoadFailed:
			state = "failed";
			detail = doc->lastMessage();
			break;
		case NLMTLDOC::LoadLoaded: state = doc->isDirty() ? "dirty" : "open"; break;
		default: break;
		}
	}
	else if (ctrl.window()->modelList()->fileState(path) == ModelFailed)
	{
		state = "failed";
		detail = ctrl.window()->modelList()->fileDetail(path);
	}
	m.set("state", toJson(state));
	if (!detail.isEmpty())
		m.set("detail", toJson(detail));
	IEditorDocument *active = ctrl.controller() ? ctrl.controller()->activeDocument() : nullptr;
	if (active && CProject::normalisePath(active->path()).compare(CProject::normalisePath(path), Qt::CaseInsensitive) == 0)
		m.set("shown", true);
	return m;
}

/// The models of a folder, as Models lists them
QStringList modelFiles(const QString &folder)
{
	QStringList names = QDir(folder).entryList(QDir::Files | QDir::Hidden);
	names.erase(std::remove_if(names.begin(), names.end(), [](const QString &name) { return name.startsWith('.') || !isModelFileName(name); }), names.end());
	std::sort(names.begin(), names.end(), CFolderTreeModel::lessName);
	return names;
}

bool callFolder(CEditorCtrl &ctrl, CCtrlCall &call, QString &folder)
{
	const QString given = argText(call, "folder");
	if (given.isEmpty())
	{
		if (!ctrl.window()->project().canBrowse())
		{
			call.fail(toUtf8("the editor has no graphics folder: " + ctrl.window()->project().problem()));
			return false;
		}
		folder = ctrl.window()->project().graphics();
		return true;
	}
	QString error;
	if (!graphicsPath(ctrl, given, folder, error))
	{
		call.fail(toUtf8(error));
		return false;
	}
	if (!QFileInfo(folder).isDir())
	{
		call.fail(toUtf8(QString("'%1' is not a folder of the graphics folder").arg(given)));
		return false;
	}
	if (QFileInfo(folder).fileName().startsWith('.') && folder != ctrl.window()->project().graphics())
	{
		call.fail(toUtf8(QString("'%1' starts with a dot: Browse leaves such folders out").arg(given)));
		return false;
	}
	return true;
}

void methodInfo(CEditorCtrl &ctrl, CCtrlCall &call)
{
	const CProject &project = ctrl.window()->project();
	CJsonValue r = CJsonValue::object();
	r.set("root", toJson(project.root()));
	r.set("graphics", toJson(project.graphics()));
	r.set("search_start", toJson(project.searchStart()));
	if (!project.canBrowse())
		r.set("problem", toJson(project.problem()));
	r.set("texture_folders", toJson(ctrl.documents()->textureFolders()));
	r.set("texture_folder_errors", toJson(ctrl.documents()->textureFolderErrors()));
	call.reply(r);
}

void methodList(CEditorCtrl &ctrl, CCtrlCall &call)
{
	QString folder;
	if (!callFolder(ctrl, call, folder))
		return;
	CJsonValue r = CJsonValue::object();
	r.set("folder", toJson(relativeToGraphics(ctrl, folder)));
	CJsonValue folders = CJsonValue::array();
	for (const QString &name : CFolderTreeModel::subfolders(folder))
		folders.push(toJson(name));
	r.set("folders", folders);
	const uint max = (uint)argInt(call, "max", 1000);
	const QStringList names = modelFiles(folder);
	CJsonValue models = CJsonValue::array();
	for (int i = 0; i < names.size() && (uint)i < max; ++i)
		models.push(modelJson(ctrl, folder + "/" + names[i]));
	r.set("models", models);
	r.set("model_count", (sint32)names.size());
	r.set("truncated", (uint)names.size() > max);
	r.set("shown_in_browse", CProject::normalisePath(ctrl.window()->currentFolder()).compare(folder, Qt::CaseInsensitive) == 0);
	call.reply(r);
}

/// A search walks the folders a slice at a time, so the window stays alive meanwhile
struct SSearch
{
	QRegularExpression Pattern;
	std::deque<QString> Folders;
	QStringList Found;
	uint Max = 200;
	uint Searched = 0;
	qint64 TimeoutMs = 0;
	QElapsedTimer Timer;
};

bool searchSlice(CEditorCtrl &ctrl, CCtrlCall &call)
{
	SSearch &search = callState<SSearch>(call);
	QElapsedTimer slice;
	slice.start();
	while (!search.Folders.empty() && slice.elapsed() < 15)
	{
		const QString folder = search.Folders.front();
		search.Folders.pop_front();
		++search.Searched;
		for (const QString &name : modelFiles(folder))
		{
			if (!search.Pattern.match(name).hasMatch())
				continue;
			if ((uint)search.Found.size() >= search.Max)
				break;
			search.Found << folder + "/" + name;
		}
		for (const QString &name : CFolderTreeModel::subfolders(folder))
			search.Folders.push_back(folder + "/" + name);
		if ((uint)search.Found.size() >= search.Max)
			break;
	}
	const bool full = (uint)search.Found.size() >= search.Max;
	const bool timedOut = search.Timer.elapsed() >= search.TimeoutMs;
	if (!search.Folders.empty() && !full && !timedOut)
		return false;
	CJsonValue r = CJsonValue::object();
	CJsonValue models = CJsonValue::array();
	for (const QString &path : search.Found)
		models.push(modelJson(ctrl, path));
	r.set("models", models);
	r.set("folders_searched", search.Searched);
	r.set("complete", search.Folders.empty() && !full);
	if (full && !search.Folders.empty())
		r.set("truncated", "max models found before the search ended: narrow the pattern or the folder");
	else if (timedOut && !search.Folders.empty())
		r.set("truncated", toUtf8(QString("the search took more than %1 ms: %2 folders are left; narrow the folder or give more time").arg(search.TimeoutMs).arg(search.Folders.size())));
	r.set("waited_ms", (sint64)search.Timer.elapsed());
	call.reply(r);
	return true;
}

void methodSearch(CEditorCtrl &ctrl, CCtrlCall &call)
{
	QString folder;
	if (!callFolder(ctrl, call, folder))
		return;
	SSearch &search = callState<SSearch>(call);
	search.Timer.start();
	const QString pattern = argText(call, "pattern");
	// a pattern without wildcards matches as a part of the name
	const QString wildcard = pattern.contains('*') || pattern.contains('?') ? pattern : "*" + pattern + "*";
	// the whole name, in Qt 5 and 6 alike
	search.Pattern = QRegularExpression(QRegularExpression::wildcardToRegularExpression(wildcard), QRegularExpression::CaseInsensitiveOption);
	if (!search.Pattern.isValid())
	{
		call.fail(toUtf8(QString("the pattern '%1' cannot be read: %2").arg(pattern, search.Pattern.errorString())));
		return;
	}
	search.Max = (uint)argInt(call, "max", 200);
	search.TimeoutMs = argInt(call, "timeout_ms", 20000);
	search.Folders.push_back(folder);
	searchSlice(ctrl, call);
}

void methodTextureFolders(CEditorCtrl &ctrl, CCtrlCall &call)
{
	QString model;
	const QString given = argText(call, "path");
	if (!given.isEmpty())
	{
		QString error;
		if (!graphicsPath(ctrl, given, model, error))
		{
			call.fail(toUtf8(error));
			return;
		}
	}
	else if (ctrl.controller() && ctrl.controller()->activeDocument())
	{
		model = ctrl.controller()->activeDocument()->path();
	}
	CJsonValue r = CJsonValue::object();
	CJsonValue folders = CJsonValue::array();
	QStringList groups;
	for (const NLMTLUI::STextureFolder &folder : ctrl.session()->textureFolders(model))
	{
		CJsonValue f = CJsonValue::object();
		f.set("display", toJson(folder.DisplayPath));
		f.set("path", toJson(relativeToGraphics(ctrl, folder.AbsolutePath)));
		f.set("exists", QFileInfo(folder.AbsolutePath).isDir());
		f.set("group", toJson(folder.Group));
		if (folder.ModelProject)
			f.set("model_project", true);
		f.set("marks", toJson(folder.Marks));
		if (folder.Missing)
			f.set("missing", true);
		f.set("where", toJson(folder.ToolTip));
		folders.push(f);
		if (!folder.Group.isEmpty() && !groups.contains(folder.Group))
			groups << folder.Group;
	}
	r.set("model", model.isEmpty() ? CJsonValue() : toJson(relativeToGraphics(ctrl, model)));
	r.set("groups", toJson(groups));
	r.set("folders", folders);
	r.set("browse_base", toJson(relativeToGraphics(ctrl, ctrl.session()->textureBrowseBase())));
	r.set("errors", toJson(ctrl.documents()->textureFolderErrors()));
	// the build workspace the groups come from, and what the dialog says about it
	const NLMTLDOC::SWorkspace &workspace = ctrl.documents()->workspaceFolders().workspace();
	CJsonValue w = CJsonValue::object();
	w.set("folder", toJson(workspace.Folder));
	w.set("exists", workspace.Exists);
	w.set("projects", (sint32)workspace.Projects.size());
	CJsonValue counts = CJsonValue::object();
	for (int i = 0; i < NLMTLDOC::WorkspaceListCount; ++i)
		counts.set(NLMTLDOC::workspaceListName((NLMTLDOC::TWorkspaceList)i), (sint32)workspace.count((NLMTLDOC::TWorkspaceList)i));
	w.set("folders_per_list", counts);
	w.set("read_ms", (sint64)workspace.ReadMs);
	r.set("workspace", w);
	const IDocumentSession::STextureFolderNotes notes = ctrl.session()->textureFolderNotes();
	r.set("messages", toJson(notes.Messages));
	r.set("not_understood", toJson(notes.Details));
	call.reply(r);
}

void methodBrowse(CEditorCtrl &ctrl, CCtrlCall &call)
{
	QString folder;
	if (!callFolder(ctrl, call, folder))
		return;
	// as a user selects it in Browse: Models lists it
	if (!ctrl.window()->selectFolder(folder))
	{
		call.fail(toUtf8(QString("'%1' is not shown in Browse").arg(argText(call, "folder"))));
		return;
	}
	call.reply(CJsonValue::object().set("folder", toJson(relativeToGraphics(ctrl, ctrl.window()->currentFolder()))).set("models", (sint32)ctrl.window()->modelList()->rowCount()));
}

} // namespace

void registerProjectMethods(CEditorCtrl &ctrl)
{
	CEditorCtrl *c = &ctrl;
	addMethod(ctrl, "project.info",
	    "The project: its root (the folder with .nel), the graphics folder, where the search for the root started, or why there is none; the texture folders of "
	    "graphics/nel.cfg in use and the ones left out with the reason.",
	    CSchema(), MethodReadOnly | MethodWithDialog, [c](CCtrlCall &call) { methodInfo(*c, call); });
	addMethod(ctrl, "project.list",
	    "A folder of the graphics folder as Browse and Models show it: its folders, and its model files with their state (closed, probing, loading, open, dirty, failed "
	    "with the reason, shown).",
	    CSchema()
	        .str("folder", "The folder, relative to the graphics folder (the graphics folder by default).", false, 1024)
	        .integer("max", "The most models listed, 1 to 10000 (1000 by default).", 1, 10000),
	    MethodReadOnly | MethodWithDialog, [c](CCtrlCall &call) { methodList(*c, call); });
	addMethod(ctrl, "project.search", "Searches the model files of the graphics folder (or of one of its folders) by name: a pattern with * and ? (any case), or a part of the name. Folders whose "
	                                  "name starts with a dot are left out, as in Browse. The walk runs in slices, so the window stays alive; it answers when it is done, has max models, or after "
	                                  "timeout_ms, and says so.",
	    CSchema().str("pattern", "The pattern of the file name (wood*.max), or a part of it (armor).", true, 256).str("folder", "Where to search, relative to the graphics folder (the whole graphics folder by default).", false, 1024).integer("max", "The most models found, 1 to 1000 (200 by default).", 1, 1000).integer("timeout_ms", "How long the walk may take, 100 to 300000 ms (20000 by default).", 100, 300000), MethodReadOnly | MethodWithDialog, [c](CCtrlCall &call) { methodSearch(*c, call); }, [c](CCtrlCall &call) { searchSlice(*c, call); });
	addMethod(ctrl, "project.texture_folders",
	    "The folders the Select Texture dialog offers for a model (the shown one by default), in its groups: the texture folders of the projects of the build "
	    "workspace (<root>/leveldesign/workspace, the lists of each directories.py; the projects that export the model first, model_project), each with the marks of "
	    "its lists (map, uncompressed, panoply, water) and missing when it is not on disk; the texture search paths of nel.cfg no project names; the folder of the "
	    "model. Also the folder its free browse entry starts in, the workspace read, and what the dialog says about it (messages; not_understood: each entry of "
	    "the workspace the reader does not understand, with its file, line and reason).",
	    documentArgs(), MethodReadOnly | MethodWithDialog, [c](CCtrlCall &call) { methodTextureFolders(*c, call); });
	addMethod(ctrl, "project.browse", "Selects a folder in Browse, as a user clicks it: Models lists its models.",
	    CSchema().str("folder", "The folder, relative to the graphics folder.", true, 1024), 0, [c](CCtrlCall &call) { methodBrowse(*c, call); });
}

} // namespace NLMTLCTRL
