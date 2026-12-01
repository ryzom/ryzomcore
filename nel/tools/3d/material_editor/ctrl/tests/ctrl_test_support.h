/**
 * \file ctrl_test_support.h
 * \brief What the tests of the control endpoint share: the registry of the tests, the editor of the
 * integration tests with its endpoint and a client on a thread of its own, programs started for a
 * test (killed when it ends), an MCP client of nel_mcp, and checks of pictures.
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

#ifndef NL_MATERIAL_EDITOR_CTRL_TEST_SUPPORT_H
#define NL_MATERIAL_EDITOR_CTRL_TEST_SUPPORT_H

#include <QImage>
#include <QProcess>
#include <QString>
#include <QStringList>

#include <nel/misc/json.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "ctrl_test_client.h"
#include "editor_settings.h"
#include "integration_support.h"

namespace NLMTLCTRL {
class CEditorCtrl;
}

/// The registry of the endpoints of the tests (NEL_CTRL_REGISTRY): a folder of the build tree, so the
/// tests never meet the user's running clients and editors. Set for the test process and its children.
QString testRegistry();
/// An endpoint name that no other test of this run, nor a run at the same time, takes
std::string uniqueName(const char *prefix);

/// JSON from text, for the arguments of calls
NLMISC::CJsonValue json(const char *text);

/// The width and height of a PNG picture from its header; false when the bytes are not one
bool pngSize(const std::string &bytes, int &width, int &height);
QImage decodeImage(const std::string &bytes);

/**
 * The editor of the integration tests (CEditorFixture: the real session and window on the offscreen
 * platform, the view drawing into a hidden window) with its control endpoint. The steps of a test
 * run on a thread of their own with a client connected over the pipe, while the test's thread runs
 * the event loop: the steps reach the editor through the endpoint only, as a tool does, and a dialog
 * an input opens runs its loop as it would in the program.
 */
class CCtrlFixture
{
public:
	/// trustedContent: the endpoint is started as --ctrl-trusted starts it
	explicit CCtrlFixture(bool trustedContent = true);
	~CCtrlFixture();

	CEditorFixture Editor;

	NLMTLCTRL::CEditorCtrl *ctrl() const { return m_Ctrl.get(); }
	const std::string &name() const { return m_Name; }

	/// Uses the project (stateProject: as --root states it, else the project follows the files opened), shows the
	/// window, starts the endpoint
	bool start(QString &error, bool stateProject = true);
	/// Runs the steps with a client connected; returns when they ended (or after timeoutMs, failing)
	void run(const std::function<void(CCtrlTestClient &client)> &steps, int timeoutMs = 240000);

private:
	bool m_TrustedContent;
	std::string m_Name;
	/// The settings the window writes, read through a store of the same file
	QSettings m_Store;
	CEditorSettings m_Settings;
	std::unique_ptr<NLMTLCTRL::CEditorCtrl> m_Ctrl;
};

/// Whether a process runs, and killing it: for the programs a program started for a test
bool processRunning(uint32 pid);
void killProcess(uint32 pid);

/// A program started for a test, with the registry of the tests; killed when the object goes, however
/// the test ends.
class CChildProcess
{
public:
	~CChildProcess();
	bool start(const QString &program, const QStringList &arguments, const QString &workingDirectory, QString &error);
	QProcess &process() { return m_Process; }
	/// Waits for it to end by itself; false (and it is killed) when it did not in time
	bool waitEnded(int timeoutMs);

private:
	QProcess m_Process;
};

/// The editor started as a program, --offscreen, on a project, listening under a name
bool startEditor(CChildProcess &child, const QString &project, const QString &settings, const std::string &name, bool trustedContent, QString &error,
    const QStringList &more = QStringList());

/// nel_mcp over its standard input and output, speaking MCP
class CMcpClient
{
public:
	~CMcpClient();
	bool start(const QString &profile, QString &error);
	/// A request and its response (the JSON-RPC message), within timeoutMs; null with the error
	NLMISC::CJsonValue request(const std::string &method, const NLMISC::CJsonValue &params, int timeoutMs, std::string &error);

	struct STool
	{
		bool Answered = false;
		bool IsError = false;
		std::string Text;
		/// The pictures of the result: mime type and the bytes
		std::vector<std::pair<std::string, std::string>> Images;
		NLMISC::CJsonValue Response;
		std::string Error;
	};
	STool tool(const std::string &name, const NLMISC::CJsonValue &arguments, int timeoutMs = 90000);
	/// The JSON of a tool result whose text is JSON and a line of the instance after it
	static NLMISC::CJsonValue resultJson(const STool &tool);

	QProcess &process() { return m_Child.process(); }

private:
	CChildProcess m_Child;
	int m_Next = 0;
	QByteArray m_Buffer;
};

#endif // NL_MATERIAL_EDITOR_CTRL_TEST_SUPPORT_H
