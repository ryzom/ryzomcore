/**
 * \file main_window.h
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

#ifndef NL_MATERIAL_EDITOR_MAIN_WINDOW_H
#define NL_MATERIAL_EDITOR_MAIN_WINDOW_H

#include "project.h"
#include "ui/edit_interfaces.h"
#include "viewport/lighting.h"
#include "viewport/viewport_options.h"

#include <QImage>
#include <QList>
#include <QMainWindow>
#include <QString>

#include <functional>
#include <memory>
#include <utility>
#include <vector>

class CEditorSettings;
class CFileNoticeBar;
class CInfoSplit;
class CLightingController;
namespace NLQT {
class CCommandLogDisplayer;
}
class CLightingPanel;
class CMessagesPanel;
class CSessionController;
class IDocumentSession;
class CMaterialPanel;
class CNodePage;
class CMaterialsPanel;
class CPanelFrame;
class CPanoplySelector;
class CSceneFileCommands;
class CScenePanel;
class CViewportWidget;
class QAction;
class QActionGroup;
class QComboBox;
class QLabel;
class QMenu;
class QMimeData;
class QPushButton;
class QSplitter;
class QStackedWidget;
class QTabBar;
class QTimer;
class QToolButton;
class QUndoGroup;
class QVBoxLayout;

namespace NLMTLUI {
class CElidedLabel;
class CSettingsRolloutStateStore;
class CSplitToolButton;
class CTabbedPanel;
}

/**
 * The window owns the panels and the actions; the session controller (setSession) fills them:
 * - files are opened with File > Open (a file dialog), File > Open Recent, a file dropped on the window,
 *   and the command line (openFile); the controller replaces the scene that is open;
 * - without a scene the centre shows the start page: the hint to open a file, the file being opened, or
 *   why it did not open;
 * - the Scene panel (the nodes), the Materials panel (every material of the file), the Material panel
 *   (the selected material), Multi/Sub-Object and timeline: setMultiSubContent(), setTimelineContent();
 * - undo: the scene's QUndoStack in undoGroup();
 * - saving: saveAction(), revertAction() (File menu and toolbar), their reasons as tooltips.
 */
class CMainWindow : public QMainWindow
{
	Q_OBJECT

public:
	/// `driver` is the driver of this run: the saved choice, or --driver.
	CMainWindow(CEditorSettings *settings, TViewportDriver driver, QWidget *parent = nullptr);
	~CMainWindow() override;

	// --- the project and the scene
	/// The project the scene is in (the title bar, the status line, the folder of File > Open).
	void setProject(const CProject &project);
	const CProject &project() const { return m_Project; }
	/// Opens a file in place of the scene that is open (through the controller: the question about its
	/// unsaved edits, the project of the file). False with the reason, which the status bar shows already (a caller
	/// does not say it there again); a cancelled question gives false with an empty reason.
	bool openFile(const QString &path, QString &error);
	/// File > Open: the file dialog in openDialogFolder(), with the formats the editor reads.
	void showOpenDialog();
	/// Where File > Open starts: the folder of the scene that is open, else the last folder used, else the
	/// graphics folder of the project in use (one --root or --graphics states, or the one of the last file
	/// opened), else the graphics folder of the project of the current folder (the nearest folder from it upward
	/// that holds '.nel', as for a file), else the current folder.
	QString openDialogFolder() const;
	/// A file as the start page and the status line name it: from the graphics folder or the root of the project
	/// in use when it lies in it, else from the current folder when it lies in that, else whole (native separators).
	QString shownPath(const QString &file) const;
	/// What openDialogFolder reads from the process and the disk (tests); the real ones by default.
	void setFileSystem(const CProject::SFileSystem &fileSystem) { m_FileSystem = fileSystem; }
	/// What File > Open asks (the folder, the filter): a file dialog by default; the tests answer.
	typedef std::function<QString(QWidget *parent, const QString &folder, const QString &filter)> TFileChooser;
	void setFileChooser(const TFileChooser &chooser) { m_FileChooser = chooser; }
	/// The name filter of File > Open.
	static QString openFilter();
	/// File > Open Recent: the file goes first.
	void addRecentFile(const QString &path);
	QMenu *recentMenu() const { return m_RecentMenu; }
	/// The entries of Open Recent as they are now (also made when the menu opens).
	void updateRecentMenu();

	// --- panels
	CViewportWidget *viewport() const { return m_Viewport; }
	CScenePanel *scenePanel() const { return m_ScenePanel; }
	CMaterialsPanel *materialsPanel() const { return m_MaterialsPanel; }
	CMaterialPanel *materialPanel() const { return m_MaterialPanel; }
	/// The pages of the panel at the right: the NeL properties of the selected nodes, and the current material.
	enum TEditPage
	{
		PageNode,
		PageMaterial
	};
	CNodePage *nodePage() const { return m_NodePage; }
	TEditPage editPage() const;
	/// Shows a page of the panel at the right, as its tabs do (View > Node Properties, View > Material). The page
	/// that is not shown keeps following the selection.
	void setEditPage(TEditPage page);
	/// The panel at the right: the Material and the Node page behind the tabs at its outer edge (named "material"
	/// and "node").
	NLMTLUI::CTabbedPanel *editTabs() const { return m_EditTabs; }
	QAction *editPageAction(TEditPage page) const { return m_PageActions[page]; }
	QUndoGroup *undoGroup() const { return m_UndoGroup; }
	/// The splitters: the panel at the right, at the whole height, beside the rest (columnsSplitter); in the rest, the
	/// panel of the tabs at the bottom under the others (bottomSplitter); above it the left panel beside the view
	/// (upperSplitter), and the view above the timeline (centreSplitter); in the Materials tab, the samples beside
	/// Multi/Sub-Object (materialsSplitter).
	QSplitter *columnsSplitter() const { return m_Columns; }
	QSplitter *upperSplitter() const { return m_Upper; }
	QSplitter *centreSplitter() const { return m_Centre; }
	QSplitter *materialsSplitter() const { return m_MaterialsSplit; }
	/// The view, the message shown in its place when there is no 3D view, and the start page.
	QStackedWidget *viewportArea() const { return m_ViewportStack; }
	/// The bar above the view, at its width, for what concerns the whole file and waits for the user, whatever is selected and
	/// whichever page is shown: a file changed on disk, a save that failed. The view gives it the height it needs.
	CFileNoticeBar *fileNotices() const { return m_FileNotices; }
	QWidget *startPage() const { return m_StartPage; }
	QLabel *startTitle() const { return m_StartTitle; }
	/// The message of the start page (rich text, its paths elided to the width) and the message as plain text.
	QLabel *startText() const { return m_StartText; }
	QString startMessage() const { return m_StartMessage; }
	/// The file the start page is about (its path elided in the middle, whole in the tooltip); hidden when none.
	QLabel *startPath() const { return m_StartPath; }
	/// The recent files of the start page: one row each, the name and the folder elided in the middle.
	QList<QLabel *> startRecentRows() const;

	void setMultiSubContent(QWidget *content);
	void setMultiSubVisible(bool visible);
	bool isMultiSubVisible() const;
	void setTimelineContent(QWidget *content);
	void setTimelineVisible(bool visible);
	bool isTimelineVisible() const;

	/// The tabs at the bottom of the window, from its left edge to the panel at the right: the materials of the scene (the
	/// samples, and beside them the slots of the Multi/Sub-Object concerned), the messages of the last load of the scene, and
	/// the log of the editor. Their bar stays at the bottom; the panel of the tab shown is above the bar, in a splitter of its
	/// own under the left panel and the view (open on Materials by default), or is closed with the bar alone left. Nothing
	/// opens it or changes its tab by itself: a message that comes shows as a count on its tab.
	enum TBottomTab
	{
		BottomMaterials = 0,
		BottomMessages = 1,
		BottomConsole = 2
	};
	CMessagesPanel *messagesPanel() const { return m_MessagesPanel; }
	/// The Console tab: the tools' console (NLQT::CCommandLogDisplayer), NeL's log of the editor and a line for its commands.
	NLQT::CCommandLogDisplayer *logPanel() const { return m_LogPanel; }
	/// The panel of the tabs (its tabs are named "materials", "messages" and "console"), and its parts: the bar, the pages
	/// and the button at the end of the bar that closes and opens the panel.
	NLMTLUI::CTabbedPanel *bottomTabsPanel() const { return m_BottomPanel; }
	QTabBar *bottomTabs() const;
	QStackedWidget *bottomPanel() const;
	QToolButton *bottomToggle() const;
	/// The left panel and the view (upperSplitter) above the panel of the tabs.
	QSplitter *bottomSplitter() const { return m_CentreBottom; }
	/// The panel of the tabs open or closed (the bar stays); the settings keep it, and its height.
	void setBottomPanelShown(bool shown);
	bool isBottomPanelShown() const;
	/// Opens the panel at a tab.
	void showBottomTab(TBottomTab tab);

	/// The session of the models: the window opens and shows the scene through it (CSessionController).
	/// The session is not owned and must outlive the window's use of it.
	void setSession(IDocumentSession *session);
	CSessionController *controller() const { return m_Controller; }
	/// File > Save As glTF, Save NeL Data in Sidecar / in Model File, Export Scene, Export Scene and Lightmaps.
	CSceneFileCommands *fileCommands() const { return m_FileCommands; }
	/// The scene in the title bar, with the mark of unsaved edits; an empty path shows none.
	void setDocumentTitle(const QString &path, bool modified);

	// --- actions
	QAction *openAction() const { return m_OpenAction; }
	QAction *closeSceneAction() const { return m_CloseSceneAction; }
	QAction *saveAction() const { return m_SaveAction; }
	QAction *revertAction() const { return m_RevertAction; }
	/// View > Show Frame 0: checkable, its check and enabled state set by the session controller
	QAction *frame0Action() const { return m_Frame0Action; }
	QAction *undoAction() const { return m_UndoAction; }
	QAction *redoAction() const { return m_RedoAction; }
	QAction *assignAction() const { return m_AssignAction; }
	QAction *removeMaterialAction() const { return m_RemoveMaterialAction; }
	QAction *frameAction() const { return m_FrameAction; }
	QAction *frameSelectionAction() const { return m_FrameSelectionAction; }
	QAction *gridAction() const { return m_GridAction; }
	QAction *playAction() const { return m_PlayAction; }
	/// What moves by itself while the animation plays: View > While Playing, the menu of the Play button
	QMenu *whilePlayingMenu() const { return m_WhilePlayingMenu; }
	/// Its checks, one for each row of CSceneBinding::playedKindTable() in its order; the name of the row is the data of
	/// the action
	const QList<QAction *> &whilePlayingActions() const { return m_WhilePlayingActions; }
	/// The check of a row by its name ("water"), or none
	QAction *whilePlayingAction(const QString &name) const;
	/// The Play button: Play on its face, the checks of whilePlayingMenu() under its arrow. The arrow stays usable while
	/// Play is disabled and the scene has something a check under it would move (setPlayMenuReachable): a check taken
	/// off there is put back there.
	NLMTLUI::CSplitToolButton *playButton() const { return m_PlayButton; }
	void setPlayMenuReachable(bool reachable);
	QAction *highlightAction() const { return m_HighlightAction; }
	/// View > Selection Outline, and the entries of View > Surfaces and View > Textures (the actions are the options: their
	/// checked state, the keys F3 and F4, the tool buttons, the endpoint and the settings all go through them).
	QAction *outlineAction() const { return m_OutlineAction; }
	QAction *surfaceAction(TSurfaceMode mode) const { return m_SurfaceActions[mode]; }
	QAction *texturesAction(TTextureMode mode) const { return m_TexturesActions[mode]; }
	/// The view filter: View > Show, which is also the menu of the Show button of the toolbar. A check for each category
	/// (showAction: the checks are the option, as the entries of View > Surfaces are), then the two presets, Show
	/// Everything and Show Exported Shapes Only. No entry is ever disabled: the filter is a setting of the view and holds
	/// for the next file too.
	QMenu *showMenu() const { return m_ShowMenu; }
	QAction *showAction(TShowCategory category) const { return m_ShowActions[category]; }
	QAction *showEverythingAction() const { return m_ShowEverythingAction; }
	QAction *showExportedOnlyAction() const { return m_ShowExportedOnlyAction; }
	QToolButton *showButton() const { return m_ShowButton; }
	/// The level of detail the view draws of the shapes that have several: View > LOD Level, which is also the menu of the LOD button after
	/// the Show button. Finest, By Distance, then a Level n for each level of the deepest shape of the scene shown (the actions are the
	/// option, as View > Surfaces are: the endpoint, the script and the settings go through the options). lodAction is null for a level
	/// the scene shown does not have.
	QMenu *lodMenu() const { return m_LodMenu; }
	QAction *lodAction(sint32 lod) const;
	QToolButton *lodButton() const { return m_LodButton; }
	/// The levels the scene shown has (1 without a multi-LOD shape) and which of them are a coarse mesh in some and in all of the shapes
	/// that have them (index n for level n): the entries of the menu follow.
	void setLodLevels(uint levels, const std::vector<bool> &coarseInSome, const std::vector<bool> &coarseInAll);
	/// The level (from 1) the selection shows in the shapes of the selected LOD nodes, 0 when it shows none: the button says so.
	void setLodOfSelection(uint level);
	/// A numbered level is of the session and of the model: back to what the settings keep (finest or by distance).
	void resetNumberedLod();
	/// How many nodes of the scene shown are of each category, and how many of those the file hides, which start hidden
	/// in the view (ShowCategoryCount numbers each; none for no scene): the entries carry them. notShown: for a category
	/// the view shows nothing of for the kind of file of the scene, why (IEditorScene::showCategoryNotShown; an entry
	/// each, or none): its entry says so in place of a number, with the reason in its tooltip.
	void setShowCounts(const std::vector<uint> &counts, const std::vector<uint> &hiddenInFile, const QStringList &notShown = QStringList(),
	    const std::vector<uint> &unresolved = std::vector<uint>());
	QToolButton *surfaceButton() const { return m_SurfaceButton; }
	QToolButton *texturesButton() const { return m_TexturesButton; }
	/// The texture set of the view (CSessionController gives it to the scene shown).
	QComboBox *textureSetCombo() const { return m_TextureSet; }
	/// The Panoply drop-down beside it (the panoply colors of the view).
	CPanoplySelector *panoplySelector() const { return m_Panoply; }
	/// The background, the grid, the display switches and the outline of the view, as the View menu sets them; a change is
	/// applied to the view and the settings as that menu does.
	const SViewportOptions &viewportOptions() const { return m_ViewportOptions; }
	void setViewportOptions(const SViewportOptions &options) { applyViewportOptions(options); }
	/// The lights of the view: the Lighting panel in the Lights tab, the menu of the toolbar's lighting button and
	/// View > Lighting, its menu for the keyboard, work on it.
	CLightingController *lighting() const { return m_Lighting; }
	/// The Lighting panel: the page of the Lights tab of the left panel.
	CLightingPanel *lightingPanel() const { return m_LightingPanel; }
	/// The left panel: the Scene panel and the Lighting panel behind the tabs at its outer edge (named "scene" and
	/// "lights"); the settings keep the tab shown.
	NLMTLUI::CTabbedPanel *leftTabs() const { return m_LeftTabs; }
	/// The toolbar's lighting button and its menu, the switches that are changed often: a check for each set of lights as
	/// a whole (lightSetAction), Lightmaps, the presets, Reset Lighting, and Lights Panel; all but the checks of the sets
	/// are the actions of View > Lighting.
	QToolButton *lightingButton() const { return m_LightingButton; }
	QMenu *lightingQuickMenu() const { return m_LightingQuickMenu; }
	/// Checked while every light of the set is on; a click switches all on, or all off when all are on. Disabled, with
	/// the reason as its tooltip, for a set without a light.
	QAction *lightSetAction(TLightSet set) const { return m_LightSetActions[set]; }
	/// View > Lighting > Lights Panel, also the last entry of the button's menu.
	QAction *lightingPanelAction() const { return m_LightingPanelAction; }
	QMenu *lightingMenu() const { return m_LightingMenu; }
	/// Shows the Lighting panel: the Lights tab of the left panel.
	void showLightingPanel();
	bool isLightingPanelShown() const;

	// --- status bar
	// one message at a time, at the left: a passing one (showHint, a status tip) stands over the one that waits (showError,
	// showMessage), which is there again after it. What runs has its progress at the right end
	/// A message that passes, after timeout milliseconds (0: with the next one).
	void showHint(const QString &text, int timeout = 8000);
	/// The progress of the lightmap preview at the right end of the status bar while it runs, and the text of its tooltip; an empty
	/// line hides it.
	void setLightmapStatus(const QString &label, const QString &text);
	QLabel *lightmapStatusLabel() const { return m_LightmapStatus; }
	/// "Show", beside the message of a load that left errors or warnings: opens the Messages tab. Hidden for every other message.
	QToolButton *loadMessagesButton() const { return m_LoadMessages; }
	/// View > Lighting > Lightmaps, the switch of the Lighting panel for the keyboard.
	QAction *lightmapsAction() const { return m_LightmapsAction; }
	/// View > Lighting > Lightmap Settings, the list beside the switch of the Lighting panel for the keyboard: the entry of each
	/// of the settings (SLighting::LightmapSettings), the one in force checked.
	QMenu *lightmapSettingsMenu() const { return m_LightmapSettingsMenu; }
	QAction *lightmapSettingsAction(TLightmapSettings settings) const;
	/// A message that waits until it is dismissed, with the mark of its level. shown is the line of the status bar (its paths as
	/// the window shows them, shownPath; its first line when it has several), text the whole of it, its tooltip. One shown over
	/// another does not replace it: they are kept, the newest of the most serious level shown, "+n" beside it with the others in
	/// its tooltip (the same text again moves to the top; the oldest go past MaxPendingErrors, the log has them). topic: what it
	/// is about, when a later one on the same takes its place and clearMessages can take it away (s_LoadTopic and the others);
	/// timeout: it goes by itself after so many milliseconds.
	void showMessage(TProblemLevel level, const QString &topic, const QString &shown, const QString &text, int timeout = 0);
	/// An error that waits until it is dismissed (showMessage without a topic), also written to the log, whole.
	void showError(const QString &text, const QString &shown = QString());
	/// Takes the message of a topic away.
	void clearMessages(const QString &topic);
	/// The topics of messages: what the opening of the scene left, what its last save did, how the calculation of its lightmaps ended.
	static const char *const LoadTopic;
	static const char *const SaveTopic;
	static const char *const LightmapTopic;
	/// How long the warnings of a load are in the status bar; the Messages tab keeps their number and their mark.
	static constexpr int LoadWarningTime = 15000;
	/// The message that waits and is shown, whatever its level; its text is empty when there is none.
	QString messageText(TProblemLevel *level = nullptr) const;
	/// The Dismiss button: the message shown goes, the one it was shown over comes back.
	void dismissError();
	/// Every message goes.
	void clearError();
	/// The newest error not dismissed yet (the message shown, as the errors stand over the warnings); empty when none.
	QString errorText() const;
	/// The errors not dismissed yet, the newest first.
	QStringList pendingErrors() const;
	static constexpr int MaxPendingErrors = 32;

	/// A picture of the whole window in device pixels, with the frame of the 3D view drawn into the
	/// view's place (a grab of the widgets alone has nothing there: the driver draws its window
	/// itself). viewError receives why the view is left out, when it is.
	QImage grabWindow(QString *viewError = nullptr);

	// --- layout
	/// The proportions of the default layout at the current size: the panel at the right 30 percent of the width, the
	/// left panel a quarter of it, the panel of the tabs at the bottom a good third of the height.
	void resetLayout();
	/// Writes the geometry and the splitter sizes to the settings.
	void saveLayout();

signals:
	void saveRequested();
	void revertRequested();
	void projectChanged();
	/// The window became the active window (files may have changed on disk meanwhile).
	void windowActivated();
	/// The options of the view changed (viewportOptions).
	void viewportOptionsChanged();
	/// The panel at the right shows another page (TEditPage).
	void editPageChanged(int page);

protected:
	void closeEvent(QCloseEvent *event) override;
	void showEvent(QShowEvent *event) override;
	void changeEvent(QEvent *event) override;
	/// The undo and redo keys in a text field of the window (a spinner's field) undo the document,
	/// as Edit > Undo does, not the typing of the field.
	bool eventFilter(QObject *watched, QEvent *event) override;
	/// A model file dropped on the window opens.
	void dragEnterEvent(QDragEnterEvent *event) override;
	void dragMoveEvent(QDragMoveEvent *event) override;
	void dropEvent(QDropEvent *event) override;

private:
	void createActions();
	void createPanels();
	void createStartPage();
	void createMenus();
	void createToolBar();
	void createStatusBar();
	/// The panel of the tabs at the bottom and the splitter it is in, under the left panel and the view.
	void createBottomTabs();
	/// The texts of the tabs and the status bar's line after the messages of the scene.
	void updateBottomTabs();
	/// The icons of the Material, the Node and the Lights tab: with a light where something is wrong with what the page shows.
	void updateTabMarks();
	void updateBottomToggle();
	/// The panel of the tabs was closed or opened: its height kept or given back, the settings.
	void onBottomFolded(bool folded);
	/// The panel of the tabs at the height it had, else at defaultBottomHeight.
	void placeBottomPanel();
	/// The height the panel of the tabs opens at the first time, in a splitter of a height.
	int defaultBottomHeight(int total) const;
	/// Multi/Sub-Object at the width it had beside the samples, else at its share; its width as it is, for the next time.
	void placeMultiSub();
	/// The sections under the rollouts of the Material, the Node and the Lights page, with the names the settings keep their
	/// heights by.
	std::vector<std::pair<const char *, CInfoSplit *>> infoSplits() const;
	void noteMultiSubWidth();
	void restoreLayout();
	void applyDefaultSizes();
	void onDriverReady();
	void onDriverFailed(const QString &message);
	/// The centre after the state of the scene: the view, or the start page with what it says.
	void updateSceneView();
	/// What the start page says: a title, the file it is about (none: empty) and a message.
	void setStartPage(const QString &title, const QString &file, const QString &message);
	void applyViewportOptions(const SViewportOptions &options);
	/// The tool buttons of the display switches show the mode chosen.
	void updateDisplayButtons();
	void chooseBackground();
	void createLightingMenu();
	/// The switches of View > Lighting after the lighting.
	void updateLightingMenu();
	/// The entries of the File Lights menu after the lights of the shown model.
	void rebuildFileLightsMenu();
	void showAbout();
	void updateTitle();
	/// The model file a drag carries (one local file of a format the editor reads); empty otherwise.
	static QString droppedFile(const QMimeData *data);

	CEditorSettings *m_Settings;
	TViewportDriver m_ActiveDriver;
	CProject m_Project;
	SViewportOptions m_ViewportOptions;
	bool m_LayoutRestored = false;
	TFileChooser m_FileChooser;
	CProject::SFileSystem m_FileSystem;

	// panels
	QSplitter *m_Columns = nullptr;
	QSplitter *m_Upper = nullptr;
	QSplitter *m_Centre = nullptr;
	QSplitter *m_MaterialsSplit = nullptr;
	CScenePanel *m_ScenePanel = nullptr;
	CMaterialsPanel *m_MaterialsPanel = nullptr;
	CViewportWidget *m_Viewport = nullptr;
	QLabel *m_ViewportMessage = nullptr;
	QStackedWidget *m_ViewportStack = nullptr;
	CFileNoticeBar *m_FileNotices = nullptr;
	QWidget *m_StartPage = nullptr;
	QLabel *m_StartTitle = nullptr;
	QLabel *m_StartPath = nullptr;
	QLabel *m_StartText = nullptr;
	QString m_StartMessage;
	QPushButton *m_StartOpen = nullptr;
	QWidget *m_StartRecent = nullptr;
	QVBoxLayout *m_StartRecentRows = nullptr;
	bool m_DriverFailed = false;
	CPanelFrame *m_TimelineFrame = nullptr;
	CPanelFrame *m_MultiSubFrame = nullptr;
	QSplitter *m_CentreBottom = nullptr;
	NLMTLUI::CTabbedPanel *m_BottomPanel = nullptr;
	CMessagesPanel *m_MessagesPanel = nullptr;
	NLQT::CCommandLogDisplayer *m_LogPanel = nullptr;
	/// The height of the panel of the tabs, with its bar, when it was last open; 0 for none yet.
	int m_BottomHeight = 0;
	/// The width of Multi/Sub-Object beside the samples when both were last shown; 0 for none yet.
	int m_MultiSubWidth = 0;
	CMaterialPanel *m_MaterialPanel = nullptr;
	std::unique_ptr<NLMTLUI::CSettingsRolloutStateStore> m_RolloutStates;
	CNodePage *m_NodePage = nullptr;
	NLMTLUI::CTabbedPanel *m_EditTabs = nullptr;
	QAction *m_PageActions[2] = { nullptr, nullptr };

	// actions
	QUndoGroup *m_UndoGroup = nullptr;
	QAction *m_OpenAction = nullptr;
	QAction *m_CloseSceneAction = nullptr;
	QAction *m_SaveAction = nullptr;
	QAction *m_RevertAction = nullptr;
	QAction *m_ExitAction = nullptr;
	QAction *m_UndoAction = nullptr;
	QAction *m_RedoAction = nullptr;
	QAction *m_AssignAction = nullptr;
	QAction *m_RemoveMaterialAction = nullptr;
	QAction *m_FrameAction = nullptr;
	QAction *m_FrameSelectionAction = nullptr;
	QAction *m_GridAction = nullptr;
	QAction *m_PlayAction = nullptr;
	QMenu *m_WhilePlayingMenu = nullptr;
	QList<QAction *> m_WhilePlayingActions;
	NLMTLUI::CSplitToolButton *m_PlayButton = nullptr;
	QAction *m_HighlightAction = nullptr;
	QAction *m_OutlineAction = nullptr;
	QAction *m_SurfaceActions[SurfaceModeCount] = { nullptr, nullptr, nullptr };
	QAction *m_TexturesActions[TextureModeCount] = { nullptr, nullptr, nullptr };
	QMenu *m_ShowMenu = nullptr;
	QAction *m_ShowActions[ShowCategoryCount] = {};
	QAction *m_ShowEverythingAction = nullptr;
	QAction *m_ShowExportedOnlyAction = nullptr;
	QToolButton *m_ShowButton = nullptr;
	QMenu *m_LodMenu = nullptr;
	QActionGroup *m_LodGroup = nullptr;
	QToolButton *m_LodButton = nullptr;
	QAction *m_LodFinestAction = nullptr;
	QAction *m_LodDistanceAction = nullptr;
	/// The entries of the levels from 2 (m_LodLevelActions[n - 2]) and the remark of a scene without levels
	std::vector<QAction *> m_LodLevelActions;
	QAction *m_LodRemarkAction = nullptr;
	uint m_LodLevels = 1;
	uint m_LodOfSelection = 0;
	std::vector<bool> m_LodCoarseSome, m_LodCoarseAll;
	void rebuildLodMenu();
	void updateLodButton();
	std::vector<uint> m_ShowCounts;
	QAction *m_WireframeKeyAction = nullptr;
	QAction *m_EdgedFacesKeyAction = nullptr;
	QToolButton *m_SurfaceButton = nullptr;
	QToolButton *m_TexturesButton = nullptr;
	/// The shaded mode F3 goes back to from the wireframe.
	TSurfaceMode m_LastShaded = SurfaceShaded;
	QAction *m_ViewUndoAction = nullptr;
	QAction *m_ViewRedoAction = nullptr;
	/// View > Navigation Cube, View > Axes, and View > Orientation: the home view, then the six straight views.
	QAction *m_NavCubeAction = nullptr;
	QAction *m_AxesAction = nullptr;
	QAction *m_Frame0Action = nullptr;
	QList<QAction *> m_OrientationActions;
	QAction *m_BackgroundAction = nullptr;
	CLightingController *m_Lighting = nullptr;
	QToolButton *m_LightingButton = nullptr;
	QMenu *m_LightingQuickMenu = nullptr;
	QAction *m_LightSetActions[LightSetCount] = { nullptr, nullptr, nullptr };
	CLightingPanel *m_LightingPanel = nullptr;
	NLMTLUI::CTabbedPanel *m_LeftTabs = nullptr;
	QMenu *m_LightingMenu = nullptr;
	QMenu *m_LightSetMenus[LightSetCount] = { nullptr, nullptr, nullptr };
	QActionGroup *m_PresetGroup = nullptr;
	QAction *m_ResetLightingAction = nullptr;
	QAction *m_LightingPanelAction = nullptr;
	QActionGroup *m_DriverGroup = nullptr;
	QActionGroup *m_ThemeGroup = nullptr;
	QAction *m_ResetLayoutAction = nullptr;
	QAction *m_AboutAction = nullptr;
	QMenu *m_RecentMenu = nullptr;
	QComboBox *m_TextureSet = nullptr;
	CPanoplySelector *m_Panoply = nullptr;

	// status bar
	QLabel *m_ErrorIcon = nullptr;
	NLMTLUI::CElidedLabel *m_ErrorLabel = nullptr;
	QLabel *m_LightmapStatus = nullptr;
	QToolButton *m_LoadMessages = nullptr;
	/// The message that waits, with its mark and buttons: what the status bar hides under a passing message.
	QWidget *m_MessageLine = nullptr;
	QAction *m_LightmapsAction = nullptr;
	QMenu *m_LightmapSettingsMenu = nullptr;
	QActionGroup *m_LightmapSettingsGroup = nullptr;
	QToolButton *m_DismissError = nullptr;
	QLabel *m_ErrorMore = nullptr;
	/// The messages that wait: what the line shows and the whole text (its tooltip), the newest last.
	struct SStandingMessage
	{
		QString Shown;
		QString Text;
		TProblemLevel Level;
		QString Topic;
	};
	QList<SStandingMessage> m_Messages;
	/// Ends the message whose time is limited, of the topic beside it.
	QTimer *m_MessageTimer = nullptr;
	QString m_TimedTopic;
	/// The index of the message shown: the newest of the most serious level; -1 without one.
	int topMessage() const;
	/// The status bar's part after a change of m_Messages.
	void showStandingMessage();

	CSessionController *m_Controller = nullptr;
	CSceneFileCommands *m_FileCommands = nullptr;
	QString m_DocumentPath;
	bool m_DocumentModified = false;
};

#endif // NL_MATERIAL_EDITOR_MAIN_WINDOW_H
