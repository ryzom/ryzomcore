/**
 * \file session_controller.h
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

#ifndef NL_MATERIAL_EDITOR_SESSION_CONTROLLER_H
#define NL_MATERIAL_EDITOR_SESSION_CONTROLLER_H

#include "ui/edit_interfaces.h"
#include "ui/material_rollouts.h"

#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QStringList>

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

class CDependencyWatcher;
class CEditorSettings;
class CLightmapPreview;
class CZoneLightPreview;
class CMainWindow;
class CMultiSubPanel;
class CPanoplyView;
class CSampleCache;
class CSceneBinding;
class QMimeData;
class QTimer;
class QUndoStack;

namespace NLMTLDOC {
struct SPanoplySettings;
}

namespace NLMTLUI {
class CTextureSelectDialog;
class CThumbnailCache;
}

/**
 * Where the files the window opens belong (CEditorApp): the project of a file is found from it, and the
 * session uses it before the file loads.
 */
class IProjectResolver
{
public:
	virtual ~IProjectResolver() { }
	/// Whether a file can be opened: false with the reason (no project above it, outside the project the
	/// command line states). Nothing changes.
	virtual bool checkFile(const QString &file, QString &reason) = 0;
	/// The session uses the project of the file (nothing when it is the one in use): called with no scene
	/// open, before the file loads. False with the reason.
	virtual bool useProjectOf(const QString &file, QString &error) = 0;
};

/**
 * Binds a session of models to the window, one scene at a time:
 * - a file is opened (File > Open, Open Recent, a drop, the command line, the endpoint) in place of
 *   the scene that is open, after the question about its unsaved edits; it loads in the background
 *   (the status bar shows the progress, a failure leaves no scene with the reason); the undo history is
 *   the scene's;
 * - the Scene panel, the Materials panel, the Multi/Sub-Object panel, the Material panel and the view
 *   follow the scene and its selection: nodes selected in the tree or picked in the view, the current
 *   material (the sub-material of a picked face);
 * - materials are assigned to the selected nodes (Assign to Selection, Remove Material, a material
 *   dropped on a node of the tree or on a surface of the view), one undo step each;
 * - Save and Revert act on the scene, disabled with the reason as tooltip when it cannot be saved;
 *   unsaved edits are marked in the title bar;
 * - a model file changed on disk shows a notice above the view (Reload, Overwrite), and so does a save that failed.
 */
class CSessionController : public QObject, public ITextureChooser
{
	Q_OBJECT

public:
	enum TCloseAnswer
	{
		CloseSaveAll,
		CloseDiscard,
		CloseCancel
	};
	/// Asks what to do with the unsaved edits of the scene before it closes or another file replaces it;
	/// the default is a message box.
	typedef std::function<TCloseAnswer(const QStringList &files)> TCloseQuestion;

	/// What to do with the unsaved edits of the scene when it closes or is replaced.
	enum TUnsavedEdits
	{
		/// The question (setCloseQuestion).
		UnsavedAsk,
		/// Dropped without a question (the endpoint's discard).
		UnsavedDiscard,
		/// Refused with the reason (the endpoint never leaves a dialog open).
		UnsavedRefuse
	};

	enum TSceneState
	{
		SceneNone,
		SceneLoading,
		SceneOpen,
		/// The file did not open (or did not load again): no scene, sceneDetail() says why.
		SceneFailed
	};

	CSessionController(CMainWindow *window, IDocumentSession *session, CEditorSettings *settings, QObject *parent = nullptr);
	~CSessionController() override;

	IDocumentSession *session() const { return m_Session; }
	/// The project step of opening a file (not owned); none opens files where they are (the tests).
	void setProjectResolver(IProjectResolver *resolver) { m_Projects = resolver; }
	IProjectResolver *projectResolver() const { return m_Projects; }

	// --- the scene
	/// The file of the scene: open, loading or failed; empty for none.
	const QString &scenePath() const { return m_ScenePath; }
	TSceneState sceneState() const { return m_SceneState; }
	/// What the load does now, or why the file did not open.
	const QString &sceneDetail() const { return m_SceneDetail; }
	/// Opens a file in place of the scene: refused, with the reason and the scene kept, for a file that is
	/// no model or has no project; the unsaved edits of the scene as unsaved says (a cancelled question is
	/// false with an empty error). The file then loads in the background (sceneChanged tells each stage).
	/// The scene asked for again stays as it is. The file goes into File > Open Recent unless recent says not (an opening
	/// that is not the user's own).
	enum TRecentFiles
	{
		RecentFilesAdd,
		RecentFilesKeep
	};
	bool openScene(const QString &path, TUnsavedEdits unsaved = UnsavedAsk, QString *error = nullptr, TRecentFiles recent = RecentFilesAdd);
	/// Closes the scene (also one that loads); false when the edits are kept (a cancelled question, an
	/// edit refused, a save that failed), with the reason.
	bool closeScene(TUnsavedEdits unsaved = UnsavedAsk, QString *error = nullptr);
	/// The model shown; null while none is (or while the scene loads).
	IEditorDocument *activeDocument() const { return m_Active; }
	/// The node tree of the shown model; null without one.
	IEditorScene *activeScene() const { return m_Active ? m_Active->scene() : nullptr; }
	CSceneBinding *scene() const { return m_Scene; }
	/// The watch of the files the view reads besides the model (ui/dependency_watcher.h).
	CDependencyWatcher *dependencies() const { return m_Dependencies; }
	/// The lightmap preview of the view (the Lightmaps switch of the lighting).
	CLightmapPreview *lightmaps() const { return m_Lightmaps; }
	/// The panoply colors of the view (the Panoply drop-down of the toolbar), kept by the settings.
	CPanoplyView *panoply() const { return m_Panoply; }
	/// The panoply settings of the project in use (CEditorApp: those of the session's project); without a source the
	/// view has none.
	typedef std::function<std::shared_ptr<const NLMTLDOC::SPanoplySettings>()> TPanoplySource;
	void setPanoplySource(const TPanoplySource &source);
	/// The panoply colors as the drop-down chooses them (on or off, a color per mask), kept by the settings.
	void choosePanoply(bool enabled, const std::map<std::string, std::string> &colors);
	/// The lightmap preview of the landscape zones (the zone lighter).
	CZoneLightPreview *zoneLighting() const { return m_ZoneLighting; }
	CSampleCache *samples() const { return m_Samples; }
	CMultiSubPanel *multiSubPanel() const { return m_MultiSub; }

	// --- materials
	/// The material of the Material panel (top level or a sub-material); 0 when none.
	TMaterialId editedMaterial() const { return m_Edited; }
	/// The material selected in the Materials panel (a Multi/Sub-Object, or a slot of its own); 0 when none.
	TMaterialId selectedMaterial() const { return m_Selected; }
	/// Selects a material of the shown model in the Materials panel (every place it is listed): the
	/// Material panel shows it (a Multi/Sub-Object its first slot), the Scene panel marks the nodes that
	/// use it, the selection of nodes stays. False for an unknown id.
	bool selectMaterial(TMaterialId id);
	/// The first material of this name (top level first, then the sub-materials, then the others); 0 when
	/// none.
	TMaterialId findMaterial(const QString &name) const;

	// --- nodes
	/// Selects nodes (the view flashes them, the current material follows), as the Scene panel does.
	void selectNodes(const std::vector<quint32> &nodes, TMaterialId material = 0);
	/// What a left click in the view does to the selection, from the keys held: as the navigation listener reserves the
	/// modified left button for selection (Ctrl+Left adds, Alt+Left subtracts) and as the Scene panel takes Ctrl (a node in or
	/// out) and Shift (the selection extended).
	enum TPick
	{
		/// No key: the node alone (nothing clears the selection).
		PickReplace,
		/// Ctrl: the node in, or out when it is selected.
		PickToggle,
		/// Shift: the node added.
		PickAdd,
		/// Alt: the node taken away.
		PickRemove
	};
	/// The pick of the keys held: Alt before Ctrl before Shift; Meta (the Control key of macOS) picks nothing of its own.
	static TPick pickOf(Qt::KeyboardModifiers modifiers);
	/// A click in the view at a pixel (device pixels): the node and the sub-material of the face, as pick says; empty space
	/// clears the selection without a key and keeps it with one.
	void clickView(const QPoint &pixel, TPick pick = PickReplace);
	/// A press of the left button in the view (CViewportWidget::setPressHandler): on a node it selects it as a click does,
	/// with modifiers it is a click wherever it is; false for empty space without modifiers (the view pans, or the release
	/// of a click clears the selection).
	bool pressView(const QPoint &pixel, Qt::KeyboardModifiers modifiers);
	/// Frames the selected nodes in the view (View > Frame Selection); false with the reason.
	bool frameSelection(QString *error = nullptr);
	/// Shows or hides nodes in the view (the editor's own state, never saved).
	void setNodesShown(const std::vector<quint32> &nodes, bool shown);
	bool isNodeShown(quint32 node) const;

	// --- assignment
	/// The material Assign to Selection gives: the one selected in the Materials panel, else the current one.
	TMaterialId assignableMaterial() const;
	/// Whether the selected nodes take the material (0: none, Remove Material); false with the reason
	/// (the answers are kept while the selection, the material and the assignments stay).
	bool canAssignToSelection(TMaterialId material, QString &reason) const;
	bool assignToSelection(TMaterialId material, QString *error = nullptr);
	/// A material dropped on a node (a primitive of it; -1: the node).
	bool assignTo(quint32 node, int primitive, TMaterialId material, QString *error = nullptr);
	/// The material a drag carries (CMaterialsPanel's mime data); 0 for another drag.
	TMaterialId draggedMaterial(const QMimeData *data) const;

	// --- files
	bool saveActive(QString &error);
	/// What a revert of the scene did.
	enum TRevertResult
	{
		/// The scene loads again (in the background; contentReplaced or the failure of the load follows).
		RevertLoading,
		/// The question about the unsaved edits was answered Cancel: nothing happened.
		RevertCancelled,
		/// Refused or failed, with the reason (unsaved edits with UnsavedRefuse among them).
		RevertFailed
	};
	/// Loads the scene again from disk. Unsaved edits: asked (UnsavedAsk, the window), dropped (UnsavedDiscard)
	/// or refused (UnsavedRefuse); the endpoint never asks.
	TRevertResult revertActive(TUnsavedEdits unsaved, QString &error);
	/// Shows the scene at frame 0, or at the frame its file was saved at again (View > Show Frame 0): it is loaded again
	/// in the background, as Revert loads it; refused with the reason (IEditorDocument::setShowFrame0)
	bool showFrame0Active(bool on, QString &error);
	bool overwriteActive(QString &error);
	/// Where the shown model keeps its NeL data, as its selector in the Material panel chooses: one undo
	/// step of the model, and the default of the next glTF that holds none (the settings).
	/// Who chose the place: the user in the panel (it becomes the default of the next glTF that holds none, and the
	/// step of the choice carries it through undo and redo), or the endpoint (the document only).
	enum TStorageChoice
	{
		StorageChosenByUser,
		StorageChosenByEndpoint
	};
	bool chooseStorage(bool inFile, TStorageChoice by, QString &error);
	/// The scene's file when it has unsaved edits.
	QStringList dirtyFiles() const;

	void setCloseQuestion(const TCloseQuestion &question) { m_CloseQuestion = question; }
	/// Whether a save of a file waits now, with the reason (a job reads the file where it is): File > Save, the save of the
	/// question on closing and Overwrite refuse with it, and Save is disabled with it as its tooltip. Set by the window's
	/// file commands (CSceneFileCommands), which call refreshSaveState when it changes.
	typedef std::function<bool(const QString &path, QString &reason)> TSaveHold;
	void setSaveHold(const TSaveHold &hold) { m_SaveHold = hold; }
	bool saveHeld(const QString &path, QString &reason) const { return m_SaveHold && m_SaveHold(path, reason); }
	void refreshSaveState() { updateActions(); }
	/// Asked before Revert or Reload drops the unsaved edits of a model (the file name, the number of
	/// steps since the last save): true drops them. A message box by default; the tests answer.
	typedef std::function<bool(const QString &file, int steps)> TRevertQuestion;
	void setRevertQuestion(const TRevertQuestion &question) { m_RevertQuestion = question; }
	/// The window is closing: true when it may (nothing unsaved, saved, or discarded).
	bool confirmClose();

	/// The texture dialog of the Material panel; this controller by default (the Select Texture
	/// dialog), a fixed answer in the tests. Not owned.
	void setTextureChooser(ITextureChooser *chooser);
	/// The folder of the thumbnail cache of the Select Texture dialog; null (the default) is the
	/// per-user NeL application directory's 'cache/thumbnails/' (the tests give a scratch folder).
	void setThumbnailFolder(const QString &folder);
	/// The thumbnails are the project's: the cache is made again for another project.
	void forgetThumbnails();
	/// Called with the Select Texture dialog once it runs (the tests drive the real dialog from there).
	void setTextureDialogObserver(const std::function<void(NLMTLUI::CTextureSelectDialog &)> &observer) { m_DialogObserver = observer; }

	// ITextureChooser: the Select Texture dialog with the folders of the session
	bool chooseTexture(QWidget *parent, const QString &title, const QString &currentFile, QString &chosen) override;
	void showInFolder(const QString &file) override;

signals:
	/// The scene's file, its state or its detail changed.
	void sceneChanged();
	/// Files the view reads besides the model changed on disk and were taken (onDependenciesChanged): every file that changed,
	/// those that are gone, and of the changed ones those that do not load (a particle system: the view keeps what it read last of
	/// it), each with why.
	void dependenciesTaken(const QStringList &changed, const QStringList &vanished, const QStringList &notLoaded, const QStringList &reasons);

private:
	void setSceneState(TSceneState state, const QString &detail);
	void onLoadStarted(const QString &path);
	void onLoadProgress(const QString &path, const QString &message);
	void onLoadFinished(const QString &path);
	void onLoadFailed(const QString &path, const QString &reason);
	/// The messages of a load of the scene: into the log at their levels, and into the Messages tab in place of those
	/// of the load before.
	void showLoadMessages(const QString &path, const QVector<SLoadMessage> &messages);
	/// A line of the Messages tab about a node or a material: it is selected.
	void onMessageChosen(const SLoadMessage &message);
	void onDocumentClosed(const QString &path);
	void adopt(IEditorDocument *document);
	void activate(IEditorDocument *document);
	void onGridSelected(TMaterialId id);
	void onSubMaterialSelected(TMaterialId id, int slot);
	void setEdited(TMaterialId id);
	void onTreeSelected(const std::vector<quint32> &nodes);
	void onSceneSelectionChanged();
	void onCurrentMaterialChanged(TMaterialId id);
	void onAssignmentChanged();
	void onViewClicked(const QPoint &pixel, Qt::KeyboardModifiers modifiers);
	/// What a pick of the view does to the selection (clickView, pressView).
	void applyPick(bool hit, quint32 view, TMaterialId material, TPick pick);
	/// The view's nodes of the selected nodes (a LOD with the shape of its node).
	QVector<quint32> selectedViewNodes() const;
	/// The levels of the selected LOD nodes in the shapes they are a slot of (IEditorScene::nodeLodSlots), in the order of the selection.
	std::vector<std::pair<quint32, uint>> selectedLodSlots() const;
	void updateDirty(IEditorDocument *document);
	void updateActions();
	/// The tooltip of Play: what it moves, or why it moves nothing
	QString playToolTip() const;
	/// The number of nodes of the active scene in each category of the view filter, given to the window.
	void updateShowCounts();
	/// After a change of the scene that can move a node to another category of the view filter (an edit of a property, a
	/// shape built again): the numbers of the Show menu, and which nodes of the Scene panel draw.
	void updateShownNodes();
	/// Assign to Selection and Remove Material, enabled per the document's answers.
	void updateAssignActions();
	void forgetAssignChecks();
	/// The notice above the view about the file on disk: changed, writable again, or to be loaded again.
	void updateDiskNotice();
	/// The notice that the file a save writes is read-only on disk (IEditorDocument::readOnlyFile): information, a warning while
	/// there are edits that cannot be saved. It gives way to the notice of a save that failed for it.
	void updateReadOnlyNotice();
	/// The notice that the texture folders are not known, while a texture of the scene is not found
	/// (IEditorDocument::textureFolderNotice).
	void updateTextureFolderNotice();
	/// After the textures of the scene shown were looked up again: its messages, the notice, the files the view reads.
	void texturesLookedUp(IEditorDocument *document);
	void clearSaveNotice();
	/// A save as File > Save: one that fails is said above the view, with Save Again.
	void saveOrSay();
	/// The NeL data selector of the Material panel, for the shown model.
	void updateStorage();
	/// The information line of the LightMap materials follows the Lightmaps switch.
	void updateViewLightmaps();
	/// The line of the Lighting panel: the state of the shapes' lightmaps and of the landscape's lumels.
	void updateLightmapStatus();
	/// The status bar's one line after a load: said ("a.max open"), with the errors and warnings counted and the first of them.
	void sayLoaded(IEditorDocument *document, const QString &said);
	/// Takes away what the status bar says of the scene: another one opens, or it was closed.
	void forgetSceneMessages();
	/// And after a save: said ("a.max saved") with what became of the files, or with what needs attention, which waits.
	void saySaved(IEditorDocument *document, const QString &said);
	/// Before a save: the view as the source of the thumbnail when it shows the document, none otherwise.
	void prepareThumbnail(IEditorDocument *document);
	/// After a save: a thumbnail kept as it was is said once in the Messages of the scene (as information) and in the log.
	void reportThumbnail(IEditorDocument *document);
	void onWindowActivated();
	void onDriverReady();
	/// The textures of the shown scene and the panoply settings of its project to the panoply colors.
	void updatePanoplyScene();
	void keepPanoplyChoice();
	bool saveDocument(IEditorDocument *document, QString &error);
	/// What the question about the unsaved edits of the scene answers (or the endpoint's choice).
	bool settleUnsavedEdits(TUnsavedEdits unsaved, QString *error);
	bool sameFile(const QString &a, const QString &b) const;
	// a drag over the view
	bool viewDropAt(const QPoint &pixel, const QMimeData *data, bool drop);
	void endViewDrag();

	CMainWindow *m_Window;
	IDocumentSession *m_Session;
	CEditorSettings *m_Settings;
	IProjectResolver *m_Projects = nullptr;
	CSampleCache *m_Samples;
	CMultiSubPanel *m_MultiSub;
	CSceneBinding *m_Scene;
	CLightmapPreview *m_Lightmaps;
	CPanoplyView *m_Panoply;
	TPanoplySource m_PanoplySource;
	/// The materials are built in bursts: the panoply takes the textures once per turn of the event loop.
	QTimer *m_PanoplyTimer;
	CZoneLightPreview *m_ZoneLighting;
	QPointer<IEditorDocument> m_Active;
	/// The files the view reads besides the model, watched on disk (IEditorDocument::viewDependencies), the watch taken again
	/// once per turn of the event loop after what the view reads changed; and what each file is to the model.
	CDependencyWatcher *m_Dependencies;
	QTimer *m_DependencyTimer;
	QMap<QString, QStringList> m_DependencyUses;
	/// The files of the watch that are particle systems to the model (IEditorDocument::SDependencies::ParticleSystems, and those
	/// of them that went until they are back), by CDependencyWatcher::keyOf: never read as textures.
	QSet<QString> m_DependencyParticleSystems;
	/// The files that went from disk, watched until they come back (the path rules find no file of a texture that is gone, so
	/// that it is no longer among the files the view reads), for the model they were read for; and which of them were particle
	/// systems to it (by CDependencyWatcher::keyOf).
	QMap<QString, QStringList> m_VanishedDependencies;
	QSet<QString> m_VanishedParticleSystems;
	QPointer<IEditorDocument> m_DependencyDocument;
	void updateDependencies();
	/// Files the view reads changed on disk: the model, the view, the panels and the Messages tab take them again, and the log
	/// and the status bar say it.
	void onDependenciesChanged(const QStringList &changed, const QStringList &vanished);

	QString m_ScenePath;
	/// The end of the last calculation of lightmaps the status bar said; the Lightmaps switch as it was then, and whether it was
	/// switched on since (a scene without lightmaps answers it once).
	QString m_LightmapsSaid;
	bool m_LightmapsOn = false;
	bool m_LightmapsSwitched = false;
	TSceneState m_SceneState = SceneNone;
	QString m_SceneDetail;

	/// A choice of the storage place the user made: the step (its place in the stack once done, and the serial of its
	/// command, which tells it from a step that took its place after an undo) and the default before and after it.
	struct SStorageChoice
	{
		QPointer<QUndoStack> Stack;
		int Index = 0;
		quint64 Serial = 0;
		bool Before = false;
		bool After = false;
	};
	std::vector<SStorageChoice> m_StorageChoices;
	void rememberStorage(bool inFile);
	void followStorageChoices(QUndoStack *stack);

	TMaterialId m_Edited = 0;
	TMaterialId m_Selected = 0;
	/// The window follows a change it made itself (no echo back to the document).
	bool m_Selecting = false;
	bool m_FollowingSelection = false;
	/// The selection of nodes comes from the tree (it is not set into the tree again).
	bool m_SelectingInTree = false;

	/// The answers of the document for the selection, kept until it, the material or an assignment
	/// changes.
	struct SAssignCheck
	{
		bool Known = false;
		TMaterialId Material = 0;
		bool Allowed = false;
		QString Reason;
	};
	mutable SAssignCheck m_AssignCheck;
	mutable SAssignCheck m_RemoveCheck;

	// the drag of a material over the view: the node under the cursor, highlighted
	quint32 m_DropViewNode = 0;
	std::vector<quint32> m_DropPick;
	uint m_DropPickWidth = 0;
	uint m_DropPickHeight = 0;
	struct SPickPlace
	{
		quint32 ViewNode = 0;
		uint Index = 0;
	};
	std::vector<SPickPlace> m_DropPlaces;

	ITextureChooser *m_Chooser;
	TCloseQuestion m_CloseQuestion;
	TSaveHold m_SaveHold;
	TRevertQuestion m_RevertQuestion;
	std::unique_ptr<NLMTLUI::CThumbnailCache> m_Thumbnails;
	QString m_ThumbnailFolder;
	std::function<void(NLMTLUI::CTextureSelectDialog &)> m_DialogObserver;
};

#endif // NL_MATERIAL_EDITOR_SESSION_CONTROLLER_H
