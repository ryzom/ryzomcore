/**
 * \file session.h
 * \brief The project the NeL Material Editor works in and the model files open in it: the project
 * (CSessionProject: the root and graphics folder, the path rules with the texture folders of the build
 * workspace), the open documents, and the probe that loads a file in a child process before the editor
 * loads it itself.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * Everything of a project is held in its CSessionProject: no process-wide root is assumed. The session
 * takes another project as a whole (useProject), once no document of the old one is open; a load that
 * still runs in a thread of its own keeps the project it started with. The shared exporter code keeps
 * process-wide caches (the database root of the .max build, cached referenced scenes); the backends
 * reset them for the file they load, and the session drops what changed on disk before every load.
 *
 * Each document has its own undo stack (CDocument::undoStack). The stacks are gathered in one
 * QUndoGroup by the window that shows the documents (a stack belongs to one group at a time): the
 * group's active stack is the shown document's, so Edit > Undo, the toolbar and the shortcuts act on
 * it. The session keeps no group of its own.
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

#ifndef NLMTLDOC_SESSION_H
#define NLMTLDOC_SESSION_H

#include <nel/misc/types_nl.h>

#include <QObject>
#include <QString>
#include <QStringList>

#include <memory>
#include <vector>

#include <nel/pipeline/asset_paths.h>

#include "doc_types.h"
#include "panoply.h"
#include "probe.h"
#include "workspace.h"

namespace NLMTLDOC {

class CDocument;
class IBackend;

enum TOpenMode
{
	/// open() returns at once with the document in LoadProbing (or loaded, when the probe result was
	/// cached); the file then reads and builds in a thread of its own (LoadLoading, see
	/// setBackgroundLoads()); loaded() or loadFailed() follow from the event loop.
	OpenAsync,
	/// open() probes and loads before it returns.
	OpenBlocking
};

/**
 * A project as a session uses it, read when the session takes it: the project root (the folder that
 * holds '.nel'; empty for a graphics folder given alone), the graphics folder, the build workspace
 * (CWorkspaceFolders) and the path rules (NLPIPELINE::CAssetPaths), which look a texture up by its name
 * in the texture folders of that workspace and in no other (graphics/nel.cfg is not read). The workspace
 * is read again before every load and when it is asked for (reloadWorkspace). Nothing of it is changed
 * for another project: another project is another object (CSession::useProject).
 */
class CSessionProject
{
public:
	/// No project: no graphics folder, valid() is false.
	CSessionProject();

	/// Reads the project of these folders: root may be empty, graphics is '<root>/graphics' or the one
	/// given with --graphics. False, with the reason, when the folders cannot be used (valid() stays
	/// false, the folders are kept for the messages); a build workspace that is not there, and what cannot be
	/// taken of it, are listed in textureFolderErrors() and do not fail.
	bool read(const QString &root, const QString &graphics, QString *error);

	bool valid() const { return m_AssetPaths.valid(); }
	/// Absolute, '/' separators, no trailing slash; empty without a project root.
	const QString &root() const { return m_Root; }
	const QString &graphics() const { return m_Graphics; }
	const NLPIPELINE::CAssetPaths &assetPaths() const { return m_AssetPaths; }
	/// The texture folders in use (absolute, as CAssetPaths uses them): those of the build workspace
	/// (CWorkspaceFolders::lookupFolders).
	QStringList textureFolders() const;
	/// Why there are none (CWorkspaceFolders::lookupProblem), or what of the workspace is not known
	/// (lookupUnknown); a folder that is not on disk, which has no textures, is no error.
	QStringList textureFolderErrors() const;
	CWorkspaceFolders &workspaceFolders() { return m_WorkspaceFolders; }
	/// The build workspace read again, its texture folders and its panoply with it. Thread of the window.
	void reloadWorkspace();
	/// The panoply of the build workspace (readPanoplySettings), read at the first call, again after forgetListings()
	/// and reloadWorkspace() (before every load). Null when the session is in no project. Thread of the window.
	std::shared_ptr<const SPanoplySettings> panoplySettings();
	/// The listings the path rules keep (CSession::forgetListings), and the panoply read from the files; a texture folder of the
	/// workspace that was not on disk and is now is one from here on.
	void forgetListings()
	{
		m_AssetPaths.clearCache();
		m_Panoply.reset();
		if (m_WorkspaceFolders.takeAppearedFolders())
			takeTextureFolders();
	}

private:
	/// The texture folders of the workspace to the path rules.
	void takeTextureFolders();

	QString m_Root;
	QString m_Graphics;
	NLPIPELINE::CAssetPaths m_AssetPaths;
	QStringList m_TextureFolderErrors;
	CWorkspaceFolders m_WorkspaceFolders;
	std::shared_ptr<const SPanoplySettings> m_Panoply;
};

class CSession : public QObject
{
	Q_OBJECT

public:
	explicit CSession(QObject *parent = nullptr);
	~CSession() override;

	/// Uses a project, in place of the one before as a whole (CSessionProject::read): root is the folder
	/// that holds '.nel' (may be empty), graphics the graphics folder ('<root>/graphics', or --graphics).
	/// Refused, with the reason, while a document is open (close it first); a load of a closed document
	/// that still runs keeps the project it started with. False, with the reason, when the folders cannot
	/// be used: the session then has no project (initialised() is false), nothing of the one before.
	/// projectChanged follows.
	bool useProject(const QString &root, const QString &graphics, QString *error = nullptr);
	/// '<root>/graphics' as useProject takes it ('R:/' gives 'R:/graphics'); empty for an empty root.
	static QString graphicsOfRoot(const QString &root);
	bool initialised() const { return m_Project->valid(); }
	/// The project in use (never null; an empty one before useProject).
	std::shared_ptr<CSessionProject> project() const { return m_Project; }
	/// Absolute, '/' separators, no trailing slash; empty without a project root.
	const QString &root() const { return m_Project->root(); }
	const QString &graphics() const { return m_Project->graphics(); }
	const NLPIPELINE::CAssetPaths &assetPaths() const { return m_Project->assetPaths(); }
	/// The texture folders in use (absolute, as CAssetPaths uses them): those of the build workspace of the project.
	QStringList textureFolders() const { return m_Project->textureFolders(); }
	/// Why there are none, or what of the workspace is not known (CSessionProject::textureFolderErrors).
	QStringList textureFolderErrors() const { return m_Project->textureFolderErrors(); }
	/// The folders of the Select Texture dialog for a model (an absolute path, empty for none): the texture
	/// folders the build workspace of the project names (<root>/leveldesign/workspace), in which textures are
	/// looked up by their names, and the folder of the model; and what the dialog says about them
	/// (CWorkspaceFolders).
	STextureFolderList textureFolderList(const QString &modelPath) { return m_Project->workspaceFolders().list(modelPath); }
	/// The workspace is read again (the Select Texture dialog's Refresh, a directories.py that changed on disk), and with
	/// it the folders textures are looked up in and the panoply settings. The caller has what was looked up looked up again.
	void reloadTextureFolders() { m_Project->reloadWorkspace(); }
	CWorkspaceFolders &workspaceFolders() { return m_Project->workspaceFolders(); }
	/// The panoply of the build workspace of the project in use (CSessionProject::panoplySettings).
	std::shared_ptr<const SPanoplySettings> panoplySettings() { return m_Project->panoplySettings(); }
	/// The path rules read every folder once: call this when files may have been added, removed or
	/// renamed (the window has the focus again, a texture was copied in). open() does it before a load.
	void forgetListings() { m_Project->forgetListings(); }

	/// How documents build their shapes. A change applies to documents opened afterwards.
	const SDocumentOptions &options() const { return m_Options; }
	void setOptions(const SDocumentOptions &options);

	// -----------------------------------------------------------------------------------------
	// The probe (probe.h)

	CProbe *probe() const { return m_Probe; }
	/// The program the probe starts with --probe: the running application by default (the editor
	/// itself); tests name the editor's executable.
	void setProbeExecutable(const QString &executable);
	/// Where the probe keeps its results: the application passes the per-user NeL application
	/// directory + "cache/probe/". Empty keeps them in memory only.
	void setProbeCacheFolder(const QString &folder);
	/// Loading probes first (the default). Off loads in this process at once: for tests of the
	/// backends, and for backends that need no child process (openWithBackend).
	void setProbing(bool enabled) { m_Probing = enabled; }
	bool probing() const { return m_Probing; }
	/// An asynchronous open, and a revert (CDocument::startRevert), read and build the file in a thread of
	/// its own after the probe (the default), so the window stays alive while a large scene loads; off
	/// loads it in the thread of the window. A blocking open always loads at once.
	void setBackgroundLoads(bool enabled) { m_BackgroundLoads = enabled; }
	bool backgroundLoads() const { return m_BackgroundLoads; }
	/// A load in a thread of its own ended (done, failed or its document closed): the rebuilds that
	/// waited for the shared build (IBackend::tryRebuildShapes) run again.
	void sharedBuildReleased();
	/// Waits until no load runs in a thread of its own (CDocument::waitForLoadThread), those of closed
	/// documents included: before the window that shows the documents goes, its view and driver with it.
	void waitForLoadThreads();
	/// Closed documents whose load still runs in its thread (close): they go when it ends.
	size_t closingCount() const { return m_Closing.size(); }

	// -----------------------------------------------------------------------------------------
	// Documents

	/// Whether the editor opens this file (a .max file or an extension the assimp importer reads; not
	/// a sidecar '*.nel.gltf').
	static bool isModelFile(const QString &path);

	/// Opens a model file (an absolute path inside the graphics folder, or anywhere for tests). An open
	/// document is returned as it is. NULL, with the reason, when the session is not initialised or the
	/// file is not a model file; a file that fails to load gives a document in LoadFailed.
	CDocument *open(const QString &path, TOpenMode mode = OpenAsync, QString *error = nullptr);
	/// Opens a file with the given backend, without the probe (tests: a fake backend).
	CDocument *openWithBackend(const QString &path, std::unique_ptr<IBackend> backend, QString *error = nullptr);
	/// The open document of a file, NULL when none.
	CDocument *document(const QString &path) const;
	const std::vector<CDocument *> &documents() const { return m_Documents; }
	/// Closes a document (unsaved edits are lost: ask first). documentClosed is emitted before it leaves
	/// the session. A document whose load runs in a thread of its own is not waited for: it is no open
	/// document any more and tells nothing of its load, and it is deleted when its thread ends.
	void close(CDocument *document);
	/// Some document has unsaved edits.
	bool anyDirty() const;

signals:
	void documentOpened(NLMTLDOC::CDocument *document);
	void documentClosed(NLMTLDOC::CDocument *document);
	/// useProject took another project (or none, when it failed).
	void projectChanged();
	/// The probe cache could not be written (once per session); results are kept in memory.
	void probeCacheProblem(const QString &message);

private:
	friend class CDocument;

	void onProbeFinished(const QString &file, const NLMTLDOC::SProbeResult &result);
	void takeProbeResult(const QString &file, const NLMTLDOC::SProbeResult &result, bool blocking);
	void loadDocument(CDocument *document, bool blocking);
	/// A closed document's load ended in its thread (CDocument::finishBackgroundLoad): it goes.
	void dropClosed(CDocument *document);
	void updateProbeSettings();

	/// Shared with the loads that run in threads of their own (SLoadContext::Project).
	std::shared_ptr<CSessionProject> m_Project;
	SDocumentOptions m_Options;
	CProbe *m_Probe;
	QString m_ProbeExecutable;
	bool m_Probing;
	bool m_BackgroundLoads;
	std::vector<CDocument *> m_Documents;
	/// Closed while their load ran in its thread.
	std::vector<CDocument *> m_Closing;
};

} /* namespace NLMTLDOC */

#endif /* NLMTLDOC_SESSION_H */

/* end of file */
