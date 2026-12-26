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

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include <algorithm>

#ifdef NL_OS_MAC
#include "nel/misc/dynloadlib.h"
#include "nel/misc/path.h"
#include <climits>
#include <mach-o/dyld.h>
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

const char *getDriver3DTextKey(TDriver3D driver)
{
	nlassert(driver >= 0 && driver < Driver3DCount);
	return s_Driver3DTextKeys[driver];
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
		// a driver that does not tell the depth of its modes (the OpenGL drivers on X11) leaves it at 0: those are
		// the modes of the screen as it is, taken as modes of 32 bits
		if (driverMode.Depth != 32 && driverMode.Depth != 0)
			continue;
		if (driverMode.Width < 800 || driverMode.Height < 600)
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

std::string collapseSpaces(const std::string &text)
{
	std::string collapsed;
	for (size_t i = 0; i < text.size(); ++i)
	{
		if (text[i] == ' ' && (collapsed.empty() || collapsed[collapsed.size() - 1] == ' '))
			continue;
		collapsed += text[i];
	}
	if (!collapsed.empty() && collapsed[collapsed.size() - 1] == ' ')
		collapsed.resize(collapsed.size() - 1);
	return collapsed;
}

void addDriverLibraryPaths()
{
#ifdef NL_OS_MAC
	// the program is in Contents/MacOS of the bundle, the drivers in Contents/PlugIns/nel
	char program[PATH_MAX];
	uint32_t size = sizeof(program);
	if (_NSGetExecutablePath(program, &size) == 0)
	{
		std::string plugins = CPath::makePathAbsolute("../PlugIns/nel", CFile::getPath(program), true);
		if (CFile::isExists(plugins))
			CLibrary::addLibPath(plugins);
	}
#endif
}

CHardware::CHardware()
{
	for (sint i = 0; i < Driver3DCount; ++i)
		m_Driver3DInstalled[i] = false;
	for (sint i = 0; i < SoundDriverCount; ++i)
		m_SoundDriverInstalled[i] = false;
	m_Driver3DInstalled[Driver3DAuto] = true;
	m_SoundDriverInstalled[SoundDriverAuto] = true;
}

void CHardware::detect()
{
	detectSystemInfo();
	addDriverLibraryPaths();

	// The 3D drivers whose library is there, or that are linked in. None is loaded: a 3D driver runs only in the
	// programs that probe it (driver_probe.h), so that nothing of a driver can end the tool.
	m_Driver3DInstalled[Driver3DOpenGL] = NL3D::CDRU::isGlDriverInstalled();
	m_Driver3DInstalled[Driver3DOpenGL3] = NL3D::CDRU::isGl3DriverInstalled();
	m_Driver3DInstalled[Driver3DOpenGLES3] = NL3D::CDRU::isGlEs3DriverInstalled();
#ifdef NL_OS_WINDOWS
	m_Driver3DInstalled[Driver3DDirect3D] = NL3D::CDRU::isD3DDriverInstalled();
#endif
	for (sint i = Driver3DAuto + 1; i < Driver3DCount; ++i)
	{
		if (!m_Driver3DInstalled[i])
			nlinfo("The 3D driver %s is not installed, or not part of this build", getDriver3DConfigName((TDriver3D)i));
	}
	if (getAutoDriver3D() == Driver3DAuto)
		nlwarning("No 3D driver of the game is installed beside the configuration tool");

	detectSoundDrivers();
}

void CHardware::detectSoundDrivers()
{
	// The drivers whose library is there, or that are built in. None is loaded: as with the 3D drivers, nothing of
	// a driver runs in the tool.
	std::vector<NLSOUND::ISoundDriver::TDriver> drivers = NLSOUND::ISoundDriver::getInstalledDrivers();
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
	// (the system pads the name of the processor with spaces)
	m_SystemInfo.CPU = collapseSpaces(NLMISC::CSystemInfo::getProc());
	m_SystemInfo.PhysicalMemory = bytesToHumanReadable(NLMISC::CSystemInfo::totalPhysicalMemory());
}

bool CHardware::isDriver3DInstalled(TDriver3D driver) const
{
	return driver >= 0 && driver < Driver3DCount && m_Driver3DInstalled[driver];
}

TDriver3D CHardware::getAutoDriver3D() const
{
	// What the client makes of Auto is decided when it is built (init.cpp): OpenGL3 in a 64-bit build that has it
	// (not on macOS, where it stays a driver to choose by name), else Direct3D on Windows in a build that has it, else
	// OpenGL. The tools are built with the client, from the same options.
	TDriver3D driver = Driver3DOpenGL;
#if defined(NL_OS_WINDOWS) && defined(NL_DIRECT3D_AVAILABLE)
	driver = Driver3DDirect3D;
#endif
#if defined(NL_OPENGL3_AVAILABLE) && !defined(NL_OS_MAC)
	if (sizeof(void *) == 8)
		driver = Driver3DOpenGL3;
#endif
	if (m_Driver3DInstalled[driver])
		return driver;

	// That driver is not beside the tool, so the client would not start with Auto. The tools then show for Auto
	// what the next driver of that order that is installed has, so that they still have modes to show.
	static const TDriver3D s_Order[] = { Driver3DOpenGL3, Driver3DDirect3D, Driver3DOpenGL, Driver3DOpenGLES3 };
	for (size_t i = 0; i < sizeof(s_Order) / sizeof(s_Order[0]); ++i)
	{
		if (m_Driver3DInstalled[s_Order[i]])
			return s_Order[i];
	}
	return Driver3DAuto;
}

bool CHardware::isSoundDriverInstalled(TSoundDriver driver) const
{
	return driver >= 0 && driver < SoundDriverCount && m_SoundDriverInstalled[driver];
}

} /* namespace CLIENT_CONFIG */

/* end of file */
