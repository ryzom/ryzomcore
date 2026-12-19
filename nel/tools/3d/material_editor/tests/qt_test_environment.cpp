/**
 * \file qt_test_environment.cpp
 * \brief The application the tests of the editor shell run in: Qt on the offscreen platform.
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
#include <QFont>

#include "theme.h"

#include <locale.h>

#include <nel/misc/app_context.h>

#include <gtest/gtest.h>

#include <memory>
#include <string>

namespace {

/// One application for every test: the offscreen platform, so nothing ever reaches the desktop, and
/// no crash report tool.
class CQtEnvironment : public ::testing::Environment
{
public:
	void SetUp() override
	{
		// the per-user files of the editor (settings, log, caches) and the records of the control endpoints go to the
		// folders the test run names
		if (qEnvironmentVariableIsEmpty("NL_MTLED_USER_DIR") || qEnvironmentVariableIsEmpty("NEL_CTRL_REGISTRY"))
			FAIL() << "NL_MTLED_USER_DIR or NEL_CTRL_REGISTRY is not set: the tests keep the per-user files of the editor (settings, log, "
			          "caches) and the records of the control endpoints in folders of their own, never in the user's. Run them through "
			          "ctest, which sets both, or set them to scratch folders.";
		// A test of the view in native windows runs this program again on the windows platform (MTLED_TEST_NATIVE_CHILD), with
		// only the tests that keep every window inside a native window that is never shown (CUTMtledNativeView); any
		// other test would show its windows on the desktop there
		const bool nativeChild = qEnvironmentVariableIsSet("MTLED_TEST_NATIVE_CHILD");
		if (nativeChild)
		{
			const ::testing::UnitTest *tests = ::testing::UnitTest::GetInstance();
			for (int s = 0; s < tests->total_test_suite_count(); ++s)
			{
				const ::testing::TestSuite *suite = tests->GetTestSuite(s);
				if (suite->test_to_run_count() > 0 && std::string(suite->name()) != "CUTMtledNativeView")
					FAIL() << "MTLED_TEST_NATIVE_CHILD runs the tests of CUTMtledNativeView only, on the windows platform: " << suite->name()
					       << " would show its windows on the desktop there.";
			}
		}
		// A test of the window's layout runs this program again with a wider offscreen screen than the platform's own (800 by 800,
		// narrower than the least width of the window): MTLED_TEST_OFFSCREEN_CONFIG names the platform's configuration file in the
		// working folder of that child, with the tests of CUTMtledSettingsWideScreen only
		const QString offscreenConfig = QString::fromLocal8Bit(qgetenv("MTLED_TEST_OFFSCREEN_CONFIG"));
		if (!offscreenConfig.isEmpty())
		{
			const ::testing::UnitTest *tests = ::testing::UnitTest::GetInstance();
			for (int s = 0; s < tests->total_test_suite_count(); ++s)
			{
				const ::testing::TestSuite *suite = tests->GetTestSuite(s);
				if (suite->test_to_run_count() > 0 && std::string(suite->name()) != "CUTMtledSettingsWideScreen")
					FAIL() << "MTLED_TEST_OFFSCREEN_CONFIG runs the tests of CUTMtledSettingsWideScreen only: " << suite->name()
					       << " is made for the screen of the platform.";
			}
			// (the platform's arguments are separated by colons: a file of the working folder, named without a drive)
			if (offscreenConfig.contains(':'))
				FAIL() << "MTLED_TEST_OFFSCREEN_CONFIG names the configuration of the offscreen platform by a path that holds a colon ('"
				       << offscreenConfig.toStdString() << "'), which the platform takes for the end of the argument: name a file of the working folder.";
		}
		QByteArray platform = nativeChild ? QByteArray("windows") : QByteArray("offscreen");
		if (!nativeChild && !offscreenConfig.isEmpty())
			platform += ":configfile=" + offscreenConfig.toLocal8Bit();
		qputenv("QT_QPA_PLATFORM", platform);
		qputenv("NL_REPORT_TOOL", "0");
#ifdef Q_OS_WIN
		// the offscreen platform finds no font by itself; the system's, so the pictures of the window
		// can be read (the tests do not depend on it)
		if (qEnvironmentVariableIsEmpty("QT_QPA_FONTDIR"))
			qputenv("QT_QPA_FONTDIR", qgetenv("SystemRoot") + "\\Fonts");
#endif
		if (!NLMISC::INelContext::isContextInitialised())
			m_Context.reset(new NLMISC::CApplicationContext());
		QCoreApplication::setAttribute(Qt::AA_DontCreateNativeWidgetSiblings);
		static int s_Argc = 1;
		static char s_Name[] = "nl_material_editor_shell_test";
		static char *s_Argv[] = { s_Name, nullptr };
		m_Application.reset(new QApplication(s_Argc, s_Argv));
		// Qt takes the locale of the environment for the process (its platform themes bring GTK, which calls
		// setlocale): NeL reads the numbers of its files in words of the C locale only, and refuses a config
		// file while the numeric locale is not C (CConfigFile::load)
		setlocale(LC_NUMERIC, "C");
#ifdef Q_OS_WIN
		// the offscreen platform takes the first font of the folder: the one the windows platform
		// gives, so that the pictures look as the window does
		QApplication::setFont(QFont("Segoe UI", 9));
#endif
		applyStyle();
	}

	void TearDown() override
	{
		m_Application.reset();
	}

private:
	std::unique_ptr<NLMISC::CApplicationContext> m_Context;
	std::unique_ptr<QApplication> m_Application;
};

::testing::Environment *const s_QtEnvironment = ::testing::AddGlobalTestEnvironment(new CQtEnvironment());

} // namespace
