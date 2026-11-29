/**
 * \file main_window.cpp
 * \brief The main window of the NeL Material Editor, laid out as the sketch: Browse, Models and
 * Materials on the left, the view and the Multi/Sub-Object panel in the centre, the Material panel
 * on the right.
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
#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QColorDialog>
#include <QComboBox>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QSplitter>
#include <QStackedWidget>
#include <QStatusBar>
#include <QToolBar>
#include <QToolButton>
#include <QTreeView>
#include <QUndoGroup>

#include "ui/main_window.h"
#include "editor_settings.h"
#include "icons.h"
#include "theme.h"
#include "ui/folder_tree_model.h"
#include "ui/lighting_controller.h"
#include "ui/lighting_panel.h"
#include "viewport/lightmap_preview.h"
#include "ui/material_list_model.h"
#include "ui/material_panel.h"
#include "ui/materials_panel.h"
#include "ui/model_formats.h"
#include "ui/model_list_model.h"
#include "ui/panel_frame.h"
#include "ui/session_controller.h"
#include "viewport/scene_binding.h"
#include "viewport/viewport_widget.h"
#include "widgets/rollout.h"

#include <nel/misc/debug.h>

namespace {

/// The names the splitter sizes are saved under.
const char *s_ColumnsName = "columns";
const char *s_LeftName = "left";
const char *s_CentreName = "centre";

/// Proportions of the sketch, in percent.
const int s_LeftColumn = 25;
const int s_RightColumn = 30;

/// View > Lighting > File Lights lists this many lights of a file; the panel lists them all.
const int s_FileLightsInMenu = 40;

QColor toQColor(const NLMISC::CRGBA &colour)
{
	return QColor(colour.R, colour.G, colour.B);
}

NLMISC::CRGBA toRgba(const QColor &colour)
{
	return NLMISC::CRGBA((uint8)colour.red(), (uint8)colour.green(), (uint8)colour.blue());
}

QList<int> percentages(int total, const QList<int> &parts)
{
	QList<int> sizes;
	for (int part : parts)
		sizes.append(total * part / 100);
	return sizes;
}

} // namespace

CMainWindow::CMainWindow(CEditorSettings *settings, TViewportDriver driver, QWidget *parent)
    : QMainWindow(parent)
    , m_Settings(settings)
    , m_ActiveDriver(driver)
{
	setObjectName("mainWindow");
	setWindowTitle("NeL Material Editor");
	setWindowIcon(Icons::app());

	m_UndoGroup = new QUndoGroup(this);
	qApp->installEventFilter(this);
	createActions();
	createPanels();
	m_Lighting = new CLightingController(m_Settings, &m_Viewport->core(), this);
	m_LightingPopup = new CLightingPopup(m_Lighting, this, this);
	createMenus();
	createToolBar();
	createStatusBar();

	// until a model is loaded the view shows a sphere, so it is never empty
	m_Viewport->core().setTestObjectVisible(true);
	applyViewportOptions(m_Settings->viewportOptions());

	const QByteArray geometry = m_Settings->windowGeometry();
	if (geometry.isEmpty() || !restoreGeometry(geometry))
		resize(1280, 800);
}

CMainWindow::~CMainWindow()
{
	// the controller unbinds the panels it fills
	delete m_Controller;
	m_Controller = nullptr;
}

void CMainWindow::setSession(IDocumentSession *session)
{
	delete m_Controller;
	m_Controller = session ? new CSessionController(this, session, m_Settings, this) : nullptr;
	// the lights of the shown model are the File set of the lighting
	m_Lighting->setDocument(m_Controller ? m_Controller->activeDocument() : nullptr);
	if (m_Controller)
		connect(m_Controller->scene(), &CSceneBinding::documentShown, m_Lighting, &CLightingController::setDocument);
}

// ---------------------------------------------------------------------------------------------
// Construction

void CMainWindow::createActions()
{
	m_SaveAction = new QAction(Icons::save(), "&Save", this);
	m_SaveAction->setShortcut(QKeySequence::Save);
	m_SaveAction->setToolTip("Save the materials of the open model (no model is open)");
	m_SaveAction->setEnabled(false);
	connect(m_SaveAction, &QAction::triggered, this, &CMainWindow::saveRequested);

	m_SaveAllAction = new QAction(Icons::saveAll(), "Save A&ll", this);
	m_SaveAllAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S));
	m_SaveAllAction->setToolTip("No model has unsaved edits");
	m_SaveAllAction->setEnabled(false);
	connect(m_SaveAllAction, &QAction::triggered, this, &CMainWindow::saveAllRequested);

	m_RevertAction = new QAction(Icons::revert(), "&Revert", this);
	m_RevertAction->setToolTip("Load the open model again from disk, dropping its edits (no model is open)");
	m_RevertAction->setEnabled(false);
	connect(m_RevertAction, &QAction::triggered, this, &CMainWindow::revertRequested);

	m_ExitAction = new QAction("E&xit", this);
	m_ExitAction->setShortcut(QKeySequence::Quit);
	connect(m_ExitAction, &QAction::triggered, this, &QWidget::close);

	m_UndoAction = m_UndoGroup->createUndoAction(this, "&Undo");
	m_UndoAction->setIcon(Icons::undo());
	m_UndoAction->setShortcut(QKeySequence::Undo);
	m_RedoAction = m_UndoGroup->createRedoAction(this, "&Redo");
	m_RedoAction->setIcon(Icons::redo());
	m_RedoAction->setShortcut(QKeySequence::Redo);

	// the view keys work in the view (as in the Zone Painter); the menu shows them
	m_FrameAction = new QAction(Icons::frame(), "&Frame All\tZ", this);
	m_FrameAction->setToolTip("Frame the whole model (Z in the view)");
	connect(m_FrameAction, &QAction::triggered, this, [this]() { m_Viewport->frameAll(); });
	m_ViewUndoAction = new QAction("&Previous View\tShift+Z", this);
	connect(m_ViewUndoAction, &QAction::triggered, this, [this]() { m_Viewport->core().navigation().viewUndo(); });
	m_ViewRedoAction = new QAction("&Next View\tShift+Y", this);
	connect(m_ViewRedoAction, &QAction::triggered, this, [this]() { m_Viewport->core().navigation().viewRedo(); });

	m_PlayAction = new QAction(Icons::play(), "&Play Animation", this);
	m_PlayAction->setCheckable(true);
	m_PlayAction->setEnabled(false);
	m_PlayAction->setToolTip("The model has no animation to play");

	m_HighlightAction = new QAction("&Highlight Selection", this);
	m_HighlightAction->setCheckable(true);
	m_HighlightAction->setChecked(true);
	m_HighlightAction->setToolTip("The selected material flashes in the view when the selection changes");

	m_BackgroundAction = new QAction(Icons::background(), "&Background Colour...", this);
	m_BackgroundAction->setToolTip("Background colour of the view");
	connect(m_BackgroundAction, &QAction::triggered, this, &CMainWindow::chooseBackground);

	m_DriverGroup = new QActionGroup(this);
	for (int i = 0; i < ViewportDriverCount; ++i)
	{
		const TViewportDriver driver = (TViewportDriver)i;
		QAction *action = new QAction(viewportDriverLabel(driver), m_DriverGroup);
		action->setCheckable(true);
		action->setData(i);
		action->setChecked(driver == m_Settings->driver());
		connect(action, &QAction::triggered, this, [this, driver]() {
			m_Settings->setDriver(driver);
			showHint(QString("The view uses %1 from the next start; this run keeps %2.")
			        .arg(viewportDriverLabel(driver), viewportDriverLabel(m_ActiveDriver)));
		});
	}

	m_ThemeGroup = new QActionGroup(this);
	const char *themes[] = { "&System", "&Light", "&Dark" };
	for (int i = 0; i < 3; ++i)
	{
		const TTheme theme = (TTheme)i;
		QAction *action = new QAction(themes[i], m_ThemeGroup);
		action->setCheckable(true);
		action->setChecked(theme == m_Settings->theme());
		connect(action, &QAction::triggered, this, [this, theme]() {
			applyTheme(theme);
			m_Settings->setTheme(theme);
		});
	}

	m_ResetLayoutAction = new QAction("&Reset Layout", this);
	connect(m_ResetLayoutAction, &QAction::triggered, this, &CMainWindow::resetLayout);

	m_AboutAction = new QAction("&About NeL Material Editor", this);
	connect(m_AboutAction, &QAction::triggered, this, &CMainWindow::showAbout);
}

void CMainWindow::createPanels()
{
	// left: Browse, Models, Materials
	m_FolderModel = new CFolderTreeModel(this);
	m_BrowseView = new QTreeView();
	m_BrowseView->setObjectName("browseView");
	m_BrowseView->setModel(m_FolderModel);
	m_BrowseView->setHeaderHidden(true);
	m_BrowseView->setUniformRowHeights(true);
	m_BrowseView->setEditTriggers(QAbstractItemView::NoEditTriggers);
	m_BrowseView->setSelectionMode(QAbstractItemView::SingleSelection);
	m_BrowseView->setFrameShape(QFrame::NoFrame);
	m_BrowseMessage = new QLabel();
	m_BrowseMessage->setObjectName("browseMessage");
	m_BrowseMessage->setWordWrap(true);
	m_BrowseMessage->setAlignment(Qt::AlignLeft | Qt::AlignTop);
	m_BrowseMessage->setTextInteractionFlags(Qt::TextSelectableByMouse);
	m_BrowseMessage->setMargin(8);
	m_BrowseStack = new QStackedWidget();
	m_BrowseStack->addWidget(m_BrowseView);
	m_BrowseStack->addWidget(m_BrowseMessage);
	CPanelFrame *browse = new CPanelFrame("Browse", m_BrowseStack);
	browse->setObjectName("browsePanel");

	m_ModelList = new CModelListModel(this);
	m_ModelsView = new QListView();
	m_ModelsView->setObjectName("modelsView");
	m_ModelsView->setModel(m_ModelList);
	m_ModelsView->setEditTriggers(QAbstractItemView::NoEditTriggers);
	m_ModelsView->setSelectionMode(QAbstractItemView::SingleSelection);
	m_ModelsView->setUniformItemSizes(true);
	m_ModelsView->setFrameShape(QFrame::NoFrame);
	CPanelFrame *models = new CPanelFrame("Models", m_ModelsView);
	models->setObjectName("modelsPanel");

	m_MaterialsPanel = new CMaterialsPanel();
	m_PlaceholderMaterials = new CPlaceholderMaterialList(this);
	m_MaterialsPanel->setModel(m_PlaceholderMaterials);
	CPanelFrame *materials = new CPanelFrame("Materials", m_MaterialsPanel);
	materials->setObjectName("materialsPanel");

	m_Left = new QSplitter(Qt::Vertical);
	m_Left->setObjectName("leftSplitter");
	m_Left->setChildrenCollapsible(false);
	m_Left->addWidget(browse);
	m_Left->addWidget(models);
	m_Left->addWidget(materials);
	m_Left->setMinimumWidth(160);

	// centre: the view, the timeline strip, Multi/Sub-Object
	m_Viewport = new CViewportWidget();
	m_Viewport->setDriverChoice(m_ActiveDriver);
	m_ViewportMessage = new QLabel();
	m_ViewportMessage->setObjectName("viewportMessage");
	m_ViewportMessage->setWordWrap(true);
	m_ViewportMessage->setAlignment(Qt::AlignCenter);
	m_ViewportMessage->setTextInteractionFlags(Qt::TextSelectableByMouse);
	m_ViewportMessage->setMargin(16);
	m_ViewportStack = new QStackedWidget();
	m_ViewportStack->setObjectName("viewportArea");
	m_ViewportStack->addWidget(m_Viewport);
	m_ViewportStack->addWidget(m_ViewportMessage);
	m_ViewportStack->setMinimumSize(200, 150);

	m_TimelineFrame = new CPanelFrame("Timeline", nullptr);
	m_TimelineFrame->setObjectName("timelineStrip");
	m_TimelineFrame->hide();
	m_MultiSubFrame = new CPanelFrame("Multi/Sub-Object", nullptr);
	m_MultiSubFrame->setObjectName("multiSubPanel");
	m_MultiSubFrame->hide();

	m_Centre = new QSplitter(Qt::Vertical);
	m_Centre->setObjectName("centreSplitter");
	m_Centre->setChildrenCollapsible(false);
	m_Centre->addWidget(m_ViewportStack);
	m_Centre->addWidget(m_TimelineFrame);
	m_Centre->addWidget(m_MultiSubFrame);
	m_Centre->setStretchFactor(0, 1);
	m_Centre->setStretchFactor(1, 0);
	m_Centre->setStretchFactor(2, 0);

	// right: Material
	m_RolloutStates.reset(new NLMTLUI::CSettingsRolloutStateStore(m_Settings->store()));
	m_MaterialPanel = new CMaterialPanel(m_RolloutStates.get());
	m_MaterialPanel->setActions(m_RevertAction, m_SaveAction);
	m_MaterialFrame = new CPanelFrame("Material", m_MaterialPanel);
	m_MaterialFrame->setObjectName("materialPanel");
	m_MaterialFrame->setMinimumWidth(220);

	m_Columns = new QSplitter(Qt::Horizontal);
	m_Columns->setObjectName("columnsSplitter");
	m_Columns->setChildrenCollapsible(false);
	m_Columns->addWidget(m_Left);
	m_Columns->addWidget(m_Centre);
	m_Columns->addWidget(m_MaterialFrame);
	// a larger window gives its room to the view
	m_Columns->setStretchFactor(0, 0);
	m_Columns->setStretchFactor(1, 1);
	m_Columns->setStretchFactor(2, 0);
	setCentralWidget(m_Columns);

	connect(m_BrowseView->selectionModel(), &QItemSelectionModel::currentChanged, this,
	    [this](const QModelIndex &current) { onFolderChanged(current); });
	connect(m_ModelsView->selectionModel(), &QItemSelectionModel::currentChanged, this,
	    [this](const QModelIndex &current) { onModelChanged(current); });
	// a click on the selected model asks for it again (it was closed, or it failed to open)
	connect(m_ModelsView, &QListView::clicked, this, [this](const QModelIndex &index) {
		if (index.row() == m_ModelsView->currentIndex().row())
			onModelChanged(index);
	});
	connect(m_MaterialsPanel, &CMaterialsPanel::materialSelected, this, &CMainWindow::materialSelected);
	connect(m_Viewport, &CViewportWidget::driverReady, this, &CMainWindow::onDriverReady);
	connect(m_Viewport, &CViewportWidget::driverFailed, this, &CMainWindow::onDriverFailed);
}

void CMainWindow::createMenus()
{
	QMenu *file = menuBar()->addMenu("&File");
	file->addAction(m_SaveAction);
	file->addAction(m_SaveAllAction);
	file->addAction(m_RevertAction);
	file->addSeparator();
	m_RecentMenu = file->addMenu("Recent &Roots");
	updateRecentRoots();
	file->addSeparator();
	file->addAction(m_ExitAction);

	QMenu *edit = menuBar()->addMenu("&Edit");
	edit->addAction(m_UndoAction);
	edit->addAction(m_RedoAction);

	QMenu *view = menuBar()->addMenu("&View");
	view->addAction(m_FrameAction);
	view->addAction(m_ViewUndoAction);
	view->addAction(m_ViewRedoAction);
	view->addSeparator();
	view->addAction(m_HighlightAction);
	view->addAction(m_PlayAction);
	view->addSeparator();
	view->addAction(m_BackgroundAction);
	m_LightingMenu = view->addMenu(Icons::lighting(), "&Lighting");
	createLightingMenu();
	QMenu *drivers = view->addMenu("&Driver");
	drivers->addActions(m_DriverGroup->actions());
	QMenu *themes = view->addMenu("&Theme");
	themes->addActions(m_ThemeGroup->actions());
	view->addSeparator();
	view->addAction(m_ResetLayoutAction);

	QMenu *help = menuBar()->addMenu("&Help");
	help->addAction(m_AboutAction);
}

void CMainWindow::createToolBar()
{
	QToolBar *toolBar = addToolBar("Main");
	toolBar->setObjectName("mainToolBar");
	toolBar->setMovable(false);
	toolBar->addAction(m_UndoAction);
	toolBar->addAction(m_RedoAction);
	toolBar->addSeparator();
	toolBar->addAction(m_SaveAction);
	toolBar->addAction(m_SaveAllAction);
	toolBar->addAction(m_RevertAction);
	toolBar->addSeparator();
	toolBar->addAction(m_FrameAction);
	toolBar->addAction(m_BackgroundAction);
	m_LightingButton = new QToolButton();
	m_LightingButton->setObjectName("lightingButton");
	m_LightingButton->setIcon(Icons::lighting());
	m_LightingButton->setText("Lighting");
	m_LightingButton->setToolTip("Lighting: the presets and every light of the view, of the scene and of the file");
	m_LightingButton->setAutoRaise(true);
	connect(m_LightingButton, &QToolButton::clicked, this, &CMainWindow::showLightingPanel);
	toolBar->addWidget(m_LightingButton);
	toolBar->addAction(m_PlayAction);
	toolBar->addSeparator();
	QLabel *label = new QLabel(" Texture set ");
	toolBar->addWidget(label);
	m_TextureSet = new QComboBox();
	m_TextureSet->setObjectName("textureSetCombo");
	m_TextureSet->setToolTip("The texture set the Multi Bitmap textures show (the season, for vegetation): set 1 shows the file of ID 1 of each "
	                         "Multi Bitmap, set 2 the file of ID 2, and so on; a set without a file shows ID 1, as in the game");
	// counted as the IDs of the Multi Bitmap rollout and the set macros of the script count them: from 1 (the index of the
	// engine's set is one less)
	for (int i = 0; i < 8; ++i)
		m_TextureSet->addItem(QString::number(i + 1));
	toolBar->addWidget(m_TextureSet);
	connect(m_TextureSet, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
	    [this](int index) { m_Viewport->core().selectTextureSet((uint)qMax(0, index)); });
}

void CMainWindow::createStatusBar()
{
	m_ErrorIcon = new QLabel();
	m_ErrorIcon->setPixmap(Icons::light(QColor(0xD0, 0x30, 0x30), 12));
	m_ErrorLabel = new QLabel();
	m_ErrorLabel->setObjectName("errorLabel");
	m_ErrorLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
	m_DismissError = new QToolButton();
	m_DismissError->setText("Dismiss");
	m_DismissError->setAutoRaise(true);
	connect(m_DismissError, &QToolButton::clicked, this, &CMainWindow::clearError);
	m_LightmapStatus = new QLabel();
	m_LightmapStatus->setObjectName("lightmapStatus");
	m_LightmapStatus->hide();
	statusBar()->addPermanentWidget(m_LightmapStatus);
	statusBar()->addPermanentWidget(m_ErrorIcon);
	statusBar()->addPermanentWidget(m_ErrorLabel);
	statusBar()->addPermanentWidget(m_DismissError);
	clearError();
}

void CMainWindow::setLightmapStatus(const QString &text)
{
	m_LightmapStatus->setText(m_LightmapStatus->fontMetrics().elidedText(text, Qt::ElideRight, 420));
	m_LightmapStatus->setToolTip(text);
	m_LightmapStatus->setVisible(!text.isEmpty());
}

// ---------------------------------------------------------------------------------------------
// Layout

void CMainWindow::showEvent(QShowEvent *event)
{
	QMainWindow::showEvent(event);
	if (!m_LayoutRestored)
	{
		// the splitters have their size once the window is laid out for showing
		m_LayoutRestored = true;
		restoreLayout();
	}
}

void CMainWindow::applyDefaultSizes()
{
	const int width = qMax(m_Columns->width(), 1);
	m_Columns->setSizes(percentages(width, QList<int>() << s_LeftColumn << (100 - s_LeftColumn - s_RightColumn) << s_RightColumn));
	const int leftHeight = qMax(m_Left->height(), 1);
	m_Left->setSizes(percentages(leftHeight, QList<int>() << 35 << 30 << 35));
	const int centreHeight = qMax(m_Centre->height(), 1);
	m_Centre->setSizes(percentages(centreHeight, QList<int>() << 62 << 8 << 30));
}

void CMainWindow::restoreLayout()
{
	applyDefaultSizes();
	struct SSplitter
	{
		const char *Name;
		QSplitter *Splitter;
	};
	const SSplitter splitters[] = { { s_ColumnsName, m_Columns }, { s_LeftName, m_Left }, { s_CentreName, m_Centre } };
	for (const SSplitter &entry : splitters)
	{
		const QList<int> sizes = m_Settings->splitterSizes(entry.Name);
		if (sizes.size() == entry.Splitter->count())
			entry.Splitter->setSizes(sizes);
	}
}

void CMainWindow::resetLayout()
{
	m_Settings->clearLayout();
	applyDefaultSizes();
	showHint("The panels are back in the proportions of the default layout.");
}

void CMainWindow::saveLayout()
{
	m_Settings->setWindowGeometry(saveGeometry());
	m_Settings->setSplitterSizes(s_ColumnsName, m_Columns->sizes());
	m_Settings->setSplitterSizes(s_LeftName, m_Left->sizes());
	m_Settings->setSplitterSizes(s_CentreName, m_Centre->sizes());
}

void CMainWindow::closeEvent(QCloseEvent *event)
{
	// one question for every model with unsaved edits
	if (m_Controller && !m_Controller->confirmClose())
	{
		event->ignore();
		return;
	}
	saveLayout();
	m_Settings->sync();
	QMainWindow::closeEvent(event);
}

void CMainWindow::changeEvent(QEvent *event)
{
	QMainWindow::changeEvent(event);
	if (event->type() == QEvent::ActivationChange && isActiveWindow())
		emit windowActivated();
}

bool CMainWindow::eventFilter(QObject *watched, QEvent *event)
{
	if (event->type() == QEvent::ShortcutOverride)
	{
		// a line edit takes the undo keys for its own typing; in this window they belong to the
		// document (the dialogs keep theirs)
		QLineEdit *edit = qobject_cast<QLineEdit *>(watched);
		QKeyEvent *key = static_cast<QKeyEvent *>(event);
		if (edit && edit->window() == this && (key->matches(QKeySequence::Undo) || key->matches(QKeySequence::Redo)))
		{
			event->ignore();
			return true;
		}
	}
	return QMainWindow::eventFilter(watched, event);
}

QImage CMainWindow::grabWindow(QString *viewError)
{
	QImage image = grab().toImage();
	if (m_ViewportStack->currentWidget() != m_Viewport || !m_Viewport->isVisible())
	{
		if (viewError)
			*viewError = m_Viewport->problem().isEmpty() ? QString("The 3D view is not shown.") : m_Viewport->problem();
		return image;
	}
	QString error;
	QImage frame = m_Viewport->grabFrame(&error);
	if (frame.isNull())
	{
		if (viewError)
			*viewError = error;
		return image;
	}
	// the picture of the widgets is in device pixels with the ratio set: the painter works in
	// logical pixels, the frame keeps its device pixels
	frame.setDevicePixelRatio(image.devicePixelRatio());
	QPainter painter(&image);
	painter.drawImage(m_Viewport->mapTo(this, QPoint(0, 0)), frame);
	return image;
}

void CMainWindow::setDocumentTitle(const QString &path, bool modified)
{
	m_DocumentPath = path;
	m_DocumentModified = modified;
	updateTitle();
}

void CMainWindow::updateTitle()
{
	QString title = "NeL Material Editor";
	if (m_Project.canBrowse())
		title += " - " + QDir::toNativeSeparators(projectKey());
	if (!m_DocumentPath.isEmpty())
	{
		const QString relative = m_Project.relativePath(m_DocumentPath);
		title = QString("%1[*] - %2").arg(QDir::toNativeSeparators(relative.isEmpty() ? QFileInfo(m_DocumentPath).fileName() : relative), title);
	}
	setWindowTitle(title);
	setWindowModified(!m_DocumentPath.isEmpty() && m_DocumentModified);
}

void CMainWindow::setMultiSubContent(QWidget *content)
{
	QWidget *previous = m_MultiSubFrame->setContent(content);
	delete previous;
}

void CMainWindow::setMultiSubVisible(bool visible)
{
	m_MultiSubFrame->setVisible(visible);
}

bool CMainWindow::isMultiSubVisible() const
{
	return !m_MultiSubFrame->isHidden();
}

void CMainWindow::setTimelineContent(QWidget *content)
{
	QWidget *previous = m_TimelineFrame->setContent(content);
	delete previous;
}

void CMainWindow::setTimelineVisible(bool visible)
{
	m_TimelineFrame->setVisible(visible);
}

bool CMainWindow::isTimelineVisible() const
{
	return !m_TimelineFrame->isHidden();
}

void CMainWindow::setModelState(const QString &path, int state, const QString &detail)
{
	m_ModelList->setFileState(path, (TModelState)state, detail);
}

// ---------------------------------------------------------------------------------------------
// Project and selection

QString CMainWindow::projectKey() const
{
	return m_Project.root().isEmpty() ? m_Project.graphics() : m_Project.root();
}

void CMainWindow::setProject(const CProject &project)
{
	m_Project = project;
	if (!project.canBrowse())
	{
		m_FolderModel->setRootFolder(QString(), QString());
		m_ModelList->setFolder(QString());
		m_BrowseMessage->setText(project.problem());
		m_BrowseStack->setCurrentWidget(m_BrowseMessage);
		updateTitle();
		showError(project.problem());
		emit projectChanged();
		return;
	}

	m_BrowseStack->setCurrentWidget(m_BrowseView);
	m_FolderModel->setRootFolder(project.graphics(), QFileInfo(project.graphics()).fileName());
	m_BrowseView->expand(m_FolderModel->index(0, 0));
	if (!project.root().isEmpty())
	{
		m_Settings->addRecentRoot(project.root());
		updateRecentRoots();
	}
	updateTitle();
	const QString last = m_Settings->lastFolder(projectKey());
	if (last.isEmpty() || !selectFolder(last))
		selectFolder(project.graphics());
	if (project.root().isEmpty())
		showHint(QString("Graphics folder %1 (no project root)").arg(QDir::toNativeSeparators(project.graphics())));
	else
		showHint(QString("Project %1").arg(QDir::toNativeSeparators(project.root())));
	emit projectChanged();
}

bool CMainWindow::selectFolder(const QString &folder)
{
	const QModelIndex index = m_FolderModel->indexOf(folder);
	if (!index.isValid())
		return false;
	m_BrowseView->setCurrentIndex(index);
	m_BrowseView->scrollTo(index);
	return true;
}

bool CMainWindow::selectModel(const QString &fileName)
{
	const int row = m_ModelList->rowOfName(fileName);
	if (row < 0)
		return false;
	// the selected model asked for again opens again (it was closed, or it failed)
	if (m_ModelsView->currentIndex().row() == row)
		onModelChanged(m_ModelList->index(row));
	else
		m_ModelsView->setCurrentIndex(m_ModelList->index(row));
	return true;
}

QString CMainWindow::currentFolder() const
{
	return m_ModelList->folder();
}

QString CMainWindow::currentModel() const
{
	return m_ModelList->pathAt(m_ModelsView->currentIndex().row());
}

bool CMainWindow::openPath(const QString &path, QString &error)
{
	if (!m_Project.canBrowse())
	{
		error = QString("'%1' cannot be opened: %2").arg(path, m_Project.problem());
		return false;
	}
	const QFileInfo info(path);
	if (!info.exists())
	{
		error = QString("'%1' does not exist.").arg(QDir::toNativeSeparators(path));
		return false;
	}
	const QString absolute = CProject::normalisePath(info.absoluteFilePath());
	if (!m_Project.containsPath(absolute))
	{
		error = QString("'%1' is outside the graphics folder '%2': the editor works in the graphics folder only.")
		            .arg(QDir::toNativeSeparators(absolute), QDir::toNativeSeparators(m_Project.graphics()));
		return false;
	}
	if (info.isDir())
	{
		if (!selectFolder(absolute))
		{
			error = QString("The folder '%1' is not shown in Browse (folders whose name starts with a dot are left out).")
			            .arg(QDir::toNativeSeparators(absolute));
			return false;
		}
		return true;
	}
	if (!isModelFileName(info.fileName()))
	{
		error = QString("'%1' is not a model file: the editor opens %2 files.")
		            .arg(QDir::toNativeSeparators(absolute), modelFileExtensions().join(", "));
		return false;
	}
	if (!selectFolder(CProject::normalisePath(info.absolutePath())) || !selectModel(info.fileName()))
	{
		error = QString("'%1' is not shown in Models (it lies in a folder whose name starts with a dot).").arg(QDir::toNativeSeparators(absolute));
		return false;
	}
	return true;
}

void CMainWindow::onFolderChanged(const QModelIndex &current)
{
	const QString folder = m_FolderModel->pathOf(current);
	m_ModelList->setFolder(folder);
	if (!folder.isEmpty())
	{
		m_Settings->setLastFolder(projectKey(), folder);
		emit folderActivated(folder);
	}
}

void CMainWindow::onModelChanged(const QModelIndex &current)
{
	const QString path = m_ModelList->pathAt(current.row());
	if (path.isEmpty())
		return;
	const QString relative = m_Project.relativePath(path);
	showHint(QDir::toNativeSeparators(relative.isEmpty() ? path : relative));
	emit modelActivated(path);
}

void CMainWindow::updateRecentRoots()
{
	m_RecentMenu->clear();
	const QStringList roots = m_Settings->recentRoots();
	if (roots.isEmpty())
	{
		QAction *none = m_RecentMenu->addAction("No project opened yet");
		none->setEnabled(false);
		return;
	}
	for (const QString &root : roots)
	{
		QAction *action = m_RecentMenu->addAction(QDir::toNativeSeparators(root));
		connect(action, &QAction::triggered, this, [this, root]() { emit projectRequested(root); });
	}
}

// ---------------------------------------------------------------------------------------------
// View

void CMainWindow::onDriverReady()
{
	m_ViewportStack->setCurrentWidget(m_Viewport);
	showHint(QString("%1 view ready").arg(viewportDriverLabel(m_ActiveDriver)));
}

void CMainWindow::onDriverFailed(const QString &message)
{
	m_ViewportMessage->setText(message);
	m_ViewportStack->setCurrentWidget(m_ViewportMessage);
	// a platform without native windows (the offscreen one of the tests) is a fact, not a fault
	if (CViewportWidget::nativePlatform())
		showError(message);
	else
		showHint(message);
}

void CMainWindow::applyViewportOptions(const SViewportOptions &options)
{
	m_ViewportOptions = options;
	m_Viewport->setOptions(options);
	if (m_Settings->viewportOptions() != options)
		m_Settings->setViewportOptions(options);
}

void CMainWindow::chooseBackground()
{
	SViewportOptions options = m_ViewportOptions;
	const QColor colour = QColorDialog::getColor(toQColor(options.Background), this, "Background Colour");
	if (!colour.isValid())
		return;
	options.Background = toRgba(colour);
	applyViewportOptions(options);
}

// ---------------------------------------------------------------------------------------------
// Lighting

void CMainWindow::showLightingPanel()
{
	m_LightingPopup->showBelow(m_LightingButton && m_LightingButton->isVisible() ? (QWidget *)m_LightingButton : (QWidget *)m_Viewport);
}

void CMainWindow::createLightingMenu()
{
	QMenu *menu = m_LightingMenu;
	for (int s = 0; s < LightSetCount; ++s)
	{
		const TLightSet set = (TLightSet)s;
		m_LightSetMenus[set] = menu->addMenu(QString("&%1 Lights").arg(lightSetLabel(set)));
		m_LightSetMenus[set]->setObjectName(QString("lightingMenu_%1").arg(lightSetName(set)));
	}
	// the built-in lights stay; the lights of the file follow the shown model
	for (int s = LightSetView; s <= LightSetScene; ++s)
	{
		const TLightSet set = (TLightSet)s;
		QMenu *setMenu = m_LightSetMenus[set];
		const std::vector<const SLight *> lights = m_Lighting->lighting().lightsOf(set);
		for (const SLight *light : lights)
		{
			QAction *action = setMenu->addAction(QString("&%1").arg(QString::fromUtf8(light->Name.c_str())));
			action->setCheckable(true);
			action->setData(QString::fromStdString(light->Id));
			const std::string id = light->Id;
			connect(action, &QAction::triggered, this, [this, id](bool checked) { m_Lighting->setLightEnabled(id, checked); });
		}
		setMenu->addSeparator();
		connect(setMenu->addAction("All &On"), &QAction::triggered, this, [this, set]() { m_Lighting->setSetEnabled(set, true); });
		connect(setMenu->addAction("All O&ff"), &QAction::triggered, this, [this, set]() { m_Lighting->setSetEnabled(set, false); });
	}
	menu->addSeparator();
	m_LightmapsAction = menu->addAction("Light&maps");
	m_LightmapsAction->setObjectName("lightmapsAction");
	m_LightmapsAction->setCheckable(true);
	m_LightmapsAction->setToolTip("LightMap materials with their lightmaps, calculated in the background (off: their Normal stand-ins lit by the lights)");
	connect(m_LightmapsAction, &QAction::triggered, this, [this](bool checked) { m_Lighting->setLightmaps(checked); });
	menu->addSeparator();
	m_PresetGroup = new QActionGroup(this);
	for (int i = 0; i < LightingPresetCount; ++i)
	{
		const TLightingPreset preset = (TLightingPreset)i;
		QAction *action = new QAction(QString::fromLatin1(lightingPresetLabel(preset)), m_PresetGroup);
		action->setCheckable(true);
		connect(action, &QAction::triggered, this, [this, preset]() { m_Lighting->applyPreset(preset); });
		menu->addAction(action);
	}
	menu->addSeparator();
	m_ResetLightingAction = menu->addAction("&Reset Lighting");
	m_ResetLightingAction->setToolTip("The built-in lights in their places with Neutral Studio; the lights of the file switched on");
	connect(m_ResetLightingAction, &QAction::triggered, m_Lighting, &CLightingController::reset);
	m_LightingPanelAction = menu->addAction("Lighting &Panel...");
	connect(m_LightingPanelAction, &QAction::triggered, this, &CMainWindow::showLightingPanel);

	connect(m_Lighting, &CLightingController::lightingChanged, this, &CMainWindow::updateLightingMenu);
	connect(m_Lighting, &CLightingController::lightmapsChanged, this, &CMainWindow::updateLightingMenu);
	connect(m_Lighting, &CLightingController::fileLightsChanged, this, &CMainWindow::rebuildFileLightsMenu);
	rebuildFileLightsMenu();
}

void CMainWindow::rebuildFileLightsMenu()
{
	QMenu *setMenu = m_LightSetMenus[LightSetFile];
	setMenu->clear();
	const std::vector<const SLight *> lights = m_Lighting->lighting().lightsOf(LightSetFile);
	if (lights.empty())
	{
		QAction *none = setMenu->addAction(m_Lighting->fileMessage().isEmpty() ? QString("This file has no lights.") : m_Lighting->fileMessage());
		none->setEnabled(false);
	}
	for (size_t i = 0; i < lights.size() && (int)i < s_FileLightsInMenu; ++i)
	{
		const SLight *light = lights[i];
		QString text = QString::fromUtf8(light->Name.c_str());
		text.replace('&', "&&");
		QAction *action = setMenu->addAction(text);
		action->setCheckable(true);
		action->setEnabled(light->Decoded);
		action->setData(QString::fromStdString(light->Id));
		const std::string id = light->Id;
		connect(action, &QAction::triggered, this, [this, id](bool checked) { m_Lighting->setLightEnabled(id, checked); });
	}
	if ((int)lights.size() > s_FileLightsInMenu)
	{
		QAction *more = setMenu->addAction(QString("%1 more in the Lighting panel").arg((int)lights.size() - s_FileLightsInMenu));
		more->setEnabled(false);
	}
	if (!lights.empty())
	{
		const TLightSet set = LightSetFile;
		setMenu->addSeparator();
		connect(setMenu->addAction("All &On"), &QAction::triggered, this, [this, set]() { m_Lighting->setSetEnabled(set, true); });
		connect(setMenu->addAction("All O&ff"), &QAction::triggered, this, [this, set]() { m_Lighting->setSetEnabled(set, false); });
	}
	updateLightingMenu();
}

void CMainWindow::updateLightingMenu()
{
	const SLighting &lighting = m_Lighting->lighting();
	for (int s = 0; s < LightSetCount; ++s)
	{
		for (QAction *action : m_LightSetMenus[s]->actions())
		{
			if (!action->isCheckable())
				continue;
			const SLight *light = lighting.find(action->data().toString().toStdString());
			action->setChecked(light && light->Enabled);
		}
	}
	m_LightmapsAction->setChecked(lighting.Lightmaps);
	QString unavailable;
	const bool available = !m_Lighting->lightmapPreview() || m_Lighting->lightmapPreview()->available(&unavailable);
	m_LightmapsAction->setEnabled(available);
	m_LightmapsAction->setToolTip(available ? QString("LightMap materials with their lightmaps, calculated in the background (off: their Normal stand-ins lit by the lights)") : unavailable);
	// the preset the lighting matches; none checked when it matches none
	const int preset = m_Lighting->preset();
	const QList<QAction *> presets = m_PresetGroup->actions();
	for (int i = 0; i < presets.size(); ++i)
		presets[i]->setChecked(i == preset);
}

void CMainWindow::showAbout()
{
	QMessageBox::about(this, "About NeL Material Editor",
	    QString("<b>NeL Material Editor</b><p>Edits the NeL materials of the models in the graphics folder of a Ryzom Core project. "
	            "A .max file keeps them in itself: a save writes the edited NeL Materials into the .max file. A glTF model keeps them in "
	            "its own file or in the model's sidecar <i>&lt;model&gt;.nel.gltf</i> beside it, and a model of another format in its "
	            "sidecar.</p>"
	            "<p>View: %1</p>")
	        .arg(viewportDriverLabel(m_ActiveDriver)));
}

// ---------------------------------------------------------------------------------------------
// Status bar

void CMainWindow::showHint(const QString &text, int timeout)
{
	statusBar()->showMessage(text, timeout);
}

void CMainWindow::showError(const QString &text)
{
	m_ErrorText = text;
	nlwarning("Material editor: %s", text.toUtf8().constData());
	const QString firstLine = text.section('\n', 0, 0);
	m_ErrorLabel->setText(m_ErrorLabel->fontMetrics().elidedText(firstLine, Qt::ElideRight, 600));
	m_ErrorLabel->setToolTip(text);
	m_ErrorIcon->show();
	m_ErrorLabel->show();
	m_DismissError->show();
}

void CMainWindow::clearError()
{
	m_ErrorText.clear();
	m_ErrorLabel->clear();
	m_ErrorLabel->setToolTip(QString());
	m_ErrorIcon->hide();
	m_ErrorLabel->hide();
	m_DismissError->hide();
}

QString CMainWindow::errorText() const
{
	return m_ErrorText;
}
