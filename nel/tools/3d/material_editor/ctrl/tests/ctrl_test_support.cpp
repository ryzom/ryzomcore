/**
 * \file ctrl_test_support.cpp
 * \brief See ctrl_test_support.h.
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

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QProcessEnvironment>
#include <QThread>

#include "ctrl_test_support.h"

#include "ctrl/editor_ctrl.h"
#include "editor_app.h"
#include "project.h"
#include "ui/main_window.h"
#include "ui/session_controller.h"
#include "viewport/viewport_widget.h"

#include "doc/session.h"

#include <nel/misc/base64.h>
#include <nel/misc/ctrl_protocol.h>

#include <gtest/gtest.h>

#include <atomic>
#include <thread>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <signal.h>
#endif

using NLMISC::CJsonValue;

QString testRegistry()
{
	static bool s_Set = false;
	const QString dir = QDir::toNativeSeparators(QString::fromUtf8(MTLED_CTRL_REGISTRY));
	if (!s_Set)
	{
		QDir().mkpath(dir);
		qputenv("NEL_CTRL_REGISTRY", dir.toUtf8());
		s_Set = true;
		// the names of the tests are new at every run: the records of earlier runs whose process ended go
		std::vector<std::string> records;
		NLMISC::CCtrlRegistry::listRecords(dir.toStdString(), records);
		for (const std::string &path : records)
		{
			CJsonValue record;
			std::string error;
			if (!NLMISC::CCtrlRegistry::readRecord(path, record, error))
				continue;
			const uint32 pid = (uint32)record.get("pid").getInt(0);
			if (NLMISC::CCtrlRegistry::probeProcess(pid, (uint64)record.get("start_time").getInt(0)) == NLMISC::CCtrlRegistry::ProcessGone)
				QFile::remove(QString::fromStdString(path));
		}
	}
	return dir;
}

std::string uniqueName(const char *prefix)
{
	static int s_Count = 0;
	return QString("%1_%2_%3").arg(QString::fromLatin1(prefix)).arg(QCoreApplication::applicationPid()).arg(++s_Count).toStdString();
}

CJsonValue json(const char *text)
{
	CJsonValue value;
	std::string error;
	if (!value.parse(text, error))
		ADD_FAILURE() << "bad JSON in the test: " << text << ": " << error;
	return value;
}

bool pngSize(const std::string &bytes, int &width, int &height)
{
	static const char s_Signature[] = "\x89PNG\r\n\x1a\n";
	if (bytes.size() < 24 || bytes.compare(0, 8, std::string(s_Signature, 8)) != 0 || bytes.compare(12, 4, "IHDR") != 0)
		return false;
	const unsigned char *p = (const unsigned char *)bytes.data();
	width = (p[16] << 24) | (p[17] << 16) | (p[18] << 8) | p[19];
	height = (p[20] << 24) | (p[21] << 16) | (p[22] << 8) | p[23];
	return true;
}

QImage decodeImage(const std::string &bytes)
{
	return QImage::fromData((const uchar *)bytes.data(), (int)bytes.size());
}

// ---------------------------------------------------------------------------------------------
// CCtrlFixture

CCtrlFixture::CCtrlFixture(bool trustedContent)
    : m_TrustedContent(trustedContent)
    , m_Store(Editor.Project.scratch().filePath("settings.ini"), QSettings::IniFormat)
    , m_Settings(&m_Store)
{
	testRegistry();
	m_Name = uniqueName(trustedContent ? "trusted_content" : "untrusted_content");
}

CCtrlFixture::~CCtrlFixture()
{
	if (m_Ctrl)
		m_Ctrl->stop("the test ended");
	m_Ctrl.reset();
}

bool CCtrlFixture::start(QString &error, bool stateProject)
{
	if (!Editor.start(error, stateProject, QSize(1280, 800)))
		return false;
	NLMTLCTRL::SCtrlOptions options;
	options.Name = QString::fromStdString(m_Name);
	options.TrustedContent = m_TrustedContent;
	options.Offscreen = true;
	m_Ctrl.reset(new NLMTLCTRL::CEditorCtrl(Editor.app(), &m_Settings));
	return m_Ctrl->start(options, error);
}

void CCtrlFixture::run(const std::function<void(CCtrlTestClient &client)> &steps, int timeoutMs)
{
	std::atomic<bool> done(false);
	const std::string name = m_Name;
	std::thread worker([&steps, &done, name]() {
		CCtrlTestClient client;
		std::string error;
		if (client.connect(name, error))
			steps(client);
		else
			ADD_FAILURE() << "the client did not connect: " << error;
		done = true;
	});
	QElapsedTimer timer;
	timer.start();
	bool late = false;
	// the event loop of the editor runs here; the steps end by themselves, as every wait of theirs is bounded
	while (!done)
	{
		QApplication::processEvents(QEventLoop::AllEvents, 10);
		QThread::msleep(1);
		if (!late && timer.elapsed() > timeoutMs)
		{
			ADD_FAILURE() << "the steps did not end within " << timeoutMs << " ms";
			late = true;
		}
	}
	worker.join();
}

// ---------------------------------------------------------------------------------------------
// Processes

bool processRunning(uint32 pid)
{
	return pid != 0 && NLMISC::CCtrlRegistry::getProcessStartTime(pid) != 0;
}

void killProcess(uint32 pid)
{
	if (pid == 0)
		return;
#ifdef Q_OS_WIN
	HANDLE process = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, (DWORD)pid);
	if (process != NULL)
	{
		TerminateProcess(process, 9);
		WaitForSingleObject(process, 5000);
		CloseHandle(process);
	}
#else
	kill((pid_t)pid, SIGKILL);
#endif
}

CChildProcess::~CChildProcess()
{
	if (m_Process.state() != QProcess::NotRunning)
	{
		m_Process.kill();
		m_Process.waitForFinished(5000);
	}
}

bool CChildProcess::start(const QString &program, const QStringList &arguments, const QString &workingDirectory, QString &error)
{
	QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
	environment.insert("QT_QPA_PLATFORM", "offscreen");
	environment.insert("NL_REPORT_TOOL", "0");
	environment.insert("NEL_CTRL_REGISTRY", testRegistry());
	m_Process.setProcessEnvironment(environment);
	m_Process.setWorkingDirectory(workingDirectory);
	m_Process.start(program, arguments);
	if (!m_Process.waitForStarted(30000))
	{
		error = QString("'%1' did not start: %2").arg(program, m_Process.errorString());
		return false;
	}
	return true;
}

bool CChildProcess::waitEnded(int timeoutMs)
{
	if (m_Process.state() == QProcess::NotRunning)
		return true;
	if (m_Process.waitForFinished(timeoutMs))
		return true;
	m_Process.kill();
	m_Process.waitForFinished(5000);
	return false;
}

bool startEditor(CChildProcess &child, const QString &project, const QString &settings, const std::string &name, bool trustedContent, QString &error, const QStringList &more)
{
	QStringList arguments;
	arguments << "--offscreen"
	          << "--root=" + project << "--settings=" + settings << "--ctrl-listen=" + QString::fromStdString(name);
	if (trustedContent)
		arguments << "--ctrl-trusted";
	arguments << more;
	return child.start(MTLED_EDITOR_EXE, arguments, project, error);
}

// ---------------------------------------------------------------------------------------------
// CMcpClient

CMcpClient::~CMcpClient()
{
	if (m_Child.process().state() != QProcess::NotRunning)
	{
		// the end of its input ends the server
		m_Child.process().closeWriteChannel();
		m_Child.waitEnded(10000);
	}
}

bool CMcpClient::start(const QString &profile, QString &error)
{
#ifdef MTLED_NEL_MCP_EXE
	return m_Child.start(MTLED_NEL_MCP_EXE, QStringList() << "--profile=" + profile, QFileInfo(profile).absolutePath(), error);
#else
	Q_UNUSED(profile);
	error = "nel_mcp is not built in this tree";
	return false;
#endif
}

CJsonValue CMcpClient::request(const std::string &method, const CJsonValue &params, int timeoutMs, std::string &error)
{
	const int id = ++m_Next;
	CJsonValue message = CJsonValue::object();
	message.set("jsonrpc", "2.0");
	message.set("id", (sint32)id);
	message.set("method", method);
	message.set("params", params.isNull() ? CJsonValue::object() : params);
	QProcess &process = m_Child.process();
	process.write(QByteArray::fromStdString(message.toString() + "\n"));
	process.waitForBytesWritten(5000);
	QElapsedTimer timer;
	timer.start();
	while (timer.elapsed() < timeoutMs)
	{
		m_Buffer += process.readAllStandardOutput();
		for (;;)
		{
			const int end = m_Buffer.indexOf('\n');
			if (end < 0)
				break;
			const QByteArray line = m_Buffer.left(end);
			m_Buffer.remove(0, end + 1);
			CJsonValue response;
			std::string parseError;
			if (!response.parse(line.toStdString(), parseError))
			{
				error = "nel_mcp wrote what is not JSON: " + parseError;
				return CJsonValue();
			}
			if (response.get("id").getInt(-1) == id)
				return response;
		}
		if (process.state() == QProcess::NotRunning)
		{
			error = "nel_mcp ended: " + QString::fromUtf8(process.readAllStandardError()).toStdString();
			return CJsonValue();
		}
		process.waitForReadyRead(20);
	}
	error = NLMISC::toString("nel_mcp did not answer %s within %d ms", method.c_str(), timeoutMs);
	return CJsonValue();
}

CMcpClient::STool CMcpClient::tool(const std::string &name, const CJsonValue &arguments, int timeoutMs)
{
	STool result;
	CJsonValue params = CJsonValue::object();
	params.set("name", name);
	params.set("arguments", arguments.isNull() ? CJsonValue::object() : arguments);
	result.Response = request("tools/call", params, timeoutMs, result.Error);
	if (result.Response.isNull())
		return result;
	if (result.Response.has("error"))
	{
		result.Error = result.Response.get("error").get("message").getString();
		return result;
	}
	result.Answered = true;
	const CJsonValue &r = result.Response.get("result");
	result.IsError = r.get("isError").getBool(false);
	const CJsonValue &content = r.get("content");
	for (uint i = 0; i < content.size(); ++i)
	{
		const CJsonValue &item = content.at(i);
		if (item.get("type").getString() == "text")
		{
			result.Text += (result.Text.empty() ? "" : "\n") + item.get("text").getString();
		}
		else if (item.get("type").getString() == "image")
		{
			std::string bytes;
			bytes = NLMISC::base64::decode(item.get("data").getString());
			result.Images.push_back(std::make_pair(item.get("mimeType").getString(), bytes));
		}
	}
	return result;
}

CJsonValue CMcpClient::resultJson(const STool &tool)
{
	// the result, then a line with the instance, its frame, the time and the state
	const std::string::size_type end = tool.Text.rfind("\n[");
	CJsonValue value;
	std::string error;
	value.parse(end == std::string::npos ? tool.Text : tool.Text.substr(0, end), error);
	return value;
}
