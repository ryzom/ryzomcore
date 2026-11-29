/**
 * \file editor_app.h
 * \brief The editor as the program runs it: the document model's session over the project, its
 * binding for the window, and the window.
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
 * document model (NLMTLDOC::CSession: the project's path rules, the probe child, the open
 * documents), its binding to the panels (CDocumentSessionBinding) and the window bound to it.
 *
 * A project chosen in the window (File > Recent Roots) goes through useProject(): the open models
 * are closed first (the unsaved ones after the closing question), then the session uses the new
 * project's folders.
 */
class CEditorApp : public QObject
{
	Q_OBJECT

public:
	CEditorApp(CEditorSettings *settings, TViewportDriver driver, QObject *parent = nullptr);
	~CEditorApp() override;

	CMainWindow *window() const { return m_Window.get(); }
	NLMTLDOC::CSession *documents() const { return m_Documents.get(); }
	CDocumentSessionBinding *session() const { return m_Session.get(); }

	/// Closes the open models (asking about the unsaved ones as on closing the window; false when the
	/// answer is Cancel or saving failed), then makes the session and the window use the project. A
	/// project the document model cannot use is shown in the window with the reason (false).
	bool useProject(const CProject &project, QString *error = nullptr);

private:
	std::unique_ptr<NLMTLDOC::CSession> m_Documents;
	std::unique_ptr<CDocumentSessionBinding> m_Session;
	std::unique_ptr<CMainWindow> m_Window;
};

#endif // NL_MATERIAL_EDITOR_EDITOR_APP_H
