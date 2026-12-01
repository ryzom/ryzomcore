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

#include "settings.h"

#include "cfg_file.h"

#include "nel/misc/common.h"
#include "nel/misc/debug.h"
#include "nel/misc/i18n.h"

#include <algorithm>

using namespace NLMISC;

namespace CLIENT_CONFIG {

namespace {

struct CPresetVariable
{
	TDetailGroup Group;
	const char *Name;
	/// A real number in the configuration, else an integer
	bool Real;
	/// The level of the slider is read back from this variable (the lowest of the group counts)
	bool ReadBack;
};

/// The variables the detail sliders set, each from its presets: those the options of the game set with the presets of
/// the same groups (game_config.xml)
// clang-format off
const CPresetVariable s_PresetVariables[] = {
	{ DetailLandscape,  "LandscapeTileNear",    true,  true },
	{ DetailLandscape,  "LandscapeThreshold",   true,  true },
	{ DetailLandscape,  "Vision",               true,  true },
	{ DetailLandscape,  "MicroVeget",           false, false },
	{ DetailLandscape,  "MicroVegetDensity",    true,  true },

	{ DetailCharacters, "SkinNbMaxPoly",        false, true },
	{ DetailCharacters, "NbMaxSkeletonNotCLod", false, true },
	{ DetailCharacters, "CharacterFarClip",     true,  true },
	{ DetailCharacters, "GPUSkinning",          false, false },

	{ DetailFX,         "FxNbMaxPoly",          false, true },
	{ DetailFX,         "Cloud",                false, false },
	{ DetailFX,         "CloudQuality",         true,  false },
	{ DetailFX,         "CloudUpdate",          false, false },
	{ DetailFX,         "Shadows",              false, false },
	{ DetailFX,         "FXAA",                 false, false },
	{ DetailFX,         "Bloom",                false, false },
	{ DetailFX,         "SquareBloom",          false, false },
	{ DetailFX,         "DensityBloom",         true,  false },
	{ DetailFX,         "MaxWaterReflections",  false, false },
};
// clang-format on

const size_t s_PresetVariableCount = sizeof(s_PresetVariables) / sizeof(s_PresetVariables[0]);

std::string getPresetName(const char *name, sint quality)
{
	return toString("%s_ps%d", name, quality);
}

/// The level whose preset a value reaches: the algorithm of the original tool, on the presets of the configuration
sint getVariableQuality(CCfgFile &config, const char *name)
{
	float value = config.getFloat(name);
	float presets[QualityCount];
	for (sint i = 0; i < QualityCount; ++i)
		presets[i] = config.getFloat(getPresetName(name, i).c_str());

	sint quality = 0;
	if (presets[0] < presets[QualityCount - 1])
	{
		// ascending order
		while (quality < QualityCount && presets[quality] < value)
			++quality;
	}
	else
	{
		// descending order
		while (quality < QualityCount && presets[quality] > value)
			++quality;
	}
	return std::min(quality, QualityCount - 1);
}

sint readQuality(CCfgFile &config, TDetailGroup group)
{
	sint quality = QualityCount - 1;
	for (size_t i = 0; i < s_PresetVariableCount; ++i)
	{
		const CPresetVariable &variable = s_PresetVariables[i];
		if (variable.Group == group && variable.ReadBack)
			quality = std::min(quality, getVariableQuality(config, variable.Name));
	}
	return quality;
}

void writeQuality(CCfgFile &config, TDetailGroup group, sint quality)
{
	for (size_t i = 0; i < s_PresetVariableCount; ++i)
	{
		const CPresetVariable &variable = s_PresetVariables[i];
		if (variable.Group != group)
			continue;
		std::string presetName = getPresetName(variable.Name, quality);
		if (variable.Real)
			config.setFloat(variable.Name, config.getFloat(presetName.c_str()));
		else
			config.setInt(variable.Name, config.getInt(presetName.c_str()));
	}
}

/// The range of the sound track slider, from the default configuration as in the options of the game
void readTrackRange(CCfgFile &config, CTrackRange &range)
{
	sint32 trackMin = config.getInt("MaxTrack_min");
	sint32 trackMax = config.getInt("MaxTrack_max");
	sint32 trackStep = config.getInt("MaxTrack_step");
	if (trackStep <= 0 || trackMax < trackMin)
	{
		// logged, and the slider has the one place of the minimum
		nlwarning("The range of MaxTrack in '%s' is not one: MaxTrack_min = %d, MaxTrack_max = %d, MaxTrack_step = %d", config.getDefaultFileName().c_str(), trackMin, trackMax, trackStep);
		trackStep = 1;
		trackMax = trackMin;
	}
	range.Min = trackMin;
	range.Step = trackStep;
	range.MaxPosition = (trackMax - trackMin) / trackStep;
}

/// The place of the slider nearest to a number of tracks
sint getTrackPosition(const CTrackRange &range, sint32 tracks)
{
	sint position = (tracks - range.Min + range.Step / 2) / range.Step;
	return std::max((sint)0, std::min(position, range.MaxPosition));
}

} /* anonymous namespace */

const char *getQualityTextKey(sint quality)
{
	static const char *s_Keys[QualityCount] = { "uiConfigPoor", "uiConfigMedium", "uiConfigNormal", "uiConfigSuper" };
	nlassert(quality >= 0 && quality < QualityCount);
	return s_Keys[quality];
}

const char *getTextureQualityTextKey(sint quality)
{
	static const char *s_Keys[TextureQualityCount] = { "uiConfigTexturePoor", "uiConfigTextureNormal", "uiConfigTextureSuper" };
	nlassert(quality >= 0 && quality < TextureQualityCount);
	return s_Keys[quality];
}

CSettings::CSettings()
    : SaveConfig(false)
    , LowPriority(false)
    , Driver3D(Driver3DAuto)
    , FullScreen(true)
    , VideoMode(0)
    , Width(0)
    , Height(0)
    , PositionX(0)
    , PositionY(0)
    , TextureQuality(1)
    , MaxTextureQuality(1)
    , DisableTextureCompression(false)
    , DisableVertexProgram(false)
    , DisableVertexAGP(false)
    , DisableTextureShader(false)
    , SoundDriver(SoundDriverAuto)
    , SoundOn(true)
    , UseEax(false)
    , ForceSoftwareBuffer(false)
    , TrackPosition(0)
{
	for (sint i = 0; i < DetailGroupCount; ++i)
		Quality[i] = 0;
}

std::string CTrackRange::getTracksText(sint position) const
{
	return toString("%d %s", getTracks(position), CI18N::get("uiConfigTracks").c_str());
}

void readSettings(CCfgFile &config, const CHardware &hardware, CSettings &settings)
{
	// *** General

	settings.LanguageCode = config.getString("LanguageCode");
	settings.SaveConfig = config.getInt("SaveConfig") != 0;
	settings.LowPriority = config.getInt("ProcessPriority") == -1;

	// *** Display

	std::string driver3D = config.getString("Driver3D");
	settings.Driver3D = getDriver3DFromConfig(driver3D);
	if (!hardware.isDriver3DInstalled(settings.Driver3D))
	{
		nlwarning("Driver3D is '%s' in '%s', which is not a 3D driver that is installed: it stays until another one is selected", driver3D.c_str(), config.getFileName().c_str());
		settings.Driver3D = Driver3DOther;
	}
	settings.FullScreen = config.getInt("FullScreen") != 0;
	settings.Width = config.getInt("Width");
	settings.Height = config.getInt("Height");
	settings.PositionX = config.getInt("PositionX");
	settings.PositionY = config.getInt("PositionY");
	// without a width or a height, the client chooses the mode itself (init.cpp), whatever the frequency says
	if (settings.Width == 0 || settings.Height == 0)
		settings.VideoMode = 0;
	else
		settings.VideoMode = hardware.findVideoMode(settings.Driver3D, CVideoMode(settings.Width, settings.Height, config.getInt("Frequency")));

	// *** Display details

	for (sint i = 0; i < DetailGroupCount; ++i)
		settings.Quality[i] = readQuality(config, (TDetailGroup)i);

	// With HDEntityTexture and DivideTextureSizeBy2 both set in the file, the textures are low
	bool hdTextureInstalled = config.getInt("HDTextureInstalled") != 0;
	settings.MaxTextureQuality = hdTextureInstalled ? 2 : 1;
	if (config.getInt("DivideTextureSizeBy2"))
		settings.TextureQuality = 0;
	else if (config.getInt("HDEntityTexture") && hdTextureInstalled)
		settings.TextureQuality = 2;
	else
		settings.TextureQuality = 1;

	// *** Display advanced

	settings.DisableTextureCompression = config.getInt("ForceDXTC") == 0;
	settings.DisableVertexProgram = config.getInt("DisableVtxProgram") != 0;
	settings.DisableVertexAGP = config.getInt("DisableVtxAGP") != 0;
	settings.DisableTextureShader = config.getInt("DisableTextureShdr") != 0;

	// *** Sound

	std::string soundDriver = config.getString("DriverSound");
	settings.SoundDriver = getSoundDriverFromConfig(soundDriver);
	if (!hardware.isSoundDriverInstalled(settings.SoundDriver))
	{
		nlwarning("DriverSound is '%s' in '%s', which is not a sound driver that is installed: it stays until another one is selected", soundDriver.c_str(), config.getFileName().c_str());
		settings.SoundDriver = SoundDriverOther;
	}
	settings.SoundOn = config.getInt("SoundOn") != 0;
	settings.UseEax = config.getInt("UseEax") != 0;
	settings.ForceSoftwareBuffer = config.getInt("SoundForceSoftwareBuffer") != 0;
	readTrackRange(config, settings.TrackRange);
	settings.TrackPosition = getTrackPosition(settings.TrackRange, config.getInt("MaxTrack"));
}

void writeSettings(const CSettings &settings, const CHardware &hardware, CCfgFile &config)
{
	// *** General

	config.setString("LanguageCode", settings.LanguageCode);
	config.setInt("SaveConfig", settings.SaveConfig ? 1 : 0);
	if (settings.LowPriority)
		config.setInt("ProcessPriority", -1);
	else if (config.getInt("ProcessPriority") == -1)
		config.setInt("ProcessPriority", 0);

	// *** Display

	if (settings.Driver3D != Driver3DOther)
		config.setString("Driver3D", getDriver3DConfigName(settings.Driver3D));
	config.setInt("FullScreen", settings.FullScreen ? 1 : 0);
	if (settings.FullScreen)
	{
		const std::vector<CVideoMode> &modes = hardware.getVideoModes(settings.Driver3D);
		if (settings.VideoMode >= 0 && settings.VideoMode < (sint)modes.size())
		{
			const CVideoMode &mode = modes[settings.VideoMode];
			config.setInt("Width", (sint32)mode.Width);
			config.setInt("Height", (sint32)mode.Height);
			config.setInt("Frequency", (sint32)mode.Frequency);
		}
	}
	else
	{
		config.setInt("Width", settings.Width);
		config.setInt("Height", settings.Height);
	}
	config.setInt("Depth", 32);
	config.setInt("PositionX", settings.PositionX);
	config.setInt("PositionY", settings.PositionY);

	// *** Display details

	for (sint i = 0; i < DetailGroupCount; ++i)
	{
		sint quality = std::max((sint)0, std::min(settings.Quality[i], QualityCount - 1));
		if (quality != readQuality(config, (TDetailGroup)i))
			writeQuality(config, (TDetailGroup)i, quality);
	}
	config.setInt("HDEntityTexture", settings.TextureQuality == 2 ? 1 : 0);
	config.setInt("DivideTextureSizeBy2", settings.TextureQuality == 0 ? 1 : 0);

	// *** Display advanced

	config.setInt("ForceDXTC", settings.DisableTextureCompression ? 0 : 1);
	config.setInt("DisableVtxProgram", settings.DisableVertexProgram ? 1 : 0);
	config.setInt("DisableVtxAGP", settings.DisableVertexAGP ? 1 : 0);
	config.setInt("DisableTextureShdr", settings.DisableTextureShader ? 1 : 0);

	// *** Sound

	if (settings.SoundDriver != SoundDriverOther)
		config.setString("DriverSound", getSoundDriverConfigName(settings.SoundDriver));
	config.setInt("SoundOn", settings.SoundOn ? 1 : 0);
	config.setInt("UseEax", settings.UseEax ? 1 : 0);
	config.setInt("SoundForceSoftwareBuffer", settings.ForceSoftwareBuffer ? 1 : 0);
	// a number of tracks between two places of the slider stays until the slider is moved
	if (settings.TrackPosition != getTrackPosition(settings.TrackRange, config.getInt("MaxTrack")))
		config.setInt("MaxTrack", settings.TrackRange.getTracks(settings.TrackPosition));
}

} /* namespace CLIENT_CONFIG */

/* end of file */
