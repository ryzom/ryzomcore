// Ryzom - MMORPG Framework <http://dev.ryzom.com/projects/ryzom/>
// Copyright (C) 2010-2019  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2010  Robert TIMM (rti) <mail@rtti.de>
// Copyright (C) 2015-2020  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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

//////////////
// INCLUDES //
//////////////
// Misc.
#include "nel/misc/types_nl.h"

#ifdef NL_OS_WINDOWS
#include <shellapi.h>
#else
#include <csignal>
#endif

#include "nel/misc/debug.h"
#include "nel/misc/command.h"
#include "nel/net/tcp_sock.h"
#include "nel/misc/cmd_args.h"

//#define TEST_CRASH_COUNTER
#ifdef TEST_CRASH_COUNTER
 #undef FINAL_VERSION
 #define FINAL_VERSION 1
#endif // TEST_CRASH_COUNTER

// Client
#include "resource.h"
#include "init.h"
#include "login.h"
#include "login_patch.h"
#include "connection.h"
#include "init_main_loop.h"
#include "main_loop.h"
#include "release.h"
#include "client_cfg.h"
#include "far_tp.h"
#include "user_agent.h"
#include "global.h"
#include "client_ctrl.h"
#include "window_desktop.h"

#ifdef RZ_USE_STEAM
#include "steam_client.h"
#endif

///////////
// USING //
///////////
using namespace std;
using namespace NLMISC;
using namespace NLNET;

// The instance file this client holds while it runs (ClientInstanceSuffix)
static CFileLock ClientInstanceLock;

//
// Macros
//

#ifdef DEBUG_NEW
#define new DEBUG_NEW
#endif

//
// RYZOM_TRY and RYZOM_CATCH aim is to catch differently in dev and final version
//    In final version, we catch everything and nlerror the problem to display a NeL message box
//    In dev version, we just catch EFatalError() and we leave the OS to catch the exception to enable us to cancel/debug it
//

// We don't catch(...) because these exception are already trapped with the se_translation that generate the NeL message box

#define RYZOM_TRY(_block) try { nlinfo(_block" of Ryzom...");
#define RYZOM_CATCH(_block) nlinfo(_block" of Ryzom success"); } catch(const EFatalError &) { return EXIT_FAILURE; }

/////////////
// GLOBALS //
/////////////
static uint32 Version = 1;	// Client Version.

string	Cookie;
string	FSAddr;


///////////////
// FUNCTIONS //
///////////////

static CTcpSock CrashCounterSock;

void quitCrashReport ()
{
	//if (NLMISC::CFile::fileExists(getLogDirectory() + "ryzom_started"))
		//CFile::deleteFile (getLogDirectory() + "ryzom_started");
	// must disconnect now, else could crash at dtor time because nldebug -> access a new INelContext()
	contReset(CrashCounterSock);
}

// make it global if other classes/functions want to access to it
NLMISC::CCmdArgs Args;

//---------------------------------------------------
// MAIN :
// Entry for the Application.
//---------------------------------------------------
#ifdef NL_OS_WINDOWS

// On a computer with two graphics cards, the game runs on the fast one unless the user sets otherwise: what the
// drivers of NVIDIA (Optimus) and of AMD (switchable graphics) look for in the program. The configuration tools
// export the same, so that they probe the 3D drivers on the card the game runs on.
extern "C"
{
	__declspec(dllexport) DWORD NvOptimusEnablement = 0x00000001;
	__declspec(dllexport) DWORD AmdPowerXpressRequestHighPerformance = 0x00000001;
}

void pump ()
{
	// Display the window
	MSG	msg;
	while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE))
	{
		TranslateMessage(&msg);
		DispatchMessage(&msg);
	}
}

INT_PTR CALLBACK MyDialogProc(
  HWND hwndDlg,  // handle to dialog box
  UINT uMsg,     // message
  WPARAM wParam, // first message parameter
  LPARAM lParam  // second message parameter
)
{
	return FALSE;
}

HWND SlashScreen = NULL;
HINSTANCE HInstance;

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE /* hPrevInstance */, LPSTR /* cmdline */, int /* nCmdShow */)
#else
int main(int argc, char **argv)
#endif
{
#if defined(_MSC_VER) && defined(_DEBUG)
	_CrtSetDbgFlag (_CRTDBG_ALLOC_MEM_DF | _CRTDBG_LEAK_CHECK_DF);
#endif

	// init the Nel context
	CApplicationContext *appContext = new CApplicationContext;

	// disable nldebug messages in logs in FV
#if FINAL_VERSION && defined(NL_RELEASE)
	DisableNLDebug = true;
#endif

	// don't create log.log anymore because client.log is used
	createDebug(nullptr, false);

	INelContext::getInstance().setWindowedApplication(true);

#ifndef NL_DEBUG
	INelContext::getInstance().getDebugLog()->removeDisplayer("DEFAULT_SD");
	INelContext::getInstance().getInfoLog()->removeDisplayer("DEFAULT_SD");
	INelContext::getInstance().getWarningLog()->removeDisplayer("DEFAULT_SD");
#endif // NL_DEBUG

	Args.setVersion(getDisplayVersion());
	Args.setDescription("Ryzom client");
	Args.addArg("n", "nopatch", "value", "Use this to not use patch system");
	Args.addArg("p", "profile", "id", "Use this profile to determine what directory to use by default");
	Args.addArg("l", "logsdir", "path", "Directory to use for log files");
	Args.addAdditionalArg("login", "Login to use", true, false);
	Args.addAdditionalArg("password", "Password to use", true, false);
	Args.addAdditionalArg("shard_id", "Shard ID to use", true, false);
	Args.addAdditionalArg("slot", "Char slot to use", true, false);
	ClientCtrl::addArgs(Args);
	WindowDesktop::addArgs(Args);

#ifdef TEST_CRASH_COUNTER
	Args.addArg("", "crash", "", "Crash client before init");
	Args.addArg("", "break", "", "Create a break point");
	Args.addArg("", "release", "", "Crash client after init");
#endif // TEST_CRASH_COUNTER

	// extract the 2 or 3 first param (argv[1], argv[2] and argv[3]) it must be <login> <password> [shardId]
#ifdef NL_OS_WINDOWS
	// the command line as the system has it, in UTF-8: the one of WinMain is in the code page of the system, without
	// the characters that page does not have (the name of a virtual desktop, a login, a path)
	if (!Args.parseCommandLine()) return 1;
#else
	if (!Args.parse(argc, argv)) return 1;
#endif
	WindowDesktop::init(Args);

	// no shard id in ring mode
	std::string sLoginShardId;

	if (Args.haveAdditionalArg("login"))
	{
		LoginLogin = Args.getAdditionalArg("login").front();

		if (Args.haveAdditionalArg("password"))
		{
			LoginPassword = Args.getAdditionalArg("password").front();

			// password in hexadecimal
			if (LoginPassword.compare(0, 2, "0x") == 0)
			{
				std::string decodedPassword;

				// decode password
				if (fromHexa(LoginPassword.substr(2), decodedPassword))
				{
					// only use it if real hexadecimal
					LoginPassword = decodedPassword;
				}
			}

			if (Args.haveAdditionalArg("shard_id"))
				sLoginShardId = Args.getAdditionalArg("shard_id").front();

			if (Args.haveAdditionalArg("slot"))
			{
				if (!fromString(Args.getAdditionalArg("slot").front(), LoginCharsel))
					LoginCharsel = -1;
			}
		}
	}

	if (sLoginShardId.empty() || !fromString(sLoginShardId, LoginShardId))
		LoginShardId = std::numeric_limits<uint32>::max();

	// if client_default.cfg is not in current directory, use application default directory.
	// Where the client keeps its files is decided by these two rules only: a startup directory that holds
	// client_default.cfg and can't be written to is an error (CClientConfig::init), not a reason to go elsewhere.
	// The reason is logged once the log file exists, which is created in the directory chosen here.
	const char *profileDirectoryReason = nullptr;
	if (Args.haveArg("p") || Args.haveLongArg("profile"))
	{
		profileDirectoryReason = "a profile is given on the command line";
	}
	else if (!CFile::isExists("client_default.cfg"))
	{
		profileDirectoryReason = "the startup directory has no client_default.cfg";
	}

	if (profileDirectoryReason)
	{
		std::string currentPath = CPath::getApplicationDirectory("Ryzom");

		// create parent directory
		if (!CFile::isExists(currentPath)) CFile::createDirectory(currentPath);

		// append profile ID to directory
		if (Args.haveArg("p") || Args.haveLongArg("profile"))
		{
			std::string profileId = Args.haveArg("p")
				? Args.getArg("p").front()
				: Args.getLongArg("profile").front();
			currentPath = NLMISC::CPath::standardizePath(currentPath) + profileId;

			if (!CFile::isExists(currentPath)) CFile::createDirectory(currentPath);
		}

		if (!CPath::setCurrentPath(currentPath)) return 1;
	}
	// override log directory if specified
	if (Args.haveArg("l") || Args.haveLongArg("logsdir"))
	{
		std::string logsPath = Args.haveArg("l")
			? Args.getArg("l").front()
			: Args.getLongArg("logsdir").front();
		if (!CFile::isExists(logsPath)) CFile::createDirectoryTree(logsPath);
		changeLogDirectory(logsPath);
	}

	// The client keeps client.cfg, its logs and its saves in the current directory, which the rules above chose.
	// It has to be able to write there: stop now and say what to do, and not later on the first file that fails.
	// (This is before the log file exists: the error is shown, and can't be written to that directory anyway.)
	if (!CFile::isDirectoryWritable("."))
	{
		if (profileDirectoryReason)
		{
			nlerror("The client can't write to '%s', the directory where it keeps its files (client.cfg, logs, saves): make that directory writable",
			    CPath::getCurrentPath().c_str());
		}
		else
		{
			nlerror("The client can't write to '%s', the directory it is started from. It keeps its files (client.cfg, logs, saves) there because that directory holds client_default.cfg: make that directory writable, or start the client with the option --profile to keep them in the per-user directory",
			    CPath::getCurrentPath().c_str());
		}
	}

	// Several clients may run from this directory. Each holds the lock of an instance file while it runs, the first
	// one that no other client holds, and names the files of its process after it: client.lock and client.log, then
	// clientb.lock and clientb.log, up to clientz (a log that grows too big goes to client000.log, clientb000.log ...).
	// This is before anything of the process is written there, its log first.
	for (char instance = 'a'; instance <= 'z' && !ClientInstanceLock.isLocked(); ++instance)
	{
		std::string suffix = instance == 'a' ? std::string() : std::string(1, instance);
		std::string lockFileName = "client" + suffix + ".lock";
		CFileLock::TResult result = ClientInstanceLock.tryLock(lockFileName);
		if (result == CFileLock::Locked)
		{
			ClientInstanceSuffix = suffix;
		}
		else if (result == CFileLock::Failed)
		{
			nlerror("The client can't lock its instance file '%s' in '%s' (%s). The clients of a directory each hold one of client.lock and clientb.lock to clientz.lock while they run. On a drive where files can't be locked, start the client with the option --profile to keep its files in a per-user directory",
			    lockFileName.c_str(), CPath::getCurrentPath().c_str(), ClientInstanceLock.getError().c_str());
		}
	}
	if (!ClientInstanceLock.isLocked())
	{
		nlerror("The client can't take any of the instance files client.lock and clientb.lock to clientz.lock in '%s': 26 clients run from this directory already. Close one of them, or start this one with the option --profile to keep its files in a per-user directory",
		    CPath::getCurrentPath().c_str());
	}

#ifdef TEST_CRASH_COUNTER
	if (Args.haveLongArg("crash"))
	{
		volatile int toto = *(int*)0;
	}
#endif // TEST_CRASH_COUNTER

#if defined(NL_OS_WINDOWS)

#ifdef TEST_CRASH_COUNTER
	if (Args.haveLongArg("break"))
	{
		__debugbreak();
	}
#endif // TEST_CRASH_COUNTER

	HInstance = hInstance;

	// Get the bitmap size
	HRSRC hrsrc = FindResource(HInstance, MAKEINTRESOURCE(IDB_SLASH_SCREEN), RT_BITMAP);
	nlassert (hrsrc);
	HGLOBAL hBitmap = LoadResource (HInstance, hrsrc);
	nlassert (hBitmap);
	BITMAP *bitmap = (BITMAP*)LockResource(hBitmap);
	nlassert (bitmap);
	int width = bitmap->bmWidth;
	int height = bitmap->bmHeight;

	// Look the command line to see if we have a cookie and a addr
	// A client on another virtual desktop (--desktop) has no splash screen: the system would show it on the desktop
	// shown for a moment before it moves it there (WindowDesktop)
	if (!WindowDesktop::isRequested())
	{
		SlashScreen = CreateDialog (hInstance, MAKEINTRESOURCE(IDD_SLASH_SCREEN), NULL, MyDialogProc);
		RECT rect;
		RECT rectDesktop;
		GetWindowRect (SlashScreen, &rect);
		GetWindowRect (GetDesktopWindow (), &rectDesktop);
		SetWindowPos (SlashScreen, HWND_TOP, (rectDesktop.right-rectDesktop.left-width)/2, (rectDesktop.bottom-rectDesktop.top-height)/2, width, height, 0);
		ShowWindow (SlashScreen, SW_SHOW);
	}

	pump ();

	// Delete all the .ttf file in the /data directory: only the client holding client.lock does, the clients started
	// beside it don't (ClientInstanceSuffix)
	if (ClientInstanceSuffix.empty())
	{
		vector<string> files;
		NLMISC::CPath::getPathContent ("data", false, false, true, files, NULL, true);
		uint i;
		for (i=0; i<files.size(); i++)
		{
			if (toLowerAscii(CFile::getExtension (files[i])) == "ttf")
				CFile::deleteFile (files[i]);
		}
	}

#else
	// TODO for Linux : splashscreen
#endif

	// initialize log
	initLog();

	// the control endpoint, when asked for: it serves the log from here on
	ClientCtrl::start(Args);

	if (profileDirectoryReason)
	{
		nlinfo("The client files (client.cfg, logs, saves) are in '%s' and not in the startup directory '%s': %s",
		    CPath::getCurrentPath().c_str(), Args.getStartupPath().c_str(), profileDirectoryReason);
	}

#ifdef RZ_USE_STEAM
	CSteamClient steamClient;

	if (steamClient.init()){
		LoginCustomParameters = "&steam_auth_session_ticket=" + steamClient.getAuthSessionTicket();
		string steamLanguage = steamClient.GameLanguageWebApiFormat();
		//change language full to right format

		if (steamLanguage != ClientCfg.LanguageCode)
		{
			nlinfo("Force Apply Steam Laguage: %s, current CFG Language %s", steamLanguage.c_str(), ClientCfg.LanguageCode.c_str());
			ClientCfg.ForceLanguage= true;
			ClientCfg.LanguageCode = steamLanguage;
		}
	}
#endif

#if !FINAL_VERSION
	LoginCustomParameters += "&dbg=1";
#endif

	// initialize patch manager and set the ryzom full path, before it's used
	CPatchManager *pPM = CPatchManager::getInstance();
	pPM->setRyzomFilename(Args.getProgramPath() + Args.getProgramName());

	/////////////////////////////////
	// Initialize the application. //
#ifndef TEST_CRASH_COUNTER
	RYZOM_TRY("Pre-Login Init")
		prelogInit();
	RYZOM_CATCH("Pre-Login Init")

	// Log the client and choose from shard
	RYZOM_TRY("Login")
	if (!ClientCfg.Local && (ClientCfg.TestBrowser || ClientCfg.FSHost.empty()))
	{
		if (login() == false)
		{
			quitCrashReport ();

#if !FINAL_VERSION
			// display the file access logger stats and clear out memory allocated for the file access logger
			//ICommand::execute("iFileAccessLogDisplay",*NLMISC::InfoLog);
			//ICommand::execute("iFileAccessLogStop",*NLMISC::InfoLog);
			//ICommand::execute("iFileAccessLogClear",*NLMISC::InfoLog);
#endif

			ClientCtrl::release("the login screen was left");
			release();

			// delete all logs and displayers when we're not using logs macros anymore
			destroyDebug();
			CLog::releaseProcessName();

			// delete the Nel context
			delete appContext;

			return EXIT_SUCCESS;
		}
	}
	RYZOM_CATCH("Login")

	// Finish inits
	RYZOM_TRY("Post-Login Init")
		postlogInit();
	RYZOM_CATCH("Post-Login Init")
#endif // TEST_CRASH_COUNTER

	//////////////////////////////////////////
	// The real main loop
	//////////////////////////////////////////
#ifdef TEST_CRASH_COUNTER
	bool ok = false;
#else // TEST_CRASH_COUNTER
	bool ok = true;
#endif // TEST_CRASH_COUNTER
	while(ok)
	{
		// hulud : memory snapshot to track reconnection memory leak
		/* static int pass = 0;
		string filename = "z_mem_connection_" + toString (pass++) + ".csv";
		nlverify (NLMEMORY::StatisticsReport (filename.c_str(), true)); */

		//////////////////////////////////////////
		// Manage the connection to the server. //
		RYZOM_TRY("Connection")
			// If the connection return false we just want to quit the game
			if(!connection(Cookie, FSAddr))
			{
				releaseOutGame();
				break;
			}
		RYZOM_CATCH("Connection")

		///////////////////////////////
		// Initialize the main loop. //
		RYZOM_TRY("Main loop initialisation")
			initMainLoop();
		RYZOM_CATCH("Main loop initialisation")

		//////////////////////////////////////////////////
		// Main loop (biggest part of the application). //
		RYZOM_TRY("Main loop")
			ok = !mainLoop();
		RYZOM_CATCH("Main loop")

		/////////////////////////////
		// Release all the memory. //
		if (!FarTP.isReselectingChar())
		{
			RYZOM_TRY("Main loop releasing")
				releaseMainLoop(!ok);
			RYZOM_CATCH("Main loop releasing")
		}

		// Offline client quit now
		if(ClientCfg.Local)
			break;
	}

#if !FINAL_VERSION
	// display the file access logger stats and clear out memory allocated for the file access logger
	//ICommand::execute("iFileAccessLogDisplay",*NLMISC::InfoLog);
	//ICommand::execute("iFileAccessLogStop",*NLMISC::InfoLog);
	//ICommand::execute("iFileAccessLogClear",*NLMISC::InfoLog);
#endif

	//CFile::createEmptyFile(getLogDirectory() + "during_release");

#ifdef TEST_CRASH_COUNTER
	if (Args.haveLongArg("release"))
	{
		volatile int toto = *(int*)0;
	}
#endif // TEST_CRASH_COUNTER

	// Final release
	// the endpoint goes first: nothing it serves may run on what the release takes down
	ClientCtrl::release("the client quit", true);
	RYZOM_TRY("Releasing")
		release();
	RYZOM_CATCH("Releasing")

#if FINAL_VERSION || defined (TEST_CRASH_COUNTER)
	quitCrashReport ();
#endif // FINAL_VERSION

	// delete all logs and displayers when we're not using logs macros anymore
	destroyDebug();
	CLog::releaseProcessName();
	// CCoTask::releaseInstance();

	// delete the Nel context
	delete appContext;

#ifdef NL_OS_WINDOWS
	/// always do a sanity check for early (in the sense of production days) memory coruption detection
	// _CrtCheckMemory();
#endif

	// EXIT of the Application.
	return EXIT_SUCCESS;

} // main/WinMain
