// Ryzom - MMORPG Framework <https://wiki.ryzom.dev/>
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

#include <gtest/gtest.h>

#include "client_config_common/hardware.h"

#include "nel/3d/driver.h"

using namespace CLIENT_CONFIG;

namespace /* anonymous */ {

NL3D::GfxMode makeMode(uint16 width, uint16 height, uint8 depth, uint frequency)
{
	NL3D::GfxMode mode;
	mode.Width = width;
	mode.Height = height;
	mode.Depth = depth;
	mode.Frequency = frequency;
	return mode;
}

} /* anonymous namespace */

TEST(Hardware, Driver3DOfTheConfiguration)
{
	// as the client reads Driver3D
	EXPECT_EQ(getDriver3DFromConfig("Auto"), Driver3DAuto);
	EXPECT_EQ(getDriver3DFromConfig("auto"), Driver3DAuto);
	EXPECT_EQ(getDriver3DFromConfig("0"), Driver3DAuto);
	EXPECT_EQ(getDriver3DFromConfig("OpenGL"), Driver3DOpenGL);
	EXPECT_EQ(getDriver3DFromConfig("1"), Driver3DOpenGL);
	EXPECT_EQ(getDriver3DFromConfig("Direct3D"), Driver3DDirect3D);
	EXPECT_EQ(getDriver3DFromConfig("direct3d"), Driver3DDirect3D);
	EXPECT_EQ(getDriver3DFromConfig("2"), Driver3DDirect3D);
	EXPECT_EQ(getDriver3DFromConfig("OpenGL3"), Driver3DOpenGL3);
	EXPECT_EQ(getDriver3DFromConfig("4"), Driver3DOpenGL3);
	EXPECT_EQ(getDriver3DFromConfig("OpenGLES3"), Driver3DOpenGLES3);
	EXPECT_EQ(getDriver3DFromConfig("5"), Driver3DOpenGLES3);

	// the legacy OpenGL ES driver is not offered
	EXPECT_EQ(getDriver3DFromConfig("OpenGLES"), Driver3DOther);
	EXPECT_EQ(getDriver3DFromConfig("3"), Driver3DOther);
	EXPECT_EQ(getDriver3DFromConfig(""), Driver3DOther);
	EXPECT_EQ(getDriver3DFromConfig("Vulkan"), Driver3DOther);

	for (sint i = 0; i < Driver3DCount; ++i)
		EXPECT_EQ(getDriver3DFromConfig(getDriver3DConfigName((TDriver3D)i)), (TDriver3D)i);
}

TEST(Hardware, SoundDriverOfTheConfiguration)
{
	EXPECT_EQ(getSoundDriverFromConfig("Auto"), SoundDriverAuto);
	EXPECT_EQ(getSoundDriverFromConfig("openal"), SoundDriverOpenAL);
	EXPECT_EQ(getSoundDriverFromConfig("XAudio2"), SoundDriverXAudio2);
	EXPECT_EQ(getSoundDriverFromConfig("DirectSound"), SoundDriverDirectSound);
	EXPECT_EQ(getSoundDriverFromConfig("FMod"), SoundDriverFMod);
	EXPECT_EQ(getSoundDriverFromConfig("DSound"), SoundDriverOther);

	for (sint i = 0; i < SoundDriverCount; ++i)
		EXPECT_EQ(getSoundDriverFromConfig(getSoundDriverConfigName((TSoundDriver)i)), (TSoundDriver)i);
}

TEST(Hardware, DriverTexts)
{
	EXPECT_EQ(getDriver3DText(Driver3DAuto), "Auto");
	EXPECT_EQ(getDriver3DText(Driver3DOpenGL3), "OpenGL 3");
	EXPECT_EQ(getDriver3DText(Driver3DOpenGLES3), "OpenGL ES 3");
	EXPECT_EQ(getSoundDriverText(SoundDriverAuto), "Auto");
	EXPECT_EQ(getSoundDriverText(SoundDriverXAudio2), "XAudio2");
}

TEST(Hardware, VideoModes)
{
	std::vector<NL3D::GfxMode> driverModes;
	driverModes.push_back(makeMode(1920, 1080, 32, 60));
	// too small: the height counts as well as the width
	driverModes.push_back(makeMode(640, 480, 32, 60));
	driverModes.push_back(makeMode(800, 480, 32, 60));
	driverModes.push_back(makeMode(1024, 576, 32, 60));
	// 32 bits only
	driverModes.push_back(makeMode(1920, 1080, 16, 60));
	driverModes.push_back(makeMode(1280, 720, 24, 60));
	// in the order of the numbers, not of their text ("1024" before "800")
	driverModes.push_back(makeMode(800, 600, 32, 60));
	driverModes.push_back(makeMode(1024, 768, 32, 75));
	driverModes.push_back(makeMode(1024, 768, 32, 60));
	driverModes.push_back(makeMode(2560, 1440, 32, 360));
	// a mode the driver tells twice
	driverModes.push_back(makeMode(1920, 1080, 32, 60));
	driverModes.push_back(makeMode(1920, 1080, 32, 144));

	std::vector<CVideoMode> modes;
	buildVideoModes(driverModes, modes);

	ASSERT_EQ(modes.size(), 7u);
	EXPECT_TRUE(modes[0].isAuto());
	EXPECT_EQ(modes[0], CVideoMode());
	EXPECT_EQ(modes[1], CVideoMode(800, 600, 60));
	EXPECT_EQ(modes[2], CVideoMode(1024, 768, 60));
	EXPECT_EQ(modes[3], CVideoMode(1024, 768, 75));
	EXPECT_EQ(modes[4], CVideoMode(1920, 1080, 60));
	EXPECT_EQ(modes[5], CVideoMode(1920, 1080, 144));
	// a frequency above 255 Hz
	EXPECT_EQ(modes[6], CVideoMode(2560, 1440, 360));
}

TEST(Hardware, VideoModesOfADriverThatDoesNotTellTheDepth)
{
	// the OpenGL drivers on X11 leave the depth at 0
	std::vector<NL3D::GfxMode> driverModes;
	driverModes.push_back(makeMode(1920, 1080, 0, 60));
	driverModes.push_back(makeMode(1280, 720, 0, 60));
	driverModes.push_back(makeMode(640, 480, 0, 60));

	std::vector<CVideoMode> modes;
	buildVideoModes(driverModes, modes);

	ASSERT_EQ(modes.size(), 3u);
	EXPECT_EQ(modes[1], CVideoMode(1280, 720, 60));
	EXPECT_EQ(modes[2], CVideoMode(1920, 1080, 60));
}

TEST(Hardware, VideoModeText)
{
	EXPECT_EQ(getVideoModeText(CVideoMode()), "Auto");
	// the client chooses the mode itself without a width or a height
	EXPECT_EQ(getVideoModeText(CVideoMode(0, 0, 60)), "Auto");
	EXPECT_EQ(getVideoModeText(CVideoMode(1920, 0, 60)), "Auto");
	EXPECT_EQ(getVideoModeText(CVideoMode(1920, 1080, 60)), "1920x1080 32 bits 60 Hz");
	// a system that does not tell the frequency
	EXPECT_EQ(getVideoModeText(CVideoMode(1920, 1080, 0)), "1920x1080 32 bits");
}

TEST(Hardware, VideoDriverVersion)
{
	// the file version 9.18.13.2018 of NVIDIA is the driver 320.18
	uint64 version = ((uint64)9 << 48) | ((uint64)18 << 32) | ((uint64)13 << 16) | (uint64)2018;
	EXPECT_EQ(getVideoDriverVersionText("NVIDIA GeForce GTX 680", version), "320.18");
	EXPECT_EQ(getVideoDriverVersionText("AMD Radeon(TM) 610M", version), "9.18.13.2018");

	// 32.0.15.7205 is 572.05
	version = ((uint64)32 << 48) | ((uint64)0 << 32) | ((uint64)15 << 16) | (uint64)7205;
	EXPECT_EQ(getVideoDriverVersionText("NVIDIA GeForce RTX 4070", version), "572.05");
}

TEST(Hardware, WithoutDrivers)
{
	// before detect(): Auto alone, with the one mode of Auto
	CHardware hardware;
	EXPECT_TRUE(hardware.isDriver3DInstalled(Driver3DAuto));
	EXPECT_FALSE(hardware.isDriver3DInstalled(Driver3DOpenGL));
	EXPECT_FALSE(hardware.isDriver3DInstalled(Driver3DOther));
	EXPECT_EQ(hardware.getAutoDriver3D(), Driver3DAuto);
	ASSERT_EQ(hardware.getVideoModes(Driver3DAuto).size(), 1u);
	EXPECT_EQ(hardware.getVideoModes(Driver3DOther).size(), 1u);
	EXPECT_EQ(hardware.findVideoMode(Driver3DAuto, CVideoMode()), 0);
	EXPECT_EQ(hardware.findVideoMode(Driver3DAuto, CVideoMode(1024, 768, 60)), -1);
	EXPECT_TRUE(hardware.isSoundDriverInstalled(SoundDriverAuto));
	EXPECT_FALSE(hardware.isSoundDriverInstalled(SoundDriverOther));
}

TEST(Hardware, OpenGLExtensionsAreSorted)
{
	CHardware hardware;
	std::vector<std::string> extensions;
	extensions.push_back("WGL_ARB_extensions_string");
	extensions.push_back("GL_EXT_texture");
	extensions.push_back("GL_ARB_multitexture");
	extensions.push_back("GL_EXT_texture");
	hardware.setOpenGLInfo("vendor", "renderer", "4.6", extensions);

	const CHardware::COpenGLInfo &info = hardware.getOpenGLInfo();
	EXPECT_EQ(info.Vendor, "vendor");
	ASSERT_EQ(info.Extensions.size(), 3u);
	EXPECT_EQ(info.Extensions[0], "GL_ARB_multitexture");
	EXPECT_EQ(info.Extensions[1], "GL_EXT_texture");
	EXPECT_EQ(info.Extensions[2], "WGL_ARB_extensions_string");
}

/* end of file */
