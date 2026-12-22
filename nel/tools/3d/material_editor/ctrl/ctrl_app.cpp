/**
 * \file ctrl_app.cpp
 * \brief The app methods of the control endpoint: what the editor is, its state, its settings, the
 * size of its window, and quitting.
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
#include <QApplication>
#include <QDir>
#include <QGuiApplication>
#include <QSettings>
#include <QStatusBar>
#include <QTabBar>

#include "ctrl/ctrl_method.h"
#include "ctrl/editor_ctrl.h"

#include "doc/document.h"
#include "doc/session.h"
#include "editor_app.h"
#include "editor_settings.h"
#include "project.h"
#include "theme.h"
#include "ui/main_window.h"
#include "ui/messages_panel.h"
#include "ui/notice_bar.h"
#include "ui/session_controller.h"
#include "viewport/scene_binding.h"
#include "viewport/viewport_widget.h"

#include <nel/misc/ctrl_endpoint.h>

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

using NLMISC::CCtrlCall;
using NLMISC::CJsonValue;

namespace NLMTLCTRL {

namespace {

CJsonValue colourJson(const NLMISC::CRGBA &colour)
{
	CJsonValue rgb = CJsonValue::array();
	rgb.push(CJsonValue((uint32)colour.R));
	rgb.push(CJsonValue((uint32)colour.G));
	rgb.push(CJsonValue((uint32)colour.B));
	return rgb;
}

const char *themeName(TTheme theme)
{
	switch (theme)
	{
	case ThemeLight: return "light";
	case ThemeDark: return "dark";
	default: return "system";
	}
}

CJsonValue viewJson(CEditorCtrl &ctrl)
{
	CViewportWidget *viewport = ctrl.window()->viewport();
	CJsonValue view = CJsonValue::object();
	view.set("ready", viewport->isReady());
	view.set("driver", viewportDriverName(viewport->driverChoice()));
	view.set("hidden_window", viewport->drawsIntoHiddenWindow());
	if (!viewport->problem().isEmpty())
		view.set("problem", windowJson(ctrl, viewport->problem()));
	view.set("width", (uint32)viewport->core().width());
	view.set("height", (uint32)viewport->core().height());
	view.set("frame", (uint64)ctrl.frame());
	return view;
}

/// A path of the settings as the endpoint gives it: as it is while its content is trusted; otherwise one of the graphics
/// folder of the project in use only, relative to it (null otherwise)
CJsonValue settingsPath(CEditorCtrl &ctrl, const QString &path)
{
	if (ctrl.isContentTrusted())
		return toJson(path);
	const CProject &project = ctrl.window()->project();
	if (path.isEmpty() || !project.isValid() || !project.containsPath(path))
		return CJsonValue();
	return toJson(project.relativePath(path));
}

void methodInfo(CEditorCtrl &ctrl, CCtrlCall &call)
{
	CJsonValue r = CJsonValue::object();
	r.set("program", "nl_material_editor");
#ifdef NL_VERSION
	r.set("version", NL_VERSION);
#endif
#ifdef REVISION
	r.set("build", REVISION);
#endif
#ifdef BUILD_DATE
	r.set("build_date", BUILD_DATE);
#endif
	r.set("qt", qVersion());
	r.set("platform", toJson(QGuiApplication::platformName()));
	// the files of the machine outside the project: while the content is trusted (a session that untrusted content steers
	// would carry them elsewhere)
	if (ctrl.isContentTrusted())
		r.set("executable", toJson(QDir::toNativeSeparators(QCoreApplication::applicationFilePath())));
	r.set("endpoint", toJson(ctrl.options().Name));
	r.set("trusted", ctrl.isContentTrusted());
	r.set("offscreen", ctrl.options().Offscreen);
	if (ctrl.isContentTrusted() && !ctrl.options().LogPath.isEmpty())
		r.set("log", toJson(QDir::toNativeSeparators(ctrl.options().LogPath)));
	r.set("view", viewJson(ctrl));
	call.reply(r);
}

void methodState(CEditorCtrl &ctrl, CCtrlCall &call)
{
	CMainWindow *window = ctrl.window();
	const CProject &project = window->project();
	CJsonValue r = CJsonValue::object();
	CJsonValue p = CJsonValue();
	if (project.isValid())
	{
		p = CJsonValue::object();
		p.set("root", toJson(project.root()));
		p.set("graphics", toJson(project.graphics()));
		p.set("stated", ctrl.app()->statedProject().isStated());
	}
	r.set("project", p);
	// the project follows the file opened, unless the command line states it
	r.set("project_follows_opened_file", !ctrl.app()->statedProject().isStated());
	if (ctrl.app()->statedProject().isStated() && !ctrl.app()->statedProject().isValid())
		r.set("project_problem", windowJson(ctrl, ctrl.app()->statedProject().problem()));

	// one scene at a time
	r.set("scene", sceneJson(ctrl));
	// the page of the panel at the right (ui.page)
	if (ctrl.window())
		r.set("page", ctrl.window()->editPage() == CMainWindow::PageNode ? "node" : "material");
	CSessionController *controller = ctrl.controller();
	IEditorDocument *active = controller ? controller->activeDocument() : nullptr;
	r.set("active", active ? toJson(relativeToGraphics(ctrl, active->path())) : CJsonValue());
	CJsonValue selection = CJsonValue();
	SMaterialEntry entry;
	if (active && controller->editedMaterial() != 0 && active->materials()->entry(controller->editedMaterial(), entry))
	{
		selection = CJsonValue::object();
		selection.set("material", (uint64)entry.Id);
		selection.set("name", toJson(entry.Name));
		selection.set("kind", toJson(SMaterialEntry::kindName(entry.Kind)));
		if (entry.Parent != 0)
		{
			selection.set("parent", (uint64)entry.Parent);
			selection.set("slot", (sint32)(entry.ParentSlot + 1));
		}
	}
	r.set("selection", selection);
	if (IEditorScene *scene = controller ? controller->activeScene() : nullptr)
	{
		CJsonValue nodes = CJsonValue::array();
		for (quint32 id : scene->selectedNodes())
			nodes.push(CJsonValue((uint32)id));
		r.set("selected_nodes", nodes);
		r.set("current_material", (uint64)scene->currentMaterial());
	}
	QStringList loading;
	QStringList dirty;
	for (NLMTLDOC::CDocument *document : ctrl.documents()->documents())
	{
		if (document->isLoading())
			loading << relativeToGraphics(ctrl, document->path());
		if (document->isDirty())
			dirty << relativeToGraphics(ctrl, document->path());
	}
	r.set("loading", toJson(loading));
	r.set("busy", !loading.isEmpty());
	r.set("dirty", toJson(dirty));
	// the texts of the window, as every text of it an answer gives (windowText)
	r.set("error", windowJson(ctrl, window->errorText()));
	// the errors it was shown over, not dismissed yet: each comes back as the one above it is dismissed
	r.set("earlier_errors", windowJson(ctrl, window->pendingErrors().mid(1)));
	// the message of the status bar that waits, whatever its level
	TProblemLevel level;
	const QString message = window->messageText(&level);
	if (!message.isEmpty())
		r.set("message", CJsonValue::object().set("level", level == ProblemError ? "error" : (level == ProblemWarning ? "warning" : "note")).set("text", windowJson(ctrl, message)));
	// what stands above the view: what is the matter with the whole file, and the buttons that answer it (by their names in ui.tree)
	CJsonValue notices = CJsonValue::array();
	for (const SFileNotice &notice : window->fileNotices()->notices())
	{
		CJsonValue actions = CJsonValue::array();
		for (const SFileNotice::SAction &action : notice.Actions)
			actions.push(CJsonValue::object().set("name", toJson(action.Id)).set("text", toJson(action.Text)).set("enabled", action.Enabled));
		notices.push(CJsonValue::object()
		        .set("name", toJson(notice.Id))
		        .set("level", notice.Level == ProblemError ? "error" : (notice.Level == ProblemWarning ? "warning" : "note"))
		        .set("text", windowJson(ctrl, notice.Text))
		        .set("detail", windowJson(ctrl, notice.ToolTip))
		        .set("actions", actions));
	}
	r.set("notices", notices);
	r.set("status", windowJson(ctrl, window->statusBar()->currentMessage()));
	r.set("title", windowJson(ctrl, window->windowTitle()));
	QWidget *modal = CEditorCtrl::modalDialog();
	r.set("dialog", modal ? windowJson(ctrl, CEditorCtrl::describe(modal)) : CJsonValue());
	r.set("view", viewJson(ctrl));
	// the export or Save As glTF that runs or ran last (doc.export_state)
	r.set("export", exportStateJson(ctrl));
	// the counts of the Messages tab (app.messages has its lines)
	r.set("messages", messagesTabJson(ctrl, 0));
	r.set("quitting", ctrl.isQuitting());
	call.reply(r);
}

void methodSettings(CEditorCtrl &ctrl, CCtrlCall &call)
{
	CEditorSettings *settings = ctrl.settings();
	CJsonValue r = CJsonValue::object();
	if (ctrl.isContentTrusted())
		r.set("store", toJson(QDir::toNativeSeparators(settings->store()->fileName())));
	r.set("driver", viewportDriverName(settings->driver()));
	r.set("driver_of_this_run", viewportDriverName(ctrl.window()->viewport()->driverChoice()));
	r.set("theme", themeName(settings->theme()));
	r.set("highlight_selection", settings->highlightSelection());
	// what moves by itself while the animation plays (View > While Playing)
	CJsonValue whilePlaying = CJsonValue::object();
	for (const SPlayedKind &row : CSceneBinding::playedKindTable())
		whilePlaying.set(row.Name, settings->whilePlaying(QString::fromUtf8(row.Name)));
	r.set("while_playing", whilePlaying);
	const SViewportOptions options = settings->viewportOptions();
	CJsonValue view = CJsonValue::object();
	view.set("background", colourJson(options.Background));
	// the lighting the settings keep: the built-in lights, the ambient, the per-model limit, the
	// Lightmaps switch and the settings of its calculation
	const SLighting lighting = settings->lighting();
	CJsonValue kept = CJsonValue::object();
	kept.set("ambient", colourJson(lighting.Ambient));
	kept.set("lights_per_model", (uint32)lighting.LightsPerModel);
	kept.set("lightmaps", lighting.Lightmaps);
	kept.set("lightmap_settings", lightmapSettingsName(lighting.LightmapSettings));
	CJsonValue lights = CJsonValue::array();
	for (const SLight &light : lighting.Lights)
	{
		CJsonValue l = CJsonValue::object();
		l.set("id", light.Id);
		l.set("enabled", light.Enabled);
		l.set("ambient", colourJson(light.Ambient));
		l.set("diffuse", colourJson(light.Diffuse));
		l.set("specular", colourJson(light.Specular));
		l.set("azimuth", (double)light.Azimuth);
		l.set("elevation", (double)light.Elevation);
		l.set("distance", (double)light.Distance);
		if (light.AtCamera)
		{
			CJsonValue attenuation = CJsonValue::array();
			attenuation.push(CJsonValue((double)light.AttenuationBegin));
			attenuation.push(CJsonValue((double)light.AttenuationEnd));
			l.set("attenuation", attenuation);
		}
		lights.push(l);
	}
	kept.set("lights", lights);
	view.set("lighting", kept);
	r.set("view", view);
	// the files and folders: while the content is untrusted, those of the project in use alone
	CJsonValue recent = CJsonValue::array();
	for (const QString &file : settings->recentFiles())
	{
		const CJsonValue shown = settingsPath(ctrl, file);
		if (!shown.isNull())
			recent.push(shown);
	}
	r.set("recent_files", recent);
	r.set("open_folder", settingsPath(ctrl, settings->openFolder()));
	r.set("open_dialog_folder", settingsPath(ctrl, ctrl.window()->openDialogFolder()));
	r.set("texture_dialog_folder", settingsPath(ctrl, settings->textureDialogFolder()));
	r.set("texture_dialog_split_channels", settings->textureDialogSplitChannels());
	call.reply(r);
}

/// Answers once the window had a turn of the event loop to lay itself out at its new size
struct SResize
{
	bool Asked = false;
};

void methodWindowSize(CEditorCtrl &ctrl, CCtrlCall &call)
{
	CMainWindow *window = ctrl.window();
	if (window->isMaximized() || window->isFullScreen())
	{
		call.fail("the window is maximised or full screen: its size is the screen's");
		return;
	}
	window->resize((int)argInt(call, "width", window->width()), (int)argInt(call, "height", window->height()));
	callState<SResize>(call).Asked = true;
}

void pollWindowSize(CEditorCtrl &ctrl, CCtrlCall &call)
{
	CMainWindow *window = ctrl.window();
	CJsonValue r = CJsonValue::object();
	r.set("width", (sint32)window->width());
	r.set("height", (sint32)window->height());
	r.set("device_pixel_ratio", window->devicePixelRatioF());
	r.set("view", viewJson(ctrl));
	call.reply(r);
}

void methodQuit(CEditorCtrl &ctrl, CCtrlCall &call, bool discard)
{
	const QStringList dirty = ctrl.controller() ? ctrl.controller()->dirtyFiles() : QStringList();
	if (!dirty.isEmpty() && !discard)
	{
		failCall(ctrl, call, QString("%1 %2 unsaved edits: save them (doc.save), drop them (doc.revert), or quit with app.quit_discarding").arg(dirty.join(", "), dirty.size() == 1 ? "has" : "have"),
		    CJsonValue::object().set("unsaved", toJson(dirty)));
		return;
	}
	const QString who = fromUtf8(NLMISC::toString("connection %u", ctrl.endpoint()->getCallingConnection()));
	ctrl.requestQuit(QString("%1 was called by %2").arg(fromUtf8(call.getMethod()), who), discard);
	CJsonValue r = CJsonValue::object();
	r.set("quitting", true);
	r.set("discarded", toJson(discard ? dirty : QStringList()));
	call.reply(r);
}

} // namespace

CJsonValue messagesTabJson(CEditorCtrl &ctrl, int max)
{
	CMainWindow *window = ctrl.window();
	CMessagesPanel *panel = window->messagesPanel();
	CJsonValue r = CJsonValue::object();
	r.set("scene", panel->scene().isEmpty() ? CJsonValue() : windowJson(ctrl, panel->scene()));
	r.set("errors", (sint32)panel->count(ProblemError));
	r.set("warnings", (sint32)panel->count(ProblemWarning));
	r.set("notes", (sint32)panel->count(ProblemInformation));
	r.set("open", window->isBottomPanelShown() && window->bottomTabs()->currentIndex() == CMainWindow::BottomMessages);
	if (max <= 0)
		return r;
	CJsonValue list = CJsonValue::array();
	const QVector<SLoadMessage> &messages = panel->messages();
	for (int i = 0; i < messages.size() && i < max; ++i)
	{
		const SLoadMessage &message = messages[i];
		CJsonValue m = CJsonValue::object();
		m.set("level", message.Level == ProblemError ? "error" : (message.Level == ProblemWarning ? "warning" : "note"));
		m.set("about", windowJson(ctrl, message.subject()));
		m.set("text", windowJson(ctrl, message.Text));
		if (!message.Detail.isEmpty())
			m.set("detail", windowJson(ctrl, message.Detail));
		if (!message.Node.isEmpty())
			m.set("node", windowJson(ctrl, message.Node));
		if (message.Material != 0)
			m.set("material", (uint64)message.Material);
		list.push(m);
	}
	r.set("messages", list);
	if (messages.size() > max)
		r.set("truncated", true);
	return r;
}

void registerAppMethods(CEditorCtrl &ctrl)
{
	CEditorCtrl *c = &ctrl;
	addMethod(ctrl, "app.info",
	    "What runs: the program, its version and build, Qt and its platform, the name of the endpoint, whether its content is trusted (--ctrl-trusted), whether it runs without a "
	    "screen (--offscreen), the executable and the log file (while the content is trusted), and the 3D view (driver, ready or why not, size in pixels).",
	    CSchema(), MethodReadOnly | MethodWithDialog, [c](CCtrlCall &call) { methodInfo(*c, call); });
	addMethod(ctrl, "app.state",
	    "The state of the editor: the project in use (root, graphics folder; null before a file is opened; whether it follows the file opened or the command "
	    "line states it), the scene (one at a time: its path, state loading with its stage, open, or failed with the reason, kind, unsaved edits, nodes and "
	    "materials), the shown one, the material of the Material panel, the selected nodes and the current material, what loads (busy), the files with unsaved "
	    "edits, the newest error not dismissed (error), the message that waits in the status bar (message: an error or a warning, its level and text) and the passing one (status), the notices above the view (a file changed on disk, a save that failed: name, level, text, the text in "
	    "full, and the buttons by the names ui.click takes), the counts of the Messages tab (app.messages), the title, a dialog that takes the input, the view, and whether the editor is quitting. Paths "
	    "are relative to the graphics folder.",
	    CSchema(), MethodReadOnly | MethodWithDialog, [c](CCtrlCall &call) { methodState(*c, call); });
	addMethod(ctrl, "app.settings",
	    "The settings of the editor as it keeps them: the store (the user's, or --settings; while the content is trusted), the driver saved for the next start and the one of "
	    "this run, the theme, the highlight of the selection, what moves while the animation plays (while_playing: each check of View > While Playing by its "
	    "name, water), the view (background, the lighting it keeps; colors as [r, g, b] 0 to 255), the recent files of File > "
	    "Open Recent, the last folder of File > Open and the one it starts in now, the last folder of the Select Texture dialog and its Split RGB and Alpha "
	    "(texture_dialog_split_channels). While the content is untrusted the files and "
	    "folders are those of the graphics folder of the project in use alone, relative to it (null for a folder outside it).",
	    CSchema(), MethodReadOnly | MethodWithDialog, [c](CCtrlCall &call) { methodSettings(*c, call); });
	addMethod(ctrl, "app.window_size", "Resizes the window as a user drags its border, for pictures of the window at a size (ui.grab) and of the view (view.screenshot); answers with the sizes once it "
	                                   "is laid out. The size is the window's own, so it is saved as the window's geometry when the editor closes.",
	    CSchema().integer("width", "The width in pixels, 640 to 7680.", 640, 7680, true).integer("height", "The height in pixels, 400 to 4320.", 400, 4320, true), 0, [c](CCtrlCall &call) { methodWindowSize(*c, call); }, [c](CCtrlCall &call) { pollWindowSize(*c, call); });
	addMethod(ctrl, "app.messages",
	    "The Messages tab under the view, as it lists them: the scene of the last load, its errors, warnings and notes counted, whether the tab is open, and each "
	    "line in its order (errors, warnings, notes; the model as a whole before its materials) with its level, what it is about (Scene, Node '...', Material "
	    "'...'), its text and detail, and the node's name or the material's id it names. The list is replaced at each load (a revert too) and emptied when the "
	    "scene closes; the event messages_changed tells it, with the counts.",
	    CSchema().integer("max", "The most lines, 1 to 5000 (500 by default).", 1, 5000), MethodReadOnly | MethodWithDialog,
	    [c](CCtrlCall &call) { call.reply(messagesTabJson(*c, (int)argInt(call, "max", 500))); });
	addMethod(ctrl, "app.dismiss_error",
	    "Dismisses the error the status bar shows, as its Dismiss button does: the one it was shown over, not dismissed yet, is shown again (the answer's error); "
	    "the log keeps them all.",
	    CSchema(), 0, [c](CCtrlCall &call) {
		    c->window()->dismissError();
		    call.reply(CJsonValue::object().set("error", windowJson(*c, c->window()->errorText())).set("earlier_errors", (sint32)qMax(0, c->window()->pendingErrors().size() - 1)));
	    });
	addMethod(ctrl, "app.quit",
	    "Closes the window and ends the editor, as its close button does, when no model has unsaved edits; it refuses with their list otherwise (save them, revert them, "
	    "or app.quit_discarding). The answer comes before the window closes; the endpoint's record says why it ended.",
	    CSchema(), 0, [c](CCtrlCall &call) { methodQuit(*c, call, false); });
	addMethod(ctrl, "app.quit_discarding",
	    "Closes the window and ends the editor, dropping the unsaved edits of every model, as Discard in the question on closing; the answer lists what was dropped. "
	    "Privileged: unsaved work is lost.",
	    CSchema(), MethodPrivileged, [c](CCtrlCall &call) { methodQuit(*c, call, true); });
}

} // namespace NLMTLCTRL
