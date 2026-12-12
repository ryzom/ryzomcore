/**
 * \file test_main.cpp
 * \brief Test environment of the widget library tests: a QApplication on the offscreen platform.
 * \author Jan Boon (Kaetemi)
 * \author Claude Sonnet 5.5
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

#include "test_support.h"

#include <gtest/gtest.h>

#include <nel/misc/types_nl.h>

#include <nel/misc/app_context.h>
#include <nel/misc/debug.h>

#include <QApplication>
#include <QByteArray>
#include <QFont>
#include <QFontInfo>
#include <QStyleFactory>
#include <QStringList>

#include <locale.h>

namespace {

/// Creates the QApplication before the first test. The platform is forced to offscreen here, not only by the test
/// properties, so that a test binary started by hand can never open a window on the desktop.
class CQtEnvironment : public ::testing::Environment
{
public:
	void SetUp() override
	{
		// the NeL functions the thumbnail cache uses (paths, files, logging) need the context of the application
		m_Context = new NLMISC::CApplicationContext;
		// the NeL log goes to the console of the test and to no file: a test run leaves nothing in the folder it started in
		NLMISC::createDebug(nullptr, false, false);
		// the per-user files of the editor (settings, log, caches) and the records of the control endpoints go to the
		// folders the test run names
		if (qEnvironmentVariableIsEmpty("NL_MTLED_USER_DIR") || qEnvironmentVariableIsEmpty("NEL_CTRL_REGISTRY"))
			FAIL() << "NL_MTLED_USER_DIR or NEL_CTRL_REGISTRY is not set: the tests keep the per-user files of the editor (settings, log, "
			          "caches) and the records of the control endpoints in folders of their own, never in the user's. Run them through "
			          "ctest, which sets both, or set them to scratch folders.";
		qputenv("QT_QPA_PLATFORM", "offscreen");
#ifdef Q_OS_WIN
		// the offscreen platform has no fonts of its own: without a font folder every text is empty boxes and the
		// metrics of the layout tests mean nothing
		if (qEnvironmentVariableIsEmpty("QT_QPA_FONTDIR") && !qEnvironmentVariableIsEmpty("WINDIR"))
			qputenv("QT_QPA_FONTDIR", qgetenv("WINDIR") + "/Fonts");
#endif
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
		// the offscreen screen of Qt 5 has 100 dpi, the one of Qt 6 has 96: the layout tests measure the texts as a display
		// at 100 percent shows them
		if (qEnvironmentVariableIsEmpty("QT_FONT_DPI"))
			qputenv("QT_FONT_DPI", "96");
#endif
		m_Argv[0] = m_Name;
		m_Argv[1] = nullptr;
		m_Argc = 1;
		m_App = new QApplication(m_Argc, m_Argv);
		// Qt takes the locale of the environment for the process (its platform themes bring GTK, which calls
		// setlocale): NeL reads the numbers of its files in words of the C locale only, and refuses a config
		// file while the numeric locale is not C (CConfigFile::load)
		setlocale(LC_NUMERIC, "C");
		QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
		// the interface font of the platform the artists work on, when this machine has it
		const QStringList candidates = { QStringLiteral("Segoe UI"), QStringLiteral("Tahoma"), QStringLiteral("DejaVu Sans"), QStringLiteral("Arial") };
		for (const QString &family : candidates)
		{
			const QFont font(family, 9);
			if (QFontInfo(font).family().compare(family, Qt::CaseInsensitive) == 0)
			{
				QApplication::setFont(font);
				break;
			}
		}
	}

	void TearDown() override
	{
		delete m_App;
		m_App = nullptr;
		delete m_Context;
		m_Context = nullptr;
	}

private:
	int m_Argc = 0;
	char m_Name[32] = "nl_material_editor_widgets_test";
	char *m_Argv[2] = { nullptr, nullptr };
	QApplication *m_App = nullptr;
	NLMISC::CApplicationContext *m_Context = nullptr;
};

// registered before main() runs
::testing::Environment *const s_Environment = ::testing::AddGlobalTestEnvironment(new CQtEnvironment());

} // namespace
