/**
 * \file scene_file_commands.h
 * \brief The commands of the File menu that write the scene elsewhere than its own file: Save As glTF,
 * Save NeL Data in Sidecar / in Model File, Export Scene and Export Scene and Lightmaps.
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

#ifndef NL_MATERIAL_EDITOR_SCENE_FILE_COMMANDS_H
#define NL_MATERIAL_EDITOR_SCENE_FILE_COMMANDS_H

#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>

#include <functional>

#include "doc/scene_export.h"

class CEditorSettings;
class CMainWindow;
class CSessionController;
class IEditorDocument;
class QAction;
class QDialog;
class QLabel;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QWidget;

namespace NLMTLDOC {
class CDocument;
class CToolJob;
struct SSaveNotes;
}

/**
 * The commands, their state (enabled only when they apply, the reason in the tooltip and the status tip), and the
 * jobs they run:
 * - Save As glTF writes the scene as a glTF with its NeL data inside, then opens it in place of the scene (its undo
 *   history starts with it): a .max file through the .max converter (on the file as saved: a scene with unsaved
 *   edits is saved first, after a question), a glTF or .glb as a copy (CDocument's backend, writeGltfCopy);
 * - Save NeL Data in Sidecar and Save NeL Data in Model File are the storage selector of the Material panel and a
 *   save, in one command;
 * - Export Scene and Export Scene and Lightmaps run the export tools on the file into a folder the user chooses
 *   (remembered per project), in the background: the progress and Cancel in the status bar, the result in a window
 *   of its own at the end.
 * One job runs at a time. The window stays usable meanwhile, and a save never changes what a job reads: a .max file is
 * read through a copy taken at the start (saving it stays possible; a Save As asks at the end about what came after the
 * copy), a model where it is (mesh_export finds its sidecar and its buffers beside it), so saving that model waits until
 * its export ends (holdsSave, the controller's save hold).
 */
class CSceneFileCommands : public QObject
{
	Q_OBJECT

public:
	CSceneFileCommands(CMainWindow *window, CEditorSettings *settings);
	~CSceneFileCommands() override;

	/// The controller of the window's session; none disables every command.
	void setController(CSessionController *controller);

	QAction *saveAsGltfAction() const { return m_SaveAsGltf; }
	QAction *nelDataSidecarAction() const { return m_DataSidecar; }
	QAction *nelDataFileAction() const { return m_DataFile; }
	QAction *exportAction() const { return m_Export; }
	QAction *exportLightmapsAction() const { return m_ExportLightmaps; }
	/// The actions in their order in the File menu (null: a separator).
	QList<QAction *> menuActions() const;
	/// The enabled state and the reasons after the scene.
	void updateActions();

	// --- what the commands do, without a dialog (the endpoint and the tests)
	bool canSaveAsGltf(QString &reason) const;
	/// The suffix of the glTF Save As writes for the scene: "glb" for a binary glTF (told by its bytes, as every reader
	/// of a glTF tells one: a binary glTF named .gltf is one), else "gltf".
	QString saveAsSuffix() const;
	enum TStart
	{
		/// Written, and the new file opens in place of the scene.
		StartDone,
		/// A job runs in the background (savedAs, saveAsFailed or jobFinished follow).
		StartRunning,
		/// Refused or failed, with the reason; nothing was written.
		StartRefused
	};
	/// Save As glTF to target (absolute): refused for a .max scene with unsaved edits (save it first), a scene whose
	/// files changed on disk (reload it first), an existing target without overwrite, the open file itself, a target the
	/// editor would not open (in no project, outside the project the command line states), a read-only target, a
	/// sidecar beside the target. A .max file is converted from a copy taken at the start; at the end, edits made meanwhile
	/// and a file saved (or written by another program) meanwhile are asked about before the glTF opens. byEndpoint: no
	/// question ever (the scene stays; saveAsNotOpened says why).
	TStart saveAsGltf(const QString &target, bool overwrite, QString &error, bool byEndpoint = false);
	/// Why the glTF of the last Save As was written and not opened; empty when it opened.
	const QString &saveAsNotOpened() const { return m_SaveAsNotOpened; }
	/// What the conversion of the last Save As of a .max file said of it (its errors and warnings), in words.
	const QStringList &saveAsNotes() const { return m_SaveAsNotes; }
	/// Save NeL Data in Model File (inFile) or in Sidecar: whether it applies, the reason when not.
	bool canSaveNelData(bool inFile, QString &reason) const;
	/// The selector's move (one undo step) and a save, as File > Save saves. byEndpoint: the move is the document's only
	/// (CSessionController::StorageChosenByEndpoint), not the default of the next glTF.
	bool saveNelData(bool inFile, QString &error, bool byEndpoint = false);
	/// Whether the export applies to the scene: refused while a job runs, while the scene's files changed on disk (the
	/// tools read them: reload first), when names of its parts cannot name their files, for a model whose nodes give
	/// no shape, and with lightmaps for a model without a lightmap setup.
	bool canExport(bool lightmaps, QString &reason) const;
	/// Whether a save of the file waits for the job, with the reason: while an export reads a model where it is (not a
	/// .max file, which it reads through a copy).
	bool holdsSave(const QString &path, QString &reason) const;
	/// What an export of the scene would run.
	bool exportPlan(bool lightmaps, NLMTLDOC::SExportContent &content, NLMTLDOC::SExportPlan &plan, QString &error) const;
	/// Starts the export into folder (absolute, existing): refused with unsaved edits (save first) and as canExport.
	/// byEndpoint: no result window at the end (the endpoint reads the result).
	bool startExport(const QString &folder, bool lightmaps, bool byEndpoint, QString &error);

	enum TJobKind
	{
		JobNone,
		JobExport,
		JobSaveAs
	};
	/// The job that runs, or ran last.
	TJobKind jobKind() const { return m_JobKind; }
	const NLMTLDOC::CToolJob *job() const { return m_Job; }
	bool running() const;
	/// Stops the job (nothing of it is written).
	void cancel();
	/// The plan of the export that runs or ran last, its folder and source, and its result in words.
	const NLMTLDOC::SExportPlan &lastPlan() const { return m_Plan; }
	const QString &lastFolder() const { return m_Folder; }
	const QString &lastSource() const { return m_Source; }
	/// severities, when given, gets the severity of each line (exportResultText).
	QString resultText(std::vector<NLMTLDOC::TSeverity> *severities = nullptr) const;
	/// The target of the Save As that runs or ran last, and what came of it (empty: written).
	const QString &saveAsTarget() const { return m_SaveAsTarget; }
	const QString &saveAsError() const { return m_SaveAsError; }
	/// The window with the result of the last export the window started; null before.
	QDialog *resultWindow() const { return m_ResultWindow; }
	/// The status bar's part: the line, the progress and Cancel.
	QWidget *progressWidget() const { return m_Progress; }

	// --- what the commands ask (the tests answer)
	/// The folder of an export: a folder dialog by default; empty cancels.
	typedef std::function<QString(QWidget *parent, const QString &title, const QString &start)> TFolderChooser;
	void setFolderChooser(const TFolderChooser &chooser) { m_FolderChooser = chooser; }
	/// The target of Save As glTF: a file dialog by default (it asks about a file that exists); empty cancels.
	typedef std::function<QString(QWidget *parent, const QString &title, const QString &start, const QString &filter)> TFileChooser;
	void setFileChooser(const TFileChooser &chooser) { m_FileChooser = chooser; }
	/// Before a command that reads the file on disk while the scene has unsaved edits: true saves them first.
	typedef std::function<bool(const QString &text, const QString &button)> TSaveQuestion;
	void setSaveQuestion(const TSaveQuestion &question) { m_SaveQuestion = question; }

signals:
	void jobStarted();
	void jobProgress(int step, const QString &line);
	void jobFinished();
	/// Save As glTF wrote the file and opened it in place of the scene.
	void savedAs(const QString &target);
	void saveAsFailed(const QString &error);

private:
	/// The document of the shown scene (null for none, or one that is not of the editor's files).
	NLMTLDOC::CDocument *document() const;
	IEditorDocument *active() const;
	/// The question about unsaved edits before a command that reads the file on disk; false when the user cancels
	/// or the save fails (error says why, empty for a cancel).
	bool settleUnsaved(const QString &command, QString &error);
	void onSaveAsGltf();
	void onExport(bool lightmaps);
	void onJobProgress(int step, const QString &line);
	void onJobFinished();
	/// The end of a Save As of a .max file: the converter's glTF named as the target, put in place, opened.
	void finishSaveAs();
	/// The new glTF in place of the scene (askAboutEdits: edits made meanwhile are asked about, else dropped: they are in
	/// the copy; sourceChanged: the file is no longer the version that was converted, which is asked about the same way);
	/// the status bar says what to know.
	bool openSaved(const QString &target, const QString &source, const QStringList &written, const NLMTLDOC::SSaveNotes &notes, bool askAboutEdits, bool sourceChanged,
	    bool byEndpoint, QString &error);
	void showResult();
	/// The result in the window, its errors red and its warnings amber (NLMTLUI::severityColour), again when the theme changes.
	void renderResult();
	bool eventFilter(QObject *watched, QEvent *event) override;
	/// The message of a Save As once its glTF is shown.
	void onSceneChanged();
	/// What the conversion of a Save As said of the file, in the status bar.
	void sayOfSaved(const QString &said);
	/// Follows the disk state and the reloads of the scene shown (the commands refuse a scene changed on disk).
	void watchDocument();
	QString projectKey() const;
	/// The checks of a Save As target that do not depend on the kind of the scene.
	bool checkTarget(const QString &target, bool overwrite, QString &error) const;

	CMainWindow *m_Window;
	CEditorSettings *m_Settings;
	QPointer<CSessionController> m_Controller;
	QPointer<IEditorDocument> m_Watched;
	QAction *m_SaveAsGltf;
	QAction *m_DataSidecar;
	QAction *m_DataFile;
	QAction *m_Export;
	QAction *m_ExportLightmaps;

	NLMTLDOC::CToolJob *m_Job = nullptr;
	TJobKind m_JobKind = JobNone;
	bool m_ByEndpoint = false;
	NLMTLDOC::SExportPlan m_Plan;
	QString m_Folder;
	QString m_Source;
	QString m_SaveAsTarget;
	QString m_SaveAsError;
	QString m_SaveAsNotOpened;
	QStringList m_SaveAsNotes;
	bool m_SaveAsByEndpoint = false;
	/// The version (size and time) of the .max file a Save As converts, taken before its copy.
	QString m_SourceStamp;
	QStringList m_Leftovers;
	/// The export facts of the shown scene, for the state of the commands: the file's version they were read from
	/// (path, size, time).
	mutable QString m_ContentKey;
	mutable NLMTLDOC::SExportContent m_Content;
	mutable QString m_ContentError;
	/// What the status bar says once the glTF of a Save As is shown.
	QString m_OpenedHint;
	QString m_OpenedHintPath;
	QString m_OpenedNotes;

	QWidget *m_Progress = nullptr;
	QLabel *m_ProgressText = nullptr;
	QProgressBar *m_ProgressBar = nullptr;
	QPushButton *m_CancelButton = nullptr;
	QDialog *m_ResultWindow = nullptr;
	QPlainTextEdit *m_ResultText = nullptr;
	QPushButton *m_OpenFolder = nullptr;

	TFolderChooser m_FolderChooser;
	TFileChooser m_FileChooser;
	TSaveQuestion m_SaveQuestion;
};

#endif // NL_MATERIAL_EDITOR_SCENE_FILE_COMMANDS_H
