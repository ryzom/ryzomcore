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

#ifndef CLIENT_CONFIG_COMMON_SETTINGS_H
#define CLIENT_CONFIG_COMMON_SETTINGS_H

#include "nel/misc/types_nl.h"

#include "hardware.h"

#include <string>

namespace CLIENT_CONFIG {

class CCfgFile;

/// The level of detail sliders of the display details page
enum TDetailGroup
{
	DetailLandscape = 0,
	DetailCharacters,
	DetailFX,
	DetailGroupCount
};

/// The levels of a detail slider: low, medium, normal, high. They are the presets <variable>_ps0 to _ps3 of the
/// default configuration, which the options of the game use as well.
const sint QualityCount = 4;

/// The levels of the texture slider: low, normal, high. High needs the high definition textures (HDTextureInstalled).
const sint TextureQualityCount = 3;

/// The text key of a level of a detail slider, and of the texture slider
const char *getQualityTextKey(sint quality);
const char *getTextureQualityTextKey(sint quality);

/// The places of the sound track slider: MaxTrack_min, MaxTrack_max and MaxTrack_step of the default configuration,
/// which the options of the game use as well
struct CTrackRange
{
	CTrackRange()
	    : Min(0)
	    , Step(1)
	    , MaxPosition(0)
	{
	}

	/// The number of sound tracks at a place of the slider
	sint32 getTracks(sint position) const { return Min + position * Step; }
	/// "32 Tracks", in the language that is loaded
	std::string getTracksText(sint position) const;

	sint32 Min;
	sint32 Step;
	/// The last place of the slider, the first one is 0
	sint MaxPosition;
};

/**
 * What the pages of the tools show, as it is in the configuration. Both tools fill their controls from it and
 * read them back into it, and all the rules between the controls and the variables are in readSettings and
 * writeSettings.
 *
 * Rules of the pages themselves, the same in both tools:
 * - the video mode list is the one of the selected driver, which comes when the driver was checked
 *   (buildVideoModeList in driver_probe.h), with the texts of getVideoModeText; the mode of the settings is selected
 *   in it when the driver has it, else nothing is selected, and the mode stays as it is until the player selects
 *   another one, also when the driver changes or its list comes;
 * - in full screen the video mode and its label are enabled, in a window the width, the height, the position and
 *   their labels are;
 * - with the sound off, every other control of the sound page is disabled;
 * - only the drivers that are installed are shown (CHardware);
 * - the configuration counts as changed when the player changes something: a click on the driver that is selected
 *   already, or the choice of the language or of the video mode that is selected already, is no change.
 */
struct CSettings
{
	CSettings();

	/// \name General
	// @{
	std::string LanguageCode;
	bool SaveConfig;
	/// ProcessPriority below normal (-1). Another priority of the file stays when this is off.
	bool LowPriority;
	// @}

	/// \name Display
	// @{
	TDriver3D Driver3D;
	bool FullScreen;
	/// The full screen mode: the one of the file, until the player selects another one. Without a width or a height
	/// it is the mode the client chooses. Whether the driver has it does not matter here: a mode it does not list
	/// stays as it is.
	CVideoMode VideoMode;
	/// The size of the window, 0 for the size the client chooses
	sint32 Width;
	sint32 Height;
	sint32 PositionX;
	sint32 PositionY;
	// @}

	/// \name Display details
	// @{
	/// 0 to QualityCount - 1. The variables of a slider are written only when the slider was moved: values the
	/// player set one by one in the game stay.
	sint Quality[DetailGroupCount];
	/// 0 to MaxTextureQuality
	sint TextureQuality;
	sint MaxTextureQuality;
	// @}

	/// \name Display advanced
	// @{
	/// ForceDXTC off
	bool DisableTextureCompression;
	bool DisableVertexProgram;
	bool DisableVertexAGP;
	bool DisableTextureShader;
	// @}

	/// \name Sound
	// @{
	TSoundDriver SoundDriver;
	bool SoundOn;
	bool UseEax;
	bool ForceSoftwareBuffer;
	/// The place of the track slider, 0 to TrackRange.MaxPosition
	sint TrackPosition;
	CTrackRange TrackRange;
	// @}
};

/// Reads the settings from the configuration
void readSettings(CCfgFile &config, const CHardware &hardware, CSettings &settings);

/// Puts the settings into the configuration, which is not saved by this
void writeSettings(const CSettings &settings, CCfgFile &config);

} /* namespace CLIENT_CONFIG */

#endif /* #ifndef CLIENT_CONFIG_COMMON_SETTINGS_H */

/* end of file */
