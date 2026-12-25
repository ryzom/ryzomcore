// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2010-2022  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2010  Robert TIMM (rti) <mail@rtti.de>
// Copyright (C) 2014  Laszlo KIS-ADAM (dfighter) <dfighter1985@gmail.com>
// Copyright (C) 2014-2020  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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

#include "stdopengl.h"
#include "driver_opengl.h"
#include "driver_opengl_extension.h"
#include "driver_opengl_vertex_buffer_hard.h"

// by default, we disable the windows menu keys (F10, ALT and ALT+SPACE key doesn't freeze or open the menu)
#define NL_DISABLE_MENU

#ifdef NL_OS_MAC
#	import "mac/cocoa_window_delegate.h"
#	import "mac/cocoa_application_delegate.h"
#	import <OpenGL/OpenGL.h>
#elif defined (NL_OS_UNIX)
#	ifdef HAVE_XRANDR
#		include <X11/extensions/Xrandr.h>
#	endif // HAVE_XRANDR
#	ifdef HAVE_XRENDER
#		include <X11/extensions/Xrender.h>
#	endif // HAVE_XRENDER
#	include <X11/Xatom.h>
#	define _NET_WM_STATE_REMOVE	0
#	define _NET_WM_STATE_ADD	1
#endif // NL_OS_UNIX

#include "nel/3d/u_driver.h"
#include "nel/misc/file.h"

using namespace std;
using namespace NLMISC;

#ifdef DEBUG_NEW
#define new DEBUG_NEW
#endif

namespace NL3D {

#ifdef NL_STATIC
#ifdef USE_OPENGLES
namespace NLDRIVERGLES {
#else
namespace NLDRIVERGL {
#endif
#endif

#ifdef NL_OS_WINDOWS

bool GlWndProc(CDriverGL *driver, HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	H_AUTO_OGL(GlWndProc)

	if (!driver)
		return false;

	if (hWnd == driver->_win)
	{
		// The pictures of the minimized window: the window declares that it supplies them when it is minimized,
		// until it is restored, and the requests of the desktop compositor are recorded. Nothing else is done
		// from here: the driver enters and leaves its picture mode between two frames (see swapBuffers). The
		// size the window had before it was minimized is the one the driver has before this message (the
		// client area of a minimized window is empty)
		driver->m_MinimizedPicture.processMessage(hWnd, message, wParam, lParam, driver->_CurrentMode.Width, driver->_CurrentMode.Height);
	}

	if(message == WM_SIZE)
	{
		if (driver->_CurrentMode.Windowed)
		{
			RECT rect;
			GetClientRect (driver->_win, &rect);

			// Setup gl viewport
			driver->_CurrentMode.Width = (uint16)(rect.right-rect.left);
			driver->_CurrentMode.Height = (uint16)(rect.bottom-rect.top);
		}
	}
	else if(message == WM_MOVE)
	{
		if (driver->_CurrentMode.Windowed)
		{
			RECT rect;
			GetWindowRect (hWnd, &rect);
			driver->_WindowX = rect.left;
			driver->_WindowY = rect.top;
		}
	}
	else if (message == WM_ACTIVATE)
	{
		WORD fActive = LOWORD(wParam);
		if (fActive == WA_INACTIVE)
		{
			driver->_WndActive = false;
		}
		else
		{
			driver->_WndActive = true;
		}
	}
	else if ((message == WM_SETFOCUS) || (message == WM_KILLFOCUS))
	{
		if (driver != NULL)
		{
			driver->_WindowFocus = (message == WM_SETFOCUS);
		}
	}

	bool trapMessage = false;
	if (driver->_EventEmitter.getNumEmitters() > 0)
	{
		CWinEventEmitter *we = NLMISC::safe_cast<CWinEventEmitter *>(driver->_EventEmitter.getEmitter(0));
		// Process the message by the emitter
		we->setHWnd(hWnd);
		trapMessage = we->processMessage (hWnd, message, wParam, lParam);
	}
	return trapMessage;
}

static LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	H_AUTO_OGL(DriverGL_WndProc);

	// Get the driver pointer..
	CDriverGL *pDriver=(CDriverGL*)GetWindowLongPtr (hWnd, GWLP_USERDATA);
	bool trapMessage = false;
	if (pDriver != NULL)
	{
		trapMessage = GlWndProc (pDriver, hWnd, message, wParam, lParam);
	}

	// we don't want Windows to erase background
	if (message == WM_ERASEBKGND)
	{
		return TRUE;
	}

	if (message == WM_SYSCOMMAND)
	{
		switch (wParam)
		{
#ifdef NL_DISABLE_MENU
			// disable menu (F10, ALT and ALT+SPACE key doesn't freeze or open the menu)
			case SC_KEYMENU:
#endif // NL_DISABLE_MENU

			// Screensaver Trying To Start?
			case SC_SCREENSAVE:

			// Monitor Trying To Enter Powersave?
			case SC_MONITORPOWER:

			// Prevent From Happening
			return 0;

			default:
			break;
		}
	}

	// disable menu (default ALT-F4 behavior is disabled)
	if (message == WM_CLOSE)
	{
		if(pDriver && pDriver->ExitFunc)
		{
			pDriver->ExitFunc();
		}
		else
		{
#ifndef NL_DISABLE_MENU
			// if we don't disable menu, alt F4 make a direct exit else we discard the message
			exit(0);
#endif // NL_DISABLE_MENU
		}
		return 0;
	}

#ifdef WM_UNICHAR
	// https://docs.microsoft.com/en-us/windows/win32/inputdev/wm-unichar
	if (message == WM_UNICHAR)
		return (wParam == UNICODE_NOCHAR);
#endif

	return trapMessage ? 0 : DefWindowProcW(hWnd, message, wParam, lParam);
}

#elif defined (NL_OS_MAC)

bool GlWndProc(CDriverGL *driver, const void* e)
{
	H_AUTO_OGL(GlWndProc)

	if(!driver)
		return false;

	NSEvent* event = [NSEvent eventWithEventRef:e];
	// NSLog(@"NSEvent in GlWndProc %@", event);

	return driver->_EventEmitter.processMessage(event);
}

// ***************************************************************************
void CDriverGL::updateWindowFocus()
{
	// The focus is the key state of the window holding the view, in fullscreen too.
	if (_win == EmptyWindow)
		return;

	bool focus = [[containerView() window] isKeyWindow] == YES;
	if (focus == _WindowFocus)
		return;

	_WindowFocus = focus;
	_EventEmitter.postFocusEvent(focus);

	// a relative mouse would keep the cursor still for the other applications
	updateMouseRelative();
}

#elif defined (NL_OS_UNIX)

static Atom XA_WM_STATE = 0;
static Atom XA_WM_STATE_FULLSCREEN = 0;
static Atom XA_WM_STATE_HIDDEN = 0;
static Atom XA_WM_ICON = 0;
static Atom XA_WM_WINDOW_TYPE = 0;
static Atom XA_WM_WINDOW_TYPE_NORMAL = 0;
static Atom XA_FRAME_EXTENTS = 0;

// The X error handler is for the whole process, while each driver opens its own display: the handler
// is set when a display opens, and the one it replaced is set back when the last display closes
static uint s_OpenDisplays = 0;
static XErrorHandler s_PreviousXErrorsHandler = nullptr;

sint nelXErrorsHandler(Display *dpy, XErrorEvent *e)
{
	char buf[80];
	XGetErrorText(dpy, e->error_code, buf, sizeof(buf));
	nlwarning("3D: XError: %s", buf);
	return 1;
}

// A window manager that follows the Extended Window Manager Hints lists _NET_WM_STATE_HIDDEN in the _NET_WM_STATE
// property of a window while the window is minimized, and not while the window is only on another desktop. This
// reads the list from the X server: the changes of the property are events of the window (PropertyNotify), so
// that it is read when it changed and not every frame.
static bool isWindowStateHidden(Display *dpy, Window win)
{
	Atom type_return = 0;
	int format_return = 0;
	unsigned long nitems_return = 0;
	unsigned long bytes_after_return = 0;
	unsigned char *data = nullptr;

	// the list has a few atoms, one for each state the window is in
	int status = XGetWindowProperty(dpy, win, XA_WM_STATE, 0, 1024, False, XA_ATOM, &type_return, &format_return, &nitems_return, &bytes_after_return, &data);

	bool hidden = false;

	// a window without the property is in none of the states
	if (status == Success && type_return == XA_ATOM && format_return == 32 && data)
	{
		// Xlib gives the items of a property of format 32 as long, which is the size of an Atom
		const Atom *states = (const Atom *)data;
		for (unsigned long i = 0; i < nitems_return; ++i)
		{
			if (states[i] == XA_WM_STATE_HIDDEN)
			{
				hidden = true;
				break;
			}
		}
	}

	if (data)
		XFree(data);

	return hidden;
}

bool GlWndProc(CDriverGL *driver, XEvent &e)
{
	H_AUTO_OGL(GlWndProc)

	if (!driver)
		return false;

	// nlinfo("3D: glop %d %d", e.type, e.xmap.window);

	// disable menu (default ALT-F4 behavior is disabled)
	switch(e.type)
	{
		case DestroyNotify:

		if(driver && driver->ExitFunc)
		{
			driver->ExitFunc();
		}
		else
		{
#ifndef NL_DISABLE_MENU
			// if we don't disable menu, alt F4 make a direct exit else we discard the message
			exit(0);
#endif // NL_DISABLE_MENU
		}
		break;

		case MapNotify:
		driver->_WndActive = true;
		break;

		case UnmapNotify:
		driver->_WndActive = false;
		break;

		case PropertyNotify:
		// the window manager minimized or restored the window, or changed another of its states
		if (e.xproperty.window == (Window)driver->_win && e.xproperty.atom == XA_WM_STATE)
			driver->_WindowMinimized = e.xproperty.state == PropertyNewValue && isWindowStateHidden(driver->_dpy, driver->_win);
		// (not answered as handled: the change of a property is nothing the driver takes from an application
		// that looks at the answer for its own handling)
		return false;

		case Expose:
//		nlwarning("Expose event");
		break;

		case ConfigureNotify:

		if (driver->_WndActive)
		{
			if (driver->_CurrentMode.Windowed)
			{
				Atom type_return = 0;
				int format_return = 0;
				unsigned long nitems_return = 0;
				unsigned long bytes_after_return = 0;
				long *data = nullptr;

				int status = XGetWindowProperty(driver->_dpy, driver->_win, XA_FRAME_EXTENTS, 0, 4, False, XA_CARDINAL, &type_return, &format_return, &nitems_return, &bytes_after_return, (unsigned char**)&data);

				// succeeded to retrieve decoration size
				if (status == Success && type_return == XA_CARDINAL && format_return == 32 && nitems_return == 4 && data)
				{
					driver->_DecorationWidth = data[0];
					driver->_DecorationHeight = data[2];
				}
				else
				{
					// use difference between current position and previous one (set by application)
					driver->_DecorationWidth = e.xconfigure.x - driver->_WindowX;
					driver->_DecorationHeight = e.xconfigure.y - driver->_WindowY;
				}

				// don't allow negative decoration sizes
				if (driver->_DecorationWidth < 0) driver->_DecorationWidth = 0;
				if (driver->_DecorationHeight < 0) driver->_DecorationHeight = 0;

				driver->_WindowX = e.xconfigure.x - driver->_DecorationWidth;
				driver->_WindowY = e.xconfigure.y - driver->_DecorationHeight;
			}
			else
			{
				// fullscreen
				driver->_WindowX = e.xconfigure.x;
				driver->_WindowY = e.xconfigure.y;
			}

			driver->_CurrentMode.Width = e.xconfigure.width;
			driver->_CurrentMode.Height = e.xconfigure.height;
		}

		break;

		case FocusIn:
		{
			driver->_WindowFocus = true;
			return driver->_EventEmitter.processMessage(e);
		}

		case FocusOut:
		{
			driver->_WindowFocus = false;
			return driver->_EventEmitter.processMessage(e);
		}

		default:

		// Process the message by the emitter
		return driver->_EventEmitter.processMessage(e);
	}

	return true;
}

#endif // NL_OS_UNIX

// ***************************************************************************
bool CDriverGL::init (uintptr_t windowIcon, emptyProc exitFunc)
{
	H_AUTO_OGL(CDriverGL_init)

	ExitFunc = exitFunc;

	createCursors();

#ifdef NL_OS_WINDOWS
	WNDCLASSW		wc;

	if (!_Registered)
	{
		memset(&wc,0,sizeof(wc));
		wc.style			= CS_HREDRAW | CS_VREDRAW ;//| CS_DBLCLKS;
		wc.lpfnWndProc		= (WNDPROC)WndProc;
		wc.cbClsExtra		= 0;
		wc.cbWndExtra		= 0;
		wc.hInstance		= GetModuleHandleW(NULL);
		wc.hIcon			= (HICON)windowIcon;
		wc.hCursor			= _DefaultCursor;
		wc.hbrBackground	= WHITE_BRUSH;
		wc.lpszClassName	= L"NLClass";
		wc.lpszMenuName		= NULL;
		if ( !RegisterClassW(&wc) )
		{
			return false;
		}
		_Registered=1;
	}

	// Backup monitor color parameters
	HDC dc = CreateDCA ("DISPLAY", NULL, NULL, NULL);
	if (dc)
	{
		_NeedToRestoreGammaRamp = GetDeviceGammaRamp (dc, _GammaRampBackuped) != FALSE;

		// Delete the DC (one that CreateDC made is deleted, not released)
		DeleteDC(dc);
	}
	else
	{
		nlwarning ("(CDriverGL::init): can't create DC");
	}

	// ati specific : try to retrieve driver version
	retrieveATIDriverVersion();
#elif defined(NL_OS_MAC)

	nlunreferenced(windowIcon);

	// autorelease pool for memory management
	_autoreleasePool = [[NSAutoreleasePool alloc] init];

	// init the application object
	[NSApplication sharedApplication];

#elif defined (NL_OS_UNIX)

	nlunreferenced(windowIcon);

	_dpy = XOpenDisplay(nullptr);

	if (_dpy == nullptr)
	{
		// no fatal error: setDisplay refuses the display, and the application says so in its own words
		const char *displayName = getenv("DISPLAY");
		nlwarning("3D: XOpenDisplay failed on '%s', there is no connection to an X server", displayName ? displayName : "(DISPLAY is not set)");
		return false;
	}

	nldebug("3D: XOpenDisplay on '%s' OK", XDisplayString(_dpy));

	_xrandr_version = 0;

#ifdef HAVE_XRANDR
	_OldSizeID = 0;
	sint xrandr_major, xrandr_minor;
	if (XRRQueryVersion(_dpy, &xrandr_major, &xrandr_minor))
	{
		_xrandr_version = xrandr_major * 100 + xrandr_minor;
		nlinfo("3D: XRandR %d.%d found", xrandr_major, xrandr_minor);
	}
#endif // HAVE_XRANDR

	_xvidmode_version = 0;

#ifdef XF86VIDMODE
	sint event = 0, error = -1, vm_major = 0, vm_minor = 0;
	if (XF86VidModeQueryExtension(_dpy, &event, &error) && XF86VidModeQueryVersion(_dpy, &vm_major, &vm_minor))
	{
		_xvidmode_version = vm_major * 100 + vm_minor;
		nlinfo("3D: XF86VidMode %d.%d found", vm_major, vm_minor);
	}
#endif

	_xrender_version = 0;

#ifdef HAVE_XRENDER
	sint xrender_major, xrender_event, xrender_error;
	if (XQueryExtension(_dpy, "RENDER", &xrender_major, &xrender_event, &xrender_error) &&
		XRenderQueryExtension(_dpy, &xrender_event, &xrender_error))
	{
		sint xrender_minor = 0;
		XRenderQueryVersion(_dpy, &xrender_major, &xrender_minor);
		_xrender_version = xrender_major * 100 + xrender_minor;
		nlinfo("3D: XRender %d.%d found", xrender_major, xrender_minor);
	}
#endif // HAVE_XRENDER

	nldebug("3D: Available X Extensions:");

	if (DebugLog)
	{
		// list all supported extensions
		sint nextensions = 0;
		char **extensions = XListExtensions(_dpy, &nextensions);

		for(sint i = 0; i < nextensions; ++i)
		{
			if(i%5==0) DebugLog->displayRaw("3D:     ");
			DebugLog->displayRaw("%s ", extensions[i]);
			if(i%5==4) DebugLog->displayRaw("\n");
		}

		DebugLog->displayRaw("\n");

		XFreeExtensionList(extensions);
	}

	// set default X errors handler
	XErrorHandler previousXErrorsHandler = XSetErrorHandler(nelXErrorsHandler);
	if (s_OpenDisplays++ == 0)
		s_PreviousXErrorsHandler = previousXErrorsHandler;

	// define Atoms
	XA_WM_STATE = XInternAtom(_dpy, "_NET_WM_STATE", False);
	XA_WM_STATE_FULLSCREEN = XInternAtom(_dpy, "_NET_WM_STATE_FULLSCREEN", False);
	XA_WM_STATE_HIDDEN = XInternAtom(_dpy, "_NET_WM_STATE_HIDDEN", False);
	XA_WM_ICON = XInternAtom(_dpy, "_NET_WM_ICON", False);
	XA_WM_WINDOW_TYPE = XInternAtom(_dpy, "_NET_WM_WINDOW_TYPE", False);
	XA_WM_WINDOW_TYPE_NORMAL = XInternAtom(_dpy, "_NET_WM_WINDOW_TYPE_NORMAL", False);
	XA_FRAME_EXTENTS = XInternAtom(_dpy, "_NET_FRAME_EXTENTS", False);

#endif

	return true;
}

// ***************************************************************************
bool CDriverGL::unInit()
{
	H_AUTO_OGL(CDriverGL_unInit)

	if (!_CurrentMode.Windowed)
	{
		restoreScreenMode();
		showCursor(true);

		_CurrentMode.Windowed = true;
	}

#ifdef NL_OS_WINDOWS

#ifndef USE_OPENGLES
	// Off-screen rendering ?
	if (_PBuffer)
	{
		nwglReleasePbufferDCARB(_PBuffer, _hDC);
		nwglDestroyPbufferARB(_PBuffer);
		_PBuffer = NULL;
	}
#endif

	if (_Registered && !UnregisterClassW(L"NLClass", GetModuleHandle(NULL)))
	{
		nlwarning("Can't unregister NLClass");
	}
	_Registered = 0;

	// Restore monitor color parameters, when this driver changed them: a ramp it never wrote is the desktop's own,
	// which may have changed since the backup
	if (_NeedToRestoreGammaRamp && m_GammaRampWritten)
	{
		HDC dc = CreateDCA("DISPLAY", NULL, NULL, NULL);
		if (dc)
		{
			if (!SetDeviceGammaRamp(dc, _GammaRampBackuped))
				nlwarning("(CDriverGL::release): SetDeviceGammaRamp failed");

			// Delete the DC
			DeleteDC(dc);
		}
		else
		{
			nlwarning("(CDriverGL::release): can't create DC");
		}
		m_GammaRampWritten = false;
	}

#elif defined(NL_OS_MAC)

	[_autoreleasePool release];

#elif defined (NL_OS_UNIX)

	if (_dpy)
	{
		// restore the X errors handler when no other driver has a display open
		nlassert(s_OpenDisplays > 0);
		if (--s_OpenDisplays == 0)
			XSetErrorHandler(s_PreviousXErrorsHandler);

		XCloseDisplay(_dpy);
		_dpy = nullptr;
	}

#endif // NL_OS_UNIX

	return true;
}

void CDriverGL::setWindowIcon(const std::vector<NLMISC::CBitmap> &bitmaps)
{
	if (_win == EmptyWindow)
		return;

#if defined(NL_OS_WINDOWS)

	static HICON winIconBig = NULL;
	static HICON winIconSmall = NULL;

	if (winIconBig)
	{
		DestroyIcon(winIconBig);
		winIconBig = NULL;
	}

	if (winIconSmall)
	{
		DestroyIcon(winIconSmall);
		winIconSmall = NULL;
	}

	sint smallIndex = -1;
	uint smallWidth = GetSystemMetrics(SM_CXSMICON);
	uint smallHeight = GetSystemMetrics(SM_CYSMICON);

	sint bigIndex = -1;
	uint bigWidth = GetSystemMetrics(SM_CXICON);
	uint bigHeight = GetSystemMetrics(SM_CYICON);

	// find icons with the exact size
	for(uint i = 0; i < bitmaps.size(); ++i)
	{
		if (smallIndex == -1 &&	bitmaps[i].getWidth() == smallWidth &&	bitmaps[i].getHeight() == smallHeight)
			smallIndex = i;

		if (bigIndex == -1 && bitmaps[i].getWidth() == bigWidth && bitmaps[i].getHeight() == bigHeight)
			bigIndex = i;
	}

	// find icons with taller size (we will resize them)
	for(uint i = 0; i < bitmaps.size(); ++i)
	{
		if (smallIndex == -1 && bitmaps[i].getWidth() >= smallWidth && bitmaps[i].getHeight() >= smallHeight)
			smallIndex = i;

		if (bigIndex == -1 && bitmaps[i].getWidth() >= bigWidth && bitmaps[i].getHeight() >= bigHeight)
			bigIndex = i;
	}

	if (smallIndex > -1)
		convertBitmapToIcon(bitmaps[smallIndex], winIconSmall, smallWidth, smallHeight, 32);

	if (bigIndex > -1)
		convertBitmapToIcon(bitmaps[bigIndex], winIconBig, bigWidth, bigHeight, 32);

	if (winIconBig)
	{
		SendMessageA(_win, WM_SETICON, 0 /* ICON_SMALL */, (LPARAM)winIconSmall);
		SendMessageA(_win, WM_SETICON, 1 /* ICON_BIG */, (LPARAM)winIconBig);
	}
	else
	{
		SendMessageA(_win, WM_SETICON, 0 /* ICON_SMALL */, (LPARAM)winIconSmall);
		SendMessageA(_win, WM_SETICON, 1 /* ICON_BIG */, (LPARAM)winIconSmall);
	}

#elif defined(NL_OS_MAC)

	// nothing to do, on Mac OS X, only windows representing a file have icons

#elif defined(NL_OS_UNIX)

	std::vector<long> icon_data;

	if (!bitmaps.empty())
	{
		// process each bitmap
		for(uint i = 0; i < bitmaps.size(); ++i)
		{
			convertBitmapToIcon(bitmaps[i], icon_data);
		}
	}

	if (!icon_data.empty())
	{
		// change window icon
		XChangeProperty(_dpy, _win, XA_WM_ICON, XA_CARDINAL, 32, PropModeReplace, (const unsigned char *) &icon_data[0], icon_data.size());
	}
	else
	{
		// delete window icon if no bitmap is available
		XDeleteProperty(_dpy, _win, XA_WM_ICON);
	}

#endif // NL_OS_WINDOWS
}

// --------------------------------------------------
#if defined(NL_OS_UNIX) && !defined(NL_OS_MAC)
static Bool WaitForNotify( Display *dpy, XEvent *event, XPointer arg ) {
	return (event->type == MapNotify) && (event->xmap.window == reinterpret_cast<Window>(arg));
}
#endif
bool CDriverGL::setDisplay(nlWindow wnd, const GfxMode &mode, bool show, bool resizeable)
{
	H_AUTO_OGL(CDriverGL_setDisplay)

	// the report of the driver has this display as refused, unless the end of this function is reached
	CDisplayReportScope reportScope(*this);

	if (!mode.OffScreen)
		NLMISC::INelContext::getInstance().setWindowedApplication(true);

	_win = EmptyWindow;

	_WindowVisible = false;
	_Resizable = resizeable;
	_DestroyWindow = false;

#ifdef NL_OS_WINDOWS

	// Init pointers
#ifndef USE_OPENGLES
	_PBuffer = NULL;
	_hRC = NULL;
	_hDC = NULL;
#endif

	// Driver caps.
	//=============
	// Retrieve the WGL extensions before init the driver.

	// Offscreen mode ?
	if (mode.OffScreen)
	{
		_CurrentMode.OffScreen = true;
		if (!createWindow(mode)) return false;

		HWND tmpHWND = _win;
		int width = mode.Width;
		int height = mode.Height;

#ifdef USE_OPENGLES
		// TODO: implement for OpenGL ES 1.x
#else
		// resize the window
		RECT rc;
		SetRect (&rc, 0, 0, width, height);
		AdjustWindowRectEx (&rc, GetWindowStyle (_win), GetMenu (_win) != NULL, GetWindowExStyle (_win));
		SetWindowPos (_win, NULL, 0, 0, rc.right - rc.left, rc.bottom - rc.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE );

		// Get the
		HDC tempHDC = GetDC(tmpHWND);

		_CurrentMode.Depth = uint8(GetDeviceCaps(tempHDC,BITSPIXEL));

		// ---
		memset(&_pfd,0,sizeof(_pfd));
		_pfd.nSize        = sizeof(_pfd);
		_pfd.nVersion     = 1;
		_pfd.dwFlags      = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
		_pfd.iPixelType   = PFD_TYPE_RGBA;
		_pfd.cColorBits   = _CurrentMode.Depth;

		// Choose best suited Depth Buffer.
		if(_CurrentMode.Depth<=16)
		{
			_pfd.cDepthBits   = 16;
		}
		else
		{
			_pfd.cDepthBits = 24;
			_pfd.cAlphaBits	= 8;
		}
		_pfd.iLayerType	  = PFD_MAIN_PLANE;
		int pf=ChoosePixelFormat(tempHDC,&_pfd);
		if (!pf)
		{
			nlwarning ("CDriverGL::setDisplay: ChoosePixelFormat failed");
			DestroyWindow (tmpHWND);
			return false;
		}
		if ( !SetPixelFormat(tempHDC,pf,&_pfd) )
		{
			nlwarning ("CDriverGL::setDisplay: SetPixelFormat failed");
			DestroyWindow (tmpHWND);
			return false;
		}

		// Create gl context
		HGLRC tempGLRC = wglCreateContext(tempHDC);
		if (tempGLRC == NULL)
		{
			DWORD error = GetLastError ();
			nlwarning ("CDriverGL::setDisplay: wglCreateContext failed: 0x%x", error);
			DestroyWindow (tmpHWND);
			_PBuffer = NULL;
			_win = EmptyWindow;
			_hRC = NULL;
			_hDC = NULL;
			return false;
		}

		// Make the context current
		if (!wglMakeCurrent(tempHDC,tempGLRC))
		{
			DWORD error = GetLastError ();
			nlwarning ("CDriverGL::setDisplay: wglMakeCurrent failed: 0x%x", error);
			wglDeleteContext (tempGLRC);
			DestroyWindow (tmpHWND);
			_PBuffer = NULL;
			_win = EmptyWindow;
			_hRC = NULL;
			_hDC = NULL;
			return false;
		}

		// Register WGL functions
#ifdef USE_OPENGLES
		registerEGlExtensions (_Extensions, tempHDC);
#else
		registerWGlExtensions (_Extensions, tempHDC);
#endif

		HDC hdc = wglGetCurrentDC ();

		if (hdc == NULL)
		{
			DWORD error = GetLastError ();
			nlwarning ("CDriverGL::setDisplay: wglGetCurrentDC failed: 0x%x", error);
			DestroyWindow (tmpHWND);
			_PBuffer = NULL;
			_win = EmptyWindow;
			_hRC = NULL;
			_hDC = NULL;
			return false;
		}

		// Get ready to query for a suitable pixel format that meets our
		// minimum requirements.
		int iattributes[2*20];
		float fattributes[2*20];
		int niattribs = 0;

		// Attribute arrays must be "0" terminated - for simplicity, first
		// just zero-out the array then fill from left to right.
		for ( int a = 0; a < 2*20; a++ )
		{
			iattributes[a] = 0;
			fattributes[a] = 0;
		}

		// Since we are trying to create a pbuffer, the pixel format we
		// request (and subsequently use) must be "buffer capable".
		iattributes[2*niattribs ] = WGL_DRAW_TO_PBUFFER_ARB;
		iattributes[2*niattribs+1] = true;
		niattribs++;

		// We require a minimum of 24-bit depth.
		iattributes[2*niattribs ] = WGL_DEPTH_BITS_ARB;
		iattributes[2*niattribs+1] = 24;
		niattribs++;

		// We require a minimum of 8-bits for each R, G, B, and A.
		iattributes[2*niattribs ] = WGL_RED_BITS_ARB;
		iattributes[2*niattribs+1] = 8;
		niattribs++;
		iattributes[2*niattribs ] = WGL_GREEN_BITS_ARB;
		iattributes[2*niattribs+1] = 8;
		niattribs++;
		iattributes[2*niattribs ] = WGL_BLUE_BITS_ARB;
		iattributes[2*niattribs+1] = 8;
		niattribs++;
		iattributes[2*niattribs ] = WGL_ALPHA_BITS_ARB;
		iattributes[2*niattribs+1] = 8;
		niattribs++;

		// Now obtain a list of pixel formats that meet these minimum
		// requirements.
		int pformat[20];
		unsigned int nformats;
		if ( !nwglChoosePixelFormatARB ( hdc, iattributes, fattributes,
			20, pformat, &nformats ) )
		{
			nlwarning ( "pbuffer creation error: Couldn't find a suitable pixel format." );
			wglDeleteContext (tempGLRC);
			DestroyWindow (tmpHWND);
			return false;
		}

		/* After determining a compatible pixel format, the next step is to create a pbuffer of the
			chosen format. Fortunately this step is fairly easy, as you merely select one of the formats
			returned in the list in step #2 and call the function: */
		int iattributes2[1] = {0};
		// int iattributes2[] = {WGL_PBUFFER_LARGEST_ARB, 1, 0};
		_PBuffer = nwglCreatePbufferARB( hdc, pformat[0], width, height, iattributes2 );
		if (_PBuffer == NULL)
		{
			DWORD error = GetLastError ();
			nlwarning ("CDriverGL::setDisplay: wglCreatePbufferARB failed: 0x%x", error);
			wglDeleteContext (tempGLRC);

			DestroyWindow (tmpHWND);
			_PBuffer = NULL;
			_win = EmptyWindow;
			_hRC = NULL;
			_hDC = NULL;
			return false;
		}

		/* After creating a pbuffer, you may use this functions to determine the dimensions of the pbuffer actually created. */
		if ( !nwglQueryPbufferARB( _PBuffer, WGL_PBUFFER_WIDTH_ARB, (int*)&width ) )
		{
			DWORD error = GetLastError ();
			nlwarning ("CDriverGL::setDisplay: wglQueryPbufferARB failed: 0x%x", error);
			wglDeleteContext (tempGLRC);
			DestroyWindow (tmpHWND);
			_PBuffer = NULL;
			_win = EmptyWindow;
			_hRC = NULL;
			_hDC = NULL;
			return false;
		}

		if ( !nwglQueryPbufferARB( _PBuffer, WGL_PBUFFER_HEIGHT_ARB, (int*)&height ) )
		{
			DWORD error = GetLastError ();
			nlwarning ("CDriverGL::setDisplay: wglQueryPbufferARB failed: 0x%x", error);
			wglDeleteContext (tempGLRC);
			DestroyWindow (tmpHWND);
			_PBuffer = NULL;
			_win = EmptyWindow;
			_hRC = NULL;
			_hDC = NULL;
			return false;
		}

		_CurrentMode.Width = width;
		_CurrentMode.Height = height;

		/* The next step is to create a device context for the newly created pbuffer. To do this,
			call to the function: */
		_hDC = nwglGetPbufferDCARB( _PBuffer );
		if (_hDC == NULL)
		{
			DWORD error = GetLastError ();
			nlwarning ("CDriverGL::setDisplay: wglGetPbufferDCARB failed: 0x%x", error);
			nwglDestroyPbufferARB( _PBuffer );

			wglDeleteContext (tempGLRC);

			DestroyWindow (tmpHWND);
			_PBuffer = NULL;
			_win = EmptyWindow;
			_hRC = NULL;
			_hDC = NULL;
			return false;
		}

		/* The final step of pbuffer creation is to create an OpenGL rendering context and
			associate it with the handle for the pbuffer's device context created in step #4. This is done as follows */
		_hRC = wglCreateContext( _hDC );
		if (_hRC == NULL)
		{
			DWORD error = GetLastError ();
			nlwarning ("CDriverGL::setDisplay: wglCreateContext failed: 0x%x", error);
			nwglReleasePbufferDCARB( _PBuffer, _hDC );
			nwglDestroyPbufferARB( _PBuffer );
			wglDeleteContext (tempGLRC);
			DestroyWindow (tmpHWND);
			_PBuffer = NULL;
			_win = EmptyWindow;
			_hRC = NULL;
			_hDC = NULL;
			return false;
		}

		// Get the depth
		_CurrentMode.Depth = uint8(GetDeviceCaps (_hDC, BITSPIXEL));

		// Destroy the temp gl context
#ifdef USE_OPENGLES
		if (!eglDestroyContext(_EglDisplay, _EglContext);)
		{
			DWORD error = GetLastError ();
			nlwarning ("CDriverGL::setDisplay: wglDeleteContext failed: 0x%x", error);
		}
#else
		if (!wglDeleteContext (tempGLRC))
		{
			DWORD error = GetLastError ();
			nlwarning ("CDriverGL::setDisplay: wglDeleteContext failed: 0x%x", error);
		}
#endif

		// Destroy the temp windows
		if (!DestroyWindow (tmpHWND))
			nlwarning ("CDriverGL::setDisplay: DestroyWindow failed");

		/* After a pbuffer has been successfully created you can use it for off-screen rendering. To do
			so, you'll first need to bind the pbuffer, or more precisely, make its GL rendering context
			the current context that will interpret all OpenGL commands and state changes. */
		if (!wglMakeCurrent(_hDC,_hRC))
		{
			DWORD error = GetLastError ();
			nlwarning ("CDriverGL::setDisplay: wglMakeCurrent failed: 0x%x", error);

#ifdef USE_OPENGLES
			eglDestroyContext(_EglDisplay, _EglContext);
#else
			wglDeleteContext (_hRC);
			nwglReleasePbufferDCARB( _PBuffer, _hDC );
			nwglDestroyPbufferARB( _PBuffer );
#endif

			DestroyWindow (tmpHWND);
			_PBuffer = NULL;
			_win = EmptyWindow;
			_hRC = NULL;
			_hDC = NULL;
			return false;
		}
#endif
	}
	else
	{
		if (wnd == EmptyWindow)
		{
			if (!createWindow(mode))
				return false;
		}
		else
		{
			_win = wnd;
		}

		// associate OpenGL driver to window
		SetWindowLongPtr(_win, GWLP_USERDATA, (LONG_PTR)this);

		createContext();
	}

	/// release old emitter
	while (_EventEmitter.getNumEmitters() != 0)
	{
		_EventEmitter.removeEmitter(_EventEmitter.getEmitter(_EventEmitter.getNumEmitters() - 1));
	}

	NLMISC::CWinEventEmitter *we = new NLMISC::CWinEventEmitter;

	// setup the event emitter, and try to retrieve a direct input interface
	_EventEmitter.addEmitter(we, true /*must delete*/); // the main emitter

#elif defined(NL_OS_MAC)

	if (wnd == EmptyWindow)
	{
		if (!createWindow(mode))
			return false;
	}
	else
	{
		_win = wnd;

		/* The NSView* extracted from a QWidget using winId() has bounds set to
		 * (QWidget::x(), QWidget::y(), QWidget::width(), QWidget::height()).
		 * This causes cocoa to draw at an offset of x(), y() leaving an unhandled
		 * border in the NSView. The code below fixes this by translating the
		 * coordinate system of the NSView back to 0,0.
		 * In my opinion this is an error in Qt since QWidget::x/y() are relative to
		 * parent and [NSView bounds.origin] is relative to it's own coordinate
		 * system. This are incompatible notations. Qt should handle the conversion.
		 * Fixes: #1013 Viewport size when embedding NeL Cocoa view in Qt
		 *   (issue 1013 of the former issue tracker)
		 */
		NSView* view = (NSView*)wnd;
		if(view.frame.origin.x != 0 || view.frame.origin.y != 0) {
			[view setBoundsOrigin:view.frame.origin];
		}
	}

	// setup opengl settings
	NSOpenGLPixelFormatAttribute att[] =
	{
		NSOpenGLPFADoubleBuffer,
		NSOpenGLPFAColorSize,    24,
		NSOpenGLPFADepthSize,    24,
		NSOpenGLPFAAlphaSize,     8,
		NSOpenGLPFAStencilSize,   8,
		NSOpenGLPFANoRecovery,
		NSOpenGLPFAAccelerated,
		NSOpenGLPFABackingStore,
		0
	};

	// put the settings into a format object
	NSOpenGLPixelFormat* format =
		[[NSOpenGLPixelFormat alloc] initWithAttributes:att];

	if (!format)
	{
		// no fatal error: the application says in its own words that it has no display. What was made so
		// far goes: the window, if it is the driver's (no view of this display exists yet)
		nlwarning("3D: Cannot create the NSOpenGLPixelFormat, no renderer gives the pixel format the driver asks for");
		_glView = nil;
		destroyWindow();
		return false;
	}

	// intially set height/width, further updates through CocoaOpenGLView
	_CurrentMode.Height = mode.Height;
	_CurrentMode.Width = mode.Width;

	// create a opengl view with the created format
	_glView = [[CocoaOpenGLView alloc]
		initWithFrame:NSMakeRect(0, 0, mode.Width, mode.Height)
		pixelFormat:format];

	if (!_glView)
	{
		nlwarning("3D: Cannot create the OpenGL view");
		[format release];
		destroyWindow();
		return false;
	}

	// The driver, the mouse and the window sizes all count in points. Built with a 10.15 or newer SDK, a view
	// renders at the pixel size of a Retina screen by default, so the picture would fill only a quarter of it
	// and the cursor would miss the buttons: draw at point size and let the system scale it up
	[_glView setWantsBestResolutionOpenGLSurface:NO];

	// tell the view about the driver so the view is able to update "window" size
	[_glView setDriver:this];

	// make the view automatically fit the super view
	[_glView setAutoresizingMask: NSViewHeightSizable | NSViewWidthSizable];

	// put the open gl view into the dummy view contained in the window
	[containerView() addSubview:_glView];

	// adjust size
	[_glView setFrame: [containerView() frame]];

	// create a opengl context for the view
	_ctx = [_glView openGLContext];

	if (!_ctx)
	{
		// the view is in the container by now, which for a view of the application is not the driver's to
		// release: the view leaves it here
		nlwarning("3D: Cannot create the OpenGL context of the view");
		[format release];
		[_glView removeFromSuperview];
		[_glView release];
		_glView = nil;
		destroyWindow();
		return false;
	}

	// free the pixel format object
	[format release];

	// let the open gl view handle the input
	[[containerView() window] makeFirstResponder:_glView];

	// prevents scrambled content in the view before first swap
	[_ctx flushBuffer];
	[_glView display];

	// Set context as thread context
	CGLSetCurrentContext((CGLContextObj)[_ctx CGLContextObj]);

	_EventEmitter.init(this, _glView, _DestroyWindow);

#elif defined(NL_OS_UNIX)

	static int sAttribList16bpp[] =
	{
		GLX_RGBA,
		GLX_DOUBLEBUFFER,
		GLX_DEPTH_SIZE, 16,
		GLX_RED_SIZE, 4,
		GLX_GREEN_SIZE, 4,
		GLX_BLUE_SIZE, 4,
		GLX_ALPHA_SIZE, 4,
		GLX_STENCIL_SIZE, 8,
		None
	};

	static int sAttribList24bpp[] =
	{
		GLX_RGBA,
		GLX_DOUBLEBUFFER,
		GLX_DEPTH_SIZE, 24,
		GLX_RED_SIZE, 8,
		GLX_GREEN_SIZE, 8,
		GLX_BLUE_SIZE, 8,
		GLX_ALPHA_SIZE, 8,
		GLX_STENCIL_SIZE, 8,
		None
	};

	if (_dpy == nullptr)
	{
		nlwarning("3D: The display cannot be set up, init() got no connection to an X server");
		return false;
	}

	XVisualInfo *visual_info = nullptr;

	if (wnd == EmptyWindow)
	{
		// first try 24bpp and if that fails 16bpp
		visual_info = glXChooseVisual(_dpy, DefaultScreen(_dpy), sAttribList24bpp);
		if (visual_info == nullptr)
			visual_info = glXChooseVisual(_dpy, DefaultScreen(_dpy), sAttribList16bpp);
		if (visual_info == nullptr)
		{
			int errorBase = 0, eventBase = 0;
			if (!glXQueryExtension(_dpy, &errorBase, &eventBase))
				nlwarning("3D: The X server has no GLX extension, OpenGL cannot be used on this display");
			else
				nlwarning("3D: glXChooseVisual() failed, the X server has no visual with RGBA colour, double buffering, a depth buffer and a stencil buffer");
			return false;
		}
	}
	else
	{
		// a context can only be made current on a window with its visual, so the window
		// of the application decides the visual
		XWindowAttributes windowAttributes;
		if (!XGetWindowAttributes(_dpy, wnd, &windowAttributes))
		{
			nlwarning("3D: XGetWindowAttributes() failed on window 0x%lx", (unsigned long)wnd);
			return false;
		}

		// the driver gets no events of such a window, its size comes from the window and then from setMode
		_CurrentMode.Width = (uint16)windowAttributes.width;
		_CurrentMode.Height = (uint16)windowAttributes.height;

		XVisualInfo visualTemplate;
		visualTemplate.visualid = XVisualIDFromVisual(windowAttributes.visual);
		visualTemplate.screen = XScreenNumberOfScreen(windowAttributes.screen);
		int visualCount = 0;
		visual_info = XGetVisualInfo(_dpy, VisualIDMask | VisualScreenMask, &visualTemplate, &visualCount);

		// what the driver needs of the visual of the window
		std::string lacking;
		int depthSize = 0, stencilSize = 0;
		if (visual_info == nullptr)
		{
			lacking = "visual info";
		}
		else
		{
			int useGl = 0, rgba = 0, doubleBuffer = 0;
			if (glXGetConfig(_dpy, visual_info, GLX_USE_GL, &useGl) != 0 || !useGl)
				lacking += ", OpenGL support";
			if (glXGetConfig(_dpy, visual_info, GLX_RGBA, &rgba) != 0 || !rgba)
				lacking += ", RGBA mode";
			if (glXGetConfig(_dpy, visual_info, GLX_DOUBLEBUFFER, &doubleBuffer) != 0 || !doubleBuffer)
				lacking += ", double buffering";
			if (glXGetConfig(_dpy, visual_info, GLX_DEPTH_SIZE, &depthSize) != 0)
				depthSize = 0;
			if (glXGetConfig(_dpy, visual_info, GLX_STENCIL_SIZE, &stencilSize) != 0)
				stencilSize = 0;
			if (!lacking.empty())
				lacking = lacking.substr(2);
		}

		if (!lacking.empty())
		{
			nlwarning("3D: The visual 0x%lx of window 0x%lx has no %s, the driver cannot render into it", (unsigned long)visualTemplate.visualid, (unsigned long)wnd, lacking.c_str());
			if (visual_info != nullptr)
				XFree(visual_info);
			return false;
		}

		// the driver can draw without a depth buffer, but what it draws is not depth tested
		if (depthSize == 0)
			nlwarning("3D: The visual 0x%lx of window 0x%lx has no depth buffer, depth testing has no effect in it", (unsigned long)visualTemplate.visualid, (unsigned long)wnd);

		nlinfo("3D: Rendering into window 0x%lx with its visual 0x%lx, %d depth bits and %d stencil bits", (unsigned long)wnd, (unsigned long)visualTemplate.visualid, depthSize, stencilSize);
	}

	_visual_info = visual_info;

	_ctx = glXCreateContext (_dpy, visual_info, None, GL_TRUE);
	if (_ctx == nullptr)
	{
		nlwarning("3D: glXCreateContext() failed");
		XFree(_visual_info);
		_visual_info = nullptr;
		return false;
	}

	if (wnd == EmptyWindow)
	{
		if (!createWindow(mode))
		{
			glXDestroyContext(_dpy, _ctx);
			_ctx = nullptr;
			XFree(_visual_info);
			_visual_info = nullptr;
			return false;
		}
	}
	else
	{
		_win = wnd;

		XSetWindowAttributes attr;
		attr.background_pixel = BlackPixel(_dpy, DefaultScreen(_dpy));
		attr.override_redirect = False;

		int attr_flags = CWOverrideRedirect | CWBackPixel;

		XChangeWindowAttributes(_dpy, _win, attr_flags, &attr);
	}

	if (!glXMakeCurrent(_dpy, _win, _ctx))
	{
		nlwarning("3D: glXMakeCurrent() failed on window 0x%lx", (unsigned long)_win);

		// what this function acquired goes here, so that a window of the application is not touched again
		glXDestroyContext(_dpy, _ctx);
		_ctx = nullptr;
		XFree(_visual_info);
		_visual_info = nullptr;
		if (_DestroyWindow)
		{
			XDestroyWindow(_dpy, _win);
			_DestroyWindow = false;
		}
		_win = EmptyWindow;
		return false;
	}

	_EventEmitter.init(_dpy, _win, this, _DestroyWindow);

	// the state the window is in by now (a window of the application may be minimized already): the events
	// selected just above tell every change after this
	_WindowMinimized = isWindowStateHidden(_dpy, _win);

	// KDE/GNOME has issues selecting correct fullscreen monitor if window is not visible before setMode()
	// (a window of the application is left as it is)
	if (!mode.Windowed && _DestroyWindow)
	{
		XMapRaised(_dpy, _win);
		XEvent event;
		nlctassert(sizeof(XPointer) >= sizeof(_win));
		XPeekIfEvent(_dpy, &event, WaitForNotify, reinterpret_cast<XPointer>(_win));
	}

#endif // NL_OS_UNIX

	// setup OpenGL structures
	if (!setupDisplay())
		return false;

	// setup window size and screen mode
	if (!setMode(mode))
		return false;

	if (show || !_CurrentMode.Windowed)
		showWindow(true);

	reportScope.started();
	return true;
}

// --------------------------------------------------
bool CDriverGL::saveScreenMode()
{
	H_AUTO_OGL(CDriverGL_saveScreenMode)

	bool res = true;

#if defined(NL_OS_WINDOWS)

	// don't need to save it because Windows will use default desktop resolution

#elif defined(NL_OS_MAC)

	// no need to store because the screen mode is never really changed

#elif defined(NL_OS_UNIX)

	int screen = DefaultScreen(_dpy);
	res = false;

#ifdef HAVE_XRANDR

	// TODO: if using mode switching, save current xrandr mode to _OldSizeID
	res = true;
	if (!res && _xrandr_version > 0)
	{
		XRRScreenConfiguration *screen_config = XRRGetScreenInfo(_dpy, RootWindow(_dpy, screen));

		if (screen_config)
		{
			Rotation saved_rotation;
			_OldSizeID = XRRConfigCurrentConfiguration(screen_config, &saved_rotation);
			nlinfo("3D: current XRandR mode %d", _OldSizeID);
			XRRFreeScreenConfigInfo(screen_config);

			res = true;
		}
		else
		{
			nlwarning("3D: XRRGetScreenInfo failed");
		}
	}

#endif // HAVE_XRANDR

#if defined(XF86VIDMODE)

	if (!res && _xvidmode_version > 0)
	{
		// Store old mode in order to restore it when leaving fullscreen
		memset(&_OldScreenMode, 0, sizeof(XF86VidModeModeLine));
		XF86VidModeGetModeLine(_dpy, screen, &_OldDotClock, &_OldScreenMode);
		res = XF86VidModeGetViewPort(_dpy, screen, &_OldX, &_OldY);
	}

#endif // XF86VIDMODE

#endif // NL_OS_WINDOWS

	return res;
}

// --------------------------------------------------
bool CDriverGL::restoreScreenMode()
{
	H_AUTO_OGL(CDriverGL_restoreScreenMode)

	bool res = false;

#if defined(NL_OS_WINDOWS)

	res = (ChangeDisplaySettings(NULL, 0) == DISP_CHANGE_SUCCESSFUL);

#elif defined(NL_OS_MAC)

	// no need to restore because the screen mode was never really changed
	res = true;

#elif defined(NL_OS_UNIX)

	int screen = DefaultScreen(_dpy);

#ifdef HAVE_XRANDR

	// TODO: if using mode switching, then restore mode from _OldSizeID
	res = true;
	if (!res && _xrandr_version > 0)
	{
		Window root = RootWindow(_dpy, screen);

		XRRScreenConfiguration *screen_config = XRRGetScreenInfo(_dpy, root);

		if (screen_config)
		{
			Rotation saved_rotation;
			SizeID size = XRRConfigCurrentConfiguration(screen_config, &saved_rotation);
			if (XRRSetScreenConfig(_dpy, screen_config, root, _OldSizeID, saved_rotation, CurrentTime) == RRSetConfigSuccess)
			{
				nlinfo("3D: Switching back to XRandR mode %d", _OldSizeID);
				res = true;
			}

			XRRFreeScreenConfigInfo(screen_config);
		}
		else
		{
			nlwarning("3D: XRRGetScreenInfo failed");
		}
	}

#endif // HAVE_XRANDR

#if defined(XF86VIDMODE)

	if (!res && _xvidmode_version > 0)
	{
		XF86VidModeModeInfo info;
		nlinfo("3D: Switching back to original mode");

		// This is UGLY
		info.dotclock = _OldDotClock;
		info.hdisplay = _OldScreenMode.hdisplay;
		info.hsyncstart = _OldScreenMode.hsyncstart;
		info.hsyncend = _OldScreenMode.hsyncend;
		info.htotal = _OldScreenMode.htotal;
		info.vdisplay = _OldScreenMode.vdisplay;
		info.vsyncstart = _OldScreenMode.vsyncstart;
		info.vsyncend = _OldScreenMode.vsyncend;
		info.vtotal = _OldScreenMode.vtotal;
		info.flags = _OldScreenMode.flags;
		info.privsize = _OldScreenMode.privsize;
		info.c_private = _OldScreenMode.c_private;

		nlinfo("3D: Switching back mode to %dx%d", info.hdisplay, info.vdisplay);
		XF86VidModeSwitchToMode(_dpy, screen, &info);
		nlinfo("3D: Switching back viewport to %d,%d",_OldX, _OldY);
		res = XF86VidModeSetViewPort(_dpy, screen, _OldX, _OldY);
	}

#endif // XF86VIDMODE

#endif // NL_OS_WINDOWS

	return res;
}

// ***************************************************************************

#ifdef XF86VIDMODE
// the refresh rate of a mode line, 0 for one without totals
static sint modeLineToFrequency(uint dotClock, uint hTotal, uint vTotal)
{
	return (hTotal && vTotal) ? (sint)(1000 * dotClock / (hTotal * vTotal)) : 0;
}

static sint modeInfoToFrequency(XF86VidModeModeInfo *info)
{
	return modeLineToFrequency(info->dotclock, info->htotal, info->vtotal);
}
#endif // XF86VIDMODE

// ***************************************************************************

bool CDriverGL::setScreenMode(const GfxMode &mode)
{
	H_AUTO_OGL(CDriverGL_setScreenMode)

	if (mode.Windowed)
	{
		// if fullscreen, switch back to desktop screen mode
		if (!_CurrentMode.Windowed)
			restoreScreenMode();

		return true;
	}

	// save previous screen mode only if switching from windowed to fullscreen
	if (_CurrentMode.Windowed)
		saveScreenMode();

	// if switching exactly to the same screen mode, doesn't change it
	GfxMode previousMode;
	if (getCurrentScreenMode(previousMode)
		&& mode.Width == previousMode.Width
		&& mode.Height == previousMode.Height
		&& mode.Depth == previousMode.Depth
		&& mode.Frequency == previousMode.Frequency
		&& mode.DisplayDevice == previousMode.DisplayDevice)
		return true;

#if defined(NL_OS_WINDOWS)

	DEVMODE devMode;
	memset(&devMode, 0, sizeof(DEVMODE));
	devMode.dmSize        = sizeof(DEVMODE);
	devMode.dmDriverExtra = 0;
	devMode.dmFields      = DM_PELSWIDTH | DM_PELSHEIGHT;
	devMode.dmPelsWidth   = mode.Width;
	devMode.dmPelsHeight  = mode.Height;

	if(mode.Depth > 0)
	{
		devMode.dmBitsPerPel  = mode.Depth;
		devMode.dmFields     |= DM_BITSPERPEL;
	}

	if(mode.Frequency > 0)
	{
		devMode.dmDisplayFrequency  = mode.Frequency;
		devMode.dmFields           |= DM_DISPLAYFREQUENCY;
	}

	if (ChangeDisplaySettings(&devMode, CDS_FULLSCREEN) != DISP_CHANGE_SUCCESSFUL)
	{
		nlwarning("3D: Fullscreen mode switch failed");
		return false;
	}

#elif defined(NL_OS_MAC)

	// no need to do anything here, on mac os, the screen mode is never changed

#elif defined(NL_OS_UNIX)

	bool found = false;

#ifdef HAVE_XRANDR
	// TODO: implement mode switching using xrandr crts
	found = true;

	if (!found && _xrandr_version > 0)
	{
		int screen = DefaultScreen(_dpy);
		Window root = RootWindow(_dpy, screen);

		XRRScreenConfiguration *screen_config = XRRGetScreenInfo(_dpy, root);

		if (screen_config)
		{
			Rotation saved_rotation;
			SizeID cur_size = XRRConfigCurrentConfiguration(screen_config, &saved_rotation);

			sint nsizes;
			XRRScreenSize *sizes = XRRConfigSizes(screen_config, &nsizes);
			sint size = -1;

			for (sint i = 0; i < nsizes; ++i)
			{
				if (sizes[i].width == mode.Width && sizes[i].height == mode.Height)
				{
					size = i;
					break;
				}
			}

			if (size > -1)
			{
				if (XRRSetScreenConfig(_dpy, screen_config, root, size, saved_rotation, CurrentTime) == RRSetConfigSuccess)
				{
					nlinfo("3D: Switching to XRandR mode %d: %dx%d", size, sizes[size].width, sizes[size].height);
					found = true;
				}
				else
				{
					nlwarning("3D: XRRSetScreenConfig failed for mode %d: %dx%d", size, sizes[size].width, sizes[size].height);
				}
			}
			else
			{
				nlwarning("3D: No corresponding screen mode");
			}

			XRRFreeScreenConfigInfo(screen_config);
		}
		else
		{
			nlwarning("3D: XRRGetScreenInfo failed");
		}
	}

#endif // HAVE_XRANDR

#if defined(XF86VIDMODE)

	if (!found && _xvidmode_version > 0)
	{
		// Find the requested mode and use it
		XF86VidModeModeInfo **modes;
		int nmodes;
		if (XF86VidModeGetAllModeLines(_dpy, DefaultScreen(_dpy), &nmodes, &modes))
		{
			for (int i = 0; i < nmodes; i++)
			{
				const uint16 freq = modeInfoToFrequency(modes[i]);

				nldebug("3D: Available mode - %dx%d %d Hz", modes[i]->hdisplay, modes[i]->vdisplay, (int)freq);
				if (modes[i]->hdisplay == mode.Width && modes[i]->vdisplay == mode.Height /* && freq == mode.Frequency */)
				{
					if (XF86VidModeSwitchToMode(_dpy, DefaultScreen(_dpy), modes[i]))
					{
						nlinfo("3D: XF86VidMode Switching to mode %dx%d", modes[i]->hdisplay, modes[i]->vdisplay);
						XF86VidModeSetViewPort(_dpy, DefaultScreen(_dpy), 0, 0);
						found = true;
					}
					break;
				}
			}
			XFree(modes);
		}
	}

#endif // XF86VIDMODE

	if (!found)
		return false;

#endif // NL_OS_WINDOWS

	return true;
}

// ***************************************************************************
bool CDriverGL::createWindow(const GfxMode &mode)
{
	H_AUTO_OGL(CDriverGL_createWindow)

	nlWindow window = EmptyWindow;

#ifdef NL_OS_WINDOWS

	// create the OpenGL window
	DWORD dwStyle = WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN|WS_CLIPSIBLINGS;
	int pos = CW_USEDEFAULT;
	HWND hwndParent = HWND_DESKTOP;
	if (mode.OffScreen)
	{
		dwStyle &= ~WS_VISIBLE;
		pos = 0;
		hwndParent = NULL;
	}
	window = CreateWindowW(L"NLClass", L"NeL Window", dwStyle,
		pos, pos, mode.Width, mode.Height, hwndParent, NULL, GetModuleHandle(NULL), NULL);

	if (window == EmptyWindow)
	{
		DWORD res = GetLastError();
		nlwarning("CreateWindow failed: %u", res);
		return false;
	}

#elif defined(NL_OS_MAC)

	// create the menu in the top screen bar
	setupApplicationMenu();

	// finish the application launching
	[NSApp finishLaunching];

	// describe how the window should look like and behave
	unsigned int styleMask = NSTitledWindowMask | NSClosableWindowMask |
		NSMiniaturizableWindowMask | NSResizableWindowMask;

	// create a cocoa window with the size provided by the mode parameter (it keeps the keyboard in fullscreen)
	NSWindow* cocoa_window = [[CocoaWindow alloc]
		initWithContentRect:NSMakeRect(0, 0, mode.Width, mode.Height)
		styleMask:styleMask backing:NSBackingStoreBuffered defer:NO];

	if(!cocoa_window)
	{
		nlwarning("3D: Cannot create the Cocoa window");
		return false;
	}

	// create an application delegate
	CocoaApplicationDelegate* appDelegate =
		[[CocoaApplicationDelegate alloc] initWithDriver:this];

	// set the application delegate, this will handle window/app close events
	[NSApp setDelegate:(id<NSApplicationDelegate>)appDelegate];

	// bind the close button of the window to applicationShouldTerminate
	id closeButton = [cocoa_window standardWindowButton:NSWindowCloseButton];
	[closeButton setAction:@selector(applicationShouldTerminate:)];
	[closeButton setTarget:appDelegate];

	// set the delegate which will handle window move and focus events (the delegate of a window made
	// before is detached, as it watches every window)
	[m_WindowDelegate detachDriver];
	m_WindowDelegate = [[CocoaWindowDelegate alloc] initWithDriver:this];
	[cocoa_window setDelegate:m_WindowDelegate];

	// set the window to non transparent
	[cocoa_window setOpaque:YES];

	// enable mouse move events, NeL wants them
	[cocoa_window setAcceptsMouseMovedEvents:YES];

	// there are no overlapping subviews, can use the magical optimization :)
	[cocoa_window useOptimizedDrawing:YES];

	// put the window to the front and make it the key window
	[cocoa_window makeKeyAndOrderFront:nil];

	// this is our main window
	[cocoa_window makeMainWindow];

	// create a dummy view which works like the window on other platforms
	// the open gl view will be created as subview of this one.
	window = [[NSView alloc]
		initWithFrame:NSMakeRect(0, 0, mode.Width, mode.Height)];

	[cocoa_window setContentView: (NSView*)window];

	if(window == EmptyWindow)
	{
		nldebug("cannot create cocoa view for cocoa window");
		return false;
	}

#elif defined (NL_OS_UNIX)

	if (_visual_info == nullptr)
		return false;

	nlWindow root = RootWindow(_dpy, DefaultScreen(_dpy));

	XSetWindowAttributes attr;
	attr.background_pixel = BlackPixel(_dpy, DefaultScreen(_dpy));
	attr.colormap = XCreateColormap(_dpy, root, _visual_info->visual, AllocNone);
	int attr_flags = CWBackPixel | CWColormap;

	window = XCreateWindow (_dpy, root, 0, 0, mode.Width, mode.Height, 0, _visual_info->depth, InputOutput, _visual_info->visual, attr_flags, &attr);

	if (window == EmptyWindow)
	{
		nlwarning("3D: XCreateWindow() failed");
		return false;
	}

	// normal window type
	XChangeProperty(_dpy, window, XA_WM_WINDOW_TYPE, XA_ATOM, 32, PropModeReplace, (const unsigned char*)&XA_WM_WINDOW_TYPE_NORMAL, 1);

	// set WM hints
	XWMHints *wm_hints = XAllocWMHints();

	if (wm_hints)
	{
		wm_hints->flags = StateHint | InputHint;
		wm_hints->initial_state = NormalState;
		wm_hints->input = True;

		XSetWMHints(_dpy, window, wm_hints);
		XFree(wm_hints);
	}
	else
	{
		nlwarning("3D: Couldn't allocate XWMHints");
	}

	// set class hints
	XClassHint *class_hints = XAllocClassHint();

	if (class_hints)
	{
		class_hints->res_name = (char*)"NeL";
		class_hints->res_class = (char*)"nel";

		XSetClassHint(_dpy, window, class_hints);
		XFree(class_hints);
	}
	else
	{
		nlwarning("3D: Couldn't allocate XClassHint");
	}

#endif // NL_OS_UNIX

	_win = window;

#ifdef NL_OS_MAC
	// the window became the key window before it was the driver's, and need not be (the application may
	// not be active)
	updateWindowFocus();
#endif

	_CurrentMode.Width = mode.Width;
	_CurrentMode.Height = mode.Height;

	// Must destroy this window
	_DestroyWindow = true;

	setWindowTitle(ucstring("NeL window"));

	createCursors();

	return true;
}

// ***************************************************************************

bool CDriverGL::destroyWindow()
{
	H_AUTO_OGL(CDriverGL_destroyWindow)

#ifdef NL_OS_WINDOWS
	// The picture mode of a minimized window is left while the context is there to release its frame buffer
	// object, and a window that lives on (one of the application) has its pictures from the desktop compositor
	// again
	if (m_MinimizedPictureMode)
		leaveMinimizedPictureMode();
	m_MinimizedPicture.release(_win);
#endif // NL_OS_WINDOWS

	releaseCursors();

	// make sure window icons are deleted
#if defined(NL_OS_UNIX) && !defined(NL_OS_MAC)
	// on X11 the icon is a property of the window: a window of the application keeps the one it has
	if (_DestroyWindow)
#endif
	{
		std::vector<NLMISC::CBitmap> bitmaps;
		setWindowIcon(bitmaps);
	}

#ifdef USE_OPENGLES

	if (_EglDisplay && _EglContext)
	{
		eglMakeCurrent(_EglDisplay, _EglSurface, _EglSurface, _EglContext);

		if (_DestroyWindow)
		{
			eglDestroyContext(_EglDisplay, _EglContext);
		}
	}

#elif defined(NL_OS_WINDOWS)

	// Then delete.
	// wglMakeCurrent(NULL,NULL);

	if (_hDC)
		wglMakeCurrent(_hDC, NULL);

	if (_hRC)
	{
		wglDeleteContext(_hRC);
		_hRC = NULL;
	}

	if (_win && _hDC)
	{
		ReleaseDC(_win, _hDC);
		_hDC = NULL;
	}

#elif defined(NL_OS_MAC)

#elif defined(NL_OS_UNIX)

	// the context is the driver's own, also on a window of the application
	if (_ctx)
	{
		// the current context can be the one of another driver, of another window of the application
		if (glXGetCurrentContext() == _ctx)
			glXMakeCurrent(_dpy, None, nullptr);
		glXDestroyContext(_dpy, _ctx);
		_ctx = nullptr;
	}

	// and so is the description of the visual it was made with
	if (_visual_info)
	{
		XFree(_visual_info);
		_visual_info = nullptr;
	}

#endif

#ifdef NL_OS_WINDOWS

	// don't destroy window if it hasn't been created by our driver
	if (_win && _DestroyWindow)
		DestroyWindow(_win);

#elif defined(NL_OS_MAC)

	if (_DestroyWindow)
	{
		// the dock and the menu bar get their behaviour back, and a new window starts windowed
		if (m_FullscreenWindow)
		{
#ifdef NL_MAC_VERSION_10_6_UP
			[NSApp setPresentationOptions:m_WindowedPresentationOptions];
#endif
			m_FullscreenWindow = false;
		}

		// the delegate watches every window, it must not reach the driver any more (it is not released,
		// as a window does not retain its delegate)
		[m_WindowDelegate detachDriver];
		m_WindowDelegate = nil;

		[[containerView() window] release];
		[containerView() release];
		[_glView release];
	}

	_ctx = nil;

#elif defined (NL_OS_UNIX)

	_EventEmitter.closeIM();

	if (_DestroyWindow && _win)
		XDestroyWindow(_dpy, _win);

	// Ungrab the keyboard (probably not necessary);
//	XUnmapWindow(_dpy, _win);
	XSync(_dpy, True);
	XUngrabKeyboard(_dpy, CurrentTime);

#endif

	_win = EmptyWindow;

	return true;
}

// ***************************************************************************

CDriverGL::EWindowStyle CDriverGL::getWindowStyle() const
{
	H_AUTO_OGL(CDriverGL_getWindowStyle)

	if (!_CurrentMode.Windowed)
		return EWSFullscreen;

	return EWSWindowed;
}

// ***************************************************************************

bool CDriverGL::setWindowStyle(EWindowStyle windowStyle)
{
	H_AUTO_OGL(CDriverGL_setWindowStyle)

	// don't change window style, if we did not create the window
	if (_win == EmptyWindow || !_DestroyWindow)
		return true;

	if (getWindowStyle() == windowStyle)
		return true;

#if defined(NL_OS_WINDOWS)

	// get current style
	LONG dwStyle = GetWindowLong(_win, GWL_STYLE);

	// prepare new style
	LONG dwNewStyle = WS_CLIPCHILDREN|WS_CLIPSIBLINGS;

	// get window current state
	WINDOWPLACEMENT wndpl;
	wndpl.length = sizeof(WINDOWPLACEMENT);

	bool isMaximized = GetWindowPlacement(_win, &wndpl) && (wndpl.showCmd == SW_SHOWMAXIMIZED);
	bool isVisible = false;

	if (windowStyle == EWSWindowed && !_CurrentMode.OffScreen)
	{
		dwNewStyle |= WS_OVERLAPPEDWINDOW;

		// if we can't resize window, remove maximize box and resize anchors
		if (!_Resizable) dwNewStyle ^= WS_MAXIMIZEBOX|WS_THICKFRAME;

		isVisible = (dwStyle & WS_VISIBLE) != 0;
	}
	else if (windowStyle == EWSFullscreen)
	{
#ifndef _DEBUG
		dwNewStyle |= WS_POPUP;
#endif
		isVisible = true;
	}

	if (isVisible)
		dwNewStyle |= WS_VISIBLE;

	if (dwStyle != dwNewStyle)
	{
		SetWindowLong(_win, GWL_STYLE, dwNewStyle);

		// the frame of the window follows its style only from here: SetWindowPos does not compute it again for a size
		// it leaves as it is (a fullscreen mode of the size the window was made with), and the client area kept the
		// room of the frame of the other style
		SetWindowPos(_win, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
	}

//	if (windowStyle == EWSMaximized && isVisible && !isMaximized)
//		ShowWindow(_hWnd, SW_SHOWMAXIMIZED);
//	else if (isMaximized && isVisible)
//		ShowWindow(_hWnd, SW_RESTORE);

#elif defined(NL_OS_MAC)

	NSWindow *window = [containerView() window];

	// the bits of the title bar, the only ones fullscreen takes away and gives back
	const NSUInteger titleBarMask = NSTitledWindowMask | NSClosableWindowMask | NSMiniaturizableWindowMask | NSResizableWindowMask;

#if defined(MAC_OS_X_VERSION_10_7) && MAC_OS_X_VERSION_MAX_ALLOWED >= MAC_OS_X_VERSION_10_7
	// in a full screen space of macOS (the green button), the style mask may only change in a transition of AppKit's
	if ([window styleMask] & NSFullScreenWindowMask)
	{
		nlwarning("3D: The window is in a full screen space of macOS, it keeps its style until it leaves that space");
		return false;
	}
#endif

	// leave fullscreen mode, enter windowed mode
	if (windowStyle == EWSWindowed && m_FullscreenWindow)
	{
		// disable manual setting of back buffer size, cocoa handles this
		// automatically as soon as the view gets resized
		CGLError error = CGLDisable((CGLContextObj)[_ctx CGLContextObj],
			kCGLCESurfaceBackingSize);

		if (error != kCGLNoError)
			nlerror("cannot disable kCGLCESurfaceBackingSize (%s)",
				CGLErrorString(error));

		// give the dock, the menu bar and the window back what they had before fullscreen (the title is cleared
		// when the title bar comes back)
#ifdef NL_MAC_VERSION_10_6_UP
		[NSApp setPresentationOptions:m_WindowedPresentationOptions];
		NSString *title = [[window title] copy];
		[window setStyleMask:([window styleMask] & ~titleBarMask) | m_WindowedStyleMask];
		[window setTitle:title];
		[title release];
#endif
		[window setFrame:m_WindowedFrame display:YES];
		m_FullscreenWindow = false;

		// the title bar may have new buttons, bind the close button to applicationShouldTerminate again
		id closeButton = [window standardWindowButton:NSWindowCloseButton];
		[closeButton setAction:@selector(applicationShouldTerminate:)];
		[closeButton setTarget:[NSApp delegate]];

		// let the gl view receive key events
		[window makeFirstResponder:_glView];

		// bring the window containing the gl view to the front
		[window makeKeyAndOrderFront:nil];
	}

	// enter fullscreen, leave windowed mode
	else if (windowStyle == EWSFullscreen && !m_FullscreenWindow)
	{
		// enable manual back buffer size for mode setting in fullscreen
		CGLError error = CGLEnable((CGLContextObj)[_ctx CGLContextObj],
			kCGLCESurfaceBackingSize);

		if (error != kCGLNoError)
			nlerror("cannot enable kCGLCESurfaceBackingSize (%s)",
				CGLErrorString(error));

		// The window itself covers the screen, without a title bar; the dock is hidden and the menu bar pops up when
		// the mouse hits the top screen border, and <CMD>+<Tab> still switches applications. NSView
		// enterFullScreenMode moved the view to a window of its own and left this one on screen, empty.
#ifdef NL_MAC_VERSION_10_6_UP
		m_WindowedPresentationOptions = [NSApp presentationOptions];
		m_WindowedStyleMask = [window styleMask] & titleBarMask;
		m_WindowedFrame = [window frame];
		m_FullscreenWindow = true;

		// the screen of the window, the main screen (that of the key window) only for a window on no screen
		NSScreen *screen = [window screen];
		if (screen == nil)
			screen = [NSScreen mainScreen];

		// the title is cleared when the title bar goes
		NSString *title = [[window title] copy];
		[NSApp setPresentationOptions:NSApplicationPresentationHideDock | NSApplicationPresentationAutoHideMenuBar];
		[window setStyleMask:[window styleMask] & ~titleBarMask];
		[window setTitle:title];
		[title release];
		[window setFrame:[screen frame] display:YES];
#endif

		// let the gl view receive key events
		[window makeFirstResponder:_glView];
		[window makeKeyAndOrderFront:nil];
	}

	// the key state of the window may have changed
	updateWindowFocus();

#elif defined(NL_OS_UNIX)

	XWindowAttributes attr;
	XGetWindowAttributes(_dpy, _win, &attr);

	// if window is mapped use events else properties
	if (attr.map_state != IsUnmapped)
	{
		// Toggle fullscreen
		XEvent xev;
		xev.xclient.type = ClientMessage;
		xev.xclient.serial = 0;
		xev.xclient.send_event = True;
		xev.xclient.display = _dpy;
		xev.xclient.window = _win;
		xev.xclient.message_type = XA_WM_STATE;
		xev.xclient.format = 32;
		xev.xclient.data.l[0] = windowStyle == EWSFullscreen ? _NET_WM_STATE_ADD:_NET_WM_STATE_REMOVE;
		xev.xclient.data.l[1] = XA_WM_STATE_FULLSCREEN;
		xev.xclient.data.l[2] = 0;
		xev.xclient.data.l[3] = 1; // 1 for Application, 2 for Page or Taskbar, 0 for old source
		xev.xclient.data.l[4] = 0;
		if (!XSendEvent(_dpy, XDefaultRootWindow(_dpy), False, SubstructureRedirectMask | SubstructureNotifyMask, &xev))
		{
			nlwarning("3D: Failed to toggle to fullscreen");
			return false;
		}
	}
	else
	{
		if (windowStyle == EWSFullscreen)
		{
			// set state property to fullscreen
			XChangeProperty(_dpy, _win, XA_WM_STATE, XA_ATOM, 32, PropModeReplace, (const unsigned char*)&XA_WM_STATE_FULLSCREEN, 1);
		}
		else
		{
			// delete state property
			XDeleteProperty(_dpy, _win, XA_WM_STATE);
		}
	}

#endif // NL_OS_WINDOWS

	_CurrentMode.Windowed = (windowStyle == EWSWindowed);

	return true;
}

bool CDriverGL::getMonitorByName(const std::string &name, sint32 &x, sint32 &y, uint32 &w, uint32 &h) const
{
	bool found = false;

#if HAVE_XRANDR
	// init() got no connection to an X server
	if (_dpy == nullptr)
		return false;

	int screen = DefaultScreen(_dpy);

	// xrandr 1.5+
	if (_xrandr_version >= 105)
	{
		int nmonitors = 0;
		XRRMonitorInfo *monitor = XRRGetMonitors(_dpy, RootWindow(_dpy, screen), 1, &nmonitors);
		if (!monitor)
			return false;

		for(sint i = 0; i< nmonitors; ++i)
		{
			char* pname = XGetAtomName(_dpy, monitor[i].name);
			found = (nlstricmp(pname, name) == 0);
			XFree(pname);

			if (found)
			{
				x = monitor[i].x;
				y = monitor[i].y;
				w = monitor[i].width;
				h = monitor[i].height;
				
				break;
			}
		}

		XRRFreeMonitors(monitor);
	}
	else
	{
		XRRScreenResources *resources = XRRGetScreenResourcesCurrent(_dpy, RootWindow(_dpy, screen));
		if (!resources)
			resources = XRRGetScreenResources(_dpy, RootWindow(_dpy, screen));

		for(uint i = 0; i < resources->noutput; ++i)
		{
			XRROutputInfo *output = XRRGetOutputInfo(_dpy, resources, resources->outputs[i]);
			if (!output)
				continue;

			if (output->crtc && output->connection == RR_Connected && nlstricmp(name, output->name) == 0)
			{
				// physical monitor
				XRRCrtcInfo *crtc = XRRGetCrtcInfo(_dpy, resources, output->crtc);
				if (crtc)
				{
					found = true;
					x = crtc->x;
					y = crtc->y;

					// TODO: test rotation
					if (crtc->rotation == RR_Rotate_0 || crtc->rotation == RR_Rotate_180)
					{
						w = crtc->width;
						h = crtc->height;
					}
					else
					{
						w = crtc->height;
						h = crtc->width;
					}

					XRRFreeCrtcInfo(crtc);
				}
			}

			XRRFreeOutputInfo(output);

			if (found)
				break;
		}

		XRRFreeScreenResources(resources);
	}
#endif
	return found;
}

// --------------------------------------------------
bool CDriverGL::setMode(const GfxMode& amode)
{
	H_AUTO_OGL(CDriverGL_setMode);

	// don't modify window or screen if managed by a 3rd party library
	if (!_DestroyWindow)
	{
#if defined(NL_OS_UNIX) && !defined(NL_OS_MAC)
		// on X11 the driver gets no events of such a window, so its owner gives its size here,
		// as WM_SIZE does on Windows
		if (amode.Windowed && amode.Width != 0 && amode.Height != 0)
		{
			_CurrentMode.Width = amode.Width;
			_CurrentMode.Height = amode.Height;
		}
#endif
		return true;
	}

	// a window has a size (the size of a minimized window is empty, and the cursor position is relative to it)
	if (amode.Windowed && (amode.Width == 0 || amode.Height == 0))
	{
		nlwarning("3D: Refusing an empty window size %ux%u", (uint)amode.Width, (uint)amode.Height);
		return false;
	}

#if !(HAVE_XRANDR)
	const GfxMode &mode = amode;
#endif

#if defined(NL_OS_WINDOWS)
	// save relative cursor
	POINT cursorPos;
	cursorPos.x = 0;
	cursorPos.y = 0;

	BOOL cursorPosOk = mayMoveSystemCursor()
	    && isSystemCursorInClientArea()
	    && GetCursorPos(&cursorPos)
	    && ScreenToClient(_win, &cursorPos);

	// FIXME: this probably needs to use _CurrentMode instead of mode
	sint curX = (sint)cursorPos.x * (sint)mode.Width;
	sint curY = (sint)cursorPos.y * (sint)mode.Height;
#endif

#if HAVE_XRANDR
	GfxMode mode = amode;

	if (!mode.Windowed)
	{
		GfxMode current;
		if (!getCurrentScreenMode(current))
			nlinfo("3D: XrandR: Reading active monitor info failed");

		sint newX = _WindowX;
		sint newY = _WindowY;

		// make sure resolution matches requested or currently active monitor's resolution
		mode.Width = current.Width;
		mode.Height = current.Height;
		if (!mode.DisplayDevice.empty())
		{
			uint newW = current.Width;
			uint newH = current.Height;
			if (getMonitorByName(mode.DisplayDevice, newX, newY, newW, newH))
			{
				mode.Width = newW;
				mode.Height = newH;
			}
			else
			{
				nlinfo("3D: XrandR: Reading requested monitor '%s' info failed, using '%s'", mode.DisplayDevice.c_str(), current.DisplayDevice.c_str());
				mode.DisplayDevice = current.DisplayDevice;
			}
		}

		// switching monitors.
		// first move mouse pointer to target monitor and then move window.
		// if window is visible, then also restore mouse relative position.
		if (!mode.DisplayDevice.empty() && mode.DisplayDevice != current.DisplayDevice)
		{
			setWindowStyle(EWSWindowed);

			int screen = DefaultScreen(_dpy);
			Window root = RootWindow(_dpy, screen);
			uint mouseX = mode.Width / 2;
			uint mouseY = mode.Height / 2;

			XWindowAttributes xwa;
			XGetWindowAttributes(_dpy, _win, &xwa);
			if (xwa.map_state != IsUnmapped)
			{
				Window root_win;
				Window child_win;
				sint root_x, root_y, win_x, win_y;
				uint mask;

				Bool res = XQueryPointer(_dpy, _win, &root_win, &child_win, &root_x, &root_y, &win_x, &win_y, &mask);
				if (res)
				{
					mouseX = (uint)((float)win_x * mode.Width / current.Width);
					mouseY = (uint)((float)win_y * mode.Height / current.Height);
				}
			}

			XWarpPointer(_dpy, None, root, None, None, None, None, newX + mouseX, newY + mouseY);
			XMoveWindow(_dpy, _win, newX, newY);
			_WindowX = newX;
			_WindowY = newY;
			setWindowStyle(EWSFullscreen);
		}
	}
#endif

	if (!setScreenMode(mode))
		return false;

	_CurrentMode.Depth = mode.Depth;
	_CurrentMode.Frequency = mode.Frequency;
	_CurrentMode.DisplayDevice = mode.DisplayDevice;

	// when changing window style, it's possible system change window size too
	setWindowStyle(mode.Windowed ? EWSWindowed : EWSFullscreen);
	setWindowPos(_WindowX, _WindowY);
	setWindowSize(mode.Width, mode.Height);

	switch (_CurrentMode.Depth)
	{
		case 16: _ColorDepth = ColorDepth16; break;
		case 24:
		case 32: _ColorDepth = ColorDepth32; break;
	}

#if defined(NL_OS_WINDOWS)
	// restore relative cursor
	if (cursorPosOk)
	{
		cursorPos.x = curX / (sint)mode.Width;
		cursorPos.y = curY / (sint)mode.Height;
		ClientToScreen(_win, &cursorPos);
		SetCursorPos(cursorPos.x, cursorPos.y);
	}
#endif

	// set color depth for custom cursor
	updateCursor(true);

	return true;
}

#ifdef NL_OS_MAC

#ifdef NL_MAC_VERSION_10_6_UP

/// helper to extract bits per pixel value from screen mode, only 16 or 32 bits
static int bppFromDisplayMode(CGDisplayModeRef mode)
{
	CFStringRef pixelEncoding = CGDisplayModeCopyPixelEncoding(mode);

	if(CFStringCompare(pixelEncoding, CFSTR(IO32BitDirectPixels),
			kCFCompareCaseInsensitive) == kCFCompareEqualTo)
		return 32;

	else if(CFStringCompare(pixelEncoding, CFSTR(IO16BitDirectPixels),
			kCFCompareCaseInsensitive) == kCFCompareEqualTo)
		return 16;

	return 0;
}

#else

long GetDictionaryLong(CFDictionaryRef theDict, const void* key)
{
	long value = 0;
	CFNumberRef numRef;
	numRef = (CFNumberRef)CFDictionaryGetValue(theDict, key);
	if (numRef != NULL)
		CFNumberGetValue(numRef, kCFNumberLongType, &value);
	return value;
}

// some macros to make code more readable.
#define GetModeWidth(mode) GetDictionaryLong((mode), kCGDisplayWidth)
#define GetModeHeight(mode) GetDictionaryLong((mode), kCGDisplayHeight)
#define GetModeBitsPerPixel(mode) GetDictionaryLong((mode), kCGDisplayBitsPerPixel)

#endif

#endif // NL_OS_MAC

// --------------------------------------------------
bool CDriverGL::getModes(std::vector<GfxMode> &modes)
{
	H_AUTO_OGL(CDriverGL_getModes)

#ifdef NL_OS_WINDOWS
	sint modeIndex = 0;
	DEVMODE devMode;
	while (EnumDisplaySettings (NULL, modeIndex, &devMode))
	{
		// Keep only 16 and 32 bits
		if ((devMode.dmBitsPerPel == 16 ) || (devMode.dmBitsPerPel == 32))
		{
			// Add this mode
			GfxMode mode;
			mode.Width = (uint16)devMode.dmPelsWidth;
			mode.Height = (uint16)devMode.dmPelsHeight;
			mode.Depth = (uint8)devMode.dmBitsPerPel;
			mode.Frequency = devMode.dmDisplayFrequency;
			modes.push_back (mode);
		}

		// Mode index
		modeIndex++;
	}

#elif defined(NL_OS_MAC)

	static const CGDisplayCount kMaxDisplays = 16;
	CGDirectDisplayID display[kMaxDisplays];
	CGDisplayCount numDisplays;

	CGDisplayErr err = CGGetActiveDisplayList(kMaxDisplays, display, &numDisplays);
	if(err != CGDisplayNoErr)
	{
		nlwarning("Cannot get displays (%d)", err);
		return false;
	}

	// nldebug("3D: %d displays found", (int)numDisplays);

	for (CGDisplayCount i = 0; i < numDisplays; ++i)
	{
		CGDirectDisplayID dspy = display[i];

#ifdef NL_MAC_VERSION_10_6_UP
		CFArrayRef modeList = CGDisplayCopyAllDisplayModes(dspy, NULL);
#else
		CFArrayRef modeList = CGDisplayAvailableModes(dspy);
#endif

		if (modeList == NULL)
		{
			nlwarning("Display is invalid");
			continue;
		}

		for (CFIndex j = 0; j < CFArrayGetCount(modeList); ++j)
		{
#ifdef NL_MAC_VERSION_10_6_UP
			CGDisplayModeRef mode = (CGDisplayModeRef)CFArrayGetValueAtIndex(modeList, j);
			uint8 bpp = bppFromDisplayMode(mode);
#else
			CFDictionaryRef mode = (CFDictionaryRef)CFArrayGetValueAtIndex(modeList, j);
			uint8 bpp = (uint8)GetModeBitsPerPixel(mode);
#endif

			if (bpp >= 16)
			{
#ifdef NL_MAC_VERSION_10_6_UP
				uint16 w = CGDisplayModeGetWidth(mode);
				uint16 h = CGDisplayModeGetHeight(mode);
#else
				uint16 w = (uint16)GetModeWidth(mode);
				uint16 h = (uint16)GetModeHeight(mode);
#endif

				// Add this mode
				GfxMode mode;
				mode.Width  = w;
				mode.Height = h;
				mode.Depth  = bpp;

				// Frequency stays at 0 because on mac cocoa, display resolution
				//   is never really changed. if rendering res < display res,
				//   cocoa interpolates and keeps the display at it's original res.
				mode.Frequency = 0;
				modes.push_back (mode);

				// nldebug(" Display 0x%x: Mode %dx%d, %d BPP", dspy, w, h, bpp);
			}
		}

#ifdef NL_MAC_VERSION_10_6_UP
		CFRelease(modeList);
#endif
	}

#elif defined (NL_OS_UNIX)

	if (!_dpy)
	{
		nlwarning("3D: Unable to list modes because Display is NULL, did you forget to call init() ?");
		return false;
	}

	bool found = false;
	int screen = DefaultScreen(_dpy);

#if defined(HAVE_XRANDR)
	if (_xrandr_version >= 105)
	{
		int nmonitors = 0;
		// virtual monitors
		XRRMonitorInfo *monitor = XRRGetMonitors(_dpy, RootWindow(_dpy, screen), 1, &nmonitors);
		for(sint i = 0; i < nmonitors; ++i)
		{
			char * name = XGetAtomName(_dpy, monitor[i].name);
			GfxMode mode;
			mode.DisplayDevice = name;
			mode.Width = monitor[i].width;
			mode.Height = monitor[i].height;
			mode.Frequency = 0;
			modes.push_back(mode);
			XFree(name);
		}
		XRRFreeMonitors(monitor);
	}
	else
	{
		XRRScreenResources *resources = XRRGetScreenResourcesCurrent(_dpy, RootWindow(_dpy, screen));
		if (!resources)
			resources = XRRGetScreenResources(_dpy, RootWindow(_dpy, screen));

		std::map<int, int> resourceModeMap;
		for(sint i = 0; i< resources->nmode; ++i)
			resourceModeMap.insert(std::make_pair(resources->modes[i].id, i));

		for(sint i = 0; i < resources->noutput; ++i)
		{
			XRROutputInfo *output = XRRGetOutputInfo(_dpy, resources, resources->outputs[i]);
			if (!output)
				continue;

			if (output->crtc && output->connection == RR_Connected)
			{
				// physical monitor
				XRRCrtcInfo *crtc = XRRGetCrtcInfo(_dpy, resources, output->crtc);
				if (crtc)
				{
					std::map<int,int>::const_iterator it = resourceModeMap.find(crtc->mode);
					if (it != resourceModeMap.end())
					{
						GfxMode mode;
						mode.DisplayDevice = output->name;
						mode.Width = resources->modes[it->second].width;
						mode.Height = resources->modes[it->second].height;
						mode.Frequency = 0;

						modes.push_back(mode);
					}
					XRRFreeCrtcInfo(crtc);
				}
			}
			XRRFreeOutputInfo(output);
		}

		XRRFreeScreenResources(resources);
	}
	found = modes.size() > 0;
	if (!found && _xrandr_version >= 100)
	{
		XRRScreenConfiguration *screen_config = XRRGetScreenInfo(_dpy, RootWindow(_dpy, screen));

		if (screen_config)
		{
			// retrieve the list of resolutions
			int nsizes = 0;
			XRRScreenSize *sizes = XRRConfigSizes(screen_config, &nsizes);

			if (nsizes > 0)
			{
//				nldebug("3D: %d available XRandR modes:", nsizes);
				for (sint i = 0; i < nsizes; ++i)
				{
					// Add this mode
					GfxMode mode;
					mode.Width = sizes[i].width;
					mode.Height = sizes[i].height;
					mode.Depth = 32;
					mode.Frequency = 0;
					modes.push_back(mode);
//					nldebug("3D:   Mode %d: %dx%d", i, mode.Width, mode.Height);
				}

				found = true;
			}
			else
			{
				nlwarning("3D: No XRandR modes available");
			}

			XRRFreeScreenConfigInfo(screen_config);
		}
		else
		{
			nlwarning("3D: XRRGetScreenInfo failed");
		}
	}
#endif

#ifdef XF86VIDMODE
	if (!found && _xvidmode_version > 0)
	{
		int nmodes;
		XF86VidModeModeInfo **ms;
		if (XF86VidModeGetAllModeLines(_dpy, screen, &nmodes, &ms))
		{
//			nlinfo("3D: %d available XF86VidMode modes:", nmodes);
			for (int j = 0; j < nmodes; j++)
			{
				// Add this mode
				GfxMode mode;
				mode.Width = (uint16)ms[j]->hdisplay;
				mode.Height = (uint16)ms[j]->vdisplay;
				mode.Frequency = modeInfoToFrequency(ms[j]);
//				nlinfo("3D:   Mode %d: %dx%d, %d Hz", j, mode.Width, mode.Height, mode.Frequency);
				modes.push_back (mode);
			}
			XFree(ms);
		}
		else
		{
			nlwarning("3D: XF86VidModeGetAllModeLines failed");
		}
	}
#endif // XF86VIDMODE

	if (!found)
	{
		// Add current screen mode
		GfxMode mode;
		mode.Width = DisplayWidth(_dpy, screen);
		mode.Height = DisplayHeight(_dpy, screen);
		mode.Frequency = 0;
		modes.push_back(mode);
	}

#endif
	return true;
}

// --------------------------------------------------
bool CDriverGL::getCurrentScreenMode(GfxMode &mode)
{
	H_AUTO_OGL(CDriverGL_getCurrentScreenMode)

#ifdef NL_OS_WINDOWS

	DEVMODE	devmode;
	devmode.dmSize = sizeof(DEVMODE);
	devmode.dmDriverExtra = 0;
	EnumDisplaySettings(NULL, ENUM_CURRENT_SETTINGS, &devmode);

	mode.Windowed = _CurrentMode.Windowed;
	mode.OffScreen = false;
	mode.Depth = (uint8)devmode.dmBitsPerPel;
	mode.Frequency = devmode.dmDisplayFrequency;
	mode.Width = (uint16)devmode.dmPelsWidth;
	mode.Height = (uint16)devmode.dmPelsHeight;
	mode.AntiAlias = _CurrentMode.AntiAlias;

#elif defined(NL_OS_MAC)

	// the sceen with the menu bar
	NSScreen* screen = [[NSScreen screens] objectAtIndex:0];

	mode.OffScreen = false;
	mode.Frequency = 0;
	mode.Depth     = NSBitsPerPixelFromDepth([screen depth]);

	// in fullscreen mode
	if (m_FullscreenWindow)
	{
		// return the size of the back buffer (like having switched monitor mode)
		mode.Windowed  = false;
		mode.Width     = _backBufferWidth;
		mode.Height    = _backBufferHeight;
	}

	// in windowed mode
	else
	{
		// return the size of the screen with menu bar
		mode.Windowed  = true;
		mode.Width     = (uint16)[screen frame].size.width;
		mode.Height    = (uint16)[screen frame].size.height;
	}

#elif defined(NL_OS_UNIX)

	// init() got no connection to an X server
	if (_dpy == nullptr)
		return false;

	bool found = false;
	int screen = DefaultScreen(_dpy);

#ifdef HAVE_XRANDR
	int x = 0;
	int y = 0;
	Window child;

	// get window position so we can compare monitors (or mouse position if window not visible yet) 
	bool useMouseForPosition = true;
	if (_win != EmptyWindow)
	{
		XWindowAttributes xwa;
		XGetWindowAttributes(_dpy, _win, &xwa);
		if (xwa.map_state != IsUnmapped)
		{
			XTranslateCoordinates(_dpy, _win, xwa.root, xwa.x, xwa.y, &x, &y, &child);
			useMouseForPosition = false;
		}
	}

	if (useMouseForPosition)
	{
		sint rx, ry, wx, wy;
		uint mask;
		Bool res = XQueryPointer(_dpy, RootWindow(_dpy, screen), &child, &child, &rx, &ry, &wx, &wy, &mask);
		if (res)
		{
			x = rx;
			y = ry;
		}
	}

	if (_xrandr_version >= 105)
	{
		int nmonitors = 0;
		XRRMonitorInfo *monitor = XRRGetMonitors(_dpy, RootWindow(_dpy, screen), 1, &nmonitors);
		if (monitor)
		{
			sint bestMatch = -1;
			for(sint i = 0; i< nmonitors; ++i)
			{
				if ((x >= monitor[i].x && x < (monitor[i].x + monitor[i].width) &&
					y >= monitor[i].y && y < (monitor[i].y + monitor[i].height)) ||
					(monitor[i].primary && bestMatch == -1))
				{
					bestMatch = i;
				}
			}

			// best match or primary monitor
			if (bestMatch != -1)
			{
				found = true;
				char* pname = XGetAtomName(_dpy, monitor[bestMatch].name);
				mode.DisplayDevice = pname;
				mode.Width = monitor[bestMatch].width;
				mode.Height = monitor[bestMatch].height;
				mode.Windowed = _CurrentMode.Windowed;
				mode.OffScreen = false;
				mode.Depth = (uint) DefaultDepth(_dpy, screen);
				mode.Frequency = 0;
				XFree(pname);
			}

			XRRFreeMonitors(monitor);
		}
	}
	else
	{
		XRRScreenResources *resources = XRRGetScreenResourcesCurrent(_dpy, RootWindow(_dpy, screen));
		if (!resources)
			resources = XRRGetScreenResources(_dpy, RootWindow(_dpy, screen));

		for(uint i = 0; i < resources->noutput; ++i)
		{
			XRROutputInfo *output = XRRGetOutputInfo(_dpy, resources, resources->outputs[i]);
			if (!output)
				continue;

			if (output->crtc && output->connection == RR_Connected)
			{
				XRRCrtcInfo *crtc = XRRGetCrtcInfo(_dpy, resources, output->crtc);
				if (crtc)
				{
					sint width, height;
					bool match = false;

					// TODO: test rotation
					if (crtc->rotation == RR_Rotate_0 || crtc->rotation == RR_Rotate_180)
					{
						width = crtc->width;
						height = crtc->height;
					}
					else
					{
						width = crtc->height;
						height = crtc->width;
					}

					if (x >= crtc->x && y >= crtc->y && x < (crtc->x + width) && y < (crtc->y + height))
					{
						found = true;
						mode.DisplayDevice = output->name;
						mode.Width = width;
						mode.Height = height;
						mode.Windowed = _CurrentMode.Windowed;
						mode.OffScreen = false;
						mode.Depth = (uint) DefaultDepth(_dpy, screen);
						mode.Frequency = 0;
					}

					XRRFreeCrtcInfo(crtc);
				}
			}

			XRRFreeOutputInfo(output);

			if (found)
				break;
		}

		XRRFreeScreenResources(resources);
	}

	if (!found && _xrandr_version > 0)
	{
		XRRScreenConfiguration *screen_config = XRRGetScreenInfo(_dpy, RootWindow(_dpy, screen));

		if (screen_config)
		{
			int nsizes;
			XRRScreenSize *sizes = XRRConfigSizes(screen_config, &nsizes);
			if (nsizes > 0)
			{
				Rotation cur_rotation;
				SizeID size = XRRConfigCurrentConfiguration(screen_config, &cur_rotation);

				mode.Windowed = _CurrentMode.Windowed;
				mode.OffScreen = false;
				mode.Depth = (uint) DefaultDepth(_dpy, screen);
				mode.Frequency = 0;
				mode.Width = sizes[size].width;
				mode.Height = sizes[size].height;

				found = true;

				nlinfo("3D: Current XRandR mode %d: %dx%d, %dbit", size, mode.Width, mode.Height, mode.Depth);
			}
			else
			{
				nlwarning("3D: No XRandR modes available");
			}

			XRRFreeScreenConfigInfo(screen_config);
		}
		else
		{
			nlwarning("3D: XRRGetScreenInfo failed");
		}
	}

#endif // HAVE_XRANDR

#ifdef XF86VIDMODE

	if (!found && _xvidmode_version > 0)
	{
		sint pixelClock;
		XF86VidModeModeLine xmode;

		if (XF86VidModeGetModeLine(_dpy, screen, &pixelClock, &xmode))
		{
			mode.Windowed = _CurrentMode.Windowed;
			mode.OffScreen = false;
			mode.Depth = (uint) DefaultDepth(_dpy, screen);
			mode.Frequency = modeLineToFrequency(pixelClock > 0 ? (uint)pixelClock : 0, xmode.htotal, xmode.vtotal);
			mode.Width = xmode.hdisplay;
			mode.Height = xmode.vdisplay;

			// the mode line comes with private data of the driver, which is the caller's to free
			if (xmode.privsize > 0)
				XFree(xmode.c_private);

			nlinfo("3D: Current XF86VidMode mode: %dx%d, %d Hz, %dbit", mode.Width, mode.Height, mode.Frequency, mode.Depth);

			found = true;
		}
		else
		{
			nlwarning("3D: XF86VidModeGetModeLine failed, cannot get current video mode");
		}
	}

#endif // XF86VidMode

	if (!found)
	{
		mode.Windowed = _CurrentMode.Windowed;
		mode.OffScreen = _CurrentMode.OffScreen;
		mode.Depth = (uint) DefaultDepth(_dpy, screen);
		mode.Frequency = 0;
		mode.Width = DisplayWidth(_dpy, screen);
		mode.Height = DisplayHeight(_dpy, screen);

		found = true;

		nldebug("Current mode: %dx%d, %d Hz, %dbit", mode.Width, mode.Height, mode.Frequency, mode.Depth);
	}

#endif // NL_OS_UNIX

	return true;
}

// --------------------------------------------------
void CDriverGL::setWindowTitle(const ucstring &title)
{
	H_AUTO_OGL(CDriverGL_setWindowTitle)

	if (_win == EmptyWindow)
		return;

#ifdef NL_OS_WINDOWS

	if (!SetWindowTextW(_win, (WCHAR*)title.c_str()))
	{
		nlwarning("SetWindowText failed: %s", formatErrorMessage(getLastError()).c_str());
	}

#elif defined(NL_OS_MAC)

	[[containerView() window] setTitle:
		[NSString stringWithUTF8String:title.toUtf8().c_str()]];

#elif defined (NL_OS_UNIX)

#ifdef X_HAVE_UTF8_STRING
	// UTF8 properties
	Xutf8SetWMProperties (_dpy, _win, (char*)title.toUtf8().c_str(), (char*)title.toUtf8().c_str(), nullptr, 0, nullptr, nullptr, nullptr);
#else
	// standard properties
	XTextProperty text_property;
	if (XStringListToTextProperty((char**)&title.toUtf8().c_str(), 1, &text_property) != 0)
	{
		XSetWMProperties (_dpy, _win, &text_property, &text_property,  NULL, 0, NULL, NULL, NULL);
	}
	else
	{
		nlwarning("3D: Can't convert title to TextProperty");
	}
#endif

#endif // NL_OS_WINDOWS
}

#if defined(NL_OS_UNIX) && !defined(NL_OS_MAC)

// ***************************************************************************
void CDriverGL::getMonitorRects(std::vector<NLMISC::CRect> &monitors) const
{
	monitors.clear();

	// init() got no connection to an X server
	if (_dpy == nullptr)
		return;

	int screen = DefaultScreen(_dpy);

#ifdef HAVE_XRANDR
	if (_xrandr_version >= 105)
	{
		int nmonitors = 0;
		XRRMonitorInfo *monitor = XRRGetMonitors(_dpy, RootWindow(_dpy, screen), 1, &nmonitors);
		if (monitor)
		{
			for (sint i = 0; i < nmonitors; ++i)
			{
				if (monitor[i].width <= 0 || monitor[i].height <= 0)
					continue;

				NLMISC::CRect rect(monitor[i].x, monitor[i].y, monitor[i].width, monitor[i].height);
				if (monitor[i].primary)
					monitors.insert(monitors.begin(), rect);
				else
					monitors.push_back(rect);
			}

			XRRFreeMonitors(monitor);
		}
	}
#endif // HAVE_XRANDR

	// without the monitors of XRandR 1.5, the X screen is the one rectangle there is
	if (monitors.empty())
		monitors.push_back(NLMISC::CRect(0, 0, DisplayWidth(_dpy, screen), DisplayHeight(_dpy, screen)));
}

#endif // NL_OS_UNIX && !NL_OS_MAC

// ***************************************************************************
bool CDriverGL::keepWindowPosOnMonitors(sint32 &x, sint32 &y)
{
	// only a top level window of the driver has a place of its own on the desktop
	if (_win == EmptyWindow || !_DestroyWindow)
		return false;

	// the monitors, and the size of the window with its frame
	std::vector<NLMISC::CRect> monitors;
	uint32 width = 0;
	uint32 height = 0;

#ifdef NL_OS_WINDOWS

	// a minimized window is nowhere (Windows reports it at -32000,-32000): its position is left alone
	RECT frame;
	if (IsIconic(_win) || !GetWindowRect(_win, &frame))
		return false;

	width = (uint32)(frame.right - frame.left);
	height = (uint32)(frame.bottom - frame.top);
	getMonitorWorkAreas(monitors);

#elif defined(NL_OS_MAC)

	// Cocoa counts y upwards from the bottom of the screen with the menu bar, which is the first one; NeL counts
	// it downwards from the top of that screen (see setWindowPos)
	NSArray *screens = [NSScreen screens];
	if ([screens count] == 0)
		return false;

	CGFloat menuScreenHeight = [(NSScreen *)[screens objectAtIndex:0] frame].size.height;
	for (NSUInteger i = 0; i < [screens count]; ++i)
	{
		// the screen without the menu bar and the Dock
		NSRect visible = [(NSScreen *)[screens objectAtIndex:i] visibleFrame];
		monitors.push_back(NLMISC::CRect((sint32)visible.origin.x, (sint32)(menuScreenHeight - visible.origin.y - visible.size.height),
		    (uint32)visible.size.width, (uint32)visible.size.height));
	}

	NSRect windowFrame = [[containerView() window] frame];
	width = (uint32)windowFrame.size.width;
	height = (uint32)windowFrame.size.height;

#elif defined (NL_OS_UNIX)

	// the frame of the window manager as far as it is known: its left and top sizes
	sint32 frameLeft = std::max(_DecorationWidth, (sint32)0);
	sint32 frameTop = std::max(_DecorationHeight, (sint32)0);
	width = (uint32)_CurrentMode.Width + 2 * frameLeft;
	height = (uint32)_CurrentMode.Height + frameTop + frameLeft;
	getMonitorRects(monitors);

#endif // NL_OS_WINDOWS

	sint32 wantedX = x;
	sint32 wantedY = y;
	if (!keepWindowOnMonitors(monitors, x, y, width, height))
		return false;

	nlinfo("3D: The window position %d,%d is on no monitor: the window is centered on the primary monitor, at %d,%d", wantedX, wantedY, x, y);
	return true;
}

// ***************************************************************************
void CDriverGL::setWindowPos(sint32 x, sint32 y)
{
	H_AUTO_OGL(CDriverGL_setWindowPos)

	_WindowX = x;
	_WindowY = y;

	if (_win == EmptyWindow || !_CurrentMode.Windowed)
		return;

	// a position on no monitor (saved under another monitor layout) leaves the window out of reach
	if (keepWindowPosOnMonitors(x, y))
	{
		_WindowX = x;
		_WindowY = y;
	}

#ifdef NL_OS_WINDOWS

	// save relative cursor
	POINT cursorPos;
	BOOL cursorPosOk = mayMoveSystemCursor()
	    && isSystemCursorInClientArea()
	    && GetCursorPos(&cursorPos)
	    && ScreenToClient(_win, &cursorPos);

	// without activation (setWindowActivation) the position neither activates the window nor brings it to the front
	SetWindowPos(_win, NULL, x, y, 0, 0, SWP_NOSIZE | (_WindowActivation ? 0 : SWP_NOZORDER | SWP_NOACTIVATE));

	if (cursorPosOk)
	{
		ClientToScreen(_win, &cursorPos);
		SetCursorPos(cursorPos.x, cursorPos.y);
	}

#elif defined(NL_OS_MAC)
	// get the rect (position, size) of the screen with menu bar
	NSRect screenRect = [[[NSScreen screens] objectAtIndex:0] frame];

	// get the rect (position, size) of the window
	NSRect windowRect = [[containerView() window] frame];

	// convert y from NeL coordinates to cocoa coordinates
	y = screenRect.size.height - y;

	// tell cocoa to move the window
	[[containerView() window] setFrameTopLeftPoint:NSMakePoint(x, y)];

#elif defined (NL_OS_UNIX)

	if (_CurrentMode.Windowed)
		XMoveWindow(_dpy, _win, x, y);

#endif // NL_OS_WINDOWS
}

// ***************************************************************************
void CDriverGL::showWindow(bool show)
{
	H_AUTO_OGL(CDriverGL_showWindow)

	// don't change window visibility, if we didn't create the window
	if (_win == EmptyWindow || !_DestroyWindow)
		return;

	_WindowVisible = show;

#ifdef NL_OS_WINDOWS

	// without activation: shown with SetWindowPos, as the first ShowWindow of a process can take the show state the
	// process was started with instead
	if (show && !_WindowActivation)
		SetWindowPos(_win, NULL, 0, 0, 0, 0, SWP_SHOWWINDOW | SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);
	else
		ShowWindow (_win, show ? SW_SHOW:SW_HIDE);

#elif defined(NL_OS_MAC)

	// TODO: Missing Mac Implementation for showWindow

#elif defined (NL_OS_UNIX)

	if (show)
	{
		// if window is mapped, then MapNotify event will not trigger and XPeekIfEvent deadlocks
		XWindowAttributes attr;
		XGetWindowAttributes(_dpy, _win, &attr);
		if (attr.map_state == IsUnmapped)
		{
			XMapRaised(_dpy, _win);
			// sync to MapNotify event or setWindowSize() in GNOME might resize window to wrong size
			XEvent event;
			nlctassert(sizeof(XPointer) >= sizeof(_win));
			XPeekIfEvent(_dpy, &event, WaitForNotify, reinterpret_cast<XPointer>(_win));
		}

		// fix window position if windows manager want to impose them
		setWindowPos(_WindowX, _WindowY);
	}
	else
	{
		XUnmapWindow(_dpy, _win);
	}

#endif // NL_OS_WINDOWS
}

// --------------------------------------------------
emptyProc CDriverGL::getWindowProc()
{
	H_AUTO_OGL(CDriverGL_getWindowProc)

	return (emptyProc)GlWndProc;
}

// --------------------------------------------------
bool CDriverGL::createContext()
{
#ifdef USE_OPENGLES
	uint samples = 0;

	if (_CurrentMode.AntiAlias > -1)
	{
		if (_CurrentMode.AntiAlias == 0)
		{
			samples = 4;
		}
		else
		{
			samples = _CurrentMode.AntiAlias;
		}
	}

	EGLint attribList[] =
	{
		EGL_RED_SIZE,		8,
		EGL_GREEN_SIZE,		8,
		EGL_BLUE_SIZE,		8,
		EGL_ALPHA_SIZE,		8,
		EGL_DEPTH_SIZE,		16,
		EGL_STENCIL_SIZE,	8,
//		EGL_SAMPLE_BUFFERS,	_CurrentMode.AntiAlias > -1 ? 1:0,
//		EGL_SAMPLES,		samples,
		EGL_RENDERABLE_TYPE,
		EGL_OPENGL_ES_BIT,
		EGL_NONE
	};

	// Get Display
	_EglDisplay = EGL_NO_DISPLAY; // eglGetDisplay(_hDC);

	if (_EglDisplay == EGL_NO_DISPLAY)
	{
		_EglDisplay = eglGetDisplay(EGL_DEFAULT_DISPLAY);

		if (_EglDisplay == EGL_NO_DISPLAY)
		{
			nlwarning("3D: failed to get display 0x%x", eglGetError());
			return false;
		}
	}

	// Initialize EGL
	EGLint majorVersion;
	EGLint minorVersion;

	if (!eglInitialize(_EglDisplay, &majorVersion, &minorVersion))
	{
		return EGL_FALSE;
	}

	const char *extensions = eglQueryString(_EglDisplay, EGL_EXTENSIONS);


	// Get configs
	EGLint numConfigs;

	if (!eglGetConfigs(_EglDisplay, NULL, 0, &numConfigs))
	{
		return false;
	}

	// Choose config
	EGLConfig config = NULL;

	if (!eglChooseConfig(_EglDisplay, attribList, &config, 1, &numConfigs))
	{
		return false;
	}

	// Create a surface
	_EglSurface = eglCreateWindowSurface(_EglDisplay, config, (EGLNativeWindowType)_win, NULL);

	if (_EglSurface == EGL_NO_SURFACE)
	{
		return false;
	}

	// Create a GL context
	EGLint contextAttribs[] =
	{
		EGL_CONTEXT_CLIENT_VERSION, 1,
		EGL_NONE
	};

	_EglContext = eglCreateContext(_EglDisplay, config, EGL_NO_CONTEXT, contextAttribs);

	if (_EglContext == EGL_NO_CONTEXT)
	{
		return false;
	}

	// Make the context current
	if (!eglMakeCurrent(_EglDisplay, _EglSurface, _EglSurface, _EglContext))
	{
		return false;
	}
#elif defined(NL_OS_WINDOWS)
	_hDC = GetDC(_win);
	_CurrentMode.Depth = uint8(GetDeviceCaps(_hDC,BITSPIXEL));

	wglMakeCurrent(_hDC,NULL);
	// ---
	memset(&_pfd,0,sizeof(_pfd));
	_pfd.nSize        = sizeof(_pfd);
	_pfd.nVersion     = 1;
	_pfd.dwFlags      = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
	_pfd.iPixelType   = PFD_TYPE_RGBA;
	_pfd.cColorBits   = _CurrentMode.Depth;
	// Choose best suited Depth Buffer.
	if(_CurrentMode.Depth <= 16)
	{
		_pfd.cDepthBits   = 16;
	}
	else
	{
		_pfd.cDepthBits = 24;
		_pfd.cAlphaBits	= 8;
		_pfd.cStencilBits = 8;
	}
	_pfd.iLayerType	  = PFD_MAIN_PLANE;
	int pf=ChoosePixelFormat(_hDC,&_pfd);
	if (!pf)
	{
		return false;
	}

	if ( !SetPixelFormat(_hDC,pf,&_pfd) )
	{
		return false;
	}
	_hRC=wglCreateContext(_hDC);

	wglMakeCurrent(_hDC,_hRC);
#endif

	return true;
}

// --------------------------------------------------
bool CDriverGL::activate()
{
	H_AUTO_OGL(CDriverGL_activate);

#ifdef USE_OPENGLES

	if (_win == EmptyWindow)
		return false;

	EGLContext ctx = eglGetCurrentContext();

	if (ctx != _EglContext)
	{
		// Make the context current
		if (!eglMakeCurrent(_EglDisplay, _EglSurface, _EglSurface, _EglContext))
		{
			return false;
		}
	}

#elif defined(NL_OS_WINDOWS)

	// the context of a display in a window or off screen (a pbuffer, which has no window)
	if (!_hRC)
		return false;

	HGLRC hglrc = wglGetCurrentContext();

	if (hglrc != _hRC && !wglMakeCurrent(_hDC, _hRC))
	{
		nlwarning("3D: the context of the driver cannot be made current (wglMakeCurrent %u)", (uint)GetLastError());
		return false;
	}

#elif defined(NL_OS_MAC)

	if (_win == EmptyWindow)
		return false;

	if([NSOpenGLContext currentContext] != _ctx)
		[_ctx makeCurrentContext];

#elif defined (NL_OS_UNIX)

	if (_win == EmptyWindow)
		return false;

	// also when no context is current: the release of the display deletes its objects in it
	if (glXGetCurrentContext() != _ctx && !glXMakeCurrent(_dpy, _win, _ctx))
	{
		nlwarning("3D: the context of the driver cannot be made current (glXMakeCurrent)");
		return false;
	}

#endif // USE_OPENGLES

	return true;
}

// --------------------------------------------------
void CDriverGL::getCurrentContext(CCurrentContext &context) const
{
	context.Own = false;
#ifdef USE_OPENGLES
#elif defined(NL_OS_WINDOWS)
	context.DC = wglGetCurrentDC();
	context.Context = wglGetCurrentContext();
	context.Own = context.Context == _hRC;
#elif defined(NL_OS_MAC)
	context.Context = [NSOpenGLContext currentContext];
	context.Own = context.Context == _ctx;
#elif defined(NL_OS_UNIX)
	context.XDisplay = glXGetCurrentDisplay();
	context.Draw = glXGetCurrentDrawable();
	context.Context = glXGetCurrentContext();
	context.Own = context.Context == _ctx;
#endif
}

// --------------------------------------------------
void CDriverGL::makeCurrentAgain(const CCurrentContext &context) const
{
	// The context of this driver is gone with its display, or was current all the time; when none was current, none is
	if (context.Own)
		return;
#ifdef USE_OPENGLES
#elif defined(NL_OS_WINDOWS)
	if (context.Context)
	{
		if (!wglMakeCurrent(context.DC, context.Context))
			nlwarning("3D: the context that was current before cannot be made current again (wglMakeCurrent %u)", (uint)GetLastError());
	}
	else if (wglGetCurrentContext())
		wglMakeCurrent(nullptr, nullptr);
#elif defined(NL_OS_MAC)
	if (context.Context)
		[context.Context makeCurrentContext];
	else
		[NSOpenGLContext clearCurrentContext];
#elif defined(NL_OS_UNIX)
	if (context.Context)
	{
		if (!glXMakeCurrent(context.XDisplay, context.Draw, context.Context))
			nlwarning("3D: the context that was current before cannot be made current again (glXMakeCurrent)");
	}
	else if (glXGetCurrentContext())
		glXMakeCurrent(glXGetCurrentDisplay(), None, nullptr);
#endif
}

// --------------------------------------------------
CDriverGL::CContextScope::CContextScope(CDriverGL &driver)
    : m_Driver(driver)
{
	m_Driver.getCurrentContext(m_Previous);
	m_Driver.activate();
}

// --------------------------------------------------
CDriverGL::CContextScope::~CContextScope()
{
	m_Driver.makeCurrentAgain(m_Previous);
}

// --------------------------------------------------
IDriver::TMessageBoxId CDriverGL::systemMessageBox (const char* message, const char* title, IDriver::TMessageBoxType type, TMessageBoxIcon icon)
{
	H_AUTO_OGL(CDriverGL_systemMessageBox)
#ifdef NL_OS_WINDOWS
	switch (::MessageBoxW(NULL, nlUtf8ToWide(message), nlUtf8ToWide(title), ((type == retryCancelType) ? MB_RETRYCANCEL :
										(type==yesNoCancelType)?MB_YESNOCANCEL:
										(type==okCancelType)?MB_OKCANCEL:
										(type==abortRetryIgnoreType)?MB_ABORTRETRYIGNORE:
										(type==yesNoType)?MB_YESNO|MB_ICONQUESTION:MB_OK)|

										((icon==handIcon)?MB_ICONHAND:
										(icon==questionIcon)?MB_ICONQUESTION:
										(icon==exclamationIcon)?MB_ICONEXCLAMATION:
										(icon==asteriskIcon)?MB_ICONASTERISK:
										(icon==warningIcon)?MB_ICONWARNING:
										(icon==errorIcon)?MB_ICONERROR:
										(icon==informationIcon)?MB_ICONINFORMATION:
										(icon==stopIcon)?MB_ICONSTOP:0)))
										{
											case IDOK:
												return okId;
											case IDCANCEL:
												return cancelId;
											case IDABORT:
												return abortId;
											case IDRETRY:
												return retryId;
											case IDIGNORE:
												return ignoreId;
											case IDYES:
												return yesId;
											case IDNO:
												return noId;
										}
	nlstop;
#else // NL_OS_WINDOWS
	// TODO: if user did not launch from console, then program "freezes" without explanation or possibility to continue
	//IDriver::systemMessageBox (message, title, type, icon);
	// log only
	printf("%s:%s\n", title, message);
	nlwarning("%s: %s", title, message);
#endif // NL_OS_WINDOWS
	return okId;
}

void CDriverGL::getWindowSize(uint32 &width, uint32 &height)
{
	H_AUTO_OGL(CDriverGL_getWindowSize)

#ifdef NL_OS_WINDOWS
	// In the picture mode of a minimized window, the size of the window is the one it had before it was
	// minimized, which is the size of the frame buffer object the frames are drawn into
	if (m_MinimizedPictureMode)
	{
		width = m_MinimizedPictureWidth;
		height = m_MinimizedPictureHeight;
		return;
	}
#endif // NL_OS_WINDOWS

	if (_CurrentMode.OffScreen)
	{
#ifdef NL_OS_WINDOWS

#ifndef USE_OPENGLES
		if (_PBuffer)
		{
			nwglQueryPbufferARB( _PBuffer, WGL_PBUFFER_WIDTH_ARB, (int*)&width );
			nwglQueryPbufferARB( _PBuffer, WGL_PBUFFER_HEIGHT_ARB, (int*)&height );
		}
#endif

#endif
	}
	else
	{
#ifdef NL_OS_MAC
		if (m_FullscreenWindow)
		{
			width = _backBufferWidth;
			height = _backBufferHeight;
			return;
		}
#endif
		width = _CurrentMode.Width;
		height = _CurrentMode.Height;
	}
}

void CDriverGL::setWindowSize(uint32 width, uint32 height)
{
	H_AUTO_OGL(CDriverGL_setWindowSize)

	if (_win == EmptyWindow)
		return;

#if defined(NL_OS_WINDOWS)

	// resize the window
	RECT rc;
	SetRect (&rc, 0, 0, width, height);
	AdjustWindowRectEx(&rc, GetWindowStyle(_win), GetMenu(_win) != NULL, GetWindowExStyle(_win));
	UINT flags = SWP_NOZORDER | SWP_NOACTIVATE;
	// set position to (0, 0) if fullscreen
	if (_CurrentMode.Windowed)
		flags |= SWP_NOMOVE;
	SetWindowPos(_win, NULL, 0, 0, rc.right - rc.left, rc.bottom - rc.top, flags);

	// init window width and height
	if (_CurrentMode.Windowed)
	{
		// TODO: this gives wrong info for initial fullscreen window so limit for windowed only for now
		RECT clientRect;
		GetClientRect(_win, &clientRect);
		_CurrentMode.Width = uint16(clientRect.right-clientRect.left);
		_CurrentMode.Height = uint16(clientRect.bottom-clientRect.top);
		GetWindowRect(_win, &clientRect);
		_WindowX = clientRect.left;
		_WindowY = clientRect.top;
	}
	else
	{
		_CurrentMode.Width = width;
		_CurrentMode.Height = height;
		_WindowX = 0;
		_WindowY = 0;
	}

#elif defined(NL_OS_MAC)

	// for fullscreen mode, adjust the back buffer size to desired resolution
	if (m_FullscreenWindow)
	{
		// disable and re-enable fullscreen
		// fixes #1062 of the former issue tracker
		setWindowStyle(EWSWindowed);
		setWindowStyle(EWSFullscreen);

		// set the back buffer manually to match the desired rendering resolution
		GLint dim[2]   = { (GLint)width, (GLint)height };
		CGLError error = CGLSetParameter(
			(CGLContextObj)[_ctx CGLContextObj],
			kCGLCPSurfaceBackingSize, dim);

		if(error != kCGLNoError)
			nlerror("cannot set kCGLCPSurfaceBackingSize parameter (%s)",
				CGLErrorString(error));

		_backBufferHeight = height;
		_backBufferWidth  = width;
	}
	else
	{
		// only change the window size if the driver created the window itself
		if(_DestroyWindow)
		{
			// get the windows current frame
			NSRect rect = [[containerView() window] frame];

			// convert the desired content size to window size
			rect = [[containerView() window] frameRectForContentRect:
				NSMakeRect(rect.origin.x, rect.origin.y, width, height)];

			// update window dimensions
			[[containerView() window] setFrame:rect display:YES];
		}
	}

#elif defined(NL_OS_UNIX)

	if (!_Resizable)
	{
		// Update WM hints (disallow resizing)
		XSizeHints *size_hints = XAllocSizeHints();

		size_hints->flags = PMinSize | PMaxSize;
		size_hints->min_width = width;
		size_hints->min_height = height;
		size_hints->max_width = width;
		size_hints->max_height = height;

		XSetWMNormalHints(_dpy, _win, size_hints);
		XFree(size_hints);
	}
	else
	{
//		XSetWMNormalHints(_dpy, _win, StdHints);
	}

	if (width != _CurrentMode.Width || height != _CurrentMode.Height)
	{
		// resize the window
		XResizeWindow(_dpy, _win, width, height);

		_CurrentMode.Width = width;
		_CurrentMode.Height = height;
	}

#endif // NL_OS_WINDOWS
}

void CDriverGL::getWindowPos(sint32 &x, sint32 &y)
{
	H_AUTO_OGL(CDriverGL_getWindowPos)

	// Off-screen rendering ?
	if (_CurrentMode.OffScreen)
	{
		x = y = 0;
	}
	else
	{
		x = _WindowX;
		y = _WindowY;
	}
}

// --------------------------------------------------
bool CDriverGL::isActive()
{
	H_AUTO_OGL(CDriverGL_isActive)

	if (_win == EmptyWindow)
		return false;

	bool res = true;

#ifdef NL_OS_WINDOWS

	res = (IsWindow(_win) != FALSE);

#elif defined(NL_OS_MAC)
	// TODO: Missing Mac Implementation for isActive (always true if a window is set)
#elif defined (NL_OS_UNIX)

	// check if our window is still active
	XWindowAttributes attr;
	Status status = XGetWindowAttributes(_dpy, _win, &attr);

	res = (status == 1);

#endif // NL_OS_UNIX

	return res;
}

// --------------------------------------------------
bool CDriverGL::isWindowMinimized() const
{
	H_AUTO_OGL(CDriverGL_isWindowMinimized)

	if (_win == EmptyWindow)
		return false;

	bool res = false;

#ifdef NL_OS_WINDOWS

	res = (IsIconic(_win) != FALSE);

#elif defined(NL_OS_MAC)

	// the window that holds the view of the driver, also in fullscreen
	res = ([[(NSView *)_win window] isMiniaturized] == YES);

#elif defined (NL_OS_UNIX)

	// what the window manager states in the _NET_WM_STATE property of the window, see GlWndProc
	res = _WindowMinimized;

#endif // NL_OS_UNIX

	return res;
}

// --------------------------------------------------
void CDriverGL::restoreWindow()
{
	H_AUTO_OGL(CDriverGL_restoreWindow)

	// only a window of the driver's own, and only when it is minimized
	if (_win == EmptyWindow || !_DestroyWindow || !isWindowMinimized())
		return;

#ifdef NL_OS_WINDOWS

	if (!_WindowActivation)
	{
		// Restored without being activated (setWindowActivation). Windows maximizes a window only by activating it
		// (SW_SHOWMAXIMIZED): one that was maximized before it was minimized comes back at its normal size.
		WINDOWPLACEMENT placement;
		placement.length = sizeof(placement);
		if (GetWindowPlacement(_win, &placement) && (placement.flags & WPF_RESTORETOMAXIMIZED) != 0)
			nlinfo("The window comes back at its normal size, not maximized as before it was minimized: it is not activated (setWindowActivation), and Windows maximizes a window only by activating it");
		ShowWindow(_win, SW_SHOWNOACTIVATE);
		return;
	}
	ShowWindow(_win, SW_RESTORE);
	// the system decides whether a program may take the foreground; where it does not let it, the button of
	// the window flashes in the task bar
	SetForegroundWindow(_win);

#elif defined(NL_OS_MAC)

	[[(NSView *)_win window] deminiaturize:nil];
	[NSApp activateIgnoringOtherApps:YES];

#elif defined (NL_OS_UNIX)

	// A client maps its window to leave the iconic state. A window manager that keeps a minimized window mapped
	// has nothing to do for that request, so it is also asked to activate the window, which shows it.
	XMapRaised(_dpy, _win);

	XEvent xev;
	memset(&xev, 0, sizeof(xev));
	xev.xclient.type = ClientMessage;
	xev.xclient.window = _win;
	xev.xclient.message_type = XInternAtom(_dpy, "_NET_ACTIVE_WINDOW", False);
	xev.xclient.format = 32;
	xev.xclient.data.l[0] = 1; // 1 for Application, 2 for Page or Taskbar, 0 for old source
	xev.xclient.data.l[1] = CurrentTime;
	xev.xclient.data.l[2] = 0;
	if (!XSendEvent(_dpy, XDefaultRootWindow(_dpy), False, SubstructureRedirectMask | SubstructureNotifyMask, &xev))
	{
		nlwarning("3D: Failed to ask the window manager to activate the window");
	}
	XFlush(_dpy);

#endif // NL_OS_UNIX
}

// --------------------------------------------------
void CDriverGL::setMinimizedWindowPictureSupplied(bool supplied)
{
	H_AUTO_OGL(CDriverGL_setMinimizedWindowPictureSupplied)

#ifdef NL_OS_WINDOWS

	// Nothing that is drawn into the frame buffer of a minimized window can be read back, and its client area
	// is empty: in picture mode the frames are drawn into a frame buffer object that stands for the window,
	// with the depth and the stencil in one render buffer (see enterMinimizedPictureMode). Without these no
	// picture can be supplied, and the pictures stay those of the desktop compositor
#ifdef USE_OPENGLES
	bool frameBufferObject = false;
#else
	bool frameBufferObject = supportFrameBufferObject() && supportPackedDepthStencil();
#endif
	if (supplied && !frameBufferObject)
	{
		if (!m_MinimizedPictureUnsupportedReported)
		{
			m_MinimizedPictureUnsupportedReported = true;
			nlinfo("3D: The picture of the minimized window is not available with this display adapter: the driver has no frame buffer object with a depth and stencil buffer to draw the frames into");
		}
		return;
	}

	// (when it is withdrawn, picture mode is left at the end of the frame, see updateMinimizedPictureMode)
	m_MinimizedPicture.setSupplied(_win, supplied);

#endif // NL_OS_WINDOWS
}

// --------------------------------------------------
bool CDriverGL::isMinimizedWindowPictureWanted() const
{
	H_AUTO_OGL(CDriverGL_isMinimizedWindowPictureWanted)

#ifdef NL_OS_WINDOWS

	return m_MinimizedPictureMode;

#else

	// no window system of the other platforms is supplied with such pictures
	return false;

#endif // NL_OS_WINDOWS
}

#ifdef NL_OS_WINDOWS

// --------------------------------------------------
void CDriverGL::endMinimizedPictureFrame()
{
	// The frame that ends is in the frame buffer object that stands for the window, and that one is bound,
	// as long as no texture is the render target (none is at the swap of an ordinary frame)
	if (_win == EmptyWindow || _RenderTargetFBO || _TextureTarget)
		return;

	// It is read back the way the frame of a window is, and handed over, when a picture is due
	if (m_MinimizedPicture.isPictureDue())
	{
		NLMISC::TTicks readStart = NLMISC::CTime::getPerformanceTime();
		CBitmap picture;
		getBuffer(picture);
		m_MinimizedPicture.setPicture(_win, picture, readStart);
	}

#ifndef USE_OPENGLES
	// The window was restored while this frame was drawn (picture mode is only left after the swap): the
	// frame is copied to the back buffer of the window, so that the swap shows it. Where the driver cannot
	// copy between frame buffers, or the window came back at another size, the window gets its first frame
	// with the next swap
	if (!IsIconic(_win) && _Extensions.FrameBufferBlit
		&& _CurrentMode.Width == m_MinimizedPictureWidth && _CurrentMode.Height == m_MinimizedPictureHeight)
	{
		// (the copy goes by the scissor, which setupScissor then puts back)
		glDisable(GL_SCISSOR_TEST);
		nglBindFramebufferEXT(GL_READ_FRAMEBUFFER_EXT, m_WindowFrameBuffer);
		nglBindFramebufferEXT(GL_DRAW_FRAMEBUFFER_EXT, 0);
		nglBlitFramebufferEXT(0, 0, (GLint)m_MinimizedPictureWidth, (GLint)m_MinimizedPictureHeight,
			0, 0, (GLint)m_MinimizedPictureWidth, (GLint)m_MinimizedPictureHeight, GL_COLOR_BUFFER_BIT, GL_NEAREST);
		nglBindFramebufferEXT(GL_FRAMEBUFFER_EXT, m_WindowFrameBuffer);
		setupScissor(_CurrScissor);
	}
#endif // USE_OPENGLES
}

// --------------------------------------------------
void CDriverGL::updateMinimizedPictureMode()
{
	// The desktop compositor is told when the last picture is out of date, and the mode follows what it asks
	// for: entered with its first request, left when it has stopped asking, when the window was restored and
	// when the pictures are no longer supplied
	bool wanted = _win != EmptyWindow && m_MinimizedPicture.endFrame(_win);
	if (wanted && !m_MinimizedPictureMode)
	{
		// no frame can be read back without the mode: the window gets the pictures of the compositor again
		if (!enterMinimizedPictureMode())
			m_MinimizedPicture.setSupplied(_win, false);
	}
	else if (wanted && m_MinimizedPictureMode)
	{
		// the window was shown at another size and minimized again since the mode was entered: the frame
		// buffer object is made again at the size the window has now
		uint32 width, height;
		m_MinimizedPicture.getWindowSize(width, height);
		if (width != m_MinimizedPictureWidth || height != m_MinimizedPictureHeight)
		{
			leaveMinimizedPictureMode();
			if (!enterMinimizedPictureMode())
				m_MinimizedPicture.setSupplied(_win, false);
		}
	}
	else if (!wanted && m_MinimizedPictureMode)
	{
		leaveMinimizedPictureMode();
	}
}

// --------------------------------------------------
bool CDriverGL::enterMinimizedPictureMode()
{
#ifndef USE_OPENGLES

	uint32 width, height;
	m_MinimizedPicture.getWindowSize(width, height);

	// A frame buffer object of the size the window had before it was minimized, with what the frame buffer of
	// the window has: the colors, and a depth and a stencil buffer
	GLuint frameBuffer = 0;
	nglGenFramebuffersEXT(1, &frameBuffer);
	nglGenRenderbuffersEXT(1, &m_MinimizedPictureColorBuffer);
	nglGenRenderbuffersEXT(1, &m_MinimizedPictureDepthStencilBuffer);
	nglBindRenderbufferEXT(GL_RENDERBUFFER_EXT, m_MinimizedPictureColorBuffer);
	nglRenderbufferStorageEXT(GL_RENDERBUFFER_EXT, GL_RGBA8, (GLsizei)width, (GLsizei)height);
	nglBindRenderbufferEXT(GL_RENDERBUFFER_EXT, m_MinimizedPictureDepthStencilBuffer);
	nglRenderbufferStorageEXT(GL_RENDERBUFFER_EXT, GL_DEPTH24_STENCIL8_EXT, (GLsizei)width, (GLsizei)height);
	nglBindFramebufferEXT(GL_FRAMEBUFFER_EXT, frameBuffer);
	nglFramebufferRenderbufferEXT(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_RENDERBUFFER_EXT, m_MinimizedPictureColorBuffer);
	nglFramebufferRenderbufferEXT(GL_FRAMEBUFFER_EXT, GL_DEPTH_ATTACHMENT_EXT, GL_RENDERBUFFER_EXT, m_MinimizedPictureDepthStencilBuffer);
	nglFramebufferRenderbufferEXT(GL_FRAMEBUFFER_EXT, GL_STENCIL_ATTACHMENT_EXT, GL_RENDERBUFFER_EXT, m_MinimizedPictureDepthStencilBuffer);

	GLenum status = (GLenum)nglCheckFramebufferStatusEXT(GL_FRAMEBUFFER_EXT);
	if (status != GL_FRAMEBUFFER_COMPLETE_EXT)
	{
		nlwarning("3D: The picture of the minimized window is not supplied: the frame buffer object of %ux%u to draw the frames into is not complete (status 0x%x)", width, height, (uint)status);
		nglBindFramebufferEXT(GL_FRAMEBUFFER_EXT, 0);
		nglDeleteFramebuffersEXT(1, &frameBuffer);
		nglDeleteRenderbuffersEXT(1, &m_MinimizedPictureColorBuffer);
		nglDeleteRenderbuffersEXT(1, &m_MinimizedPictureDepthStencilBuffer);
		m_MinimizedPictureColorBuffer = 0;
		m_MinimizedPictureDepthStencilBuffer = 0;
		// a texture that is the render target is bound again
		if (_RenderTargetFBO)
			activeFrameBufferObject(_RenderTargetFBO.getPtr());
		return false;
	}

	// What new render buffers hold is undefined, and a frame does not have to draw over all of the window, nor
	// to clear its stencil buffer: the three buffers start cleared. A clear goes by the scissor, which is set
	// again below, and by the write masks, which are those of the defaults that swapBuffers sets after this
	GLboolean colorMask[4];
	glGetBooleanv(GL_COLOR_WRITEMASK, colorMask);
	glDisable(GL_SCISSOR_TEST);
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	_DriverGLStates.enableZWrite(true);
	_DriverGLStates.stencilMask(std::numeric_limits<GLuint>::max());
	glClearColor(0.f, 0.f, 0.f, 0.f);
	glClearDepth(1.0);
	glClearStencil(0);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
	glColorMask(colorMask[0], colorMask[1], colorMask[2], colorMask[3]);

	// From here it stands for the frame buffer of the window, and is left bound as that; a texture that is the
	// render target is bound again, and binds it when it is left
	m_MinimizedPictureMode = true;
	m_MinimizedPictureWidth = width;
	m_MinimizedPictureHeight = height;
	m_WindowFrameBuffer = frameBuffer;
	if (_RenderTargetFBO)
		activeFrameBufferObject(_RenderTargetFBO.getPtr());

	// the viewport and the scissor go by the size of the window, which has changed
	setupViewport(_CurrViewport);
	setupScissor(_CurrScissor);

	nldebug("3D: Minimized window: picture mode, the frames are drawn into a frame buffer object of %ux%u", width, height);
	return true;

#else

	return false;

#endif // USE_OPENGLES
}

// --------------------------------------------------
void CDriverGL::leaveMinimizedPictureMode()
{
#ifndef USE_OPENGLES

	GLuint frameBuffer = m_WindowFrameBuffer;
	m_MinimizedPictureMode = false;
	m_WindowFrameBuffer = 0;

	// The frame buffer of the window is bound again, unless a texture is the render target, which binds it
	// when it is left
	if (!_RenderTargetFBO)
		nglBindFramebufferEXT(GL_FRAMEBUFFER_EXT, 0);
	nglDeleteFramebuffersEXT(1, &frameBuffer);
	nglDeleteRenderbuffersEXT(1, &m_MinimizedPictureColorBuffer);
	nglDeleteRenderbuffersEXT(1, &m_MinimizedPictureDepthStencilBuffer);
	m_MinimizedPictureColorBuffer = 0;
	m_MinimizedPictureDepthStencilBuffer = 0;

	// the viewport and the scissor go by the size of the window, which has changed
	setupViewport(_CurrViewport);
	setupScissor(_CurrScissor);

	nldebug("3D: Minimized window: picture mode is left");

#endif // USE_OPENGLES
}

#endif // NL_OS_WINDOWS

// ***************************************************************************
bool CDriverGL::supportMonitorColorProperties () const
{
#ifdef NL_OS_WINDOWS
	return _NeedToRestoreGammaRamp;
#else
	return false;
#endif
}

// ***************************************************************************
bool CDriverGL::setMonitorColorProperties (const CMonitorColorProperties &properties)
{
	H_AUTO_OGL(CDriverGL_setMonitorColorProperties )

#ifdef NL_OS_WINDOWS

	// Without the backup of the ramp of the display there is none to put back: the ramp is not changed
	if (!_NeedToRestoreGammaRamp)
		return false;

	// The ramp is the one of the whole display, which may have one of its own (a calibration). With neutral
	// properties the driver leaves it as it is, or puts it back if it changed it before: it writes none of its own.
	bool neutral = true;
	for (uint n = 0; n < 3; n++)
	{
		if (properties.Contrast[n] != 0.f || properties.Luminosity[n] != 0.f || properties.Gamma[n] != 0.f)
			neutral = false;
	}
	if (neutral && !m_GammaRampWritten)
		return true;

	// Get a DC
	HDC dc = CreateDCA ("DISPLAY", NULL, NULL, NULL);
	if (dc && neutral)
	{
		// Put back the ramp of the display
		bool result = SetDeviceGammaRamp(dc, _GammaRampBackuped) != FALSE;
		if (result)
			m_GammaRampWritten = false;
		DeleteDC(dc);
		return result;
	}
	else if (dc)
	{
		// The ramp
		WORD ramp[256*3];

		// For each composant
		uint c;
		for( c=0; c<3; c++ )
		{
			uint i;
			for( i=0; i<256; i++ )
			{
				// Floating value
				float value = (float)i / 256;

				// Contrast
				value = (float) max (0.0f, (value-0.5f) * (float) pow (3.f, properties.Contrast[c]) + 0.5f );

				// Gamma
				value = (float) pow (value, (properties.Gamma[c]>0) ? 1 - 3 * properties.Gamma[c] / 4 : 1 - properties.Gamma[c] );

				// Luminosity
				value = value + properties.Luminosity[c] / 2.f;
				ramp[i+(c<<8)] = (WORD)min ((int)65535, max (0, (int)(value * 65535)));
			}
		}

		// Set the ramp
		bool result = SetDeviceGammaRamp (dc, ramp) != FALSE;
		if (result)
			m_GammaRampWritten = true;

		// Delete the DC
		DeleteDC(dc);

		// Returns result
		return result;
	}
	else
	{
		nlwarning ("(CDriverGL::setMonitorColorProperties): can't create DC");
	}

#elif defined(NL_OS_MAC)
	// TODO for Mac: implement CDriverGL::setMonitorColorProperties
	nlwarning ("CDriverGL::setMonitorColorProperties not implemented");

#elif defined (NL_OS_UNIX)
	// TODO for Linux: implement CDriverGL::setMonitorColorProperties
	nlwarning ("CDriverGL::setMonitorColorProperties not implemented");

#endif

	return false;
}

#ifdef NL_OS_MAC
void CDriverGL::setupApplicationMenu()
{
	NSMenu*     menu;
	NSMenuItem* menuItem;
	NSString*   title;
	NSString*   appName;

	// get the applications name from it's process info
	appName = [[NSProcessInfo processInfo] processName];

	// create an empty menu object
	menu    = [[NSMenu alloc] initWithTitle:@""];

	// add the about menu item
	title = [@"About " stringByAppendingString:appName];
	[menu addItemWithTitle:title
		action:@selector(orderFrontStandardAboutPanel:) keyEquivalent:@""];

	// separator
	[menu addItem:[NSMenuItem separatorItem]];

	// add the hide application menu item
	title = [@"Hide " stringByAppendingString:appName];
	[menu addItemWithTitle:title
		action:@selector(hide:) keyEquivalent:@"h"];

	// add the hide others menu item
	menuItem = [menu addItemWithTitle:@"Hide Others"
		action:@selector(hideOtherApplications:) keyEquivalent:@"h"];
	[menuItem setKeyEquivalentModifierMask:(NSAlternateKeyMask|NSCommandKeyMask)];

	// add the show all menu item
	[menu addItemWithTitle:@"Show All"
		action:@selector(unhideAllApplications:) keyEquivalent:@""];

	// separator
	[menu addItem:[NSMenuItem separatorItem]];

	/*
		TODO on quit send EventDestroyWindowId
	*/
	// add the quit menu item
	title = [@"Quit " stringByAppendingString:appName];
	[menu addItemWithTitle:title
		action:@selector(terminate:) keyEquivalent:@"q"];

	// create an empty menu item and put the new menu into it as a subitem
	menuItem = [[NSMenuItem alloc] initWithTitle:@""
		action:nil keyEquivalent:@""];
	[menuItem setSubmenu:menu];

	// create a menu for the application
	[NSApp setMainMenu:[[NSMenu alloc] initWithTitle:@""]];

	// attach the new menu to the applications menu
	[[NSApp mainMenu] addItem:menuItem];
}
#endif

bool CDriverGL::copyTextToClipboard(const std::string &text)
{
	return _EventEmitter.copyTextToClipboard(text);
}

bool CDriverGL::pasteTextFromClipboard(std::string &text)
{
	return _EventEmitter.pasteTextFromClipboard(text);
}

#ifdef NL_OS_WINDOWS

bool CDriverGL::convertBitmapToIcon(const NLMISC::CBitmap &bitmap, HICON &icon, uint iconWidth, uint iconHeight, uint iconDepth, const NLMISC::CRGBA &col, sint hotSpotX, sint hotSpotY, bool cursor)
{
	CBitmap src = bitmap;

	// resample bitmap if necessary
	if (src.getWidth() != iconWidth || src.getHeight() != iconHeight)
	{
		src.resample(iconWidth, iconHeight);
	}
	CBitmap colorBm;
	colorBm.resize(iconWidth, iconHeight, CBitmap::RGBA);
	const CRGBA *srcColorPtr = (CRGBA *) &(src.getPixels()[0]);
	const CRGBA *srcColorPtrLast = srcColorPtr + (iconWidth * iconHeight);
	CRGBA *destColorPtr = (CRGBA *) &(colorBm.getPixels()[0]);
	static uint8 alphaThreshold = 127;
	do
	{
		destColorPtr->modulateFromColor(*srcColorPtr, col);
		std::swap(destColorPtr->R, destColorPtr->B);
		++ srcColorPtr;
		++ destColorPtr;
	}
	while (srcColorPtr != srcColorPtrLast);
	//
	HBITMAP colorHbm = NULL;
	HBITMAP maskHbm = NULL;
	//
	if (iconDepth == 16)
	{
		std::vector<uint16> colorBm16(iconWidth * iconHeight);
		const CRGBA *src32 = (const CRGBA *) &colorBm.getPixels(0)[0];

		for (uint k = 0; k < colorBm16.size(); ++k)
		{
			colorBm16[k] = ((uint16)(src32[k].R&0xf8)>>3) | ((uint16)(src32[k].G&0xfc)<<3) | ((uint16)(src32[k].B & 0xf8)<<8);
		}

		colorHbm = CreateBitmap(iconWidth, iconHeight, 1, 16, &colorBm16[0]);
		std::vector<uint8> bitMask((iconWidth * iconHeight + 7) / 8, 0);

		for (uint k = 0;k < colorBm16.size(); ++k)
		{
			if (src32[k].A <= alphaThreshold)
			{
				bitMask[k / 8] |= (0x80 >> (k & 7));
			}
		}

		maskHbm = CreateBitmap(iconWidth, iconHeight, 1, 1, &bitMask[0]);
	}
	else
	{
		colorHbm = CreateBitmap(iconWidth, iconHeight, 1, 32, &colorBm.getPixels(0)[0]);
		maskHbm = CreateBitmap(iconWidth, iconHeight, 1, 32, &colorBm.getPixels(0)[0]);
	}

	ICONINFO iconInfo;
	iconInfo.fIcon = cursor ? FALSE:TRUE;
	iconInfo.xHotspot = (DWORD) hotSpotX;
	iconInfo.yHotspot = (DWORD) hotSpotY;
	iconInfo.hbmMask = maskHbm;
	iconInfo.hbmColor = colorHbm;

	if (colorHbm && maskHbm)
	{
		icon = CreateIconIndirect(&iconInfo);
	}

	//
	if (colorHbm) DeleteObject(colorHbm);
	if (maskHbm) DeleteObject(maskHbm);

	return true;
}

#elif defined(NL_OS_MAC)

#elif defined(NL_OS_UNIX)

bool CDriverGL::convertBitmapToIcon(const NLMISC::CBitmap &bitmap, std::vector<long> &icon)
{
	// get bitmap width and height
	uint width = bitmap.getWidth();
	uint height = bitmap.getHeight();

	// icon position for bitmap
	uint pos = (uint)icon.size();

	// extend icon_data size for bitmap
	icon.resize(pos + 2 + width*height);

	// set bitmap width and height
	icon[pos++] = width;
	icon[pos++] = height;

	// convert RGBA to ARGB
	CObjectVector<uint8> pixels = bitmap.getPixels();
	for(uint j = 0; j < pixels.size(); j+=4)
		icon[pos++] = pixels[j] << 16 | pixels[j+1] << 8 | pixels[j+2] | pixels[j+3] << 24;

	return true;
}

#endif

#ifdef NL_STATIC
} // NLDRIVERGL/ES
#endif

} // NL3D
