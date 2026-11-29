/**
 * \file session_controller.h
 * \brief The open models in the window: opening a model selected in Models, the undo stack of the
 * shown one, the dirty marks, saving and reverting, the question on closing, a file changed on disk,
 * and the panels and the view bound to the shown model.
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
#include <QString>
#include <QStringList>

#include <functional>
#include <memory>

class CEditorSettings;
class CLightmapPreview;
class CMainWindow;
class CMaterialGridModel;
class CMultiSubPanel;
class CSampleCache;
class CSceneBinding;

namespace NLMTLUI {
class CTextureSelectDialog;
class CThumbnailCache;
}

/**
 * Binds a session of open models to the window:
 * - a model selected in Models is opened (in the background; the Models mark and the status bar
 *   show the progress and a failure) and shown when it is ready; the models opened before stay open
 *   with their undo stacks, the group's active stack is the shown model's;
 * - the Materials grid, the Multi/Sub-Object panel, the Material panel and the view follow the
 *   shown model and the selected material; a click in the view selects the material under it;
 * - Save, Save All and Revert act on the models, disabled with the reason as tooltip when the
 *   model cannot be saved; dirty models are marked in Models and in the title bar;
 * - closing the window with unsaved models asks once (Save All, Discard, Cancel);
 * - a model file changed on disk shows a bar at the top of the Material panel (Reload, Overwrite).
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
	/// Asks what to do with the unsaved models on closing; the default is a message box.
	typedef std::function<TCloseAnswer(const QStringList &files)> TCloseQuestion;

	CSessionController(CMainWindow *window, IDocumentSession *session, CEditorSettings *settings, QObject *parent = nullptr);
	~CSessionController() override;

	IDocumentSession *session() const { return m_Session; }
	/// The model shown; null while none is (or while the selected one loads).
	IEditorDocument *activeDocument() const { return m_Active; }
	CSceneBinding *scene() const { return m_Scene; }
	/// The lightmap preview of the view (the Lightmaps switch of the lighting).
	CLightmapPreview *lightmaps() const { return m_Lightmaps; }
	CSampleCache *samples() const { return m_Samples; }
	CMaterialGridModel *gridModel() const { return m_Grid; }
	CMultiSubPanel *multiSubPanel() const { return m_MultiSub; }

	/// The material of the Material panel (top level or a sub-material); 0 when none.
	TMaterialId editedMaterial() const { return m_Edited; }
	/// Selects a material of the shown model: a sub-material selects its Multi/Sub-Object in the
	/// grid and its slot. False for an unknown id.
	bool selectMaterial(TMaterialId id);
	/// The first material of this name (top level first, then the sub-materials); 0 when none.
	TMaterialId findMaterial(const QString &name) const;

	bool saveActive(QString &error);
	bool saveAll(QString &error);
	bool revertActive(QString &error);
	bool overwriteActive(QString &error);
	/// Where the shown model keeps its NeL data, as its selector in the Material panel chooses: one undo
	/// step of the model, and the default of the next glTF that holds none (the settings).
	bool chooseStorage(bool inFile, QString &error);
	/// The unsaved models.
	QStringList dirtyFiles() const;

	void setCloseQuestion(const TCloseQuestion &question) { m_CloseQuestion = question; }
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
	/// Called with the Select Texture dialog once it runs (the tests drive the real dialog from there).
	void setTextureDialogObserver(const std::function<void(NLMTLUI::CTextureSelectDialog &)> &observer) { m_DialogObserver = observer; }

	// ITextureChooser: the Select Texture dialog with the folders of the session
	bool chooseTexture(QWidget *parent, const QString &title, const QString &currentFile, QString &chosen) override;
	void showInFolder(const QString &file) override;

private:
	void onModelActivated(const QString &path);
	void onLoadStarted(const QString &path);
	void onLoadProgress(const QString &path, const QString &message);
	void onLoadFinished(const QString &path);
	void onLoadFailed(const QString &path, const QString &reason);
	void adopt(IEditorDocument *document);
	void activate(IEditorDocument *document);
	void onGridSelected(TMaterialId id);
	void onSubMaterialSelected(TMaterialId id, int slot);
	void setEdited(TMaterialId id);
	void onViewClicked(const QPoint &pixel);
	void updateDirty(IEditorDocument *document);
	void updateActions();
	void updateDiskBar();
	/// The NeL data selector of the Material panel, for the shown model.
	void updateStorage();
	/// What the last save of a document said besides its result (IEditorDocument::saveNotes), in the
	/// status line; the Material panel follows saveNotesChanged.
	void showSaveNotes(IEditorDocument *document);
	void onWindowActivated();
	void onDriverReady();
	bool saveDocument(IEditorDocument *document, QString &error);

	CMainWindow *m_Window;
	IDocumentSession *m_Session;
	CEditorSettings *m_Settings;
	CSampleCache *m_Samples;
	CMaterialGridModel *m_Grid;
	CMultiSubPanel *m_MultiSub;
	CSceneBinding *m_Scene;
	CLightmapPreview *m_Lightmaps;
	QPointer<IEditorDocument> m_Active;
	QString m_Wanted;
	TMaterialId m_Edited = 0;
	bool m_Selecting = false;
	ITextureChooser *m_Chooser;
	TCloseQuestion m_CloseQuestion;
	TRevertQuestion m_RevertQuestion;
	std::unique_ptr<NLMTLUI::CThumbnailCache> m_Thumbnails;
	QString m_ThumbnailFolder;
	std::function<void(NLMTLUI::CTextureSelectDialog &)> m_DialogObserver;
};

#endif // NL_MATERIAL_EDITOR_SESSION_CONTROLLER_H
