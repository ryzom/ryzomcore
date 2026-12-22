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
	{ "lights",             "&Lights",               "The lights of the file: an icon on every light, with its direction, its target, its cone and its range (10 m for a light without attenuation, as in the game)" },
	{ "collision_exterior", "Collision E&xteriors",  "The collision meshes of the exterior, in blue" },
	{ "collision_interior", "Collision &Interiors",  "The collision meshes of the interiors, in green" },
	{ "pacs",               "&PACS Primitives",      "The PACS boxes and cylinders as the game collides with them: upright, turned about the vertical axis, in magenta" },
	{ "portals",            "Po&rtals",              "The portals: the openings between the clusters of an interior, in yellow" },
	{ "clusters",           "&Clusters",             "The clusters: the volumes an interior is divided into, in cyan" },
	{ "cameras",            "Cameras and &Dummies",  "An icon on every camera, dummy and target of the file, which the game does not draw" },
	{ "bones",              "&Bones",                "The skeleton the skeleton export writes: the node named Bip01 and every node under it, a line from each bone to each of its children and a mark at each joint, the root ringed in orange" },
	{ "bone_scale",         "Bone Sc&ale References", "A line in teal from every bone that takes its scale from another node (Bone Scale) to that node; a red question mark on a bone whose name with the extension names no node, or several. The export does not use them" },
	{ "pivots",             "Radial Nor&mal Pivots", "An icon in violet on every node a mesh names as the pivot of its radial normals, with a line to each such mesh; a red question mark on a mesh whose pivot name names no node, or several (the export takes the nearest)" },
	{ "instances",          "Instance Group &Helpers", "An icon in light blue with the axes of the node on every node an instance group places as an instance of a shape that is not the node's own: a dummy, a particle system, a flare, a node with an Instance shape" },
	{ "particles",          "Par&ticle Systems",     "The particle systems of the file, running as in the game, each up to its view distance. An orange icon marks each one: a click on it selects its node. A red question mark on one the view cannot draw: the Export line of its Node page says why" },
	{ "zones",              "Landscape &Zones",      "The landscape: the zones the export writes of the patches of the file, as the game draws them. Uncheck it to see what stands on the ground" },
	{ "ligo",               "Li&go Zones",           "The cells of the ligo grid, squares of 160 m, in light green: for a zone brick the cells its mask covers; for a transition its nine cells with the numbers of their bricks, in red where no brick stands" },
	{ "lods",               "LOD Node&s",            "A row of numbered marks at every shape with several levels: 1 for the node with the LOD list, then its LOD nodes, the level the view draws bright. A click on a mark selects that node and shows its level. A red question mark for a name of the list that names no node, or several, or a node that gives no shape" },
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
