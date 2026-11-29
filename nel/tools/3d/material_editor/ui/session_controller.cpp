/**
 * \file session_controller.cpp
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

// before the NeL headers, which bring the X11 ones on Linux
#include <QAction>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QListView>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QTimer>
#include <QUndoGroup>
#include <QUndoStack>
#include <QUrl>

#include "ui/session_controller.h"
#include "editor_settings.h"
#include "ui/main_window.h"
#include "ui/material_list_model.h"
#include "ui/material_panel.h"
#include "ui/materials_panel.h"
#include "ui/model_list_model.h"
#include "ui/multi_sub_panel.h"
#include "ui/sample_cache.h"
#include "ui/lighting_controller.h"
#include "viewport/lightmap_preview.h"
#include "viewport/scene_binding.h"
#include "viewport/viewport_widget.h"
#include "widgets/texture_select_dialog.h"
#include "widgets/thumbnail_cache.h"

#include <nel/misc/path.h>

#include <nel/3d/material.h>

namespace {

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

private:
	CEditorSettings *m_Settings;
};

QString fileNameOf(const QString &path)
{
	return QFileInfo(path).fileName();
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
	m_Grid = new CMaterialGridModel(m_Samples, this);
	m_MultiSub = new CMultiSubPanel(m_Samples);
	m_Window->setMultiSubContent(m_MultiSub);
	m_Window->setMultiSubVisible(false);
	m_Scene = new CSceneBinding(&m_Window->viewport()->core(), this);
	m_Scene->setHighlightEnabled(m_Settings->highlightSelection());
	// the lightmaps of the shown model, as the Lightmaps switch of the lighting asks
	m_Lightmaps = new CLightmapPreview(m_Window->lighting(), m_Scene, &m_Window->viewport()->core(), this);
	m_Window->lighting()->setLightmapPreview(m_Lightmaps);
	connect(m_Scene, &CSceneBinding::documentShown, m_Lightmaps, &CLightmapPreview::setDocument);
	connect(m_Lightmaps, &CLightmapPreview::changed, this, [this]() { m_Window->setLightmapStatus(m_Lightmaps->enabled() ? m_Lightmaps->status().Text : QString()); });
	m_Window->materialPanel()->rollouts()->setTextureChooser(this);
	m_Window->materialsPanel()->setModel(m_Grid);
	m_Grid->setPixelRatio(m_Window->devicePixelRatioF());

	// samples are drawn with the view's driver, once it exists
	CViewportWidget *viewport = m_Window->viewport();
	if (viewport->isReady())
		onDriverReady();
	connect(viewport, &CViewportWidget::driverReady, this, &CSessionController::onDriverReady);
	connect(viewport, &CViewportWidget::frameStarted, m_Scene, &CSceneBinding::beforeFrame);
	// the samples are drawn at the display scale of the window, which can change while it runs
	connect(viewport, &CViewportWidget::pixelRatioChanged, this, [this](qreal ratio) { m_Grid->setPixelRatio(ratio); });
	connect(viewport, &CViewportWidget::clicked, this, &CSessionController::onViewClicked);

	connect(m_Session, &IDocumentSession::loadStarted, this, &CSessionController::onLoadStarted);
	connect(m_Session, &IDocumentSession::loadProgress, this, &CSessionController::onLoadProgress);
	connect(m_Session, &IDocumentSession::loadFinished, this, &CSessionController::onLoadFinished);
	connect(m_Session, &IDocumentSession::loadFailed, this, &CSessionController::onLoadFailed);
	connect(m_Session, &IDocumentSession::documentClosed, this, [this](const QString &path) {
		// a closed model has no edits left to mark; the panels let go of the shown one
		m_Window->setModelState(path, ModelClean, QString());
		if (!m_Active)
			activate(nullptr);
		updateActions();
	});

	connect(m_Window, &CMainWindow::modelActivated, this, &CSessionController::onModelActivated);
	connect(m_Window, &CMainWindow::materialSelected, this, [this](quint64 id) { onGridSelected(id); });
	connect(m_Window->materialsPanel(), &CMaterialsPanel::selectionCleared, this, [this]() {
		if (!m_Selecting)
			onGridSelected(0);
	});
	connect(m_MultiSub, &CMultiSubPanel::subMaterialSelected, this, &CSessionController::onSubMaterialSelected);
	connect(m_Window, &CMainWindow::saveRequested, this, [this]() {
		QString error;
		if (!saveActive(error) && !error.isEmpty())
			m_Window->showError(error);
	});
	connect(m_Window, &CMainWindow::saveAllRequested, this, [this]() {
		QString error;
		if (!saveAll(error) && !error.isEmpty())
			m_Window->showError(error);
	});
	connect(m_Window, &CMainWindow::revertRequested, this, [this]() {
		QString error;
		if (!revertActive(error) && !error.isEmpty())
			m_Window->showError(error);
	});
	connect(m_Window, &CMainWindow::windowActivated, this, &CSessionController::onWindowActivated);
	connect(m_Window->materialPanel(), &CMaterialPanel::reloadRequested, this, [this]() {
		QString error;
		if (!revertActive(error) && !error.isEmpty())
			m_Window->showError(error);
	});
	connect(m_Window->materialPanel(), &CMaterialPanel::overwriteRequested, this, [this]() {
		QString error;
		if (!overwriteActive(error) && !error.isEmpty())
			m_Window->showError(error);
	});
	connect(m_Window->materialPanel()->rollouts(), &CMaterialRollouts::hint, this, [this](const QString &text) { m_Window->showHint(text, 8000); });
	// where a model keeps its NeL data: the choice is one undo step of the model, and the default of the
	// next glTF that holds none
	m_Session->setPreferredStorage(m_Settings->nelDataInFile());
	connect(m_Window->materialPanel(), &CMaterialPanel::storageRequested, this, [this](bool inFile) {
		QString error;
		if (!chooseStorage(inFile, error) && !error.isEmpty())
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
	connect(m_Scene, &CSceneBinding::animationAvailable, this, [this](bool available) {
		QAction *play = m_Window->playAction();
		if (!available && play->isChecked())
			play->setChecked(false);
		play->setEnabled(available);
		play->setToolTip(available ? QString("Play the texture animations of the model") : QString("The model has no animation to play"));
	});

	updateActions();
}

CSessionController::~CSessionController()
{
	// no calculation runs while the view goes
	m_Lightmaps->shutdown();
	m_Window->lighting()->setLightmapPreview(nullptr);
	m_Window->setLightmapStatus(QString());
	m_Window->materialPanel()->setTarget(nullptr);
	m_Window->materialPanel()->rollouts()->setTextureChooser(nullptr);
	m_Scene->setDocument(nullptr);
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
			error = "No model is shown.";
			return false;
		}
		NL3D::CMaterial material;
		if (!m_Active->materials()->previewMaterial(id, material, error))
			return false;
		image = viewport->samples().renderImage(material, size, error);
		return !image.isNull();
	});
	m_Scene->refreshMaterials();
}

// ---------------------------------------------------------------------------------------------
// Opening

void CSessionController::onModelActivated(const QString &path)
{
	const bool again = QDir::cleanPath(path).compare(QDir::cleanPath(m_Wanted), Qt::CaseInsensitive) == 0;
	m_Wanted = path;
	if (IEditorDocument *document = m_Session->document(path))
	{
		// the shown model asked for again keeps its selection
		if (document != m_Active)
			activate(document);
		return;
	}
	// asked for again while it opens
	if (again && m_Session->isLoading(path))
		return;
	activate(nullptr);
	m_Session->open(path);
}

void CSessionController::onLoadStarted(const QString &path)
{
	m_Window->setModelState(path, ModelLoading, "Opening");
	m_Window->showHint(QString("Opening %1...").arg(fileNameOf(path)));
}

void CSessionController::onLoadProgress(const QString &path, const QString &message)
{
	m_Window->setModelState(path, ModelLoading, message);
	m_Window->showHint(QString("%1: %2").arg(fileNameOf(path), message));
	updateActions();
}

void CSessionController::onLoadFinished(const QString &path)
{
	IEditorDocument *document = m_Session->document(path);
	if (!document)
	{
		onLoadFailed(path, "The session reported the model open, but has no document for it.");
		return;
	}
	adopt(document);
	updateDirty(document);
	// what is wrong with the model as a whole, in one line (no dialog per texture)
	const QString summary = document->loadSummary();
	m_Window->showHint(QString("%1 open").arg(fileNameOf(path)), 5000);
	if (!summary.isEmpty())
		m_Window->showError(summary);
	if (QDir::cleanPath(path).compare(QDir::cleanPath(m_Wanted), Qt::CaseInsensitive) == 0)
		activate(document);
}

void CSessionController::onLoadFailed(const QString &path, const QString &reason)
{
	m_Window->setModelState(path, ModelFailed, reason);
	m_Window->showError(QString("%1 cannot be opened: %2").arg(fileNameOf(path), reason));
	// the shown model whose revert failed: shown no more, as a model that failed to open
	if (m_Active && QDir::cleanPath(m_Active->path()).compare(QDir::cleanPath(path), Qt::CaseInsensitive) == 0)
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
	connect(stack, &QUndoStack::indexChanged, this, [this, guarded]() {
		if (guarded && guarded == m_Active)
			updateActions();
	});
	connect(document, &IEditorDocument::diskStateChanged, this, [this, guarded]() {
		if (guarded && guarded == m_Active)
			updateDiskBar();
		updateActions();
	});
	connect(document, &IEditorDocument::contentReplaced, this, [this, guarded]() {
		if (!guarded)
			return;
		// a revert or a reload is done: the model's mark, and the panels on its new content
		updateDirty(guarded);
		m_Window->showHint(QString("%1 loaded again from disk").arg(fileNameOf(guarded->path())), 5000);
		if (guarded == m_Active)
			activate(guarded);
	});
	connect(document, &IEditorDocument::storageChanged, this, [this, guarded]() {
		if (guarded && guarded == m_Active)
			updateStorage();
	});
	// what a save said, whoever saved (Save, Save All, the control endpoint), and its end at a revert
	connect(document, &IEditorDocument::saveNotesChanged, this, [this, guarded]() {
		if (guarded && guarded == m_Active)
			m_Window->materialPanel()->setSaveNotes(guarded->saveNotes());
	});
	connect(document, &QObject::destroyed, this, [this]() { updateActions(); });
}

void CSessionController::activate(IEditorDocument *document)
{
	m_Active = document;
	m_Edited = 0;
	m_Samples->clear();
	m_Window->materialPanel()->setTarget(nullptr);
	m_MultiSub->setMaterial(nullptr, 0);
	m_Window->setMultiSubVisible(false);
	m_Selecting = true;
	m_Grid->setList(document ? document->materials() : nullptr);
	m_Selecting = false;
	m_Scene->setDocument(document);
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
	m_Window->materialPanel()->setSaveNotes(document ? document->saveNotes() : QStringList());
	updateStorage();
	updateDiskBar();
	updateActions();
}

void CSessionController::updateStorage()
{
	m_Window->materialPanel()->setStorage(m_Active ? m_Active->storageState() : IEditorDocument::SStorageState());
}

// ---------------------------------------------------------------------------------------------
// Selection

void CSessionController::onGridSelected(TMaterialId id)
{
	if (m_Selecting)
		return;
	IMaterialList *list = m_Active ? m_Active->materials() : nullptr;
	SMaterialEntry entry;
	if (!list || id == 0 || !list->entry(id, entry))
	{
		m_MultiSub->setMaterial(nullptr, 0);
		m_Window->setMultiSubVisible(false);
		setEdited(0);
		return;
	}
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
	if (entry.Parent != 0)
	{
		// the Multi/Sub-Object in the grid, then its slot
		if (!m_Window->materialsPanel()->selectMaterial(entry.Parent))
			return false;
		if (m_MultiSub->material() != entry.Parent)
			onGridSelected(entry.Parent);
		m_MultiSub->setSelectedSlot(entry.ParentSlot);
		setEdited(id);
		return true;
	}
	if (!m_Window->materialsPanel()->selectMaterial(id))
		return false;
	if (m_Edited != id && entry.Kind != SMaterialEntry::KindMultiSub)
		onGridSelected(id);
	return true;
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
	return 0;
}

void CSessionController::onViewClicked(const QPoint &pixel)
{
	const TMaterialId id = m_Scene->pick(pixel.x(), pixel.y());
	if (id == 0)
		return;
	selectMaterial(id);
	SMaterialEntry entry;
	if (m_Active && m_Active->materials()->entry(id, entry))
		m_Window->showHint(QString("%1 (%2)").arg(entry.Name, SMaterialEntry::kindName(entry.Kind)), 4000);
}

// ---------------------------------------------------------------------------------------------
// Saving

void CSessionController::updateDirty(IEditorDocument *document)
{
	const bool dirty = document->isDirty();
	m_Window->setModelState(document->path(), dirty ? ModelDirty : ModelClean, dirty ? QString("Unsaved edits") : QString());
	if (document == m_Active)
	{
		m_Window->setDocumentTitle(document->path(), dirty);
		// Overwrite needs edits to write
		updateDiskBar();
	}
	updateActions();
}

void CSessionController::updateActions()
{
	QAction *save = m_Window->saveAction();
	QAction *saveAllAction = m_Window->saveAllAction();
	QAction *revert = m_Window->revertAction();
	QString reason;
	if (!m_Active)
	{
		save->setEnabled(false);
		save->setToolTip("Save the materials of the open model (no model is open)");
		revert->setEnabled(false);
		revert->setToolTip("Load the open model again from disk (no model is open)");
	}
	else if (!m_Active->canSave(reason))
	{
		save->setEnabled(false);
		save->setToolTip(QString("This model cannot be saved: %1").arg(reason));
	}
	else
	{
		save->setEnabled(m_Active->isDirty());
		save->setToolTip(m_Active->isDirty() ? QString("Save the materials of %1").arg(fileNameOf(m_Active->path()))
		                                     : QString("%1 has no unsaved edits").arg(fileNameOf(m_Active->path())));
	}
	if (m_Active)
	{
		const bool loading = m_Session->isLoading(m_Active->path());
		const bool revertable = !loading && (m_Active->isDirty() || m_Active->isChangedOnDisk());
		revert->setEnabled(revertable);
		revert->setToolTip(loading                          ? QString("%1 is being loaded").arg(fileNameOf(m_Active->path()))
		        : revertable && m_Active->isWritableAgain() ? QString("Load %1 again from disk: it can be written now and opens for editing").arg(fileNameOf(m_Active->path()))
		        : revertable                                ? QString("Load %1 again from disk, dropping its edits").arg(fileNameOf(m_Active->path()))
		                                                    : QString("%1 has no edits to drop").arg(fileNameOf(m_Active->path())));
	}
	const QStringList dirty = dirtyFiles();
	saveAllAction->setEnabled(!dirty.isEmpty());
	saveAllAction->setToolTip(dirty.isEmpty() ? QString("No model has unsaved edits") : QString("Save %1").arg(dirty.join(", ")));
}

void CSessionController::updateDiskBar()
{
	const bool changed = m_Active && m_Active->isChangedOnDisk();
	m_Window->materialPanel()->setDiskChanged(changed, m_Active ? fileNameOf(m_Active->path()) : QString(), m_Active && m_Active->isDirty(),
	    m_Active && m_Active->isWritableAgain());
}

void CSessionController::showSaveNotes(IEditorDocument *document)
{
	// What a save of the window said besides its result reaches the status line too; the Material
	// panel lists the notes of the shown model whoever saved (saveNotesChanged)
	if (!document)
		return;
	const QStringList lines = document->saveNotes();
	if (!lines.isEmpty())
		m_Window->showError(QString("%1: %2").arg(fileNameOf(document->path()), lines.join(" ")));
}

void CSessionController::onWindowActivated()
{
	// the files may have changed while another program had the focus
	const QList<IEditorDocument *> documents = m_Session->documents();
	for (IEditorDocument *document : documents)
		document->checkDisk();
}

QStringList CSessionController::dirtyFiles() const
{
	QStringList files;
	const QList<IEditorDocument *> documents = m_Session->documents();
	for (IEditorDocument *document : documents)
	{
		if (document->isDirty())
			files << fileNameOf(document->path());
	}
	return files;
}

bool CSessionController::saveDocument(IEditorDocument *document, QString &error)
{
	if (!document->isDirty())
		return true;
	if (!document->save(error))
	{
		if (document->isChangedOnDisk() && document == m_Active)
			updateDiskBar();
		error = QString("%1 was not saved: %2").arg(fileNameOf(document->path()), error);
		return false;
	}
	m_Window->showHint(QString("%1 saved").arg(fileNameOf(document->path())), 5000);
	updateDirty(document);
	showSaveNotes(document);
	return true;
}

bool CSessionController::saveActive(QString &error)
{
	if (!m_Active)
	{
		error = "No model is open.";
		return false;
	}
	return saveDocument(m_Active, error);
}

bool CSessionController::saveAll(QString &error)
{
	QStringList errors;
	const QList<IEditorDocument *> documents = m_Session->documents();
	for (IEditorDocument *document : documents)
	{
		QString one;
		if (!saveDocument(document, one))
			errors << one;
	}
	error = errors.join("\n");
	return errors.isEmpty();
}

bool CSessionController::revertActive(QString &error)
{
	if (!m_Active)
	{
		error = "No model is open.";
		return false;
	}
	IEditorDocument *document = m_Active;
	if (document->isDirty())
	{
		// the edits and their undo steps go: asked once, as closing asks
		QUndoStack *stack = document->undoStack();
		const int steps = stack ? (stack->cleanIndex() >= 0 ? qAbs(stack->index() - stack->cleanIndex()) : stack->count()) : 0;
		bool drop = false;
		if (m_RevertQuestion)
		{
			drop = m_RevertQuestion(fileNameOf(document->path()), steps);
		}
		else
		{
			QMessageBox box(QMessageBox::Warning, "NeL Material Editor",
			    QString("Drop the unsaved edits of %1 (%2 %3) and load the file again? This cannot be undone.")
			        .arg(fileNameOf(document->path()))
			        .arg(steps)
			        .arg(steps == 1 ? QString("step") : QString("steps")),
			    QMessageBox::NoButton, m_Window);
			QPushButton *dropButton = box.addButton("Drop the Edits", QMessageBox::DestructiveRole);
			box.addButton(QMessageBox::Cancel);
			box.exec();
			drop = box.clickedButton() == dropButton;
		}
		if (!drop)
			return true;
	}
	// as the model opened: in the background, the progress in Models and the status bar; contentReplaced
	// (or the failure of the load) follows
	if (!document->revert(error))
	{
		error = QString("%1 was not loaded again: %2").arg(fileNameOf(document->path()), error);
		return false;
	}
	updateDiskBar();
	updateActions();
	return true;
}

bool CSessionController::overwriteActive(QString &error)
{
	if (!m_Active)
	{
		error = "No model is open.";
		return false;
	}
	if (!m_Active->overwrite(error))
	{
		error = QString("%1 was not saved: %2").arg(fileNameOf(m_Active->path()), error);
		return false;
	}
	m_Window->showHint(QString("%1 saved over the file on disk").arg(fileNameOf(m_Active->path())), 5000);
	updateDirty(m_Active);
	updateDiskBar();
	showSaveNotes(m_Active);
	return true;
}

bool CSessionController::chooseStorage(bool inFile, QString &error)
{
	const bool chosen = m_Active ? m_Active->setStorageInFile(inFile, error) : false;
	if (!m_Active)
		error = "No model is open.";
	if (chosen)
	{
		m_Settings->setNelDataInFile(inFile);
		m_Session->setPreferredStorage(inFile);
	}
	updateStorage();
	return chosen;
}

bool CSessionController::confirmClose()
{
	const QStringList files = dirtyFiles();
	if (files.isEmpty())
		return true;
	TCloseAnswer answer = CloseCancel;
	if (m_CloseQuestion)
	{
		answer = m_CloseQuestion(files);
	}
	else
	{
		QMessageBox box(QMessageBox::Warning, "NeL Material Editor", QString("Save the edits of %1 before closing?").arg(files.join(", ")),
		    QMessageBox::NoButton, m_Window);
		QPushButton *saveButton = box.addButton("Save All", QMessageBox::AcceptRole);
		QPushButton *discardButton = box.addButton("Discard", QMessageBox::DestructiveRole);
		box.addButton(QMessageBox::Cancel);
		box.exec();
		if (box.clickedButton() == saveButton)
			answer = CloseSaveAll;
		else if (box.clickedButton() == discardButton)
			answer = CloseDiscard;
	}
	if (answer == CloseCancel)
		return false;
	if (answer == CloseDiscard)
		return true;
	QString error;
	if (!saveAll(error))
	{
		m_Window->showError(error);
		return false;
	}
	return true;
}

// ---------------------------------------------------------------------------------------------
// Textures

void CSessionController::setThumbnailFolder(const QString &folder)
{
	m_ThumbnailFolder = folder;
	m_Thumbnails.reset();
}

bool CSessionController::chooseTexture(QWidget *parent, const QString &title, const QString &currentFile, QString &chosen)
{
	// thumbnails at the display scale of the window, so that they are sharp at 125 and 150 %
	const int size = qRound(NLMTLUI::CThumbnailCache::DefaultSize * qMax<qreal>(1.0, m_Window->devicePixelRatioF()));
	if (!m_Thumbnails || m_Thumbnails->thumbnailSize() != size)
	{
		// the 2016 rule: the per-user NeL application directory
		const QString cache = m_ThumbnailFolder.isNull()
		    ? QString::fromUtf8(NLMISC::CPath::getApplicationDirectory("NeL").c_str()) + "cache/thumbnails/"
		    : m_ThumbnailFolder;
		m_Thumbnails.reset(new NLMTLUI::CThumbnailCache(cache, size));
		connect(m_Thumbnails.get(), &NLMTLUI::CThumbnailCache::cacheError, m_Window, &CMainWindow::showError);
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
		// the workspace and the folders read again, the folder shown listed again
		m_Session->refreshTextureFolders();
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
	QProcess::startDetached("explorer.exe", QStringList() << "/select," + QDir::toNativeSeparators(info.absoluteFilePath()));
#else
	QDesktopServices::openUrl(QUrl::fromLocalFile(info.absolutePath()));
#endif
}
