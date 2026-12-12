/**
 * \file main.cpp
 * \brief The NeL Material Editor: edits the NeL materials of the models in the graphics folder of a
 * project.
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
#include <QApplication>
#include <QDir>
#include <QFont>
#include <QSettings>
#include <QTimer>

#include <locale.h>

#include "app_log.h"
#include "command_line.h"
#include "ctrl/editor_ctrl.h"
#include "doc/probe.h"
#include "viewport/zone_light_preview.h"
#include "doc/session.h"
#include "doc/user_folders.h"
#include "editor_app.h"
#include "editor_settings.h"
#include "icons.h"
#include "project.h"
#include "script_runner.h"
#include "theme.h"
#include "ui/main_window.h"
#include "viewport/viewport_widget.h"

#include <nel/3d/driver.h>
#include <nel/misc/app_context.h>
#include <nel/misc/debug.h>
#include <nel/misc/path.h>

#include <cstdio>
#include <memory>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#ifdef Q_OS_WIN
// Large scenes are heavy to draw: on a computer with two graphics cards the editor asks for the fast one, as the
// client (client.cpp) and the configuration tools do. They are read from the exports of the executable itself.
extern "C"
{
	__declspec(dllexport) DWORD NvOptimusEnablement = 0x00000001;
	__declspec(dllexport) DWORD AmdPowerXpressRequestHighPerformance = 0x00000001;
}
#endif

namespace {

/// The editor is a program without a console; what its command line modes print goes to the console
/// of the shell that started it, unless the output is redirected already (a parent process, a test).
void attachParentConsole()
{
#ifdef Q_OS_WIN
	if (GetFileType(GetStdHandle(STD_OUTPUT_HANDLE)) != FILE_TYPE_UNKNOWN)
		return;
	if (AttachConsole(ATTACH_PARENT_PROCESS))
	{
		FILE *stream = nullptr;
		freopen_s(&stream, "CONOUT$", "w", stdout);
		freopen_s(&stream, "CONOUT$", "w", stderr);
	}
#endif
}

void printLine(FILE *stream, const QString &text)
{
	attachParentConsole();
	fprintf(stream, "%s\n", text.toUtf8().constData());
	fflush(stream);
}

int writeIcons(const QString &directory)
{
	// the PNG sizes the .ico of the executable is packed from
	for (int size : { 16, 20, 24, 32, 40, 48, 64, 128, 256 })
	{
		const QString path = QDir(directory).filePath(QString("nl_material_editor_%1.png").arg(size));
		if (!Icons::appPixmap(size).save(path, "PNG"))
		{
			printLine(stderr, QString("Cannot write '%1'.").arg(QDir::toNativeSeparators(path)));
			return 1;
		}
	}
	return 0;
}

/// The caches keep their bounds: what is too old, then the oldest past their size, go at each start (in the log).
void evictCaches()
{
	evictZoneLightCache();
	const QDateTime now = QDateTime::currentDateTime();
	// the staging folders of Save As glTF that an editor that stopped left
	const QString saveAs = NLMTLDOC::saveAsCacheFolder();
	const NLMTLDOC::SCacheEviction staged = NLMTLDOC::evictFolders(saveAs, NLMTLDOC::CacheFolderDays, now);
	if (staged.Removed)
		nlinfo("Material editor: %d folders of Save As glTF older than %d day (%lld bytes) left by an editor that stopped are removed from '%s'", staged.Removed,
		    NLMTLDOC::CacheFolderDays, (long long)staged.RemovedBytes, saveAs.toUtf8().constData());
	for (const QString &folder : staged.Errors)
		nlwarning("Material editor: the folder of Save As glTF '%s' cannot be removed", folder.toUtf8().constData());
	const struct
	{
		const char *Name;
		QString Folder;
		QRegularExpression Names;
		qint64 Bytes;
	} caches[] = {
		{ "probe cache", NLMTLDOC::probeCacheFolder(), NLMTLDOC::probeCacheNames(), NLMTLDOC::ProbeCacheBytes },
		{ "thumbnail cache", NLMTLDOC::thumbnailCacheFolder(), NLMTLDOC::thumbnailCacheNames(), NLMTLDOC::ThumbnailCacheBytes },
	};
	for (const auto &cache : caches)
	{
		const NLMTLDOC::SCacheEviction done = NLMTLDOC::evictCache(cache.Folder, cache.Names, cache.Bytes, NLMTLDOC::CacheFileDays, now);
		if (done.Removed)
			nlinfo("Material editor: the %s '%s' let go of %d files (%lld bytes) older than %d days or past %lld bytes; %d files (%lld bytes) stay",
			    cache.Name, cache.Folder.toUtf8().constData(), done.Removed, (long long)done.RemovedBytes, NLMTLDOC::CacheFileDays,
			    (long long)cache.Bytes, done.Kept, (long long)done.KeptBytes);
		for (const QString &file : done.Errors)
			nlwarning("Material editor: the %s file '%s' cannot be removed; the cache stays larger than its bound until it can", cache.Name,
			    file.toUtf8().constData());
	}
}

} // namespace

int main(int argc, char *argv[])
{
	NLMISC::CApplicationContext applicationContext;

	// the platform is chosen when the application is made
	if (hasOffscreenArgument(argc, argv))
	{
		qputenv("QT_QPA_PLATFORM", "offscreen");
#ifdef Q_OS_WIN
		// the offscreen platform finds no font by itself: the system's, so that the pictures of a
		// script can be read
		if (qEnvironmentVariableIsEmpty("QT_QPA_FONTDIR"))
			qputenv("QT_QPA_FONTDIR", qgetenv("SystemRoot") + "\\Fonts");
#endif
	}
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
	// the offscreen screen of Qt 5 has 100 dpi, the one of Qt 6 has 96: at 96 the window and its pictures are those of a
	// display at 100 percent (scaled by QT_SCALE_FACTOR only), as with Qt 6
	if (qgetenv("QT_QPA_PLATFORM").startsWith("offscreen") && qEnvironmentVariableIsEmpty("QT_FONT_DPI"))
		qputenv("QT_FONT_DPI", "96");
	// what Qt 6 does by itself: sizes follow the display scale, 125 percent included
	QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
	QCoreApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
	QGuiApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
#endif
#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
	// the 3D view draws into a native X11 window: in a Wayland session the editor goes through XWayland, unless the user
	// chose the platform (a Qt platform of the session without native windows would leave the view empty)
	const QByteArray waylandPlatform = CViewportWidget::platformForWaylandSession(argc, argv);
	if (!waylandPlatform.isEmpty())
		qputenv("QT_QPA_PLATFORM", waylandPlatform);
#else
	const QByteArray waylandPlatform;
#endif
	// only the view has a native window
	QCoreApplication::setAttribute(Qt::AA_DontCreateNativeWidgetSiblings);

	QApplication app(argc, argv);
	// Qt takes the locale of the environment for the process (its platform themes bring GTK, which calls
	// setlocale): NeL reads the numbers of its files in words of the C locale only, and refuses a config
	// file while the numeric locale is not C (CConfigFile::load)
	setlocale(LC_NUMERIC, "C");
	QApplication::setApplicationName("NeL Material Editor");
#ifdef Q_OS_WIN
	// the offscreen platform takes the first font of the folder; the font the windows platform gives,
	// so that the pictures of a script look as the window does
	if (hasOffscreenArgument(argc, argv))
		QApplication::setFont(QFont("Segoe UI", 9));
#endif
	QApplication::setWindowIcon(Icons::app());

	SCommandLine commandLine;
	QString error;
	if (!parseCommandLine(QApplication::arguments(), commandLine, error))
	{
		printLine(stderr, error);
		return 1;
	}
	if (commandLine.Help)
	{
		printLine(stdout, commandLineUsage());
		return 0;
	}
	if (!commandLine.WriteIcon.isEmpty())
		return writeIcons(commandLine.WriteIcon);
	if (!commandLine.ZoneLight.isEmpty())
	{
		// the child process that lights the zones of the lightmap preview (viewport/zone_light_preview.h)
		return runZoneLightChild(commandLine.ZoneLight);
	}
	if (!commandLine.Probe.isEmpty())
	{
		// the child process that loads a file for the editor (doc/probe.h); it writes no log (the first
		// message would make log.log in the current folder): what it says goes to the editor through
		// its output
		NLMISC::createDebug(nullptr, false);
		attachParentConsole();
		// the editor gives the child the project it opens the file in
		const CProject project = !commandLine.Root.isEmpty() || !commandLine.Graphics.isEmpty() ? CProject::stated(commandLine.Root, commandLine.Graphics)
		                                                                                        : CProject::ofFile(commandLine.Probe);
		if (!project.isValid())
		{
			printLine(stdout, QString("%1\tfailed\t%2").arg(NLMTLDOC::ProbeLinePrefix, project.problem()));
			return NLMTLDOC::ProbeExitFailed;
		}
		return NLMTLDOC::runProbeMode(commandLine.Probe, project.root(), project.graphics(), commandLine.ProbeAllNodes);
	}

	// the per-user files (settings, log, caches): a folder named for all of them must be one, and a script run writes
	// none of them into the user's own folders
	QString userError;
	if (NLMTLDOC::userFolderNamed() && NLMTLDOC::userFolder(&userError).isEmpty())
	{
		printLine(stderr, userError);
		return 1;
	}
	if (!commandLine.Script.isEmpty() && !NLMTLDOC::userFolderNamed())
	{
		printLine(stderr, QString("A script run keeps its settings, log and caches out of the user's own folders: set %1 to the folder for them "
		                          "(a scratch folder), then run the script again.")
		                      .arg(NLMTLDOC::UserFolderVariable));
		return 1;
	}

	std::string logPath;
	std::string logError;
	const bool logged = setupApplicationLog(logPath, logError);
	if (!waylandPlatform.isEmpty())
		nlinfo("Material editor: a Wayland session; the Qt platform is '%s' (the editor set QT_QPA_PLATFORM to '%s'), as the 3D view draws into a "
		       "native X11 window, which XWayland gives",
		    QGuiApplication::platformName().toUtf8().constData(), waylandPlatform.constData());
	evictCaches();

	applyStyle();
	// the settings: the file of the command line, else the file of the named folder, else the user's own store
	const QString settingsFile = !commandLine.Settings.isEmpty() ? commandLine.Settings : NLMTLDOC::userSettingsFile();
	QSettings *store = settingsFile.isEmpty() ? CEditorSettings::createUserStore(&app) : new QSettings(settingsFile, QSettings::IniFormat, &app);
	CEditorSettings settings(store);
	applyTheme(settings.theme());

	TViewportDriver driver = settings.driver();
	if (!commandLine.Driver.isEmpty())
		viewportDriverFromName(commandLine.Driver.toStdString(), driver);

	// the models open in this run, through the document model and its loaders
	CEditorApp editor(&settings, driver);
	CMainWindow &window = *editor.window();
	// the probe results are kept beside the thumbnails, in the editor's per-user folder
	editor.documents()->setProbeCacheFolder(NLMTLDOC::probeCacheFolder());
	// without native windows (--offscreen) the view draws into a window that is never shown, so that
	// a script can look at its frames
	if (commandLine.Offscreen)
		window.viewport()->setHiddenWindowFallback(true);
	// the driver of the view gets its diagnostic options before its display is set, with the first show of the window
	if (commandLine.UniqueProgramSources)
		window.viewport()->setDriverDiagnostics(NL3D::IDriver::DiagnosticUniqueProgramSources);
	// the project follows the files opened, unless the command line states it for the whole run
	if (!commandLine.Root.isEmpty() || !commandLine.Graphics.isEmpty())
		editor.useStatedProject(CProject::stated(commandLine.Root, commandLine.Graphics));
	if (!logged)
		window.showError(QString::fromUtf8(logError.c_str()));

	// the control endpoint, once the window and the session exist; the editor does not run without the
	// endpoint it was asked for
	std::unique_ptr<NLMTLCTRL::CEditorCtrl> ctrl;
	if (commandLine.CtrlListen)
	{
		NLMTLCTRL::SCtrlOptions options;
		options.Name = commandLine.CtrlName;
		options.TrustedContent = commandLine.CtrlTrustedContent;
		options.Offscreen = commandLine.Offscreen;
		options.LogPath = logged ? QString::fromUtf8(logPath.c_str()) : QString();
		ctrl.reset(new NLMTLCTRL::CEditorCtrl(&editor, &settings));
		if (!ctrl->start(options, error))
		{
			const QString message = QString("The control endpoint '%1' (--ctrl-listen) could not start: %2. The editor does not run without the endpoint it was "
			                                "asked for: start it with another name (--ctrl-listen=<name>) or without the option.")
			                            .arg(options.Name, error);
			nlwarning("Material editor: %s", message.toUtf8().constData());
			printLine(stderr, message);
			return 1;
		}
		QObject::connect(ctrl.get(), &NLMTLCTRL::CEditorCtrl::quitRequested, &app, []() { QApplication::exit(0); });
	}
	if (!commandLine.Open.isEmpty() && !editor.openFile(QDir::current().absoluteFilePath(commandLine.Open), &error) && !error.isEmpty())
		window.showError(error);

	if (!commandLine.Script.isEmpty())
	{
		CScriptRunner runner(&window);
		if (!runner.load(commandLine.Script, error))
		{
			printLine(stderr, error);
			return 1;
		}
		attachParentConsole();
		// laid out and painted as when shown, but never on a screen
		window.setAttribute(Qt::WA_DontShowOnScreen, true);
		window.show();
		QObject::connect(&runner, &CScriptRunner::finished, &app, [](int exitCode) { QApplication::exit(exitCode); });
		runner.start();
		const int exitCode = app.exec();
		// the closing question is the script's to answer (close-answer), never a dialog
		window.close();
		return exitCode;
	}

	window.show();
	const int exitCode = app.exec();
	if (ctrl)
		ctrl->stop(ctrl->exitReason().isEmpty() ? QString("the window was closed") : ctrl->exitReason());
	return exitCode;
}
