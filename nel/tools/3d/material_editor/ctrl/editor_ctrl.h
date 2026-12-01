/**
 * \file editor_ctrl.h
 * \brief The control endpoint of the NeL Material Editor (--ctrl-listen): a tool on the same machine
 * (nel_mcp, a test) drives and inspects the editor through it, as the game client is driven.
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

#ifndef NL_MATERIAL_EDITOR_EDITOR_CTRL_H
#define NL_MATERIAL_EDITOR_EDITOR_CTRL_H

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <nel/misc/json.h>

#include "ui/edit_interfaces.h"
#include "ui/material_rollouts.h"

#include <memory>

class CEditorApp;
class CEditorSettings;
class CMainWindow;
class CSessionController;
class QWidget;

namespace NLMISC {
class CCtrlEndpoint;
}

namespace NLMTLDOC {
class CDocument;
class CSession;
}

namespace NLMTLCTRL {

/// How the endpoint was asked for on the command line.
struct SCtrlOptions
{
	/// The name of the endpoint (letters, digits, '_', '-', '.')
	QString Name;
	/// --ctrl-trusted: the files of the project come from authors the user trusts, so the privileged methods run (see
	/// README.md, "Trusted content")
	bool TrustedContent = false;
	/// --offscreen: no window of the editor is on a screen; nothing outside the window is started
	bool Offscreen = false;
	/// The log file of the run, for the record; may be empty
	QString LogPath;
};

/**
 * The endpoint of the editor: an NLMISC::CCtrlEndpoint with the editor's methods (app, project,
 * doc, material, view, ui), its state and its events.
 *
 * Everything runs on the GUI thread: the endpoint is served from a timer of the Qt event loop, also
 * while a dialog of the window runs its own loop. Methods never wait on the GUI thread: what takes
 * long (a load) is a call that answers later, from a poll; input for the widgets is delivered from
 * the event loop after the call that asked for it, so a dialog it opens runs outside the endpoint's
 * update and the endpoint keeps answering meanwhile.
 *
 * Nothing of it exists without --ctrl-listen: the program creates it after the window and the
 * session exist and stops it once the event loop has ended.
 */
class CEditorCtrl : public QObject
{
	Q_OBJECT

public:
	/// The interval of the timer that serves the endpoint, in milliseconds.
	static const int PumpInterval = 5;

	CEditorCtrl(CEditorApp *app, CEditorSettings *settings, QObject *parent = nullptr);
	~CEditorCtrl() override;

	/// Listens and writes the record. False with the error; the endpoint is not there then.
	bool start(const SCtrlOptions &options, QString &error);
	/// Answers what is still open with the reason and stops listening.
	void stop(const QString &reason);
	bool isStarted() const;

	NLMISC::CCtrlEndpoint *endpoint() const { return m_Endpoint.get(); }
	const SCtrlOptions &options() const { return m_Options; }
	/// Whether what the editor shows (the files of the project) comes from authors the user trusts (--ctrl-trusted): while
	/// it does not, the content could steer a session that reads it, so the endpoint refuses its privileged methods and
	/// gives nothing of the machine beyond the project. It says nothing of whoever opens the endpoint.
	bool isContentTrusted() const { return m_Options.TrustedContent; }

	CEditorApp *app() const { return m_App; }
	CMainWindow *window() const;
	CSessionController *controller() const;
	IDocumentSession *session() const;
	NLMTLDOC::CSession *documents() const;
	CEditorSettings *settings() const { return m_Settings; }

	/// The view frames drawn since the start, as every answer carries it
	quint64 frame() const { return m_Frame; }

	/// An event for the tools that follow the editor (ctrl.events).
	void addEvent(const char *kind, const NLMISC::CJsonValue &data);

	/// The modal dialog that takes the input now, or null
	static QWidget *modalDialog();
	/// "<title> (<class>)" of a widget, for messages
	static QString describe(const QWidget *widget);

	/// Input of the endpoint is being delivered to the widgets: what a widget does from it (a program
	/// it would start outside the window) is the endpoint's doing.
	bool isInjecting() const { return m_Injecting > 0; }
	class CInjectScope
	{
	public:
		explicit CInjectScope(CEditorCtrl &ctrl);
		~CInjectScope();

	private:
		CEditorCtrl &m_Ctrl;
	};

	/// The load of a file that failed last: its count of failures goes up by one at each failure.
	int failureCount(const QString &path) const;
	QString failureReason(const QString &path) const;

	/// Closes the window once the answer of the call that asked is out; discard drops the unsaved edits
	/// (the question on closing answers Discard), else the window closes only without any.
	void requestQuit(const QString &reason, bool discard);
	bool isQuitting() const { return !m_ExitReason.isEmpty(); }
	/// Why the event loop ended, for the record; empty when nothing asked
	const QString &exitReason() const { return m_ExitReason; }

signals:
	/// The window closed for requestQuit(): the program ends its event loop.
	void quitRequested();

private:
	class CChooser;

	void tick();
	void publishState();
	void trackDialogs();
	void trackSelection();
	void trackStatus();
	void watchDocument(IEditorDocument *document);
	void watchDocModel(NLMTLDOC::CDocument *document);
	QString documentKey(const QString &path) const;

	CEditorApp *m_App;
	CEditorSettings *m_Settings;
	SCtrlOptions m_Options;
	std::unique_ptr<NLMISC::CCtrlEndpoint> m_Endpoint;
	std::unique_ptr<CChooser> m_Chooser;
	QTimer m_Pump;
	quint64 m_Frame = 0;
	int m_Injecting = 0;
	QString m_ExitReason;

	// what the events report changes of
	QHash<QString, int> m_Failures;
	QHash<QString, QString> m_FailureReasons;
	QList<QPointer<QWidget>> m_Dialogs;
	QPointer<IEditorDocument> m_Active;
	bool m_ActiveKnown = false;
	TMaterialId m_Selected = 0;
	QString m_Error;
	QString m_Hint;
	/// The last state of the landscape lighting an event was sent for.
	QString m_LandscapeLightingState;
	QString m_ProjectKey;
	/// What the last panoply_changed event said.
	QString m_PanoplyKey;
};

} // namespace NLMTLCTRL

#endif // NL_MATERIAL_EDITOR_EDITOR_CTRL_H
