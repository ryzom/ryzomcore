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

// client_config.cpp : Defines the class behaviors for the application.
//

#include "StdAfx.h"
#include "client_config.h"
#include "client_configDlg.h"
#include "layout.h"
#include "localize.h"
#include "render_pages.h"

#include "client_config_common/localization.h"

#include "nel/misc/app_context.h"
#include "nel/misc/cmd_args.h"
#include "nel/misc/report.h"

// ***************************************************************************

namespace {

const char *const s_RenderPagesArg = "render-pages";
const char *const s_RenderLanguageArg = "render-language";

/// The picture the tool shows while it looks at the computer
class CSplashScreen : public CWnd
{
public:
	CSplashScreen()
	    : m_Bitmap(NULL)
	{
	}

	virtual ~CSplashScreen()
	{
		if (m_Bitmap)
			::DeleteObject(m_Bitmap);
	}

	/// Shows the picture in the middle of the screen, at the scale of the display
	void show()
	{
		m_Bitmap = (HBITMAP)::LoadImageW(AfxGetResourceHandle(), MAKEINTRESOURCEW(IDB_SLASH_SCREEN), IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION);
		if (m_Bitmap == NULL)
		{
			nlwarning("Can't load the picture of the splash screen (%s)", NLMISC::formatErrorMessage(NLMISC::getLastError()).c_str());
			return;
		}
		BITMAP bitmap;
		::GetObjectW(m_Bitmap, sizeof(bitmap), &bitmap);
		int width = FormMetrics.toPixels(bitmap.bmWidth);
		int height = FormMetrics.toPixels(bitmap.bmHeight);
		int x = (::GetSystemMetrics(SM_CXSCREEN) - width) / 2;
		int y = (::GetSystemMetrics(SM_CYSCREEN) - height) / 2;
		if (!CreateEx(WS_EX_TOOLWINDOW, AfxRegisterWndClass(0, ::LoadCursor(NULL, IDC_ARROW)), L"", WS_POPUP, x, y, width, height, NULL, NULL))
		{
			nlwarning("Can't create the window of the splash screen (%s)", NLMISC::formatErrorMessage(NLMISC::getLastError()).c_str());
			return;
		}
		ShowWindow(SW_SHOW);
		UpdateWindow();
	}

protected:
	afx_msg void OnPaint()
	{
		CPaintDC dc(this);
		CRect client;
		GetClientRect(&client);
		BITMAP bitmap;
		::GetObjectW(m_Bitmap, sizeof(bitmap), &bitmap);
		CDC memory;
		memory.CreateCompatibleDC(&dc);
		HGDIOBJ old = ::SelectObject(memory, m_Bitmap);
		dc.SetStretchBltMode(COLORONCOLOR);
		dc.StretchBlt(0, 0, client.Width(), client.Height(), &memory, 0, 0, bitmap.bmWidth, bitmap.bmHeight, SRCCOPY);
		::SelectObject(memory, old);
	}

	DECLARE_MESSAGE_MAP()

private:
	HBITMAP m_Bitmap;
};

// clang-format off
BEGIN_MESSAGE_MAP(CSplashScreen, CWnd)
	ON_WM_PAINT()
END_MESSAGE_MAP()
// clang-format on

/// The desktop the pages are rendered on
const wchar_t *const s_RenderDesktopName = L"RyzomConfigurationRenderPages";

/// The tool was started to render its pages into pictures
bool isRenderOnly()
{
	std::wstring commandLine = ::GetCommandLineW();
	return commandLine.find(L"--" + NLMISC::utf8ToWide(s_RenderPagesArg)) != std::wstring::npos;
}

/// The tool runs on the desktop the pages are rendered on
bool isOnRenderDesktop()
{
	wchar_t name[128];
	name[0] = 0;
	DWORD needed = 0;
	if (!::GetUserObjectInformationW(::GetThreadDesktop(::GetCurrentThreadId()), UOI_NAME, name, sizeof(name), &needed))
		return false;
	return wcscmp(name, s_RenderDesktopName) == 0;
}

/**
 * The pages are rendered into pictures on a desktop of their own, which is never the one on the screen: there the
 * windows of the tool are shown, so that every control draws itself as it does for the player (a list that is not
 * shown leaves its text out), and nothing appears on the desktop of the user. A program is on the desktop it is
 * started on: the tool starts itself again there, with the arguments it has, and waits for it.
 * Returns the exit code of the tool.
 */
int runOnRenderDesktop()
{
	HDESK desktop = ::CreateDesktopW(s_RenderDesktopName, NULL, NULL, 0, GENERIC_ALL, NULL);
	if (desktop == NULL)
	{
		fprintf(stderr, "Can't create the desktop the pages are rendered on: %s\n", NLMISC::formatErrorMessage(NLMISC::getLastError()).c_str());
		return 1;
	}

	std::wstring commandLine = ::GetCommandLineW();
	std::wstring desktopName = s_RenderDesktopName;
	STARTUPINFOW startup;
	memset(&startup, 0, sizeof(startup));
	startup.cb = sizeof(startup);
	startup.lpDesktop = &desktopName[0];
	PROCESS_INFORMATION process;
	memset(&process, 0, sizeof(process));
	DWORD exitCode = 1;
	if (::CreateProcessW(NULL, &commandLine[0], NULL, NULL, TRUE, 0, NULL, NULL, &startup, &process))
	{
		::WaitForSingleObject(process.hProcess, INFINITE);
		::GetExitCodeProcess(process.hProcess, &exitCode);
		::CloseHandle(process.hThread);
		::CloseHandle(process.hProcess);
	}
	else
	{
		fprintf(stderr, "Can't start the tool on the desktop the pages are rendered on: %s\n", NLMISC::formatErrorMessage(NLMISC::getLastError()).c_str());
	}
	::CloseDesktop(desktop);
	return (int)exitCode;
}

/// An error before the tool has its texts: in English, as its message says where the texts are looked for
int fail(const std::string &error)
{
	Localize::error(NULL, NLMISC::utf8ToWide(error), false);
	return 1;
}

} /* anonymous namespace */

// ***************************************************************************

// CClientConfigApp

// clang-format off
BEGIN_MESSAGE_MAP(CClientConfigApp, CWinApp)
	//{{AFX_MSG_MAP(CClientConfigApp)
	// NOTE - the ClassWizard will add and remove mapping macros here.
	//    DO NOT EDIT what you see in these blocks of generated code!
	//}}AFX_MSG
END_MESSAGE_MAP()
// clang-format on

// ***************************************************************************

// CClientConfigApp construction

CClientConfigApp::CClientConfigApp()
    : m_System(NULL)
    , m_ExitCode(0)
{
	// Place all significant initialization in InitInstance
}

// ***************************************************************************

// The one and only CClientConfigApp object

CClientConfigApp theApp;

// ***************************************************************************

// CClientConfigApp initialization

BOOL CClientConfigApp::InitInstance()
{
	// the controls of the system in their current look
	INITCOMMONCONTROLSEX controls;
	controls.dwSize = sizeof(controls);
	controls.dwICC = ICC_WIN95_CLASSES;
	::InitCommonControlsEx(&controls);

	CWinApp::InitInstance();

	try
	{
		m_ExitCode = run();
	}
	catch (const NLMISC::Exception &e)
	{
		m_ExitCode = fail(e.what());
	}
	m_System = NULL;

	// Since the dialog has been closed, return FALSE so that we exit the
	//  application, rather than start the application's message pump.
	return FALSE;
}

// ***************************************************************************

int CClientConfigApp::ExitInstance()
{
	CWinApp::ExitInstance();
	return m_ExitCode;
}

// ***************************************************************************

int CClientConfigApp::run()
{
	// The pages rendered into pictures: nothing is shown, no message and no report window of NeL either, and
	// nothing is written where the configuration is: no log file in the directory the tool is started from, no
	// client.cfg, no lock file. This is known before anything of NeL is logged.
	bool renderOnly = isRenderOnly();
	if (renderOnly && !isOnRenderDesktop())
		return runOnRenderDesktop();

	NLMISC::CApplicationContext applicationContext;
	NLMISC::createDebug(NULL, !renderOnly);
	Localize::setHeadless(renderOnly);
	if (renderOnly)
		NLMISC::setReportToolEnabled(false);

	// parse command-line arguments
	NLMISC::CCmdArgs args;
	args.setDescription("Ryzom Configuration");
	CLIENT_CONFIG::addArgs(args);
	args.addArg("", s_RenderPagesArg, "directory", "Render every page into a picture in this directory and quit, without showing a window and without writing a configuration");
	args.addArg("", s_RenderLanguageArg, "code", "A language of the rendered pages, or all (default: the language of the configuration)", false);
	if (!args.parseCommandLine())
		return 1;

	// the scale of the display and the fonts of the system
	FormMetrics.init();

	CSystem system;
	m_System = &system;
	CLIENT_CONFIG::readArgs(args, system.Startup);

	// one configuration tool at a time, the Qt one or the MFC one
	CLIENT_CONFIG::CSingleInstance singleInstance;
	if (!renderOnly && !singleInstance.acquire())
		return 0;

	CSplashScreen splash;
	if (!renderOnly)
	{
		splash.show();

		// Display the window
		MSG msg;
		while (::PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
		{
			::TranslateMessage(&msg);
			::DispatchMessageW(&msg);
		}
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

	CClient_configDlg dlg;
	m_pMainWnd = &dlg;

	if (renderOnly)
	{
		std::vector<std::string> languages;
		const std::vector<std::string> renderLanguages = args.getLongArg(s_RenderLanguageArg);
		for (size_t i = 0; i < renderLanguages.size(); ++i)
		{
			if (renderLanguages[i] == "all")
			{
				const std::vector<CLIENT_CONFIG::CLanguage> &all = CLIENT_CONFIG::getLanguages();
				for (size_t j = 0; j < all.size(); ++j)
					languages.push_back(all[j].Code);
			}
			else
			{
				languages.push_back(renderLanguages[i]);
			}
		}
		std::vector<std::string> directory = args.getLongArg(s_RenderPagesArg);
		if (directory.empty())
			return fail("--render-pages needs the directory for the pictures");

		// the dialog is shown on the desktop of the rendering, which the screen never shows
		if (!dlg.Create(CClient_configDlg::IDD, NULL))
			return fail("Can't create the dialog of the tool");
		dlg.ShowWindow(SW_SHOW);
		int result = renderPages(dlg, directory.front(), languages);
		dlg.DestroyWindow();
		return result;
	}

	// the splash screen goes once the dialog is shown
	dlg.setSplashScreen(&splash);
	dlg.DoModal();
	return 0;
}

// ***************************************************************************
