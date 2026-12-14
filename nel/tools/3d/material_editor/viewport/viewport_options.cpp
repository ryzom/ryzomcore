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

#include <nel/misc/string_common.h>

#include <cstdlib>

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

namespace {

struct SShowCategoryText
{
	const char *Name;
	const char *Text;
	const char *ToolTip;
};

// clang-format off
const SShowCategoryText s_ShowCategories[ShowCategoryCount] = {
	{ "exported",           "&Exported Shapes",      "What the game draws: the shapes the export writes" },
	{ "other",              "&Other Shapes",         "Geometry the export writes no shape of: the nodes set to not export, and the nodes of a kind no export takes" },
	{ "lights",             "&Lights",               "The lights of the file: an icon on every light, with its direction, its target, its cone and its range (a light without attenuation reaches 10 m in the game). They are drawn over the scene and are no part of what is exported" },
	{ "collision_exterior", "Collision E&xteriors",  "The collision meshes of the exterior, in blue" },
	{ "collision_interior", "Collision &Interiors",  "The collision meshes of the interiors, in green" },
	{ "pacs",               "&PACS Primitives",      "The PACS boxes and cylinders as the game collides with them: upright, turned about the vertical axis, in magenta" },
	{ "portals",            "Po&rtals",              "The portals: the openings between the clusters of an interior, in yellow" },
	{ "clusters",           "&Clusters",             "The clusters: the volumes an interior is divided into, in cyan" },
	{ "cameras",            "Cameras and &Dummies",  "An icon on every camera, dummy and target of the file: nodes the game does not draw, which a property of another node can name or an instance group place. They are drawn over the scene and are no part of what is exported" },
	{ "bones",              "&Bones",                "The skeleton the skeleton export writes: the one node named Bip01 at any depth of the scene and every node under it, a line from each bone to each of its children and a mark at each joint, the root ringed in orange. They are drawn over the scene" },
	{ "bone_scale",         "Bone Sc&ale References", "A line from every bone that takes its scale from another node (Bone Scale, with the extension of its name) to that node, in teal; a red question mark on a bone whose name with the extension names no node, or several. The export tools of this project do not read these: they are drawn as the file holds them" },
	{ "pivots",             "Radial Nor&mal Pivots", "An icon on every node a mesh names as the pivot of its radial normals, with a line to each mesh that names it, in violet; a red question mark on a mesh whose pivot name names no node, or several. The export tools of this project read these for the shapes, the vegetables, the character LODs and the meshes of a converter's glTF (a name several nodes have takes the nearest of them, with a warning): they are drawn as the file holds them" },
	{ "instances",          "Instance Group &Helpers", "An icon in light blue with the three axes of the node (red, green and blue, half a metre at the scale of the node) on every node an instance group places as an instance of a shape that is not the node's own: a Dummy, a particle system, a flare, a node with an Instance shape. They are drawn over the scene" },
	{ "particles",          "Par&ticle Systems",     "Each particle system the file places, running as in the game whether the animation plays or not (as in a game whose budget of particles is not reached: the view puts no limit on their faces), from the .ps file of the particle folders of the project (the folders PsSourceDirectories of its build workspace lists, as the ps process copies them) and with the textures of its texture folders; each is drawn up to its view distance from the camera, as in the game. An orange icon where each is, over the scene: a click on it selects the node. A red question mark on one the view draws none of: it names no .ps file, its file is in none of the particle folders, or it does not load (its Export line says which). Show Exported Shapes Only shows them with the exported shapes" },
	{ "zones",              "Landscape &Zones",      "The landscape: the zones the zone export writes of the patches of the file, as the game draws them. Uncheck it to see what stands on the ground. Show Exported Shapes Only shows it with the exported shapes" },
	{ "ligo",               "Li&go Zones",           "The cells of the ligo grid, 160 m squares, in light green: for a brick of the ligo export (a zonematerial or zonespecial file) the cells its mask covers; for a zonetransition file the nine cells of the transition scheme, each with the number of its brick, and in red the number of a cell no brick stands on. They are drawn over the scene and are no part of what is exported" },
	{ "lods",               "LOD Node&s",            "A row of numbered marks at every shape that has several levels: 1 for the node with the LOD list, then one for each of its LOD nodes in the order of the list, the mark of the level the view draws bright. A click on a mark selects the node of that level, and the view then shows that level of the shape while it is selected. A red question mark at the end of the row, or at a node that gives no shape, for each name of a LOD list that names no node, or several. They are drawn over the scene and are no part of what is exported" },
};
// clang-format on

} // namespace

const char *showCategoryName(TShowCategory category)
{
	return s_ShowCategories[category].Name;
}

const char *showCategoryText(TShowCategory category)
{
	return s_ShowCategories[category].Text;
}

const char *showCategoryToolTip(TShowCategory category)
{
	return s_ShowCategories[category].ToolTip;
}

bool showCategoryFromName(const std::string &name, TShowCategory &category)
{
	for (int i = 0; i < ShowCategoryCount; ++i)
	{
		if (name == s_ShowCategories[i].Name)
		{
			category = (TShowCategory)i;
			return true;
		}
	}
	return false;
}

std::string showCategoryNames()
{
	std::string names;
	for (int i = 0; i < ShowCategoryCount; ++i)
	{
		if (i != 0)
			names += ", ";
		names += s_ShowCategories[i].Name;
	}
	return names;
}

std::string showMaskText(uint32 mask)
{
	mask &= ShowEverything;
	if (mask == ShowEverything)
		return "everything";
	if (mask == 0)
		return "none";
	std::string text;
	for (int i = 0; i < ShowCategoryCount; ++i)
	{
		if (!(mask & showBit((TShowCategory)i)))
			continue;
		if (!text.empty())
			text += ',';
		text += s_ShowCategories[i].Name;
	}
	return text;
}

bool showMaskFromText(const std::string &text, uint32 &mask, std::string &unknown)
{
	uint32 result = 0;
	size_t begin = 0;
	while (begin <= text.size())
	{
		size_t end = text.find(',', begin);
		if (end == std::string::npos)
			end = text.size();
		// (spaces around a word are no part of it)
		size_t first = begin, last = end;
		while (first < last && text[first] == ' ')
			++first;
		while (last > first && text[last - 1] == ' ')
			--last;
		const std::string word = text.substr(first, last - first);
		TShowCategory category;
		if (word == "everything")
			result |= ShowEverything;
		else if (word == "none" && text.find(',') == std::string::npos)
			result = 0;
		else if (showCategoryFromName(word, category))
			result |= showBit(category);
		else
		{
			unknown = word;
			return false;
		}
		begin = end + 1;
	}
	mask = result;
	return true;
}

bool showMaskFromSettings(const std::string &text, uint version, uint32 &mask, std::string &unknown)
{
	uint32 read = 0;
	if (!showMaskFromText(text, read, unknown))
		return false;
	// (the one box of the first filter for the portals and the clusters)
	if (version < 2 && (read & showBit(ShowPortals)))
		read |= showBit(ShowClusters);
	// (the box of the exported shapes, which showed the landscape zones too)
	if (version < 3 && (read & showBit(ShowExported)))
		read |= showBit(ShowZones);
	// (what the game draws: the particle systems with the exported shapes, which no box drew before)
	if (version < 4 && (read & showBit(ShowExported)))
		read |= showBit(ShowParticles);
	mask = read;
	return true;
}

const char *showPresetName(uint32 mask)
{
	mask &= ShowEverything;
	return mask == ShowEverything ? "everything" : (mask == ShowExportedOnly ? "exported" : "custom");
}

std::string lodText(sint32 lod)
{
	if (lod == LodByDistance)
		return "distance";
	if (lod >= 2)
		return NLMISC::toString("%d", (int)lod);
	return "finest";
}

bool lodFromText(const std::string &text, sint32 &lod)
{
	if (text == "finest")
	{
		lod = LodFinest;
		return true;
	}
	if (text == "distance")
	{
		lod = LodByDistance;
		return true;
	}
	// a level number: digits alone, 2 or more
	if (text.empty() || text.size() > 4)
		return false;
	for (size_t i = 0; i < text.size(); ++i)
		if (text[i] < '0' || text[i] > '9')
			return false;
	const int level = atoi(text.c_str());
	if (level < 2)
		return false;
	lod = (sint32)level;
	return true;
}

SViewportOptions::SViewportOptions()
    : Background(78, 80, 84)
    , Grid(false)
    , Surface(SurfaceShaded)
    , Textures(TexturesShown)
    , Outline(true)
    , Lod(LodFinest)
    , Shown(ShowExportedOnly)
{
}

bool SViewportOptions::operator==(const SViewportOptions &other) const
{
	return Background == other.Background && Grid == other.Grid && Surface == other.Surface && Textures == other.Textures && Outline == other.Outline
	    && Lod == other.Lod && Shown == other.Shown;
}
