// Ryzom - MMORPG Framework <https://wiki.ryzom.dev/>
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

#include "hardware.h"

#include "nel/misc/common.h"
#include "nel/misc/debug.h"
#include "nel/misc/i18n.h"
#include "nel/misc/system_info.h"
#include "nel/3d/driver.h"
#include "nel/3d/dru.h"
#include "nel/sound/driver/sound_driver.h"

#include <algorithm>
#include <cstdint>

#ifdef NL_OS_WINDOWS
#ifndef NL_COMP_MINGW
#define NOMINMAX
#endif
#include <windows.h>
#include <GL/gl.h>
#endif

using namespace NLMISC;

namespace CLIENT_CONFIG {

namespace {

// clang-format off
const char *s_Driver3DConfigNames[Driver3DCount] = { "Auto", "OpenGL", "OpenGL3", "Direct3D", "OpenGLES3" };
const char *s_Driver3DNumbers[Driver3DCount]     = { "0",    "1",      "4",       "2",        "5" };
const char *s_Driver3DTextKeys[Driver3DCount]    = { "uiConfigAuto", "uiConfigOpenGL", "uiConfigOpenGL3", "uiConfigDirect3D", "uiConfigOpenGLES3" };

const char *s_SoundDriverConfigNames[SoundDriverCount] = { "Auto", "OpenAL", "XAudio2", "DirectSound", "FMod" };
// clang-format on

#ifdef NL_OS_WINDOWS

void splitWords(const char *text, std::vector<std::string> &words)
{
	if (text == nullptr)
		return;
	std::string word;
	for (const char *c = text; *c; ++c)
	{
		if (*c == ' ')
		{
			if (!word.empty())
				words.push_back(word);
			word.clear();
		}
		else
		{
			word += *c;
		}
	}
	if (!word.empty())
		words.push_back(word);
}

/// The OpenGL of the system, asked through a context on a window that is never shown
void readOpenGLInfo(std::string &vendor, std::string &renderer, std::string &version, std::vector<std::string> &extensions)
{
	const wchar_t *className = L"RyzomConfigurationOpenGLInfo";
	HINSTANCE instance = GetModuleHandleW(nullptr);

	WNDCLASSW wc;
	memset(&wc, 0, sizeof(wc));
	wc.style = CS_OWNDC;
	wc.lpfnWndProc = DefWindowProcW;
	wc.hInstance = instance;
	wc.lpszClassName = className;
	if (!RegisterClassW(&wc))
	{
		nlwarning("OpenGL information: can't register the window class (%s)", formatErrorMessage(getLastError()).c_str());
		return;
	}

	HWND window = CreateWindowW(className, L"", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, CW_USEDEFAULT, CW_USEDEFAULT, 100, 100, nullptr, nullptr, instance, nullptr);
	HDC dc = window ? GetDC(window) : nullptr;
	HGLRC context = nullptr;
	if (dc)
	{
		int depth = GetDeviceCaps(dc, BITSPIXEL);
		PIXELFORMATDESCRIPTOR pfd;
		memset(&pfd, 0, sizeof(pfd));
		pfd.nSize = sizeof(pfd);
		pfd.nVersion = 1;
		pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
		pfd.iPixelType = PFD_TYPE_RGBA;
		pfd.cColorBits = (BYTE)depth;
		if (depth <= 16)
		{
			pfd.cDepthBits = 16;
		}
		else
		{
			pfd.cDepthBits = 24;
			pfd.cAlphaBits = 8;
		}
		pfd.iLayerType = PFD_MAIN_PLANE;
		int pixelFormat = ChoosePixelFormat(dc, &pfd);
		if (pixelFormat && SetPixelFormat(dc, pixelFormat, &pfd))
			context = wglCreateContext(dc);
	}

	if (context && wglMakeCurrent(dc, context))
	{
		const char *text = (const char *)glGetString(GL_VENDOR);
		if (text) vendor = text;
		text = (const char *)glGetString(GL_RENDERER);
		if (text) renderer = text;
		text = (const char *)glGetString(GL_VERSION);
		if (text) version = text;
		splitWords((const char *)glGetString(GL_EXTENSIONS), extensions);

		typedef const char *(APIENTRY * TGetExtensionsStringARB)(HDC);
		TGetExtensionsStringARB getExtensionsStringARB = (TGetExtensionsStringARB)wglGetProcAddress("wglGetExtensionsStringARB");
		if (getExtensionsStringARB)
			splitWords(getExtensionsStringARB(dc), extensions);

		wglMakeCurrent(nullptr, nullptr);
	}
	else
	{
		nlwarning("OpenGL information: can't create an OpenGL context (%s)", formatErrorMessage(getLastError()).c_str());
	}

	if (context)
		wglDeleteContext(context);
	if (dc)
		ReleaseDC(window, dc);
	if (window)
		DestroyWindow(window);
	UnregisterClassW(className, instance);
}

#endif // NL_OS_WINDOWS

} /* anonymous namespace */

const char *getDriver3DConfigName(TDriver3D driver)
{
	nlassert(driver >= 0 && driver < Driver3DCount);
	return s_Driver3DConfigNames[driver];
}

TDriver3D getDriver3DFromConfig(const std::string &value)
{
	for (sint i = 0; i < Driver3DCount; ++i)
	{
		if (nlstricmp(value, s_Driver3DConfigNames[i]) == 0 || value == s_Driver3DNumbers[i])
			return (TDriver3D)i;
	}
	return Driver3DOther;
}

std::string getDriver3DText(TDriver3D driver)
{
	nlassert(driver >= 0 && driver < Driver3DCount);
	return CI18N::get(s_Driver3DTextKeys[driver]);
}

const char *getSoundDriverConfigName(TSoundDriver driver)
{
	nlassert(driver >= 0 && driver < SoundDriverCount);
	return s_SoundDriverConfigNames[driver];
}

TSoundDriver getSoundDriverFromConfig(const std::string &value)
{
	for (sint i = 0; i < SoundDriverCount; ++i)
	{
		if (nlstricmp(value, s_SoundDriverConfigNames[i]) == 0)
			return (TSoundDriver)i;
	}
	return SoundDriverOther;
}

std::string getSoundDriverText(TSoundDriver driver)
{
	nlassert(driver >= 0 && driver < SoundDriverCount);
	if (driver == SoundDriverAuto)
		return CI18N::get("uiConfigAuto");
	return s_SoundDriverConfigNames[driver];
}

void buildVideoModes(const std::vector<NL3D::GfxMode> &driverModes, std::vector<CVideoMode> &modes)
{
	modes.clear();
	for (size_t i = 0; i < driverModes.size(); ++i)
	{
		const NL3D::GfxMode &driverMode = driverModes[i];
		if (driverMode.Depth != 32 || driverMode.Width < 800 || driverMode.Height < 600)
			continue;
		modes.push_back(CVideoMode(driverMode.Width, driverMode.Height, driverMode.Frequency));
	}
	// the drivers give a mode once per pixel format and scaling
	std::sort(modes.begin(), modes.end());
	modes.erase(std::unique(modes.begin(), modes.end()), modes.end());
	modes.insert(modes.begin(), CVideoMode());
}

std::string getVideoModeText(const CVideoMode &mode)
{
	if (mode.isAuto())
		return CI18N::get("uiConfigAuto");
	std::string text = toString("%ux%u 32 %s", mode.Width, mode.Height, CI18N::get("uiConfigBits").c_str());
	if (mode.Frequency)
		text += toString(" %u %s", mode.Frequency, CI18N::get("uiConfigHz").c_str());
	return text;
}

std::string getVideoDriverVersionText(const std::string &deviceName, uint64 driverVersion)
{
	uint32 version1 = (uint32)(driverVersion >> 48);
	uint32 version2 = (uint32)((driverVersion >> 32) & 0xffff);
	uint32 version3 = (uint32)((driverVersion >> 16) & 0xffff);
	uint32 version4 = (uint32)(driverVersion & 0xffff);

	if (deviceName.find("NVIDIA") != std::string::npos)
	{
		// 9.18.13.2018 and 9.18.13.1422 are the drivers 320.18 and 314.22
		uint32 nvVersionMajor = (version3 % 10) * 100 + (version4 / 100);
		uint32 nvVersionMinor = version4 % 100;
		return toString("%u.%02u", nvVersionMajor, nvVersionMinor);
	}
	return toString("%u.%u.%u.%u", version1, version2, version3, version4);
}

CHardware::CHardware()
{
	for (sint i = 0; i < Driver3DCount; ++i)
		m_Driver3DInstalled[i] = false;
	for (sint i = 0; i < SoundDriverCount; ++i)
		m_SoundDriverInstalled[i] = false;
	m_Driver3DInstalled[Driver3DAuto] = true;
	m_SoundDriverInstalled[SoundDriverAuto] = true;
	m_VideoModes[Driver3DAuto].push_back(CVideoMode());
}

void CHardware::detect()
{
	detectSystemInfo();

	detectDriver3D(Driver3DOpenGL);
	detectDriver3D(Driver3DOpenGL3);
	detectDriver3D(Driver3DDirect3D);
	detectDriver3D(Driver3DOpenGLES3);

	TDriver3D autoDriver = getAutoDriver3D();
	if (autoDriver != Driver3DAuto)
		m_VideoModes[Driver3DAuto] = m_VideoModes[autoDriver];
	else
		nlwarning("No 3D driver of the game is installed beside the configuration tool");

	detectSoundDrivers();

#ifdef NL_OS_WINDOWS
	std::vector<std::string> extensions;
	readOpenGLInfo(m_OpenGLInfo.Vendor, m_OpenGLInfo.Renderer, m_OpenGLInfo.Version, extensions);
	setOpenGLInfo(m_OpenGLInfo.Vendor, m_OpenGLInfo.Renderer, m_OpenGLInfo.Version, extensions);
#endif
}

void CHardware::detectDriver3D(TDriver3D driverId)
{
	const char *name = getDriver3DConfigName(driverId);
	NL3D::IDriver *driver = nullptr;
	try
	{
		// clang-format off
		switch (driverId)
		{
		case Driver3DOpenGL:    driver = NL3D::CDRU::createGlDriver(); break;
		case Driver3DOpenGL3:   driver = NL3D::CDRU::createGl3Driver(); break;
		case Driver3DOpenGLES3: driver = NL3D::CDRU::createGlEs3Driver(); break;
#ifdef NL_OS_WINDOWS
		case Driver3DDirect3D:  driver = NL3D::CDRU::createD3DDriver(); break;
#endif
		default: break;
		}
		// clang-format on
	}
	catch (const Exception &e)
	{
		// a game without this driver
		nlinfo("The 3D driver %s is not installed: %s", name, e.what());
		return;
	}
	if (driver == nullptr)
	{
		nlinfo("The 3D driver %s is not part of this build or of this system", name);
		return;
	}

	m_Driver3DInstalled[driverId] = true;

	try
	{
		// The OpenGL drivers reach their window system in init(), which the Direct3D driver has done by now.
		// Nothing is shown: there is no display before setDisplay().
		if (driverId != Driver3DDirect3D && !driver->init())
			nlwarning("The 3D driver %s does not start, its video modes are not known", name);

		std::vector<NL3D::GfxMode> driverModes;
		driver->getModes(driverModes);
		buildVideoModes(driverModes, m_VideoModes[driverId]);

		if (driverId == Driver3DDirect3D)
		{
			NL3D::IDriver::CAdapter adapter;
			if (driver->getAdapter(0xffffffff, adapter))
			{
				m_Direct3DInfo.Available = true;
				m_Direct3DInfo.Description = adapter.Description;
				m_Direct3DInfo.Driver = adapter.Driver;
				m_Direct3DInfo.DriverVersion = getVideoDriverVersionText(adapter.Description, (uint64)adapter.DriverVersion);
			}
			else
			{
				nlwarning("The 3D driver %s does not tell about its adapter", name);
			}
		}
	}
	catch (const Exception &e)
	{
		nlwarning("The 3D driver %s: %s", name, e.what());
	}
	if (m_VideoModes[driverId].empty())
		m_VideoModes[driverId].push_back(CVideoMode());

	driver->release();
	delete driver;
}

void CHardware::detectSoundDrivers()
{
	// the drivers whose library NeL can load, or that are built in
	std::vector<NLSOUND::ISoundDriver::TDriver> drivers = NLSOUND::ISoundDriver::getAvailableDrivers();
	for (size_t i = 0; i < drivers.size(); ++i)
	{
		// clang-format off
		switch (drivers[i])
		{
		case NLSOUND::ISoundDriver::DriverOpenAl:  m_SoundDriverInstalled[SoundDriverOpenAL] = true; break;
		case NLSOUND::ISoundDriver::DriverXAudio2: m_SoundDriverInstalled[SoundDriverXAudio2] = true; break;
		case NLSOUND::ISoundDriver::DriverDSound:  m_SoundDriverInstalled[SoundDriverDirectSound] = true; break;
		case NLSOUND::ISoundDriver::DriverFMod:    m_SoundDriverInstalled[SoundDriverFMod] = true; break;
		default: break;
		}
		// clang-format on
	}
	if (drivers.empty())
		nlwarning("No sound driver of the game is installed beside the configuration tool");
}

void CHardware::detectSystemInfo()
{
	std::string deviceName;
	uint64 driverVersion = 0;
	if (NLMISC::CSystemInfo::getVideoInfo(deviceName, driverVersion))
	{
		m_SystemInfo.VideoDevice = deviceName;
		m_SystemInfo.VideoDriverVersion = getVideoDriverVersionText(deviceName, driverVersion);
	}
	m_SystemInfo.OS = NLMISC::CSystemInfo::getOS();
	m_SystemInfo.CPU = NLMISC::CSystemInfo::getProc();
	m_SystemInfo.PhysicalMemory = bytesToHumanReadable(NLMISC::CSystemInfo::totalPhysicalMemory());
}

bool CHardware::isDriver3DInstalled(TDriver3D driver) const
{
	return driver >= 0 && driver < Driver3DCount && m_Driver3DInstalled[driver];
}

TDriver3D CHardware::getAutoDriver3D() const
{
	// what the client makes of Auto (init.cpp), among the drivers that are installed
#if INTPTR_MAX == INT64_MAX
	if (m_Driver3DInstalled[Driver3DOpenGL3])
		return Driver3DOpenGL3;
#endif
#ifdef NL_OS_WINDOWS
	if (m_Driver3DInstalled[Driver3DDirect3D])
		return Driver3DDirect3D;
#endif
	if (m_Driver3DInstalled[Driver3DOpenGL])
		return Driver3DOpenGL;
	return Driver3DAuto;
}

const std::vector<CVideoMode> &CHardware::getVideoModes(TDriver3D driver) const
{
	if (driver < 0 || driver >= Driver3DCount || !m_Driver3DInstalled[driver])
		return m_VideoModes[Driver3DAuto];
	return m_VideoModes[driver];
}

sint CHardware::findVideoMode(TDriver3D driver, const CVideoMode &mode) const
{
	const std::vector<CVideoMode> &modes = getVideoModes(driver);
	for (size_t i = 0; i < modes.size(); ++i)
	{
		if (modes[i] == mode)
			return (sint)i;
	}
	return -1;
}

bool CHardware::isSoundDriverInstalled(TSoundDriver driver) const
{
	return driver >= 0 && driver < SoundDriverCount && m_SoundDriverInstalled[driver];
}

bool CHardware::readsOpenGLInfo()
{
#ifdef NL_OS_WINDOWS
	return true;
#else
	return false;
#endif
}

void CHardware::setOpenGLInfo(const std::string &vendor, const std::string &renderer, const std::string &version, const std::vector<std::string> &extensions)
{
	m_OpenGLInfo.Vendor = vendor;
	m_OpenGLInfo.Renderer = renderer;
	m_OpenGLInfo.Version = version;
	m_OpenGLInfo.Extensions = extensions;
	std::sort(m_OpenGLInfo.Extensions.begin(), m_OpenGLInfo.Extensions.end());
	m_OpenGLInfo.Extensions.erase(std::unique(m_OpenGLInfo.Extensions.begin(), m_OpenGLInfo.Extensions.end()), m_OpenGLInfo.Extensions.end());
}

} /* namespace CLIENT_CONFIG */

/* end of file */
