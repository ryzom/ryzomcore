/**
 * \file viewport_options.h
 * \brief The 3D drivers the viewport can use, and the options of the view.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 */

/*
 * Copyright (C) 2026 by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE. If not, see
 * <http://www.gnu.org/licenses/>.
 */

#ifndef NL_MATERIAL_EDITOR_VIEWPORT_OPTIONS_H
#define NL_MATERIAL_EDITOR_VIEWPORT_OPTIONS_H

#include <nel/misc/types_nl.h>
#include <nel/misc/rgba.h>

#include <string>

/// The 3D drivers the viewport can be created with. OpenGL is the default.
enum TViewportDriver
{
	ViewportOpenGl = 0,
	ViewportOpenGl3,
	ViewportDirect3d,
	ViewportDriverCount
};

/// The name on the command line and in the settings: opengl, opengl3, direct3d.
const char *viewportDriverName(TViewportDriver driver);
/// The name in menus and messages.
const char *viewportDriverLabel(TViewportDriver driver);
/// The driver of a name; false for an unknown name.
bool viewportDriverFromName(const std::string &name, TViewportDriver &driver);

/// What the user sets on the view: background and lights.
struct SViewportOptions
{
	NLMISC::CRGBA Background;
	/// The key light on or off; the ambient light stays.
	bool KeyLight;
	NLMISC::CRGBA KeyColor;
	NLMISC::CRGBA AmbientColor;
	/// Where the key light comes from, relative to the camera: degrees from behind the camera toward
	/// its left, and degrees above the view direction. The light follows the view.
	float LightAzimuth;
	float LightElevation;

	SViewportOptions();
	bool operator==(const SViewportOptions &other) const;
	bool operator!=(const SViewportOptions &other) const { return !(*this == other); }
};

#endif // NL_MATERIAL_EDITOR_VIEWPORT_OPTIONS_H
