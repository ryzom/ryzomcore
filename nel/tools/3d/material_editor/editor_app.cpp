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

#include "editor_app.h"
#include "editor_settings.h"
#include "ui/document_binding.h"
#include "ui/main_window.h"
#include "ui/session_controller.h"

#include "doc/document.h"
#include "doc/session.h"

CEditorApp::CEditorApp(CEditorSettings *settings, TViewportDriver driver, QObject *parent)
    : QObject(parent)
    , m_Documents(new NLMTLDOC::CSession())
{
	m_Session.reset(new CDocumentSessionBinding(m_Documents.get()));
	m_Window.reset(new CMainWindow(settings, driver));
	m_Window->setSession(m_Session.get());
	// settings that could not be used are said where they are seen, and logged (a program of the
	// window system has no console for qWarning)
	const QStringList settingProblems = settings->takeProblems();
	for (int i = 0; i < settingProblems.size(); ++i)
	{
		qWarning("%s", qPrintable(settingProblems[i]));
		m_Window->showError(settingProblems[i]);
	}
	connect(m_Window.get(), &CMainWindow::projectRequested, this, [this](const QString &root) {
		QString error;
		if (!useProject(CProject::discover(QString(), root, QString()), &error) && !error.isEmpty())
			m_Window->showError(error);
	});
}

CEditorApp::~CEditorApp()
{
	// a load in a thread of its own ends first: it builds shapes with NeL while the window would destroy
	// its view and driver; then the window lets go of the session's documents before they go
	if (m_Documents)
		m_Documents->waitForLoadThreads();
	m_Window.reset();
	m_Session.reset();
	m_Documents.reset();
}

bool CEditorApp::useProject(const CProject &project, QString *error)
{
	if (!m_Documents->documents().empty())
	{
		CSessionController *controller = m_Window->controller();
		if (controller && !controller->confirmClose())
		{
			if (error)
				*error = "The other project was not opened: the models of this one have unsaved edits.";
			return false;
		}
		const std::vector<NLMTLDOC::CDocument *> open = m_Documents->documents();
		for (NLMTLDOC::CDocument *document : open)
			m_Documents->close(document);
	}

	QString sessionError;
	bool ok = true;
	if (project.canBrowse() && !m_Documents->useProject(project.root(), project.graphics(), &sessionError))
	{
		ok = false;
		if (sessionError.isEmpty())
			sessionError = "The document model cannot use the project.";
	}
	m_Window->setProject(project);
	if (!project.canBrowse())
	{
		if (error)
			*error = project.problem();
		return false;
	}
	if (!ok)
	{
		const QString message = QString("The models of %1 cannot be opened: %2").arg(QDir::toNativeSeparators(project.graphics()), sessionError);
		m_Window->showError(message);
		if (error)
			*error = message;
		return false;
	}
	// what nel.cfg lacks is said once; the models still open, their textures found by path only
	const QStringList problems = m_Documents->textureFolderErrors();
	if (!problems.isEmpty())
		m_Window->showError(problems.join("\n"));
	return true;
}
