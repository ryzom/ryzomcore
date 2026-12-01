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

#include "client_config_common/localization.h"

#include "nel/misc/app_context.h"
#include "nel/misc/cmd_args.h"
#include "nel/misc/report.h"

#include <QSplashScreen>

#include <clocale>

#ifdef QT_STATICPLUGIN

#include <QtPlugin>

#if defined(Q_OS_WIN32)
	Q_IMPORT_PLUGIN(QWindowsIntegrationPlugin)
#elif defined(Q_OS_MAC)
	Q_IMPORT_PLUGIN(QCocoaIntegrationPlugin)
#elif defined(Q_OS_UNIX)
	Q_IMPORT_PLUGIN(QXcbIntegrationPlugin)
	Q_IMPORT_PLUGIN(QXcbGlxIntegrationPlugin)
#endif

#endif

NLMISC::CCmdArgs Args;

namespace {
/// An error before the tool has its texts: in English, as its message says where the texts are looked for
int fail(const std::string &error)
{
	Localize::error(NULL, QString::fromUtf8(error.c_str()), false);
	return 1;
}
}

int main(int argc, char **argv)
{
	QApplication app(argc, argv);

	// Qt sets the locale of the user on some systems, and the configuration files are read and written with the
	// numbers of the C locale
	setlocale(LC_NUMERIC, "C");

	NLMISC::CApplicationContext applicationContext;

	// parse command-line arguments
	Args.setDescription("Ryzom Configuration");
	CLIENT_CONFIG::addArgs(Args);
	Args.addArg("", "render-pages", "directory", "Render every page into a picture in this directory and quit, without showing a window");
	Args.addArg("", "render-language", "code", "A language of the rendered pages, or all (default: the language of the configuration)", false);

#ifdef NL_OS_WINDOWS
	// the command line of the system: the arguments of main() are in the code page of the system
	if (!Args.parseCommandLine()) return 1;
#else
	if (!Args.parse(argc, argv)) return 1;
#endif

	// the pages rendered into pictures: nothing is shown, no message and no report window of NeL either
	bool renderOnly = Args.haveLongArg("render-pages");
	Localize::setHeadless(renderOnly);
	if (renderOnly)
		NLMISC::setReportToolEnabled(false);

	CSystem &system = CSystem::GetInstance();
	CLIENT_CONFIG::readArgs(Args, system.Startup);

	// one configuration tool at a time, the Qt one or the MFC one
	CLIENT_CONFIG::CSingleInstance singleInstance;
	if (!renderOnly && !singleInstance.acquire())
		return 0;

	QApplication::setWindowIcon(QIcon(":/resources/client_config.ico"));
	QPixmap pixmap(":/resources/splash_screen.png");
	QSplashScreen splash(pixmap);
	if (!renderOnly)
	{
		splash.show();
		app.processEvents();
	}

	// Where client.cfg and client_default.cfg are is in client_config_common/startup.h. The texts are those of the
	// game, found through the configuration.
	std::string error;
	if (!CLIENT_CONFIG::openConfig(system.Startup, system.Config, error))
		return fail(error);

	CLIENT_CONFIG::addTextSearchPaths(system.Config, system.Startup);
	if (!CLIENT_CONFIG::loadLanguage(system.Config, system.Config.getString("LanguageCode"), error))
		return fail(error);

	system.detectHardware();

	CClientConfigDialog d;

	if (renderOnly)
	{
		QStringList languages;
		const std::vector<std::string> renderLanguages = Args.getLongArg("render-language");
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
		std::vector<std::string> directory = Args.getLongArg("render-pages");
		if (directory.empty())
			return fail("--render-pages needs the directory for the pictures");
		return renderPages(d, QString::fromUtf8(directory.front().c_str()), languages);
	}

	d.show();
	splash.finish(&d);
	d.reportConfigProblems();

	return app.exec();
}
