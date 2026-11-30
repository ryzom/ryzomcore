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

#include <nel/misc/app_context.h>

#include <gtest/gtest.h>

#include <memory>

namespace {

/// One application for every test: the offscreen platform, so nothing ever reaches the desktop, and
/// no crash report tool.
class CQtEnvironment : public ::testing::Environment
{
public:
	void SetUp() override
	{
		// the per-user files of the editor (settings, log, caches) go to the scratch folder the test run names
		if (qEnvironmentVariableIsEmpty("NL_MTLED_USER_DIR"))
			FAIL() << "NL_MTLED_USER_DIR is not set: the tests keep the per-user files of the editor (settings, log, caches) in a scratch "
			          "folder, never in the user's own. Run them through ctest, which sets it, or set it to a scratch folder.";
		qputenv("QT_QPA_PLATFORM", "offscreen");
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
