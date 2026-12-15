/**
 * \file editor_ctrl.cpp
 * \brief See editor_ctrl.h.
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
#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QCoreApplication>
#include <QDialog>
#include <QDir>
#include <QFileInfo>
#include <QStatusBar>
#include <QUndoStack>
#include <QWidget>

#include "ctrl/editor_ctrl.h"
#include "ctrl/ctrl_method.h"

#include "doc/document.h"
#include "doc/session.h"
#include "editor_app.h"
#include "editor_settings.h"
#include "project.h"
#include "ui/dependency_watcher.h"
#include "ui/document_binding.h"
#include "ui/lighting_controller.h"
#include "ui/main_window.h"
#include "ui/messages_panel.h"
#include "ui/session_controller.h"
#include "viewport/zone_light_preview.h"
#include "viewport/lightmap_preview.h"
#include "viewport/panoply_view.h"
#include "viewport/viewport_widget.h"
#include "widgets/texture_select_dialog.h"

#include <nel/misc/ctrl_endpoint.h>
#include <nel/misc/debug.h>

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

using NLMISC::CJsonValue;

namespace NLMTLCTRL {

const int CEditorCtrl::PumpInterval;

// ---------------------------------------------------------------------------------------------
// The texture chooser of the window while the endpoint runs

/**
 * The Select Texture dialog of the window, as before. The file manager it opens on Show in Folder is
 * a program outside the window: it is not started for input of the endpoint, nor in a run without a
 * screen (--offscreen), and the status bar, the log and an event say so.
 */
class CEditorCtrl::CChooser : public ITextureChooser
{
public:
	explicit CChooser(CEditorCtrl &ctrl)
	    : m_Ctrl(ctrl)
	{
	}

	bool chooseTexture(QWidget *parent, const QString &title, const QString &currentFile, QString &chosen) override
	{
		CSessionController *controller = m_Ctrl.controller();
		return controller && controller->chooseTexture(parent, title, currentFile, chosen);
	}

	void showInFolder(const QString &file) override
	{
		CSessionController *controller = m_Ctrl.controller();
		if (!m_Ctrl.isInjecting() && !m_Ctrl.options().Offscreen && controller)
		{
			controller->showInFolder(file);
			return;
		}
		const QString why = m_Ctrl.options().Offscreen ? QString("the editor runs without a screen (--offscreen)") : QString("the input came from the control endpoint");
		const QString message = QString("%1 was not shown in the file manager: %2, which starts no program outside the window.").arg(QDir::toNativeSeparators(file), why);
		nlwarning("Material editor: %s", toUtf8(message).c_str());
		m_Ctrl.window()->showHint(message, 8000);
		m_Ctrl.addEvent("program_not_started", CJsonValue::object().set("program", "file manager").set("file", windowJson(m_Ctrl, QDir::toNativeSeparators(file))).set("reason", windowJson(m_Ctrl, why)));
	}

private:
	CEditorCtrl &m_Ctrl;
};

// ---------------------------------------------------------------------------------------------

CEditorCtrl::CInjectScope::CInjectScope(CEditorCtrl &ctrl)
    : m_Ctrl(ctrl)
{
	++m_Ctrl.m_Injecting;
}

CEditorCtrl::CInjectScope::~CInjectScope()
{
	--m_Ctrl.m_Injecting;
}

CEditorCtrl::CEditorCtrl(CEditorApp *app, CEditorSettings *settings, QObject *parent)
    : QObject(parent)
    , m_App(app)
    , m_Settings(settings)
{
	m_Pump.setInterval(PumpInterval);
	connect(&m_Pump, &QTimer::timeout, this, &CEditorCtrl::tick);
}

CEditorCtrl::~CEditorCtrl()
{
	if (isStarted())
		stop(m_ExitReason.isEmpty() ? QString("the editor ended") : m_ExitReason);
}

CMainWindow *CEditorCtrl::window() const
{
	return m_App->window();
}

CSessionController *CEditorCtrl::controller() const
{
	return m_App->window() ? m_App->window()->controller() : nullptr;
}

IDocumentSession *CEditorCtrl::session() const
{
	return m_App->session();
}

NLMTLDOC::CSession *CEditorCtrl::documents() const
{
	return m_App->documents();
}

bool CEditorCtrl::isStarted() const
{
	return m_Endpoint && m_Endpoint->isStarted();
}

bool CEditorCtrl::start(const SCtrlOptions &options, QString &error)
{
	if (isStarted())
	{
		error = "the control endpoint runs already";
		return false;
	}
	m_Options = options;
	m_ExitReason.clear();
	m_Endpoint.reset(new NLMISC::CCtrlEndpoint());
	// only the command line says it (SCtrlOptions::TrustedContent from --ctrl-trusted)
	m_Endpoint->setTrusted(options.TrustedContent);
	// what the window shows: the names, texts and paths of the files of the project
	m_Endpoint->setContentSource("the files of a 3D project (scenes, materials, textures, its configuration), written by whoever made them");

	CJsonValue identity = CJsonValue::object();
	identity.set("kind", "nl_material_editor");
	identity.set("program", toJson(QDir::toNativeSeparators(QCoreApplication::applicationFilePath())));
	identity.set("cwd", toJson(QDir::toNativeSeparators(QDir::currentPath())));
#ifdef NL_VERSION
	identity.set("version", NL_VERSION);
#endif
#ifdef REVISION
	identity.set("build", REVISION);
#endif
	if (!options.LogPath.isEmpty())
		identity.set("log", toJson(QDir::toNativeSeparators(options.LogPath)));
	identity.set("offscreen", options.Offscreen);
	const CProject &project = window()->project();
	if (project.isValid())
	{
		identity.set("root", toJson(project.root()));
		identity.set("graphics", toJson(project.graphics()));
	}
	m_ProjectKey = project.root() + "|" + project.graphics();

	std::string startError;
	if (!m_Endpoint->start(toUtf8(options.Name), identity, startError))
	{
		error = fromUtf8(startError);
		m_Endpoint.reset();
		return false;
	}
	registerAppMethods(*this);
	registerProjectMethods(*this);
	registerDocMethods(*this);
	registerMaterialMethods(*this);
	registerSceneMethods(*this);
	registerNodeMethods(*this);
	registerViewMethods(*this);
	registerUiMethods(*this);
	registerExportMethods(*this);
	// a tool that does not drive the editor can always close it; app.quit refuses while a model has unsaved edits
	m_Endpoint->setQuitMethod("app.quit");

	// what the window and the documents do, as events
	connect(window()->viewport(), &CViewportWidget::frameStarted, this, [this]() { ++m_Frame; });
	connect(window()->statusBar(), &QStatusBar::messageChanged, this, [this](const QString &text) {
		if (!text.isEmpty())
			addEvent("status", CJsonValue::object().set("text", windowJson(*this, text)));
	});
	// View > Play Animation and what moves while it plays (View > While Playing)
	const auto animationChanged = [this]() {
		CJsonValue data = CJsonValue::object().set("playing", window()->playAction()->isChecked());
		for (const QAction *check : window()->whilePlayingActions())
			data.set(toUtf8(check->data().toString()), check->isChecked());
		addEvent("animation_changed", data);
	};
	connect(window()->playAction(), &QAction::toggled, this, animationChanged);
	for (QAction *check : window()->whilePlayingActions())
		connect(check, &QAction::toggled, this, animationChanged);
	// a lightmap calculation of the shown model ended
	connect(window()->lighting(), &CLightingController::lightmapsFinished, this, [this](const QString &state) {
		CJsonValue data = CJsonValue::object().set("state", toJson(state));
		CLightmapPreview *preview = window()->lighting()->lightmapPreview();
		if (preview)
		{
			const SLightmapStatus &status = preview->status();
			data.set("receivers_done", (uint32)status.Done).set("receivers_total", (uint32)status.Total).set("lit", (uint32)status.Lit);
			if (status.DoneSeconds >= 0.0)
				data.set("seconds", status.DoneSeconds);
			// the settings it was made with: those asked, and whether the options were the project's
			data.set("settings", lightmapSettingsName(status.Settings.Asked)).set("from_project", status.Settings.FromProject);
			if (!status.Reason.isEmpty())
				data.set("reason", windowJson(*this, status.Reason));
		}
		if (controller() && controller()->activeDocument())
			data.set("path", toJson(relativeToGraphics(*this, controller()->activeDocument()->path())));
		addEvent("lightmaps_finished", data);
	});
	// files the view reads besides the model changed on disk, and were taken again (ui/dependency_watcher.h): once the model took
	// them, with those of them that do not load (the view keeps what it read last of them)
	if (controller())
	{
		connect(controller(), &CSessionController::dependenciesTaken, this,
		    [this](const QStringList &changed, const QStringList &vanished, const QStringList &notLoaded, const QStringList &reasons) {
			    CJsonValue now = CJsonValue::array(), gone = CJsonValue::array(), kept = CJsonValue::array();
			    for (const QString &file : changed)
				    now.push(toJson(relativeToGraphics(*this, file)));
			    for (const QString &file : vanished)
				    gone.push(toJson(relativeToGraphics(*this, file)));
			    for (int k = 0; k < notLoaded.size(); ++k)
				    kept.push(CJsonValue::object()
				            .set("file", toJson(relativeToGraphics(*this, notLoaded[k])))
				            .set("why", windowJson(*this, k < reasons.size() ? reasons[k] : QString())));
			    addEvent("files_changed", CJsonValue::object().set("changed", now).set("vanished", gone).set("not_loaded", kept));
		    });
	}
	// the options of the view (the menu, a key, a tool button, a method)
	connect(window(), &CMainWindow::editPageChanged, this,
	    [this](int page) { addEvent("page_changed", CJsonValue::object().set("page", page == CMainWindow::PageNode ? "node" : "material")); });
	connect(window(), &CMainWindow::viewportOptionsChanged, this, [this]() {
		const SViewportOptions &options = window()->viewportOptions();
		CJsonValue background = CJsonValue::array();
		background.push(CJsonValue((uint32)options.Background.R));
		background.push(CJsonValue((uint32)options.Background.G));
		background.push(CJsonValue((uint32)options.Background.B));
		addEvent("view_options_changed", CJsonValue::object().set("grid", options.Grid).set("surface", toJson(QString::fromLatin1(surfaceModeName(options.Surface)))).set("textures", toJson(QString::fromLatin1(textureModeName(options.Textures)))).set("outline", options.Outline).set("lod", toJson(QString::fromStdString(lodText(options.Lod)))).set("show", std::string(showPresetName(options.Shown))).set("shown", toJson(QString::fromStdString(showMaskText(options.Shown)))).set("background", background));
	});
	// the panoply colors: what is offered or chosen, and the end of a calculation
	if (controller())
	{
		CPanoplyView *panoply = controller()->panoply();
		connect(panoply, &CPanoplyView::stateChanged, this, [this, panoply]() {
			QString key = QString("%1|%2|%3").arg(panoply->available()).arg(panoply->enabled()).arg(panoply->variantText());
			for (const CPanoplyView::SSlot &slot : panoply->colorSlots())
				key += "|" + QString::fromStdString(slot.Mask) + ":" + QString::number((int)slot.Colors.size());
			if (key == m_PanoplyKey)
				return;
			m_PanoplyKey = key;
			CJsonValue data = CJsonValue::object().set("available", panoply->available()).set("enabled", panoply->enabled()).set("variant", windowJson(*this, panoply->variantText()));
			if (!panoply->available())
				data.set("reason", windowJson(*this, panoply->unavailableReason()));
			addEvent("panoply_changed", data);
		});
		connect(panoply, &CPanoplyView::finished, this, [this, panoply]() {
			addEvent("panoply_finished", CJsonValue::object().set("variant", windowJson(*this, panoply->variantText())).set("failed", (sint32)panoply->failed()).set("text", windowJson(*this, panoply->stateText())));
		});
	}
	// the lighting of the landscape zones of the shown model changed state or ended
	if (controller() && controller()->zoneLighting())
	{
		CZoneLightPreview *zones = controller()->zoneLighting();
		connect(zones, &CZoneLightPreview::changed, this, [this, zones]() {
			const QString state = zones->status().State;
			if (state == m_LandscapeLightingState)
				return;
			m_LandscapeLightingState = state;
			addEvent("landscape_lighting", CJsonValue::object().set("state", toJson(state)));
		});
		connect(zones, &CZoneLightPreview::finished, this, [this, zones](const QString &state) {
			const CZoneLightPreview::SStatus &status = zones->status();
			CJsonValue data = CJsonValue::object().set("state", toJson(state));
			data.set("zones_done", (uint32)status.Done).set("zones_total", (uint32)status.Total).set("seconds", status.Seconds);
			data.set("failures", windowJson(*this, status.Failures)).set("missing_textures", windowJson(*this, status.MissingTextures));
			if (controller() && controller()->activeDocument())
				data.set("path", toJson(relativeToGraphics(*this, controller()->activeDocument()->path())));
			addEvent("landscape_lighting_finished", data);
		});
	}
	connect(window(), &CMainWindow::projectChanged, this, [this]() {
		const CProject &now = window()->project();
		const QString key = now.root() + "|" + now.graphics();
		if (key == m_ProjectKey)
			return;
		m_ProjectKey = key;
		if (m_Endpoint)
		{
			m_Endpoint->setIdentity("root", toJson(now.root()));
			m_Endpoint->setIdentity("graphics", toJson(now.graphics()));
		}
		// the project follows the file opened: another file of another project switches it
		addEvent("project_changed", CJsonValue::object().set("root", now.isValid() ? toJson(now.root()) : CJsonValue()).set("graphics", now.isValid() ? toJson(now.graphics()) : CJsonValue()).set("stated", m_App->statedProject().isStated()));
	});
	IDocumentSession *documentSession = session();
	connect(documentSession, &IDocumentSession::loadStarted, this,
	    [this](const QString &path) { addEvent("load_started", CJsonValue::object().set("path", toJson(relativeToGraphics(*this, path)))); });
	connect(documentSession, &IDocumentSession::loadProgress, this, [this](const QString &path, const QString &message) {
		addEvent("load_progress", CJsonValue::object().set("path", toJson(relativeToGraphics(*this, path))).set("message", windowJson(*this, message)));
	});
	// the Messages tab: replaced at each load, emptied at a close
	connect(window()->messagesPanel(), &CMessagesPanel::messagesChanged, this, [this]() { addEvent("messages_changed", messagesTabJson(*this, 0)); });
	connect(documentSession, &IDocumentSession::loadFinished, this, [this](const QString &path) {
		IEditorDocument *document = session()->document(path);
		CJsonValue data = CJsonValue::object().set("path", toJson(relativeToGraphics(*this, path)));
		if (document)
		{
			watchDocument(document);
			data.set("materials", (uint32)document->materials()->topLevel().size());
			if (!document->loadSummary().isEmpty())
				data.set("summary", windowJson(*this, document->loadSummary()));
		}
		addEvent("document_opened", data);
	});
	connect(documentSession, &IDocumentSession::loadFailed, this, [this](const QString &path, const QString &reason) {
		const QString key = documentKey(path);
		m_Failures[key] = m_Failures.value(key) + 1;
		m_FailureReasons[key] = reason;
		addEvent("document_failed", CJsonValue::object().set("path", toJson(relativeToGraphics(*this, path))).set("reason", windowJson(*this, reason)));
	});
	connect(documentSession, &IDocumentSession::documentClosed, this,
	    [this](const QString &path) { addEvent("document_closed", CJsonValue::object().set("path", toJson(relativeToGraphics(*this, path)))); });
	connect(documents(), &NLMTLDOC::CSession::documentOpened, this, [this](NLMTLDOC::CDocument *document) { watchDocModel(document); });
	for (NLMTLDOC::CDocument *document : documents()->documents())
		watchDocModel(document);
	for (IEditorDocument *document : documentSession->documents())
		watchDocument(document);

	// Show in Folder goes through the endpoint's chooser from now on
	m_Chooser.reset(new CChooser(*this));
	if (controller())
		controller()->setTextureChooser(m_Chooser.get());

	m_Endpoint->setState("starting");
	m_Pump.start();
	tick();
	return true;
}

void CEditorCtrl::stop(const QString &reason)
{
	if (!m_Endpoint)
		return;
	m_Pump.stop();
	if (controller())
		controller()->setTextureChooser(nullptr);
	m_Chooser.reset();
	if (m_Endpoint->isStarted())
		m_Endpoint->stop(toUtf8(reason));
	m_Endpoint.reset();
	disconnect(window()->viewport(), nullptr, this, nullptr);
	disconnect(window()->statusBar(), nullptr, this, nullptr);
	disconnect(window()->playAction(), nullptr, this, nullptr);
	for (QAction *check : window()->whilePlayingActions())
		disconnect(check, nullptr, this, nullptr);
	disconnect(window(), nullptr, this, nullptr);
	disconnect(session(), nullptr, this, nullptr);
	disconnect(documents(), nullptr, this, nullptr);
}

void CEditorCtrl::addEvent(const char *kind, const CJsonValue &data)
{
	if (m_Endpoint && m_Endpoint->isStarted())
		m_Endpoint->addEvent(kind, data);
}

QWidget *CEditorCtrl::modalDialog()
{
	return QApplication::activeModalWidget();
}

QString CEditorCtrl::describe(const QWidget *widget)
{
	if (!widget)
		return QString();
	const QString title = widget->isWindow() ? widget->windowTitle() : QString();
	const QString name = widget->objectName();
	QString text = QString::fromLatin1(widget->metaObject()->className());
	if (!name.isEmpty())
		text += " " + name;
	if (!title.isEmpty())
		text = QString("'%1' (%2)").arg(title, text);
	return text;
}

QString CEditorCtrl::documentKey(const QString &path) const
{
	QString key = CProject::normalisePath(path);
#ifdef Q_OS_WIN
	key = key.toLower();
#endif
	return key;
}

int CEditorCtrl::failureCount(const QString &path) const
{
	return m_Failures.value(documentKey(path), 0);
}

QString CEditorCtrl::failureReason(const QString &path) const
{
	return m_FailureReasons.value(documentKey(path));
}

void CEditorCtrl::watchDocument(IEditorDocument *document)
{
	if (!document || document->property("nlmtled_ctrl_watched").toBool())
		return;
	document->setProperty("nlmtled_ctrl_watched", true);
	QPointer<IEditorDocument> guarded(document);
	if (QUndoStack *stack = document->undoStack())
	{
		connect(stack, &QUndoStack::cleanChanged, this, [this, guarded](bool clean) {
			if (guarded)
				addEvent("dirty_changed", CJsonValue::object().set("path", toJson(relativeToGraphics(*this, guarded->path()))).set("dirty", !clean));
		});
		connect(stack, &QUndoStack::indexChanged, this, [this, guarded](int index) {
			if (!guarded)
				return;
			QUndoStack *undo = guarded->undoStack();
			addEvent("undo_changed",
			    CJsonValue::object()
			        .set("path", toJson(relativeToGraphics(*this, guarded->path())))
			        .set("index", (sint32)index)
			        .set("count", (sint32)undo->count())
			        .set("clean_index", (sint32)undo->cleanIndex())
			        .set("undo_text", windowJson(*this, undo->undoText())));
		});
	}
	if (IEditorScene *scene = document->scene())
	{
		connect(scene, &IEditorScene::nodePropsChanged, this, [this, guarded](const QList<quint32> &nodes) {
			if (!guarded)
				return;
			CJsonValue ids = CJsonValue::array();
			for (quint32 id : nodes)
				ids.push(CJsonValue((uint32)id));
			addEvent("node_properties_changed", CJsonValue::object().set("path", toJson(relativeToGraphics(*this, guarded->path()))).set("nodes", ids));
		});
		// a rename, its undo or redo: one event for the step, with the nodes whose references by name followed it
		connect(scene, &IEditorScene::nodeRenamed, this, [this, guarded](quint32 node, const QList<quint32> &referrers) {
			if (!guarded || !guarded->scene())
				return;
			const NLMTLDOC::SSceneNode *n = guarded->scene()->node(node);
			CJsonValue ids = CJsonValue::array();
			for (quint32 id : referrers)
				ids.push(CJsonValue((uint32)id));
			addEvent("node_renamed",
			    CJsonValue::object()
			        .set("path", toJson(relativeToGraphics(*this, guarded->path())))
			        .set("node", (uint32)node)
			        .set("name", toJson(n ? n->Name : QString()))
			        .set("referrers", ids));
		});
	}
	IMaterialList *list = document->materials();
	connect(list, &IMaterialList::materialChanged, this, [this, guarded](TMaterialId id, bool shapesAffected) {
		if (!guarded)
			return;
		SMaterialEntry entry;
		guarded->materials()->entry(id, entry);
		addEvent("material_changed",
		    CJsonValue::object()
		        .set("path", toJson(relativeToGraphics(*this, guarded->path())))
		        .set("material", (uint64)id)
		        .set("name", toJson(entry.Name))
		        .set("shapes_affected", shapesAffected));
	});
	connect(list, &IMaterialList::listChanged, this, [this, guarded]() {
		if (guarded)
			addEvent("materials_changed", CJsonValue::object().set("path", toJson(relativeToGraphics(*this, guarded->path()))));
	});
	connect(document, &IEditorDocument::diskStateChanged, this, [this, guarded](bool changed) {
		if (guarded)
			addEvent("disk_changed", CJsonValue::object().set("path", toJson(relativeToGraphics(*this, guarded->path()))).set("changed", changed));
	});
	connect(document, &IEditorDocument::contentReplaced, this, [this, guarded]() {
		if (guarded)
			addEvent("document_reloaded", CJsonValue::object().set("path", toJson(relativeToGraphics(*this, guarded->path()))));
	});
}

void CEditorCtrl::watchDocModel(NLMTLDOC::CDocument *document)
{
	if (!document || document->property("nlmtled_ctrl_watched").toBool())
		return;
	document->setProperty("nlmtled_ctrl_watched", true);
	QPointer<NLMTLDOC::CDocument> guarded(document);
	connect(document, &NLMTLDOC::CDocument::saved, this, [this, guarded]() {
		if (!guarded)
			return;
		CJsonValue data = CJsonValue::object().set("path", toJson(relativeToGraphics(*this, guarded->path())));
		if (!guarded->sidecarPath().isEmpty())
			data.set("sidecar", toJson(relativeToGraphics(*this, guarded->sidecarPath())));
		addEvent("document_saved", data);
	});
	connect(document, &NLMTLDOC::CDocument::rebuildFailed, this, [this, guarded](const QString &message) {
		if (guarded)
			addEvent("rebuild_failed", CJsonValue::object().set("path", toJson(relativeToGraphics(*this, guarded->path()))).set("message", windowJson(*this, message)));
	});
	// the selection of nodes and the current material of the document, the materials of its nodes
	connect(document, &NLMTLDOC::CDocument::selectionChanged, this, [this, guarded]() {
		if (!guarded)
			return;
		CJsonValue nodes = CJsonValue::array();
		for (NLMTLDOC::TSceneNodeId id : guarded->selectedNodes())
			nodes.push(CJsonValue((uint32)id));
		addEvent("node_selection_changed", CJsonValue::object().set("path", toJson(relativeToGraphics(*this, guarded->path()))).set("nodes", nodes));
	});
	connect(document, &NLMTLDOC::CDocument::currentMaterialChanged, this, [this, guarded](NLMTLDOC::TNodeId id) {
		if (guarded)
			addEvent("current_material_changed", CJsonValue::object().set("path", toJson(relativeToGraphics(*this, guarded->path()))).set("material", (uint64)id));
	});
	connect(document, &NLMTLDOC::CDocument::assignmentChanged, this, [this, guarded](const QList<quint32> &changed) {
		if (!guarded)
			return;
		CJsonValue nodes = CJsonValue::array();
		for (quint32 id : changed)
			nodes.push(CJsonValue((uint32)id));
		addEvent("assignment_changed", CJsonValue::object().set("path", toJson(relativeToGraphics(*this, guarded->path()))).set("nodes", nodes));
	});
}

// ---------------------------------------------------------------------------------------------
// The pump

void CEditorCtrl::tick()
{
	if (!isStarted())
		return;
	trackDialogs();
	trackSelection();
	trackStatus();
	publishState();
	m_Endpoint->setFrame(m_Frame);
	m_Endpoint->update(true);
}

void CEditorCtrl::publishState()
{
	CJsonValue detail = CJsonValue::object();
	std::string state = "ready";
	bool settled = true;
	QString loading;
	QString stage;
	int dirty = 0;
	for (NLMTLDOC::CDocument *document : documents()->documents())
	{
		if (document->isLoading() && loading.isEmpty())
		{
			loading = document->path();
			stage = document->loadStageText();
		}
		if (document->isDirty())
			++dirty;
	}
	QWidget *modal = modalDialog();
	const CProject &stated = m_App->statedProject();
	if (isQuitting())
	{
		state = "quitting";
		settled = false;
		detail.set("exit_reason", windowJson(*this, m_ExitReason));
	}
	else if (modal)
	{
		state = "dialog";
		detail.set("dialog", windowJson(*this, describe(modal)));
	}
	else if (stated.isStated() && !stated.isValid())
	{
		// the project the command line states cannot be used: no file opens (without it the project follows the files)
		state = "no_project";
		detail.set("problem", windowJson(*this, stated.problem()));
	}
	else if (!loading.isEmpty())
	{
		state = "loading";
		settled = false;
		detail.set("loading", toJson(relativeToGraphics(*this, loading)));
		detail.set("stage", windowJson(*this, stage));
	}
	IEditorDocument *active = controller() ? controller()->activeDocument() : nullptr;
	detail.set("active", active ? toJson(relativeToGraphics(*this, active->path())) : CJsonValue());
	detail.set("scene", controller() && !controller()->scenePath().isEmpty() ? toJson(relativeToGraphics(*this, controller()->scenePath())) : CJsonValue());
	detail.set("dirty", (sint32)dirty);
	m_Endpoint->setState(state, detail, settled);
}

void CEditorCtrl::trackDialogs()
{
	// the dialogs and the popups (menus, drop-down lists) shown now, besides the window
	QList<QPointer<QWidget>> shown;
	for (QWidget *widget : QApplication::topLevelWidgets())
	{
		if (widget == window() || !widget->isVisible())
			continue;
		// the Lighting panel is a drop-down window of its own (ui/lighting_panel.h), told as a popup
		if (qobject_cast<QDialog *>(widget) || widget->windowType() == Qt::Popup || widget->windowType() == Qt::Dialog || widget->property("dropDownPanel").toBool())
			shown.append(widget);
	}
	for (const QPointer<QWidget> &widget : shown)
	{
		if (m_Dialogs.contains(widget))
			continue;
		addEvent(widget->windowType() == Qt::Popup || widget->property("dropDownPanel").toBool() ? "popup_opened" : "dialog_opened",
		    CJsonValue::object().set("dialog", windowJson(*this, describe(widget))).set("modal", widget->isModal() || widget == modalDialog()));
		// the switch of Select Texture, as it changes (once per dialog, which may be shown again)
		NLMTLUI::CTextureSelectDialog *textures = qobject_cast<NLMTLUI::CTextureSelectDialog *>(widget.data());
		if (textures && !textures->property("ctrlSplitChannelsEvent").toBool())
		{
			textures->setProperty("ctrlSplitChannelsEvent", true);
			connect(textures, &NLMTLUI::CTextureSelectDialog::splitChannelsChanged, this,
			    [this](bool split) { addEvent("split_channels_changed", CJsonValue::object().set("split_channels", split)); });
		}
	}
	for (const QPointer<QWidget> &widget : m_Dialogs)
	{
		if (!shown.contains(widget))
			addEvent("dialog_closed", CJsonValue::object().set("dialog", widget ? windowJson(*this, describe(widget)) : CJsonValue("a dialog that is gone")));
	}
	m_Dialogs = shown;
}

void CEditorCtrl::trackSelection()
{
	CSessionController *ctrl = controller();
	if (!ctrl)
		return;
	IEditorDocument *active = ctrl->activeDocument();
	if (!m_ActiveKnown || active != m_Active)
	{
		m_ActiveKnown = true;
		m_Active = active;
		addEvent("document_activated", CJsonValue::object().set("path", active ? toJson(relativeToGraphics(*this, active->path())) : CJsonValue()));
		m_Selected = 0;
	}
	const TMaterialId selected = ctrl->editedMaterial();
	if (selected != m_Selected)
	{
		m_Selected = selected;
		CJsonValue data = CJsonValue::object().set("material", (uint64)selected);
		SMaterialEntry entry;
		if (active && active->materials()->entry(selected, entry))
		{
			data.set("path", toJson(relativeToGraphics(*this, active->path())));
			data.set("name", toJson(entry.Name));
			data.set("kind", toJson(SMaterialEntry::kindName(entry.Kind)));
		}
		addEvent("selection_changed", data);
	}
}

void CEditorCtrl::trackStatus()
{
	const QString error = window()->errorText();
	if (error != m_Error)
	{
		m_Error = error;
		if (error.isEmpty())
			addEvent("error_cleared", CJsonValue::object());
		else
			addEvent("error_shown", CJsonValue::object().set("text", windowJson(*this, error)));
	}
}

// ---------------------------------------------------------------------------------------------
// Quitting

void CEditorCtrl::requestQuit(const QString &reason, bool discard)
{
	m_ExitReason = reason;
	if (m_Endpoint)
		m_Endpoint->setExitReason(toUtf8(reason));
	addEvent("exit", CJsonValue::object().set("reason", windowJson(*this, reason)).set("discard", discard));
	// once the answer of the call is out: the window closes from the event loop, as its close button does
	QTimer::singleShot(0, this, [this, discard]() {
		// never the question as a dialog: the answer is the caller's, given with the call
		CSessionController *ctrl = controller();
		if (ctrl)
			ctrl->setCloseQuestion([discard](const QStringList &) { return discard ? CSessionController::CloseDiscard : CSessionController::CloseCancel; });
		const bool closed = window()->close();
		if (ctrl)
			ctrl->setCloseQuestion(CSessionController::TCloseQuestion());
		if (!closed)
		{
			// an edit came between the answer and the close: the window asked and the answer kept it open
			addEvent("exit_refused", CJsonValue::object().set("reason", "the window did not close: a model has unsaved edits"));
			m_ExitReason.clear();
			if (m_Endpoint)
				m_Endpoint->setExitReason(std::string());
			return;
		}
		emit quitRequested();
	});
}

} // namespace NLMTLCTRL
