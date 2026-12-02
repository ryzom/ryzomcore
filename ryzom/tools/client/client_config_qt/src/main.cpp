// Ryzom - MMORPG Framework <http://dev.ryzom.com/projects/ryzom/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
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

#include "stdpch.h"

#include "client_config_dialog.h"
#include "localize.h"
#include "render_pages.h"
#include "system.h"

#include "client_config_common/driver_probe.h"
#include "client_config_common/localization.h"

#include "nel/misc/app_context.h"
#include "nel/misc/cmd_args.h"
#include "nel/misc/report.h"

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include <QSplashScreen>

#ifdef NL_OS_WINDOWS
#include <qt_windows.h>
#endif

#include <clocale>
#include <cstdio>

// The import macros end without a semicolon, and the formatter reads the declarations after them as their
// continuation: off up to the function
// clang-format off
#ifdef QT_STATICPLUGIN

#include <QtPlugin>

#if defined(Q_OS_WIN32)
	Q_IMPORT_PLUGIN(QWindowsIntegrationPlugin)
#elif defined(Q_OS_MAC)
	Q_IMPORT_PLUGIN(QCocoaIntegrationPlugin)
#elif defined(Q_OS_UNIX)
	Q_IMPORT_PLUGIN(QXcbIntegrationPlugin)
#endif

	// the icon of the tool is an .ico file
	Q_IMPORT_PLUGIN(QICOPlugin)

#endif

NLMISC::CCmdArgs Args;

#ifdef NL_OS_WINDOWS
// The programs that probe the 3D drivers are this program: on a computer with two graphics cards they run where the
// client runs, which exports the same (client.cpp). The client and the tools always have the same set of these.
extern "C"
{
	__declspec(dllexport) DWORD NvOptimusEnablement = 0x00000001;
	__declspec(dllexport) DWORD AmdPowerXpressRequestHighPerformance = 0x00000001;
}
#endif

namespace {

const char *const s_RenderPagesArg = "render-pages";

// --render-pages renders every page of the tool into a picture without showing it, for the developers of the tools:
// it is not in a final build, as the development features of the client are not. A player has no use for it, and
// the MFC tool starts itself on a desktop of its own for it, which is what security software looks out for.
#if !FINAL_VERSION
const char *const s_RenderLanguageArg = "render-language";
#endif

/// Shows the dialog, for the library that puts it on another virtual desktop
void showDialog(void *context)
{
	static_cast<QWidget *>(context)->show();
}

/// An error before the tool has its texts: in English, as its message says where the texts are looked for
int fail(const std::string &error)
{
	Localize::error(nullptr, QString::fromUtf8(error.c_str()), false);
	return 1;
}

}
// clang-format on

int main(int argc, char **argv)
{
	// The tool started to probe a 3D driver, by the tool that shows its pages (--probe-driver=<driver>): it starts
	// the display of the driver on a window that is never shown, writes the report of the driver to its standard
	// output, and ends. Nothing of the tool itself is started: no Qt, no window, no configuration, no log file.
	{
		std::vector<std::string> probeArguments(argv, argv + argc);
		std::string probeDriver;
		if (CLIENT_CONFIG::findDriverProbeArg(probeArguments, probeDriver))
			return CLIENT_CONFIG::runDriverProbe(probeDriver);
	}

#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
	// On a display that is scaled (125%), Qt 5 by itself draws the texts larger and leaves the sizes of the form as
	// they are, so that the texts do not fit the places the form has for them. With this the whole dialog is
	// scaled, as Qt 6 does and as the dialog units of the MFC tool do.
	QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
	QCoreApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0)
	QGuiApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
#endif
#endif

	QApplication app(argc, argv);

	// Qt sets the locale of the user on some systems, and the configuration files are read and written with the
	// numbers of the C locale
	setlocale(LC_NUMERIC, "C");

	// The arguments as Qt has them: in Unicode, and without the options Qt took for itself (-platform, -style),
	// which the letters of the options of the tool would be read into ("-platform" as the profile "latform")
	std::vector<std::string> arguments;
	arguments.push_back(QCoreApplication::applicationFilePath().toUtf8().constData());
	const QStringList qtArguments = QCoreApplication::arguments();
	for (int i = 1; i < qtArguments.size(); ++i)
		arguments.push_back(qtArguments[i].toUtf8().constData());

	// The pages rendered into pictures: nothing is shown, no message and no report window of NeL either, and
	// nothing is written where the configuration is: no log file in the directory the tool is started from, no
	// client.cfg, no lock file. This is known before anything of NeL is logged.
	bool renderOnly = false;
	for (size_t i = 1; i < arguments.size(); ++i)
	{
		std::string option = std::string("--") + s_RenderPagesArg;
		if (arguments[i] == option || arguments[i].compare(0, option.size() + 1, option + "=") == 0)
			renderOnly = true;
	}
#if FINAL_VERSION
	// not in this build: said and refused, and never taken for a start of the tool itself
	if (renderOnly)
	{
		fprintf(stderr, "--%s is not part of a final build of the tool\n", s_RenderPagesArg);
		return 1;
	}
#endif

	NLMISC::CApplicationContext applicationContext;
	NLMISC::createDebug(nullptr, !renderOnly);
	Localize::setHeadless(renderOnly);
	if (renderOnly)
		NLMISC::setReportToolEnabled(false);

	// parse command-line arguments
	Args.setDescription("Ryzom Configuration");
	CLIENT_CONFIG::addArgs(Args);
#if !FINAL_VERSION
	Args.addArg("", s_RenderPagesArg, "directory", "Render every page into a picture in this directory and quit, without showing a window and without writing a configuration");
	Args.addArg("", s_RenderLanguageArg, "code", "A language of the rendered pages, or all (default: the language of the configuration)", false);
#endif
	if (!Args.parse(arguments)) return 1;

#ifdef Q_OS_WIN
	// Every text is in the font of the system for messages and dialogs (Segoe UI, 9 points), which Qt 5 has for
	// its message boxes and item views only: its other widgets would be in the older and smaller dialog font
	QApplication::setFont(QApplication::font("QMessageBox"));
#endif

	CSystem &system = CSystem::GetInstance();
	CLIENT_CONFIG::readArgs(Args, system.Startup);

	// On another virtual desktop (--desktop) the tool has no splash screen, no window of it is ever activated, and
	// what it has to say before its dialog is there goes to the log
	bool otherDesktop = system.Startup.HasDesktop && !renderOnly;
	if (otherDesktop)
	{
		CLIENT_CONFIG::stayOffDesktopShown();
		Localize::setOtherDesktop(true);
	}

	// one configuration tool at a time, the Qt one or the MFC one
	CLIENT_CONFIG::CSingleInstance singleInstance;
	if (!renderOnly && !singleInstance.acquire())
		return 0;

	QApplication::setWindowIcon(QIcon(":/resources/client_config.ico"));
	QPixmap pixmap(":/resources/splash_screen.png");
	QSplashScreen splash(pixmap);
	if (!renderOnly && !otherDesktop)
	{
		splash.show();
		app.processEvents();
	}

	// Where client.cfg and client_default.cfg are is in client_config_common/startup.h. The texts are those of the
	// game, found through the configuration.
	std::string error;
	if (!CLIENT_CONFIG::openConfig(system.Startup, system.Config, error, renderOnly))
		return fail(error);

	CLIENT_CONFIG::addTextSearchPaths(system.Config, system.Startup);
	if (!CLIENT_CONFIG::loadLanguage(system.Config, system.Config.getString("LanguageCode"), error))
		return fail(error);

	system.Hardware.detect();

	// The 3D drivers are probed in the background, each by a program of its own: the display page has their video
	// modes and the pages of the drivers tell what they find as it comes in. The pictures of the pages wait for it.
	system.Probes.start(system.Startup, system.Hardware);
	if (renderOnly)
		system.Probes.wait();

	CClientConfigDialog d;

#if !FINAL_VERSION
	if (renderOnly)
	{
		QStringList languages;
		const std::vector<std::string> renderLanguages = Args.getLongArg(s_RenderLanguageArg);
		for (size_t i = 0; i < renderLanguages.size(); ++i)
		{
			if (renderLanguages[i] == "all")
			{
				const std::vector<CLIENT_CONFIG::CLanguage> &all = CLIENT_CONFIG::getLanguages();
				for (size_t j = 0; j < all.size(); ++j)
					languages << QString::fromUtf8(all[j].Code.c_str());
			}
			else
			{
				languages << QString::fromUtf8(renderLanguages[i].c_str());
			}
		}
		std::vector<std::string> directory = Args.getLongArg(s_RenderPagesArg);
		if (directory.empty())
			return fail("--render-pages needs the directory for the pictures");
		return renderPages(d, QString::fromUtf8(directory.front().c_str()), languages);
	}
#endif

	if (otherDesktop)
	{
		// On the virtual desktop it was asked for, without being activated: the window is made, moved to its
		// desktop and shown there. The system has it on the desktop shown for a moment after it is shown, and Qt
		// places a window where its own geometry has it when it shows it: the dialog is off the screen for Qt as
		// well, beyond the monitors on the right, and comes to the middle of the screen, as a dialog is, once it is
		// on its desktop.
		d.setAttribute(Qt::WA_ShowWithoutActivating);
		QScreen *screen = QGuiApplication::primaryScreen();
		QPoint place = screen->availableGeometry().center() - QPoint(d.width() / 2, d.height() / 2);
		d.move(screen->virtualGeometry().right() + 200, place.y());
		std::string desktopError;
		if (!CLIENT_CONFIG::showWindowOnDesktop(system.Startup, reinterpret_cast<void *>(d.winId()), showDialog, &d, desktopError))
			return fail(desktopError);
		d.move(place);
	}
	else
	{
		d.show();
		splash.finish(&d);
	}
	d.reportConfigProblems();

	int result = app.exec();
	// the probes that still run go with the tool
	system.Probes.stop();
	return result;
}
