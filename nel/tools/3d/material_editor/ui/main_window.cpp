/**
 * \file main_window.cpp
 * \brief The main window of the NeL Material Editor: the Scene and the Lights tab at the left of the
 * view, the Materials, Messages and Console tabs under both, the Material and the Node tab at the right, at
 * the whole height; one scene open at a time.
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
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QActionGroup>
#include <QSplitter>
#include <QTabBar>
#include <QTimer>
#include <QStackedWidget>
#include <QStatusBar>
#include <QToolBar>
#include <QToolButton>
#include <QUndoGroup>
#include <QUrl>
#include <QVBoxLayout>

#include "ui/main_window.h"
#include "doc/path_text.h"
#include "editor_settings.h"
#include "icons.h"
#include "theme.h"
#include "ui/lighting_controller.h"
#include "ui/lighting_panel.h"
#include "viewport/lightmap_preview.h"
#include "ui/material_panel.h"
#include "ui/materials_panel.h"
#include "ui/model_formats.h"
#include "ui/info_split.h"
#include "ui/node_page.h"
#include "ui/note_list.h"
#include "ui/notice_bar.h"
#include "ui/panel_frame.h"
#include "ui/panoply_selector.h"
#include "ui/scene_file_commands.h"
#include "ui/scene_panel.h"
#include "ui/session_controller.h"
#include "ui/tool_tips.h"
#include "viewport/scene_binding.h"
#include "viewport/viewport_widget.h"
#include "widgets/derived_palette.h"
#include "widgets/elided_label.h"
#include "widgets/rollout.h"
#include "widgets/severity_colours.h"
#include "widgets/split_tool_button.h"
#include "widgets/tabbed_panel.h"
#include "ui/messages_panel.h"

#include <nel/misc/debug.h>

#include "shared_widgets/command_log.h"

namespace {

/// The names the splitter sizes are saved under: the panel at the right beside the rest ("columns"), the left panel beside
/// the view ("upper"), the view above the timeline ("centre"), the samples beside Multi/Sub-Object in the Materials tab
/// ("materials"). A list kept under a name by another layout has another number of sizes and is not taken ("columns" had
/// three, "centre" had three); "left" and "sceneMaterials" are dropped by the settings (CEditorSettings::dropObsolete).
const char *s_ColumnsName = "columns";
const char *s_UpperName = "upper";
const char *s_CentreName = "centre";
const char *s_MaterialsName = "materials";
const char *s_MaterialInfoName = "materialInfo";
const char *s_NodeInfoName = "nodeInfo";
const char *s_LightsInfoName = "lightsInfo";

/// The names of the tabs of the panel at the right.
const char *s_MaterialTabName = "material";
const char *s_NodeTabName = "node";
/// The name the settings keep the tab of the left panel under, and the names of its tabs.
const char *s_LeftPanelName = "left";
const char *s_SceneTabName = "scene";
const char *s_LightsTabName = "lights";
/// The name the settings keep the tab of the panel at the bottom under, and the names of its tabs.
const char *s_BottomPanelName = "bottom";
const char *s_MaterialsTabName = "materials";
const char *s_MessagesTabName = "messages";
const char *s_ConsoleTabName = "console";

/// Proportions of the default layout, in percent of the width of the window.
const int s_LeftColumn = 25;
const int s_RightColumn = 30;
/// The share of the height the panel of the bottom tabs opens at, the first time, in percent, and the height two rows of
/// samples take in it with its strip, which it has at least where the window has the room.
const int s_BottomPanelShare = 36;
const int s_BottomPanelRows = 292;
/// The share of the Materials tab Multi/Sub-Object takes the first time, in percent.
const int s_MultiSubShare = 40;

/// View > Lighting > File Lights lists this many lights of a file; the panel lists them all.
const int s_FileLightsInMenu = 40;

/// The command line of the Console tab.
const char *s_CommandLineTip = "A command of the editor, as the console of a NeL program runs it: Enter runs it, its output comes in the log. 'help' lists "
                               "the commands, 'help <command>' says what one does; Tab completes a name, Shift+Tab goes to the next one that fits; Up and "
                               "Down go through the commands entered.";

/// View > Lighting > Lightmaps while it has something to light.
const char *s_LightmapsActionTip = "Show LightMap materials with their lightmaps and the landscape zones with their lumels, calculated in the background. "
                                   "Off, LightMap materials are drawn as Normal materials lit by the lights.";

/// The entries of the start page's list of recent files.
const int s_RecentOnStartPage = 6;

/// A label whose text is made for its width each time the width changes (paths elided in the middle to fit).
class CFittedLabel : public QLabel
{
public:
	typedef std::function<QString(const QFontMetrics &metrics, int width)> TFormat;

	explicit CFittedLabel(QWidget *parent)
	    : QLabel(parent)
	{
	}

	void setFormat(const TFormat &format)
	{
		m_Format = format;
		refit();
	}

protected:
	void resizeEvent(QResizeEvent *event) override
	{
		QLabel::resizeEvent(event);
		refit();
	}

private:
	void refit()
	{
		if (!m_Format)
			return;
		const QString text = m_Format(fontMetrics(), qMax(40, contentsRect().width() - 2 * margin() - 4));
		if (text != this->text())
			setText(text);
	}

	TFormat m_Format;
};

void setFormat(QLabel *label, const CFittedLabel::TFormat &format)
{
	static_cast<CFittedLabel *>(label)->setFormat(format);
}

/// Plain text for a rich text label: escaped, the line breaks kept, a command line option never broken.
QString plainHtml(const QString &text)
{
	static const QRegularExpression option("(--[A-Za-z][A-Za-z0-9-]*)");
	QString html = text.toHtmlEscaped();
	html.replace(option, "<nobr>\\1</nobr>");
	html.replace('\n', "<br>");
	return html;
}

/// A message of the start page as rich text for a width: the file the page is about said by its name (its path is
/// on a line of its own), the other absolute paths in quotes elided in the middle to the width and never broken.
QString startMessageHtml(const QString &message, const QString &file, const QFontMetrics &metrics, int width)
{
	QString text = message;
	if (!file.isEmpty())
	{
		const QString name = QFileInfo(file).fileName();
		text.replace(QDir::toNativeSeparators(file), name, Qt::CaseInsensitive);
		text.replace(QDir::fromNativeSeparators(file), name, Qt::CaseInsensitive);
	}
	static const QRegularExpression quoted("'((?:[A-Za-z]:|\\\\\\\\|/)[^'\\n]*)'");
	QString html;
	int at = 0;
	QRegularExpressionMatchIterator it = quoted.globalMatch(text);
	while (it.hasNext())
	{
		const QRegularExpressionMatch match = it.next();
		html += plainHtml(text.mid(at, match.capturedStart() - at));
		html += "'<nobr>" + NLMTLDOC::shownPathForm(metrics.elidedText(match.captured(1), Qt::ElideMiddle, width), match.captured(1)).toHtmlEscaped() + "</nobr>'";
		at = match.capturedEnd();
	}
	html += plainHtml(text.mid(at));
	return html;
}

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

const char *const CMainWindow::LoadTopic = "load";
const char *const CMainWindow::SaveTopic = "save";
const char *const CMainWindow::LightmapTopic = "lightmaps";

CMainWindow::CMainWindow(CEditorSettings *settings, TViewportDriver driver, QWidget *parent)
    : QMainWindow(parent)
    , m_Settings(settings)
    , m_ActiveDriver(driver)
{
	setObjectName("mainWindow");
	setWindowTitle("NeL Material Editor");
	setWindowIcon(Icons::app());
	setAcceptDrops(true);

	m_UndoGroup = new QUndoGroup(this);
	qApp->installEventFilter(this);
	CToolTipWrapper::install();
	createActions();
	createPanels();
	createMenus();
	createToolBar();
	createStatusBar();

	applyViewportOptions(m_Settings->viewportOptions());

	const QByteArray geometry = m_Settings->windowGeometry();
	if (geometry.isEmpty() || !restoreGeometry(geometry))
		resize(1280, 800);
	updateSceneView();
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
	{
		connect(m_Controller->scene(), &CSceneBinding::documentShown, m_Lighting, &CLightingController::setDocument);
		connect(m_Controller, &CSessionController::sceneChanged, this, &CMainWindow::updateSceneView);
	}
	m_FileCommands->setController(m_Controller);
	updateSceneView();
}

// ---------------------------------------------------------------------------------------------
// Construction

void CMainWindow::createActions()
{
	m_OpenAction = new QAction(Icons::open(), "&Open...", this);
	m_OpenAction->setObjectName("openAction");
	m_OpenAction->setShortcut(QKeySequence::Open);
	m_OpenAction->setToolTip("Open a .max file or a model (glTF, FBX, OBJ...) in place of the scene that is open. Its project is the nearest folder "
	                         "above it that holds '.nel'.");
	connect(m_OpenAction, &QAction::triggered, this, &CMainWindow::showOpenDialog);

	m_CloseSceneAction = new QAction(Icons::closeScene(), "&Close Scene", this);
	m_CloseSceneAction->setObjectName("closeSceneAction");
	m_CloseSceneAction->setShortcut(QKeySequence::Close);
	m_CloseSceneAction->setEnabled(false);
	connect(m_CloseSceneAction, &QAction::triggered, this, [this]() {
		QString error;
		if (m_Controller && !m_Controller->closeScene(CSessionController::UnsavedAsk, &error) && !error.isEmpty())
			showError(error);
	});

	m_SaveAction = new QAction(Icons::save(), "&Save", this);
	m_SaveAction->setObjectName("saveAction");
	m_SaveAction->setShortcut(QKeySequence::Save);
	m_SaveAction->setToolTip("Save the materials of the scene (no scene is open)");
	m_SaveAction->setEnabled(false);
	connect(m_SaveAction, &QAction::triggered, this, &CMainWindow::saveRequested);

	m_RevertAction = new QAction(Icons::revert(), "&Revert to Saved", this);
	m_RevertAction->setObjectName("revertAction");
	m_RevertAction->setToolTip("Load the scene again from disk, dropping its edits (no scene is open)");
	m_RevertAction->setEnabled(false);
	connect(m_RevertAction, &QAction::triggered, this, &CMainWindow::revertRequested);

	// Save As glTF, the place of the NeL data, Export Scene (their state follows the controller, setSession)
	m_FileCommands = new CSceneFileCommands(this, m_Settings);

	m_ExitAction = new QAction("E&xit", this);
	m_ExitAction->setShortcut(QKeySequence::Quit);
	connect(m_ExitAction, &QAction::triggered, this, &QWidget::close);

	m_UndoAction = m_UndoGroup->createUndoAction(this, "&Undo");
	m_UndoAction->setObjectName("undoAction");
	m_UndoAction->setIcon(Icons::undo());
	m_UndoAction->setShortcut(QKeySequence::Undo);
	m_RedoAction = m_UndoGroup->createRedoAction(this, "&Redo");
	m_RedoAction->setObjectName("redoAction");
	m_RedoAction->setIcon(Icons::redo());
	m_RedoAction->setShortcut(QKeySequence::Redo);

	m_AssignAction = new QAction(Icons::assign(), "&Assign to Selection", this);
	m_AssignAction->setObjectName("assignAction");
	m_AssignAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_A));
	m_AssignAction->setEnabled(false);
	m_RemoveMaterialAction = new QAction(Icons::removeMaterial(), "Re&move Material", this);
	m_RemoveMaterialAction->setObjectName("removeMaterialAction");
	m_RemoveMaterialAction->setEnabled(false);

	// the view keys work in the view (as in the Zone Painter); the menu shows them
	m_FrameAction = new QAction(Icons::frame(), "&Frame All", this);
	m_FrameAction->setObjectName("frameAllAction");
	m_FrameAction->setToolTip("Frame the whole scene (Z in the view: the selection, or everything)");
	connect(m_FrameAction, &QAction::triggered, this, [this]() { m_Viewport->frameAll(); });
	m_FrameSelectionAction = new QAction(Icons::frameSelection(), "Frame &Selection", this);
	m_FrameSelectionAction->setObjectName("frameSelectionAction");
	m_FrameSelectionAction->setShortcut(QKeySequence(Qt::Key_F));
	m_FrameSelectionAction->setToolTip("Frame the selected nodes (F in the view)");
	m_ViewUndoAction = new QAction("&Previous View\tShift+Z", this);
	connect(m_ViewUndoAction, &QAction::triggered, this, [this]() { m_Viewport->core().navigation().viewUndo(); });
	m_ViewRedoAction = new QAction("&Next View\tShift+Y", this);
	connect(m_ViewRedoAction, &QAction::triggered, this, [this]() { m_Viewport->core().navigation().viewRedo(); });

	// a .max file saved at another frame than 0 shown at frame 0, as a build that runs the export plugin from a script
	// exports it: the session controller loads it again (IEditorDocument::setShowFrame0) and keeps the check and the
	// reason up to date
	m_Frame0Action = new QAction("Show &Frame 0", this);
	m_Frame0Action->setObjectName("frame0Action");
	m_Frame0Action->setCheckable(true);
	m_Frame0Action->setEnabled(false);
	m_Frame0Action->setToolTip("Show the scene at frame 0 instead of the frame its file was saved at (no scene is open)");

	// the navigation cube at the top right of the view, and the views it turns to: keys of the view, as F and G, after the
	// numeric keypad's cross (1 the front, 3 the right, 7 the top, with Ctrl the opposite side)
	m_NavCubeAction = new QAction("Navigation &Cube", this);
	m_NavCubeAction->setObjectName("navigationCubeAction");
	m_NavCubeAction->setCheckable(true);
	m_NavCubeAction->setChecked(m_Settings->navigationCube());
	m_NavCubeAction->setToolTip("Show the cube at the top right of the view, with its home button: it turns with the view, a click on a face, an edge "
	                            "or a corner of it turns the view to look from there, and a drag on it orbits");
	connect(m_NavCubeAction, &QAction::toggled, this, [this](bool on) {
		m_Viewport->navigationCube().setShown(on);
		m_Settings->setNavigationCube(on);
	});
	m_AxesAction = new QAction("&Axes", this);
	m_AxesAction->setObjectName("axesAction");
	m_AxesAction->setCheckable(true);
	m_AxesAction->setChecked(m_Settings->axes());
	m_AxesAction->setToolTip("Show the axes at the bottom left of the view, turned as the scene is: X red, Y green, Z (up) blue");
	connect(m_AxesAction, &QAction::toggled, this, [this](bool on) {
		m_Viewport->navigationCube().setAxesShown(on);
		m_Settings->setAxes(on);
	});
	QAction *home = new QAction("&Home View", this);
	home->setObjectName("homeViewAction");
	home->setShortcut(QKeySequence(Qt::Key_Home));
	home->setToolTip("Turn the view to the first view of a scene: the whole scene, framed from above the front left (Home in the view)");
	connect(home, &QAction::triggered, this, [this]() { m_Viewport->navigationCube().turnHome(); });
	m_OrientationActions.append(home);
	struct SStraightView
	{
		const char *Text;
		const char *Side;
		SCubeView View;
		QKeySequence Key;
	};
	const SStraightView straightViews[] = { { "&Front", "front", NavCube::Front, QKeySequence(Qt::Key_1) },
		{ "&Back", "back", NavCube::Back, QKeySequence(Qt::CTRL | Qt::Key_1) }, { "&Left", "left", NavCube::Left, QKeySequence(Qt::CTRL | Qt::Key_3) },
		{ "&Right", "right", NavCube::Right, QKeySequence(Qt::Key_3) }, { "&Top", "top", NavCube::Top, QKeySequence(Qt::Key_7) },
		{ "B&ottom", "bottom", NavCube::Bottom, QKeySequence(Qt::CTRL | Qt::Key_7) } };
	for (const SStraightView &entry : straightViews)
	{
		QAction *action = new QAction(entry.Text, this);
		action->setObjectName(QString("viewAction_%1").arg(QString::fromLatin1(entry.Side)));
		action->setShortcut(entry.Key);
		action->setToolTip(QString("Turn the view to look at the %1 of the scene, keeping what it looks at and its distance (%2 in the view)")
		        .arg(QString::fromLatin1(entry.Side), entry.Key.toString(QKeySequence::NativeText)));
		const SCubeView view = entry.View;
		connect(action, &QAction::triggered, this, [this, view]() { m_Viewport->navigationCube().turnTo(view); });
		m_OrientationActions.append(action);
	}

	m_GridAction = new QAction(Icons::grid(), "&Grid", this);
	m_GridAction->setObjectName("gridAction");
	m_GridAction->setCheckable(true);
	m_GridAction->setShortcut(QKeySequence(Qt::Key_G));
	m_GridAction->setToolTip("Show a grid on the ground plane, z = 0 (G in the view)");
	// the state of the action is the option: a click, a key, setChecked (the endpoint, a test) all show or hide the grid
	connect(m_GridAction, &QAction::toggled, this, [this](bool on) {
		if (on == m_ViewportOptions.Grid)
			return;
		SViewportOptions options = m_ViewportOptions;
		options.Grid = on;
		applyViewportOptions(options);
	});

	m_PlayAction = new QAction(Icons::play(), "Pl&ay Animation", this);
	m_PlayAction->setObjectName("playAction");
	m_PlayAction->setCheckable(true);
	m_PlayAction->setEnabled(false);
	m_PlayAction->setToolTip("The scene has no animation to play");
	// what moves by itself while the animation plays, besides the animations of the model: under Play (the menu of its
	// button, View > While Playing)
	m_WhilePlayingMenu = new QMenu("&While Playing", this);
	m_WhilePlayingMenu->setObjectName("whilePlayingMenu");
	// a check for each row of the table (CSceneBinding::playedKindTable): water, ...
	for (const SPlayedKind &row : CSceneBinding::playedKindTable())
	{
		QAction *check = m_WhilePlayingMenu->addAction(row.Text);
		const QString name = QString::fromUtf8(row.Name);
		check->setObjectName("play" + name.left(1).toUpper() + name.mid(1) + "Action");
		check->setData(name);
		check->setCheckable(true);
		check->setChecked(true);
		check->setToolTip(row.ToolTip);
		m_WhilePlayingActions.append(check);
	}
	m_WhilePlayingMenu->setToolTipsVisible(true);

	m_HighlightAction = new QAction("&Highlight Selection", this);
	m_HighlightAction->setObjectName("highlightAction");
	m_HighlightAction->setCheckable(true);
	m_HighlightAction->setChecked(true);
	m_HighlightAction->setToolTip("The selected nodes, or the selected material, flash in the view when the selection changes");

	m_OutlineAction = new QAction("Selection &Outline", this);
	m_OutlineAction->setObjectName("outlineAction");
	m_OutlineAction->setCheckable(true);
	m_OutlineAction->setChecked(true);
	m_OutlineAction->setToolTip("Outline the selected nodes, also through what is in front of them");
	connect(m_OutlineAction, &QAction::toggled, this, [this](bool on) {
		if (on == m_ViewportOptions.Outline)
			return;
		SViewportOptions options = m_ViewportOptions;
		options.Outline = on;
		applyViewportOptions(options);
	});

	// the display switches: each entry is the option, as the grid's action is
	QActionGroup *surfaces = new QActionGroup(this);
	const char *surfaceTexts[SurfaceModeCount] = { "&Shaded", "Shaded + &Wireframe\tF4", "Wire&frame\tF3" };
	const char *surfaceTips[SurfaceModeCount] = { "Show the surfaces with their materials",
		"Show the surfaces with their triangle edges on top, for the mapping and the mesh density (F4)",
		"Show the triangle edges alone, the ones at the back too (F3 switches back to shaded)" };
	const QIcon surfaceIcons[SurfaceModeCount] = { Icons::surfaceShaded(), Icons::surfaceShadedWire(), Icons::surfaceWire() };
	for (int i = 0; i < SurfaceModeCount; ++i)
	{
		const TSurfaceMode mode = (TSurfaceMode)i;
		QAction *action = new QAction(surfaceIcons[i], surfaceTexts[i], surfaces);
		action->setObjectName(QString("surfaceAction_%1").arg(QString::fromLatin1(surfaceModeName(mode))));
		action->setCheckable(true);
		action->setToolTip(surfaceTips[i]);
		connect(action, &QAction::toggled, this, [this, mode](bool on) {
			if (!on || mode == m_ViewportOptions.Surface)
				return;
			SViewportOptions options = m_ViewportOptions;
			options.Surface = mode;
			applyViewportOptions(options);
		});
		m_SurfaceActions[i] = action;
	}
	QActionGroup *textures = new QActionGroup(this);
	const char *texturesTexts[TextureModeCount] = { "&Textured", "&Checker", "Textures &Off" };
	const char *texturesTips[TextureModeCount] = { "Show the textures",
		"Show a colored checker at the size of each texture, 64 texels a cell, for the density, stretching and turned or mirrored "
		"mapping. Cut-outs, transparency and the specular and user color masks stay.",
		"Hide the textures: the material colors, vertex colors and lighting show (lightmaps stay). Cut-outs, transparency and the "
		"specular and user color masks stay." };
	const QIcon texturesIcons[TextureModeCount] = { Icons::texturesShown(), Icons::texturesChecker(), Icons::texturesOff() };
	for (int i = 0; i < TextureModeCount; ++i)
	{
		const TTextureMode mode = (TTextureMode)i;
		QAction *action = new QAction(texturesIcons[i], texturesTexts[i], textures);
		action->setObjectName(QString("texturesAction_%1").arg(QString::fromLatin1(textureModeName(mode))));
		action->setCheckable(true);
		action->setToolTip(texturesTips[i]);
		connect(action, &QAction::toggled, this, [this, mode](bool on) {
			if (!on || mode == m_ViewportOptions.Textures)
				return;
			SViewportOptions options = m_ViewportOptions;
			options.Textures = mode;
			applyViewportOptions(options);
		});
		m_TexturesActions[i] = action;
	}
	// what of the scene the view shows: the view filter, View > Show and the menu of the Show button of the toolbar. A
	// check for each category, then the two presets
	m_ShowMenu = new QMenu("Sho&w", this);
	m_ShowMenu->setObjectName("showMenu");
	m_ShowMenu->setToolTipsVisible(true);
	for (int i = 0; i < ShowCategoryCount; ++i)
	{
		const TShowCategory category = (TShowCategory)i;
		QAction *action = m_ShowMenu->addAction(QString::fromLatin1(showCategoryText(category)));
		action->setObjectName(QString("showAction_%1").arg(QString::fromLatin1(showCategoryName(category))));
		action->setCheckable(true);
		action->setToolTip(QString::fromLatin1(showCategoryToolTip(category)));
		connect(action, &QAction::toggled, this, [this, category](bool on) {
			if (on == ((m_ViewportOptions.Shown & showBit(category)) != 0))
				return;
			SViewportOptions options = m_ViewportOptions;
			options.Shown = on ? (options.Shown | showBit(category)) : (options.Shown & ~showBit(category));
			applyViewportOptions(options);
		});
		m_ShowActions[i] = action;
	}
	m_ShowMenu->addSeparator();
	// (E and O are the keys of the first two categories)
	m_ShowEverythingAction = m_ShowMenu->addAction("Show E&verything");
	m_ShowEverythingAction->setObjectName("showEverythingAction");
	m_ShowEverythingAction->setToolTip("Show every category: the scene as the modelling program shows it, with the lights and the collision");
	connect(m_ShowEverythingAction, &QAction::triggered, this, [this]() {
		SViewportOptions options = m_ViewportOptions;
		options.Shown = ShowEverything;
		applyViewportOptions(options);
	});
	m_ShowExportedOnlyAction = m_ShowMenu->addAction("Show Exported Shapes O&nly");
	m_ShowExportedOnlyAction->setObjectName("showExportedOnlyAction");
	m_ShowExportedOnlyAction->setToolTip("Show what the game draws and nothing else: the exported shapes, the particle systems and the landscape");
	connect(m_ShowExportedOnlyAction, &QAction::triggered, this, [this]() {
		SViewportOptions options = m_ViewportOptions;
		options.Shown = ShowExportedOnly;
		applyViewportOptions(options);
	});
	// the level of detail the view draws of the shapes that have several: View > LOD Level, and the menu of the LOD button
	m_LodMenu = new QMenu("LOD &Level", this);
	m_LodMenu->setObjectName("lodMenu");
	m_LodMenu->setToolTipsVisible(true);
	m_LodGroup = new QActionGroup(this);
	m_LodGroup->setExclusive(true);
	const auto addLod = [this](const QString &text, const QString &name, sint32 lod, const QString &toolTip) {
		QAction *action = m_LodMenu->addAction(text);
		action->setObjectName(name);
		action->setCheckable(true);
		action->setToolTip(toolTip);
		m_LodGroup->addAction(action);
		connect(action, &QAction::triggered, this, [this, lod]() {
			SViewportOptions options = m_ViewportOptions;
			options.Lod = lod;
			applyViewportOptions(options);
		});
		return action;
	};
	m_LodFinestAction = addLod("&Finest", "lodAction_finest", LodFinest, "Every shape at its first level and in full detail, at any distance");
	m_LodDistanceAction = addLod("By &Distance", "lodAction_distance", LodByDistance,
	    "The level and the detail the game chooses by the distance of the camera, with its blends between levels. The game also lowers the "
	    "detail when many objects are in view, which the view does not do.");
	m_LodFinestAction->setChecked(true);
	rebuildLodMenu();
	// the keys of the modelling program: F3 between the wireframe and the shaded view it came from, F4 the edges over the
	// surfaces on and off
	m_WireframeKeyAction = new QAction(this);
	m_WireframeKeyAction->setObjectName("wireframeKeyAction");
	m_WireframeKeyAction->setShortcut(QKeySequence(Qt::Key_F3));
	connect(m_WireframeKeyAction, &QAction::triggered, this, [this]() {
		SViewportOptions options = m_ViewportOptions;
		options.Surface = options.Surface == SurfaceWire ? m_LastShaded : SurfaceWire;
		applyViewportOptions(options);
	});
	m_EdgedFacesKeyAction = new QAction(this);
	m_EdgedFacesKeyAction->setObjectName("edgedFacesKeyAction");
	m_EdgedFacesKeyAction->setShortcut(QKeySequence(Qt::Key_F4));
	connect(m_EdgedFacesKeyAction, &QAction::triggered, this, [this]() {
		SViewportOptions options = m_ViewportOptions;
		options.Surface = options.Surface == SurfaceShadedWire ? SurfaceShaded : SurfaceShadedWire;
		applyViewportOptions(options);
	});

	m_BackgroundAction = new QAction(Icons::background(), "&Background Color...", this);
	m_BackgroundAction->setToolTip("Background color of the view");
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

	// the page of the panel at the right: what the selected nodes are to the export, or the current material. Keys of the
	// window that no key of the view has (the digits and Ctrl with them turn the view)
	QActionGroup *pages = new QActionGroup(this);
	m_PageActions[PageNode] = new QAction(Icons::tabNode(), "&Node Properties", this);
	m_PageActions[PageNode]->setObjectName("nodePageAction");
	m_PageActions[PageNode]->setIconText("Node");
	m_PageActions[PageNode]->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_N));
	m_PageActions[PageNode]->setToolTip(QString("Show the NeL properties of the selected nodes in the panel at the right (%1)")
	        .arg(m_PageActions[PageNode]->shortcut().toString(QKeySequence::NativeText)));
	m_PageActions[PageMaterial] = new QAction(Icons::tabMaterial(), "&Material", this);
	m_PageActions[PageMaterial]->setObjectName("materialPageAction");
	m_PageActions[PageMaterial]->setIconText("Material");
	m_PageActions[PageMaterial]->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_M));
	m_PageActions[PageMaterial]->setToolTip(
	    QString("Show the current material in the panel at the right (%1)").arg(m_PageActions[PageMaterial]->shortcut().toString(QKeySequence::NativeText)));
	for (int page = 0; page < 2; ++page)
	{
		m_PageActions[page]->setCheckable(true);
		pages->addAction(m_PageActions[page]);
		connect(m_PageActions[page], &QAction::triggered, this, [this, page]() { setEditPage((TEditPage)page); });
	}
	m_PageActions[PageMaterial]->setChecked(true);

	m_ResetLayoutAction = new QAction("&Reset Layout", this);
	connect(m_ResetLayoutAction, &QAction::triggered, this, &CMainWindow::resetLayout);

	m_AboutAction = new QAction("&About NeL Material Editor", this);
	connect(m_AboutAction, &QAction::triggered, this, &CMainWindow::showAbout);
}

void CMainWindow::createPanels()
{
	// the view (or the start page) above the timeline strip
	m_Viewport = new CViewportWidget();
	m_Viewport->setDriverChoice(m_ActiveDriver);
	// F, G, F3 and F4 are keys of the view, as Z is: the tree, the sample grids and the fields keep their type-ahead, and a
	// combo box F4 opening its list (the View menu shows F3 and F4 with its entries)
	for (QAction *action : QList<QAction *>({ m_FrameSelectionAction, m_GridAction, m_WireframeKeyAction, m_EdgedFacesKeyAction }) + m_OrientationActions)
	{
		action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
		m_Viewport->addAction(action);
	}
	m_Viewport->navigationCube().setShown(m_NavCubeAction->isChecked());
	m_Viewport->navigationCube().setAxesShown(m_AxesAction->isChecked());
	m_ViewportMessage = new QLabel();
	m_ViewportMessage->setObjectName("viewportMessage");
	m_ViewportMessage->setWordWrap(true);
	m_ViewportMessage->setAlignment(Qt::AlignCenter);
	m_ViewportMessage->setTextInteractionFlags(Qt::TextSelectableByMouse);
	m_ViewportMessage->setMargin(16);
	createStartPage();
	m_ViewportStack = new QStackedWidget();
	m_ViewportStack->setObjectName("viewportArea");
	m_ViewportStack->addWidget(m_Viewport);
	m_ViewportStack->addWidget(m_ViewportMessage);
	m_ViewportStack->addWidget(m_StartPage);
	// what concerns the whole file and waits for the user, above the view and at its width
	m_FileNotices = new CFileNoticeBar();

	m_TimelineFrame = new CPanelFrame("Timeline", nullptr);
	m_TimelineFrame->setObjectName("timelineStrip");
	m_TimelineFrame->hide();

	m_Centre = new QSplitter(Qt::Vertical);
	m_Centre->setObjectName("centreSplitter");
	m_Centre->setChildrenCollapsible(false);
	m_Centre->addWidget(new CViewColumn(m_FileNotices, m_ViewportStack));
	m_Centre->addWidget(m_TimelineFrame);
	m_Centre->setStretchFactor(0, 1);
	m_Centre->setStretchFactor(1, 0);

	// left of the view, behind the tabs at the left edge of the window: what is in the scene, and the lights of the view
	m_ScenePanel = new CScenePanel(m_Settings);
	m_ScenePanel->setContextActions(QList<QAction *>() << m_AssignAction << m_RemoveMaterialAction << nullptr << m_FrameSelectionAction);
	// (the tab and the title line of the panel name it)
	CPanelFrame *scene = new CPanelFrame("Scene", m_ScenePanel);
	scene->setObjectName("scenePanel");
	scene->setBare(true);
	scene->setMinimumWidth(180);
	// the lights: one state for the Lights tab, View > Lighting and the settings. The panel is built of rollouts as the pages at
	// the right are, their open state kept beside theirs; it takes the width of the tab (a light is one line where that fits and
	// two where it does not), which is never narrower than the panel can be made
	m_RolloutStates.reset(new NLMTLUI::CSettingsRolloutStateStore(m_Settings->store()));
	m_Lighting = new CLightingController(m_Settings, &m_Viewport->core(), this);
	m_LightingPanel = new CLightingPanel(m_Lighting, m_RolloutStates.get(), this);
	m_LeftTabs = new NLMTLUI::CTabbedPanel(NLMTLUI::CTabbedPanel::EdgeWest);
	m_LeftTabs->setObjectName("leftPanel");
	m_LeftTabs->tabBar()->setObjectName("leftTabs");
	m_LeftTabs->pages()->setObjectName("leftPages");
	m_LeftTabs->addTab(scene, Icons::tabScene(), "Scene", s_SceneTabName);
	m_LeftTabs->addTab(m_LightingPanel, Icons::lighting(), "Lights", s_LightsTabName);
	m_LeftTabs->setTabToolTip(m_LeftTabs->indexOf(QString::fromLatin1(s_SceneTabName)), "The nodes of the scene: their materials, what the view shows of them, and their selection.");
	m_LeftTabs->setTabToolTip(m_LeftTabs->indexOf(QString::fromLatin1(s_LightsTabName)),
	    "The lights of the view: the presets, the ambient, and every light of the view, of the scene and of the file with its switch, its colors and its "
	    "place; the lightmaps and their layers.");
	m_LeftTabs->setTitleShown(true);
	// as it was left: the tab by its name (a name of no tab leaves the first)
	m_LeftTabs->setCurrentName(m_Settings->panelTab(s_LeftPanelName));
	connect(m_LeftTabs, &NLMTLUI::CTabbedPanel::currentChanged, this, [this](int index) { m_Settings->setPanelTab(s_LeftPanelName, m_LeftTabs->tabName(index)); });

	// a larger window gives its room to the view
	m_Upper = new QSplitter(Qt::Horizontal);
	m_Upper->setObjectName("upperSplitter");
	m_Upper->setChildrenCollapsible(false);
	m_Upper->addWidget(m_LeftTabs);
	m_Upper->addWidget(m_Centre);
	m_Upper->setStretchFactor(0, 0);
	m_Upper->setStretchFactor(1, 1);

	// under both, from the left edge of the window to the panel at the right: the panel of the tabs at the bottom
	createBottomTabs();

	// right, at the whole height: Material
	m_MaterialPanel = new CMaterialPanel(m_RolloutStates.get());
	// ... and the NeL properties of the selected nodes: one panel with two pages behind the tabs at its outer edge, each the
	// editor of the list that was used last (the Scene panel: Node; the Materials panel: Material)
	m_NodePage = new CNodePage(m_RolloutStates.get());
	m_EditTabs = new NLMTLUI::CTabbedPanel(NLMTLUI::CTabbedPanel::EdgeEast);
	m_EditTabs->setObjectName("materialPanel");
	m_EditTabs->tabBar()->setObjectName("editTabs");
	m_EditTabs->pages()->setObjectName("editPages");
	m_EditTabs->addTab(m_MaterialPanel, Icons::tabMaterial(), "Material", s_MaterialTabName);
	m_EditTabs->addTab(m_NodePage, Icons::tabNode(), "Node", s_NodeTabName);
	for (int page = 0; page < 2; ++page)
		m_EditTabs->setTabToolTip(m_EditTabs->indexOf(QString::fromLatin1(page == PageNode ? s_NodeTabName : s_MaterialTabName)), m_PageActions[page]->toolTip());
	// (as wide as its pages need at least: a rollout with its scroll bar beside it, so no rollout is cut or scrolls sideways)
	m_EditTabs->setTitleShown(true);
	connect(m_EditTabs, &NLMTLUI::CTabbedPanel::currentChanged, this, [this]() {
		const TEditPage page = editPage();
		m_PageActions[page]->setChecked(true);
		emit editPageChanged(page);
	});

	connect(m_MaterialPanel, &CMaterialPanel::noticeLevelChanged, this, &CMainWindow::updateTabMarks);
	connect(m_NodePage, &CNodePage::noticeLevelChanged, this, &CMainWindow::updateTabMarks);
	connect(m_LightingPanel, &CLightingPanel::noticeLevelChanged, this, &CMainWindow::updateTabMarks);

	m_Columns = new QSplitter(Qt::Horizontal);
	m_Columns->setObjectName("columnsSplitter");
	m_Columns->setChildrenCollapsible(false);
	m_Columns->addWidget(m_CentreBottom);
	m_Columns->addWidget(m_EditTabs);
	m_Columns->setStretchFactor(0, 1);
	m_Columns->setStretchFactor(1, 0);
	setCentralWidget(m_Columns);

	connect(m_Viewport, &CViewportWidget::driverReady, this, &CMainWindow::onDriverReady);
	connect(m_Viewport, &CViewportWidget::driverFailed, this, &CMainWindow::onDriverFailed);
	connect(m_Viewport, &CViewportWidget::viewProblem, this, [this](const QString &text) { showError(text); });
}

void CMainWindow::updateTabMarks()
{
	// what is wrong with the material, the nodes or the lights is said at the foot of their page: a light on the icon of its tab
	// says from the edge of the window that there is something, also while the other page is shown
	const auto icon = [this](const QIcon &plain, TProblemLevel level) {
		if (level == ProblemInformation)
			return plain;
		return Icons::marked(plain, NLMTLUI::severityColour(palette(), level == ProblemError ? NLMTLUI::TSeverity::Error : NLMTLUI::TSeverity::Warning));
	};
	m_EditTabs->setTabIcon(m_EditTabs->indexOf(QString::fromLatin1(s_MaterialTabName)), icon(Icons::tabMaterial(), m_MaterialPanel->noticeLevel()));
	m_EditTabs->setTabIcon(m_EditTabs->indexOf(QString::fromLatin1(s_NodeTabName)), icon(Icons::tabNode(), m_NodePage->noticeLevel()));
	m_LeftTabs->setTabIcon(m_LeftTabs->indexOf(QString::fromLatin1(s_LightsTabName)), icon(Icons::lighting(), m_LightingPanel->noticeLevel()));
}

CMainWindow::TEditPage CMainWindow::editPage() const
{
	return m_EditTabs && m_EditTabs->currentName() == QLatin1String(s_NodeTabName) ? PageNode : PageMaterial;
}

void CMainWindow::setEditPage(TEditPage page)
{
	// (the tab says the change: the action checked, editPageChanged)
	if (m_EditTabs && page != editPage())
		m_EditTabs->setCurrentName(QString::fromLatin1(page == PageNode ? s_NodeTabName : s_MaterialTabName));
}

void CMainWindow::createBottomTabs()
{
	// the panel of the tabs at the bottom, under the left panel and the view: the materials of the scene, the messages of the
	// scene's load and the log. It is in a splitter of its own under them and folds to its tab bar, which stays: the height
	// it gives up goes to the left panel and the view
	m_MaterialsPanel = new CMaterialsPanel(m_Settings);
	m_MaterialsPanel->setActions(m_AssignAction, m_RemoveMaterialAction);
	// (its tab names it)
	CPanelFrame *materials = new CPanelFrame("Materials", m_MaterialsPanel);
	materials->setObjectName("materialsPanel");
	materials->setBare(true);
	materials->setMinimumWidth(180);
	// the slots of the Multi/Sub-Object concerned, at the right of the samples while there is one
	m_MultiSubFrame = new CPanelFrame("Multi/Sub-Object", nullptr);
	m_MultiSubFrame->setObjectName("multiSubPanel");
	m_MultiSubFrame->setMinimumWidth(220);
	m_MultiSubFrame->hide();
	m_MaterialsSplit = new QSplitter(Qt::Horizontal);
	m_MaterialsSplit->setObjectName("materialsSplitter");
	m_MaterialsSplit->setChildrenCollapsible(false);
	m_MaterialsSplit->addWidget(materials);
	m_MaterialsSplit->addWidget(m_MultiSubFrame);
	m_MaterialsSplit->setStretchFactor(0, 1);
	m_MaterialsSplit->setStretchFactor(1, 0);
	connect(m_MaterialsSplit, &QSplitter::splitterMoved, this, [this]() { noteMultiSubWidth(); });

	m_MessagesPanel = new CMessagesPanel();
	// the log as the tools' console shows it, its time and level per line, a line for the commands of the editor
	m_LogPanel = new NLQT::CCommandLogDisplayer(nullptr);
	m_LogPanel->setObjectName("logPanel");
	m_LogPanel->layout()->setContentsMargins(0, 0, 0, 0);
	m_LogPanel->layout()->setSpacing(2);
	m_LogPanel->setShowTime(true);
	m_LogPanel->setShowSource(false);
	m_LogPanel->setFixedFont(true);
	m_LogPanel->commandInput()->setPlaceholderText("command (help lists them)");
	m_LogPanel->commandInput()->setToolTip(s_CommandLineTip);

	// (the tabs in the order of TBottomTab; a click on a tab leaves the keys to the view)
	m_BottomPanel = new NLMTLUI::CTabbedPanel(NLMTLUI::CTabbedPanel::EdgeSouth);
	m_BottomPanel->setObjectName("bottomTabsPanel");
	m_BottomPanel->tabBar()->setObjectName("bottomTabs");
	m_BottomPanel->pages()->setObjectName("bottomPanel");
	m_BottomPanel->foldButton()->setObjectName("bottomToggle");
	m_BottomPanel->strip()->setObjectName("bottomStrip");
	m_BottomPanel->addTab(m_MaterialsSplit, Icons::tabMaterials(), "Materials", s_MaterialsTabName);
	m_BottomPanel->addTab(m_MessagesPanel, Icons::tabMessages(), "Messages", s_MessagesTabName);
	m_BottomPanel->addTab(m_LogPanel, Icons::tabConsole(), "Console", s_ConsoleTabName);
	m_BottomPanel->setTabToolTip(BottomMaterials,
	    "Every material of the scene as a sample, those on nodes first; beside them the slots of a Multi/Sub-Object while one is concerned.");
	m_BottomPanel->setTabToolTip(BottomConsole,
	    "The log of the editor since the window opened, with a command line. Its menu copies and clears it, and switches wrapping and times.");
	m_BottomPanel->pages()->setMinimumHeight(90);
	// a click on a tab opens the panel there; on the tab that is open, it closes the panel
	m_BottomPanel->setFoldable(true);

	m_CentreBottom = new QSplitter(Qt::Vertical);
	m_CentreBottom->setObjectName("bottomSplitter");
	m_CentreBottom->setChildrenCollapsible(false);
	m_CentreBottom->addWidget(m_Upper);
	m_CentreBottom->addWidget(m_BottomPanel);
	m_CentreBottom->setStretchFactor(0, 1);
	m_CentreBottom->setStretchFactor(1, 0);

	connect(m_BottomPanel, &NLMTLUI::CTabbedPanel::currentChanged, this,
	    [this](int index) { m_Settings->setPanelTab(s_BottomPanelName, m_BottomPanel->tabName(index)); });
	connect(m_BottomPanel, &NLMTLUI::CTabbedPanel::foldedChanged, this, &CMainWindow::onBottomFolded);
	connect(m_CentreBottom, &QSplitter::splitterMoved, this, [this]() {
		if (isBottomPanelShown())
			m_BottomHeight = m_BottomPanel->height();
	});
	connect(m_MessagesPanel, &CMessagesPanel::messagesChanged, this, &CMainWindow::updateBottomTabs);
	// as it was left: the tab by its name (a name of no tab leaves the first), open unless it was closed
	m_BottomPanel->setCurrentName(m_Settings->panelTab(s_BottomPanelName));
	m_BottomPanel->setFolded(!m_Settings->bottomPanelShown());
	updateBottomTabs();
	updateBottomToggle();
}

QTabBar *CMainWindow::bottomTabs() const
{
	return m_BottomPanel->tabBar();
}

QStackedWidget *CMainWindow::bottomPanel() const
{
	return m_BottomPanel->pages();
}

QToolButton *CMainWindow::bottomToggle() const
{
	return m_BottomPanel->foldButton();
}

bool CMainWindow::isBottomPanelShown() const
{
	return !m_BottomPanel->isFolded();
}

void CMainWindow::setBottomPanelShown(bool shown)
{
	m_BottomPanel->setFolded(!shown);
}

void CMainWindow::onBottomFolded(bool folded)
{
	if (folded)
	{
		// its height for the next time
		if (m_LayoutRestored && m_BottomPanel->unfoldedSize().height() > m_BottomPanel->maximumHeight())
			m_BottomHeight = m_BottomPanel->unfoldedSize().height();
	}
	placeBottomPanel();
	// folded, the panel is its strip: nothing to drag
	if (QSplitterHandle *handle = m_CentreBottom->handle(1))
		handle->setEnabled(!folded);
	m_Settings->setBottomPanelShown(!folded);
	updateBottomToggle();
}

void CMainWindow::showBottomTab(TBottomTab tab)
{
	m_BottomPanel->setCurrentIndex(tab);
	setBottomPanelShown(true);
}

int CMainWindow::defaultBottomHeight(int total) const
{
	// a share of the height, and where the window has the room at least what two rows of samples take: the view keeps the
	// larger part
	return qMax(total * s_BottomPanelShare / 100, qMin(s_BottomPanelRows, total * 45 / 100));
}

void CMainWindow::placeBottomPanel()
{
	// before the window is laid out the splitter has no height: the layout's restore places it
	const int total = m_CentreBottom->height() - m_CentreBottom->handleWidth();
	if (!m_LayoutRestored || total <= 0)
		return;
	if (!isBottomPanelShown())
	{
		// closed, it is its bar: the room goes to the left panel and the view (a splitter leaves a part that got a lower limit
		// the place it had)
		const int strip = m_BottomPanel->maximumHeight();
		if (total > strip)
			m_CentreBottom->setSizes(QList<int>() << total - strip << strip);
		return;
	}
	const int minimum = m_BottomPanel->minimumSizeHint().height();
	const int height = qBound(minimum, m_BottomHeight > 0 ? m_BottomHeight : defaultBottomHeight(total), qMax(minimum, total * 3 / 4));
	m_CentreBottom->setSizes(QList<int>() << total - height << height);
	m_BottomHeight = height;
}

void CMainWindow::updateBottomToggle()
{
	const bool shown = isBottomPanelShown();
	bottomToggle()->setToolTip(shown ? QString("Close the panel of the tabs; the tabs stay, with their counts.")
	                                 : QString("Open the panel of the tab: the materials of the scene, the messages of the scene's load, or the console."));
}

void CMainWindow::updateBottomTabs()
{
	const int total = m_MessagesPanel->messages().size();
	const QString counts = m_MessagesPanel->countText();
	const QString scene = m_MessagesPanel->scene();
	// the tab says what a load left, also while another tab is shown: their number, and the mark of the worst in place of its icon
	m_BottomPanel->setTabText(BottomMessages, total ? QString("Messages (%1)").arg(total) : QString("Messages"));
	m_BottomPanel->setTabIcon(BottomMessages, total ? CMessagesPanel::levelIcon(m_MessagesPanel->worstLevel(), palette()) : Icons::tabMessages());
	m_BottomPanel->setTabToolTip(BottomMessages, total ? QString("What opening %1 said: %2.").arg(scene, counts) : QString("What opening the scene said: its errors, warnings and notes."));
}

void CMainWindow::createStartPage()
{
	// the centre of a window without a scene: what to do, what is being opened, or why it did not open
	m_StartPage = new QWidget();
	m_StartPage->setObjectName("startPage");
	m_StartPage->setAutoFillBackground(true);
	// (a shade darker than the panels, of the theme in force: made again at a change of the palette)
	NLMTLUI::setDerivedPalette(m_StartPage, [](const QPalette &inherited, QPalette &own) { own.setColor(QPalette::Window, inherited.color(QPalette::Window).darker(112)); });
	QVBoxLayout *layout = new QVBoxLayout(m_StartPage);
	layout->setContentsMargins(32, 24, 32, 24);
	layout->addStretch(2);
	QLabel *icon = new QLabel(m_StartPage);
	icon->setPixmap(Icons::app().pixmap(64, 64));
	icon->setAlignment(Qt::AlignHCenter);
	layout->addWidget(icon);
	m_StartTitle = new QLabel(m_StartPage);
	m_StartTitle->setObjectName("startTitle");
	m_StartTitle->setAlignment(Qt::AlignHCenter);
	QFont titleFont = m_StartTitle->font();
	titleFont.setPointSizeF(titleFont.pointSizeF() * 1.5);
	titleFont.setBold(true);
	m_StartTitle->setFont(titleFont);
	layout->addWidget(m_StartTitle);
	// the file the page is about, on one line: its path elided in the middle, whole in the tooltip
	m_StartPath = new CFittedLabel(m_StartPage);
	m_StartPath->setObjectName("startPath");
	m_StartPath->setAlignment(Qt::AlignHCenter);
	m_StartPath->setTextFormat(Qt::PlainText);
	m_StartPath->setForegroundRole(QPalette::PlaceholderText);
	m_StartPath->setMinimumWidth(40);
	m_StartPath->setMaximumWidth(620);
	m_StartPath->hide();
	// the message, its paths elided to the width (the whole message in the tooltip)
	m_StartText = new CFittedLabel(m_StartPage);
	m_StartText->setObjectName("startText");
	m_StartText->setAlignment(Qt::AlignHCenter);
	m_StartText->setWordWrap(true);
	m_StartText->setTextFormat(Qt::RichText);
	m_StartText->setTextInteractionFlags(Qt::TextSelectableByMouse);
	m_StartText->setMaximumWidth(620);
	QVBoxLayout *texts = new QVBoxLayout();
	texts->setSpacing(4);
	texts->addWidget(m_StartPath);
	texts->addWidget(m_StartText);
	QHBoxLayout *centred = new QHBoxLayout();
	centred->addStretch(1);
	centred->addLayout(texts, 4);
	centred->addStretch(1);
	layout->addLayout(centred);
	m_StartOpen = new QPushButton(Icons::open(), "Open...", m_StartPage);
	m_StartOpen->setObjectName("startOpenButton");
	m_StartOpen->setToolTip(m_OpenAction->toolTip());
	connect(m_StartOpen, &QPushButton::clicked, this, &CMainWindow::showOpenDialog);
	QHBoxLayout *buttons = new QHBoxLayout();
	buttons->addStretch(1);
	buttons->addWidget(m_StartOpen);
	buttons->addStretch(1);
	layout->addSpacing(8);
	layout->addLayout(buttons);
	// the recent files: a row each, the name as a link and the folder elided in the middle
	m_StartRecent = new QWidget(m_StartPage);
	m_StartRecent->setObjectName("startRecent");
	m_StartRecent->setMaximumWidth(620);
	m_StartRecentRows = new QVBoxLayout(m_StartRecent);
	m_StartRecentRows->setContentsMargins(0, 0, 0, 0);
	m_StartRecentRows->setSpacing(2);
	QHBoxLayout *recent = new QHBoxLayout();
	recent->addStretch(1);
	recent->addWidget(m_StartRecent, 4);
	recent->addStretch(1);
	layout->addSpacing(12);
	layout->addLayout(recent);
	layout->addStretch(3);
}

QList<QLabel *> CMainWindow::startRecentRows() const
{
	return m_StartRecent->findChildren<QLabel *>("startRecentRow");
}

void CMainWindow::setStartPage(const QString &title, const QString &file, const QString &message)
{
	m_StartTitle->setText(title);
	// the path as the window shows paths (shownPath), elided in the middle; whole in the tooltip
	const QString path = file.isEmpty() ? QString() : shownPath(file);
	const QString full = file.isEmpty() ? QString() : CProject::normalisePath(file);
	setFormat(m_StartPath, [path, full](const QFontMetrics &metrics, int width) { return NLMTLDOC::shownPathForm(metrics.elidedText(path, Qt::ElideMiddle, width), full); });
	m_StartPath->setToolTip(file.isEmpty() ? QString() : NLMTLDOC::pathInText(CProject::normalisePath(file)));
	m_StartPath->setVisible(!path.isEmpty());
	m_StartMessage = message;
	setFormat(m_StartText, [message, file](const QFontMetrics &metrics, int width) { return startMessageHtml(message, file, metrics, width); });
	// a message about a file says it whole in the tooltip (the paths in it may be elided)
	m_StartText->setToolTip(file.isEmpty() ? QString() : message);
}

void CMainWindow::setPlayMenuReachable(bool reachable)
{
	m_PlayButton->setMenuReachable(reachable);
}

QAction *CMainWindow::whilePlayingAction(const QString &name) const
{
	for (QAction *check : m_WhilePlayingActions)
	{
		if (check->data().toString() == name)
			return check;
	}
	return nullptr;
}

void CMainWindow::createMenus()
{
	QMenu *file = menuBar()->addMenu("&File");
	file->addAction(m_OpenAction);
	m_RecentMenu = file->addMenu("Open &Recent");
	m_RecentMenu->setObjectName("recentMenu");
	connect(m_RecentMenu, &QMenu::aboutToShow, this, &CMainWindow::updateRecentMenu);
	updateRecentMenu();
	file->addAction(m_CloseSceneAction);
	file->addSeparator();
	file->addAction(m_SaveAction);
	file->addAction(m_RevertAction);
	file->addSeparator();
	for (QAction *action : m_FileCommands->menuActions())
	{
		if (action)
			file->addAction(action);
		else
			file->addSeparator();
	}
	file->addSeparator();
	file->addAction(m_ExitAction);

	QMenu *edit = menuBar()->addMenu("&Edit");
	edit->addAction(m_UndoAction);
	edit->addAction(m_RedoAction);
	edit->addSeparator();
	edit->addAction(m_AssignAction);
	edit->addAction(m_RemoveMaterialAction);

	QMenu *view = menuBar()->addMenu("&View");
	view->addAction(m_FrameAction);
	view->addAction(m_FrameSelectionAction);
	view->addAction(m_ViewUndoAction);
	view->addAction(m_ViewRedoAction);
	QMenu *orientation = view->addMenu("Or&ientation");
	orientation->setObjectName("orientationMenu");
	orientation->setToolTipsVisible(true);
	for (int i = 0; i < m_OrientationActions.size(); ++i)
	{
		orientation->addAction(m_OrientationActions[i]);
		// the home view apart from the straight views
		if (i == 0)
			orientation->addSeparator();
	}
	view->addSeparator();
	view->addAction(m_PageActions[PageNode]);
	view->addAction(m_PageActions[PageMaterial]);
	view->addSeparator();
	view->addAction(m_GridAction);
	view->addAction(m_HighlightAction);
	view->addAction(m_OutlineAction);
	view->addAction(m_NavCubeAction);
	view->addAction(m_AxesAction);
	view->addMenu(m_ShowMenu);
	view->addMenu(m_LodMenu);
	view->addAction(m_Frame0Action);
	QMenu *surfaces = view->addMenu(Icons::surfaceShadedWire(), "S&urfaces");
	surfaces->setObjectName("surfacesMenu");
	for (QAction *action : m_SurfaceActions)
		surfaces->addAction(action);
	QMenu *textures = view->addMenu(Icons::texturesChecker(), "Te&xtures");
	textures->setObjectName("texturesMenu");
	for (QAction *action : m_TexturesActions)
		textures->addAction(action);
	view->addSeparator();
	view->addAction(m_PlayAction);
	view->addMenu(m_WhilePlayingMenu);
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
	toolBar->addAction(m_OpenAction);
	toolBar->addSeparator();
	toolBar->addAction(m_UndoAction);
	toolBar->addAction(m_RedoAction);
	toolBar->addSeparator();
	toolBar->addAction(m_SaveAction);
	toolBar->addAction(m_RevertAction);
	toolBar->addSeparator();
	toolBar->addAction(m_FrameAction);
	toolBar->addAction(m_FrameSelectionAction);
	toolBar->addAction(m_GridAction);
	// the display switches, each a button with its entries, showing the one chosen
	m_SurfaceButton = new QToolButton();
	m_SurfaceButton->setObjectName("surfaceButton");
	m_SurfaceButton->setToolTip("Surfaces: shaded, shaded + wireframe (F4), wireframe (F3)");
	m_SurfaceButton->setPopupMode(QToolButton::InstantPopup);
	m_SurfaceButton->setAutoRaise(true);
	QMenu *surfaces = new QMenu(m_SurfaceButton);
	for (QAction *action : m_SurfaceActions)
		surfaces->addAction(action);
	m_SurfaceButton->setMenu(surfaces);
	toolBar->addWidget(m_SurfaceButton);
	m_TexturesButton = new QToolButton();
	m_TexturesButton->setObjectName("texturesButton");
	m_TexturesButton->setToolTip("Textures: textured, checker or off");
	m_TexturesButton->setPopupMode(QToolButton::InstantPopup);
	m_TexturesButton->setAutoRaise(true);
	QMenu *textures = new QMenu(m_TexturesButton);
	for (QAction *action : m_TexturesActions)
		textures->addAction(action);
	m_TexturesButton->setMenu(textures);
	toolBar->addWidget(m_TexturesButton);
	// the view filter: what of the scene is shown, a check per category and the two presets (View > Show)
	m_ShowButton = new QToolButton();
	m_ShowButton->setObjectName("showButton");
	m_ShowButton->setIcon(Icons::shown());
	m_ShowButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
	m_ShowButton->setPopupMode(QToolButton::InstantPopup);
	m_ShowButton->setAutoRaise(true);
	m_ShowButton->setMenu(m_ShowMenu);
	toolBar->addWidget(m_ShowButton);
	// the level of detail of the shapes that have several
	m_LodButton = new QToolButton();
	m_LodButton->setObjectName("lodButton");
	m_LodButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
	m_LodButton->setPopupMode(QToolButton::InstantPopup);
	m_LodButton->setAutoRaise(true);
	m_LodButton->setMenu(m_LodMenu);
	toolBar->addWidget(m_LodButton);
	updateDisplayButtons();
	toolBar->addAction(m_BackgroundAction);
	m_LightingButton = new QToolButton();
	m_LightingButton->setObjectName("lightingButton");
	m_LightingButton->setIcon(Icons::lighting());
	m_LightingButton->setText("Lighting");
	m_LightingButton->setToolTip("Lighting: switch a whole set of lights, the lightmaps or a preset; the Lights tab at the left has every light");
	m_LightingButton->setPopupMode(QToolButton::InstantPopup);
	m_LightingButton->setAutoRaise(true);
	// the switches that are changed often, in a menu: a set of lights as a whole, the lightmaps, the presets, the reset, and the
	// way to the Lights tab, which has the rest. The entries View > Lighting has are the same actions
	m_LightingQuickMenu = new QMenu(m_LightingButton);
	m_LightingQuickMenu->setObjectName("lightingQuickMenu");
	m_LightingQuickMenu->setToolTipsVisible(true);
	for (QAction *action : m_LightSetActions)
		m_LightingQuickMenu->addAction(action);
	m_LightingQuickMenu->addSeparator();
	m_LightingQuickMenu->addAction(m_LightmapsAction);
	m_LightingQuickMenu->addSeparator();
	m_LightingQuickMenu->addActions(m_PresetGroup->actions());
	m_LightingQuickMenu->addSeparator();
	m_LightingQuickMenu->addAction(m_ResetLightingAction);
	m_LightingQuickMenu->addSeparator();
	m_LightingQuickMenu->addAction(m_LightingPanelAction);
	m_LightingButton->setMenu(m_LightingQuickMenu);
	toolBar->addWidget(m_LightingButton);
	toolBar->addSeparator();
	// Play, with what moves while it plays in the menu of its arrow
	// (a button that keeps its arrow usable while Play is disabled: the check that left Play nothing to move is in
	// the menu under the arrow)
	m_PlayButton = new NLMTLUI::CSplitToolButton();
	m_PlayButton->setObjectName("playButton");
	m_PlayButton->setMenu(m_WhilePlayingMenu);
	m_PlayButton->setDefaultAction(m_PlayAction);
	m_PlayButton->setAutoRaise(true);
	toolBar->addWidget(m_PlayButton);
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
	toolBar->addWidget(new QLabel(" Panoply "));
	m_Panoply = new CPanoplySelector();
	toolBar->addWidget(m_Panoply);
}

void CMainWindow::createStatusBar()
{
	// the message that waits: its mark, one line of it, how many others wait, and what can be done with it. The status bar hides
	// it while a passing message is shown, so there is one message at a time
	m_MessageLine = new QWidget();
	m_MessageLine->setObjectName("statusMessage");
	QHBoxLayout *line = new QHBoxLayout(m_MessageLine);
	line->setContentsMargins(2, 0, 0, 0);
	line->setSpacing(6);
	m_ErrorIcon = new QLabel(m_MessageLine);
	m_ErrorIcon->setObjectName("errorIcon");
	m_ErrorLabel = new NLMTLUI::CElidedLabel(QString(), m_MessageLine);
	m_ErrorLabel->setObjectName("errorLabel");
	m_ErrorMore = new QLabel(m_MessageLine);
	m_ErrorMore->setObjectName("errorMore");
	m_LoadMessages = new QToolButton(m_MessageLine);
	m_LoadMessages->setObjectName("loadMessagesButton");
	m_LoadMessages->setText("Show");
	m_LoadMessages->setToolTip("Show what the opening of the file said, in the Messages tab at the bottom");
	m_LoadMessages->setAutoRaise(true);
	m_LoadMessages->setFocusPolicy(Qt::NoFocus);
	connect(m_LoadMessages, &QToolButton::clicked, this, [this]() { showBottomTab(BottomMessages); });
	m_DismissError = new QToolButton(m_MessageLine);
	m_DismissError->setObjectName("dismissError");
	m_DismissError->setText("Dismiss");
	m_DismissError->setAutoRaise(true);
	connect(m_DismissError, &QToolButton::clicked, this, &CMainWindow::dismissError);
	line->addWidget(m_ErrorIcon);
	line->addWidget(m_ErrorLabel);
	line->addWidget(m_ErrorMore);
	line->addWidget(m_LoadMessages);
	line->addWidget(m_DismissError);
	line->addStretch(1);
	statusBar()->addWidget(m_MessageLine, 1);
	m_MessageTimer = new QTimer(this);
	m_MessageTimer->setObjectName("statusMessageTimer");
	m_MessageTimer->setSingleShot(true);
	connect(m_MessageTimer, &QTimer::timeout, this, [this]() { clearMessages(m_TimedTopic); });
	// what runs, at the right end
	m_LightmapStatus = new QLabel();
	m_LightmapStatus->setObjectName("lightmapStatus");
	m_LightmapStatus->hide();
	statusBar()->addPermanentWidget(m_LightmapStatus);
	clearError();
	updateBottomTabs();
}

void CMainWindow::setLightmapStatus(const QString &label, const QString &text)
{
	m_LightmapStatus->setText(m_LightmapStatus->fontMetrics().elidedText(label, Qt::ElideRight, 420));
	m_LightmapStatus->setToolTip(text);
	m_LightmapStatus->setVisible(!label.isEmpty());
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
	// the panel at the right at its share of the width, at the whole height; the left panel at its share of the width of the
	// window too, beside the view
	const int width = qMax(m_Columns->width(), 1);
	const int right = width * s_RightColumn / 100;
	m_Columns->setSizes(QList<int>() << width - right << right);
	const int left = width * s_LeftColumn / 100;
	m_Upper->setSizes(QList<int>() << left << qMax(1, width - right - left));
	const int centreHeight = qMax(m_Centre->height(), 1);
	m_Centre->setSizes(percentages(centreHeight, QList<int>() << 88 << 12));
}

void CMainWindow::restoreLayout()
{
	applyDefaultSizes();
	struct SSplitter
	{
		const char *Name;
		QSplitter *Splitter;
	};
	// a list of another number of sizes than the splitter has parts is of another layout: the default stays for it
	const SSplitter splitters[] = { { s_ColumnsName, m_Columns }, { s_UpperName, m_Upper }, { s_CentreName, m_Centre } };
	for (const SSplitter &entry : splitters)
	{
		const QList<int> sizes = m_Settings->splitterSizes(entry.Name);
		if (sizes.size() == entry.Splitter->count())
			entry.Splitter->setSizes(sizes);
	}
	// the panel of the tabs at the bottom at the height it was left at (its tab and whether it is open are set as it is made)
	m_BottomHeight = m_Settings->bottomPanelHeight();
	placeBottomPanel();
	// Multi/Sub-Object at the width it had beside the samples (kept while both were shown)
	const QList<int> materials = m_Settings->splitterSizes(s_MaterialsName);
	m_MultiSubWidth = materials.size() == 2 && materials[0] > 0 && materials[1] > 0 ? materials[1] : 0;
	placeMultiSub();
	// the sections under the rollouts of the pages, each at the height it was given
	for (const std::pair<const char *, CInfoSplit *> &page : infoSplits())
	{
		const QList<int> sizes = m_Settings->splitterSizes(page.first);
		page.second->setInfoHeight(sizes.size() == 2 ? sizes[1] : 0);
	}
	updateBottomToggle();
}

std::vector<std::pair<const char *, CInfoSplit *>> CMainWindow::infoSplits() const
{
	return { { s_MaterialInfoName, m_MaterialPanel->infoSplit() }, { s_NodeInfoName, m_NodePage->infoSplit() }, { s_LightsInfoName, m_LightingPanel->infoSplit() } };
}

void CMainWindow::resetLayout()
{
	m_Settings->clearLayout();
	applyDefaultSizes();
	m_BottomHeight = 0;
	placeBottomPanel();
	m_MultiSubWidth = 0;
	placeMultiSub();
	for (const std::pair<const char *, CInfoSplit *> &page : infoSplits())
		page.second->setInfoHeight(0);
	showHint("The panels are back in the proportions of the default layout.");
}

void CMainWindow::saveLayout()
{
	m_Settings->setWindowGeometry(saveGeometry());
	m_Settings->setSplitterSizes(s_ColumnsName, m_Columns->sizes());
	m_Settings->setSplitterSizes(s_UpperName, m_Upper->sizes());
	m_Settings->setSplitterSizes(s_CentreName, m_Centre->sizes());
	const int bottom = isBottomPanelShown() ? m_BottomPanel->height() : m_BottomHeight;
	if (bottom > 0)
		m_Settings->setBottomPanelHeight(bottom);
	// the sections under the rollouts, at the height the user gave them, also while they are not shown
	for (const std::pair<const char *, CInfoSplit *> &page : infoSplits())
	{
		const int height = page.second->infoHeight();
		if (height > 0)
			m_Settings->setSplitterSizes(page.first, QList<int>() << qMax(1, page.second->height() - page.second->handleWidth() - height) << height);
	}
	// the samples beside Multi/Sub-Object: as they are while both are shown, else as they were when they last were
	noteMultiSubWidth();
	if (m_MultiSubWidth > 0)
		m_Settings->setSplitterSizes(s_MaterialsName, QList<int>() << qMax(1, m_MaterialsSplit->width() - m_MaterialsSplit->handleWidth() - m_MultiSubWidth) << m_MultiSubWidth);
}

void CMainWindow::closeEvent(QCloseEvent *event)
{
	// the question about the unsaved edits of the scene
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
	// a theme change: the marks of the tabs and of the message of the status bar in the colours of the new palette
	if (event->type() == QEvent::PaletteChange && m_MessagesPanel)
		updateBottomTabs();
	if (event->type() == QEvent::PaletteChange && m_EditTabs)
		updateTabMarks();
	if (event->type() == QEvent::PaletteChange && m_MessageLine)
		showStandingMessage();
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
	// the view as it is shown, the navigation cube included
	QImage frame = m_Viewport->grabShownFrame(&error);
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
	// the scene and its folder in the project, then the program and the project
	QString title = "NeL Material Editor";
	if (m_Project.isValid())
		title += " - " + NLMTLDOC::pathInText(m_Project.root().isEmpty() ? m_Project.graphics() : m_Project.root());
	const QString scene = !m_DocumentPath.isEmpty() ? m_DocumentPath : (m_Controller ? m_Controller->scenePath() : QString());
	const bool loading = m_DocumentPath.isEmpty() && m_Controller && m_Controller->sceneState() == CSessionController::SceneLoading;
	if (!m_DocumentPath.isEmpty() || loading)
	{
		const QString relative = m_Project.relativePath(QFileInfo(scene).absolutePath());
		const QString folder = relative.isNull() ? NLMTLDOC::pathInText(QFileInfo(scene).absolutePath()) : NLMTLDOC::pathInText(relative);
		const QString name = loading ? QString("Opening %1").arg(QFileInfo(scene).fileName()) : QFileInfo(scene).fileName() + "[*]";
		title = folder.isEmpty() ? QString("%1 - %2").arg(name, title) : QString("%1 (%2) - %3").arg(name, folder, title);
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
	if (visible == isMultiSubVisible())
		return;
	// its width for the next time, before it goes
	if (!visible)
		noteMultiSubWidth();
	m_MultiSubFrame->setVisible(visible);
	if (visible)
		placeMultiSub();
	// the samples have another width and their rows other places: the selected one stays in sight, once they are laid out
	QTimer::singleShot(0, m_MaterialsPanel, [this]() { m_MaterialsPanel->revealSelected(); });
}

void CMainWindow::noteMultiSubWidth()
{
	// (a splitter that was never laid out has no sizes)
	if (!isMultiSubVisible())
		return;
	const QList<int> sizes = m_MaterialsSplit->sizes();
	if (sizes.size() == 2 && sizes[0] > 0 && sizes[1] > 0)
		m_MultiSubWidth = sizes[1];
}

void CMainWindow::placeMultiSub()
{
	// before the window is laid out the splitter has no width: the layout's restore places it
	const int total = m_MaterialsSplit->width() - m_MaterialsSplit->handleWidth();
	if (!m_LayoutRestored || total <= 0 || !isMultiSubVisible())
		return;
	// the width it had, else its share; the samples keep their least width
	const int least = m_MultiSubFrame->minimumWidth(), most = qMax(least, total - m_MaterialsSplit->widget(0)->minimumWidth());
	const int width = qBound(least, m_MultiSubWidth > 0 ? m_MultiSubWidth : total * s_MultiSubShare / 100, most);
	m_MaterialsSplit->setSizes(QList<int>() << total - width << width);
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

// ---------------------------------------------------------------------------------------------
// The project and the scene

void CMainWindow::setProject(const CProject &project)
{
	const bool changed = !project.sameAs(m_Project) || project.isValid() != m_Project.isValid();
	// the noted forms of the other project's files stood for its paths: the texts the window shows note theirs again
	if (changed)
		NLMTLDOC::forgetNotedPaths();
	m_Project = project;
	m_MaterialPanel->setPathBase(project.root(), project.graphics());
	updateTitle();
	if (!changed)
		return;
	updateRecentMenu();
	if (project.isValid())
		showHint(project.root().isEmpty() ? QString("Graphics folder %1 (no project root)").arg(NLMTLDOC::pathInText(project.graphics()))
		                                  : QString("Project %1").arg(NLMTLDOC::pathInText(project.root())),
		    8000);
	emit projectChanged();
}

QString CMainWindow::openFilter()
{
	QStringList patterns;
	for (const QString &extension : modelFileExtensions())
		patterns << "*." + extension;
	QStringList others;
	for (const QString &extension : modelFileExtensions())
	{
		if (extension != "max")
			others << "*." + extension;
	}
	return QString("Scenes and models (%1);;.max scenes (*.max);;glTF models (*.gltf *.glb);;Other models (%2)").arg(patterns.join(' '), others.join(' '));
}

QString CMainWindow::openDialogFolder() const
{
	const CProject::SFileSystem fileSystem = m_FileSystem.IsDirectory ? m_FileSystem : CProject::realFileSystem();
	const QString scene = m_Controller ? m_Controller->scenePath() : QString();
	if (!scene.isEmpty() && fileSystem.IsDirectory(QFileInfo(scene).absolutePath()))
		return QFileInfo(scene).absolutePath();
	const QString last = m_Settings->openFolder();
	if (!last.isEmpty() && fileSystem.IsDirectory(last))
		return last;
	if (m_Project.isValid())
		return m_Project.graphics();
	// the project of the current folder (the editor started from a folder of the project, its tools for one), as a
	// file finds its project
	const QString current = CProject::normalisePath(fileSystem.CurrentDirectory);
	const QString root = CProject::findRoot(current, fileSystem);
	if (!root.isEmpty())
	{
		const QString graphics = CProject::graphicsOfRoot(root);
		if (fileSystem.IsDirectory(graphics))
			return graphics;
	}
	return current;
}

void CMainWindow::showOpenDialog()
{
	const QString folder = openDialogFolder();
	QString chosen;
	if (m_FileChooser)
	{
		chosen = m_FileChooser(this, folder, openFilter());
	}
	else
	{
		QFileDialog dialog(this, "Open a Scene", folder, openFilter());
		dialog.setObjectName("openDialog");
		dialog.setFileMode(QFileDialog::ExistingFile);
		dialog.setAcceptMode(QFileDialog::AcceptOpen);
		if (dialog.exec() == QDialog::Accepted && !dialog.selectedFiles().isEmpty())
			chosen = dialog.selectedFiles().first();
	}
	if (chosen.isEmpty())
		return;
	m_Settings->setOpenFolder(QFileInfo(chosen).absolutePath());
	QString error;
	if (!openFile(chosen, error) && !error.isEmpty())
		showError(error);
}

bool CMainWindow::openFile(const QString &path, QString &error)
{
	if (!m_Controller)
	{
		error = "The window has no session to open files in.";
		return false;
	}
	const QString absolute = QFileInfo(path).absoluteFilePath();
	if (!m_Controller->openScene(absolute, CSessionController::UnsavedAsk, &error))
	{
		if (!error.isEmpty())
		{
			// the status line names the file as the window shows it (whole in the start page's tooltip)
			QString shown = error;
			shown.replace(QDir::toNativeSeparators(absolute), shownPath(absolute), Qt::CaseInsensitive);
			showError(error, shown);
			// the start page says it too when no scene is shown
			if (!m_Controller->activeDocument())
				setStartPage(QString("%1 is not opened").arg(QFileInfo(absolute).fileName()), absolute, error);
		}
		return false;
	}
	showHint(QString("Opening %1...").arg(shownPath(absolute)), 0);
	return true;
}

QString CMainWindow::shownPath(const QString &file) const
{
	// in the project: from its graphics folder or its root; else from the current folder when the file lies in it
	// a relative form is noted with the file it stands for: one of a file outside the project is no text to give as it is
	const QString full = CProject::normalisePath(file);
	if (m_Project.isValid() && !m_Project.relativePath(file).isNull())
		return NLMTLDOC::shownPathForm(m_Project.displayPath(file), full);
	const QString fromCurrent = CProject::relativeTo(QDir::currentPath(), file);
	if (!fromCurrent.isEmpty())
		return NLMTLDOC::shownPathForm(QDir::toNativeSeparators(fromCurrent), full);
	return NLMTLDOC::pathInText(full);
}

void CMainWindow::addRecentFile(const QString &path)
{
	m_Settings->addRecentFile(QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath()));
	updateRecentMenu();
}

void CMainWindow::updateRecentMenu()
{
	m_RecentMenu->clear();
	const QStringList files = m_Settings->recentFiles();
	if (files.isEmpty())
	{
		QAction *none = m_RecentMenu->addAction("No file opened yet");
		none->setEnabled(false);
	}
	int number = 0;
	QStringList shown;
	for (const QString &file : files)
	{
		++number;
		const bool exists = QFileInfo(file).isFile();
		QString text = NLMTLDOC::pathInText(file);
		text = NLMTLDOC::shownPathForm(m_RecentMenu->fontMetrics().elidedText(text, Qt::ElideMiddle, 520), file).replace('&', "&&");
		if (number < 10)
			text = QString("&%1 %2").arg(number).arg(text);
		QAction *action = m_RecentMenu->addAction(exists ? text : QString("%1 (not found)").arg(text));
		action->setToolTip(exists ? NLMTLDOC::pathInText(file) : QString("%1 does not exist any more").arg(NLMTLDOC::pathInText(file)));
		action->setStatusTip(action->toolTip());
		action->setEnabled(exists);
		action->setData(file);
		connect(action, &QAction::triggered, this, [this, file]() {
			QString error;
			if (!openFile(file, error) && !error.isEmpty())
				showError(error);
		});
		if (exists && shown.size() < s_RecentOnStartPage)
			shown << file;
	}
	if (!files.isEmpty())
	{
		m_RecentMenu->addSeparator();
		connect(m_RecentMenu->addAction("&Clear Recent Files"), &QAction::triggered, this, [this]() {
			m_Settings->clearRecentFiles();
			updateRecentMenu();
		});
	}
	m_RecentMenu->setToolTipsVisible(true);

	// the start page: a row per file, its name as the link and its folder elided in the middle to the width
	// (a row goes from the event loop: its link may be what opened the file that changed the list)
	while (QLayoutItem *item = m_StartRecentRows->takeAt(0))
	{
		if (QWidget *widget = item->widget())
		{
			widget->hide();
			widget->setObjectName(QString());
			widget->deleteLater();
		}
		delete item;
	}
	if (!shown.isEmpty())
	{
		QLabel *heading = new QLabel("Recent", m_StartRecent);
		heading->setObjectName("startRecentHeading");
		heading->setAlignment(Qt::AlignHCenter);
		QFont bold = heading->font();
		bold.setBold(true);
		heading->setFont(bold);
		m_StartRecentRows->addWidget(heading);
	}
	for (int index = 0; index < shown.size(); ++index)
	{
		const QString file = shown[index];
		CFittedLabel *row = new CFittedLabel(m_StartRecent);
		row->setObjectName("startRecentRow");
		row->setAlignment(Qt::AlignHCenter);
		row->setTextFormat(Qt::RichText);
		row->setTextInteractionFlags(Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);
		row->setMinimumWidth(40);
		const QString native = NLMTLDOC::pathInText(file);
		row->setToolTip(native);
		// the link names the row, never the file: the text of the window holds no path in a URL (the row keeps its file)
		const QString link = QString("recent:%1").arg(index);
		const QString name = QFileInfo(file).fileName();
		const QString folder = NLMTLDOC::pathInText(QFileInfo(file).absolutePath());
		row->setFormat([link, name, folder](const QFontMetrics &metrics, int width) {
			const int room = width - metrics.horizontalAdvance(name) - metrics.horizontalAdvance(QString("  "));
			const QString elided = room > metrics.horizontalAdvance(QString("...")) ? NLMTLDOC::shownPathForm(metrics.elidedText(folder, Qt::ElideMiddle, room), folder) : QString();
			return QString("<a href=\"%1\">%2</a>&nbsp;&nbsp;<span style=\"color:#808080\">%3</span>")
			    .arg(link.toHtmlEscaped(), name.toHtmlEscaped(), elided.toHtmlEscaped());
		});
		connect(row, &QLabel::linkActivated, this, [this, file](const QString &) {
			QString error;
			if (!openFile(file, error) && !error.isEmpty())
				showError(error);
		});
		m_StartRecentRows->addWidget(row);
	}
	m_StartRecent->setVisible(!shown.isEmpty());
}

void CMainWindow::updateSceneView()
{
	const CSessionController::TSceneState state = m_Controller ? m_Controller->sceneState() : CSessionController::SceneNone;
	const bool open = state == CSessionController::SceneOpen && m_Controller->activeDocument();
	if (open)
	{
		m_ViewportStack->setCurrentWidget(m_DriverFailed ? (QWidget *)m_ViewportMessage : (QWidget *)m_Viewport);
	}
	else
	{
		// the view makes its driver when it is first shown: it stays until the driver came (or failed)
		if (m_Viewport->isReady() || m_DriverFailed)
			m_ViewportStack->setCurrentWidget(m_StartPage);
		const QString scene = m_Controller ? m_Controller->scenePath() : QString();
		const QString name = QFileInfo(scene).fileName();
		if (state == CSessionController::SceneLoading)
			setStartPage(QString("Opening %1").arg(name), scene, m_Controller->sceneDetail());
		else if (state == CSessionController::SceneFailed)
			setStartPage(QString("%1 did not open").arg(name), scene, m_Controller->sceneDetail());
		else
			setStartPage("No scene is open", QString(), "Open a .max file or a model (glTF, FBX, OBJ, ...), or drop it on the window.");
		m_ScenePanel->setEmptyText(state == CSessionController::SceneLoading ? QString("Opening %1...").arg(name) : QString("No scene is open."));
	}
	m_StartOpen->setEnabled(state != CSessionController::SceneLoading);
	updateTitle();
}

QString CMainWindow::droppedFile(const QMimeData *data)
{
	if (!data || !data->hasUrls() || data->urls().size() != 1)
		return QString();
	const QUrl url = data->urls().first();
	if (!url.isLocalFile())
		return QString();
	const QString file = url.toLocalFile();
	return isModelFileName(QFileInfo(file).fileName()) ? file : QString();
}

void CMainWindow::dragEnterEvent(QDragEnterEvent *event)
{
	if (!droppedFile(event->mimeData()).isEmpty())
		event->acceptProposedAction();
	else
		event->ignore();
}

void CMainWindow::dragMoveEvent(QDragMoveEvent *event)
{
	if (!droppedFile(event->mimeData()).isEmpty())
		event->acceptProposedAction();
	else
		event->ignore();
}

void CMainWindow::dropEvent(QDropEvent *event)
{
	const QString file = droppedFile(event->mimeData());
	if (file.isEmpty())
	{
		event->ignore();
		return;
	}
	event->acceptProposedAction();
	// the drop ends first: the question about unsaved edits is not asked inside it
	const std::function<void()> open = [this, file]() {
		QString error;
		if (!openFile(file, error) && !error.isEmpty())
			showError(error);
	};
	QMetaObject::invokeMethod(this, open, Qt::QueuedConnection);
}

// ---------------------------------------------------------------------------------------------
// View

void CMainWindow::onDriverReady()
{
	m_DriverFailed = false;
	updateSceneView();
	showHint(QString("%1 view ready").arg(viewportDriverLabel(m_ActiveDriver)));
}

void CMainWindow::onDriverFailed(const QString &message)
{
	m_DriverFailed = true;
	m_ViewportMessage->setText(message);
	updateSceneView();
	// a platform without native windows (the offscreen one of the tests) is a fact, not a fault
	if (CViewportWidget::nativePlatform())
		showError(message);
	else
		showHint(message);
}

void CMainWindow::applyViewportOptions(const SViewportOptions &options)
{
	const bool changed = options != m_ViewportOptions;
	m_ViewportOptions = options;
	if (options.Surface != SurfaceWire)
		m_LastShaded = options.Surface;
	m_Viewport->setOptions(options);
	m_GridAction->setChecked(options.Grid);
	m_OutlineAction->setChecked(options.Outline);
	m_SurfaceActions[options.Surface]->setChecked(true);
	m_TexturesActions[options.Textures]->setChecked(true);
	for (int i = 0; i < ShowCategoryCount; ++i)
		m_ShowActions[i]->setChecked((options.Shown & showBit((TShowCategory)i)) != 0);
	if (QAction *lod = lodAction(options.Lod))
		lod->setChecked(true);
	updateDisplayButtons();
	if (m_Settings->viewportOptions() != options)
		m_Settings->setViewportOptions(options);
	if (changed)
		emit viewportOptionsChanged();
}

void CMainWindow::setShowCounts(const std::vector<uint> &counts, const std::vector<uint> &hiddenInFile, const QStringList &notShown,
    const std::vector<uint> &unresolved)
{
	m_ShowCounts = counts;
	for (int i = 0; i < ShowCategoryCount; ++i)
	{
		// a category the view shows nothing of for this kind of file says so, with the reason: without a word, an entry
		// without a number reads as a file that holds none
		if (i < notShown.size() && !notShown[i].isEmpty())
		{
			m_ShowActions[i]->setText(QString("%1\t(not shown for this kind of file)").arg(QString::fromLatin1(showCategoryText((TShowCategory)i))));
			m_ShowActions[i]->setToolTip(QString("%1. %2").arg(QString::fromLatin1(showCategoryToolTip((TShowCategory)i)), notShown[i]));
			continue;
		}
		// the entry with the number of nodes of the scene that are of the category, where there are any, and how many of
		// them the file hides: those start hidden, so that a checked category can show fewer nodes than it counts
		const QString text = QString::fromLatin1(showCategoryText((TShowCategory)i));
		const QString toolTip = QString::fromLatin1(showCategoryToolTip((TShowCategory)i));
		const uint count = (size_t)i < counts.size() ? counts[i] : 0;
		const uint hidden = (size_t)i < hiddenInFile.size() ? hiddenInFile[i] : 0;
		if (counts.empty())
		{
			// no scene: nothing to say
			m_ShowActions[i]->setText(text);
			m_ShowActions[i]->setToolTip(toolTip);
			continue;
		}
		if (count == 0)
		{
			// a category the open file holds nothing of says so: checking it does nothing, and the entry says why
			m_ShowActions[i]->setText(QString("%1\t(none)").arg(text));
			m_ShowActions[i]->setToolTip(QString("%1. The open file has none.").arg(toolTip));
			continue;
		}
		// (and how many of them hold a name that names no node, or several, or are a particle system the view draws none of: each
		// has the problem mark)
		const uint wrong = (size_t)i < unresolved.size() ? unresolved[i] : 0;
		const bool files = i == ShowParticles;
		QString counted = QString::number(count);
		if (hidden != 0)
			counted += QString(", %1 hidden in the file").arg(hidden);
		if (wrong != 0 && files)
			counted += QString(", %1 not drawn").arg(wrong);
		else if (wrong != 0)
			counted += QString(", %1 %2 no node").arg(wrong).arg(wrong == 1 ? QString("names") : QString("name"));
		m_ShowActions[i]->setText(QString("%1\t(%2)").arg(text, counted));
		QString tip = hidden == 0 ? toolTip
		                          : QString("%1. %2 of these %3 %4 hidden in the file and %5 hidden in the view: the eye of a node in the Scene "
		                                    "panel shows it, and Show All in the View, in the right-click menu of the Scene panel, shows all of them.")
		                                .arg(toolTip)
		                                .arg(hidden)
		                                .arg(count)
		                                .arg(hidden == 1 ? QString("is") : QString("are"), hidden == 1 ? QString("starts") : QString("start"));
		if (wrong != 0 && files)
			tip += QString("%1%2 of these %3 not drawn: %4 no .ps file, or %4 a file that is in none of the particle folders or does not load. A red "
			               "question mark is drawn on each, and its Export line says which.")
			           .arg(hidden == 0 ? QString(". ") : QString(" "))
			           .arg(wrong)
			           .arg(wrong == 1 ? QString("is") : QString("are"), wrong == 1 ? QString("it names") : QString("they name"));
		else if (wrong != 0)
			tip += QString("%1%2 of these %3 a name that names no node of the scene, or several: a red question mark is drawn on each, and the Node "
			               "page says which name.")
			           .arg(hidden == 0 ? QString(". ") : QString(" "))
			           .arg(wrong)
			           .arg(wrong == 1 ? QString("holds") : QString("hold"));
		m_ShowActions[i]->setToolTip(tip);
	}
}

QAction *CMainWindow::lodAction(sint32 lod) const
{
	if (lod == LodFinest)
		return m_LodFinestAction;
	if (lod == LodByDistance)
		return m_LodDistanceAction;
	return lod >= 2 && (size_t)(lod - 2) < m_LodLevelActions.size() ? m_LodLevelActions[lod - 2] : nullptr;
}

void CMainWindow::setLodLevels(uint levels, const std::vector<bool> &coarseInSome, const std::vector<bool> &coarseInAll)
{
	if (levels == m_LodLevels && coarseInSome == m_LodCoarseSome && coarseInAll == m_LodCoarseAll)
		return;
	m_LodLevels = levels;
	m_LodCoarseSome = coarseInSome;
	m_LodCoarseAll = coarseInAll;
	rebuildLodMenu();
}

void CMainWindow::rebuildLodMenu()
{
	// the entries of the levels from 2, and the remark: made again for the levels of the scene shown
	for (QAction *action : m_LodLevelActions)
	{
		m_LodGroup->removeAction(action);
		m_LodMenu->removeAction(action);
		delete action;
	}
	m_LodLevelActions.clear();
	if (m_LodRemarkAction)
	{
		m_LodMenu->removeAction(m_LodRemarkAction);
		delete m_LodRemarkAction;
		m_LodRemarkAction = nullptr;
	}
	for (uint level = 2; level <= m_LodLevels; ++level)
	{
		const bool some = level < m_LodCoarseSome.size() && m_LodCoarseSome[level], all = level < m_LodCoarseAll.size() && m_LodCoarseAll[level];
		QString text = level < 10 ? QString("Level &%1").arg(level) : QString("Level %1").arg(level);
		QString toolTip = QString("Level %1 of every shape with a LOD list: the node itself is level 1, its LOD nodes follow in the order of the list. "
		                          "A shape with fewer levels shows its last. A shape without a LOD list stays at its finest.")
		                      .arg(level);
		if (some)
		{
			text += all ? QString("\t(coarse mesh)") : QString("\t(coarse mesh in some shapes)");
			toolTip += " A coarse mesh level: the game draws it from the coarse texture of the build, which the editor does not make, so the view "
			           "draws it as a mesh with the materials of its own node.";
		}
		QAction *action = m_LodMenu->addAction(text);
		action->setObjectName(QString("lodAction_%1").arg(level));
		action->setCheckable(true);
		action->setToolTip(toolTip);
		m_LodGroup->addAction(action);
		const sint32 lod = (sint32)level;
		connect(action, &QAction::triggered, this, [this, lod]() {
			SViewportOptions options = m_ViewportOptions;
			options.Lod = lod;
			applyViewportOptions(options);
		});
		m_LodLevelActions.push_back(action);
	}
	if (m_LodLevels <= 1)
	{
		// a remark, not a choice
		m_LodRemarkAction = m_LodMenu->addAction("(no shape of this file has LOD levels)");
		m_LodRemarkAction->setObjectName("lodRemark");
		m_LodRemarkAction->setEnabled(false);
	}
	if (QAction *lod = lodAction(m_ViewportOptions.Lod))
		lod->setChecked(true);
	updateLodButton();
}

void CMainWindow::setLodOfSelection(uint level)
{
	if (level == m_LodOfSelection)
		return;
	m_LodOfSelection = level;
	updateLodButton();
}

void CMainWindow::resetNumberedLod()
{
	if (m_ViewportOptions.Lod < 2)
		return;
	SViewportOptions options = m_ViewportOptions;
	options.Lod = m_Settings->viewportOptions().Lod;
	applyViewportOptions(options);
}

void CMainWindow::updateLodButton()
{
	if (!m_LodButton)
		return;
	const sint32 lod = m_ViewportOptions.Lod;
	QString text = lod == LodByDistance ? QString("LOD: By Distance") : (lod >= 2 ? QString("LOD: Level %1").arg(lod) : QString("LOD: Finest"));
	if (m_LodOfSelection != 0)
		text += QString(" (level %1 of the selection)").arg(m_LodOfSelection);
	m_LodButton->setText(text);
	m_LodButton->setToolTip("Which level of detail the view draws of the shapes that have several. Selecting a LOD node shows its level while it is "
	                        "selected.");
}

void CMainWindow::updateDisplayButtons()
{
	updateLodButton();
	if (m_ShowButton)
	{
		// what is in force: a preset by its name, else how many categories of all
		const uint32 shown = m_ViewportOptions.Shown & ShowEverything;
		QStringList on, off;
		for (int i = 0; i < ShowCategoryCount; ++i)
			((shown & showBit((TShowCategory)i)) ? on : off) << QString::fromLatin1(showCategoryText((TShowCategory)i)).remove('&');
		m_ShowButton->setText(shown == ShowEverything ? QString("Show: Everything")
		                                              : (shown == ShowExportedOnly ? QString("Show: Exported") : QString("Show: %1 of %2").arg(on.size()).arg((int)ShowCategoryCount)));
		m_ShowButton->setToolTip(QString("What of the scene the view shows: %1.%2")
		        .arg(on.isEmpty() ? QString("nothing") : on.join(", "), off.isEmpty() ? QString() : QString(" Left out: %1.").arg(off.join(", "))));
	}
	if (m_SurfaceButton)
	{
		m_SurfaceButton->setIcon(m_SurfaceActions[m_ViewportOptions.Surface]->icon());
		m_SurfaceButton->setText(m_SurfaceActions[m_ViewportOptions.Surface]->text().section('\t', 0, 0).remove('&'));
	}
	if (m_TexturesButton)
	{
		m_TexturesButton->setIcon(m_TexturesActions[m_ViewportOptions.Textures]->icon());
		m_TexturesButton->setText(m_TexturesActions[m_ViewportOptions.Textures]->text().section('\t', 0, 0).remove('&'));
	}
}

void CMainWindow::chooseBackground()
{
	SViewportOptions options = m_ViewportOptions;
	const QColor colour = QColorDialog::getColor(toQColor(options.Background), this, "Background Color");
	if (!colour.isValid())
		return;
	options.Background = toRgba(colour);
	applyViewportOptions(options);
}

// ---------------------------------------------------------------------------------------------
// Lighting

void CMainWindow::showLightingPanel()
{
	m_LeftTabs->setCurrentName(QString::fromLatin1(s_LightsTabName));
	m_LeftTabs->setFolded(false);
}

bool CMainWindow::isLightingPanelShown() const
{
	return m_LeftTabs->currentName() == QLatin1String(s_LightsTabName) && !m_LeftTabs->isFolded();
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
	m_LightmapsAction->setToolTip(s_LightmapsActionTip);
	connect(m_LightmapsAction, &QAction::triggered, this, [this](bool checked) { m_Lighting->setLightmaps(checked); });
	// the settings of its calculation, as the list beside the switch of the Lighting panel chooses them
	m_LightmapSettingsMenu = menu->addMenu("Lightmap &Settings");
	m_LightmapSettingsMenu->setObjectName("lightingMenu_lightmapSettings");
	m_LightmapSettingsMenu->setToolTipsVisible(true);
	m_LightmapSettingsGroup = new QActionGroup(this);
	for (int i = 0; i < LightmapSettingsCount; ++i)
	{
		const TLightmapSettings settings = (TLightmapSettings)i;
		QAction *action = new QAction(QString::fromLatin1(lightmapSettingsLabel(settings)), m_LightmapSettingsGroup);
		action->setObjectName(QString("lightmapSettingsAction_%1").arg(QString::fromLatin1(lightmapSettingsName(settings))));
		action->setCheckable(true);
		action->setToolTip(QString::fromLatin1(lightmapSettingsTip(settings)));
		connect(action, &QAction::triggered, this, [this, settings]() { m_Lighting->setLightmapSettings(settings); });
		m_LightmapSettingsMenu->addAction(action);
	}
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
	m_LightingPanelAction = menu->addAction(Icons::lighting(), "Lights &Panel");
	m_LightingPanelAction->setObjectName("lightingPanelAction");
	m_LightingPanelAction->setToolTip("Show the Lights tab of the panel at the left: every light with its switch, its colors and its place");
	connect(m_LightingPanelAction, &QAction::triggered, this, &CMainWindow::showLightingPanel);
	// a set of lights as a whole, for the menu of the toolbar's lighting button: checked while every light of the set is on; a
	// click switches all on, or all off when all are on, as the check box of the set in the Lights tab does
	for (int s = 0; s < LightSetCount; ++s)
	{
		const TLightSet set = (TLightSet)s;
		QAction *action = new QAction(QString("%1 Lights").arg(lightSetLabel(set)), this);
		action->setObjectName(QString("lightSetAction_%1").arg(lightSetName(set)));
		action->setCheckable(true);
		connect(action, &QAction::triggered, this, [this, set](bool checked) { m_Lighting->setSetEnabled(set, checked); });
		m_LightSetActions[s] = action;
	}

	connect(m_Lighting, &CLightingController::lightingChanged, this, &CMainWindow::updateLightingMenu);
	connect(m_Lighting, &CLightingController::lightmapsChanged, this, &CMainWindow::updateLightingMenu);
	connect(m_Lighting, &CLightingController::fileLightsChanged, this, &CMainWindow::rebuildFileLightsMenu);
	rebuildFileLightsMenu();
}

QAction *CMainWindow::lightmapSettingsAction(TLightmapSettings settings) const
{
	return m_LightmapSettingsGroup->actions().value((int)settings);
}

void CMainWindow::rebuildFileLightsMenu()
{
	QMenu *setMenu = m_LightSetMenus[LightSetFile];
	setMenu->clear();
	const std::vector<const SLight *> lights = m_Lighting->lighting().lightsOf(LightSetFile);
	if (lights.empty())
	{
		QAction *none = setMenu->addAction(m_Lighting->fileMessage().isEmpty() ? QString("This file has no lights.") : m_Lighting->fileLabel());
		none->setToolTip(m_Lighting->fileMessage());
		none->setEnabled(false);
		setMenu->setToolTipsVisible(true);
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
		QAction *more = setMenu->addAction(QString("%1 more in the Lights tab").arg((int)lights.size() - s_FileLightsInMenu));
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
	// the sets as wholes: checked while every light of the set is on; a set without a light is greyed and says why
	for (int s = 0; s < LightSetCount; ++s)
	{
		const TLightSet set = (TLightSet)s;
		const TLightSetState state = lighting.setState(set);
		QAction *action = m_LightSetActions[s];
		action->setEnabled(state != SetEmpty);
		action->setChecked(state == SetOn);
		QString tip;
		if (state == SetEmpty)
			tip = set == LightSetFile && !m_Lighting->fileMessage().isEmpty() ? m_Lighting->fileMessage() : QString("This set has no lights.");
		else if (state == SetOn)
			tip = QString("The %1 lights are all on: switch them off").arg(lightSetLabel(set));
		else if (state == SetPartial)
			tip = QString("Some of the %1 lights are on: switch them all on").arg(lightSetLabel(set));
		else
			tip = QString("The %1 lights are off: switch them all on").arg(lightSetLabel(set));
		action->setToolTip(tip);
		action->setStatusTip(tip);
	}
	m_LightmapsAction->setChecked(lighting.Lightmaps);
	QString unavailable;
	const bool available = m_Lighting->lightmapsAvailable(&unavailable);
	m_LightmapsAction->setEnabled(available);
	m_LightmapsAction->setToolTip(available ? QString::fromLatin1(s_LightmapsActionTip) : unavailable);
	// the settings of the lightmaps, kept while the switch is off or has nothing to light, as the panel's list
	const QList<QAction *> lightmapSettings = m_LightmapSettingsGroup->actions();
	for (int i = 0; i < lightmapSettings.size(); ++i)
		lightmapSettings[i]->setChecked(i == (int)lighting.LightmapSettings);
	// the preset the lighting matches; none checked when it matches none
	const int preset = m_Lighting->preset();
	const QList<QAction *> presets = m_PresetGroup->actions();
	for (int i = 0; i < presets.size(); ++i)
		presets[i]->setChecked(i == preset);
}

void CMainWindow::showAbout()
{
	QMessageBox::about(this, "About NeL Material Editor",
	    QString("<b>NeL Material Editor</b><p>Edits the NeL materials and the NeL properties of the nodes in the .max files and the models of a "
	            "Ryzom Core project.</p>"
	            "<p>View: %1</p>")
	        .arg(viewportDriverLabel(m_ActiveDriver)));
}

// ---------------------------------------------------------------------------------------------
// Status bar

void CMainWindow::showHint(const QString &text, int timeout)
{
	statusBar()->showMessage(text, timeout);
}

void CMainWindow::showError(const QString &text, const QString &shown)
{
	nlwarning("Material editor: %s", text.toUtf8().constData());
	showMessage(ProblemError, QString(), shown.isEmpty() ? text : shown, text);
}

void CMainWindow::showMessage(TProblemLevel level, const QString &topic, const QString &shown, const QString &text, int timeout)
{
	// said again, or a later word on the same matter: one message, on top
	for (int i = m_Messages.size() - 1; i >= 0; --i)
	{
		if (m_Messages[i].Shown == shown || (!topic.isEmpty() && m_Messages[i].Topic == topic))
			m_Messages.removeAt(i);
	}
	const SStandingMessage message = { shown, text, level, topic };
	m_Messages.append(message);
	while (m_Messages.size() > MaxPendingErrors)
		m_Messages.removeFirst();
	if (timeout > 0)
	{
		m_TimedTopic = topic;
		m_MessageTimer->start(timeout);
	}
	else if (m_TimedTopic == topic)
	{
		m_MessageTimer->stop();
	}
	// what waits for the user is not put behind what passes
	statusBar()->clearMessage();
	showStandingMessage();
}

int CMainWindow::topMessage() const
{
	int top = -1;
	for (int i = 0; i < m_Messages.size(); ++i)
	{
		if (top < 0 || m_Messages[i].Level >= m_Messages[top].Level)
			top = i;
	}
	return top;
}

void CMainWindow::clearMessages(const QString &topic)
{
	for (int i = m_Messages.size() - 1; i >= 0; --i)
	{
		if (m_Messages[i].Topic == topic)
			m_Messages.removeAt(i);
	}
	showStandingMessage();
}

void CMainWindow::dismissError()
{
	const int top = topMessage();
	if (top >= 0)
		m_Messages.removeAt(top);
	showStandingMessage();
}

void CMainWindow::clearError()
{
	m_Messages.clear();
	showStandingMessage();
}

void CMainWindow::showStandingMessage()
{
	const int top = topMessage();
	const bool any = top >= 0;
	// the messages it stands over, the newest first: each comes back as the one above it is dismissed
	QStringList others;
	for (int i = m_Messages.size() - 1; i >= 0; --i)
	{
		if (i != top)
			others << m_Messages[i].Shown.section('\n', 0, 0);
	}
	m_ErrorLabel->setText(any ? m_Messages[top].Shown.section('\n', 0, 0) : QString());
	m_ErrorLabel->setToolTip(any ? m_Messages[top].Text : QString());
	if (any)
		m_ErrorIcon->setPixmap(CNoteList::mark(m_Messages[top].Level, palette()));
	m_ErrorMore->setText(others.isEmpty() ? QString() : QString("+%1").arg(others.size()));
	m_ErrorMore->setToolTip(others.isEmpty() ? QString() : QString("Other messages, not dismissed yet (Dismiss shows the next one):\n%1").arg(others.join("\n")));
	m_DismissError->setToolTip(others.isEmpty() ? QString("Dismiss this message (the log of the editor keeps it)") : QString("Dismiss this message: the next one is shown"));
	m_ErrorIcon->setVisible(any);
	m_ErrorLabel->setVisible(any);
	m_ErrorMore->setVisible(!others.isEmpty());
	m_LoadMessages->setVisible(any && m_Messages[top].Topic == QLatin1String(LoadTopic));
	m_DismissError->setVisible(any);
}

QString CMainWindow::messageText(TProblemLevel *level) const
{
	const int top = topMessage();
	if (level)
		*level = top >= 0 ? m_Messages[top].Level : ProblemInformation;
	return top >= 0 ? m_Messages[top].Shown : QString();
}

QString CMainWindow::errorText() const
{
	const QStringList errors = pendingErrors();
	return errors.isEmpty() ? QString() : errors.first();
}

QStringList CMainWindow::pendingErrors() const
{
	QStringList list;
	for (int i = m_Messages.size() - 1; i >= 0; --i)
	{
		if (m_Messages[i].Level == ProblemError)
			list << m_Messages[i].Shown;
	}
	return list;
}
