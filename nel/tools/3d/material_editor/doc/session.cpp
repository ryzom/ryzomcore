/**
 * \file session.cpp
 * \brief See session.h.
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

#include "session.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>

#include <nel/misc/common.h>
#include <nel/misc/path.h>
#include <nel/3d/register_3d.h>
#include <nel/pipeline/project_config.h>

#include <algorithm>

#include "backend.h"
#include "document.h"
#include "sidecar.h"

namespace NLMTLDOC {

namespace {

QString cleanPath(const QString &path)
{
	if (path.isEmpty())
		return QString();
	QString result = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
	if (result.size() > 1 && result.endsWith('/') && !result.endsWith(":/"))
		result.chop(1);
	return result;
}

bool samePath(const QString &a, const QString &b)
{
#ifdef Q_OS_WIN
	return a.compare(b, Qt::CaseInsensitive) == 0;
#else
	return a == b;
#endif
}

} // namespace

// ---------------------------------------------------------------------------------------------
// CSessionProject

CSessionProject::CSessionProject()
{
}

bool CSessionProject::read(const QString &root, const QString &graphics, QString *error)
{
	m_Root = cleanPath(root);
	m_Graphics = graphics.isEmpty() ? CSession::graphicsOfRoot(m_Root) : cleanPath(graphics);
	m_AssetPaths = NLPIPELINE::CAssetPaths();
	m_ConfigError.clear();
	m_ConfigMessages.clear();
	std::string err;
	bool ok;
	if (!m_Root.isEmpty() && samePath(m_Graphics, CSession::graphicsOfRoot(m_Root)))
		ok = m_AssetPaths.initFromRoot(toUtf8(m_Root), err);
	else
		ok = m_AssetPaths.initFromGraphicsFolder(toUtf8(m_Graphics), err);
	if (!ok)
	{
		if (error)
			*error = fromUtf8(err);
		m_WorkspaceFolders.setProject(m_Root, QString(), QStringList());
		return false;
	}

	// The texture folders of graphics/nel.cfg; the configuration is released at once, so that nothing
	// of it stays in the process-wide search paths
	std::vector<std::string> folders;
	const QString configPath = QDir(m_Graphics).filePath("nel.cfg");
	const std::string config = toUtf8(configPath);
	try
	{
		// Exactly this file: the configuration reader looks in the parent folders for one when the file is
		// not there, and a folder above the graphics folder may belong to another project
		std::vector<std::string> problems;
		if (QFileInfo(configPath).isFile() && NLPIPELINE::CProjectConfig::init(config, (NLPIPELINE::CProjectConfig::Flags)0, true))
		{
			NLPIPELINE::CProjectConfig::getDatabaseTextureSearchPaths(folders);
			NLPIPELINE::CProjectConfig::getProblems(problems);
		}
		else
		{
			m_ConfigError = QString("'%1' does not exist: textures are found by their paths only, not by their names in the texture folders.")
			                    .arg(fromUtf8(config));
		}
		for (size_t i = 0; i < problems.size(); ++i)
		{
			m_ConfigError += (m_ConfigError.isEmpty() ? QString() : QString(" ")) + fromUtf8(problems[i]) + ".";
			m_ConfigMessages << fromUtf8(problems[i]);
		}
	}
	catch (const NLMISC::Exception &e)
	{
		m_ConfigError = QString("'%1' cannot be read (%2): textures are found by their paths only. Repair the file.")
		                    .arg(fromUtf8(config), QString::fromUtf8(e.what()));
		m_ConfigMessages << QString("The project configuration cannot be read (%1): the textures are looked up without its texture folders; repair the file")
		                        .arg(QString::fromUtf8(e.what()));
	}
	NLPIPELINE::CProjectConfig::release();
	m_AssetPaths.setTextureFolders(folders);
	m_WorkspaceFolders.setProject(m_Root, m_Graphics, textureFolders());
	return true;
}

std::shared_ptr<const SPanoplySettings> CSessionProject::panoplySettings()
{
	// a scene in no project has no panoply settings (null), which the view tells from a project without a root
	if (!valid())
		return std::shared_ptr<const SPanoplySettings>();
	if (!m_Panoply)
	{
		std::shared_ptr<SPanoplySettings> settings(new SPanoplySettings());
		*settings = readPanoplySettings(m_WorkspaceFolders.workspace(), m_AssetPaths);
		m_Panoply = settings;
	}
	return m_Panoply;
}

QStringList CSessionProject::textureFolders() const
{
	QStringList list;
	const std::vector<std::string> &folders = m_AssetPaths.textureFolders();
	for (size_t i = 0; i < folders.size(); ++i)
		list << fromUtf8(folders[i]);
	return list;
}

QStringList CSessionProject::textureFolderErrors() const
{
	QStringList list;
	if (!m_ConfigError.isEmpty())
		list << m_ConfigError;
	const std::vector<std::string> &errors = m_AssetPaths.textureFolderErrors();
	for (size_t i = 0; i < errors.size(); ++i)
		list << fromUtf8(errors[i]);
	return list;
}

// ---------------------------------------------------------------------------------------------
// CSession

CSession::CSession(QObject *parent)
    : QObject(parent)
    , m_Project(new CSessionProject())
    , m_Probe(new CProbe(this))
    , m_Probing(true)
    , m_BackgroundLoads(true)
{
	qRegisterMetaType<NLMTLDOC::SMaterialChange>();
	qRegisterMetaType<NLMTLDOC::SProbeResult>();
	NL3D::registerSerial3d();
	if (QCoreApplication::instance())
		m_ProbeExecutable = QCoreApplication::applicationFilePath();
	connect(m_Probe, &CProbe::finished, this, &CSession::onProbeFinished);
	connect(m_Probe, &CProbe::cacheProblem, this, &CSession::probeCacheProblem);
	updateProbeSettings();
}

CSession::~CSession()
{
	// the closed documents whose load still runs wait for it in their destructor
	std::vector<CDocument *> documents;
	documents.swap(m_Documents);
	documents.insert(documents.end(), m_Closing.begin(), m_Closing.end());
	m_Closing.clear();
	for (size_t i = 0; i < documents.size(); ++i)
		delete documents[i];
}

void CSession::waitForLoadThreads()
{
	for (size_t i = 0; i < m_Documents.size(); ++i)
		m_Documents[i]->waitForLoadThread();
	for (size_t i = 0; i < m_Closing.size(); ++i)
		m_Closing[i]->waitForLoadThread();
}

QString CSession::graphicsOfRoot(const QString &root)
{
	// a root at the top of a drive ('R:/') or of the file system ('/') ends with a separator already
	return root.isEmpty() ? QString() : cleanPath(QDir(root).filePath("graphics"));
}

bool CSession::useProject(const QString &root, const QString &graphics, QString *error)
{
	if (!m_Documents.empty())
	{
		if (error)
			*error = QString("The project changes only when no model is open: '%1' is open; close it first.").arg(m_Documents.front()->path());
		return false;
	}
	// the project as a whole: its path rules, the listings they keep, nel.cfg, the workspace; a load that runs
	// for a closed document keeps the one it started with
	std::shared_ptr<CSessionProject> project(new CSessionProject());
	const bool ok = project->read(root, graphics, error);
	m_Project = project;
	updateProbeSettings();
	emit projectChanged();
	return ok;
}

void CSession::setOptions(const SDocumentOptions &options)
{
	m_Options = options;
	updateProbeSettings();
}

void CSession::setProbeExecutable(const QString &executable)
{
	m_ProbeExecutable = executable;
	updateProbeSettings();
}

void CSession::setProbeCacheFolder(const QString &folder)
{
	m_Probe->setCacheFolder(folder);
}

void CSession::updateProbeSettings()
{
	// the project is a part of the key of the probe's results
	SProbeSettings settings = m_Probe->settings();
	settings.Executable = m_ProbeExecutable;
	settings.Root = m_Project->root();
	settings.Graphics = m_Project->graphics();
	settings.AllGeometryNodes = m_Options.AllGeometryNodes;
	m_Probe->setSettings(settings);
}

bool CSession::isModelFile(const QString &path)
{
	TDocumentKind kind;
	return modelFileKind(path, kind) && !isSidecarFileName(toUtf8(path));
}

CDocument *CSession::document(const QString &path) const
{
	const QString clean = cleanPath(path);
	for (size_t i = 0; i < m_Documents.size(); ++i)
		if (samePath(m_Documents[i]->path(), clean))
			return m_Documents[i];
	return nullptr;
}

CDocument *CSession::open(const QString &path, TOpenMode mode, QString *error)
{
	if (!initialised())
	{
		if (error)
			*error = "No project: the session has no graphics folder.";
		return nullptr;
	}
	const QString clean = cleanPath(path);
	if (CDocument *open = document(clean))
		return open;
	TDocumentKind kind;
	if (!isModelFile(clean) || !modelFileKind(clean, kind))
	{
		if (error)
			*error = QString("'%1' is not a model file the editor opens (a .max file, or a format assimp reads; not a materials sidecar).").arg(clean);
		return nullptr;
	}
	QString err;
	std::unique_ptr<IBackend> backend = createBackend(clean, &err);
	if (!backend)
	{
		if (error)
			*error = err;
		return nullptr;
	}
	CDocument *doc = new CDocument(this, clean, kind, std::move(backend));
	m_Documents.push_back(doc);
	emit documentOpened(doc);

	if (!m_Probing)
	{
		loadDocument(doc, mode == OpenBlocking);
		return doc;
	}
	doc->setProbing();
	if (mode == OpenBlocking)
		takeProbeResult(clean, m_Probe->run(clean), true);
	else
		m_Probe->start(clean);
	return doc;
}

CDocument *CSession::openWithBackend(const QString &path, std::unique_ptr<IBackend> backend, QString *error)
{
	if (!backend)
	{
		if (error)
			*error = "No backend.";
		return nullptr;
	}
	const QString clean = cleanPath(path);
	if (document(clean))
	{
		if (error)
			*error = QString("'%1' is open already.").arg(clean);
		return nullptr;
	}
	const TDocumentKind kind = backend->kind();
	CDocument *doc = new CDocument(this, clean, kind, std::move(backend));
	m_Documents.push_back(doc);
	emit documentOpened(doc);
	loadDocument(doc, true);
	return doc;
}

void CSession::onProbeFinished(const QString &file, const SProbeResult &result)
{
	takeProbeResult(file, result, false);
}

void CSession::takeProbeResult(const QString &file, const SProbeResult &result, bool blocking)
{
	CDocument *doc = document(file);
	if (!doc || doc->loadState() != LoadProbing)
		return;
	if (result.ok())
	{
		loadDocument(doc, blocking);
		return;
	}
	QString message;
	switch (result.Outcome)
	{
	case SProbeResult::Failed:
		message = result.Message;
		break;
	case SProbeResult::Crashed:
		message = QString("Loading '%1' stopped the probe process (%2): the editor does not open it.").arg(file, result.Message);
		break;
	case SProbeResult::TimedOut:
		message = result.Message;
		break;
	default:
		message = QString("The probe process could not run for '%1': %2").arg(file, result.Message);
		break;
	}
	doc->setFailed(message, std::vector<SProblem>());
}

void CSession::loadDocument(CDocument *doc, bool blocking)
{
	forgetListings();
	// a load of any kind reads and builds in a thread of its own: the backends change no state the
	// window's thread uses (the shared shape build of .max files takes turns, an assimp import applies no
	// project configuration of its own), and they reset the shared exporter state they use themselves
	// (backend_max: the database root and the cached referenced scenes)
	if (!blocking && m_BackgroundLoads)
		doc->startBackgroundLoad();
	else
		doc->loadNow(nullptr);
}

void CSession::sharedBuildReleased()
{
	// a load in a thread ended: what waited for the shared build may run now
	for (size_t i = 0; i < m_Documents.size(); ++i)
		m_Documents[i]->retryQueuedRebuild();
}

void CSession::close(CDocument *doc)
{
	std::vector<CDocument *>::iterator it = std::find(m_Documents.begin(), m_Documents.end(), doc);
	if (it == m_Documents.end())
		return;
	emit documentClosed(doc);
	m_Documents.erase(it);
	if (doc->loadThreadRunning())
	{
		// the load cannot be stopped in its thread and the window does not wait for it: the document tells
		// nothing more and goes when the thread ends (dropClosed); its undo stack leaves the window's group now
		doc->markClosed();
		m_Closing.push_back(doc);
		return;
	}
	// the stack leaves the window's undo group as it is deleted
	delete doc;
}

void CSession::dropClosed(CDocument *doc)
{
	std::vector<CDocument *>::iterator it = std::find(m_Closing.begin(), m_Closing.end(), doc);
	if (it == m_Closing.end())
		return;
	m_Closing.erase(it);
	doc->deleteLater();
}

bool CSession::anyDirty() const
{
	for (size_t i = 0; i < m_Documents.size(); ++i)
		if (m_Documents[i]->isDirty())
			return true;
	return false;
}

} /* namespace NLMTLDOC */

/* end of file */
