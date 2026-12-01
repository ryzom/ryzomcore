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

const char *surfaceModeName(TSurfaceMode mode)
{
	switch (mode)
	{
	case SurfaceShadedWire:
		return "shaded_wire";
	case SurfaceWire:
		return "wire";
	default:
		return "shaded";
	}
}

bool surfaceModeFromName(const std::string &name, TSurfaceMode &mode)
{
	for (int i = 0; i < SurfaceModeCount; ++i)
	{
		if (name == surfaceModeName((TSurfaceMode)i))
		{
			mode = (TSurfaceMode)i;
			return true;
		}
	}
	return false;
}

const char *textureModeName(TTextureMode mode)
{
	switch (mode)
	{
	case TexturesChecker:
		return "checker";
	case TexturesOff:
		return "off";
	default:
		return "textured";
	}
}

bool textureModeFromName(const std::string &name, TTextureMode &mode)
{
	for (int i = 0; i < TextureModeCount; ++i)
	{
		if (name == textureModeName((TTextureMode)i))
		{
			mode = (TTextureMode)i;
			return true;
		}
	}
	return false;
}

const char *showModeName(TShowMode mode)
{
	return mode == ShowEverything ? "everything" : "exported";
}

bool showModeFromName(const std::string &name, TShowMode &mode)
{
	for (int i = 0; i < ShowModeCount; ++i)
	{
		if (name == showModeName((TShowMode)i))
		{
			mode = (TShowMode)i;
			return true;
		}
	}
	return false;
}

SViewportOptions::SViewportOptions()
    : Background(78, 80, 84)
    , Grid(false)
    , Surface(SurfaceShaded)
    , Textures(TexturesShown)
    , Outline(true)
    , Show(ShowExported)
{
}

bool SViewportOptions::operator==(const SViewportOptions &other) const
{
	return Background == other.Background && Grid == other.Grid && Surface == other.Surface && Textures == other.Textures && Outline == other.Outline
	    && Show == other.Show;
}
