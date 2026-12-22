/**
 * \file scene_file_commands.cpp
 * \brief See scene_file_commands.h.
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
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QStatusBar>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTimer>
#include <QUndoGroup>
#include <QUndoStack>
#include <QVBoxLayout>

#include "ui/scene_file_commands.h"
#include "doc/path_text.h"

#include <nel/misc/debug.h>

#include "doc/backend.h"
#include "doc/document.h"
#include "doc/export_tools.h"
#include "doc/gltf_files.h"
#include "doc/sidecar.h"
#include "doc/user_folders.h"
#include "editor_settings.h"
#include "project.h"
#include "ui/document_binding.h"
#include "widgets/severity_colours.h"
#include "ui/main_window.h"
#include "ui/session_controller.h"

using namespace NLMTLDOC;

namespace {

QString nameOf(const QString &path)
{
	return QFileInfo(path).fileName();
}

void setAction(QAction *action, bool enabled, const QString &tip)
{
	action->setEnabled(enabled);
	action->setToolTip(tip);
	action->setStatusTip(tip);
}

bool isGltfName(const QString &path)
{
	const QString suffix = QFileInfo(path).suffix().toLower();
	return suffix == "gltf" || suffix == "glb";
}

/// The version of a file on disk, as CDocument::changedOnDisk compares it (size and time); empty when there is none.
QString fileStamp(const QString &path)
{
	const QFileInfo info(path);
	if (!info.isFile())
		return QString();
	return QString("%1\t%2").arg(QString::number(info.size()), QString::number(info.lastModified().toMSecsSinceEpoch()));
}

} // namespace

CSceneFileCommands::CSceneFileCommands(CMainWindow *window, CEditorSettings *settings)
    : QObject(window)
    , m_Window(window)
    , m_Settings(settings)
{
	setObjectName("sceneFileCommands");
	m_SaveAsGltf = new QAction("Save As &glTF...", window);
	m_SaveAsGltf->setObjectName("saveAsGltfAction");
	connect(m_SaveAsGltf, &QAction::triggered, this, &CSceneFileCommands::onSaveAsGltf);
	m_DataSidecar = new QAction("Save NeL Data in Si&decar", window);
	m_DataSidecar->setObjectName("saveNelDataSidecarAction");
	connect(m_DataSidecar, &QAction::triggered, this, [this]() {
		QString error;
		if (!saveNelData(false, error) && !error.isEmpty())
			m_Window->showError(error);
	});
	m_DataFile = new QAction("Save NeL Data in &Model File", window);
	m_DataFile->setObjectName("saveNelDataFileAction");
	connect(m_DataFile, &QAction::triggered, this, [this]() {
		QString error;
		if (!saveNelData(true, error) && !error.isEmpty())
			m_Window->showError(error);
	});
	m_Export = new QAction("&Export Scene...", window);
	m_Export->setObjectName("exportSceneAction");
	connect(m_Export, &QAction::triggered, this, [this]() { onExport(false); });
	m_ExportLightmaps = new QAction("Export Scene and &Lightmaps...", window);
	m_ExportLightmaps->setObjectName("exportSceneLightmapsAction");
	connect(m_ExportLightmaps, &QAction::triggered, this, [this]() { onExport(true); });

	// the progress of a job, in the status bar
	m_Progress = new QWidget(window);
	m_Progress->setObjectName("exportProgress");
	QHBoxLayout *row = new QHBoxLayout(m_Progress);
	row->setContentsMargins(0, 0, 0, 0);
	m_ProgressText = new QLabel(m_Progress);
	m_ProgressText->setObjectName("exportProgressText");
	m_ProgressBar = new QProgressBar(m_Progress);
	m_ProgressBar->setObjectName("exportProgressBar");
	m_ProgressBar->setMaximumWidth(160);
	m_ProgressBar->setTextVisible(false);
	m_CancelButton = new QPushButton("Cancel", m_Progress);
	m_CancelButton->setObjectName("exportCancel");
	m_CancelButton->setToolTip("Stop the export: nothing of it is written");
	// (at the size of its word, whatever room the bar has)
	m_CancelButton->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
	connect(m_CancelButton, &QPushButton::clicked, this, &CSceneFileCommands::cancel);
	row->addStretch(1);
	row->addWidget(m_ProgressText);
	row->addWidget(m_ProgressBar);
	row->addWidget(m_CancelButton);
	window->statusBar()->addPermanentWidget(m_Progress);
	m_Progress->hide();

	m_FolderChooser = [](QWidget *parent, const QString &title, const QString &start) { return QFileDialog::getExistingDirectory(parent, title, start); };
	m_FileChooser = [](QWidget *parent, const QString &title, const QString &start, const QString &filter) {
		// the dialog gives the name the suffix itself, so that it asks about the file it gives
		QFileDialog dialog(parent, title, start, filter);
		dialog.setAcceptMode(QFileDialog::AcceptSave);
		dialog.setDefaultSuffix(QFileInfo(start).suffix());
		dialog.selectFile(start);
		return dialog.exec() == QDialog::Accepted && !dialog.selectedFiles().isEmpty() ? dialog.selectedFiles().first() : QString();
	};
	// the state of the scene that is shown: its edits, the place of its data
	connect(window->undoGroup(), &QUndoGroup::cleanChanged, this, &CSceneFileCommands::updateActions);
	connect(window->undoGroup(), &QUndoGroup::indexChanged, this, &CSceneFileCommands::updateActions);
	connect(window->undoGroup(), &QUndoGroup::activeStackChanged, this, &CSceneFileCommands::updateActions);
	m_SaveQuestion = [this](const QString &text, const QString &button) {
		QMessageBox box(QMessageBox::Question, "NeL Material Editor", text, QMessageBox::NoButton, m_Window);
		QPushButton *save = box.addButton(button, QMessageBox::AcceptRole);
		box.addButton(QMessageBox::Cancel);
		box.exec();
		return box.clickedButton() == save;
	};
	updateActions();
}

CSceneFileCommands::~CSceneFileCommands()
{
	if (m_Controller)
		m_Controller->setSaveHold(CSessionController::TSaveHold());
	// a job that runs when the window goes is cancelled: its staging folder goes with it
	delete m_Job;
	m_Job = nullptr;
}

QList<QAction *> CSceneFileCommands::menuActions() const
{
	return QList<QAction *>() << m_SaveAsGltf << m_DataSidecar << m_DataFile << nullptr << m_Export << m_ExportLightmaps;
}

void CSceneFileCommands::setController(CSessionController *controller)
{
	if (m_Controller)
	{
		m_Controller->disconnect(this);
		m_Controller->setSaveHold(CSessionController::TSaveHold());
	}
	m_Controller = controller;
	if (controller)
	{
		// an export reads a model where it is: saving it waits until the export ends
		controller->setSaveHold([this](const QString &path, QString &reason) { return holdsSave(path, reason); });
		connect(controller, &CSessionController::sceneChanged, this, &CSceneFileCommands::watchDocument);
		connect(controller, &CSessionController::sceneChanged, this, &CSceneFileCommands::updateActions);
		connect(controller, &CSessionController::sceneChanged, this, &CSceneFileCommands::onSceneChanged);
		connect(controller->session(), &IDocumentSession::loadFinished, this, &CSceneFileCommands::updateActions);
	}
	watchDocument();
	updateActions();
}

void CSceneFileCommands::watchDocument()
{
	// the scene's file changed on disk, or was read again: what the commands may do follows
	IEditorDocument *a = active();
	if (a == m_Watched)
		return;
	if (m_Watched)
		m_Watched->disconnect(this);
	m_Watched = a;
	if (a)
	{
		connect(a, &IEditorDocument::diskStateChanged, this, &CSceneFileCommands::updateActions);
		connect(a, &IEditorDocument::contentReplaced, this, &CSceneFileCommands::updateActions);
	}
}

IEditorDocument *CSceneFileCommands::active() const
{
	return m_Controller ? m_Controller->activeDocument() : nullptr;
}

CDocument *CSceneFileCommands::document() const
{
	CDocumentBindingDocument *bound = qobject_cast<CDocumentBindingDocument *>(active());
	return bound ? bound->document() : nullptr;
}

bool CSceneFileCommands::running() const
{
	return m_Job && m_Job->running();
}

QString CSceneFileCommands::projectKey() const
{
	const CProject &project = m_Window->project();
	return project.root().isEmpty() ? project.graphics() : project.root();
}

// ---------------------------------------------------------------------------------------------
// State

bool CSceneFileCommands::canSaveAsGltf(QString &reason) const
{
	IEditorDocument *a = active();
	CDocument *d = document();
	if (!a)
	{
		reason = m_Controller && m_Controller->sceneState() == CSessionController::SceneLoading ? QString("Save the scene as a glTF (it is being opened)")
		                                                                                        : QString("Save the scene as a glTF (no scene is open)");
		return false;
	}
	if (!d)
	{
		reason = "This scene is not a file the editor writes as a glTF.";
		return false;
	}
	if (running())
	{
		reason = m_JobKind == JobExport ? QString("An export runs: wait for it to end, or cancel it.") : QString("A Save As glTF runs: wait for it to end, or cancel it.");
		return false;
	}
	if (d->kind() == DocumentAssimp && !isGltfName(d->path()))
	{
		reason = QString("%1 is not a glTF. Export it as glTF from the modelling tool, then open that file.").arg(nameOf(d->path()));
		return false;
	}
	// what is written comes from the file on disk (a .max file is converted from it, the buffers of a glTF are copied)
	QString changed;
	if (d->changedOnDisk(&changed))
	{
		reason = QString("%1 Reload the scene first: Save As glTF reads the files on disk.").arg(changed);
		return false;
	}
	if (d->kind() == DocumentMax && a->isDirty())
	{
		QString why;
		if (!a->canSave(why))
		{
			reason = QString("%1 has unsaved edits that cannot be saved (%2): Save As glTF saves the .max file as glTF as it is on disk.").arg(nameOf(d->path()), why);
			return false;
		}
	}
	return true;
}

QString CSceneFileCommands::saveAsSuffix() const
{
	CDocument *d = document();
	if (!d || !isGltfName(d->path()))
		return "gltf";
	// the copy is the kind of glTF the model is, by its bytes (a .glb starts with "glTF"), whatever its name says
	QFile file(d->path());
	return file.open(QIODevice::ReadOnly) && file.read(4) == "glTF" ? QString("glb") : QString("gltf");
}

bool CSceneFileCommands::canSaveNelData(bool inFile, QString &reason) const
{
	IEditorDocument *a = active();
	const QString what = inFile ? QString("Save the NeL data in the model file") : QString("Save the NeL data in a sidecar");
	if (!a)
	{
		reason = what + (m_Controller && m_Controller->sceneState() == CSessionController::SceneLoading ? QString(" (the scene is being opened)") : QString(" (no scene is open)"));
		return false;
	}
	if (running() && m_JobKind == JobSaveAs)
	{
		reason = "A Save As glTF runs: wait for it to end, or cancel it.";
		return false;
	}
	if (holdsSave(a->path(), reason))
		return false;
	const IEditorDocument::SStorageState state = a->storageState();
	CDocument *d = document();
	if (!state.Shown)
	{
		reason = d && d->kind() == DocumentMax ? QString("A .max file keeps the NeL data of its materials in itself.") : QString("This model has no choice of where its NeL data is kept.");
		return false;
	}
	if (state.InFile == inFile)
	{
		// the data goes there with the next save already: the command saves
		if (a->isDirty())
			return a->canSave(reason);
		reason = inFile ? QString("The NeL data of %1 is in the model file already.").arg(nameOf(a->path()))
		                : QString("The NeL data of %1 is in its sidecar already.").arg(nameOf(a->path()));
		return false;
	}
	if (!state.Enabled)
	{
		reason = state.Reason;
		return false;
	}
	return a->canSave(reason);
}

bool CSceneFileCommands::holdsSave(const QString &path, QString &reason) const
{
	// a .max file is read through a copy taken at the start; a model, where it is (mesh_export finds its sidecar and its
	// buffers beside it), so a save of it waits
	if (!running() || m_JobKind != JobExport || m_Plan.Snapshot || !CProject::samePath(path, m_Source))
		return false;
	reason = QString("The export reads %1 and its sidecar where they are: saving waits until the export ends (or cancel it), so that the export reads "
	                 "one version of them.")
	             .arg(nameOf(path));
	return true;
}

bool CSceneFileCommands::canExport(bool lightmaps, QString &reason) const
{
	IEditorDocument *a = active();
	const QString what = lightmaps ? QString("Export the scene and its lightmaps") : QString("Export the scene");
	if (!a)
	{
		reason = what + (m_Controller && m_Controller->sceneState() == CSessionController::SceneLoading ? QString(" (it is being opened)") : QString(" (no scene is open)"));
		return false;
	}
	if (!document())
	{
		reason = "This scene is not a file the export tools read.";
		return false;
	}
	if (running())
	{
		reason = m_JobKind == JobExport ? QString("An export runs: wait for it to end, or cancel it.") : QString("A Save As glTF runs: wait for it to end, or cancel it.");
		return false;
	}
	CDocument *d = document();
	// the tools read the files on disk: the scene shown must be what they read
	QString changed;
	if (d->changedOnDisk(&changed))
	{
		reason = QString("%1 Reload the scene first: the export reads the files on disk.").arg(changed);
		return false;
	}
	// what the scene holds (the names of its parts; for a model, whether it carries a lightmap setup), read once per
	// version of the file
	const QFileInfo file(d->path());
	const QString key = QString("%1\t%2\t%3").arg(d->path(), QString::number(file.size()), QString::number(file.lastModified().toMSecsSinceEpoch()));
	if (key != m_ContentKey)
	{
		m_ContentKey = key;
		m_ContentError.clear();
		// (what the export cannot read of a glTF of the converter may lie in a file it names: read again each time, so that
		// the command follows a buffer put right)
		if (!exportContentOf(*d, m_Content, m_ContentError) || !m_Content.ConverterProblem.isEmpty())
			m_ContentKey.clear();
	}
	if (!m_ContentError.isEmpty())
	{
		reason = m_ContentError;
		return false;
	}
	SExportContent content = m_Content;
	content.TextureFolders.clear();
	SExportPlan plan;
	// the refusals that come before the plan reads the build workspace
	if (!content.UnusableNames.isEmpty() || !content.NodeProblems.isEmpty() || !content.ConverterProblem.isEmpty()
	    || (lightmaps && d->kind() == DocumentAssimp && !content.LightmapScene))
		return planSceneExport(content, lightmaps, plan, reason);
	return true;
}

void CSceneFileCommands::updateActions()
{
	IEditorDocument *a = active();
	CDocument *d = document();
	const QString name = a ? nameOf(a->path()) : QString();
	QString reason;
	if (canSaveAsGltf(reason))
	{
		setAction(m_SaveAsGltf, true,
		    d->kind() == DocumentMax ? QString("Save the scene, as last saved, as a glTF with its NeL material data inside, and continue on the glTF (the undo "
		                                       "history starts again)")
		                             : QString("Save a copy of the scene with its edits and its NeL material data inside, and continue on the copy (the undo "
		                                       "history starts again; %1 stays as last saved)")
		                                   .arg(name));
	}
	else
	{
		setAction(m_SaveAsGltf, false, reason);
	}
	if (canSaveNelData(false, reason))
		setAction(m_DataSidecar, true,
		    QString("Move the NeL data of the materials into the sidecar '%1' and save; %2 becomes a plain glTF")
		        .arg(QString::fromUtf8(sidecarPathOf(QFileInfo(a->path()).fileName().toUtf8().constData()).c_str()), name));
	else
		setAction(m_DataSidecar, false, reason);
	if (canSaveNelData(true, reason))
		setAction(m_DataFile, true, QString("Move the NeL data of the materials into %1 itself and save").arg(name));
	else
		setAction(m_DataFile, false, reason);
	if (canExport(false, reason))
		setAction(m_Export, true,
		    QString("Export the scene into a folder you choose, as the build pipeline does: its shapes, and its skeleton, animations, instance groups, "
		            "collision meshes, PACS primitives, vegetables or zones where it has them"));
	else
		setAction(m_Export, false, reason);
	if (canExport(true, reason))
		setAction(m_ExportLightmaps, true, QString("Export the scene and calculate its lightmaps, as the build pipeline does: the lightmapped shapes replace the plain ones"));
	else
		setAction(m_ExportLightmaps, false, reason);
}

// ---------------------------------------------------------------------------------------------
// Questions

bool CSceneFileCommands::settleUnsaved(const QString &command, QString &error)
{
	IEditorDocument *a = active();
	error.clear();
	if (!a || !a->isDirty())
		return true;
	const QString text = QString("%1 has unsaved edits. %2 reads the file on disk: save it first?").arg(nameOf(a->path()), command);
	if (!m_SaveQuestion(text, QString("Save and %1").arg(command)))
		return false;
	if (!m_Controller->saveActive(error))
		return false;
	return !a->isDirty();
}

// ---------------------------------------------------------------------------------------------
// Save NeL Data

bool CSceneFileCommands::saveNelData(bool inFile, QString &error, bool byEndpoint)
{
	if (!canSaveNelData(inFile, error))
		return false;
	IEditorDocument *a = active();
	// the selector's own move: one undo step, the default of the next glTF that holds none
	if (a->storageState().InFile != inFile
	    && !m_Controller->chooseStorage(inFile, byEndpoint ? CSessionController::StorageChosenByEndpoint : CSessionController::StorageChosenByUser, error))
		return false;
	return m_Controller->saveActive(error);
}

// ---------------------------------------------------------------------------------------------
// Save As glTF

bool CSceneFileCommands::checkTarget(const QString &given, bool overwrite, QString &error) const
{
	IEditorDocument *a = active();
	const QString target = QDir::cleanPath(QDir::fromNativeSeparators(given));
	const QFileInfo info(target);
	const QString suffix = saveAsSuffix();
	if (!info.isAbsolute())
	{
		error = QString("'%1' is not an absolute path.").arg(given);
		return false;
	}
	if (info.suffix().compare(suffix, Qt::CaseInsensitive) != 0)
	{
		error = QString("'%1' is not a .%2 file: Save As glTF writes %3.").arg(NLMTLDOC::pathInText(target), suffix, suffix == "glb" ? QString("a .glb, as the model is one") : QString("a .gltf with its .bin"));
		return false;
	}
	if (isSidecarFileName(target.toUtf8().constData()))
	{
		error = QString("'%1' is the name of a sidecar ('<model>.nel.gltf'), which belongs to a model and is never one: choose another name.").arg(nameOf(target));
		return false;
	}
	if (CProject::samePath(target, a->path()))
	{
		error = QString("'%1' is the open file: File > Save writes it, and Save NeL Data in Model File moves its NeL data into it.").arg(nameOf(target));
		return false;
	}
	if (!QFileInfo(info.absolutePath()).isDir())
	{
		error = QString("The folder of '%1' does not exist: choose an existing folder.").arg(NLMTLDOC::pathInText(target));
		return false;
	}
	if (info.exists() && info.isDir())
	{
		error = QString("'%1' is a folder.").arg(NLMTLDOC::pathInText(target));
		return false;
	}
	if (info.exists() && !overwrite)
	{
		error = QString("'%1' exists: choose another name, or confirm replacing it.").arg(NLMTLDOC::pathInText(target));
		return false;
	}
	if (info.exists() && !info.isWritable())
	{
		error = QString("'%1' is read-only: make it writable (or check it out), then save again.").arg(NLMTLDOC::pathInText(target));
		return false;
	}
	// the editor continues on the new file: one it opens
	QString why;
	if (m_Controller->projectResolver() && !m_Controller->projectResolver()->checkFile(target, why))
	{
		error = QString("The editor would not open '%1' (%2): save it inside a project.").arg(NLMTLDOC::pathInText(target), why);
		return false;
	}
	const QString sidecar = QString::fromUtf8(sidecarPathOf(target.toUtf8().constData()).c_str());
	if (QFileInfo::exists(sidecar))
	{
		error = QString("A sidecar '%1' lies beside '%2': its entries would override the NeL data written into the glTF. Choose another name, or move "
		                "the sidecar away first.")
		            .arg(nameOf(sidecar), nameOf(target));
		return false;
	}
	return true;
}

CSceneFileCommands::TStart CSceneFileCommands::saveAsGltf(const QString &given, bool overwrite, QString &error, bool byEndpoint)
{
	if (!canSaveAsGltf(error))
		return StartRefused;
	if (!checkTarget(given, overwrite, error))
		return StartRefused;
	const QString target = QDir::cleanPath(QDir::fromNativeSeparators(given));
	IEditorDocument *a = active();
	CDocument *d = document();
	m_SaveAsNotOpened.clear();
	m_SaveAsNotes.clear();
	if (d->kind() == DocumentMax)
	{
		if (a->isDirty())
		{
			error = QString("%1 has unsaved edits: Save As glTF saves the .max file as glTF as it is on disk. Save it first.").arg(nameOf(d->path()));
			return StartRefused;
		}
		SExportContent content;
		if (!exportContentOf(*d, content, error))
			return StartRefused;
		// the copy of the scene and the converter's work go to the per-user cache, never beside the glTF in the graphics
		// folder, where one left by an editor that stopped would stay with the project
		QString cacheError;
		const QString cache = saveAsCacheFolder(&cacheError);
		if (cache.isEmpty())
		{
			error = QString("Save As glTF of a .max file works in the editor's per-user cache folder, which is not known: %1").arg(cacheError);
			return StartRefused;
		}
		m_SaveAsTarget = target;
		m_SaveAsError.clear();
		m_SaveAsByEndpoint = byEndpoint;
		delete m_Job;
		m_Job = new CToolJob(QFileInfo(target).absolutePath(), gltfConverterSteps(content), this);
		m_Job->setSource(content.File, true);
		m_Job->setKeepStaging(true);
		m_Job->setStagingParent(cache);
		m_JobKind = JobSaveAs;
		m_Source = content.File;
		// the version the converter reads: taken before the copy, so that a write during the copy differs from it too
		m_SourceStamp = fileStamp(content.File);
		connect(m_Job, &CToolJob::progress, this, &CSceneFileCommands::onJobProgress);
		connect(m_Job, &CToolJob::finished, this, &CSceneFileCommands::onJobFinished);
		if (!m_Job->start(error))
		{
			delete m_Job;
			m_Job = nullptr;
			m_JobKind = JobNone;
			return StartRefused;
		}
		m_ProgressBar->setRange(0, 0);
		m_ProgressText->setText(QString("Saving %1 as glTF...").arg(nameOf(content.File)));
		m_CancelButton->setToolTip("Stop Save As glTF: nothing of it is written");
		m_Progress->show();
		updateActions();
		emit jobStarted();
		return StartRunning;
	}
	QStringList written;
	SSaveNotes notes;
	if (!d->backend() || !d->backend()->writeGltfCopy(*d, target, written, notes, error))
	{
		error = QString("%1 was not saved as '%2': %3").arg(nameOf(d->path()), nameOf(target), error);
		return StartRefused;
	}
	// the edits are in the copy: the scene in place of it is dropped without a question
	m_SaveAsNotes = notes.all();
	if (!openSaved(target, d->path(), written, notes, false, false, byEndpoint, error))
		return StartRefused;
	return StartDone;
}

bool CSceneFileCommands::openSaved(const QString &target, const QString &source, const QStringList &written, const SSaveNotes &notes, bool askAboutEdits,
    bool sourceChanged, bool byEndpoint, QString &error)
{
	IEditorDocument *a = active();
	const QString before = a ? a->path() : QString();
	// a scene with edits made while the converter ran is asked about; one opened meanwhile in its place stays
	const bool ours = !before.isEmpty() && CProject::samePath(before, source);
	// what the save said of the file is shown whether or not the glTF opens
	const QString said = notes.Warnings.isEmpty() ? QString() : QString("%1: %2").arg(nameOf(target), notes.Warnings.join(" "));
	// what became of the files goes with what the status bar says of the save
	const QString files = notes.Files.isEmpty() ? QString() : " " + notes.Files.join(" ");
	if (!ours)
	{
		m_SaveAsNotOpened = "The scene shown is another file now: the glTF was written and not opened.";
		if (!said.isEmpty())
			sayOfSaved(said);
		m_Window->showHint(QString("Saved as %1 (%2 files written); the scene shown now stays: open the glTF with File > Open.").arg(nameOf(target), QString::number(written.size())) + files, 10000);
		emit savedAs(target);
		return true;
	}
	// the scene is what was converted when it has no unsaved edits and its file is the version the converter's copy was
	// taken from: a save meanwhile (or another program) wrote changes the glTF does not have
	const bool edited = a->isDirty() && askAboutEdits;
	const bool changed = sourceChanged && askAboutEdits;
	// how the file changed: the scene's own save, or another program (the scene then says that its file changed on disk)
	CDocument *d = document();
	const QString how = d && d->changedOnDisk() ? QString("changed on disk") : QString("was saved");
	if ((edited || changed) && byEndpoint)
	{
		// the endpoint never asks: the scene keeps the edits made meanwhile
		if (changed)
			m_SaveAsNotOpened = QString("%1 %2 while it was saved as glTF: the glTF was written from %1 as it was before, without those changes%3, and not "
			                            "opened (Save As glTF again to have them in it).")
			                        .arg(nameOf(before), how, edited ? QString(" and without its unsaved edits") : QString());
		else
			m_SaveAsNotOpened = QString("%1 got unsaved edits while it was saved as glTF: the glTF was written without them and not opened (open it once "
			                            "they are saved or dropped).")
			                        .arg(nameOf(before));
		if (!said.isEmpty())
			sayOfSaved(said);
		m_Window->showHint(QString("Saved as %1 (%2 files written).").arg(nameOf(target), QString::number(written.size())) + files, 10000);
		emit savedAs(target);
		return true;
	}
	if (edited || changed)
	{
		// the glTF was made from the file as it was when the command was given: what came after stays in the .max file only
		QString text;
		if (changed)
			text = QString("%1 %2 while it was saved as glTF%3: %4 was made from %1 as it was before, so %5 not in it. %6")
			           .arg(nameOf(before), how, edited ? QString(", and it has unsaved edits") : QString(), nameOf(target),
			               edited ? QString("neither the changes nor the edits are") : QString("those changes are"),
			               edited ? QString("Save the edits into %1 and continue on %2 without them?").arg(nameOf(before), nameOf(target))
			                      : QString("Continue on %1 without them?").arg(nameOf(target)));
		else
			text = QString("%1 got edits while it was saved as glTF: they are not in %2, which was made from %1 as saved before them. Save the edits into %1 and "
			               "continue on %2 without them?")
			           .arg(nameOf(before), nameOf(target));
		if (!m_SaveQuestion(text, edited ? QString("Save and Open the glTF") : QString("Open the glTF")))
		{
			if (edited)
				m_SaveAsNotOpened = QString("%1 keeps its edits: %2 was written without them and not opened (save %1, then Save As glTF again to have them in "
				                            "the glTF).")
				                        .arg(nameOf(before), nameOf(target));
			else
				m_SaveAsNotOpened = QString("%1 stays open: %2 was written from it as it was before it %3, and not opened (Save As glTF again to have the "
				                            "changes in the glTF).")
				                        .arg(nameOf(before), nameOf(target), how);
			if (!said.isEmpty())
				sayOfSaved(said);
			m_Window->showHint(QString("Saved as %1 (%2 files written); %3 stays open, with changes the glTF does not have.")
			                       .arg(nameOf(target), QString::number(written.size()), nameOf(before))
			        + files,
			    10000);
			emit savedAs(target);
			return true;
		}
		if (edited && (!m_Controller->saveActive(error) || a->isDirty()))
		{
			error = QString("Saved as %1, which was not opened: the edits of %2 could not be saved (%3).").arg(nameOf(target), nameOf(before), error);
			emit savedAs(target);
			return false;
		}
	}
	if (!m_Controller->openScene(target, CSessionController::UnsavedDiscard, &error))
	{
		if (error.isEmpty())
			error = QString("Saved as %1, which was not opened: the scene keeps its edits. Open the glTF with File > Open.").arg(nameOf(target));
		if (!said.isEmpty())
			sayOfSaved(said);
		m_Window->showHint(QString("Saved as %1 (%2 files written).").arg(nameOf(target), QString::number(written.size())) + files, 10000);
		emit savedAs(target);
		return false;
	}
	// said once the new scene is shown (the load says its own stages meanwhile)
	m_OpenedHint = QString("Saved as %1 (%2 files written): the editor continues on it with an undo history of its own; %3 on disk is as it was last saved.")
	                   .arg(nameOf(target), QString::number(written.size()), nameOf(before))
	    + files;
	m_OpenedHintPath = target;
	m_OpenedNotes = said;
	onSceneChanged();
	nlinfo("Material editor: saved %s as %s (%s)", before.toUtf8().constData(), target.toUtf8().constData(), written.join(", ").toUtf8().constData());
	emit savedAs(target);
	return true;
}

void CSceneFileCommands::sayOfSaved(const QString &said)
{
	// the glTF was written: what the conversion said of the file is to look at, no error of the save
	nlwarning("Material editor: %s", said.toUtf8().constData());
	m_Window->showMessage(ProblemWarning, CMainWindow::SaveTopic, said, said);
}

void CSceneFileCommands::onSceneChanged()
{
	if (m_OpenedHintPath.isEmpty() || !m_Controller)
		return;
	if (!CProject::samePath(m_Controller->scenePath(), m_OpenedHintPath))
	{
		m_OpenedHintPath.clear();
		return;
	}
	if (m_Controller->sceneState() != CSessionController::SceneOpen)
		return;
	// after what the window says of the opening itself
	const QString hint = m_OpenedHint;
	const QString notes = m_OpenedNotes;
	m_OpenedHintPath.clear();
	QTimer::singleShot(0, this, [this, hint, notes]() {
		// (what waits first: the hint passes over it)
		if (!notes.isEmpty())
			sayOfSaved(notes);
		m_Window->showHint(hint, 15000);
	});
}

void CSceneFileCommands::onSaveAsGltf()
{
	QString error;
	if (!canSaveAsGltf(error))
	{
		m_Window->showError(error);
		return;
	}
	CDocument *d = document();
	if (d->kind() == DocumentMax && !settleUnsaved("Save As glTF", error))
	{
		if (!error.isEmpty())
			m_Window->showError(error);
		return;
	}
	const QFileInfo source(d->path());
	const QString suffix = saveAsSuffix();
	const QString filter = suffix == "glb" ? QString("glTF binary (*.glb)") : QString("glTF (*.gltf)");
	QString target = m_FileChooser(m_Window, "Save As glTF", source.absoluteDir().filePath(source.completeBaseName() + "." + suffix), filter);
	if (target.isEmpty())
		return;
	// the dialog asked about the file it gives when it exists; a name it gave without the suffix it did not ask about
	bool asked = true;
	if (QFileInfo(target).suffix().isEmpty())
	{
		target += "." + suffix;
		asked = false;
		if (QFileInfo::exists(target))
		{
			if (!m_SaveQuestion(QString("'%1' exists. Replace it?").arg(NLMTLDOC::pathInText(target)), "Replace"))
				return;
			asked = true;
		}
	}
	if (saveAsGltf(target, asked, error) == StartRefused && !error.isEmpty())
		m_Window->showError(error);
}

void CSceneFileCommands::finishSaveAs()
{
	const SToolJobResult &result = m_Job->result();
	QString error;
	if (result.Cancelled)
		error = QString("Save As glTF of %1 was cancelled: nothing was written.").arg(nameOf(m_Source));
	else if (!result.Steps.empty() && result.Steps[0].Status != SStepResult::Written)
		error = QString("%1 could not be saved as glTF: %2").arg(nameOf(m_Source), result.Steps[0].Error.isEmpty() ? QString("the tool wrote nothing.") : result.Steps[0].Error);
	QStringList written;
	if (error.isEmpty())
	{
		// its glTF, named after the .max file: written again at the target, its buffer named after it
		const QString staged = m_Job->stagePath(0, "gltf");
		const QStringList gltf = QDir(staged).entryList(QStringList() << "*.gltf", QDir::Files);
		std::string bytes;
		if (gltf.size() != 1 || !readFileBytes(QDir(staged).filePath(gltf.first()).toUtf8().constData(), bytes))
			error = QString("%1 could not be saved as glTF: the tool wrote no readable glTF.").arg(nameOf(m_Source));
		else if (!writeGltfCopyFiles(bytes, staged, m_SaveAsTarget, std::function<bool(const QString &, QString &)>(), written, error))
			error = QString("%1 was not saved as '%2': %3").arg(nameOf(m_Source), nameOf(m_SaveAsTarget), error);
	}
	m_Job->discardStaging();
	if (!error.isEmpty())
	{
		m_SaveAsError = error;
		m_Window->showError(error);
		emit saveAsFailed(error);
		return;
	}
	// what the conversion said of the file (a part it left out, a zone it could not make): shown with the new scene
	SSaveNotes notes;
	if (!result.Steps.empty())
	{
		const SStepResult &step = result.Steps[0];
		const QStringList said = step.Errors + step.Warnings + step.Undone;
		if (!said.isEmpty())
		{
			const int shown = 8;
			notes.Warnings << QString("Save As glTF of %1 said: %2%3")
			                      .arg(nameOf(m_Source), said.mid(0, shown).join(" "),
			                          said.size() > shown ? QString(" ... and %1 more (the log of the editor has them all).").arg(said.size() - shown) : QString());
			nlinfo("Material editor: the conversion of %s said:\n%s", m_Source.toUtf8().constData(), said.join("\n").toUtf8().constData());
		}
	}
	m_SaveAsNotes = notes.all();
	QString openError;
	const bool changed = fileStamp(m_Source) != m_SourceStamp;
	if (!openSaved(m_SaveAsTarget, m_Source, written, notes, true, changed, m_SaveAsByEndpoint, openError) && !openError.isEmpty())
		m_Window->showError(openError);
}

// ---------------------------------------------------------------------------------------------
// Export

bool CSceneFileCommands::exportPlan(bool lightmaps, SExportContent &content, SExportPlan &plan, QString &error) const
{
	CDocument *d = document();
	if (!d)
	{
		error = "No scene is open.";
		return false;
	}
	if (!exportContentOf(*d, content, error))
		return false;
	return planSceneExport(content, lightmaps, plan, error);
}

bool CSceneFileCommands::startExport(const QString &given, bool lightmaps, bool byEndpoint, QString &error)
{
	if (!canExport(lightmaps, error))
		return false;
	IEditorDocument *a = active();
	if (a->isDirty())
	{
		error = QString("%1 has unsaved edits: the export reads the file on disk. Save it first.").arg(nameOf(a->path()));
		return false;
	}
	const QString folder = QDir::cleanPath(QDir::fromNativeSeparators(given));
	if (!QFileInfo(folder).isAbsolute())
	{
		error = QString("'%1' is not an absolute path.").arg(given);
		return false;
	}
	SExportContent content;
	SExportPlan plan;
	if (!exportPlan(lightmaps, content, plan, error))
		return false;
	delete m_Job;
	m_Job = new CToolJob(folder, plan.Steps, this);
	m_Job->setSource(content.File, plan.Snapshot);
	m_JobKind = JobExport;
	m_ByEndpoint = byEndpoint;
	m_Plan = plan;
	m_Folder = folder;
	m_Source = content.File;
	connect(m_Job, &CToolJob::progress, this, &CSceneFileCommands::onJobProgress);
	connect(m_Job, &CToolJob::finished, this, &CSceneFileCommands::onJobFinished);
	if (!m_Job->start(error))
	{
		delete m_Job;
		m_Job = nullptr;
		m_JobKind = JobNone;
		return false;
	}
	m_Leftovers = m_Job->leftovers();
	m_Settings->setExportFolder(projectKey(), folder);
	m_ProgressBar->setRange(0, (int)plan.Steps.size());
	m_ProgressBar->setValue(0);
	m_ProgressText->setText(QString("Exporting %1...").arg(nameOf(content.File)));
	m_CancelButton->setToolTip("Stop the export: nothing of it is written");
	m_Progress->show();
	updateActions();
	if (m_Controller)
		m_Controller->refreshSaveState();
	emit jobStarted();
	return true;
}

void CSceneFileCommands::onExport(bool lightmaps)
{
	QString error;
	if (!canExport(lightmaps, error))
	{
		m_Window->showError(error);
		return;
	}
	const QString command = lightmaps ? QString("Export Scene and Lightmaps") : QString("Export Scene");
	if (!settleUnsaved(command, error))
	{
		if (!error.isEmpty())
			m_Window->showError(error);
		return;
	}
	// where the dialog starts: the last folder of this project, else the project
	QString start = m_Settings->exportFolder(projectKey());
	if (start.isEmpty() || !QFileInfo(start).isDir())
		start = projectKey();
	const QString folder = m_FolderChooser(m_Window, command, start);
	if (folder.isEmpty())
		return;
	if (!startExport(folder, lightmaps, false, error))
		m_Window->showError(error);
}

void CSceneFileCommands::onJobProgress(int step, const QString &line)
{
	if (!m_Job)
		return;
	if (m_JobKind == JobExport && step >= 0 && step < (int)m_Job->steps().size())
	{
		m_ProgressBar->setValue(step);
		QString text = QString("Exporting %1: %2 (%3 of %4)").arg(nameOf(m_Source), m_Job->steps()[step].Title, QString::number(step + 1), QString::number(m_Job->steps().size()));
		m_ProgressText->setText(text);
		m_ProgressText->setToolTip(line);
	}
	else if (m_JobKind == JobSaveAs)
	{
		m_ProgressText->setToolTip(line);
	}
	emit jobProgress(step, line);
}

void CSceneFileCommands::onJobFinished()
{
	m_Progress->hide();
	if (m_JobKind == JobSaveAs)
	{
		finishSaveAs();
	}
	else if (m_JobKind == JobExport)
	{
		const QString text = resultText();
		nlinfo("Material editor export:\n%s", text.toUtf8().constData());
		for (const SStepResult &r : m_Job->result().Steps)
		{
			if (!r.Command.isEmpty())
				nlinfo("Material editor export: %s exited %d\n%s", r.Command.toUtf8().constData(), r.ExitCode, r.Output.toUtf8().constData());
		}
		const SToolJobResult &result = m_Job->result();
		const QString first = text.section('\n', 0, 0);
		// (cancelled by the user: nothing went wrong)
		if (result.failedCount() > 0 || !result.Error.isEmpty() || !result.NotMoved.isEmpty())
			m_Window->showError(first);
		else
			m_Window->showHint(first, 10000);
		if (!m_ByEndpoint)
			showResult();
	}
	updateActions();
	if (m_Controller)
		m_Controller->refreshSaveState();
	emit jobFinished();
}

void CSceneFileCommands::cancel()
{
	if (m_Job && m_Job->running())
		m_Job->cancel();
}

QString CSceneFileCommands::resultText(std::vector<NLMTLDOC::TSeverity> *severities) const
{
	if (severities)
		severities->clear();
	if (!m_Job || m_JobKind != JobExport || !m_Job->result().Finished)
		return QString();
	return exportResultText(m_Source, m_Plan, m_Job->result(), m_Folder, m_Leftovers, severities);
}

void CSceneFileCommands::renderResult()
{
	if (!m_ResultText)
		return;
	std::vector<NLMTLDOC::TSeverity> severities;
	const QStringList lines = resultText(&severities).split(QChar('\n'));
	m_ResultText->clear();
	QTextCursor cursor(m_ResultText->document());
	cursor.beginEditBlock();
	for (int i = 0; i < lines.size(); ++i)
	{
		if (i > 0)
			cursor.insertBlock();
		const NLMTLDOC::TSeverity severity = i < (int)severities.size() ? severities[i] : NLMTLDOC::SeverityInfo;
		QTextCharFormat format;
		if (severity != NLMTLDOC::SeverityInfo)
			format.setForeground(NLMTLUI::severityColour(m_ResultText->palette(),
			    severity == NLMTLDOC::SeverityError ? NLMTLUI::TSeverity::Error : NLMTLUI::TSeverity::Warning));
		cursor.insertText(lines[i], format);
	}
	cursor.endEditBlock();
}

bool CSceneFileCommands::eventFilter(QObject *watched, QEvent *event)
{
	if (watched == m_ResultText && event->type() == QEvent::PaletteChange)
		renderResult();
	return QObject::eventFilter(watched, event);
}

void CSceneFileCommands::showResult()
{
	if (!m_ResultWindow)
	{
		m_ResultWindow = new QDialog(m_Window);
		m_ResultWindow->setObjectName("exportResultWindow");
		m_ResultWindow->setWindowTitle("Export Scene");
		m_ResultWindow->setModal(false);
		QVBoxLayout *layout = new QVBoxLayout(m_ResultWindow);
		m_ResultText = new QPlainTextEdit(m_ResultWindow);
		m_ResultText->setObjectName("exportResultText");
		m_ResultText->setReadOnly(true);
		m_ResultText->setLineWrapMode(QPlainTextEdit::WidgetWidth);
		m_ResultText->installEventFilter(this);
		layout->addWidget(m_ResultText);
		QDialogButtonBox *buttons = new QDialogButtonBox(m_ResultWindow);
		m_OpenFolder = buttons->addButton("Show in Folder", QDialogButtonBox::ActionRole);
		m_OpenFolder->setObjectName("exportShowFolder");
		m_OpenFolder->setToolTip("Show the export folder in the file manager");
		QPushButton *close = buttons->addButton(QDialogButtonBox::Close);
		connect(close, &QPushButton::clicked, m_ResultWindow, &QDialog::close);
		connect(m_OpenFolder, &QPushButton::clicked, this, [this]() {
			if (m_Controller && !m_Folder.isEmpty())
				m_Controller->showInFolder(m_Folder);
		});
		layout->addWidget(buttons);
		m_ResultWindow->resize(760, 520);
	}
	m_ResultWindow->setWindowTitle(QString("Export of %1").arg(nameOf(m_Source)));
	renderResult();
	m_ResultWindow->show();
	m_ResultWindow->raise();
}
