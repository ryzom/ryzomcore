// Ryzom Core - MMORPG Framework <https://wiki.ryzom.dev/>
// Copyright (C) 2026  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as
// published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.

// servdash_gui: the service dashboard of the quick start package as a Qt application, for
// development shards on Windows, Linux and macOS. It reads the same ini files as the Win32
// servdash and servdash_cli, shows NeL services through their console channel (--ctrl), and
// shuts the shard down when the window closes, like the original. With --mcp it is no window
// but a Model Context Protocol server on stdio over every running dashboard, for an agent.

#include "dash_server.h"
#include "dashboard.h"
#include "icons.h"
#include "mcp_server.h"
#include "shard_lock.h"
#include "view_settings.h"
#include "main_window.h"

#include <QApplication>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMessageBox>
#include <QScopedPointer>
#include <QStyleFactory>
#include <QTimer>

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

/// Whether this process runs elevated. Its pipes would still admit the processes of the user that
/// are not: a QLocalServer gives them no integrity level, as CLocalPipeListener of NeL and
/// servdash_cli give theirs.
static bool isElevated()
{
#ifdef Q_OS_WIN
	HANDLE token = nullptr;
	if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
		return false;
	TOKEN_ELEVATION elevation;
	DWORD size = 0;
	const bool elevated = GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size) && elevation.TokenIsElevated != 0;
	CloseHandle(token);
	return elevated;
#else
	return false;
#endif
}

/// `--mcp [<ini>...]`: the MCP server, without a window, until its client closes stdin.
static int runMcp(int argc, char *argv[])
{
	QCoreApplication app(argc, argv);
	QCoreApplication::setApplicationName("servdash_gui");
	QCoreApplication::setApplicationVersion("0.1.0");
	QStringList inis;
	for (int i = 1; i < argc; ++i)
	{
		const QString arg = QString::fromLocal8Bit(argv[i]);
		if (arg != "--mcp")
			inis.append(arg);
	}
	CMcpServer server;
	QObject::connect(&server, &CMcpServer::finished, &app, &QCoreApplication::quit, Qt::QueuedConnection);
	server.start(inis);
	return app.exec();
}

int main(int argc, char *argv[])
{
	for (int i = 1; i < argc; ++i)
		if (QString::fromLocal8Bit(argv[i]) == "--mcp")
			return runMcp(argc, argv);
	QApplication app(argc, argv);
	QApplication::setApplicationName("Service Dashboard");
	QApplication::setWindowIcon(Icons::app());
	// Fusion draws the same frames on every platform, where the Windows 11 style leaves text
	// edits without edges; QT_STYLE_OVERRIDE still wins. Qt 6.12 or later: the Fusion of Qt 6.2
	// drops one pixel lines at a fractional display scale.
	if (qEnvironmentVariableIsEmpty("QT_STYLE_OVERRIDE"))
		QApplication::setStyle(QStyleFactory::create("Fusion"));
	CViewSettings::instance().applyTheme();

	// --screenshot <file.png> renders the window after the services came up and closes it again;
	// with QT_QPA_PLATFORM=offscreen this checks the layout without a desktop
	QString iniPath;
	QString screenshotPath;
	QString windowSize;
	QString iconDir;
	QString typedInput;
	QString fontFamily;
	for (int i = 1; i < argc; ++i)
	{
		QString arg = QString::fromLocal8Bit(argv[i]);
		if (arg == "--screenshot" && i + 1 < argc)
			screenshotPath = QString::fromLocal8Bit(argv[++i]);
		else if (arg == "--size" && i + 1 < argc)
			windowSize = QString::fromLocal8Bit(argv[++i]);
		else if (arg == "--write-icon" && i + 1 < argc)
			iconDir = QString::fromLocal8Bit(argv[++i]);
		else if (arg == "--input" && i + 1 < argc)
			typedInput = QString::fromLocal8Bit(argv[++i]);
		else if (arg == "--font" && i + 1 < argc)
			fontFamily = QString::fromLocal8Bit(argv[++i]);
		else if (iniPath.isEmpty())
			iniPath = arg;
	}
	// --font <family> names the interface font, for the offscreen platform whose fallback picks
	// whatever family it finds first in QT_QPA_FONTDIR; the console keeps the fixed font
	if (!fontFamily.isEmpty())
	{
		QFont font = QApplication::font();
		font.setFamily(fontFamily);
		QApplication::setFont(font);
	}
	if (!iconDir.isEmpty())
	{
		// --write-icon <dir> writes the application icon as PNG files, one per size, from which
		// the .ico of the Windows executable is packed
		for (int size : { 16, 20, 24, 32, 40, 48, 64, 128, 256 })
			Icons::appPixmap(size).save(QDir(iconDir).filePath(QString("servdash_gui_%1.png").arg(size)));
		return 0;
	}
	if (iniPath.isEmpty())
		iniPath = QFileDialog::getOpenFileName(nullptr, "Open a dashboard", QString(), "Dashboard files (*.ini);;All files (*)");
	if (iniPath.isEmpty())
		return 1;

	// the ini directory is the working directory, as with the Win32 tool
	QFileInfo info(iniPath);
	if (!info.exists())
	{
		QMessageBox::critical(nullptr, "Service Dashboard", QString("Cannot find '%1'.").arg(iniPath));
		return 1;
	}
	QDir::setCurrent(info.absolutePath());

	CDashboardConfig config;
	QString error;
	if (!CDashboardConfig::read(info.absoluteFilePath(), config, error))
	{
		QMessageBox::critical(nullptr, "Service Dashboard", error);
		return 1;
	}

	// one dashboard per shard, whichever tool it is
	CShardLock lock;
	QString lockError;
	if (!lock.acquire(info.absoluteFilePath(), lockError))
	{
		QMessageBox::critical(nullptr, "Service Dashboard", lockError);
		return 1;
	}

	// shown over the window once it is up, without holding the dashboard up: a window application has no console
	QStringList warnings;
	if (isElevated())
		warnings << "servdash_gui runs elevated, and is not meant to: Qt cannot give its pipes the integrity level of an elevated process, so the "
		            "processes of this user that are not elevated can still reach its endpoints and the services it starts. Start it from a "
		            "shell that is not elevated.";

	CDashboard dashboard(config);
	// the dashboard serves its clients (the servdash_cli terminal, the MCP servers of both tools) on
	// a local endpoint and registers it, so one set of tools reaches a window and a daemon alike;
	// the goodbye goes out before the window closes, which is why this connects first
	CDashServer server(&dashboard, info.absoluteFilePath());
	QString serverError;
	if (!server.listen(serverError))
		warnings << serverError + ". The dashboard runs, but servdash_cli --list, servdash_cli and the MCP servers do not reach it.";
	QObject::connect(&dashboard, &CDashboard::allStopped, &server, &CDashServer::sendBye);
	CMainWindow window(&dashboard);
	QObject::connect(&server, &CDashServer::shutdownRequested, &window, &QWidget::close);
	if (!windowSize.isEmpty())
	{
		// --size WxH for the screenshot mode
		QStringList parts = windowSize.split('x');
		if (parts.size() == 2)
			window.resize(parts[0].toInt(), parts[1].toInt());
	}
	window.show();
	dashboard.start();
	if (!warnings.isEmpty())
	{
		const QString text = warnings.join("\n\n");
		qWarning("%s", qPrintable(text));
		QMessageBox *box = new QMessageBox(QMessageBox::Warning, "Service Dashboard", text, QMessageBox::Ok, &window);
		box->setAttribute(Qt::WA_DeleteOnClose);
		box->setModal(false);
		box->show();
	}
	if (!screenshotPath.isEmpty())
	{
		QTimer::singleShot(5000, &window, [&window, screenshotPath, typedInput]() {
			// --input <text> types into the command line of the shown console first; a \t in it is a Tab
			if (!typedInput.isEmpty())
			{
				for (QLineEdit *edit : window.findChildren<QLineEdit *>())
				{
					if (!edit->isVisible())
						continue;
					edit->setFocus();
					for (int i = 0; i < typedInput.size(); ++i)
					{
						if (typedInput.mid(i, 2) == "\\t")
						{
							QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
							QApplication::sendEvent(edit, &tab);
							++i;
						}
						else if (typedInput.mid(i, 2) == "\\T")
						{
							QKeyEvent backtab(QEvent::KeyPress, Qt::Key_Backtab, Qt::ShiftModifier);
							QApplication::sendEvent(edit, &backtab);
							++i;
						}
						else
						{
							edit->insert(typedInput.mid(i, 1));
						}
					}
					break;
				}
			}
			window.grab().save(screenshotPath);
			window.close();
		});
	}
	return app.exec();
}
