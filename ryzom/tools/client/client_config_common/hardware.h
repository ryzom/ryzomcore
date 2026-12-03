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

#ifndef CLIENT_CONFIG_COMMON_HARDWARE_H
#define CLIENT_CONFIG_COMMON_HARDWARE_H

#include "nel/misc/types_nl.h"

#include <string>
#include <vector>

namespace NL3D {
struct GfxMode;
}

namespace CLIENT_CONFIG {

/// The 3D drivers of the Driver3D variable, in the order the tools show them. The legacy OpenGL ES driver is not
/// one of them: it was never supported.
enum TDriver3D
{
	/// A value of the file that is not in this list, or whose driver is not installed: no driver is selected, and
	/// the value stays in the file until the player selects one
	Driver3DOther = -1,
	Driver3DAuto = 0,
	Driver3DOpenGL,
	Driver3DOpenGL3,
	Driver3DDirect3D,
	Driver3DOpenGLES3,
	Driver3DCount
};

/// The sound drivers of the DriverSound variable, in the order the tools show them
enum TSoundDriver
{
	/// As Driver3DOther
	SoundDriverOther = -1,
	SoundDriverAuto = 0,
	SoundDriverOpenAL,
	SoundDriverXAudio2,
	SoundDriverDirectSound,
	SoundDriverFMod,
	SoundDriverCount
};

/// The value of Driver3D for a driver ("Auto", "OpenGL", "OpenGL3", "Direct3D", "OpenGLES3")
const char *getDriver3DConfigName(TDriver3D driver);
/// The driver of a value of Driver3D, read as the client reads it (a name in any case, or its number);
/// Driver3DOther for anything else
TDriver3D getDriver3DFromConfig(const std::string &value);
/// The label of a driver, in the language that is loaded
std::string getDriver3DText(TDriver3D driver);
/// The text key of that label
const char *getDriver3DTextKey(TDriver3D driver);

/// The value of DriverSound for a driver ("Auto", "OpenAL", "XAudio2", "DirectSound", "FMod")
const char *getSoundDriverConfigName(TSoundDriver driver);
/// The driver of a value of DriverSound, read as the client reads it; SoundDriverOther for anything else
TSoundDriver getSoundDriverFromConfig(const std::string &value);
/// The label of a driver: its name, and for Auto the text of the language that is loaded
std::string getSoundDriverText(TSoundDriver driver);

/// A fullscreen mode, of 32 bits per pixel. Without a width or a height it is the mode the client chooses (the one of
/// the desktop): all zero in the list of modes, and in the default configuration.
struct CVideoMode
{
	CVideoMode()
	    : Width(0)
	    , Height(0)
	    , Frequency(0)
	{
	}
	CVideoMode(uint32 width, uint32 height, uint32 frequency)
	    : Width(width)
	    , Height(height)
	    , Frequency(frequency)
	{
	}

	bool isAuto() const { return Width == 0 || Height == 0; }

	bool operator==(const CVideoMode &other) const
	{
		return Width == other.Width && Height == other.Height && Frequency == other.Frequency;
	}
	bool operator<(const CVideoMode &other) const
	{
		if (Width != other.Width) return Width < other.Width;
		if (Height != other.Height) return Height < other.Height;
		return Frequency < other.Frequency;
	}

	uint32 Width;
	uint32 Height;
	/// In Hz, 0 where the system does not tell
	uint32 Frequency;
};

/// The modes the tools offer among those a driver tells: the mode the client chooses first, then the modes of 32
/// bits per pixel (or of a depth the driver does not tell) and at least 800x600, each once, by width, height and
/// frequency. The program that probes a driver tells them to the tool (driver_probe.h).
void buildVideoModes(const std::vector<NL3D::GfxMode> &driverModes, std::vector<CVideoMode> &modes);

/// The text of a mode in the language that is loaded: "1920x1080 32 bits 60 Hz", and the text of Auto
std::string getVideoModeText(const CVideoMode &mode);

/// The version of a video driver: its four numbers, and for NVIDIA the version NVIDIA gives it
std::string getVideoDriverVersionText(const std::string &deviceName, uint64 driverVersion);

/// A name as the system gives it, which may be padded with spaces (the name of a processor): without spaces at its
/// ends, and with one space where it has several
std::string collapseSpaces(const std::string &text);

/// Adds the directories of the drivers of the game that the client adds itself to those NeL looks in for a library
/// (init.cpp): on macOS the plug-ins of the bundle. For the tool and for the program that probes a driver, before
/// either looks for a driver.
void addDriverLibraryPaths();

/**
 * What the computer has for the game: the NeL drivers that are installed, and the information of the system
 * information page. What a 3D driver does on this computer (its video modes, whether it starts its display, what it
 * chooses) is not looked at here: a tool neither loads nor creates a 3D driver itself, see driver_probe.h.
 *
 * A driver is installed when its library is where NeL loads it from, or when it is linked into the tool
 * (NL3D::CDRU, NLSOUND::ISoundDriver::getInstalledDrivers): the tool loads no driver, neither a 3D driver nor a sound
 * driver. Auto is always there: for the 3D drivers it stands for the driver the client takes for it, which its build
 * decides: OpenGL3 in a 64-bit build with that driver, else Direct3D on Windows, else OpenGL.
 */
class CHardware
{
public:
	struct CSystemInfo
	{
		std::string OS;
		std::string CPU;
		std::string PhysicalMemory;
		std::string VideoDevice;
		std::string VideoDriverVersion;
	};

	CHardware();

	/// Looks at the computer. No driver is loaded.
	void detect();

	bool isDriver3DInstalled(TDriver3D driver) const;
	/// The driver Auto stands for; when that one is not installed, the next one that is; Driver3DAuto when none is
	TDriver3D getAutoDriver3D() const;

	bool isSoundDriverInstalled(TSoundDriver driver) const;

	const CSystemInfo &getSystemInfo() const { return m_SystemInfo; }

private:
	void detectSoundDrivers();
	void detectSystemInfo();

	bool m_Driver3DInstalled[Driver3DCount];
	bool m_SoundDriverInstalled[SoundDriverCount];
	CSystemInfo m_SystemInfo;
};

} /* namespace CLIENT_CONFIG */

#endif /* #ifndef CLIENT_CONFIG_COMMON_HARDWARE_H */

/* end of file */
