/**
 * \file editor_app.cpp
 * \brief See editor_app.h.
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
#include <QDir>
#include <QFileInfo>

#include <nel/misc/debug.h>

#include "editor_app.h"
#include "editor_settings.h"
#include "ui/document_binding.h"
#include "ui/main_window.h"
#include "ui/session_controller.h"
#include "viewport/lightmap_preview.h"

#include "doc/document.h"
#include "doc/session.h"

CEditorApp::CEditorApp(CEditorSettings *settings, TViewportDriver driver, QObject *parent)
    : QObject(parent)
    , m_Documents(new NLMTLDOC::CSession())
{
	// every geometry node of a .max file is built, also those the shape export does not write: the view shows them when
	// its filter says so (View > Show), without loading the file again
	NLMTLDOC::SDocumentOptions documentOptions;
	documentOptions.AllGeometryNodes = true;
	m_Documents->setOptions(documentOptions);
	m_Session.reset(new CDocumentSessionBinding(m_Documents.get()));
	m_Window.reset(new CMainWindow(settings, driver));
	m_Window->setSession(m_Session.get());
	m_Window->controller()->setProjectResolver(this);
	// the panoply colors of the view: the panoply settings of the session's project
	m_Window->controller()->setPanoplySource([this]() { return m_Documents->panoplySettings(); });
	// a probe cache that cannot be written is said once, in the status bar and the log, as the thumbnail cache is:
	// the results are kept in memory and the files are checked again at every start
	CMainWindow *window = m_Window.get();
	connect(m_Documents.get(), &NLMTLDOC::CSession::probeCacheProblem, window, [window](const QString &message) { window->showError(message); });
	// settings that could not be used are said where they are seen, and logged (a program of the
	// window system has no console for qWarning)
	const QStringList settingProblems = settings->takeProblems();
	for (int i = 0; i < settingProblems.size(); ++i)
	{
		qWarning("%s", qPrintable(settingProblems[i]));
		// (the setting it had by default is used in its place)
		m_Window->showMessage(ProblemWarning, QString(), settingProblems[i], settingProblems[i]);
	}
}

CEditorApp::~CEditorApp()
{
	// everything that can stop is told to first: the lightmap calculations (a collection that holds the shared
	// shape build lets go of it between two nodes, so a load that waits for it goes on at once); then a load in a
	// thread of its own runs to its end (it builds shapes with NeL while the window would destroy its view and
	// driver); then the window waits for the calculations' threads and lets go of the session's documents
	if (m_Window && m_Window->controller())
		m_Window->controller()->lightmaps()->cancelAll();
	if (m_Documents)
		m_Documents->waitForLoadThreads();
	if (m_Window && m_Window->controller())
		m_Window->controller()->setProjectResolver(nullptr);
	m_Window.reset();
	m_Session.reset();
	m_Documents.reset();
}

bool CEditorApp::useStatedProject(const CProject &project, QString *error)
{
	m_Stated = project;
	if (!project.isValid())
	{
		const QString message = project.problem();
		m_Window->showError(message);
		if (error)
			*error = message;
		return false;
	}
	return useProject(project, error);
}

bool CEditorApp::openFile(const QString &path, QString *error)
{
	QString reason;
	const bool ok = m_Window->openFile(path, reason);
	if (error)
		*error = reason;
	return ok;
}

bool CEditorApp::checkFile(const QString &file, QString &reason)
{
	// a stated project holds every file of the run; else the file says which project it is in
	if (m_Stated.isStated())
		return m_Stated.admits(file, reason);
	const CProject project = CProject::ofFile(file);
	if (!project.isValid())
	{
		reason = project.problem();
		return false;
	}
	return true;
}

bool CEditorApp::useProjectOf(const QString &file, QString &error)
{
	const CProject project = m_Stated.isStated() ? m_Stated : CProject::ofFile(file);
	if (!project.isValid())
	{
		error = project.problem();
		return false;
	}
	// the project in use: nothing changes
	if (project.sameAs(m_Window->project()) && m_Documents->initialised())
		return true;
	return useProject(project, &error);
}

bool CEditorApp::useProject(const CProject &project, QString *error)
{
	QString sessionError;
	const bool ok = m_Documents->useProject(project.root(), project.graphics(), &sessionError);
	// the thumbnails, the window's title and status line follow; nothing of the project before stays
	m_Window->controller()->forgetThumbnails();
	m_Window->setProject(ok ? project : CProject());
	if (!ok)
	{
		const QString message = QString("The models of %1 cannot be opened: %2")
		                            .arg(QDir::toNativeSeparators(project.graphics()), sessionError.isEmpty() ? QString("the project cannot be used, and no reason was given.") : sessionError);
		m_Window->showError(message);
		if (error)
			*error = message;
		return false;
	}
	// what the build workspace lacks is said above the view when a texture of the scene is not found (textureFolderNotice)
	for (const QString &problem : m_Documents->textureFolderErrors())
		nlinfo("Material editor: %s", problem.toUtf8().constData());
	return true;
}
