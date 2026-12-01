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

/// How the view draws the surfaces of the scene (the Surfaces switch).
enum TSurfaceMode
{
	/// The surfaces with their materials.
	SurfaceShaded = 0,
	/// The surfaces, and the edges of their triangles over them.
	SurfaceShadedWire,
	/// The edges of the triangles alone.
	SurfaceWire,
	SurfaceModeCount
};

/// What the view shows of the textures mapped on the surfaces (the Textures switch, display_modes.h).
enum TTextureMode
{
	/// The textures of the materials.
	TexturesShown = 0,
	/// The procedural checker at the size of each texture.
	TexturesChecker,
	/// No textures: the colours and the lighting of the materials.
	TexturesOff,
	TextureModeCount
};

/// What of the scene the view shows (the switch of the Scene panel, View > Show).
enum TShowMode
{
	/// What the game draws: the shapes the export writes.
	ShowExported = 0,
	/// Also the geometry the export writes no shape of: a node flagged not to export, a collision mesh, a portal or a
	/// cluster (not the parts of a skeleton nor the LODs of other nodes, which get no shape of their own).
	ShowEverything,
	ShowModeCount
};

/// The names in the settings and the control endpoint: shaded, shaded_wire, wire; textured, checker, off; exported,
/// everything.
const char *surfaceModeName(TSurfaceMode mode);
bool surfaceModeFromName(const std::string &name, TSurfaceMode &mode);
const char *textureModeName(TTextureMode mode);
bool textureModeFromName(const std::string &name, TTextureMode &mode);
const char *showModeName(TShowMode mode);
bool showModeFromName(const std::string &name, TShowMode &mode);

/// What the user sets on the view besides its lights (lighting.h): the background, the grid, the display switches and the
/// selection outline.
struct SViewportOptions
{
	NLMISC::CRGBA Background;
	/// A grid in the plane z = 0 (CViewportCore::gridLayout), off by default.
	bool Grid;
	TSurfaceMode Surface;
	TTextureMode Textures;
	/// The outline around the silhouette of the selected nodes (CViewportCore::setOutlinedInstances), on by default.
	bool Outline;
	/// What of the scene is shown (CSceneBinding shows the nodes by it); the exported shapes by default.
	TShowMode Show;

	SViewportOptions();
	bool operator==(const SViewportOptions &other) const;
	bool operator!=(const SViewportOptions &other) const { return !(*this == other); }
};

#endif // NL_MATERIAL_EDITOR_VIEWPORT_OPTIONS_H
