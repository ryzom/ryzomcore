/**
 * \file doc_test_environment.cpp
 * \brief The process the tests of the document model run in: a Qt core application (the probe runs
 * child processes, the documents use timers), the NeL context, the 3D classes registered, and no
 * crash dialog.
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

#include <QCoreApplication>

#include <locale.h>

#include <nel/misc/app_context.h>
#include <nel/3d/register_3d.h>
#include <nel/3d/scene.h>

#include <gtest/gtest.h>

#include <memory>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <stdlib.h>
#endif

namespace {

class CDocTestEnvironment : public ::testing::Environment
{
public:
	void SetUp() override
	{
#ifdef _WIN32
		// A crash of the code under test ends this process without the system's crash dialog
		SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
		_set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
		// the per-user files of the editor (settings, log, caches) and the records of the control endpoints go to the
		// folders the test run names
		if (qEnvironmentVariableIsEmpty("NL_MTLED_USER_DIR") || qEnvironmentVariableIsEmpty("NEL_CTRL_REGISTRY"))
			FAIL() << "NL_MTLED_USER_DIR or NEL_CTRL_REGISTRY is not set: the tests keep the per-user files of the editor (settings, log, "
			          "caches) and the records of the control endpoints in folders of their own, never in the user's. Run them through "
			          "ctest, which sets both, or set them to scratch folders.";
		qputenv("QT_QPA_PLATFORM", "offscreen");
		qputenv("NL_REPORT_TOOL", "0");
		if (!NLMISC::INelContext::isContextInitialised())
			m_Context.reset(new NLMISC::CApplicationContext());
		NL3D::CScene::registerBasics();
		NL3D::registerSerial3d();
		static int s_Argc = 1;
		static char s_Name[] = "nl_material_editor_doc_test";
		static char *s_Argv[] = { s_Name, nullptr };
		m_Application.reset(new QCoreApplication(s_Argc, s_Argv));
		// Qt takes the locale of the environment for the process: NeL reads the numbers of its files in
		// words of the C locale only, and refuses a config file while the numeric locale is not C
		// (CConfigFile::load)
		setlocale(LC_NUMERIC, "C");
	}

	void TearDown() override { m_Application.reset(); }

private:
	std::unique_ptr<NLMISC::CApplicationContext> m_Context;
	std::unique_ptr<QCoreApplication> m_Application;
};

::testing::Environment *const s_Environment = ::testing::AddGlobalTestEnvironment(new CDocTestEnvironment());

} // namespace
