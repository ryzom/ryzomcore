/**
 * \file session.h
 * \brief The project the NeL Material Editor works in and the model files open in it: the project
 * root and graphics folder, the path rules (NLPIPELINE::CAssetPaths) with the texture folders of
 * graphics/nel.cfg, the open documents, and the probe that loads a file in a child process before
 * the editor loads it itself.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * Everything of a project is held here: no process-wide root is assumed. The shared exporter code
 * keeps process-wide caches (the database root of the .max build, cached referenced scenes); the
 * session resets them when it loads a file of another root and drops what changed on disk before
 * every load.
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

class CSession : public QObject
{
	Q_OBJECT

public:
	explicit CSession(QObject *parent = nullptr);
	~CSession() override;

	/// Uses a project: root is the folder that holds '.nel' (may be empty), graphics the graphics
	/// folder ('<root>/graphics', or --graphics). Reads DatabaseTextureSearchPaths of graphics/nel.cfg
	/// (that file only, not one of a parent folder) for the texture folders. False, with the reason,
	/// when the folders cannot be used; a texture folder that does not exist, a missing nel.cfg and
	/// what the configuration cannot give are listed in textureFolderErrors() and do not fail.
	bool init(const QString &root, const QString &graphics, QString *error = nullptr);
	/// '<root>/graphics' as init takes it ('R:/' gives 'R:/graphics'); empty for an empty root.
	static QString graphicsOfRoot(const QString &root);
	bool initialised() const { return m_AssetPaths.valid(); }
	/// Absolute, '/' separators, no trailing slash; empty without a project root.
	const QString &root() const { return m_Root; }
	const QString &graphics() const { return m_Graphics; }
	const NLPIPELINE::CAssetPaths &assetPaths() const { return m_AssetPaths; }
	/// The texture folders in use (absolute, as CAssetPaths uses them).
	QStringList textureFolders() const;
	/// The folders of nel.cfg that are left out, and a nel.cfg that is missing or cannot be read.
	QStringList textureFolderErrors() const;
	/// What nel.cfg cannot give (a file without Identifier, one its reader refuses), one line each, as a
	/// load tells it with the messages of a model (SLoadContext::ConfigMessages): the loads apply no
	/// configuration of their own.
	const QStringList &configurationMessages() const { return m_ConfigMessages; }
	/// The folders of the Select Texture dialog for a model (an absolute path, empty for none): the texture
	/// folders the build workspace of the project names (<root>/leveldesign/workspace), the texture search
	/// paths of nel.cfg, the folder of the model; and what the dialog says about them (CWorkspaceFolders).
	/// The workspace is read at the first call, again after reloadTextureFolders().
	STextureFolderList textureFolderList(const QString &modelPath) { return m_WorkspaceFolders.list(modelPath); }
	void reloadTextureFolders() { m_WorkspaceFolders.reload(); }
	CWorkspaceFolders &workspaceFolders() { return m_WorkspaceFolders; }
	/// The path rules read every folder once: call this when files may have been added, removed or
	/// renamed (the window has the focus again, a texture was copied in). open() does it before a load.
	void forgetListings() { m_AssetPaths.clearCache(); }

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
	/// Waits until no load runs in a thread of its own (CDocument::waitForLoadThread): before the window
	/// that shows the documents goes, its view and driver with it.
	void waitForLoadThreads();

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
	/// Closes a document (unsaved edits are lost: ask first). documentClosed is emitted before it is
	/// deleted.
	void close(CDocument *document);
	/// Some document has unsaved edits.
	bool anyDirty() const;

signals:
	void documentOpened(NLMTLDOC::CDocument *document);
	void documentClosed(NLMTLDOC::CDocument *document);
	/// The probe cache could not be written (once per session); results are kept in memory.
	void probeCacheProblem(const QString &message);

private:
	friend class CDocument;

	void onProbeFinished(const QString &file, const NLMTLDOC::SProbeResult &result);
	void takeProbeResult(const QString &file, const NLMTLDOC::SProbeResult &result, bool blocking);
	void loadDocument(CDocument *document, bool blocking);
	/// Before a document loads: the process-wide state of the shared exporter code for this session.
	void prepareSharedState();
	void updateProbeSettings();

	QString m_Root;
	QString m_Graphics;
	NLPIPELINE::CAssetPaths m_AssetPaths;
	QString m_ConfigError;
	QStringList m_ConfigMessages;
	CWorkspaceFolders m_WorkspaceFolders;
	SDocumentOptions m_Options;
	CProbe *m_Probe;
	QString m_ProbeExecutable;
	bool m_Probing;
	bool m_BackgroundLoads;
	std::vector<CDocument *> m_Documents;
};

} /* namespace NLMTLDOC */

#endif /* NLMTLDOC_SESSION_H */

/* end of file */
