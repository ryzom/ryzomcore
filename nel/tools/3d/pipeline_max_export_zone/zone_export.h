/**
 * \file zone_export.h
 * \brief The zone export of a .max scene in memory: the zones of the ligo and the direct zone processes.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * What pipeline_max_export_zone builds from a scene before it writes anything: per zone the patches of
 * CZone::build, the zone id and, for the ligo processes, the categories and the mask of its .ligozone.
 * The tool writes them (main.cpp); the NeL Material Editor shows them as landscape. Library
 * pipeline_max_export_zone_lib, C++03.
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

#ifndef PIPELINE_MAX_EXPORT_ZONE_ZONE_EXPORT_H
#define PIPELINE_MAX_EXPORT_ZONE_ZONE_EXPORT_H

#include <nel/misc/types_nl.h>
#include <nel/3d/zone.h>
#include <nel/ligo/ligo_config.h>

#include <string>
#include <utility>
#include <vector>

struct SEvalPatch;

namespace MAXMATH {
struct Matrix3M;
}

namespace PIPELINE {
namespace MAX {
class CScene;
namespace BUILTIN {
class CNodeImpl;
}
}
}

namespace MAXZONE {

/// The protocol of the ligo export, given by the name of the .max file (nel_ligo_export.ms, LIGONAME::brickOf).
enum TLigoProtocol
{
	/// Not a ligo name: the direct zone process (ExportRykolZone) exports the file.
	LigoNone,
	/// zonematerial-<material>-<cell>: one brick, the one patch node that is not frozen.
	LigoMaterial,
	/// zonetransition-<a>-<b>-<number>: nine bricks, the patch nodes placed on the transition scheme.
	LigoTransition,
	/// zonespecial-<name>: one brick of the material "special".
	LigoSpecial
};

TLigoProtocol ligoProtocol(const std::string &inputBase);

/// One cell of the transition scheme of a zonetransition file (nel_ligo_export.ms): the nine bricks stand on nine cells of
/// the ligo grid, the patch of brick n on the cell (X, Y) of CellSize metres from the origin of the scene (the cell its
/// centre is in: x = (int)(centre.x / CellSize)).
struct STransitionCell
{
	int X;
	int Y;
	/// The brick, 0 to 8: the number of its zone name and its place among the cells.
	int Brick;
	/// The transtype category of the brick: "CornerA", "CornerB" or "Flat".
	const char *Type;

	STransitionCell()
	    : X(0)
	    , Y(0)
	    , Brick(-1)
	    , Type("")
	{
	}
};

/// The nine cells of the transition scheme, in the order of the bricks (cells[b].Brick == b): the table buildLigoZones
/// classifies the patches of a zonetransition file by, and gives each brick its transtype from.
void ligoTransitionCells(std::vector<STransitionCell> &cells);

/// One zone the export makes of a patch node.
struct SExportedZone
{
	/// The file name without extension the ligo export writes it under (zones/<Name>.zone,
	/// zoneligos/<Name>.ligozone); empty for the direct zone process, which writes the file it is given.
	std::string Name;
	PIPELINE::MAX::BUILTIN::CNodeImpl *Node;
	sint32 ZoneId;
	/// What CZone::build takes (no border vertices).
	std::vector<NL3D::CPatchInfo> Patches;
	/// The export mirrored, rotated or moved the patches of the node (a transition cell, the symmetry or
	/// rotation properties of the node): the zone does not lie where the node does.
	bool Transformed;
	/// A brick of the ligo export, with its .ligozone: the categories of the brick (without filled,
	/// square and size, which the writer adds from the mask) and its mask.
	bool Ligo;
	/// The brick of a zonetransition file, 0 to 8 (the number its name ends with, the cell of the scheme it stands on, see
	/// ligoTransitionCells); -1 for every other zone.
	int Brick;
	std::vector<std::pair<std::string, std::string> > Categories;
	std::vector<bool> Mask;
	uint MaskWidth;
	uint MaskHeight;

	SExportedZone()
	    : Node(NULL)
	    , ZoneId(0)
	    , Transformed(false)
	    , Ligo(false)
	    , Brick(-1)
	    , MaskWidth(0)
	    , MaskHeight(0)
	{
	}
};

/// The lines the tool prints on its standard error, in their order.
typedef std::vector<std::string> TZoneMessages;

/// The ligo export of a scene (NeLLigoExportZone, the protocol by the file name): the bricks it writes, in
/// the order it writes them. Returns the exit code of the tool: 0, or 1 when a brick failed (the others are
/// given) or the name is no name of a brick. bankPath is the tile bank the symmetry and rotation of a brick need.
int buildLigoZones(const std::string &inputBase, PIPELINE::MAX::CScene &scene, const NLLIGO::CLigoConfig &config, const std::string &bankPath,
    std::vector<SExportedZone> &zones, TZoneMessages &messages);

/// The direct zone export (ExportRykolZone): the first patch node that exports, its zone id from its name
/// (findID) unless zoneIdOverride >= 0. Returns the exit code of the tool: 0 with the zone, 1 when every patch node it takes
/// fails (their error lines say why), 3 when the scene has none (nothing to export).
int buildDirectZone(PIPELINE::MAX::CScene &scene, const std::string &bankPath, int zoneIdOverride, SExportedZone &zone, TZoneMessages &messages);

/// The zone id the direct zone process derives from a node name ("<number>_<two letters>"); false when the
/// name gives none.
bool zoneIdFromName(const std::string &name, int &zoneId);

/// A patch node of the scene, in scene order (the "[NELLIGO]" markers left out).
struct SPatchNode
{
	PIPELINE::MAX::BUILTIN::CNodeImpl *Node;
	/// Frozen: a neighbour brick the ligo export never writes (boundary reference).
	bool Frozen;
};
void collectPatchNodes(PIPELINE::MAX::CScene &scene, std::vector<SPatchNode> &nodes);

/// The patches of a node as authored, in the space of the scene: the export's evaluation and conversion of
/// the patch without its symmetry, rotation or transition placement (what the export writes for a node it
/// does not transform). False with the reason when the patch does not evaluate.
bool buildAuthoredPatches(PIPELINE::MAX::BUILTIN::CNodeImpl *node, sint32 zoneId, std::vector<NL3D::CPatchInfo> &patches, std::string &error);

/// The centre of the box of a node's patch control points in the space of the scene; false when the patch
/// does not evaluate or is empty.
bool patchNodeCenter(PIPELINE::MAX::BUILTIN::CNodeImpl *node, float center[3]);

/// The mask of the .ligozone of a brick from its evaluated patch (patch_eval.h; CMaxToLigo::buildZoneTemplate): the open
/// edges of the patch in the space of the scene (objectTM), turned for the symmetry of the brick, made a zone template.
/// False with err when the template does not build. The zone painter derives the footprint of a brick by it too.
bool buildZoneMask(const SEvalPatch &ep, const MAXMATH::Matrix3M &objectTM, bool symmetry, const NLLIGO::CLigoConfig &config,
    std::vector<bool> &mask, uint &width, uint &height, std::string &err);

/// The square mask of a brick (the ligo plug-in's getSquareMask): the cells of the box of the vertices of its built
/// patches, from the origin, at least one, every cell filled.
void buildSquareMask(const std::vector<NL3D::CPatchInfo> &patchinfo, float cellSize, std::vector<bool> &mask, uint &width,
    uint &height);

/// A built zone as the tool writes it: as CZone::serial writes it, of its current version (5), which the export plugin
/// built on the NeL of this tree writes (the reference export holds it; the plugin of 2004 wrote version 4, which
/// differs only in that byte). False when the stream is empty.
bool serialZone(NL3D::CZone &zone, std::vector<uint8> &bytes);

} // namespace MAXZONE

#endif /* PIPELINE_MAX_EXPORT_ZONE_ZONE_EXPORT_H */

/* end of file */
