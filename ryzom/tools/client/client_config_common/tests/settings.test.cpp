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

#include "test_files.h"

#include "client_config_common/cfg_file.h"
#include "client_config_common/settings.h"

#include <algorithm>

using namespace CLIENT_CONFIG;

// The hardware of these tests is the one before CHardware::detect(): no driver but Auto. The drivers of a computer
// are not something a test can rest on.

TEST(Settings, ReadTheDefaults)
{
	CCfgFile config;
	loadTestConfig(config, "settings_defaults", "");
	CHardware hardware;
	CSettings settings;
	readSettings(config, hardware, settings);

	EXPECT_EQ(settings.LanguageCode, "en");
	EXPECT_TRUE(settings.SaveConfig);
	EXPECT_FALSE(settings.LowPriority);

	EXPECT_EQ(settings.Driver3D, Driver3DAuto);
	EXPECT_TRUE(settings.FullScreen);
	EXPECT_TRUE(settings.VideoMode.isAuto());
	EXPECT_EQ(settings.Width, 0);
	EXPECT_EQ(settings.Height, 0);

	// the default values are the presets of the normal level
	EXPECT_EQ(settings.Quality[DetailLandscape], 2);
	EXPECT_EQ(settings.Quality[DetailCharacters], 2);
	EXPECT_EQ(settings.Quality[DetailFX], 2);
	EXPECT_EQ(settings.TextureQuality, 2);
	EXPECT_EQ(settings.MaxTextureQuality, 2);

	EXPECT_FALSE(settings.DisableTextureCompression);
	EXPECT_FALSE(settings.DisableVertexProgram);
	EXPECT_FALSE(settings.DisableVertexAGP);
	EXPECT_FALSE(settings.DisableTextureShader);

	EXPECT_EQ(settings.SoundDriver, SoundDriverAuto);
	EXPECT_TRUE(settings.SoundOn);
	EXPECT_FALSE(settings.UseEax);
	EXPECT_TRUE(settings.ForceSoftwareBuffer);
	EXPECT_EQ(settings.TrackRange.MaxPosition, 7);
	EXPECT_EQ(settings.TrackPosition, 7);
	EXPECT_EQ(settings.TrackRange.getTracks(0), 4);
	EXPECT_EQ(settings.TrackRange.getTracks(7), 32);
	EXPECT_EQ(settings.TrackRange.getTracksText(7), "32 Tracks");

	EXPECT_TRUE(config.takeMissingVariables().empty());
}

TEST(Settings, WritingWhatWasReadChangesNothing)
{
	CCfgFile config;
	loadTestConfig(config, "settings_untouched", "");
	CHardware hardware;
	CSettings settings;
	readSettings(config, hardware, settings);
	writeSettings(settings, config);

	std::string error;
	ASSERT_TRUE(config.save(error)) << error;
	// the file refers to the default file, and has no value of its own
	std::string content = readTestFile(config.getFileName());
	EXPECT_NE(content.find("RootConfigFilename"), std::string::npos);
	EXPECT_EQ(content.find('\n'), content.rfind('\n')) << content;
}

TEST(Settings, General)
{
	CCfgFile config;
	loadTestConfig(config, "settings_general", "ProcessPriority = 2;\n");
	CHardware hardware;
	CSettings settings;
	readSettings(config, hardware, settings);
	EXPECT_FALSE(settings.LowPriority);

	// a priority the tools do not offer stays
	settings.LanguageCode = "ja";
	settings.SaveConfig = false;
	writeSettings(settings, config);
	EXPECT_EQ(config.getString("LanguageCode"), "ja");
	EXPECT_EQ(config.getInt("SaveConfig"), 0);
	EXPECT_EQ(config.getInt("ProcessPriority"), 2);

	settings.LowPriority = true;
	writeSettings(settings, config);
	EXPECT_EQ(config.getInt("ProcessPriority"), -1);

	settings.LowPriority = false;
	writeSettings(settings, config);
	EXPECT_EQ(config.getInt("ProcessPriority"), 0);
}

TEST(Settings, Window)
{
	CCfgFile config;
	loadTestConfig(config, "settings_window", "Depth = 16;\n");
	CHardware hardware;
	CSettings settings;
	readSettings(config, hardware, settings);

	// on a screen at the left of the main one
	settings.FullScreen = false;
	settings.Width = 1280;
	settings.Height = 720;
	settings.PositionX = -1600;
	settings.PositionY = -20;
	writeSettings(settings, config);

	CCfgFile reloaded;
	reloadTestConfig(config, reloaded);
	EXPECT_EQ(reloaded.getInt("FullScreen"), 0);
	EXPECT_EQ(reloaded.getInt("Width"), 1280);
	EXPECT_EQ(reloaded.getInt("Height"), 720);
	EXPECT_EQ(reloaded.getInt("PositionX"), -1600);
	EXPECT_EQ(reloaded.getInt("PositionY"), -20);
	EXPECT_EQ(reloaded.getInt("Depth"), 32);

	CSettings again;
	readSettings(reloaded, hardware, again);
	EXPECT_FALSE(again.FullScreen);
	EXPECT_EQ(again.Width, 1280);
	EXPECT_EQ(again.PositionX, -1600);
	// the size of the window is the mode a change to full screen starts from
	EXPECT_EQ(again.VideoMode, CVideoMode(1280, 720, 0));
}

TEST(Settings, FullScreenMode)
{
	CCfgFile config;
	loadTestConfig(config, "settings_fullscreen", "FullScreen = 0;\nWidth = 1280;\nHeight = 720;\nFrequency = 60;\n");
	CHardware hardware;
	CSettings settings;
	readSettings(config, hardware, settings);
	EXPECT_FALSE(settings.FullScreen);

	// the mode the client chooses, the first one of every driver
	settings.FullScreen = true;
	EXPECT_EQ(settings.VideoMode, CVideoMode(1280, 720, 60));
	settings.VideoMode = CVideoMode();
	writeSettings(settings, config);
	EXPECT_EQ(config.getInt("FullScreen"), 1);
	EXPECT_EQ(config.getInt("Width"), 0);
	EXPECT_EQ(config.getInt("Height"), 0);
	EXPECT_EQ(config.getInt("Frequency"), 0);
	EXPECT_EQ(config.getInt("Depth"), 32);
}

TEST(Settings, NoWidthOrNoHeightIsTheModeTheClientChooses)
{
	// as the client reads it (init.cpp), whatever the other values are
	CHardware hardware;
	CSettings settings;

	CCfgFile frequency;
	loadTestConfig(frequency, "settings_auto_frequency", "FullScreen = 1;\nFrequency = 60;\n");
	readSettings(frequency, hardware, settings);
	EXPECT_EQ(settings.VideoMode, CVideoMode());

	CCfgFile width;
	loadTestConfig(width, "settings_auto_width", "FullScreen = 1;\nWidth = 1920;\nFrequency = 60;\n");
	readSettings(width, hardware, settings);
	EXPECT_EQ(settings.VideoMode, CVideoMode());

	CCfgFile height;
	loadTestConfig(height, "settings_auto_height", "FullScreen = 1;\nHeight = 1080;\n");
	readSettings(height, hardware, settings);
	EXPECT_EQ(settings.VideoMode, CVideoMode());
}

TEST(Settings, AModeTheDriverDoesNotHaveStays)
{
	CCfgFile config;
	loadTestConfig(config, "settings_other_mode", "FullScreen = 1;\nWidth = 1234;\nHeight = 567;\nFrequency = 89;\n");
	CHardware hardware;
	CSettings settings;
	readSettings(config, hardware, settings);
	EXPECT_TRUE(settings.FullScreen);
	// whatever the driver lists, and whenever its list comes: the mode is the one of the file
	EXPECT_EQ(settings.VideoMode, CVideoMode(1234, 567, 89));

	settings.SaveConfig = false;
	writeSettings(settings, config);
	EXPECT_EQ(config.getInt("Width"), 1234);
	EXPECT_EQ(config.getInt("Height"), 567);
	EXPECT_EQ(config.getInt("Frequency"), 89);

	// until the player selects another one
	settings.VideoMode = CVideoMode(1920, 1080, 60);
	writeSettings(settings, config);
	EXPECT_EQ(config.getInt("Width"), 1920);
	EXPECT_EQ(config.getInt("Height"), 1080);
	EXPECT_EQ(config.getInt("Frequency"), 60);
}

TEST(Settings, ADriverThatIsNotInstalledStays)
{
	CCfgFile config;
	loadTestConfig(config, "settings_other_driver", "Driver3D = \"OpenGL\";\nDriverSound = \"FMod\";\n");
	CHardware hardware;
	CSettings settings;
	readSettings(config, hardware, settings);
	EXPECT_EQ(settings.Driver3D, Driver3DOther);
	EXPECT_EQ(settings.SoundDriver, SoundDriverOther);

	settings.SaveConfig = false;
	writeSettings(settings, config);
	EXPECT_EQ(config.getString("Driver3D"), "OpenGL");
	EXPECT_EQ(config.getString("DriverSound"), "FMod");

	// until one is selected
	settings.Driver3D = Driver3DAuto;
	settings.SoundDriver = SoundDriverAuto;
	writeSettings(settings, config);
	EXPECT_EQ(config.getString("Driver3D"), "Auto");
	EXPECT_EQ(config.getString("DriverSound"), "Auto");
}

TEST(Settings, Textures)
{
	CCfgFile config;
	loadTestConfig(config, "settings_textures", "DivideTextureSizeBy2 = 1;\n");
	CHardware hardware;
	CSettings settings;
	readSettings(config, hardware, settings);
	// low wins over high definition
	EXPECT_EQ(settings.TextureQuality, 0);

	// both variables are written at every level
	settings.TextureQuality = 2;
	writeSettings(settings, config);
	EXPECT_EQ(config.getInt("DivideTextureSizeBy2"), 0);
	EXPECT_EQ(config.getInt("HDEntityTexture"), 1);

	settings.TextureQuality = 1;
	writeSettings(settings, config);
	EXPECT_EQ(config.getInt("DivideTextureSizeBy2"), 0);
	EXPECT_EQ(config.getInt("HDEntityTexture"), 0);

	settings.TextureQuality = 0;
	writeSettings(settings, config);
	EXPECT_EQ(config.getInt("DivideTextureSizeBy2"), 1);
	EXPECT_EQ(config.getInt("HDEntityTexture"), 0);

	CCfgFile reloaded;
	reloadTestConfig(config, reloaded);
	CSettings again;
	readSettings(reloaded, hardware, again);
	EXPECT_EQ(again.TextureQuality, 0);
}

TEST(Settings, TexturesWithoutHighDefinition)
{
	CCfgFile config;
	loadTestConfig(config, "settings_textures_hd", "HDTextureInstalled = 0;\n");
	CHardware hardware;
	CSettings settings;
	readSettings(config, hardware, settings);
	EXPECT_EQ(settings.MaxTextureQuality, 1);
	EXPECT_EQ(settings.TextureQuality, 1);
}

TEST(Settings, Advanced)
{
	CCfgFile config;
	loadTestConfig(config, "settings_advanced", "");
	CHardware hardware;
	CSettings settings;
	readSettings(config, hardware, settings);

	// "Disable texture compression" is ForceDXTC off
	settings.DisableTextureCompression = true;
	settings.DisableVertexProgram = true;
	settings.DisableVertexAGP = true;
	settings.DisableTextureShader = true;
	writeSettings(settings, config);
	EXPECT_EQ(config.getInt("ForceDXTC"), 0);
	EXPECT_EQ(config.getInt("DisableVtxProgram"), 1);
	EXPECT_EQ(config.getInt("DisableVtxAGP"), 1);
	EXPECT_EQ(config.getInt("DisableTextureShdr"), 1);

	CSettings again;
	readSettings(config, hardware, again);
	EXPECT_TRUE(again.DisableTextureCompression);

	again.DisableTextureCompression = false;
	again.DisableVertexProgram = false;
	writeSettings(again, config);
	EXPECT_EQ(config.getInt("ForceDXTC"), 1);
	EXPECT_EQ(config.getInt("DisableVtxProgram"), 0);
}

TEST(Settings, SoundIsTurnedOffToo)
{
	CCfgFile config;
	loadTestConfig(config, "settings_sound", "UseEax = 1;\n");
	CHardware hardware;
	CSettings settings;
	readSettings(config, hardware, settings);
	EXPECT_TRUE(settings.SoundOn);
	EXPECT_TRUE(settings.UseEax);
	EXPECT_TRUE(settings.ForceSoftwareBuffer);

	settings.SoundOn = false;
	settings.UseEax = false;
	settings.ForceSoftwareBuffer = false;
	writeSettings(settings, config);

	CCfgFile reloaded;
	reloadTestConfig(config, reloaded);
	EXPECT_EQ(reloaded.getInt("SoundOn"), 0);
	EXPECT_EQ(reloaded.getInt("UseEax"), 0);
	EXPECT_EQ(reloaded.getInt("SoundForceSoftwareBuffer"), 0);
}

TEST(Settings, SoundTracks)
{
	// a number of tracks between two places of the slider
	CCfgFile config;
	loadTestConfig(config, "settings_tracks", "MaxTrack = 30;\n");
	CHardware hardware;
	CSettings settings;
	readSettings(config, hardware, settings);
	EXPECT_EQ(settings.TrackPosition, 7);

	// stays until the slider is moved
	writeSettings(settings, config);
	EXPECT_EQ(config.getInt("MaxTrack"), 30);

	settings.TrackPosition = 0;
	writeSettings(settings, config);
	EXPECT_EQ(config.getInt("MaxTrack"), 4);

	settings.TrackPosition = 3;
	writeSettings(settings, config);
	EXPECT_EQ(config.getInt("MaxTrack"), 16);

	// outside the range
	CCfgFile low;
	loadTestConfig(low, "settings_tracks_low", "MaxTrack = 1;\n");
	readSettings(low, hardware, settings);
	EXPECT_EQ(settings.TrackPosition, 0);
	CCfgFile high;
	loadTestConfig(high, "settings_tracks_high", "MaxTrack = 256;\n");
	readSettings(high, hardware, settings);
	EXPECT_EQ(settings.TrackPosition, 7);
}

TEST(Settings, DetailLevelsAreReadFromTheLowestVariable)
{
	CCfgFile config;
	loadTestConfig(config, "settings_levels",
	    // every landscape variable high but one
	    "LandscapeTileNear = 80.0;\nLandscapeThreshold = 2000.0;\nVision = 400.0;\nMicroVegetDensity = 100.0;\n"
	    "FxNbMaxPoly = 2000;\n"
	    // above the highest preset
	    "SkinNbMaxPoly = 500000;\nNbMaxSkeletonNotCLod = 125;\nCharacterFarClip = 500.0;\n");
	CHardware hardware;
	CSettings settings;
	readSettings(config, hardware, settings);
	EXPECT_EQ(settings.Quality[DetailLandscape], 1);
	EXPECT_EQ(settings.Quality[DetailFX], 0);
	EXPECT_EQ(settings.Quality[DetailCharacters], 3);
}

TEST(Settings, ADetailLevelIsWrittenWhenItsSliderMoved)
{
	// values set one by one in the game: between two presets
	CCfgFile config;
	loadTestConfig(config, "settings_presets", "Vision = 650.0;\nFxNbMaxPoly = 15000;\n");
	CHardware hardware;
	CSettings settings;
	readSettings(config, hardware, settings);
	sint landscape = settings.Quality[DetailLandscape];
	sint fx = settings.Quality[DetailFX];

	// another setting changes: they stay
	settings.SaveConfig = false;
	writeSettings(settings, config);
	EXPECT_FLOAT_EQ(config.getFloat("Vision"), 650.0f);
	EXPECT_EQ(config.getInt("FxNbMaxPoly"), 15000);
	EXPECT_EQ(landscape, settings.Quality[DetailLandscape]);
	EXPECT_EQ(fx, settings.Quality[DetailFX]);

	// the landscape slider goes to low: every variable of the landscape, and no other
	settings.Quality[DetailLandscape] = 0;
	writeSettings(settings, config);
	EXPECT_FLOAT_EQ(config.getFloat("LandscapeTileNear"), 20.0f);
	EXPECT_FLOAT_EQ(config.getFloat("LandscapeThreshold"), 100.0f);
	EXPECT_FLOAT_EQ(config.getFloat("Vision"), 200.0f);
	EXPECT_EQ(config.getInt("MicroVeget"), 0);
	EXPECT_FLOAT_EQ(config.getFloat("MicroVegetDensity"), 10.0f);
	EXPECT_EQ(config.getInt("FxNbMaxPoly"), 15000);
	EXPECT_EQ(config.getInt("SkinNbMaxPoly"), 100000);

	// the effects to high
	settings.Quality[DetailFX] = 3;
	writeSettings(settings, config);
	EXPECT_EQ(config.getInt("FxNbMaxPoly"), 32000);
	EXPECT_FLOAT_EQ(config.getFloat("CloudQuality"), 320.0f);
	EXPECT_EQ(config.getInt("CloudUpdate"), 3);
	EXPECT_EQ(config.getInt("Bloom"), 1);
	EXPECT_EQ(config.getInt("MaxWaterReflections"), 6);

	// the characters to medium
	settings.Quality[DetailCharacters] = 1;
	writeSettings(settings, config);
	EXPECT_EQ(config.getInt("SkinNbMaxPoly"), 70000);
	EXPECT_EQ(config.getInt("NbMaxSkeletonNotCLod"), 30);
	EXPECT_FLOAT_EQ(config.getFloat("CharacterFarClip"), 100.0f);

	CCfgFile reloaded;
	reloadTestConfig(config, reloaded);
	CSettings again;
	readSettings(reloaded, hardware, again);
	EXPECT_EQ(again.Quality[DetailLandscape], 0);
	EXPECT_EQ(again.Quality[DetailFX], 3);
	EXPECT_EQ(again.Quality[DetailCharacters], 1);
	EXPECT_TRUE(reloaded.takeMissingVariables().empty());
}

TEST(Settings, MissingVariablesAreTold)
{
	std::string directory = makeTestDirectory("settings_missing");
	writeTestFile(directory + "client_default.cfg", "SaveConfig = 1;\n");
	writeTestFile(directory + "client.cfg", "RootConfigFilename = \"" + directory + "client_default.cfg\";\n");
	CCfgFile config;
	std::string error;
	ASSERT_TRUE(config.load(directory + "client.cfg", error)) << error;

	CHardware hardware;
	CSettings settings;
	readSettings(config, hardware, settings);
	std::vector<std::string> missing = config.takeMissingVariables();
	EXPECT_GT(missing.size(), 20u);
	EXPECT_EQ(std::count(missing.begin(), missing.end(), "SaveConfig"), 0);
	EXPECT_EQ(std::count(missing.begin(), missing.end(), "Driver3D"), 1);
	EXPECT_EQ(std::count(missing.begin(), missing.end(), "MaxTrack_step"), 1);
}

/* end of file */
