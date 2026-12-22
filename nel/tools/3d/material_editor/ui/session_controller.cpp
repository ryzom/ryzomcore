/**
 * \file session_controller.cpp
 * \brief The scene open in the window: opening a file (replacing the scene that is open), the undo
 * stack of the scene, the dirty mark, saving and reverting, the question about unsaved edits, a file
 * changed on disk, the selection of nodes and materials, assigning materials, and the panels and the
 * view bound to the scene.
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
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QMessageBox>
#include <QMimeData>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QStatusBar>
#include <QTimer>
#include <QUndoGroup>
#include <QUndoStack>
#include <QUrl>

#include "ui/session_controller.h"
#include "ui/dependency_watcher.h"
#include "doc/path_text.h"
#include "doc/commands.h"
#include "doc/user_folders.h"
#include "doc/workspace.h"
#include "editor_settings.h"
#include "ui/lighting_controller.h"
#include "ui/main_window.h"
#include "ui/material_panel.h"
#include "ui/materials_panel.h"
#include "ui/messages_panel.h"
#include "ui/model_formats.h"
#include "ui/node_page.h"
#include "ui/multi_sub_panel.h"
#include "ui/note_list.h"
#include "ui/notice_bar.h"
#include "ui/panoply_selector.h"
#include "ui/sample_cache.h"
#include "ui/scene_panel.h"
#include "ui/scene_tree_model.h"
#include "viewport/lightmap_preview.h"
#include "viewport/panoply_view.h"
#include "viewport/zone_light_preview.h"
#include "viewport/scene_binding.h"
#include "viewport/viewport_widget.h"
#include "widgets/texture_select_dialog.h"
#include "widgets/thumbnail_cache.h"

#include <nel/misc/debug.h>
#include <nel/misc/path.h>

#include <nel/3d/material.h>

#include <algorithm>
#include <set>

namespace {

// The notices above the view and what they offer: the object names of their rows and buttons
const char *const s_DiskNotice = "diskNotice";
const char *const s_ReloadAction = "reloadButton";
const char *const s_OverwriteAction = "overwriteButton";
const char *const s_ReadOnlyNotice = "readOnlyNotice";
const char *const s_TextureFolderNotice = "textureFolderNotice";
const char *const s_SaveNotice = "saveNotice";
const char *const s_SaveAgainAction = "saveAgainButton";
const char *const s_DismissSaveAction = "dismissSaveButton";

/// What the Select Texture dialog keeps between two uses, in the editor's settings.
class CDialogSettings : public NLMTLUI::ITextureDialogSettings
{
public:
	explicit CDialogSettings(CEditorSettings *settings)
	    : m_Settings(settings)
	{
	}
	QByteArray dialogGeometry() const override { return m_Settings->textureDialogGeometry(); }
	void setDialogGeometry(const QByteArray &geometry) override { m_Settings->setTextureDialogGeometry(geometry); }
	QString lastFolder() const override { return m_Settings->textureDialogFolder(); }
	void setLastFolder(const QString &folder) override { m_Settings->setTextureDialogFolder(folder); }
	QString lastGroup() const override { return m_Settings->textureDialogGroup(); }
	void setLastGroup(const QString &group) override { m_Settings->setTextureDialogGroup(group); }
	bool splitChannels() const override { return m_Settings->textureDialogSplitChannels(); }
	void setSplitChannels(bool split) override { m_Settings->setTextureDialogSplitChannels(split); }

private:
	CEditorSettings *m_Settings;
};

QString fileNameOf(const QString &path)
{
	return QFileInfo(path).fileName();
}

QString cleanFile(const QString &path)
{
	return path.isEmpty() ? QString() : QDir::cleanPath(QFileInfo(QDir::fromNativeSeparators(path)).absoluteFilePath());
}

} // namespace

CSessionController::CSessionController(CMainWindow *window, IDocumentSession *session, CEditorSettings *settings, QObject *parent)
    : QObject(parent)
    , m_Window(window)
    , m_Session(session)
    , m_Settings(settings)
    , m_Chooser(this)
{
	m_Samples = new CSampleCache(this);
	m_MultiSub = new CMultiSubPanel(m_Samples);
	m_Window->setMultiSubContent(m_MultiSub);
	m_Window->setMultiSubVisible(false);
	m_Scene = new CSceneBinding(&m_Window->viewport()->core(), this);
	m_Scene->setHighlightEnabled(m_Settings->highlightSelection());
	// the lightmaps of the shown model, as the Lightmaps switch of the lighting asks
	m_Lightmaps = new CLightmapPreview(m_Window->lighting(), m_Scene, &m_Window->viewport()->core(), this);
	m_Window->lighting()->setLightmapPreview(m_Lightmaps);
	connect(m_Scene, &CSceneBinding::documentShown, m_Lightmaps, &CLightmapPreview::setDocument);
	// the lumels of the landscape zones, with the same switch
	m_ZoneLighting = new CZoneLightPreview(m_Window->lighting(), m_Scene, &m_Window->viewport()->core(), this);
	m_Window->lighting()->setZoneLightPreview(m_ZoneLighting);
	connect(m_Scene, &CSceneBinding::documentShown, m_ZoneLighting, &CZoneLightPreview::setDocument);
	connect(m_ZoneLighting, &CZoneLightPreview::changed, this, [this]() {
		updateLightmapStatus();
	});
	connect(m_Lightmaps, &CLightmapPreview::changed, this, [this]() {
		updateLightmapStatus();
		updateViewLightmaps();
		// the receivers whose calculation failed, on their nodes while the preview is on
		std::map<quint32, QString> failed;
		if (m_Lightmaps->enabled())
		{
			for (const SLightmapReceiverState &receiver : m_Lightmaps->receivers())
				if (receiver.Status == "failed" && receiver.ViewNode != 0)
					failed[receiver.ViewNode] = QString("Its lightmaps failed: %1").arg(receiver.Reason.isEmpty() ? QString("the lightmapper gave no reason") : receiver.Reason);
		}
		m_Window->scenePanel()->model()->setViewProblems(failed);
	});
	connect(m_Window->lighting(), &CLightingController::lightmapsChanged, this, &CSessionController::updateViewLightmaps);
	// the panoply colors of the view: the textures of the scene in the colors chosen in the toolbar, kept by the settings
	m_Panoply = new CPanoplyView(this);
	m_Scene->setPanoply(m_Panoply);
	m_PanoplyTimer = new QTimer(this);
	m_PanoplyTimer->setSingleShot(true);
	m_PanoplyTimer->setInterval(0);
	connect(m_PanoplyTimer, &QTimer::timeout, this, &CSessionController::updatePanoplyScene);
	connect(m_Scene, &CSceneBinding::materialsBuilt, m_PanoplyTimer, QOverload<>::of(&QTimer::start));
	connect(m_Scene, &CSceneBinding::documentShown, m_PanoplyTimer, QOverload<>::of(&QTimer::start));
	// the color slots are those of the textures the view shows
	connect(m_Scene, &CSceneBinding::shownNodesChanged, m_PanoplyTimer, QOverload<>::of(&QTimer::start));
	connect(m_Panoply, &CPanoplyView::variantsReady, m_Scene, &CSceneBinding::refreshShownTextures);
	{
		const QMap<QString, QString> kept = m_Settings->panoplyColors();
		NLMTLDOC::TPanoplyChoice colors;
		for (QMap<QString, QString>::const_iterator it = kept.constBegin(); it != kept.constEnd(); ++it)
			colors[it.key().toStdString()] = it.value().toStdString();
		m_Panoply->setChoice(m_Settings->panoplyEnabled(), colors);
	}
	m_Window->panoplySelector()->setView(m_Panoply);
	connect(m_Window->panoplySelector(), &CPanoplySelector::chosen, this, &CSessionController::keepPanoplyChoice);
	// the files the view reads besides the model, watched on disk: taken again when what the view reads changed
	m_Dependencies = new CDependencyWatcher(this);
	m_DependencyTimer = new QTimer(this);
	m_DependencyTimer->setSingleShot(true);
	m_DependencyTimer->setInterval(0);
	connect(m_DependencyTimer, &QTimer::timeout, this, &CSessionController::updateDependencies);
	connect(m_Scene, &CSceneBinding::documentShown, m_DependencyTimer, QOverload<>::of(&QTimer::start));
	connect(m_Scene, &CSceneBinding::materialsBuilt, m_DependencyTimer, QOverload<>::of(&QTimer::start));
	connect(m_Dependencies, &CDependencyWatcher::filesChanged, this, &CSessionController::onDependenciesChanged);
	// what the view shows of each texture, in the tooltips of the texture slots
	m_Window->materialPanel()->rollouts()->setTextureNote([this](const QString &file) { return m_Panoply->textureNote(file); });
	connect(m_Panoply, &CPanoplyView::stateChanged, m_Window->materialPanel()->rollouts(), &CMaterialRollouts::refreshTextureNotes);
	m_Window->materialPanel()->rollouts()->setTextureChooser(this);
	m_Window->materialsPanel()->setSamples(m_Samples);
	m_Window->materialsPanel()->setPixelRatio(m_Window->devicePixelRatioF());

	// samples are drawn with the view's driver, once it exists
	CViewportWidget *viewport = m_Window->viewport();
	if (viewport->isReady())
		onDriverReady();
	else if (!viewport->problem().isEmpty())
		m_Samples->setUnavailable(QString("No sample is drawn: %1").arg(viewport->problem()));
	connect(viewport, &CViewportWidget::driverReady, this, &CSessionController::onDriverReady);
	// without a driver the samples say why, rather than wait
	connect(viewport, &CViewportWidget::driverFailed, this, [this](const QString &message) { m_Samples->setUnavailable(QString("No sample is drawn: %1").arg(message)); });
	connect(viewport, &CViewportWidget::frameStarted, m_Scene, &CSceneBinding::beforeFrame);
	// the samples are drawn at the display scale of the window, which can change while it runs
	connect(viewport, &CViewportWidget::pixelRatioChanged, this, [this](qreal ratio) { m_Window->materialsPanel()->setPixelRatio(ratio); });
	connect(viewport, &CViewportWidget::clicked, this, &CSessionController::onViewClicked);
	// a left press selects what is under it, on empty space it pans or is a click (the navigation sample); Z frames the
	// selection, else everything; Escape clears the selection
	viewport->setPressHandler([this](const QPoint &pixel, Qt::KeyboardModifiers modifiers) { return pressView(pixel, modifiers); });
	connect(viewport, &CViewportWidget::frameRequested, this, [this, viewport]() {
		if (selectedViewNodes().isEmpty() || !frameSelection(nullptr))
			viewport->frameAll();
	});
	connect(viewport, &CViewportWidget::escapePressed, this, [this]() {
		if (IEditorScene *scene = activeScene())
			scene->selectNodes(std::vector<quint32>());
	});
	viewport->setDropHandler(
	    QString::fromLatin1(CMaterialsPanel::DragMimeType), [this](const QPoint &pixel, const QMimeData *data, bool drop) { return viewDropAt(pixel, data, drop); },
	    [this]() { endViewDrag(); });

	connect(m_Session, &IDocumentSession::loadStarted, this, &CSessionController::onLoadStarted);
	connect(m_Session, &IDocumentSession::loadProgress, this, &CSessionController::onLoadProgress);
	connect(m_Session, &IDocumentSession::loadFinished, this, &CSessionController::onLoadFinished);
	connect(m_Session, &IDocumentSession::loadFailed, this, &CSessionController::onLoadFailed);
	connect(m_Session, &IDocumentSession::documentClosed, this, &CSessionController::onDocumentClosed);
	connect(m_Window->messagesPanel(), &CMessagesPanel::messageChosen, this, &CSessionController::onMessageChosen);

	// the Materials panel: a material of the file; the Multi/Sub-Object panel: a slot of the one shown
	CMaterialsPanel *materials = m_Window->materialsPanel();
	connect(materials, &CMaterialsPanel::materialSelected, this, [this](quint64 id) {
		onGridSelected(id);
		// the panel at the right is the editor of the list that was used last
		if (id != 0 && !m_Selecting)
			m_Window->setEditPage(CMainWindow::PageMaterial);
	});
	connect(materials, &CMaterialsPanel::selectionCleared, this, [this]() {
		if (!m_Selecting)
			onGridSelected(0);
	});
	connect(m_MultiSub, &CMultiSubPanel::subMaterialSelected, this, &CSessionController::onSubMaterialSelected);

	// the Scene panel: the nodes of the scene
	CScenePanel *nodes = m_Window->scenePanel();
	connect(nodes, &CScenePanel::nodesSelected, this, &CSessionController::onTreeSelected);
	connect(nodes, &CScenePanel::nodesSelected, this, [this](const std::vector<quint32> &selected) {
		if (!selected.empty() && !m_Selecting)
			m_Window->setEditPage(CMainWindow::PageNode);
	});
	// the Node page: why an edit was refused; a name of a LOD list asked for
	connect(m_Window->nodePage(), &CNodePage::hint, this, [this](const QString &text) { m_Window->showHint(text, 8000); });
	connect(m_Window->nodePage(), &CNodePage::selectNodeRequested, this, [this](quint32 node) {
		if (IEditorScene *scene = activeScene())
			scene->selectNodes(std::vector<quint32>(1, node));
	});
	connect(nodes, &CScenePanel::shownChanged, this, [this](const std::vector<quint32> &changed, bool shown) { setNodesShown(changed, shown); });
	connect(nodes, &CScenePanel::materialDropped, this, [this](quint32 node, int primitive, quint64 material) {
		QString error;
		if (!assignTo(node, primitive, material, &error) && !error.isEmpty())
			m_Window->showError(error);
	});
	connect(nodes, &CScenePanel::hint, this, [this](const QString &text) { m_Window->showHint(text, 6000); });
	nodes->setShownQuery([this](quint32 node) { return isNodeShown(node); });
	// the view filter: which nodes draw, and the panel following it
	nodes->setDrawsQuery([this](quint32 node) {
		IEditorScene *scene = activeScene();
		return scene && scene->nodeDraws(node, m_Window->viewportOptions().Shown);
	});
	connect(m_Window, &CMainWindow::viewportOptionsChanged, m_Scene, &CSceneBinding::applyShown);
	connect(m_Scene, &CSceneBinding::shownNodesChanged, this, [this]() { m_Window->scenePanel()->refreshDraws(); });
	// the levels the view offers, and the one a selected LOD node shows
	connect(m_Scene, &CSceneBinding::lodShownChanged, this, [this]() {
		std::vector<bool> some, all;
		m_Scene->lodCoarseLevels(some, all);
		m_Window->setLodLevels(m_Scene->lodLevels(), some, all);
		m_Window->setLodOfSelection(m_Scene->lodOfSelection());
	});
	// the eyes of the nodes the view starts hidden, and how many nodes of the scene each category of the filter has
	// (the counts follow the edits of the scene too: adopt)
	connect(m_Scene, &CSceneBinding::documentShown, this, [this]() {
		m_Window->scenePanel()->refreshShown();
		updateShowCounts();
	});
	nodes->setDropChecker([this](quint32 node, int primitive, const QMimeData *data, QString &reason) {
		IEditorScene *scene = activeScene();
		const TMaterialId material = draggedMaterial(data);
		if (!scene || material == 0)
		{
			reason = "Only a material of the Materials panel can be dropped on a node.";
			return false;
		}
		return scene->canAssign(node, primitive, material, reason);
	});

	connect(m_Window, &CMainWindow::saveRequested, this, &CSessionController::saveOrSay);
	connect(m_Window, &CMainWindow::revertRequested, this, [this]() {
		QString error;
		if (revertActive(UnsavedAsk, error) == RevertFailed && !error.isEmpty())
			m_Window->showError(error);
	});
	connect(m_Window->frame0Action(), &QAction::triggered, this, [this](bool checked) {
		QString error;
		if (!showFrame0Active(checked, error) && !error.isEmpty())
			m_Window->showError(error);
		// the check follows the document, also when it was refused
		updateActions();
	});
	connect(m_Window->assignAction(), &QAction::triggered, this, [this]() {
		QString error;
		if (!assignToSelection(assignableMaterial(), &error) && !error.isEmpty())
			m_Window->showError(error);
	});
	connect(m_Window->removeMaterialAction(), &QAction::triggered, this, [this]() {
		QString error;
		if (!assignToSelection(0, &error) && !error.isEmpty())
			m_Window->showError(error);
	});
	connect(m_Window->frameSelectionAction(), &QAction::triggered, this, [this]() {
		QString error;
		if (!frameSelection(&error))
			m_Window->showHint(error, 5000);
	});
	connect(m_Window, &CMainWindow::windowActivated, this, &CSessionController::onWindowActivated);
	// what the notices above the view offer
	connect(m_Window->fileNotices(), &CFileNoticeBar::triggered, this, [this](const QString &, const QString &action) {
		QString error;
		bool failed = false;
		if (action == QLatin1String(s_ReloadAction))
			failed = revertActive(UnsavedAsk, error) == RevertFailed;
		else if (action == QLatin1String(s_OverwriteAction))
			failed = !overwriteActive(error);
		else if (action == QLatin1String(s_SaveAgainAction))
			saveOrSay();
		else if (action == QLatin1String(s_DismissSaveAction))
			clearSaveNotice();
		if (failed && !error.isEmpty())
			m_Window->showError(error);
	});
	connect(m_Window->materialPanel()->rollouts(), &CMaterialRollouts::hint, this, [this](const QString &text) { m_Window->showHint(text, 8000); });
	// where a model keeps its NeL data: the choice is one undo step of the model, and the default of the
	// next glTF that holds none
	m_Session->setPreferredStorage(m_Settings->nelDataInFile());
	connect(m_Window->materialPanel(), &CMaterialPanel::storageRequested, this, [this](bool inFile) {
		QString error;
		if (!chooseStorage(inFile, StorageChosenByUser, error) && !error.isEmpty())
			m_Window->showError(error);
	});
	connect(m_Window->textureSetCombo(), QOverload<int>::of(&QComboBox::currentIndexChanged), this,
	    [this](int index) { m_Scene->setTextureSet((uint)qMax(0, index)); });
	connect(m_Window->highlightAction(), &QAction::toggled, this, [this](bool on) {
		m_Scene->setHighlightEnabled(on);
		m_Settings->setHighlightSelection(on);
	});
	m_Window->highlightAction()->setChecked(m_Settings->highlightSelection());
	connect(m_Window->playAction(), &QAction::toggled, m_Scene, &CSceneBinding::setAnimationPlaying);
	// what moves by itself while the animation plays: the checks of View > While Playing, kept by the settings
	const auto applyPlayed = [this]() {
		uint32 left = 0;
		for (const SPlayedKind &row : CSceneBinding::playedKindTable())
		{
			if (!m_Window->whilePlayingAction(row.Name)->isChecked())
				left |= row.Kinds;
		}
		m_Scene->setPlayedKinds(CSceneBinding::AmbientKinds & ~left);
	};
	for (const SPlayedKind &row : CSceneBinding::playedKindTable())
	{
		const QString name = QString::fromUtf8(row.Name);
		QAction *check = m_Window->whilePlayingAction(name);
		check->setChecked(m_Settings->whilePlaying(name));
		connect(check, &QAction::toggled, this, [this, applyPlayed, name](bool on) {
			applyPlayed();
			m_Settings->setWhilePlaying(name, on);
		});
	}
	applyPlayed();
	connect(m_Scene, &CSceneBinding::viewProblem, m_Window, [this](const QString &text) { m_Window->showError(text); });
	connect(m_Scene, &CSceneBinding::animationAvailable, this, [this](bool available) {
		QAction *play = m_Window->playAction();
		if (!available && play->isChecked())
			play->setChecked(false);
		play->setEnabled(available);
		play->setToolTip(playToolTip());
		// the menu under the arrow of the Play button stays there while the scene has something a check of it moves: a
		// check taken off, which left Play nothing to move, is put back in the same menu
		m_Window->setPlayMenuReachable(m_Scene->hasAnimation() || m_Scene->shownPlayedKinds() != 0);
	});

	updateActions();
}

void CSessionController::updateLightmapStatus()
{
	// while a calculation runs, its progress at the right end of the status bar (the shapes' lightmaps, then the landscape's lumels)
	const CLightingController *lighting = m_Window->lighting();
	const QString label = lighting->lightmapStatusLabel(), text = lighting->lightmapStatusLines().join(QChar('\n'));
	const bool running = lighting->lightmapsRunning(), on = lighting->lighting().Lightmaps;
	m_LightmapsSwitched = on && (m_LightmapsSwitched || !m_LightmapsOn);
	m_LightmapsOn = on;
	m_Window->setLightmapStatus(running ? label : QString(), text);
	if (running || label.isEmpty())
	{
		m_LightmapsSaid.clear();
		m_Window->clearMessages(CMainWindow::LightmapTopic);
		return;
	}
	// how it ended is said once, as every message: what failed waits for the user, the rest passes (the Lights tab keeps the line).
	// (A scene without lightmaps says so where the switch is, and here when it was switched on.)
	if (text == m_LightmapsSaid || (!lighting->lightmapsCalculated() && !m_LightmapsSwitched))
		return;
	m_LightmapsSaid = text;
	m_LightmapsSwitched = false;
	for (const SNote &note : lighting->lightmapNotes())
	{
		if (note.Level != ProblemError)
			continue;
		// (what the lines say of themselves, "Lightmaps: " or "Landscape: ", once)
		const QString what = note.Label.startsWith("Landscape: ") ? QString("Landscape: ") : QString("Lightmaps: ");
		QString failed = note.Label.startsWith(what) ? note.Label : what + note.Label;
		if (label.startsWith(what))
			failed += ". " + label.mid(what.size());
		failed += "\n" + note.Text + "\n" + text;
		nlwarning("Material editor: %s", failed.toUtf8().constData());
		m_Window->showMessage(ProblemError, CMainWindow::LightmapTopic, failed, failed);
		return;
	}
	m_Window->showHint(label, 5000);
}

CSessionController::~CSessionController()
{
	// no calculation runs while the view goes
	m_Lightmaps->shutdown();
	m_ZoneLighting->shutdown();
	m_Window->lighting()->setLightmapPreview(nullptr);
	m_Window->lighting()->setZoneLightPreview(nullptr);
	m_Window->setLightmapStatus(QString(), QString());
	m_Window->materialPanel()->setTarget(nullptr);
	m_Window->materialPanel()->rollouts()->setTextureChooser(nullptr);
	m_Window->materialPanel()->rollouts()->setTextureNote(CMaterialRollouts::TTextureNote());
	m_Window->materialsPanel()->setList(nullptr);
	m_Window->materialsPanel()->setSamples(nullptr);
	m_Window->scenePanel()->setScene(nullptr, nullptr);
	m_Window->nodePage()->setScene(nullptr);
	m_Window->scenePanel()->setDropChecker(CScenePanel::TDropChecker());
	m_Window->scenePanel()->setShownQuery(std::function<bool(quint32)>());
	m_Window->viewport()->setDropHandler(QString(), CViewportWidget::TDropHandler(), std::function<void()>());
	m_Window->viewport()->setPressHandler(CViewportWidget::TPressHandler());
	m_Scene->setDocument(nullptr);
}

void CSessionController::setPanoplySource(const TPanoplySource &source)
{
	m_PanoplySource = source;
	m_PanoplyTimer->start();
}

void CSessionController::choosePanoply(bool enabled, const std::map<std::string, std::string> &colors)
{
	m_Panoply->setChoice(enabled, colors);
	keepPanoplyChoice();
}

void CSessionController::keepPanoplyChoice()
{
	QMap<QString, QString> kept;
	for (NLMTLDOC::TPanoplyChoice::const_iterator it = m_Panoply->colors().begin(); it != m_Panoply->colors().end(); ++it)
		kept[QString::fromStdString(it->first)] = QString::fromStdString(it->second);
	m_Settings->setPanoplyEnabled(m_Panoply->enabled());
	m_Settings->setPanoplyColors(kept);
}

void CSessionController::updatePanoplyScene()
{
	const bool shown = m_Scene->document() != nullptr;
	std::shared_ptr<const NLMTLDOC::SPanoplySettings> settings;
	if (shown && m_PanoplySource)
		settings = m_PanoplySource();
	m_Panoply->setScene(shown ? m_Scene->textureFiles() : QStringList(), settings, shown);
}

void CSessionController::setTextureChooser(ITextureChooser *chooser)
{
	m_Chooser = chooser ? chooser : this;
	m_Window->materialPanel()->rollouts()->setTextureChooser(m_Chooser);
}

void CSessionController::onDriverReady()
{
	CViewportWidget *viewport = m_Window->viewport();
	m_Samples->setRenderer([viewport, this](TMaterialId id, int size, QImage &image, QString &error) -> bool {
		if (!m_Active)
		{
			error = "No scene is open.";
			return false;
		}
		NL3D::CMaterial material;
		if (!m_Active->materials()->sampleMaterial(id, material, error))
			return false;
		image = viewport->samples().renderImage(material, size, error);
		return !image.isNull();
	});
	m_Scene->refreshMaterials();
}

bool CSessionController::sameFile(const QString &a, const QString &b) const
{
	if (a.isEmpty() || b.isEmpty())
		return false;
#ifdef Q_OS_WIN
	return cleanFile(a).compare(cleanFile(b), Qt::CaseInsensitive) == 0;
#else
	return cleanFile(a) == cleanFile(b);
#endif
}

// ---------------------------------------------------------------------------------------------
// The scene

void CSessionController::setSceneState(TSceneState state, const QString &detail)
{
	m_SceneState = state;
	m_SceneDetail = detail;
	// no scene, no message of its load
	if (state == SceneNone)
		m_Window->messagesPanel()->clearMessages();
	emit sceneChanged();
}

bool CSessionController::openScene(const QString &path, TUnsavedEdits unsaved, QString *error, TRecentFiles recent)
{
	const QString clean = cleanFile(path);
	const QFileInfo info(clean);
	QString reason;
	// the scene asked for again: as it is
	if (sameFile(clean, m_ScenePath) && (m_SceneState == SceneOpen || m_SceneState == SceneLoading))
		return true;
	if (clean.isEmpty() || !info.isFile())
		reason = QString("'%1' is not a file.").arg(NLMTLDOC::pathInText(clean.isEmpty() ? path : clean));
	else if (!isModelFileName(info.fileName()))
		reason = QString("'%1' is not a model file: the editor opens %2 files.").arg(NLMTLDOC::pathInText(clean), modelFileExtensions().join(", "));
	else if (m_Projects && !m_Projects->checkFile(clean, reason) && reason.isEmpty())
		reason = QString("'%1' is refused by the project rules, which give no reason.").arg(NLMTLDOC::pathInText(clean));
	if (!reason.isEmpty())
	{
		// the scene stays as it is
		if (error)
			*error = reason;
		return false;
	}
	if (!closeScene(unsaved, error))
		return false;
	m_ScenePath = clean;
	if (recent == RecentFilesAdd)
		m_Window->addRecentFile(clean);
	if (m_Projects && !m_Projects->useProjectOf(clean, reason))
	{
		setSceneState(SceneFailed, reason);
		if (error)
			*error = reason;
		return false;
	}
	setSceneState(SceneLoading, "Opening");
	m_Session->open(clean);
	return true;
}

bool CSessionController::settleUnsavedEdits(TUnsavedEdits unsaved, QString *error)
{
	IEditorDocument *document = m_Session->document(m_ScenePath);
	if (!document || !document->isDirty())
		return true;
	const QString name = fileNameOf(m_ScenePath);
	if (unsaved == UnsavedDiscard)
		return true;
	if (unsaved == UnsavedRefuse)
	{
		if (error)
			*error = QString("%1 has unsaved edits: save them (doc.save), undo them, or drop them (discard).").arg(name);
		return false;
	}
	TCloseAnswer answer = CloseCancel;
	if (m_CloseQuestion)
	{
		answer = m_CloseQuestion(QStringList() << name);
	}
	else
	{
		QMessageBox box(QMessageBox::Warning, "NeL Material Editor", QString("Save the edits of %1 before closing it?").arg(name), QMessageBox::NoButton,
		    m_Window);
		QPushButton *saveButton = box.addButton("Save", QMessageBox::AcceptRole);
		QPushButton *discardButton = box.addButton("Discard", QMessageBox::DestructiveRole);
		box.addButton(QMessageBox::Cancel);
		box.exec();
		if (box.clickedButton() == saveButton)
			answer = CloseSaveAll;
		else if (box.clickedButton() == discardButton)
			answer = CloseDiscard;
	}
	if (answer == CloseCancel)
	{
		if (error)
			error->clear();
		return false;
	}
	if (answer == CloseDiscard)
		return true;
	QString saveError;
	if (!saveDocument(document, saveError))
	{
		if (error)
			*error = saveError;
		return false;
	}
	return true;
}

bool CSessionController::closeScene(TUnsavedEdits unsaved, QString *error)
{
	if (m_ScenePath.isEmpty())
		return true;
	if (!settleUnsavedEdits(unsaved, error))
		return false;
	const QString path = m_ScenePath;
	activate(nullptr);
	m_ScenePath.clear();
	// a load that runs goes on in its thread, unseen (NLMTLDOC::CSession::close)
	m_Session->close(path);
	setSceneState(SceneNone, QString());
	forgetSceneMessages();
	updateActions();
	return true;
}

void CSessionController::onLoadStarted(const QString &path)
{
	if (!sameFile(path, m_ScenePath))
		return;
	setSceneState(SceneLoading, "Opening");
	forgetSceneMessages();
	m_Window->showHint(QString("Opening %1...").arg(fileNameOf(path)), 0);
}

void CSessionController::onLoadProgress(const QString &path, const QString &message)
{
	if (!sameFile(path, m_ScenePath))
		return;
	if (m_SceneState != SceneOpen)
		setSceneState(SceneLoading, message);
	m_Window->showHint(QString("%1: %2").arg(fileNameOf(path), message), 0);
	// a revert loads: the scene takes no assignment until it is done
	forgetAssignChecks();
	updateActions();
}

void CSessionController::onLoadFinished(const QString &path)
{
	// a model that is closed tells nothing more: what ends is the scene's load
	if (!sameFile(path, m_ScenePath))
		return;
	IEditorDocument *document = m_Session->document(path);
	if (!document)
	{
		onLoadFailed(path, "The session reported the model open, but has no document for it.");
		return;
	}
	adopt(document);
	// the panels on the model first: the window shows the view for an open scene with its document
	activate(document);
	setSceneState(SceneOpen, QString());
	// (a file saved at another time than its first frame: the time it is shown at, which the Messages tab explains)
	const QString shownAt = document->shownAtText();
	// every message, the warnings and notes too: the Messages tab and the log; then the one line of the status bar
	showLoadMessages(path, document->loadMessages());
	sayLoaded(document, shownAt.isEmpty() ? QString("%1 open").arg(fileNameOf(path)) : QString("%1 open at %2").arg(fileNameOf(path), shownAt));
}

void CSessionController::forgetSceneMessages()
{
	for (const char *topic : { CMainWindow::LoadTopic, CMainWindow::SaveTopic, CMainWindow::LightmapTopic })
		m_Window->clearMessages(topic);
}

void CSessionController::sayLoaded(IEditorDocument *document, const QString &said)
{
	// one line: the file once, how many errors and warnings, the first of them as far as there is room. Notes need no attention:
	// the Messages tab has their number
	const CMessagesPanel *messages = m_Window->messagesPanel();
	const TProblemLevel worst = messages->worstLevel();
	if (worst == ProblemInformation)
	{
		m_Window->clearMessages(CMainWindow::LoadTopic);
		m_Window->showHint(said, 5000);
		return;
	}
	QStringList first = document->loadSummary().split('\n');
	if (first[0].isEmpty())
	{
		// (the messages are in the order of their levels)
		first.clear();
		for (const SLoadMessage &message : messages->messages())
		{
			if (message.Level != worst)
				continue;
			first << message.words() + "." << message.Text;
			break;
		}
	}
	const QString line = QString("%1: %2. %3").arg(said, messages->countText(false), first.takeFirst());
	first.prepend(line);
	// (the warnings go by themselves: the Messages tab keeps their number and their mark)
	m_Window->showMessage(worst, CMainWindow::LoadTopic, first.join('\n'), first.join('\n'), worst == ProblemWarning ? CMainWindow::LoadWarningTime : 0);
}

void CSessionController::showLoadMessages(const QString &path, const QVector<SLoadMessage> &messages)
{
	const QString scene = fileNameOf(path);
	for (const SLoadMessage &message : messages)
	{
		// an error of a load is no fatal error of the editor: a warning of NeL's log that says it is an error
		QString text = message.Text;
		if (!message.Detail.isEmpty())
			text += QString(" [%1]").arg(QString(message.Detail).replace('\n', "; "));
		const QByteArray line = QString("Load of %1, %2 (%3): %4")
		                            .arg(scene, message.Level == ProblemError ? QString("error") : (message.Level == ProblemWarning ? QString("warning") : QString("note")),
		                                message.subject(), text)
		                            .toUtf8();
		if (message.Level == ProblemInformation)
			nlinfo("%s", line.constData());
		else
			nlwarning("%s", line.constData());
	}
	m_Window->messagesPanel()->setMessages(scene, messages);
}

void CSessionController::onMessageChosen(const SLoadMessage &message)
{
	if (!m_Active)
		return;
	if (message.Material != 0)
	{
		if (!selectMaterial(message.Material))
			m_Window->showHint(QString("The material '%1' is not in the Materials panel.").arg(message.MaterialName), 5000);
		return;
	}
	IEditorScene *scene = activeScene();
	if (!scene || message.Node.isEmpty())
		return;
	// the nodes of that name (a name the file gives twice selects both)
	std::vector<quint32> nodes;
	for (quint32 id : scene->nodeIds())
	{
		const NLMTLDOC::SSceneNode *node = scene->node(id);
		if (node && node->Name == message.Node)
			nodes.push_back(id);
	}
	if (nodes.empty())
	{
		m_Window->showHint(QString("No node of the scene is named '%1'.").arg(message.Node), 5000);
		return;
	}
	scene->selectNodes(nodes);
}

void CSessionController::onLoadFailed(const QString &path, const QString &reason)
{
	if (!sameFile(path, m_ScenePath))
		return;
	const QString said = QString("%1 cannot be opened: %2").arg(fileNameOf(path), reason);
	nlwarning("Material editor: %s", said.toUtf8().constData());
	// (the file is named once: its reason names it by its whole path)
	QString shown = said;
	for (const QString &name : { path, QDir::toNativeSeparators(path) })
		shown.replace(QString("'%1'").arg(name), "it");
	m_Window->showMessage(ProblemError, CMainWindow::LoadTopic, shown, said);
	// the Messages tab: what the failed load said, at least why it failed
	IEditorDocument *failed = m_Session->document(path);
	QVector<SLoadMessage> messages = failed ? failed->loadMessages() : QVector<SLoadMessage>();
	if (messages.isEmpty())
	{
		SLoadMessage why;
		why.Level = ProblemError;
		why.Text = QString("The scene cannot be opened: %1").arg(reason);
		messages << why;
	}
	showLoadMessages(path, messages);
	// the shown model whose revert failed: shown no more, as a model that failed to open
	activate(nullptr);
	setSceneState(SceneFailed, reason);
	updateActions();
}

void CSessionController::onDocumentClosed(const QString &path)
{
	// the open scene closed by the session itself (not by Close Scene, which lets go of it first): no scene
	if (m_SceneState == SceneOpen && sameFile(path, m_ScenePath))
	{
		activate(nullptr);
		m_ScenePath.clear();
		setSceneState(SceneNone, QString());
		forgetSceneMessages();
	}
	// the stacks of the models that left the session leave the undo group (one whose load still runs in its
	// thread is deleted later)
	QUndoGroup *group = m_Window->undoGroup();
	QList<QUndoStack *> kept;
	for (IEditorDocument *document : m_Session->documents())
		kept << document->undoStack();
	for (QUndoStack *stack : group->stacks())
	{
		if (!kept.contains(stack))
			group->removeStack(stack);
	}
	if (!m_Active)
		activate(nullptr);
	updateActions();
}

void CSessionController::adopt(IEditorDocument *document)
{
	QUndoGroup *group = m_Window->undoGroup();
	QUndoStack *stack = document->undoStack();
	if (!stack || group->stacks().contains(stack))
		return;
	group->addStack(stack);
	QPointer<IEditorDocument> guarded(document);
	connect(stack, &QUndoStack::cleanChanged, this, [this, guarded]() {
		if (guarded)
			updateDirty(guarded);
	});
	connect(stack, &QUndoStack::indexChanged, this, [this, guarded, stack]() {
		// the default the user's choices of the storage place give follows their undo and redo
		followStorageChoices(stack);
		if (guarded && guarded == m_Active)
			updateActions();
	});
	connect(document, &IEditorDocument::diskStateChanged, this, [this, guarded]() {
		if (guarded && guarded == m_Active)
			updateDiskNotice();
		// read-only or writable again: the assignments may be taken or refused now
		forgetAssignChecks();
		updateActions();
	});
	// materials added, removed or restructured: the answers of the assignment check are asked again
	connect(document->materials(), &IMaterialList::listChanged, this, [this, guarded]() {
		if (!guarded || guarded != m_Active)
			return;
		forgetAssignChecks();
		updateAssignActions();
	});
	connect(document, &IEditorDocument::contentReplaced, this, [this, guarded]() {
		if (!guarded)
			return;
		// a revert or a reload is done: the model's mark, and the panels on its new content
		updateDirty(guarded);
		const QString shownAt = guarded->shownAtText();
		// what that load said, in place of what the one before said
		if (sameFile(guarded->path(), m_ScenePath))
		{
			showLoadMessages(guarded->path(), guarded->loadMessages());
			const QString said = QString("%1 loaded again from disk").arg(fileNameOf(guarded->path()));
			sayLoaded(guarded, shownAt.isEmpty() ? said : QString("%1, open at %2").arg(said, shownAt));
		}
		if (guarded == m_Active)
			activate(guarded);
	});
	connect(document, &IEditorDocument::loadMessagesChanged, this, [this, guarded]() {
		// what the load said of the scene, as an edit made it (a rename gave the skeleton its root, or took it)
		if (guarded && sameFile(guarded->path(), m_ScenePath))
			m_Window->messagesPanel()->setMessages(fileNameOf(guarded->path()), guarded->loadMessages());
	});
	connect(document, &IEditorDocument::storageChanged, this, [this, guarded]() {
		if (!guarded || guarded != m_Active)
			return;
		updateStorage();
		// the tooltip of Save names the files a save writes
		updateActions();
	});
	// what a save said, whoever saved (Save, the control endpoint), and its end at a revert
	connect(document, &IEditorDocument::saveNotesChanged, this, [this, guarded]() {
		if (guarded && guarded == m_Active)
			m_Window->materialPanel()->setSaveNotes(guarded->saveWarnings());
	});
	if (IEditorScene *scene = document->scene())
	{
		connect(scene, &IEditorScene::selectionChanged, this, [this, guarded]() {
			if (guarded && guarded == m_Active)
				onSceneSelectionChanged();
		});
		connect(scene, &IEditorScene::currentMaterialChanged, this, [this, guarded](TMaterialId id) {
			if (guarded && guarded == m_Active)
				onCurrentMaterialChanged(id);
		});
		connect(scene, &IEditorScene::assignmentChanged, this, [this, guarded]() {
			if (guarded && guarded == m_Active)
				onAssignmentChanged();
		});
		// an edit of a property of a node can change what its shape is to the export, and with it the category of the
		// view filter the node is of: the numbers of the Show menu follow, and which nodes of the Scene panel draw
		connect(scene, &IEditorScene::nodesChanged, this, [this, guarded]() {
			if (guarded && guarded == m_Active)
				updateShownNodes();
		});
	}
	// (and the shapes built again: a node that had none has one)
	connect(document, &IEditorDocument::nodesRebuilt, this, [this, guarded]() {
		if (guarded && guarded == m_Active)
			updateShownNodes();
	});
	connect(document, &QObject::destroyed, this, [this]() { updateActions(); });
}

void CSessionController::activate(IEditorDocument *document)
{
	endViewDrag();
	m_Active = document;
	m_Edited = 0;
	m_Selected = 0;
	forgetAssignChecks();
	m_Samples->clear();
	m_Window->materialPanel()->setTarget(nullptr);
	m_MultiSub->setMaterial(nullptr, 0);
	m_Window->setMultiSubVisible(false);
	m_Selecting = true;
	m_Window->materialsPanel()->setList(document ? document->materials() : nullptr);
	m_Window->scenePanel()->setScene(document ? document->scene() : nullptr, document ? document->materials() : nullptr);
	m_Window->nodePage()->setScene(document ? document->scene() : nullptr);
	m_Selecting = false;
	// a numbered level of detail is of the session and of the model shown: another model opens at what the settings keep
	m_Window->resetNumberedLod();
	m_Scene->setDocument(document);
	m_Scene->setSelectionLod(selectedLodSlots());
	m_Scene->setOutlinedNodes(selectedViewNodes());
	if (document)
	{
		m_Window->undoGroup()->setActiveStack(document->undoStack());
		document->checkDisk();
	}
	else
	{
		m_Window->undoGroup()->setActiveStack(nullptr);
	}
	m_Window->setDocumentTitle(document ? document->path() : QString(), document && document->isDirty());
	m_Window->materialPanel()->setSaveNotes(document ? document->saveWarnings() : QStringList());
	updateStorage();
	m_Window->fileNotices()->clearNotice(s_SaveNotice);
	updateDiskNotice();
	updateViewLightmaps();
	// the selection the model keeps (a reload starts without one)
	if (IEditorScene *scene = activeScene())
	{
		if (!scene->selectedNodes().empty())
			onSceneSelectionChanged();
		if (scene->currentMaterial() != 0)
			onCurrentMaterialChanged(scene->currentMaterial());
	}
	updateActions();
}

void CSessionController::updateStorage()
{
	m_Window->materialPanel()->setStorage(m_Active ? m_Active->storageState() : IEditorDocument::SStorageState());
}

void CSessionController::updateViewLightmaps()
{
	if (!m_Active)
		return;
	QString unavailable;
	const bool available = m_Lightmaps->available(&unavailable);
	m_Active->setViewLightmaps(available && m_Window->lighting()->lighting().Lightmaps, available ? QString() : unavailable);
}

// ---------------------------------------------------------------------------------------------
// Materials

void CSessionController::onGridSelected(TMaterialId id)
{
	if (m_Selecting)
		return;
	IMaterialList *list = m_Active ? m_Active->materials() : nullptr;
	SMaterialEntry entry;
	if (!list || id == 0 || !list->entry(id, entry))
	{
		m_Selected = 0;
		m_MultiSub->setMaterial(nullptr, 0);
		m_Window->setMultiSubVisible(false);
		m_Window->scenePanel()->setMarkedMaterial(0);
		setEdited(0);
		updateAssignActions();
		return;
	}
	m_Selected = id;
	// the material becomes the current one of the model; the selection of nodes stays, the Scene panel marks
	// the nodes that use it
	if (IEditorScene *scene = activeScene())
	{
		const bool following = m_FollowingSelection;
		m_FollowingSelection = true;
		scene->setCurrentMaterial(id);
		m_FollowingSelection = following;
	}
	m_Window->scenePanel()->setMarkedMaterial(id);
	updateAssignActions();
	if (entry.Kind == SMaterialEntry::KindMultiSub)
	{
		m_MultiSub->setMaterial(list, id);
		m_Window->setMultiSubVisible(true);
		// the first slot that holds a material
		const QVector<SSubMaterialSlot> slots_ = list->subMaterials(id);
		for (const SSubMaterialSlot &slot : slots_)
		{
			if (slot.Material != 0)
			{
				m_MultiSub->setSelectedSlot(slot.Slot);
				setEdited(slot.Material);
				return;
			}
		}
		setEdited(0);
		return;
	}
	if (entry.Parent != 0)
	{
		// a sub-material in a slot of its own: its Multi/Sub-Object panel shows its place
		if (m_MultiSub->material() != entry.Parent)
			m_MultiSub->setMaterial(list, entry.Parent);
		m_Window->setMultiSubVisible(true);
		m_MultiSub->setSelectedSlot(entry.ParentSlot);
		setEdited(id);
		return;
	}
	m_MultiSub->setMaterial(nullptr, 0);
	m_Window->setMultiSubVisible(false);
	setEdited(id);
}

void CSessionController::onSubMaterialSelected(TMaterialId id, int slot)
{
	Q_UNUSED(slot);
	setEdited(id);
}

void CSessionController::setEdited(TMaterialId id)
{
	m_Edited = id;
	IMaterialEditTarget *target = (m_Active && id != 0) ? m_Active->materials()->editTarget(id) : nullptr;
	m_Window->materialPanel()->setTarget(target);
	if (!m_FollowingSelection)
		m_Scene->flash(id);
}

bool CSessionController::selectMaterial(TMaterialId id)
{
	if (!m_Active)
		return false;
	IMaterialList *list = m_Active->materials();
	SMaterialEntry entry;
	if (!list->entry(id, entry))
		return false;
	CMaterialsPanel *panel = m_Window->materialsPanel();
	if (panel->hasMaterial(id))
	{
		m_Selecting = true;
		panel->selectMaterial(id);
		m_Selecting = false;
		if (m_Selected != id || m_Edited == 0)
			onGridSelected(id);
		return true;
	}
	return false;
}

TMaterialId CSessionController::findMaterial(const QString &name) const
{
	if (!m_Active)
		return 0;
	IMaterialList *list = m_Active->materials();
	const QVector<TMaterialId> top = list->topLevel();
	for (TMaterialId id : top)
	{
		SMaterialEntry entry;
		if (list->entry(id, entry) && entry.Name == name)
			return id;
	}
	for (TMaterialId id : top)
	{
		const QVector<SSubMaterialSlot> slots_ = list->subMaterials(id);
		for (const SSubMaterialSlot &slot : slots_)
		{
			SMaterialEntry entry;
			if (slot.Material != 0 && list->entry(slot.Material, entry) && entry.Name == name)
				return slot.Material;
		}
	}
	for (TMaterialId id : list->allMaterials())
	{
		SMaterialEntry entry;
		if (list->entry(id, entry) && entry.Name == name)
			return id;
	}
	return 0;
}

// ---------------------------------------------------------------------------------------------
// Nodes

void CSessionController::selectNodes(const std::vector<quint32> &nodes, TMaterialId material)
{
	if (IEditorScene *scene = activeScene())
		scene->selectNodes(nodes, material);
}

void CSessionController::onTreeSelected(const std::vector<quint32> &nodes)
{
	if (m_FollowingSelection)
		return;
	// the tree has the selection already: it is not set into it again while the tree tells it (a drag over its rows
	// goes on, the rows stay where they are)
	m_SelectingInTree = true;
	selectNodes(nodes);
	m_SelectingInTree = false;
}

void CSessionController::onSceneSelectionChanged()
{
	IEditorScene *scene = activeScene();
	if (!scene)
		return;
	forgetAssignChecks();
	if (!m_SelectingInTree)
	{
		m_FollowingSelection = true;
		m_Window->scenePanel()->showSelection(scene->selectedNodes());
		m_FollowingSelection = false;
	}
	// the selected nodes flash in the view (View > Highlight Selection) and keep their outline (View > Selection Outline)
	m_Scene->flashNodes(selectedViewNodes());
	m_Scene->setSelectionLod(selectedLodSlots());
	m_Scene->setOutlinedNodes(selectedViewNodes());
	updateAssignActions();
	const std::vector<quint32> selected = scene->selectedNodes();
	if (selected.size() == 1)
	{
		const NLMTLDOC::SSceneNode *n = scene->node(selected.front());
		if (n)
			m_Window->showHint(QString("%1 (%2)").arg(n->Name.isEmpty() ? QString("(no name)") : n->Name, n->ClassName), 4000);
	}
	else if (selected.size() > 1)
	{
		m_Window->showHint(QString("%1 nodes selected").arg(selected.size()), 4000);
	}
}

void CSessionController::onCurrentMaterialChanged(TMaterialId id)
{
	if (m_FollowingSelection)
		return;
	forgetAssignChecks();
	// the material of the selected node (the sub-material of a picked face) in the Materials panel and the
	// Material panel; the selection of nodes stays
	m_FollowingSelection = true;
	if (id == 0)
	{
		m_Selecting = true;
		m_Window->materialsPanel()->clearSelection();
		m_Selecting = false;
		m_Selected = 0;
		m_Window->scenePanel()->setMarkedMaterial(0);
		m_MultiSub->setMaterial(nullptr, 0);
		m_Window->setMultiSubVisible(false);
		setEdited(0);
	}
	else
	{
		selectMaterial(id);
	}
	m_FollowingSelection = false;
	updateAssignActions();
}

void CSessionController::onAssignmentChanged()
{
	forgetAssignChecks();
	// a material a node takes or leaves may move between the sections of the Materials panel: made again only then
	m_Selecting = true;
	m_Window->materialsPanel()->refreshUses();
	m_Selecting = false;
	updateAssignActions();
}

QVector<quint32> CSessionController::selectedViewNodes() const
{
	QVector<quint32> views;
	IEditorScene *scene = activeScene();
	if (!scene)
		return views;
	for (quint32 node : scene->selectedNodes())
	{
		// a LOD with the multi-LOD shape it is part of, as the document says
		for (quint32 view : scene->viewNodes(node, true))
		{
			if (!views.contains(view))
				views.append(view);
		}
	}
	return views;
}

std::vector<std::pair<quint32, uint>> CSessionController::selectedLodSlots() const
{
	// a selected LOD node shows its level in the shapes it is a slot of; of two selected levels of one shape the one selected last
	std::vector<std::pair<quint32, uint>> levels;
	IEditorScene *scene = activeScene();
	if (!scene)
		return levels;
	for (quint32 node : scene->selectedNodes())
	{
		const QVector<QPair<quint32, uint>> shown = scene->nodeLodSlots(node);
		for (const QPair<quint32, uint> &slot : shown)
		{
			for (size_t i = 0; i < levels.size(); ++i)
			{
				if (levels[i].first == slot.first)
				{
					levels.erase(levels.begin() + (std::ptrdiff_t)i);
					break;
				}
			}
			levels.push_back(std::make_pair(slot.first, slot.second));
		}
	}
	return levels;
}

void CSessionController::onViewClicked(const QPoint &pixel, Qt::KeyboardModifiers modifiers)
{
	clickView(pixel, pickOf(modifiers));
}

CSessionController::TPick CSessionController::pickOf(Qt::KeyboardModifiers modifiers)
{
	if (modifiers & Qt::AltModifier)
		return PickRemove;
	if (modifiers & Qt::ControlModifier)
		return PickToggle;
	if (modifiers & Qt::ShiftModifier)
		return PickAdd;
	return PickReplace;
}

bool CSessionController::pressView(const QPoint &pixel, Qt::KeyboardModifiers modifiers)
{
	quint32 view = 0;
	uint index = 0;
	TMaterialId material = 0;
	const bool hit = m_Scene->pickPlace(pixel.x(), pixel.y(), view, index, material);
	IEditorScene *scene = activeScene();
	const bool something = scene ? (hit && scene->nodeOfViewNode(view) != 0) : (hit && material != 0);
	// the keys of a pick (pickOf): Meta is not one of them, so a press with it alone is a plain one
	const bool modified = pickOf(modifiers) != PickReplace;
	// empty space without modifiers: the view pans, or clears the selection on the release of a click (clickView). The
	// ground of landscape zones is empty space for the pan, else a scene of zones, all ground, could not be panned with the
	// left button: a click on it selects its zone on the release, as a click on empty space picks again there
	const bool ground = something && view >= ZoneViewNodeBase;
	if ((!something || ground) && !modified)
		return false;
	applyPick(hit, view, material, pickOf(modifiers));
	return true;
}

void CSessionController::clickView(const QPoint &pixel, TPick pick)
{
	quint32 view = 0;
	uint index = 0;
	TMaterialId material = 0;
	const bool hit = m_Scene->pickPlace(pixel.x(), pixel.y(), view, index, material);
	applyPick(hit, view, material, pick);
}

void CSessionController::applyPick(bool hit, quint32 view, TMaterialId material, TPick pick)
{
	IEditorScene *scene = activeScene();
	if (!scene)
	{
		// a model without a node tree: the material under the cursor (Alt takes nothing away from it)
		if (hit && material != 0 && pick != PickRemove)
			selectMaterial(material);
		return;
	}
	const quint32 node = hit ? scene->nodeOfViewNode(view) : 0;
	std::vector<quint32> selection = scene->selectedNodes();
	if (node == 0)
	{
		// empty space clears the selection; with a key held it keeps it
		if (pick == PickReplace)
			scene->selectNodes(std::vector<quint32>());
		return;
	}
	if (pick != PickReplace)
	{
		// a node added makes the sub-material of its face current; one taken away leaves the current material
		const std::vector<quint32>::iterator it = std::find(selection.begin(), selection.end(), node);
		const bool selected = it != selection.end();
		const bool adding = !selected && pick != PickRemove;
		const bool removing = selected && (pick == PickToggle || pick == PickRemove);
		if (adding)
			selection.push_back(node);
		else if (removing)
			selection.erase(it);
		else
			return;
		scene->selectNodes(selection, adding ? material : 0);
		return;
	}
	scene->selectNodes(std::vector<quint32>(1, node), material);
	SMaterialEntry entry;
	if (material != 0 && m_Active->materials()->entry(material, entry))
		m_Window->showHint(QString("%1: %2 (%3)").arg(scene->node(node)->Name, entry.Name, SMaterialEntry::kindName(entry.Kind)), 4000);
}

bool CSessionController::frameSelection(QString *error)
{
	const QVector<quint32> views = selectedViewNodes();
	if (views.isEmpty())
	{
		if (error)
			*error = activeScene() && !activeScene()->selectedNodes().empty() ? QString("The selected nodes draw nothing in the view to frame.")
			                                                                  : QString("No node is selected: select nodes in the Scene panel or in the view.");
		return false;
	}
	NLMISC::CAABBox box;
	if (!m_Scene->boundsOfNodes(views, box))
	{
		if (error)
			*error = "The selected nodes draw nothing in the view to frame.";
		return false;
	}
	m_Window->viewport()->core().frameBox(box);
	return true;
}

void CSessionController::setNodesShown(const std::vector<quint32> &nodes, bool shown)
{
	IEditorScene *scene = activeScene();
	if (!scene)
		return;
	for (quint32 node : nodes)
	{
		for (quint32 view : scene->viewNodes(node, false))
			m_Scene->setNodeVisible(view, shown);
	}
	m_Window->scenePanel()->refreshShown();
}

bool CSessionController::isNodeShown(quint32 node) const
{
	IEditorScene *scene = activeScene();
	if (!scene)
		return true;
	const QVector<quint32> views = scene->viewNodes(node, false);
	bool shown = views.isEmpty();
	for (quint32 view : views)
		shown = shown || m_Scene->isNodeVisible(view);
	return shown;
}

// ---------------------------------------------------------------------------------------------
// Assignment

TMaterialId CSessionController::assignableMaterial() const
{
	if (m_Selected != 0)
		return m_Selected;
	IEditorScene *scene = activeScene();
	return scene ? scene->currentMaterial() : 0;
}

void CSessionController::forgetAssignChecks()
{
	m_AssignCheck.Known = false;
	m_RemoveCheck.Known = false;
}

bool CSessionController::canAssignToSelection(TMaterialId material, QString &reason) const
{
	SAssignCheck &check = material == 0 ? m_RemoveCheck : m_AssignCheck;
	if (check.Known && check.Material == material)
	{
		reason = check.Reason;
		return check.Allowed;
	}
	check.Known = true;
	check.Material = material;
	check.Allowed = false;
	check.Reason.clear();
	IEditorScene *scene = activeScene();
	SMaterialEntry entry;
	if (!scene)
	{
		check.Reason = m_Active ? QString("This model has no node tree to assign materials in.") : QString("No scene is open.");
	}
	else if (scene->selectedNodes().empty())
	{
		check.Reason = "No node is selected: select nodes in the Scene panel or in the view.";
	}
	else if (material != 0 && !m_Active->materials()->entry(material, entry))
	{
		check.Reason = "No material is selected: select one in the Materials panel.";
	}
	else
	{
		// every selected node, each answer once (the document indexes what it looks up)
		const std::vector<quint32> nodes = scene->selectedNodes();
		int refused = 0;
		QString first;
		for (quint32 node : nodes)
		{
			QString why;
			if (scene->canAssign(node, -1, material, why))
				continue;
			if (refused++ == 0)
			{
				const NLMTLDOC::SSceneNode *n = scene->node(node);
				first = QString("'%1' cannot take it: %2").arg(n ? n->Name : QString::number(node), why);
			}
		}
		check.Allowed = refused == 0;
		if (refused == 1)
			check.Reason = first;
		else if (refused > 1)
			check.Reason = QString("%1 of the %2 selected nodes cannot take it; the first: %3").arg(refused).arg(nodes.size()).arg(first);
	}
	reason = check.Reason;
	return check.Allowed;
}

void CSessionController::updateAssignActions()
{
	QAction *assign = m_Window->assignAction();
	QAction *remove = m_Window->removeMaterialAction();
	const TMaterialId material = assignableMaterial();
	SMaterialEntry entry;
	const QString name = m_Active && material != 0 && m_Active->materials()->entry(material, entry) ? entry.Name : QString();
	QString reason;
	const bool assignable = material != 0 && canAssignToSelection(material, reason);
	if (material == 0 && reason.isEmpty())
		reason = activeScene() ? QString("No material is selected: select one in the Materials panel.") : QString("No scene is open.");
	assign->setEnabled(assignable);
	assign->setText(name.isEmpty() ? QString("&Assign to Selection") : QString("&Assign '%1' to Selection").arg(QString(name).replace('&', "&&")));
	assign->setToolTip(assignable ? QString("Assign '%1' to the selected nodes (one undo step)").arg(name) : reason);
	QString removeReason;
	const bool removable = canAssignToSelection(0, removeReason);
	remove->setEnabled(removable);
	remove->setToolTip(removable ? QString("Take the material away from the selected nodes (one undo step)") : removeReason);
}

bool CSessionController::assignToSelection(TMaterialId material, QString *error)
{
	IEditorScene *scene = activeScene();
	QString reason;
	if (!canAssignToSelection(material, reason))
	{
		if (error)
			*error = reason;
		return false;
	}
	QString why;
	if (!scene->assign(scene->selectedNodes(), material, -1, why))
	{
		if (error)
			*error = why;
		return false;
	}
	if (QUndoStack *stack = m_Active->undoStack())
		m_Window->showHint(stack->undoText(), 5000);
	return true;
}

bool CSessionController::assignTo(quint32 node, int primitive, TMaterialId material, QString *error)
{
	IEditorScene *scene = activeScene();
	if (!scene)
	{
		if (error)
			*error = "No scene is open.";
		return false;
	}
	QString why;
	if (!scene->canAssign(node, primitive, material, why) || !scene->assign(std::vector<quint32>(1, node), material, primitive, why))
	{
		const NLMTLDOC::SSceneNode *n = scene->node(node);
		if (error)
			*error = QString("'%1' cannot take it: %2").arg(n ? n->Name : QString::number(node), why);
		return false;
	}
	if (QUndoStack *stack = m_Active->undoStack())
		m_Window->showHint(stack->undoText(), 5000);
	return true;
}

TMaterialId CSessionController::draggedMaterial(const QMimeData *data) const
{
	if (!data || !m_Active)
		return 0;
	TMaterialId id = 0;
	if (!CMaterialsPanel::materialOfDrag(data, m_Active->materials(), id))
		return 0;
	return id;
}

bool CSessionController::viewDropAt(const QPoint &pixel, const QMimeData *data, bool drop)
{
	IEditorScene *scene = activeScene();
	const TMaterialId material = draggedMaterial(data);
	if (!scene || material == 0)
		return false;
	// what is drawn where, read once per drag: the cursor moves over it without drawing the scene again
	if (m_DropPick.empty())
	{
		std::vector<CSceneBinding::SPickCode> codes;
		if (!m_Scene->pickMap(m_DropPick, m_DropPickWidth, m_DropPickHeight, codes))
			return false;
		m_DropPlaces.clear();
		for (const CSceneBinding::SPickCode &code : codes)
		{
			SPickPlace place;
			place.ViewNode = code.Node;
			place.Index = code.Index;
			m_DropPlaces.push_back(place);
		}
	}
	quint32 view = 0;
	uint index = 0;
	if (pixel.x() >= 0 && pixel.y() >= 0 && (uint)pixel.x() < m_DropPickWidth && (uint)pixel.y() < m_DropPickHeight)
	{
		const quint32 code = m_DropPick[(size_t)pixel.y() * m_DropPickWidth + pixel.x()];
		if (code >= 1 && code <= m_DropPlaces.size())
		{
			view = m_DropPlaces[code - 1].ViewNode;
			index = m_DropPlaces[code - 1].Index;
		}
	}
	const quint32 node = view ? scene->nodeOfViewNode(view) : 0;
	if (node == 0)
	{
		if (m_DropViewNode != 0)
			m_Scene->clearHeldHighlight();
		m_DropViewNode = 0;
		m_Window->showHint("Drop the material on a surface of the scene", 3000);
		return false;
	}
	// a primitive of an import: the surface picked is a material index of the node's shape, its primitive
	const NLMTLDOC::SSceneNode *n = scene->node(node);
	const int primitive = n && n->Primitives.size() > 1 && index < n->Primitives.size() ? (int)index : -1;
	QString reason;
	const bool allowed = scene->canAssign(node, primitive, material, reason);
	if (view != m_DropViewNode)
	{
		m_DropViewNode = view;
		m_Scene->setHeldHighlight(scene->viewNodes(node, true));
	}
	const QString target = primitive >= 0 ? QString("primitive %1 of '%2'").arg(primitive + 1).arg(n->Name) : QString("'%1'").arg(n->Name);
	SMaterialEntry entry;
	const QString name = m_Active->materials()->entry(material, entry) && !entry.Name.isEmpty() ? entry.Name : QString("(no name)");
	if (!drop)
	{
		m_Window->showHint(allowed ? QString("Drop to assign '%1' to %2").arg(name, target) : QString("%1 cannot take '%2': %3").arg(target, name, reason), 3000);
		return allowed;
	}
	endViewDrag();
	if (!allowed)
	{
		m_Window->showHint(QString("%1 cannot take '%2': %3").arg(target, name, reason), 6000);
		return false;
	}
	QString error;
	if (!assignTo(node, primitive, material, &error))
	{
		m_Window->showError(error);
		return false;
	}
	return true;
}

void CSessionController::endViewDrag()
{
	if (m_DropViewNode != 0)
		m_Scene->clearHeldHighlight();
	m_DropViewNode = 0;
	m_DropPick.clear();
	m_DropPlaces.clear();
	m_DropPickWidth = m_DropPickHeight = 0;
}

// ---------------------------------------------------------------------------------------------
// Saving

void CSessionController::updateDirty(IEditorDocument *document)
{
	const bool dirty = document->isDirty();
	if (document == m_Active)
	{
		m_Window->setDocumentTitle(document->path(), dirty);
		// saved, reverted or undone: nothing is left unsaved
		if (!dirty)
			m_Window->fileNotices()->clearNotice(s_SaveNotice);
		// Overwrite needs edits to write
		updateDiskNotice();
	}
	updateActions();
}

void CSessionController::updateShownNodes()
{
	updateShowCounts();
	// (the eyes, and the Meshes Only list, which is the nodes that draw)
	m_Window->scenePanel()->refreshDraws();
}

void CSessionController::updateShowCounts()
{
	std::vector<uint> counts, hidden, unresolved;
	QStringList notShown;
	if (IEditorScene *scene = activeScene())
	{
		counts.assign(ShowCategoryCount, 0);
		hidden.assign(ShowCategoryCount, 0);
		unresolved.assign(ShowCategoryCount, 0);
		for (int i = 0; i < ShowCategoryCount; ++i)
			notShown << scene->showCategoryNotShown((TShowCategory)i);
		for (quint32 node : scene->nodeIds())
		{
			const uint32 categories = scene->nodeShowCategories(node), startHidden = scene->nodeStartsHiddenCategories(node);
			const uint32 wrong = scene->nodeUnresolvedCategories(node);
			for (int i = 0; i < ShowCategoryCount; ++i)
			{
				counts[i] += (categories & showBit((TShowCategory)i)) ? 1 : 0;
				hidden[i] += (startHidden & showBit((TShowCategory)i)) ? 1 : 0;
				unresolved[i] += (wrong & showBit((TShowCategory)i)) ? 1 : 0;
			}
		}
	}
	m_Window->setShowCounts(counts, hidden, notShown, unresolved);
}

QString CSessionController::playToolTip() const
{
	if (m_Scene->hasAnimation())
		return "Play the animations of the scene (of its nodes and of its texture placements), as the game plays them, with what moves by itself "
		       "(View > While Playing)";
	// the checks under Play whose shapes the view shows, on and off
	const uint32 shown = m_Scene->shownPlayedKinds();
	QStringList on, off;
	for (const SPlayedKind &row : CSceneBinding::playedKindTable())
	{
		if (!(shown & row.Kinds))
			continue;
		const QString text = QString::fromUtf8(row.Text).remove('&');
		(m_Scene->playedKinds() & row.Kinds ? on : off) << text;
	}
	if (!on.isEmpty())
		return QString("The scene has no animation: Play moves what moves by itself in it (View > While Playing: %1)").arg(on.join(", "));
	if (!off.isEmpty())
		return QString("The scene has no animation to play, and View > While Playing leaves out what moves by itself in it (%1)").arg(off.join(", "));
	return "The scene has no animation to play, and nothing in it moves by itself";
}

void CSessionController::updateActions()
{
	QAction *save = m_Window->saveAction();
	QAction *revert = m_Window->revertAction();
	QAction *close = m_Window->closeSceneAction();
	QString reason;
	if (!m_Active)
	{
		save->setEnabled(false);
		save->setToolTip(m_SceneState == SceneLoading ? QString("Save the materials of the scene (it is being opened)") : QString("Save the materials of the scene (no scene is open)"));
		revert->setEnabled(false);
		revert->setToolTip(m_SceneState == SceneLoading ? QString("Load the scene again from disk (it is being opened)") : QString("Load the scene again from disk (no scene is open)"));
	}
	else if (!m_Active->canSave(reason))
	{
		save->setEnabled(false);
		save->setToolTip(QString("This scene cannot be saved: %1").arg(reason));
	}
	else if (saveHeld(m_Active->path(), reason))
	{
		save->setEnabled(false);
		save->setToolTip(reason);
	}
	else
	{
		save->setEnabled(m_Active->isDirty());
		// a glTF whose NeL data is in its sidecar: the assignments go into the model file
		const QString targets = m_Active->storageState().Targets;
		save->setToolTip((m_Active->isDirty() ? QString("Save the materials of %1").arg(fileNameOf(m_Active->path()))
		                                      : QString("%1 has no unsaved edits").arg(fileNameOf(m_Active->path())))
		    + (targets.isEmpty() ? QString() : QString("\n") + targets));
	}
	if (m_Active)
	{
		const bool loading = m_Session->isLoading(m_Active->path());
		const bool revertable = !loading && (m_Active->isDirty() || m_Active->isChangedOnDisk() || !m_Active->structureError().isEmpty());
		revert->setEnabled(revertable);
		revert->setToolTip(loading                          ? QString("%1 is being loaded").arg(fileNameOf(m_Active->path()))
		        : revertable && m_Active->isWritableAgain() ? QString("Load %1 again from disk: it can be written now and opens for editing").arg(fileNameOf(m_Active->path()))
		        : revertable                                ? QString("Load %1 again from disk, dropping its edits").arg(fileNameOf(m_Active->path()))
		                                                    : QString("%1 has no edits to drop").arg(fileNameOf(m_Active->path())));
	}
	close->setEnabled(!m_ScenePath.isEmpty());
	close->setToolTip(m_ScenePath.isEmpty() ? QString("No scene is open") : QString("Close %1").arg(fileNameOf(m_ScenePath)));
	m_Window->frameAction()->setEnabled(m_Active != nullptr);
	m_Window->frameSelectionAction()->setEnabled(m_Active != nullptr);
	// View > Show Frame 0: of a .max file saved at another frame, without unsaved edits (it is loaded again)
	{
		QAction *frame0 = m_Window->frame0Action();
		QString why;
		const bool loading = m_Active && m_Session->isLoading(m_Active->path());
		const bool possible = m_Active && !loading && m_Active->canShowFrame0(&why);
		frame0->setChecked(m_Active && m_Active->showsFrame0());
		frame0->setEnabled(possible && !m_Active->isDirty());
		frame0->setToolTip(!m_Active  ? QString("Show the scene at frame 0 instead of the frame its file was saved at (no scene is open)")
		        : loading             ? QString("%1 is being loaded").arg(fileNameOf(m_Active->path()))
		        : !possible           ? why
		        : m_Active->isDirty() ? QString("%1 has unsaved edits: save or revert them first, as it is loaded again at the other frame").arg(fileNameOf(m_Active->path()))
		        : m_Active->showsFrame0()
		        ? QString("Show %1 at the frame it was saved at again (it is loaded again)").arg(fileNameOf(m_Active->path()))
		        : QString("Show %1 at frame 0, as a build that runs the export plugin from a script exports it; the scene exports run the tools with "
		                  "--frame 0 (it is loaded again)")
		              .arg(fileNameOf(m_Active->path())));
	}
	updateAssignActions();
}

void CSessionController::updateDiskNotice()
{
	SFileNotice notice;
	notice.Id = s_DiskNotice;
	SFileNotice::SAction reload, overwrite;
	reload.Id = s_ReloadAction;
	reload.Text = "Reload";
	overwrite.Id = s_OverwriteAction;
	overwrite.Text = "Overwrite";
	const QString broken = m_Active ? m_Active->structureError() : QString();
	const QString name = m_Active ? fileNameOf(m_Active->path()) : QString();
	if (!broken.isEmpty())
	{
		// the editor's own copies of the file no longer agree: the way out is a reload, offered where a change on disk offers it
		notice.Text = "Reload the file to go on: the edits made since the last save are lost.";
		notice.ToolTip = broken;
		reload.ToolTip = "Load the file again from disk; the edits made here since it was last saved are dropped";
		notice.Actions << reload;
	}
	else if (m_Active && m_Active->isWritableAgain())
	{
		// the read-only file was made writable (checked out): a reload opens it for editing
		notice.Text = QString("%1 can be written now: reload it to edit it.").arg(name);
		notice.ToolTip = "The file was read-only on disk when it was loaded";
		reload.ToolTip = "Load the file again from disk: it opens for editing";
		notice.Actions << reload;
	}
	else if (m_Active && m_Active->isChangedOnDisk())
	{
		const bool edits = m_Active->isDirty();
		const QString consequence = m_Active->overwriteConsequence();
		notice.Text = edits ? QString("%1 changed on disk.").arg(name) : QString("%1 changed on disk; it has no edits here.").arg(name);
		// a version Overwrite would replace without a copy: said where the user decides, not only on hovering (the tooltips have why)
		if (edits && m_Active->overwriteWithoutCopy() && !consequence.isEmpty())
		{
			notice.Text += " Overwrite keeps no copy of the version on disk.";
			notice.ToolTip = consequence;
		}
		reload.ToolTip = "Load the file again from disk; the edits made here are dropped";
		// without edits there is nothing to write over the file: Reload takes it as it is now
		overwrite.Enabled = edits;
		overwrite.ToolTip = edits ? QString("Save the edits made here over the file on disk") + (consequence.isEmpty() ? QString() : ". " + consequence)
		                          : QString("There are no edits to write over the file; Reload takes the file as it is now");
		notice.Actions << reload << overwrite;
	}
	if (notice.Text.isEmpty())
		m_Window->fileNotices()->clearNotice(s_DiskNotice);
	else
		m_Window->fileNotices()->setNotice(notice);
	updateReadOnlyNotice();
	updateTextureFolderNotice();
}

void CSessionController::updateTextureFolderNotice()
{
	const IEditorDocument::STextureFolderNotice folders = m_Active ? m_Active->textureFolderNotice() : IEditorDocument::STextureFolderNotice();
	if (folders.Text.isEmpty())
	{
		m_Window->fileNotices()->clearNotice(s_TextureFolderNotice);
		return;
	}
	SFileNotice notice;
	notice.Id = s_TextureFolderNotice;
	notice.Level = ProblemWarning;
	notice.Text = folders.Text;
	notice.ToolTip = folders.Detail;
	m_Window->fileNotices()->setNotice(notice);
}

void CSessionController::updateReadOnlyNotice()
{
	const QString file = m_Active ? m_Active->readOnlyFile() : QString();
	// a save that failed for it says so, with what can be done, while its notice stands
	if (file.isEmpty() || m_Window->fileNotices()->hasNotice(s_SaveNotice))
	{
		m_Window->fileNotices()->clearNotice(s_ReadOnlyNotice);
		return;
	}
	SFileNotice notice;
	notice.Id = s_ReadOnlyNotice;
	// it needs attention once there are edits that cannot be saved; until then it says why the file takes none, or what an edit
	// would meet
	const bool edits = m_Active->isDirty();
	notice.Level = edits ? ProblemWarning : ProblemInformation;
	const QString name = fileNameOf(file);
	if (!m_Active->canSave(notice.ToolTip))
	{
		notice.Text = QString("%1 is read-only on disk: it takes no edits.").arg(name);
	}
	else
	{
		// (the sidecar of a model is not what the user opened)
		const QString of = sameFile(file, m_Active->path()) ? QString() : QString(" of %1").arg(fileNameOf(m_Active->path()));
		notice.Text = edits ? (of.isEmpty() ? QString("%1 is read-only on disk: its edits cannot be saved.").arg(name) : QString("%1 is read-only on disk: the edits%2 cannot be saved.").arg(name, of))
		                    : QString("%1 is read-only on disk: edits%2 cannot be saved.").arg(name, of);
		notice.ToolTip = QString("'%1' is read-only on disk (not checked out?): a save does not replace it, so edits stay in the window alone. Make it "
		                         "writable (check it out), then save.")
		                     .arg(NLMTLDOC::pathInText(file));
	}
	m_Window->fileNotices()->setNotice(notice);
}

void CSessionController::clearSaveNotice()
{
	m_Window->fileNotices()->clearNotice(s_SaveNotice);
	updateReadOnlyNotice();
}

void CSessionController::saveOrSay()
{
	QString error;
	if (saveActive(error) || error.isEmpty())
		return;
	// the edits are in the window alone, whatever is shown of it: said above the view until a save goes through. Of a file that
	// changed on disk the notice above the view has what can be done, and a save that waits for a load is no failure
	QString held;
	if (!m_Active || !m_Active->isDirty() || m_Active->isChangedOnDisk() || saveHeld(m_Active->path(), held))
	{
		m_Window->showError(error);
		return;
	}
	nlwarning("Material editor: %s", error.toUtf8().constData());
	SFileNotice notice;
	notice.Id = s_SaveNotice;
	notice.Level = ProblemError;
	// (the reason follows the file it is about, which a writer may name once more)
	const QString what = QString("%1 was not saved: ").arg(fileNameOf(m_Active->path()));
	QString reason = error.startsWith(what) ? error.mid(what.size()) : error;
	static const QRegularExpression again("^(?:'[^']*'|The sidecar) was not saved: ");
	reason.remove(again);
	notice.Text = what + shortReason(reason) + ".";
	// (the notice of the read-only file gives way to this one)
	const QString readOnly = m_Active->readOnlyFile();
	if (!readOnly.isEmpty())
		notice.Text = what + (sameFile(readOnly, m_Active->path()) ? QString("it is read-only on disk.") : QString("%1 is read-only on disk.").arg(fileNameOf(readOnly)));
	notice.ToolTip = error;
	SFileNotice::SAction retry, dismiss;
	retry.Id = s_SaveAgainAction;
	retry.Text = "Save Again";
	retry.ToolTip = "Save the edits of the file, once what stopped the save is put right";
	dismiss.Id = s_DismissSaveAction;
	dismiss.Text = "Dismiss";
	dismiss.ToolTip = "Take this notice away; the edits stay unsaved, as the title of the window says";
	notice.Actions << retry << dismiss;
	// (the save before may still be said to have gone well)
	m_Window->statusBar()->clearMessage();
	m_Window->fileNotices()->setNotice(notice);
	updateReadOnlyNotice();
}

void CSessionController::saySaved(IEditorDocument *document, const QString &said)
{
	for (const QString &line : document->saveNotes())
		nlinfo("Material editor: %s: %s", said.toUtf8().constData(), line.toUtf8().constData());
	const QStringList warnings = document->saveWarnings();
	if (warnings.isEmpty())
	{
		// it went well: that, and what became of the files, in one passing line
		m_Window->clearMessages(CMainWindow::SaveTopic);
		m_Window->showHint((QStringList(said + ".") + document->saveFileNotes()).join(" "), 8000);
		return;
	}
	// what needs attention waits for the user; the Material page lists it too, whoever saved (saveNotesChanged)
	QString first = shortReason(warnings[0]);
	if (first.size() > 1 && first[1].isLower())
		first[0] = first[0].toLower();
	const QString line = warnings.size() == 1 ? QString("%1, but %2.").arg(said, first) : QString("%1, with %2 things to look at: %3.").arg(said, QString::number(warnings.size()), first);
	const QString text = (QStringList(line) + warnings).join("\n");
	m_Window->showMessage(ProblemWarning, CMainWindow::SaveTopic, text, text);
}

void CSessionController::updateDependencies()
{
	// the files of the model the view shows (another model, or none, is no longer watched)
	IEditorDocument *document = m_Scene->document();
	const IEditorDocument::SDependencies dependencies = document ? document->viewDependencies() : IEditorDocument::SDependencies();
	if (document != m_DependencyDocument)
	{
		m_VanishedDependencies.clear();
		m_VanishedParticleSystems.clear();
	}
	m_DependencyDocument = document;
	m_DependencyUses = dependencies.Uses;
	m_DependencyParticleSystems.clear();
	for (const QString &file : dependencies.ParticleSystems)
		m_DependencyParticleSystems.insert(CDependencyWatcher::keyOf(file));
	QStringList files = dependencies.Files;
	// (and those that went, until they are back)
	for (QMap<QString, QStringList>::const_iterator it = m_VanishedDependencies.constBegin(); it != m_VanishedDependencies.constEnd(); ++it)
	{
		if (!m_DependencyUses.contains(it.key()))
		{
			files << it.key();
			m_DependencyUses.insert(it.key(), it.value());
		}
	}
	m_DependencyParticleSystems.unite(m_VanishedParticleSystems);
	// (from the files as the model read them, where it knows)
	m_Dependencies->setFiles(files, dependencies.Read);
}

void CSessionController::onDependenciesChanged(const QStringList &changed, const QStringList &vanished)
{
	IEditorDocument *document = m_Scene->document();
	if (!document)
		return;
	// the model takes them (the materials that read them, the particle systems, the flares), then the driver reads the textures
	// of the files that are there again, and the panoply colors make their variants of them again (a variant is named after the
	// stamps of its files). A file that is a particle system to the model is no texture, whether the view draws its system or not
	const std::vector<NLMTLDOC::SParticleFileNote> notes = document->dependenciesChanged(changed, vanished);
	QStringList textures, workspace;
	for (const QString &file : changed)
	{
		if (NLMTLDOC::isDirectoriesFile(file))
			workspace << file;
		else if (!m_DependencyParticleSystems.contains(CDependencyWatcher::keyOf(file)))
			textures << file;
	}
	m_Scene->reloadTextures(textures);
	for (const QString &file : vanished)
	{
		m_VanishedDependencies.insert(file, m_DependencyUses.value(file));
		if (m_DependencyParticleSystems.contains(CDependencyWatcher::keyOf(file)))
			m_VanishedParticleSystems.insert(CDependencyWatcher::keyOf(file));
	}
	for (const QString &file : changed)
	{
		m_VanishedDependencies.remove(file);
		m_VanishedParticleSystems.remove(CDependencyWatcher::keyOf(file));
	}
	m_Panoply->setChoice(m_Panoply->enabled(), m_Panoply->colors());
	// said in the log, a line for each file, and in the status bar
	const auto uses = [this](const QString &file) {
		const QStringList what = m_DependencyUses.value(file);
		return what.isEmpty() ? QString() : QString(" (%1)").arg(what.join("; "));
	};
	// (a particle system file the view does not draw as it is now is said by its note alone, with what the view shows meanwhile)
	const auto noteOf = [&notes](const QString &file) -> const NLMTLDOC::SParticleFileNote * {
		for (const NLMTLDOC::SParticleFileNote &note : notes)
			if (QDir::cleanPath(QDir::fromNativeSeparators(note.File)).compare(QDir::cleanPath(QDir::fromNativeSeparators(file)), Qt::CaseInsensitive) == 0)
				return &note;
		return nullptr;
	};
	QStringList shown, notLoaded, reasons;
	for (const QString &file : changed)
	{
		if (!noteOf(file) && !workspace.contains(file))
			shown << file;
	}
	for (const QString &file : vanished)
		if (NLMTLDOC::isDirectoriesFile(file))
			workspace << file;
	for (const QString &file : workspace)
		nlinfo("Material editor: '%s' changed on disk: the texture folders of the build workspace are read again, %d of them", NLMTLDOC::pathInText(file).toUtf8().constData(),
		    m_Session->textureLookupFolderCount());
	for (const QString &file : shown)
		nlinfo("Material editor: '%s' changed on disk: the view shows it as it is now%s", NLMTLDOC::pathInText(file).toUtf8().constData(), uses(file).toUtf8().constData());
	// (the status bar gives the files as the window shows paths, its tooltip and the log whole)
	QStringList gone, goneShown;
	const auto tell = [this, &gone, &goneShown](const QString &file, const QString &what) {
		gone << QString("'%1' %2").arg(NLMTLDOC::pathInText(file), what);
		goneShown << QString("'%1' %2").arg(m_Window->shownPath(file), what);
	};
	for (const QString &file : vanished)
	{
		if (workspace.contains(file))
			continue;
		// what the view shows meanwhile: what the note of a particle system file says, a texture is what the path rules find now
		const NLMTLDOC::SParticleFileNote *note = noteOf(file);
		const QString meanwhile = note ? note->Meanwhile
		                               : QString("the view shows magenta checks in its place until it is back, or the file the texture folders give for its name");
		tell(file, QString("is no longer on disk%1: %2.").arg(uses(file), meanwhile));
	}
	// the files there that do not load: those that changed or appeared, and another file read in place of one gone
	for (const NLMTLDOC::SParticleFileNote &note : notes)
	{
		if (!note.Gone)
		{
			tell(note.File, QString("%1: %2.").arg(note.Why, note.Meanwhile));
			notLoaded << note.File;
			reasons << note.Why;
			continue;
		}
		bool told = false;
		for (const QString &file : vanished)
			told = told || noteOf(file) == &note;
		// (a file gone by the time the model read it again)
		if (!told)
			tell(note.File, QString("%1: %2.").arg(note.Why, note.Meanwhile));
		if (!note.Other.isEmpty())
		{
			notLoaded << note.Other;
			reasons << note.OtherWhy;
		}
	}
	if (!shown.isEmpty())
		m_Window->showHint(shown.size() == 1 ? QString("%1 changed on disk: the view shows it as it is now").arg(fileNameOf(shown[0]))
		                                     : QString("%1 files changed on disk: the view shows them as they are now").arg(shown.size()),
		    8000);
	else if (!workspace.isEmpty())
		m_Window->showHint("The build workspace changed on disk: its texture folders are read again", 8000);
	// (each in the log too, as every error of the status bar)
	for (int i = 0; i < gone.size(); ++i)
		m_Window->showError(gone[i], goneShown[i]);
	// the Messages tab: the problems of the textures as they are now; the panoply of the workspace as it is now
	texturesLookedUp(document);
	if (!workspace.isEmpty())
		m_PanoplyTimer->start();
	emit dependenciesTaken(changed, vanished, notLoaded, reasons);
}

void CSessionController::texturesLookedUp(IEditorDocument *document)
{
	if (sameFile(document->path(), m_ScenePath))
		m_Window->messagesPanel()->setMessages(fileNameOf(document->path()), document->loadMessages());
	updateTextureFolderNotice();
	// what the view reads now
	m_DependencyTimer->start();
}

void CSessionController::onWindowActivated()
{
	// the file may have changed while another program had the focus, and so may its backup, which decides what Overwrite
	// does to the version on disk
	if (m_Active)
	{
		m_Active->checkDisk();
		if (m_Active->isChangedOnDisk())
			updateDiskNotice();
	}
}

QStringList CSessionController::dirtyFiles() const
{
	QStringList files;
	IEditorDocument *document = m_ScenePath.isEmpty() ? nullptr : m_Session->document(m_ScenePath);
	if (document && document->isDirty())
		files << fileNameOf(document->path());
	return files;
}

bool CSessionController::saveDocument(IEditorDocument *document, QString &error)
{
	if (!document->isDirty())
		return true;
	if (saveHeld(document->path(), error))
		return false;
	prepareThumbnail(document);
	if (!document->save(error))
	{
		// (its file may have become read-only on disk meanwhile)
		document->checkDisk();
		if (document->isChangedOnDisk() && document == m_Active)
			updateDiskNotice();
		error = QString("%1 was not saved: %2").arg(fileNameOf(document->path()), error);
		return false;
	}
	updateDirty(document);
	saySaved(document, QString("%1 saved").arg(fileNameOf(document->path())));
	reportThumbnail(document);
	return true;
}

void CSessionController::prepareThumbnail(IEditorDocument *document)
{
	// the picture of the thumbnail comes from the view, when it shows the scene saved
	CViewportWidget *view = m_Window->viewport();
	if (view && m_Scene && m_Scene->document() == document)
		document->setThumbnailSource([view](uint width, uint height, std::vector<uint8> &rgb, QString &why) { return view->thumbnailPicture(width, height, rgb, why); });
	else
		document->setThumbnailSource(std::function<bool(uint, uint, std::vector<uint8> &, QString &)>());
}

void CSessionController::reportThumbnail(IEditorDocument *document)
{
	// a thumbnail kept as it was: information in the Messages of the scene, once, and in the log
	const QString note = document->thumbnailNote();
	if (note.isEmpty())
		return;
	const QString file = fileNameOf(document->path());
	nlinfo("Material editor: %s: %s", file.toUtf8().constData(), note.toUtf8().constData());
	CMessagesPanel *panel = m_Window->messagesPanel();
	if (!panel || panel->scene() != file)
		return;
	SLoadMessage message;
	message.Level = ProblemInformation;
	message.Text = note.left(1).toUpper() + note.mid(1) + ".";
	QVector<SLoadMessage> messages = panel->messages();
	if (messages.contains(message))
		return;
	messages.push_back(message);
	panel->setMessages(file, messages);
}

bool CSessionController::saveActive(QString &error)
{
	if (!m_Active)
	{
		error = "No scene is open.";
		return false;
	}
	return saveDocument(m_Active, error);
}

CSessionController::TRevertResult CSessionController::revertActive(TUnsavedEdits unsaved, QString &error)
{
	if (!m_Active)
	{
		error = "No scene is open.";
		return RevertFailed;
	}
	IEditorDocument *document = m_Active;
	if (document->isDirty())
	{
		// the edits and their undo steps go: asked once, as closing asks; the endpoint never asks (it drops them when
		// told to, else it refuses)
		QUndoStack *stack = document->undoStack();
		const int steps = stack ? (stack->cleanIndex() >= 0 ? qAbs(stack->index() - stack->cleanIndex()) : stack->count()) : 0;
		bool drop = false;
		if (unsaved == UnsavedRefuse)
		{
			error = QString("%1 has unsaved edits (%2 %3): they are lost when it is loaded again").arg(fileNameOf(document->path()), QString::number(steps), steps == 1 ? QString("step") : QString("steps"));
			return RevertFailed;
		}
		if (unsaved == UnsavedDiscard)
		{
			drop = true;
		}
		else if (m_RevertQuestion)
		{
			drop = m_RevertQuestion(fileNameOf(document->path()), steps);
		}
		else
		{
			QMessageBox box(QMessageBox::Warning, "NeL Material Editor",
			    QString("Drop the unsaved edits of %1 (%2 %3) and load the file again? This cannot be undone.")
			        .arg(fileNameOf(document->path()), QString::number(steps), steps == 1 ? QString("step") : QString("steps")),
			    QMessageBox::NoButton, m_Window);
			QPushButton *dropButton = box.addButton("Drop the Edits", QMessageBox::DestructiveRole);
			box.addButton(QMessageBox::Cancel);
			box.exec();
			drop = box.clickedButton() == dropButton;
		}
		if (!drop)
			return RevertCancelled;
	}
	// as the model opened: in the background, the progress in the status bar; contentReplaced (or the failure
	// of the load) follows
	if (!document->revert(error))
	{
		error = QString("%1 was not loaded again: %2").arg(fileNameOf(document->path()), error);
		return RevertFailed;
	}
	updateDiskNotice();
	updateActions();
	return RevertLoading;
}

bool CSessionController::showFrame0Active(bool on, QString &error)
{
	if (!m_Active)
	{
		error = "No scene is open.";
		return false;
	}
	if (!m_Active->setShowFrame0(on, error))
	{
		error = QString("%1 is not shown at %2: %3").arg(fileNameOf(m_Active->path()), on ? QString("frame 0") : QString("the frame it was saved at"), error);
		return false;
	}
	updateDiskNotice();
	updateActions();
	return true;
}

bool CSessionController::overwriteActive(QString &error)
{
	if (!m_Active)
	{
		error = "No scene is open.";
		return false;
	}
	if (saveHeld(m_Active->path(), error))
		return false;
	prepareThumbnail(m_Active);
	if (!m_Active->overwrite(error))
	{
		error = QString("%1 was not saved: %2").arg(fileNameOf(m_Active->path()), error);
		return false;
	}
	updateDirty(m_Active);
	updateDiskNotice();
	saySaved(m_Active, QString("%1 saved over the file on disk").arg(fileNameOf(m_Active->path())));
	reportThumbnail(m_Active);
	return true;
}

bool CSessionController::chooseStorage(bool inFile, TStorageChoice by, QString &error)
{
	if (!m_Active)
	{
		error = "No scene is open.";
		return false;
	}
	const bool before = m_Settings->nelDataInFile();
	const bool chosen = m_Active->setStorageInFile(inFile, error);
	if (chosen && by == StorageChosenByUser)
	{
		// the default of the next glTF that holds no NeL data is what the user chose in the panel; the step of the
		// choice carries it (undoing it puts the default back, redoing it chooses again)
		QUndoStack *stack = m_Active->undoStack();
		const quint64 serial = stack && stack->index() > 0 ? NLMTLDOC::CDocumentCommand::serialOf(stack->command(stack->index() - 1)) : 0;
		if (serial != 0)
		{
			SStorageChoice choice;
			choice.Stack = stack;
			choice.Index = stack->index();
			choice.Serial = serial;
			choice.Before = before;
			choice.After = inFile;
			m_StorageChoices.push_back(choice);
		}
		else
		{
			nlwarning("Material editor: the choice of the storage place is no step of a document's history: the default follows it, not its undo");
		}
		rememberStorage(inFile);
	}
	updateStorage();
	return chosen;
}

void CSessionController::rememberStorage(bool inFile)
{
	if (m_Settings->nelDataInFile() != inFile)
		m_Settings->setNelDataInFile(inFile);
	m_Session->setPreferredStorage(inFile);
}

void CSessionController::followStorageChoices(QUndoStack *stack)
{
	// the choices of the user in this history that are done now: the last gives the default; none done: the default
	// before the first
	bool any = false;
	bool remembered = false;
	for (std::vector<SStorageChoice>::iterator it = m_StorageChoices.begin(); it != m_StorageChoices.end();)
	{
		if (!it->Stack)
		{
			it = m_StorageChoices.erase(it);
			continue;
		}
		if (it->Stack != stack)
		{
			++it;
			continue;
		}
		// a step dropped by an edit after its undo, another step in its place, is no choice any more (its undo put the
		// default back)
		if (it->Index > stack->count() || NLMTLDOC::CDocumentCommand::serialOf(stack->command(it->Index - 1)) != it->Serial)
		{
			it = m_StorageChoices.erase(it);
			continue;
		}
		if (!any)
		{
			any = true;
			remembered = it->Before;
		}
		if (stack->index() >= it->Index)
			remembered = it->After;
		++it;
	}
	if (any)
		rememberStorage(remembered);
}

bool CSessionController::confirmClose()
{
	QString error;
	if (settleUnsavedEdits(UnsavedAsk, &error))
		return true;
	if (!error.isEmpty())
		m_Window->showError(error);
	return false;
}

// ---------------------------------------------------------------------------------------------
// Textures

void CSessionController::setThumbnailFolder(const QString &folder)
{
	m_ThumbnailFolder = folder;
	m_Thumbnails.reset();
}

void CSessionController::forgetThumbnails()
{
	m_Thumbnails.reset();
}

bool CSessionController::chooseTexture(QWidget *parent, const QString &title, const QString &currentFile, QString &chosen)
{
	// thumbnails at the display scale of the window, so that they are sharp at 125 and 150 %
	const int size = qRound(NLMTLUI::CThumbnailCache::DefaultSize * qMax<qreal>(1.0, m_Window->devicePixelRatioF()));
	if (!m_Thumbnails || m_Thumbnails->thumbnailSize() != size)
	{
		// the per-user folder of the editor (NLMTLDOC::thumbnailCacheFolder), which does not roam with the profile
		const QString cache = m_ThumbnailFolder.isNull() ? NLMTLDOC::thumbnailCacheFolder() : m_ThumbnailFolder;
		m_Thumbnails.reset(new NLMTLUI::CThumbnailCache(cache, size));
		connect(m_Thumbnails.get(), &NLMTLUI::CThumbnailCache::cacheError, m_Window, [this](const QString &text) { m_Window->showError(text); });
	}
	CDialogSettings settings(m_Settings);
	NLMTLUI::CTextureSelectDialog dialog(m_Thumbnails.get(), parent ? parent : m_Window);
	dialog.setWindowTitle(title);
	const QString model = m_Active ? m_Active->path() : QString();
	dialog.setFolders(m_Session->textureFolders(model));
	const IDocumentSession::STextureFolderNotes notes = m_Session->textureFolderNotes();
	dialog.setNotes(notes.Messages, notes.Details);
	dialog.setBrowseBase(m_Session->textureBrowseBase());
	dialog.setSettings(&settings);
	connect(&dialog, &NLMTLUI::CTextureSelectDialog::refreshRequested, &dialog, [this, &dialog, model]() {
		// the workspace and the folders read again, the folder shown listed again; the panoply settings with them
		m_Session->refreshTextureFolders();
		if (IEditorDocument *shown = m_Scene->document())
			texturesLookedUp(shown);
		m_PanoplyTimer->start();
		dialog.replaceFolders(m_Session->textureFolders(model));
		const IDocumentSession::STextureFolderNotes again = m_Session->textureFolderNotes();
		dialog.setNotes(again.Messages, again.Details);
	});
	if (!currentFile.isEmpty())
		dialog.setCurrentFile(currentFile);
	if (m_DialogObserver)
		QTimer::singleShot(0, &dialog, [this, &dialog]() { m_DialogObserver(dialog); });
	if (dialog.exec() != QDialog::Accepted)
		return false;
	chosen = dialog.selectedFile();
	return !chosen.isEmpty();
}

void CSessionController::showInFolder(const QString &file)
{
	const QFileInfo info(file);
#ifdef Q_OS_WIN
	QProcess::startDetached("explorer.exe", QStringList() << "/select," + NLMTLDOC::pathInText(info.absoluteFilePath()));
#else
	QDesktopServices::openUrl(QUrl::fromLocalFile(info.absolutePath()));
#endif
}
