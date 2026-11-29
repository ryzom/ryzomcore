/**
 * \file viewport_options.cpp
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

#include "viewport/viewport_options.h"

const char *viewportDriverName(TViewportDriver driver)
{
	switch (driver)
	{
	case ViewportOpenGl3:
		return "opengl3";
	case ViewportDirect3d:
		return "direct3d";
	default:
		return "opengl";
	}
}

const char *viewportDriverLabel(TViewportDriver driver)
{
	switch (driver)
	{
	case ViewportOpenGl3:
		return "OpenGL 3";
	case ViewportDirect3d:
		return "Direct3D";
	default:
		return "OpenGL";
	}
}

bool viewportDriverFromName(const std::string &name, TViewportDriver &driver)
{
	for (int i = 0; i < ViewportDriverCount; ++i)
	{
		if (name == viewportDriverName((TViewportDriver)i))
		{
			driver = (TViewportDriver)i;
			return true;
		}
	}
	return false;
}

SViewportOptions::SViewportOptions()
    : Background(78, 80, 84)
    , KeyLight(true)
    , KeyColor(255, 250, 240)
    , AmbientColor(72, 74, 80)
    , LightAzimuth(40.f)
    , LightElevation(35.f)
{
}

bool SViewportOptions::operator==(const SViewportOptions &other) const
{
	return Background == other.Background && KeyLight == other.KeyLight && KeyColor == other.KeyColor
	    && AmbientColor == other.AmbientColor && LightAzimuth == other.LightAzimuth && LightElevation == other.LightElevation;
}
