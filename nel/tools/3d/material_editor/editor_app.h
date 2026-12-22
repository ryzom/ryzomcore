/**
 * \file editor_app.h
 * \brief The editor as the program runs it: the document model's session, its binding for the window,
 * the window, and the project of the files that are opened.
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

#ifndef NL_MATERIAL_EDITOR_EDITOR_APP_H
#define NL_MATERIAL_EDITOR_EDITOR_APP_H

#include "project.h"
#include "ui/session_controller.h"
#include "viewport/viewport_options.h"

#include <QObject>
#include <QString>

#include <memory>

class CDocumentSessionBinding;
class CEditorSettings;
class CMainWindow;

namespace NLMTLDOC {
class CSession;
}

/**
 * What main() builds, and what the integration tests build the same way: the session of the
 * document model (NLMTLDOC::CSession: the project's path rules, the probe child, the scene), its
 * binding to the panels (CDocumentSessionBinding) and the window bound to it.
 *
 * The project follows the file that is opened (IProjectResolver of the window's controller): the
 * project root of a file is the nearest folder above it that holds '.nel'; when it is another one than
 * the project in use, the session takes it as a whole once the scene before is closed (its path rules,
 * the build workspace with its texture folders, the key of the probe's results), the window shows it (the title bar, the
 * status line), and the thumbnails of the Select Texture dialog are the new project's. A project the
 * command line states (--root, --graphics; useStatedProject) holds for every file of the run instead,
 * and a file outside it is refused.
 */
class CEditorApp : public QObject, public IProjectResolver
{
	Q_OBJECT

public:
	CEditorApp(CEditorSettings *settings, TViewportDriver driver, QObject *parent = nullptr);
	~CEditorApp() override;

	CMainWindow *window() const { return m_Window.get(); }
	NLMTLDOC::CSession *documents() const { return m_Documents.get(); }
	CDocumentSessionBinding *session() const { return m_Session.get(); }

	/// The project the command line states (--root, --graphics) for every file of the run: the session and
	/// the window use it now. False, with the reason, when it cannot be used (the window says so too).
	bool useStatedProject(const CProject &project, QString *error = nullptr);
	/// The project stated on the command line; not valid when the project follows the files.
	const CProject &statedProject() const { return m_Stated; }
	/// Opens a file as File > Open does (the project of the file, the question about the unsaved edits of
	/// the scene before); false with the reason.
	bool openFile(const QString &path, QString *error = nullptr);

	// IProjectResolver
	bool checkFile(const QString &file, QString &reason) override;
	bool useProjectOf(const QString &file, QString &error) override;

private:
	/// The session and the window use a project (none open in the session).
	bool useProject(const CProject &project, QString *error);

	std::unique_ptr<NLMTLDOC::CSession> m_Documents;
	std::unique_ptr<CDocumentSessionBinding> m_Session;
	std::unique_ptr<CMainWindow> m_Window;
	CProject m_Stated;
};

#endif // NL_MATERIAL_EDITOR_EDITOR_APP_H
