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

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

// The controls of the system in their current look, for the oldest compiler of the tools: its linker does not merge
// client_config.manifest, and puts this into the manifest it makes (CMakeLists.txt). The current compilers merge
// that file, which says the same.
#if defined(_MSC_VER) && _MSC_VER < 1600
#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#endif

// The programs that probe the 3D drivers are this program: on a computer with two graphics cards they run where the
// client runs, which exports the same (client.cpp). The client and the tools always have the same set of these.
extern "C" {
__declspec(dllexport) DWORD NvOptimusEnablement = 0x00000001;
__declspec(dllexport) DWORD AmdPowerXpressRequestHighPerformance = 0x00000001;
}

// ***************************************************************************

namespace {

/// The picture the tool shows while it looks at the computer
class CSplashScreen : public CWnd
{
public:
	CSplashScreen()
	    : m_Bitmap(nullptr)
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
		if (m_Bitmap == nullptr)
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
		if (!CreateEx(WS_EX_TOOLWINDOW, AfxRegisterWndClass(0, ::LoadCursor(nullptr, IDC_ARROW)), L"", WS_POPUP, x, y, width, height, nullptr, nullptr))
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

/// An error before the tool has its texts: in English, as its message says where the texts are looked for
int fail(const std::string &error)
{
	Localize::error(nullptr, NLMISC::utf8ToWide(error), false);
	return 1;
}

const char *const s_RenderPagesArg = "render-pages";

/// The tool was started to render its pages into pictures: one of its arguments says so
bool isRenderOnly()
{
	bool renderOnly = false;
	int argc = 0;
	LPWSTR *argv = ::CommandLineToArgvW(::GetCommandLineW(), &argc);
	if (argv == nullptr)
		return false;
	std::wstring option = L"--" + NLMISC::utf8ToWide(s_RenderPagesArg);
	for (int i = 1; i < argc; ++i)
	{
		std::wstring argument = argv[i];
		if (argument == option || argument.compare(0, option.size() + 1, option + L"=") == 0)
			renderOnly = true;
	}
	::LocalFree(argv);
	return renderOnly;
}

// --render-pages renders every page of the tool into a picture without showing it, for the developers of the tools:
// it is not in a final build, as the development features of the client are not. A player has no use for it, and
// the tool starts itself on a desktop of its own for it, which is what security software looks out for.
#if !FINAL_VERSION

const char *const s_RenderLanguageArg = "render-language";

/// The desktop the pages are rendered on, and what tells the tool that it was started there to render them
const wchar_t *const s_RenderDesktopName = L"RyzomConfigurationRenderPages";
const wchar_t *const s_RenderDesktopVariable = L"RYZOM_CONFIGURATION_RENDER_DESKTOP";

/// The desktop of the user, for the tool that renders: the 3D drivers are probed there, where they start their
/// displays as they do for the game (on the desktop of the rendering Direct3D gives no back buffer)
const wchar_t *const s_UserDesktopVariable = L"RYZOM_CONFIGURATION_USER_DESKTOP";

/// The name of a window station or of a desktop
std::wstring getUserObjectName(HANDLE object)
{
	wchar_t name[256];
	name[0] = 0;
	DWORD needed = 0;
	if (object == nullptr || !::GetUserObjectInformationW(object, UOI_NAME, name, sizeof(name), &needed))
		return std::wstring();
	return name;
}

/// How long the rendering may take, in milliseconds
const DWORD s_RenderTimeout = 10 * 60 * 1000;

/// The tool is the one that was started on the desktop the pages are rendered on, by runOnRenderDesktop
bool isOnRenderDesktop()
{
	wchar_t marker[8];
	if (::GetEnvironmentVariableW(s_RenderDesktopVariable, marker, 8) == 0)
		return false;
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
 * started on: the tool starts itself again there, with the arguments it has, and waits for it. That one ends with
 * this one, and is stopped when it takes too long.
 * Returns the exit code of the tool.
 */
int runOnRenderDesktop()
{
	// started again already, and not where it was started for: no third time
	wchar_t marker[8];
	if (::GetEnvironmentVariableW(s_RenderDesktopVariable, marker, 8) != 0)
	{
		fprintf(stderr, "The tool was started to render its pages, and is not on the desktop they are rendered on\n");
		return 1;
	}

	wchar_t program[4096];
	DWORD programLength = ::GetModuleFileNameW(nullptr, program, 4096);
	if (programLength == 0 || programLength >= 4096)
	{
		fprintf(stderr, "Can't tell the file of the tool: %s\n", NLMISC::formatErrorMessage(NLMISC::getLastError()).c_str());
		return 1;
	}

	HDESK desktop = ::CreateDesktopW(s_RenderDesktopName, nullptr, nullptr, 0, GENERIC_ALL, nullptr);
	if (desktop == nullptr)
	{
		fprintf(stderr, "Can't create the desktop the pages are rendered on: %s\n", NLMISC::formatErrorMessage(NLMISC::getLastError()).c_str());
		return 1;
	}

	// the tool that renders ends when this one does, however this one ends
	HANDLE job = ::CreateJobObjectW(nullptr, nullptr);
	if (job)
	{
		JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits;
		memset(&limits, 0, sizeof(limits));
		limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
		if (!::SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
		{
			fprintf(stderr, "The tool that renders the pages is not tied to this one, and may outlive it: %s\n", NLMISC::formatErrorMessage(NLMISC::getLastError()).c_str());
			::CloseHandle(job);
			job = nullptr;
		}
	}
	else
	{
		fprintf(stderr, "The tool that renders the pages is not tied to this one, and may outlive it: %s\n", NLMISC::formatErrorMessage(NLMISC::getLastError()).c_str());
	}

	// it writes its errors where this one does, when that is somewhere
	std::wstring commandLine = ::GetCommandLineW();
	std::wstring desktopName = s_RenderDesktopName;
	STARTUPINFOW startup;
	memset(&startup, 0, sizeof(startup));
	startup.cb = sizeof(startup);
	startup.lpDesktop = &desktopName[0];
	HANDLE standard[3] = { ::GetStdHandle(STD_INPUT_HANDLE), ::GetStdHandle(STD_OUTPUT_HANDLE), ::GetStdHandle(STD_ERROR_HANDLE) };
	for (int i = 0; i < 3; ++i)
	{
		// a handle the tool does not have is none for the other one either
		if (standard[i] == INVALID_HANDLE_VALUE)
			standard[i] = nullptr;
	}
	startup.hStdInput = standard[0];
	startup.hStdOutput = standard[1];
	startup.hStdError = standard[2];
	bool hasOutput = startup.hStdOutput != nullptr || startup.hStdError != nullptr;
	if (hasOutput)
		startup.dwFlags |= STARTF_USESTDHANDLES;

	PROCESS_INFORMATION process;
	memset(&process, 0, sizeof(process));
	DWORD exitCode = 1;
	::SetEnvironmentVariableW(s_RenderDesktopVariable, L"1");
	std::wstring userStation = getUserObjectName(::GetProcessWindowStation());
	std::wstring userDesktop = getUserObjectName(::GetThreadDesktop(::GetCurrentThreadId()));
	if (!userStation.empty() && !userDesktop.empty())
		::SetEnvironmentVariableW(s_UserDesktopVariable, (userStation + L"\\" + userDesktop).c_str());
	if (::CreateProcessW(program, &commandLine[0], nullptr, nullptr, hasOutput ? TRUE : FALSE, CREATE_SUSPENDED, nullptr, nullptr, &startup, &process))
	{
		if (job && !::AssignProcessToJobObject(job, process.hProcess))
			fprintf(stderr, "The tool that renders the pages is not tied to this one, and may outlive it: %s\n", NLMISC::formatErrorMessage(NLMISC::getLastError()).c_str());
		::ResumeThread(process.hThread);
		DWORD waited = ::WaitForSingleObject(process.hProcess, s_RenderTimeout);
		if (waited == WAIT_OBJECT_0)
		{
			::GetExitCodeProcess(process.hProcess, &exitCode);
		}
		else if (waited == WAIT_TIMEOUT)
		{
			::TerminateProcess(process.hProcess, 1);
			fprintf(stderr, "The rendering of the pages did not end in %u seconds: stopped\n", (uint)(s_RenderTimeout / 1000));
		}
		else
		{
			std::string waitError = NLMISC::formatErrorMessage(NLMISC::getLastError());
			::TerminateProcess(process.hProcess, 1);
			fprintf(stderr, "Can't wait for the tool that renders the pages (%s): stopped\n", waitError.c_str());
		}
		::CloseHandle(process.hThread);
		::CloseHandle(process.hProcess);
	}
	else
	{
		fprintf(stderr, "Can't start the tool on the desktop the pages are rendered on: %s\n", NLMISC::formatErrorMessage(NLMISC::getLastError()).c_str());
	}
	::SetEnvironmentVariableW(s_RenderDesktopVariable, nullptr);
	::SetEnvironmentVariableW(s_UserDesktopVariable, nullptr);
	if (job)
		::CloseHandle(job);
	::CloseDesktop(desktop);
	return (int)exitCode;
}

#endif // !FINAL_VERSION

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
    : m_System(nullptr)
    , m_ExitCode(0)
{
	// Place all significant initialization in InitInstance

	// The tool scales its dialog with the display itself, as the Qt tool does. The manifest of the tool says so
	// where the build embeds it; this says it as well, before the tool has a window, for the builds that do not.
	HMODULE user32 = ::GetModuleHandleW(L"user32.dll");
	typedef BOOL(WINAPI * TSetProcessDPIAware)(void);
	TSetProcessDPIAware setProcessDPIAware = nullptr;
	if (user32)
		setProcessDPIAware = (TSetProcessDPIAware)::GetProcAddress(user32, "SetProcessDPIAware");
	if (setProcessDPIAware)
		setProcessDPIAware();
}

// ***************************************************************************

// The one and only CClientConfigApp object

CClientConfigApp theApp;

// ***************************************************************************

// CClientConfigApp initialization

BOOL CClientConfigApp::InitInstance()
{
	// The tool started to probe a 3D driver, by the tool that shows its pages (--probe-driver=<driver>): it starts
	// the display of the driver on a window that is never shown, writes the report of the driver to its standard
	// output, and ends. Nothing of the tool itself is started: no window, no configuration, no log file.
	{
		std::vector<std::string> arguments;
		int argc = 0;
		LPWSTR *argv = ::CommandLineToArgvW(::GetCommandLineW(), &argc);
		if (argv != nullptr)
		{
			for (int i = 0; i < argc; ++i)
				arguments.push_back(NLMISC::wideToUtf8(argv[i]));
			::LocalFree(argv);
		}
		std::string probeDriver;
		if (CLIENT_CONFIG::findDriverProbeArg(arguments, probeDriver))
		{
			m_ExitCode = CLIENT_CONFIG::runDriverProbe(probeDriver);
			return FALSE;
		}
	}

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
		// the dialog is gone with what was thrown
		m_pMainWnd = nullptr;
		m_ExitCode = fail(e.what());
	}
	m_pMainWnd = nullptr;
	m_System = nullptr;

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
	bool renderOnly = isRenderOnly();
#if !FINAL_VERSION
	// The pages rendered into pictures: nothing is shown, no message and no report window of NeL either, and
	// nothing is written where the configuration is: no log file in the directory the tool is started from, no
	// client.cfg, no lock file. This is known before anything of NeL is logged.
	if (renderOnly && !isOnRenderDesktop())
		return runOnRenderDesktop();
#else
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
	NLMISC::CCmdArgs args;
	args.setDescription("Ryzom Configuration");
	CLIENT_CONFIG::addArgs(args);
#if !FINAL_VERSION
	args.addArg("", s_RenderPagesArg, "directory", "Render every page into a picture in this directory and quit, without showing a window and without writing a configuration");
	args.addArg("", s_RenderLanguageArg, "code", "A language of the rendered pages, or all (default: the language of the configuration)", false);
#endif
	if (!args.parseCommandLine())
		return 1;

	// the scale of the display and the fonts of the system
	FormMetrics.init();

	CSystem system;
	m_System = &system;
	CLIENT_CONFIG::readArgs(args, system.Startup);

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

	CSplashScreen splash;
	if (!renderOnly && !otherDesktop)
	{
		splash.show();

		// Display the window
		MSG msg;
		while (::PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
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

	// The 3D drivers are probed in the background, each by a program of its own: the pages of the drivers tell what
	// they find as it comes in. The pictures of the pages wait for it.
#if !FINAL_VERSION
	if (renderOnly)
	{
		// the tool that renders is on a desktop of its own: the drivers are probed on the desktop of the user
		wchar_t userDesktop[512];
		DWORD length = ::GetEnvironmentVariableW(s_UserDesktopVariable, userDesktop, 512);
		if (length > 0 && length < 512)
			system.Probes.setDesktop(NLMISC::wideToUtf8(userDesktop));
	}
#endif
	system.Probes.start(system.Startup, system.Hardware);
	if (renderOnly)
		system.Probes.wait();

	CClient_configDlg dlg;
	m_pMainWnd = &dlg;

#if !FINAL_VERSION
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
		int result;
		if (directory.empty())
		{
			result = fail("--render-pages needs the directory for the pictures");
		}
		else if (!dlg.Create(CClient_configDlg::IDD, nullptr))
		{
			result = fail("Can't create the dialog of the tool");
		}
		else
		{
			// the dialog is shown on the desktop of the rendering, which the screen never shows
			dlg.ShowWindow(SW_SHOW);
			result = renderPages(dlg, directory.front(), languages);
			dlg.DestroyWindow();
		}
		m_pMainWnd = nullptr;
		return result;
	}
#endif

	// the splash screen goes once the dialog is shown
	dlg.setSplashScreen(&splash);
	INT_PTR result = dlg.DoModal();
	m_pMainWnd = nullptr;
	if (result == -1)
		return fail("Can't create the dialog of the tool");

	// the dialog could not be shown where it was asked to (--desktop): the log has why
	return result == IDABORT ? 1 : 0;
}

// ***************************************************************************
