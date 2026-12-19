/**
 * \file zone_export.cpp
 * \brief The zone export of a .max scene in memory: the zones of the ligo and the direct zone processes.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * Moved out of pipeline_max_export_zone/main.cpp, which writes what is built here. The ligo export script
 * (processes/ligo/maxscript/nel_ligo_export.ms) classifies files by name; the direct zone process
 * (processes/zone/maxscript/zone_export.ms, ExportRykolZone) exports the first patch node in scene order
 * with the zone id derived from the node name. See main.cpp for the whole flow.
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

#include <nel/misc/types_nl.h>

// MSVC 9.0 (VS2008) has no C99 snprintf; _snprintf is equivalent for our fixed-size formatting.
#if defined(_MSC_VER) && _MSC_VER < 1900
#define snprintf _snprintf
#endif
#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/mem_stream.h>
#include <nel/misc/path.h>

#include <nel/3d/tile_bank.h>
#include <nel/3d/zone.h>
#include <nel/3d/zone_symmetrisation.h>

#include <nel/ligo/ligo_config.h>
#include <nel/ligo/ligo_error.h>
#include <nel/ligo/zone_template.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "../pipeline_max/storage_stream.h"
#include "../pipeline_max/storage_object.h"
#include "../pipeline_max/storage_value.h"
#include "../pipeline_max/dll_directory.h"
#include "../pipeline_max/class_directory_3.h"
#include "../pipeline_max/scene.h"
#include "../pipeline_max/scene_class_registry.h"

#include "../pipeline_max/nelpatch/nelpatch.h"
#include "../pipeline_max/nelpatch/rkl_patch_object.h"

#include "../pipeline_max/builtin/scene_impl.h"
#include "../pipeline_max/builtin/i_node.h"
#include "../pipeline_max/builtin/node_impl.h"
#include "../pipeline_max/builtin/reference_maker.h"
#include "../pipeline_max/builtin/storage/app_data.h"
#include "../pipeline_max/builtin/derived_object.h"
#include "../pipeline_max/builtin/control_keyframer.h"
#include "../pipeline_max/builtin/control_transform.h"

#include "../pipeline_max_export_common/max_math.h"
#include "../pipeline_max_export_common/max_scene.h"
#include "../pipeline_max_export_common/appdata_util.h"
#include "../pipeline_max_export_common/export_ids.h"
#include "../pipeline_max_export_common/tool_args.h"

#include "zone_export.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;
using namespace PIPELINE::MAX::NELPATCH;
using namespace MAXMATH;

// Patch-state eval + RPO->CPatchInfo conversion: shared with the standalone zone painter (a header-only
// static implementation unit, see the header doc).
#include "../pipeline_max_export_common/patch_eval.h"

using APPDATA::getScriptAppData;
using APPDATA::getScriptAppDataInt;

namespace MAXZONE {

namespace {

bool hasScriptAppData(CSceneClass *sc, uint32 subId)
{
	std::string s;
	return getScriptAppData(sc, subId, s);
}

std::string nodeNameOf(CNodeImpl *node)
{
	return ucstring(node->userName()).toUtf8();
}

} // namespace

// ---------------------------------------------------------------------------------------------
// Ligozone: zone template mask (CMaxToLigo::buildZoneTemplate replication) or square mask.

bool buildZoneMask(const SEvalPatch &ep, const Matrix3M &objectTM, bool symmetry,
    const NLLIGO::CLigoConfig &config, std::vector<bool> &mask, uint &width, uint &height,
    std::string &err)
{
	// Vertices in world space
	std::vector<NLMISC::CVector> vertices(ep.Pm.Verts.size());
	for (size_t i = 0; i < ep.Pm.Verts.size(); ++i)
	{
		Point3M v = { ep.Pm.Verts[i].Pos[0], ep.Pm.Verts[i].Pos[1], ep.Pm.Verts[i].Pos[2] };
		v = transformPoint(v, objectTM);
		vertices[i].x = v.x;
		vertices[i].y = v.y;
		vertices[i].z = v.z;
	}
	// Open edges
	std::vector<std::pair<uint, uint> > indexes;
	for (size_t e = 0; e < ep.Pm.Edges.size(); ++e)
	{
		const SPmEdge &edge = ep.Pm.Edges[e];
		if (edge.Patches.size() < 2)
		{
			if (symmetry)
				indexes.push_back(std::pair<uint, uint>((uint)edge.V2, (uint)edge.V1));
			else
				indexes.push_back(std::pair<uint, uint>((uint)edge.V1, (uint)edge.V2));
		}
	}
	NLLIGO::CZoneTemplate zoneTemplate;
	NLLIGO::CLigoError errors;
	if (!zoneTemplate.build(vertices, indexes, config, errors))
	{
		err = NLMISC::toString("zone template build failed (main error %d)", (int)errors.MainError);
		return false;
	}
	zoneTemplate.getMask(mask, width, height);
	return true;
}

// getSquareMask replication (ligo plugin script.cpp): bounding box over the built zone's patch
// vertices, all cells filled.
void buildSquareMask(const std::vector<NL3D::CPatchInfo> &patchinfo, float cellSize,
    std::vector<bool> &mask, uint &width, uint &height)
{
	sint maxX = 1;
	sint maxY = 1;
	for (size_t i = 0; i < patchinfo.size(); ++i)
	{
		for (uint v = 0; v < 4; ++v)
		{
			sint positionX = (sint)((patchinfo[i].Patch.Vertices[v].x + cellSize / 2) / cellSize);
			sint positionY = (sint)((patchinfo[i].Patch.Vertices[v].y + cellSize / 2) / cellSize);
			if (positionX > maxX) maxX = positionX;
			if (positionY > maxY) maxY = positionY;
		}
	}
	width = (uint)maxX;
	height = (uint)maxY;
	mask.clear();
	mask.resize(width * height, true);
}

namespace {

// ---------------------------------------------------------------------------------------------
// Transition scheme tables (nel_ligo_export.ms).

const bool TransitionScale[9] = { false, false, false, false, true, false, false, false, false };
const int TransitionRot[9] = { 2, 1, 3, 0, 1, 3, 0, 0, 0 };
const float TransitionPos[9][3] = {
	{ 0, 0, 0 }, { -1, 0, 0 }, { -1, -1, 0 }, { -1, -2, 0 }, { 0, -2, 0 },
	{ 0, -3, 0 }, { -1, -3, 0 }, { -2, -3, 0 }, { -3, -3, 0 }
};
// TransitionIds[y][x], -1 = undefined; y rows of variable length (x < len)
const int TransitionIdsRow0[] = { 1, 2 };
const int TransitionIdsRow1[] = { -1, 3 };
const int TransitionIdsRow2[] = { 5, 4 };
const int TransitionIdsRow3[] = { 6, 7, 8, 9 };
const int *TransitionIds[4] = { TransitionIdsRow0, TransitionIdsRow1, TransitionIdsRow2, TransitionIdsRow3 };
const int TransitionIdsLen[4] = { 2, 2, 2, 4 };
const char *TransitionType[9] = { "CornerA", "CornerA", "Flat", "CornerA", "CornerB", "CornerB", "Flat", "Flat", "CornerB" };
const int TransitionNumBis[9] = { 5, 4, 2, 3, 7, 6, 0, 1, 8 };

// buildTransitionMatrix (script float ops): zero the translation, optional mirror
// (post-multiply scale [-1,1,1]), optional rotateZ (90*rot degrees), then translate to
// TransitionPos*cellSize + original position.
Matrix3M buildTransitionMatrix(const Matrix3M &mt, int transitionZone, float cellSize)
{
	Matrix3M copyMt = mt;
	float backupPos[3] = { copyMt.m[3][0], copyMt.m[3][1], copyMt.m[3][2] };
	copyMt.m[3][0] = copyMt.m[3][1] = copyMt.m[3][2] = 0.0f;

	if (TransitionScale[transitionZone])
	{
		// scale copyMt [-1,1,1]: post-multiply by diag(-1,1,1) -> negate column 0
		for (int i = 0; i < 4; ++i)
			copyMt.m[i][0] = -copyMt.m[i][0];
	}

	if (TransitionRot[transitionZone] != 0)
	{
		// rotateZ copyMt (90*rot): post-multiply by RotateZMatrix(degrees)
		double rad = (double)(90 * TransitionRot[transitionZone]) * 3.14159265358979323846 / 180.0;
		float c = (float)cos(rad);
		float s = (float)sin(rad);
		Matrix3M rz = Matrix3M::identity();
		rz.m[0][0] = c;
		rz.m[0][1] = s;
		rz.m[1][0] = -s;
		rz.m[1][1] = c;
		copyMt = copyMt * rz;
	}

	// translate copyMt (TransitionPos*cellSize + backupPos)
	copyMt.m[3][0] = TransitionPos[transitionZone][0] * cellSize + backupPos[0];
	copyMt.m[3][1] = TransitionPos[transitionZone][1] * cellSize + backupPos[1];
	copyMt.m[3][2] = TransitionPos[transitionZone][2] * cellSize + backupPos[2];
	return copyMt;
}

// Node world bbox center over the evaluated patch's control points (script node.center
// equivalent for the 160m cell classification).
bool nodeCenter(const SEvalPatch &ep, const Matrix3M &objectTM, float center[3])
{
	if (ep.Pm.Verts.empty()) return false;
	float bbMin[3] = { 0, 0, 0 }, bbMax[3] = { 0, 0, 0 };
	bool first = true;
	for (size_t i = 0; i < ep.Pm.Verts.size(); ++i)
	{
		Point3M v = { ep.Pm.Verts[i].Pos[0], ep.Pm.Verts[i].Pos[1], ep.Pm.Verts[i].Pos[2] };
		v = transformPoint(v, objectTM);
		float p[3] = { v.x, v.y, v.z };
		for (int a = 0; a < 3; ++a)
		{
			if (first || p[a] < bbMin[a]) bbMin[a] = p[a];
			if (first || p[a] > bbMax[a]) bbMax[a] = p[a];
		}
		first = false;
	}
	for (int a = 0; a < 3; ++a)
		center[a] = (bbMin[a] + bbMax[a]) * 0.5f;
	return true;
}

// ---------------------------------------------------------------------------------------------
// Ligo protocol driver.

// The zone and the mask of one brick (exportLigoBrick before it writes).
bool buildLigoBrick(const SEvalPatch &ep, const Matrix3M &objectTM,
    bool symmetry, int rotate, bool useBoundingBox, bool passable,
    const std::vector<std::pair<std::string, std::string> > &categories,
    const NLLIGO::CLigoConfig &config, SExportContext &ctx,
    SExportedZone &zone, std::string &err)
{
	// The zone
	if (!exportZoneToPatchInfo(ep, objectTM, 0, symmetry, rotate, config.CellSize, config.Snap, ctx, zone.Patches, err))
		return false;

	// The mask
	if (useBoundingBox)
	{
		buildSquareMask(zone.Patches, config.CellSize, zone.Mask, zone.MaskWidth, zone.MaskHeight);
	}
	else
	{
		if (!buildZoneMask(ep, objectTM, symmetry, config, zone.Mask, zone.MaskWidth, zone.MaskHeight, err))
			return false;
	}

	zone.Ligo = true;
	zone.ZoneId = 0;
	zone.Categories = categories;
	zone.Categories.push_back(std::pair<std::string, std::string>("passable", passable ? "yes" : "no"));
	return true;
}

// tokenize a filename base by '-'
void tokenize(const std::string &s, std::vector<std::string> &tokens)
{
	tokens.clear();
	std::string::size_type pos = 0;
	while (pos <= s.size())
	{
		std::string::size_type dash = s.find('-', pos);
		if (dash == std::string::npos)
		{
			tokens.push_back(s.substr(pos));
			break;
		}
		tokens.push_back(s.substr(pos, dash - pos));
		pos = dash + 1;
	}
}

/// The files of a brick are named after its name (<name>.zone, <name>.ligozone): a name that cannot name a file in the
/// output folders (NLMISC::CFile::isUsableFileName: the part of the file name the brick takes it from may be the name
/// of a Windows device) is an error of the brick, and it is not built
bool usableBrickName(const std::string &inputBase, const std::string &name, TZoneMessages &messages)
{
	std::string why;
	if (NLMISC::CFile::isUsableFileName(name + ".ligozone", &why))
		return true;
	messages.push_back(NLMISC::toString("ERROR: %s: the brick '%s' cannot name its files (%s): rename the file", inputBase.c_str(), name.c_str(), why.c_str()));
	return false;
}

} // namespace

void ligoTransitionCells(std::vector<STransitionCell> &cells)
{
	cells.assign(9, STransitionCell());
	for (int y = 0; y < 4; ++y)
	{
		for (int x = 0; x < TransitionIdsLen[y]; ++x)
		{
			const int id = TransitionIds[y][x];
			if (id < 1 || id > 9)
				continue;
			STransitionCell &cell = cells[id - 1];
			cell.X = x;
			cell.Y = y;
			cell.Brick = id - 1;
			cell.Type = TransitionType[id - 1];
		}
	}
}

TLigoProtocol ligoProtocol(const std::string &inputBase)
{
	std::vector<std::string> tokens;
	tokenize(inputBase, tokens);
	if (tokens.size() == 3 && tokens[0] == "zonematerial")
		return LigoMaterial;
	if (tokens.size() == 4 && tokens[0] == "zonetransition")
		return LigoTransition;
	if (tokens.size() == 2 && tokens[0] == "zonespecial")
		return LigoSpecial;
	return LigoNone;
}

int buildLigoZones(const std::string &inputBase, CScene &scene, const NLLIGO::CLigoConfig &config, const std::string &bankPath,
    std::vector<SExportedZone> &zones, TZoneMessages &messages)
{
	SExportContext ctx;
	ctx.BankPath = bankPath;

	std::vector<std::string> tokens;
	tokenize(inputBase, tokens);

	std::vector<SZoneNode> nodes;
	collectZoneNodes(scene, nodes);
	SNodeTMCache tmCache;

	if (tokens.size() == 3 && tokens[0] == "zonematerial")
	{
		// Single brick: the one patch the script selects (not frozen; a patch under an Edit Mesh is a mesh to it).
		std::vector<SZoneNode> sel;
		for (size_t i = 0; i < nodes.size(); ++i)
			if (nodes[i].Selected) sel.push_back(nodes[i]);
		if (sel.size() > 1)
		{
			messages.push_back(NLMISC::toString("ERROR: %s: multiple NelPatchMesh (%u), can't export", inputBase.c_str(), (uint)sel.size()));
			return 1;
		}
		if (sel.empty())
		{
			messages.push_back(NLMISC::toString("WARNING: %s: no NelPatchMesh to export", inputBase.c_str()));
			return 0;
		}
		CNodeImpl *node = sel[0].Node;
		SEvalPatch ep;
		std::string err;
		if (!evalNodePatch(node, ep, err))
		{
			messages.push_back(NLMISC::toString("ERROR: %s: %s", inputBase.c_str(), err.c_str()));
			return 1;
		}
		Matrix3M objectTM = getObjectTM(node, tmCache);
		bool symmetry = getScriptAppDataInt(node, NEL3D_APPDATA_ZONE_SYMMETRY, 0) != 0;
		int rotate = getScriptAppDataInt(node, NEL3D_APPDATA_ZONE_ROTATE, 0);
		bool useBB = getScriptAppDataInt(node, NEL3D_APPDATA_LIGO_USE_BOUNDINGBOX, 0) != 0;
		bool passable = hasScriptAppData(node, NEL3D_APPDATA_LIGO_PASSABLE);
		std::vector<std::pair<std::string, std::string> > cats;
		cats.push_back(std::pair<std::string, std::string>("zone", tokens[1] + "-" + tokens[2]));
		cats.push_back(std::pair<std::string, std::string>("material", tokens[1]));
		SExportedZone zone;
		zone.Name = tokens[1] + "-" + tokens[2];
		if (!usableBrickName(inputBase, zone.Name, messages))
			return 1;
		zone.Node = node;
		zone.Transformed = symmetry || rotate != 0;
		if (!buildLigoBrick(ep, objectTM, symmetry, rotate, useBB, passable, cats, config, ctx, zone, err))
		{
			messages.push_back(NLMISC::toString("ERROR: %s: %s", inputBase.c_str(), err.c_str()));
			return 1;
		}
		zones.push_back(zone);
		return 0;
	}
	else if (tokens.size() == 4 && tokens[0] == "zonetransition")
	{
		// Nine bricks from the transition scheme grid.
		int rc = 0;
		// Classify the patches the script selects on the grid.
		CNodeImpl *transitionZone[9] = { NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL };
		bool anySelected = false;
		for (size_t i = 0; i < nodes.size(); ++i)
		{
			if (!nodes[i].Selected) continue;
			anySelected = true;
			CNodeImpl *node = nodes[i].Node;
			SEvalPatch ep;
			std::string err;
			if (!evalNodePatch(node, ep, err))
			{
				messages.push_back(NLMISC::toString("ERROR: %s: %s", inputBase.c_str(), err.c_str()));
				return 1;
			}
			Matrix3M objectTM = getObjectTM(node, tmCache);
			float center[3];
			if (!nodeCenter(ep, objectTM, center))
			{
				messages.push_back(NLMISC::toString("ERROR: %s: empty patch", inputBase.c_str()));
				return 1;
			}
			int x = (int)(center[0] / config.CellSize);
			int y = (int)(center[1] / config.CellSize);
			if (y < 0 || y >= 4 || x < 0 || x >= TransitionIdsLen[y] || TransitionIds[y][x] < 0)
			{
				messages.push_back(NLMISC::toString("ERROR: %s: node '%s' is not at a transition scheme position (cell %d,%d)",
				    inputBase.c_str(), nodeNameOf(node).c_str(), x, y));
				return 1;
			}
			transitionZone[TransitionIds[y][x] - 1] = node;
		}
		for (int brick = 0; brick < 9; ++brick)
		{
			std::string zoneBaseName = tokens[1] + "-" + tokens[2] + "-" + tokens[3] + "-" + NLMISC::toString(brick);
			CNodeImpl *node = transitionZone[brick];
			if (!node) continue;
			if (!usableBrickName(inputBase, zoneBaseName, messages))
			{
				rc = 1;
				continue;
			}
			SEvalPatch ep;
			std::string err;
			if (!evalNodePatch(node, ep, err))
			{
				messages.push_back(NLMISC::toString("ERROR: %s: %s", zoneBaseName.c_str(), err.c_str()));
				rc = 1;
				continue;
			}
			// The transformed instance: node TM through the transition matrix; the appdata
			// symmetry/rotate the export script sets on the instance.
			Matrix3M nodeTM = getNodeTM(node, tmCache);
			Matrix3M instTM = buildTransitionMatrix(nodeTM, brick, config.CellSize);
			// objectTM = offset * instance node TM
			Matrix3M objectTM;
			{
				// re-derive the offset from the node, then compose with the transformed node TM
				// offsetTM * nodeTM == getObjectTM; extract offset by objectTM * inverse(nodeTM)
				Matrix3M objTM = getObjectTM(node, tmCache);
				Matrix3M offset = objTM * MAXSCENE::inverseNodeTM(node, tmCache);
				objectTM = offset * instTM;
			}
			bool symmetry = TransitionScale[brick];
			int rotate = TransitionRot[brick];
			bool useBB = getScriptAppDataInt(node, NEL3D_APPDATA_LIGO_USE_BOUNDINGBOX, 0) != 0;
			bool passable = hasScriptAppData(node, NEL3D_APPDATA_LIGO_PASSABLE);
			std::vector<std::pair<std::string, std::string> > cats;
			cats.push_back(std::pair<std::string, std::string>("zone", zoneBaseName));
			cats.push_back(std::pair<std::string, std::string>("transname", tokens[1] + "-" + tokens[2]));
			cats.push_back(std::pair<std::string, std::string>("transtype", TransitionType[brick]));
			cats.push_back(std::pair<std::string, std::string>("transnum", NLMISC::toString(TransitionNumBis[brick])));
			SExportedZone zone;
			zone.Name = zoneBaseName;
			zone.Node = node;
			zone.Transformed = true;
			zone.Brick = brick;
			if (!buildLigoBrick(ep, objectTM, symmetry, rotate, useBB, passable, cats, config, ctx, zone, err))
			{
				messages.push_back(NLMISC::toString("ERROR: %s: %s", zoneBaseName.c_str(), err.c_str()));
				rc = 1;
				continue;
			}
			zones.push_back(zone);
		}
		// no patch the script selects: nothing to export, as of a zonematerial file
		if (!anySelected)
			messages.push_back(NLMISC::toString("WARNING: %s: no NelPatchMesh to export", inputBase.c_str()));
		return rc;
	}
	else if (tokens.size() == 2 && tokens[0] == "zonespecial")
	{
		std::vector<SZoneNode> sel;
		for (size_t i = 0; i < nodes.size(); ++i)
			if (nodes[i].Selected) sel.push_back(nodes[i]);
		if (sel.size() > 1)
		{
			messages.push_back(NLMISC::toString("ERROR: %s: multiple NelPatchMesh (%u), can't export", inputBase.c_str(), (uint)sel.size()));
			return 1;
		}
		if (sel.empty())
		{
			messages.push_back(NLMISC::toString("WARNING: %s: no NelPatchMesh to export", inputBase.c_str()));
			return 0;
		}
		CNodeImpl *node = sel[0].Node;
		SEvalPatch ep;
		std::string err;
		if (!evalNodePatch(node, ep, err))
		{
			messages.push_back(NLMISC::toString("ERROR: %s: %s", inputBase.c_str(), err.c_str()));
			return 1;
		}
		Matrix3M objectTM = getObjectTM(node, tmCache);
		bool symmetry = getScriptAppDataInt(node, NEL3D_APPDATA_ZONE_SYMMETRY, 0) != 0;
		int rotate = getScriptAppDataInt(node, NEL3D_APPDATA_ZONE_ROTATE, 0);
		bool useBB = getScriptAppDataInt(node, NEL3D_APPDATA_LIGO_USE_BOUNDINGBOX, 0) != 0;
		bool passable = hasScriptAppData(node, NEL3D_APPDATA_LIGO_PASSABLE);
		std::vector<std::pair<std::string, std::string> > cats;
		cats.push_back(std::pair<std::string, std::string>("zone", tokens[1]));
		cats.push_back(std::pair<std::string, std::string>("material", "special"));
		SExportedZone zone;
		zone.Name = tokens[1];
		if (!usableBrickName(inputBase, zone.Name, messages))
			return 1;
		zone.Node = node;
		zone.Transformed = symmetry || rotate != 0;
		if (!buildLigoBrick(ep, objectTM, symmetry, rotate, useBB, passable, cats, config, ctx, zone, err))
		{
			messages.push_back(NLMISC::toString("ERROR: %s: %s", inputBase.c_str(), err.c_str()));
			return 1;
		}
		zones.push_back(zone);
		return 0;
	}

	// the ligo export script passes a file of another name over; the export, asked for its bricks, fails
	messages.push_back(TOOLARGS::notALigoBrick(inputBase));
	return 1;
}

// ---------------------------------------------------------------------------------------------
// Direct zone export (processes/zone, ExportRykolZone with findID).

bool zoneIdFromName(const std::string &name, int &zoneId)
{
	// Node name "NUM_AB..." split by '_': NameTab[1] = number, NameTab[2] = two letters.
	std::vector<std::string> parts;
	std::string::size_type pos = 0;
	while (pos <= name.size())
	{
		std::string::size_type us = name.find('_', pos);
		if (us == std::string::npos)
		{
			parts.push_back(name.substr(pos));
			break;
		}
		parts.push_back(name.substr(pos, us - pos));
		pos = us + 1;
	}
	if (parts.size() < 2 || parts[1].size() < 2) return false;
	char l1 = parts[1][0], l2 = parts[1][1];
	if (l1 < 'A' || l1 > 'Z' || l2 < 'A' || l2 > 'Z') return false;
	int num = 0;
	if (sscanf(parts[0].c_str(), "%d", &num) != 1) return false;
	int alphaSub = ((l1 - 'A') * 26 + (l2 - 'A' + 1)) - 1;
	zoneId = (num - 1) * 256 + alphaSub;
	return true;
}

int buildDirectZone(CScene &scene, const std::string &bankPath, int zoneIdOverride, SExportedZone &zone, TZoneMessages &messages)
{
	SExportContext ctx;
	ctx.BankPath = bankPath;

	std::vector<SZoneNode> nodes;
	collectZoneNodes(scene, nodes);
	SNodeTMCache tmCache;

	// a patch the export takes whose zone is not built (its error line says why)
	bool failed = false;
	for (size_t i = 0; i < nodes.size(); ++i)
	{
		CNodeImpl *node = nodes[i].Node;
		// the zone export script takes the first node of class RklPatch: a patch under an Edit Mesh is a mesh to it
		if (MAXSCENE::stackGivesMesh(*node)) continue;
		// ExportRykolZone: don't-export appdata check
		if (getScriptAppDataInt(node, NEL3D_APPDATA_DONOTEXPORT, 0)) continue;

		int zoneId = zoneIdOverride;
		if (zoneId < 0)
		{
			if (!zoneIdFromName(nodeNameOf(node), zoneId))
			{
				messages.push_back(NLMISC::toString("ERROR: cannot derive zone id from node name '%s'", nodeNameOf(node).c_str()));
				failed = true;
				continue;
			}
		}

		SEvalPatch ep;
		std::string err;
		if (!evalNodePatch(node, ep, err))
		{
			messages.push_back(NLMISC::toString("ERROR: node '%s': %s", nodeNameOf(node).c_str(), err.c_str()));
			failed = true;
			continue;
		}
		Matrix3M objectTM = getObjectTM(node, tmCache);
		bool symmetry = getScriptAppDataInt(node, NEL3D_APPDATA_ZONE_SYMMETRY, 0) != 0;
		int rotate = getScriptAppDataInt(node, NEL3D_APPDATA_ZONE_ROTATE, 0);
		std::vector<NL3D::CPatchInfo> patchinfo;
		if (!exportZoneToPatchInfo(ep, objectTM, zoneId, symmetry, rotate, 160.0f, 1.0f, ctx, patchinfo, err))
		{
			messages.push_back(NLMISC::toString("ERROR: node '%s': %s", nodeNameOf(node).c_str(), err.c_str()));
			failed = true;
			continue;
		}
		zone = SExportedZone();
		zone.Node = node;
		zone.ZoneId = zoneId;
		zone.Patches.swap(patchinfo);
		zone.Transformed = symmetry || rotate != 0;
		return 0;
	}
	// every patch the export takes failed (an error, its lines say why), or the file has none (nothing to export)
	if (failed)
		return 1;
	messages.push_back("WARNING: no zone found in project");
	return 3;
}

void collectPatchNodes(CScene &scene, std::vector<SPatchNode> &nodes)
{
	std::vector<SZoneNode> found;
	collectZoneNodes(scene, found);
	for (size_t i = 0; i < found.size(); ++i)
	{
		SPatchNode n;
		n.Node = found[i].Node;
		n.Frozen = found[i].Frozen;
		nodes.push_back(n);
	}
}

bool buildAuthoredPatches(CNodeImpl *node, sint32 zoneId, std::vector<NL3D::CPatchInfo> &patches, std::string &error)
{
	SEvalPatch ep;
	if (!evalNodePatch(node, ep, error))
		return false;
	SNodeTMCache tmCache;
	const Matrix3M objectTM = getObjectTM(node, tmCache);
	return buildPatchInfo(ep, objectTM, zoneId, patches, error);
}

bool patchNodeCenter(CNodeImpl *node, float center[3])
{
	SEvalPatch ep;
	std::string err;
	if (!evalNodePatch(node, ep, err))
		return false;
	SNodeTMCache tmCache;
	return nodeCenter(ep, getObjectTM(node, tmCache), center);
}

bool serialZone(NL3D::CZone &zone, std::vector<uint8> &bytes)
{
	NLMISC::CMemStream mem;
	nlassert(!mem.isReading());
	zone.serial(mem);
	if (mem.length() < 1) return false;
	bytes.assign(mem.buffer(), mem.buffer() + mem.length());
	return true;
}

} // namespace MAXZONE

/* end of file */
