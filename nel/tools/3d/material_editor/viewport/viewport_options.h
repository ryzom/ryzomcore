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

/// The categories of the view filter (the Show button of the toolbar, View > Show): what of the scene the view
/// shows. A node is of one category, by what the export makes of it.
enum TShowCategory
{
	/// What the game draws: the shapes the export writes.
	ShowExported = 0,
	/// Geometry the shape process writes no shape of and no other category takes: a node flagged not to export, a
	/// node of a class left to another process.
	ShowOther,
	/// The lights of the file: an icon and the handles of its kind on every light node (an overlay of the view).
	ShowLights,
	/// The collision meshes of the exterior.
	ShowCollisionExterior,
	/// The other collision meshes (the interiors).
	ShowCollisionInterior,
	/// The PACS primitives, as the collision of the game takes them (an overlay of the view).
	ShowPacs,
	/// The portals.
	ShowPortals,
	/// The clusters.
	ShowClusters,
	/// The cameras, the dummies (helper objects) and the targets of the file: an icon on each (an overlay of the view).
	ShowCameras,
	/// The skeleton the skeleton export writes: the root named Bip01 and every node under it, a line from each bone to
	/// each of its children (an overlay of the view).
	ShowBones,
	/// The bones that take their scale from another node (Bone Scale and its name extension): a line from the bone to
	/// that node (an overlay of the view).
	ShowBoneScale,
	/// The pivots of the radial normals of the meshes (the four rows of a mesh that name a node): an icon at the pivot,
	/// a line to each mesh that names it (an overlay of the view).
	ShowPivots,
	/// The nodes an instance group places as instances of a shape that is not their own (a Dummy, a particle system, a
	/// node with an Instance shape): an icon and the three axes of the node (an overlay of the view).
	ShowInstances,
	/// The particle systems: each system running where the instance group export places it, and an icon at the node (an
	/// overlay of the view), which is how a system is picked. What the game draws, with the exported shapes.
	ShowParticles,
	/// The landscape zones: the patches the zone export writes, drawn as the landscape of the game draws them. Apart from
	/// the exported shapes, so that what stands on the ground can be seen without it.
	ShowZones,
	/// The cells of the ligo grid of the bricks the ligo export writes: the cells of the mask of a brick, the nine cells of the
	/// transition scheme with the number of each brick (an overlay of the view).
	ShowLigo,
	/// The levels of the multi-LOD shapes: a row of numbered marks at each shape, one for the node with the list and one for each LOD
	/// node, which select the level (an overlay of the view).
	ShowLods,
	ShowCategoryCount
};

/// Every category, and what the game draws: the exported shapes, the particle systems and the landscape zones (the two
/// presets at the foot of the Show menu; the second is the default).
const uint32 ShowEverything = (1u << ShowCategoryCount) - 1;
const uint32 ShowExportedOnly = (1u << ShowExported) | (1u << ShowParticles) | (1u << ShowZones);

inline uint32 showBit(TShowCategory category) { return 1u << (uint)category; }

/// The word of a category in the settings, the control endpoint and scripts ("exported", "other", "lights",
/// "collision_exterior", "collision_interior", "pacs", "portals", "clusters", "cameras", "bones", "bone_scale",
/// "pivots", "instances", "particles", "zones", "ligo", "lods"), its entry in the Show menu, and what the entry says of itself.
const char *showCategoryName(TShowCategory category);
const char *showCategoryText(TShowCategory category);
const char *showCategoryToolTip(TShowCategory category);
bool showCategoryFromName(const std::string &name, TShowCategory &category);
/// The words of every category, for a message: "exported, other, lights, ...".
std::string showCategoryNames();
/// A mask of categories as one text: the words of the categories separated by commas, "everything" for all of them
/// and "none" for none ("exported" is the exported shapes alone: the two words the switch before the filter wrote
/// mean what they meant).
std::string showMaskText(uint32 mask);
/// The mask of such a text; false with the word that is no category (the mask is not changed then).
bool showMaskFromText(const std::string &text, uint32 &mask, std::string &unknown);

/// The set of boxes a text of the settings is written for (the settings keep it beside the text, viewport/show_version;
/// a text without it is of version 1). 1: the seven boxes of the first filter, Portals and Clusters one of them under
/// the word "portals". 2: Clusters apart. 3: the landscape zones apart from the exported shapes, whose box showed them
/// before. 4: the particle systems drawn by their box, which with the exported shapes is what the game draws (before, the
/// box drew an icon alone, and no box drew the systems). A box added later needs no version when its word is in no older
/// text and the box was no part of another: it is unchecked there, and "everything" checks it.
const uint ShowTextVersion = 4;
/// The mask of a text the settings kept for the boxes of a version, read as its writer meant it: a text of version 1
/// that has "portals" checks Portals and Clusters, the one box it had for both, a text before version 3 that has
/// "exported" checks Exported Shapes and Landscape Zones, as that box showed the zones, and a text before version 4 that
/// has "exported" checks Particle Systems too, which the game draws with its shapes. "exported", "everything" and "none"
/// mean the whole of what they name at every version. False as showMaskFromText.
bool showMaskFromSettings(const std::string &text, uint version, uint32 &mask, std::string &unknown);
/// "exported" or "everything" when the mask is that preset, else "custom".
const char *showPresetName(uint32 mask);

/// The values of SViewportOptions::Lod that are no level number.
const sint32 LodFinest = 0;
const sint32 LodByDistance = -1;
/// The word of a level of detail in the settings, the control endpoint and scripts: "finest", "distance", the number of a level.
std::string lodText(sint32 lod);
/// The value of such a word; false for another word (a level number is 2 or more).
bool lodFromText(const std::string &text, sint32 &lod);

/// The names in the settings and the control endpoint: shaded, shaded_wire, wire; textured, checker, off.
const char *surfaceModeName(TSurfaceMode mode);
bool surfaceModeFromName(const std::string &name, TSurfaceMode &mode);
const char *textureModeName(TTextureMode mode);
bool textureModeFromName(const std::string &name, TTextureMode &mode);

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
	/// Which level of a multi-LOD shape the view draws: LodFinest (the first level of every shape), LodByDistance (the level the game
	/// chooses by the distance of the camera), or the number n of a level, 2 and up (that level of every shape that has it).
	sint32 Lod;
	/// What of the scene is shown: the categories of the view filter, a mask of TShowCategory bits (CSceneBinding shows
	/// the nodes by it); the exported shapes alone by default.
	uint32 Shown;

	SViewportOptions();
	bool operator==(const SViewportOptions &other) const;
	bool operator!=(const SViewportOptions &other) const { return !(*this == other); }
};

#endif // NL_MATERIAL_EDITOR_VIEWPORT_OPTIONS_H
