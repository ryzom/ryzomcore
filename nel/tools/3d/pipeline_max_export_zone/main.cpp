/**
 * \file main.cpp
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5
 */
// Zone export: .max -> .zone / .ligozone, replicating the ExportRykolZone and NeLLigoExportZone
// paths of the export plugins (build_gamedata processes/zone and processes/ligo) without
// the modelling program.
//
// The ligo export script (processes/ligo/maxscript/nel_ligo_export.ms) classifies files by name:
//   zonematerial-<mat>-<cell>.max   -> one brick: select the single non-frozen RklPatch,
//                                      NeLLigoExportZone -> zones/<mat>-<cell>.zone +
//                                      zoneLigos/<mat>-<cell>.ligozone
//   zonetransition-<a>-<b>-<t>.max  -> nine bricks: each non-frozen RklPatch is classified on
//                                      the transition scheme grid by its cell position, then
//                                      exported through a mirrored/rotated/translated instance
//                                      transform with the symmetry/rotate appdata set
//   zonespecial-<name>.max          -> one brick, material "special"
// Frozen RklPatch nodes are boundary-repetition references, never exported (CNodeImpl::isFrozen; the
// selection is MAXSCENE::ligoSelectsPatch, which the instance group export shares). The direct zone process
// (processes/zone/maxscript/zone_export.ms, ExportRykolZone) exports the first RklPatch in
// scene order with the zone id derived from the node name (findID).
//
// The plugin side both paths share is RPatchMesh::exportZone (plugin_max/nel_patch_lib/
// rpo2nel.cpp): PatchMesh+RPatchMesh (+node object TM at the time of the file in the modelling program's float math) ->
// CPatchInfo[] -> optional CPatchInfo::transform (symmetry/rotate with the tile bank) ->
// CZone::build -> serial. This tool replicates the conversion on the storage-level data (see
// pipeline_max/nelpatch/) and links real NL3D/NLLIGO for everything downstream. NeL Edit Patch
// modifier stacks are evaluated from the modifier's per-node local data (final patch 0x1140 +
// RPatchMesh 0x4001 + vertex-mapper deltas 0x1130 applied against the base patch, replicating
// EditPatchData::Apply + EPVertMapper::UpdateAndApplyDeltas).
//
// The zones are built in memory by zone_export.cpp (library pipeline_max_export_zone_lib, which the
// NeL Material Editor shares to show the zones of a scene); this file writes them.
//
// The .zone is written as CZone::serial writes it, of its current version (5), which the reference export holds (the
// export plugin of 2004 wrote version 4, which differs only in the version byte itself — verified by roundtripping
// reference zones through the current serializer).

/*
 * Copyright (C) 2026  by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE.  If not, see
 * <http://www.gnu.org/licenses/>.
 */

#include <nel/misc/app_context.h>
#include <nel/misc/cmd_args.h>
#include <nel/misc/types_nl.h>

// MSVC 9.0 (VS2008) has no C99 snprintf; _snprintf is equivalent for our fixed-size formatting.
#if defined(_MSC_VER) && _MSC_VER < 1900
#define snprintf _snprintf
#endif
#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/o_xml.h>
#include <nel/misc/path.h>
#include <nel/misc/time_nl.h>

#include <nel/3d/register_3d.h>
#include <nel/3d/tile_bank.h>
#include <nel/3d/zone.h>
#include <nel/3d/zone_symmetrisation.h>

#include <nel/ligo/ligo_config.h>
#include <nel/ligo/zone_bank.h>

#include "../pipeline_max/storage_ole.h"

#include <algorithm>
#include <cerrno>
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

#include "../pipeline_max/builtin/builtin.h"
#include "../pipeline_max/update1/update1.h"
#include "../pipeline_max/epoly/epoly.h"
#include "../pipeline_max/biped/biped.h"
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
#include "../pipeline_max_export_common/tool_contracts.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;
using namespace PIPELINE::MAX::NELPATCH;
using namespace MAXMATH;

// Patch-state eval + RPO->CPatchInfo conversion: shared with the standalone zone painter (the
// debug modes, the survey and the viewing proxies below; the export itself is zone_export.cpp).
#include "../pipeline_max_export_common/patch_eval.h"

#include "zone_export.h"

static bool g_verbose = false;

// ---------------------------------------------------------------------------------------------
// Zone writing: as CZone::serial writes it (MAXZONE::serialZone), of its current version (5).

static bool writeZone(NL3D::CZone &zone, const std::string &path)
{
	std::vector<uint8> buf;
	if (!MAXZONE::serialZone(zone, buf)) return false;
	NLMISC::COFile f;
	if (!f.open(path)) return false;
	try
	{
		f.serialBuffer(nlVectorData(buf), (uint)buf.size());
	}
	catch (const NLMISC::Exception &e)
	{
		fprintf(stderr, "ERROR: writing %s: %s\n", path.c_str(), e.what());
		return false;
	}
	// the close writes what is buffered, and says in a warning when it cannot
	return f.close();
}

// ---------------------------------------------------------------------------------------------
// Ligozone: the CZoneBankElement categories protocol of NeLLigoExportZone.

static std::string toLowerAsciiStr(const std::string &s)
{
	std::string r = s;
	for (size_t i = 0; i < r.size(); ++i)
		if (r[i] >= 'A' && r[i] <= 'Z') r[i] = r[i] - 'A' + 'a';
	return r;
}

static bool writeLigozone(const std::vector<std::pair<std::string, std::string> > &categoriesIn,
                          const std::vector<bool> &mask, uint width, uint height,
                          const std::string &path)
{
	std::vector<std::pair<std::string, std::string> > categories = categoriesIn;

	// Is filled ?
	uint j;
	for (j = 0; j < mask.size(); ++j)
		if (!mask[j]) break;
	categories.push_back(std::pair<std::string, std::string>("filled", (j >= mask.size()) ? "yes" : "no"));
	categories.push_back(std::pair<std::string, std::string>("square", (width == height) ? "yes" : "no"));
	categories.push_back(std::pair<std::string, std::string>("size", NLMISC::toString("%dx%d", width, height)));

	NLLIGO::CZoneBankElement bankElm;
	bankElm.setMask(mask, (uint8)width, (uint8)height);
	for (j = 0; j < categories.size(); ++j)
		bankElm.addCategory(toLowerAsciiStr(categories[j].first), toLowerAsciiStr(categories[j].second));

	NLMISC::COFile outputLigoZone;
	if (!outputLigoZone.open(path)) return false;
	try
	{
		NLMISC::COXml outputXml;
		outputXml.init(&outputLigoZone);
		bankElm.serial(outputXml);
		outputXml.flush();
	}
	catch (const NLMISC::Exception &e)
	{
		fprintf(stderr, "ERROR: writing %s: %s\n", path.c_str(), e.what());
		return false;
	}
	// the close writes what is buffered, and says in a warning when it cannot
	return outputLigoZone.close();
}

static void printMessages(const MAXZONE::TZoneMessages &messages)
{
	for (size_t i = 0; i < messages.size(); ++i)
		fprintf(stderr, "%s\n", messages[i].c_str());
}

// ---------------------------------------------------------------------------------------------
// Ligo protocol driver: the bricks MAXZONE::buildLigoZones makes, written.

struct SLigoOutputs
{
	std::string ZonesDir;     // <out>/zones
	std::string ZoneLigosDir; // <out>/zoneligos
	// The paths of the files the flow began to write, each named before it is written: what the flow may have made
	// (a file it could not finish too), whatever else its folders hold
	std::vector<std::string> ZoneFiles;
	std::vector<std::string> ZoneLigoFiles;
	// Of those, the files the flow wrote in full, each named once it is written
	std::vector<std::string> WrittenZoneFiles;
	std::vector<std::string> WrittenZoneLigoFiles;
};

static bool writeLigoBrick(MAXZONE::SExportedZone &brick, SLigoOutputs &out, std::string &err)
{
	// The .zone
	NL3D::CZone zone;
	zone.build(0, brick.Patches, std::vector<NL3D::CBorderVertex>());
	std::string zonePath = out.ZonesDir + "/" + brick.Name + ".zone";
	out.ZoneFiles.push_back(zonePath);
	if (!writeZone(zone, zonePath))
	{
		err = "cannot write " + zonePath;
		return false;
	}
	out.WrittenZoneFiles.push_back(zonePath);

	// The .ligozone
	std::string ligozonePath = out.ZoneLigosDir + "/" + brick.Name + ".ligozone";
	out.ZoneLigoFiles.push_back(ligozonePath);
	if (!writeLigozone(brick.Categories, brick.Mask, brick.MaskWidth, brick.MaskHeight, ligozonePath))
	{
		err = "cannot write " + ligozonePath;
		return false;
	}
	out.WrittenZoneLigoFiles.push_back(ligozonePath);

	if (g_verbose) printf("OK %s (%s)\n", zonePath.c_str(), ligozonePath.c_str());
	return true;
}

static int exportLigoFile(const std::string &inputBase, CScene &scene, const NLLIGO::CLigoConfig &config,
    const std::string &bankPath, SLigoOutputs &out)
{
	std::vector<MAXZONE::SExportedZone> bricks;
	MAXZONE::TZoneMessages messages;
	int rc = MAXZONE::buildLigoZones(inputBase, scene, config, bankPath, bricks, messages);
	printMessages(messages);
	// a brick that is not written fails the file, the others are written (a transition names the brick)
	const bool transition = MAXZONE::ligoProtocol(inputBase) == MAXZONE::LigoTransition;
	for (size_t i = 0; i < bricks.size(); ++i)
	{
		std::string err;
		if (!writeLigoBrick(bricks[i], out, err))
		{
			fprintf(stderr, "ERROR: %s: %s\n", transition ? bricks[i].Name.c_str() : inputBase.c_str(), err.c_str());
			rc = 1;
			if (!transition)
				break;
		}
	}
	return rc;
}

// ---------------------------------------------------------------------------------------------
// Direct zone export (processes/zone, ExportRykolZone with findID): the zone MAXZONE::buildDirectZone
// makes, written.

static int exportDirectZone(const std::string &input, CScene &scene, const std::string &outPath, const std::string &bankPath, int zoneIdOverride)
{
	MAXZONE::SExportedZone exported;
	MAXZONE::TZoneMessages messages;
	int rc = MAXZONE::buildDirectZone(scene, bankPath, zoneIdOverride, exported, messages);
	// the line of a file without a zone, its last, names the file (the build does not know it)
	if (rc == TOOLCONTRACTS::ZoneNothing.Code && !messages.empty())
		messages.back() = std::string("WARNING: ") + TOOLCONTRACTS::ZoneNothing.Text + " " + input + ": no patch of the scene is exported as a zone";
	printMessages(messages);
	if (rc != 0)
		return rc;
	NL3D::CZone zone;
	zone.build(exported.ZoneId, exported.Patches, std::vector<NL3D::CBorderVertex>());
	if (!writeZone(zone, outPath))
	{
		fprintf(stderr, "ERROR: cannot write %s\n", outPath.c_str());
		return 1;
	}
	if (g_verbose) printf("OK %s (zone id %d)\n", outPath.c_str(), exported.ZoneId);
	return 0;
}

// ---------------------------------------------------------------------------------------------
// Debug: dump the RPatchMesh tile data of the exported node's patch 0..N.

static int dumpRpoTiles(CScene &scene, uint maxPatches)
{
	std::vector<SZoneNode> nodes;
	collectZoneNodes(scene, nodes);
	for (size_t i = 0; i < nodes.size(); ++i)
	{
		if (nodes[i].Frozen) continue;
		SEvalPatch ep;
		std::string err;
		if (!evalNodePatch(nodes[i].Node, ep, err)) { fprintf(stderr, "FAIL %s\n", err.c_str()); return 1; }
		for (uint p = 0; p < ep.Rp.Patches.size() && p < maxPatches; ++p)
		{
			const SRpoPatch &up = ep.Rp.Patches[p];
			printf("patch %u: %dx%d tiles\n", p, 1 << up.NbTilesU, 1 << up.NbTilesV);
			for (uint t = 0; t < up.Tiles.size(); ++t)
			{
				const SRpoTile &tl = up.Tiles[t];
				printf("  tile %u: num=%u flags=0x%04x noise=%u layers", t, tl.Num, tl.Flags, tl.Noise);
				for (int l = 0; l < 3; ++l)
					printf(" (%d,r%d)", tl.Layer[l].Tile, tl.Layer[l].Rotate);
				printf("\n");
			}
		}
		break;
	}
	return 0;
}

// Debug: inspect one patch of the first non-frozen node: vec ids + binds referencing them.
static int inspectPatch(CScene &scene, int patchIdx)
{
	std::vector<SZoneNode> nodes;
	collectZoneNodes(scene, nodes);
	for (size_t i = 0; i < nodes.size(); ++i)
	{
		if (nodes[i].Frozen) continue;
		SEvalPatch ep;
		std::string err;
		if (!evalNodePatch(nodes[i].Node, ep, err)) { fprintf(stderr, "FAIL %s\n", err.c_str()); return 1; }
		if ((size_t)patchIdx >= ep.Pm.Patches.size()) { fprintf(stderr, "patch out of range\n"); return 1; }
		const SPmPatch &p = ep.Pm.Patches[patchIdx];
		printf("patch %d: v=%d,%d,%d,%d\n", patchIdx, p.V[0], p.V[1], p.V[2], p.V[3]);
		for (int j = 0; j < 8; ++j)
		{
			const float *vv = ep.Pm.Vecs[p.Vec[j]].Pos;
			printf("  tan%d = vec %d: %.6f %.6f %.6f (%a %a %a)\n", j, p.Vec[j], vv[0], vv[1], vv[2], vv[0], vv[1], vv[2]);
		}
		for (int j = 0; j < 4; ++j)
		{
			const SPmEdge &e = ep.Pm.Edges[p.Edge[j]];
			printf("  edge%d = %d: v1=%d vec12=%d vec21=%d v2=%d npatches=%u\n", j, p.Edge[j], e.V1, e.Vec12, e.Vec21, e.V2, (uint)e.Patches.size());
		}
		for (size_t v = 0; v < ep.Rp.Verts.size(); ++v)
		{
			const SRpoVertexBind &b = ep.Rp.Verts[v];
			if (!b.Binded) continue;
			printf("  bind: vert %u type %u target patch %u edge %u prim %u B2/B/A/A2/T = %u %u %u %u %u\n",
				(uint)v, b.Type, b.Patch, b.Edge, b.PrimVert, b.Before2, b.Before, b.After, b.After2, b.T);
			// is any cache one of this patch's vecs?
			for (int j = 0; j < 8; ++j)
			{
				uint32 vid = (uint32)p.Vec[j];
				if (b.Before2 == vid || b.Before == vid || b.After == vid || b.After2 == vid || b.T == vid)
					printf("    ^ cache touches patch %d tan%d (vec %u)\n", patchIdx, j, vid);
			}
		}
		// full data of this patch's four corner vertices
		for (int j = 0; j < 4; ++j)
		{
			const SPmVert &vt = ep.Pm.Verts[p.V[j]];
			printf("  corner%d = vert %d flags %d pos %a %a %a\n", j, p.V[j], vt.Flags, vt.Pos[0], vt.Pos[1], vt.Pos[2]);
			for (size_t k = 0; k < vt.Vectors.size(); ++k)
			{
				sint32 vc = vt.Vectors[k];
				const SPmVec &vv = ep.Pm.Vecs[vc];
				printf("    vec %d flags %d vert %d pos %a %a %a\n", vc, vv.Flags, vv.Vert, vv.Pos[0], vv.Pos[1], vv.Pos[2]);
			}
		}
		// verts of this patch that are bind TARGETS (edge of this patch is some bind's target)
		for (size_t v = 0; v < ep.Rp.Verts.size(); ++v)
		{
			const SRpoVertexBind &b = ep.Rp.Verts[v];
			if (!b.Binded) continue;
			if ((int)b.Patch == patchIdx)
				printf("  bind target on this patch: vert %u edge %u\n", (uint)v, b.Edge);
		}
		return 0;
	}
	return 1;
}

// Debug: trace patch 0 geometry indices + binds of the first non-frozen node.
static int debugPatch0(CScene &scene)
{
	std::vector<SZoneNode> nodes;
	collectZoneNodes(scene, nodes);
	for (size_t i = 0; i < nodes.size(); ++i)
	{
		if (nodes[i].Frozen) continue;
		SEvalPatch ep;
		std::string err;
		CSceneClass *obj = dynamic_cast<CSceneClass *>(nodes[i].Node->getReference(1));
		// raw, without binding refresh:
		{
			// duplicate evalNodePatch without refresh
			SEvalPatch raw;
			CRklPatchObject *rpo = dynamic_cast<CRklPatchObject *>(obj);
			// go through modifier stack unwrap via evalNodePatch but disable refresh: quick hack —
			// call evalNodePatch then re-decode raw for comparison is complex; just print final.
		}
		if (!evalNodePatch(nodes[i].Node, ep, err)) { fprintf(stderr, "FAIL %s\n", err.c_str()); return 1; }
		const SPmPatch &p0 = ep.Pm.Patches[0];
		printf("patch0: v=%d,%d,%d,%d vec=%d,%d,%d,%d,%d,%d,%d,%d int=%d,%d,%d,%d edge=%d,%d,%d,%d flags=%d\n",
			p0.V[0], p0.V[1], p0.V[2], p0.V[3],
			p0.Vec[0], p0.Vec[1], p0.Vec[2], p0.Vec[3], p0.Vec[4], p0.Vec[5], p0.Vec[6], p0.Vec[7],
			p0.Interior[0], p0.Interior[1], p0.Interior[2], p0.Interior[3],
			p0.Edge[0], p0.Edge[1], p0.Edge[2], p0.Edge[3], p0.Flags);
		for (size_t v = 0; v < ep.Rp.Verts.size(); ++v)
		{
			const SRpoVertexBind &b = ep.Rp.Verts[v];
			if (!b.Binded) continue;
			printf("bind: vert %u type %u target patch %u edge %u prim %u before2/before/after/after2/T = %u %u %u %u %u\n",
				(uint)v, b.Type, b.Patch, b.Edge, b.PrimVert, b.Before2, b.Before, b.After, b.After2, b.T);
		}
		// which verts are on patch0's edges
		for (int e = 0; e < 4; ++e)
		{
			const SPmEdge &ed = ep.Pm.Edges[p0.Edge[e]];
			printf("patch0 edge%d (index %d): v1=%d vec12=%d vec21=%d v2=%d patches=%u\n", e, p0.Edge[e], ed.V1, ed.Vec12, ed.Vec21, ed.V2, (uint)ed.Patches.size());
		}
		return 0;
	}
	return 1;
}

// ---------------------------------------------------------------------------------------------
// Survey mode.

static int surveyFile(const std::string &inputBase, CScene &scene)
{
	std::vector<SZoneNode> nodes;
	collectZoneNodes(scene, nodes);
	uint unfrozen = 0;
	for (size_t i = 0; i < nodes.size(); ++i)
	{
		CNodeImpl *node = nodes[i].Node;
		SEvalPatch ep;
		std::string err;
		bool ok = evalNodePatch(node, ep, err);
		if (!nodes[i].Frozen) ++unfrozen;
		float center[3] = { 0, 0, 0 };
		if (ok)
			MAXZONE::patchNodeCenter(node, center);
		printf("  node '%s'%s: %s", ucstring(node->userName()).toUtf8().c_str(),
		       nodes[i].Frozen ? " FROZEN" : "", ok ? "ok" : ("FAIL " + err).c_str());
		if (ok)
			printf(" (%u patches, %u verts, center %.1f %.1f %.1f)",
			       (uint)ep.Pm.Patches.size(), (uint)ep.Pm.Verts.size(), center[0], center[1], center[2]);
		printf("\n");
	}
	printf("%s: %u rklpatch nodes, %u unfrozen\n", inputBase.c_str(), (uint)nodes.size(), unfrozen);
	return 0;
}

// ---------------------------------------------------------------------------------------------

// ---------------------------------------------------------------------------------------------
// Entry point for the max2gltf writer (this file compiled with PMB_ZONE_NO_MAIN — see
// pmb_zone_gltf.h): the standalone --ligo flow into a private temp dir, every produced file
// handed back as (relative name, bytes) for the glTF's nel_zones blob list, plus the authored
// patch sets (buildPatchInfo pre-transform, world space) for the tessellated nel_proxy viewing
// meshes. The blob is authoritative; the proxy is visualization only.

#include "pmb_zone_gltf.h"

#ifdef NL_OS_WINDOWS
#include <process.h>
#define PMB_ZONE_GETPID _getpid
#else
#include <unistd.h>
#define PMB_ZONE_GETPID getpid
#endif

// The folder of one run of the flow: made new for the run (the system makes a folder only when nothing of its name
// exists, so a folder an earlier run left under the same process number is never taken), it holds what the run writes,
// and it is removed when the run ends, whatever way it ends. A fault of it is an error that says the path and the remedy.

static void pmbRunFolderFault(const char *what, const std::string &path, const std::string &reason, const char *remedy)
{
	fprintf(stderr, "ERROR: ligo zone flow: cannot %s %s%s%s: %s\n", what, path.c_str(),
	    reason.empty() ? "" : " - ", reason.c_str(), remedy);
}

static const char *const s_PmbMakeFolderRemedy = "set TEMP to a folder that exists and that this account can write to";
static const char *const s_PmbRemoveFolderRemedy = "close what holds it (a file of it in use, another program writing in it) and delete it by hand";

static bool pmbMakeFolder(const std::string &path)
{
	if (NLMISC::CFile::createDirectory(path))
		return true;
	const int error = errno;
	pmbRunFolderFault("create", path, error ? strerror(error) : "", s_PmbMakeFolderRemedy);
	return false;
}

static bool pmbMakeRunFolder(std::string &folder)
{
	const std::string root = NLMISC::CPath::getTemporaryDirectory();
	const uint processId = (uint)PMB_ZONE_GETPID();
	const uint seconds = (uint)NLMISC::CTime::getSecondsSince1970();
	const uint maxTries = 16;
	for (uint i = 0; i < maxTries; ++i)
	{
		folder = root + NLMISC::toString("pipeline_max_export_gltf_zone.%u.%u.%u", processId, seconds, i);
		if (NLMISC::CFile::createDirectory(folder))
			return true;
		const int error = errno;
		// a folder of that name exists: it is not this run's, the next name is tried
		if (!NLMISC::CFile::isExists(folder))
		{
			pmbRunFolderFault("create", folder, error ? strerror(error) : "", s_PmbMakeFolderRemedy);
			return false;
		}
	}
	fprintf(stderr, "ERROR: ligo zone flow: cannot create a folder of its own in %s: the %u names of the form "
	                "pipeline_max_export_gltf_zone.%u.%u.<n> are taken: delete the folders pipeline_max_export_gltf_zone.* "
	                "there, which earlier runs left\n",
	    root.c_str(), maxTries, processId, seconds);
	return false;
}

// What the run began to write, and then its folders, removed; every fault is said, the rest is still removed
static bool pmbRemoveRunFolder(const std::string &folder, const SLigoOutputs &out)
{
	bool removed = true;
	std::vector<std::string> files = out.ZoneFiles;
	files.insert(files.end(), out.ZoneLigoFiles.begin(), out.ZoneLigoFiles.end());
	for (size_t i = 0; i < files.size(); ++i)
	{
		// (a name written twice is there once)
		if (NLMISC::CFile::isExists(files[i]) && !NLMISC::CFile::deleteFile(files[i]))
		{
			pmbRunFolderFault("remove", files[i], std::string(), s_PmbRemoveFolderRemedy);
			removed = false;
		}
	}
	const std::string *folders[3] = { &out.ZonesDir, &out.ZoneLigosDir, &folder };
	for (size_t i = 0; i < 3; ++i)
	{
		if (!folders[i]->empty() && NLMISC::CFile::isExists(*folders[i]) && !NLMISC::CFile::deleteDirectory(*folders[i]))
		{
			pmbRunFolderFault("remove", *folders[i], std::string(), s_PmbRemoveFolderRemedy);
			removed = false;
		}
	}
	return removed;
}

// The files the run wrote, read back and named by their place under its folder, in the order of their names
static bool pmbCollectFiles(std::vector<std::string> paths, const std::string &relPrefix,
    std::vector<std::pair<std::string, std::vector<uint8> > > &filesOut)
{
	std::sort(paths.begin(), paths.end());
	paths.erase(std::unique(paths.begin(), paths.end()), paths.end());
	for (size_t i = 0; i < paths.size(); ++i)
	{
		NLMISC::CIFile f;
		if (!f.open(paths[i]))
		{
			pmbRunFolderFault("read back the file it wrote,", paths[i], std::string(),
			    "check that no other program deletes or locks files of the temporary folder");
			return false;
		}
		std::vector<uint8> bytes(f.getFileSize());
		if (!bytes.empty())
			f.serialBuffer(&bytes[0], (uint)bytes.size());
		f.close();
		filesOut.push_back(std::make_pair(relPrefix + NLMISC::CFile::getFilename(paths[i]), bytes));
	}
	return true;
}

int pmbExportZonesForGltf(const std::string &maxPath, PMAXLOAD::SLoadedMax &lm,
                          const std::string &bankPath,
                          float cellSize, float snap,
                          std::vector<std::pair<std::string, std::vector<uint8> > > &filesOut,
                          std::vector<SPmbZoneProxy> *proxiesOut)
{
	// Ligo protocol names only (same filename dispatch as exportLigoFile)
	std::string inputBase = NLMISC::CFile::getFilenameWithoutExtension(maxPath);
	if (MAXZONE::ligoProtocol(inputBase) == MAXZONE::LigoNone)
		return 0;

	NL3D::registerSerial3d(); // internally guarded

	CScene &scene = *lm.Scene;

	// Authored patch sets for the viewing proxies — every RklPatch node as the artist sees it
	// (frozen ones are the neighbor-reference bricks; flagged so viewers can dim them)
	if (proxiesOut)
	{
		std::vector<SZoneNode> nodes;
		collectZoneNodes(scene, nodes);
		SNodeTMCache tmCache;
		for (size_t i = 0; i < nodes.size(); ++i)
		{
			SEvalPatch ep;
			std::string err;
			if (!evalNodePatch(nodes[i].Node, ep, err))
			{
				fprintf(stderr, "WARNING: zone proxy '%s': %s\n",
				        ucstring(nodes[i].Node->userName()).toUtf8().c_str(), err.c_str());
				continue;
			}
			Matrix3M objectTM = getObjectTM(nodes[i].Node, tmCache);
			SPmbZoneProxy proxy;
			proxy.NodeName = ucstring(nodes[i].Node->userName()).toUtf8();
			proxy.Frozen = nodes[i].Frozen;
			if (!buildPatchInfo(ep, objectTM, 0, proxy.Patches, err))
			{
				fprintf(stderr, "WARNING: zone proxy '%s': %s\n", proxy.NodeName.c_str(), err.c_str());
				continue;
			}
			proxiesOut->push_back(proxy);
		}
	}

	// The ligo flow into a folder of this run's own, collected back as blobs: the files the flow wrote, and no others
	std::string tmpDir;
	if (!pmbMakeRunFolder(tmpDir))
		return -2;
	NLLIGO::CLigoConfig config;
	config.CellSize = cellSize;
	config.Snap = snap;
	SLigoOutputs out;
	out.ZonesDir = tmpDir + "/zones";
	out.ZoneLigosDir = tmpDir + "/zoneligos";
	// 0 the flow made its files, -1 it refused the file or did not write a file of it (with the files it wrote all the
	// same, as the tool writes them; its error lines say which, and why), -2 a folder of the run could not be made or
	// removed, or a file the run wrote could not be read back
	int result = 0;
	std::vector<std::pair<std::string, std::vector<uint8> > > files;
	try
	{
		if (!pmbMakeFolder(out.ZonesDir) || !pmbMakeFolder(out.ZoneLigosDir))
			result = -2;
		else
		{
			if (exportLigoFile(inputBase, scene, config, bankPath, out) != 0)
				result = -1;
			if (!pmbCollectFiles(out.WrittenZoneFiles, "zones/", files) || !pmbCollectFiles(out.WrittenZoneLigoFiles, "zoneligos/", files))
				result = -2;
		}
	}
	catch (...)
	{
		pmbRemoveRunFolder(tmpDir, out);
		throw;
	}
	if (!pmbRemoveRunFolder(tmpDir, out))
		result = -2;
	if (result == -2)
		return result;
	filesOut.insert(filesOut.end(), files.begin(), files.end());
	return result == -1 ? -1 : (int)filesOut.size();
}

#ifndef PMB_ZONE_NO_MAIN
static const char *const s_Tool = "pipeline_max_export_zone";
// The options of the tool that take a value (an option given without it is a usage error that names it)
static const char *const s_ValueOptions[] = { "--frame", "--inspect", "--ligo", "--zone", "--bank", "--cellsize", "--snap", "--zoneid", NULL };

static void usage(FILE *f)
{
	fprintf(f, "usage: pipeline_max_export_zone [--ligo <outdir> | --zone <out.zone> | --survey | --dump-tiles | --debug-patch0 | --inspect <n>]\n"
	           "                                [--bank <bank.smallbank>] [--cellsize 160] [--snap 1]\n"
	           "                                [--zoneid N] [--frame <n>] [--verbose] <input.max>\n"
	           "       pipeline_max_export_zone --help\n"
	           "--ligo: NeLLigoExportZone protocol by input filename (zonematerial/zonetransition/\n"
	           "        zonespecial), writing <outdir>/zones/*.zone + <outdir>/zoneligos/*.ligozone\n"
	           "--zone: ExportRykolZone protocol (zone id from the node name unless --zoneid)\n"
	           "--survey, --dump-tiles, --debug-patch0, --inspect <n>: what the patches of the file hold, nothing written\n");
	fprintf(f, "%s", TOOLARGS::exitCodesHelp(true));
	fputs(PMAXLOAD::FrameOptionHelp, f);
}

static int exportMain(int argc, char **argv)
{
	// the arguments in UTF-8, whatever the code page of the system: the editor gives paths in any script
	NLMISC::CUtf8Arguments utf8Arguments(argc, argv);
	NLMISC::CApplicationContext appContext;
	// Parse args
	std::string input;
	std::string ligoOut;
	std::string zoneOut;
	std::string bankPath;
	float cellSize = 160.0f;
	float snap = 1.0f;
	int zoneIdOverride = -1;
	bool survey = false;
	bool dumpTiles = false;
	bool debugP0 = false;
	int inspectIdx = -1;
	bool frameGiven = false;
	uint32 givenFrame = 0;

	for (int i = 1; i < argc; ++i)
	{
		std::string arg = argv[i];
		if (TOOLARGS::isHelp(arg))
		{
			usage(stdout);
			return TOOLARGS::ExitOk;
		}
		if (arg == "--frame" && i + 1 < argc)
		{
			std::string why;
			if (!PMAXLOAD::parseFrameOption(argv[++i], givenFrame, why))
			{
				fprintf(stderr, "%s\n", why.c_str());
				return TOOLARGS::ExitUsage;
			}
			frameGiven = true;
			continue;
		}
		if (arg == "--verbose") g_verbose = true;
		else if (arg == "--survey") survey = true;
		else if (arg == "--dump-tiles") dumpTiles = true;
		else if (arg == "--debug-patch0") dumpTiles = false, survey = false, debugP0 = true;
		else if (arg == "--inspect" && i + 1 < argc) NLMISC::fromString(argv[++i], inspectIdx);
		else if (arg == "--ligo" && i + 1 < argc) ligoOut = argv[++i];
		else if (arg == "--zone" && i + 1 < argc) zoneOut = argv[++i];
		else if (arg == "--bank" && i + 1 < argc) bankPath = argv[++i];
		else if (arg == "--cellsize" && i + 1 < argc) NLMISC::fromString(argv[++i], cellSize);
		else if (arg == "--snap" && i + 1 < argc) NLMISC::fromString(argv[++i], snap);
		else if (arg == "--zoneid" && i + 1 < argc) NLMISC::fromString(argv[++i], zoneIdOverride);
		else if (arg[0] == '-')
		{
			// every argument that starts with '-' is an option of the tool
			if (!TOOLARGS::refused(s_Tool, arg, s_ValueOptions))
				TOOLARGS::sayUnknown(s_Tool, arg);
			return TOOLARGS::ExitUsage;
		}
		else if (!input.empty())
		{
			TOOLARGS::sayUnexpected(s_Tool, arg);
			return TOOLARGS::ExitUsage;
		}
		else input = arg;
	}
	if (input.empty() || (ligoOut.empty() && zoneOut.empty() && !survey && !dumpTiles && !debugP0 && inspectIdx < 0))
	{
		usage(stderr);
		return TOOLARGS::ExitUsage;
	}
	if (!ligoOut.empty() && !zoneOut.empty())
	{
		fprintf(stderr, "ERROR: --ligo and --zone are two exports of a file: give one (%s --help lists what it takes)\n", s_Tool);
		return TOOLARGS::ExitUsage;
	}
	input = TOOLARGS::inputPath(input);
	// a ligo brick is known by the name of its file: the ligo export of a file of another name exports nothing of it
	if (!ligoOut.empty() && MAXZONE::ligoProtocol(NLMISC::CFile::getFilenameWithoutExtension(input)) == MAXZONE::LigoNone)
	{
		fprintf(stderr, "%s\n", TOOLARGS::notALigoBrick(input).c_str());
		return TOOLARGS::ExitError;
	}

	NL3D::registerSerial3d();

	// Load the max file
	CStorageOleIn in;
	if (!in.open(input)) { fprintf(stderr, "ERROR: not an OLE compound file: %s\n", input.c_str()); return 1; }

	CSceneClassRegistry reg;
	CBuiltin::registerClasses(&reg);
	UPDATE1::CUpdate1::registerClasses(&reg);
	EPOLY::CEPoly::registerClasses(&reg);
	BIPED::CBiped::registerClasses(&reg);
	NELPATCH::CNelPatch::registerClasses(&reg);

	CDllDirectory dll;
	CClassDirectory3 cd(&dll);
	CScene scene(&reg, &dll, &cd);
	{
		std::vector<uint8> b;
		if (!in.readStream("DllDirectory", b)) { fprintf(stderr, "ERROR: no DllDirectory stream\n"); return 1; }
		{ CStorageStream st(b); dll.serial(st); }
		dll.parse(VersionUnknown);
	}
	{
		std::vector<uint8> b;
		if (!in.readStream("ClassDirectory3", b)) { fprintf(stderr, "ERROR: no ClassDirectory3 stream\n"); return 1; }
		{ CStorageStream st(b); cd.serial(st); }
		cd.parse(VersionUnknown);
	}
	{
		std::vector<uint8> b;
		if (!in.readStream("Scene", b)) { fprintf(stderr, "ERROR: no Scene stream\n"); return 1; }
		{ CStorageStream st(b); scene.serial(st); }
		scene.parse(VersionUnknown);
	}
	// the time the file was saved at, which the readers of the scene ask it for
	{
		std::vector<uint8> b;
		const bool hasConfig = in.readStream("Config", b);
		scene.readFileTime(hasConfig ? &b : NULL);
	}
	if (frameGiven && !PMAXLOAD::giveFrame(scene, givenFrame, input)) return 1;

	std::string inputBase = NLMISC::CFile::getFilenameWithoutExtension(input);

	int rc = 0;
	if (inspectIdx >= 0)
	{
		rc = inspectPatch(scene, inspectIdx);
	}
	else if (debugP0)
	{
		rc = debugPatch0(scene);
	}
	else if (dumpTiles)
	{
		rc = dumpRpoTiles(scene, 2);
	}
	else if (survey)
	{
		rc = surveyFile(inputBase, scene);
	}
	else if (!ligoOut.empty())
	{
		NLLIGO::CLigoConfig config;
		config.CellSize = cellSize;
		config.Snap = snap;
		SLigoOutputs out;
		out.ZonesDir = ligoOut + "/zones";
		out.ZoneLigosDir = ligoOut + "/zoneligos";
		NLMISC::CFile::createDirectoryTree(out.ZonesDir);
		NLMISC::CFile::createDirectoryTree(out.ZoneLigosDir);
		rc = exportLigoFile(inputBase, scene, config, bankPath, out);
	}
	else
	{
		rc = exportDirectZone(input, scene, zoneOut, bankPath, zoneIdOverride);
	}

	return rc;
}
// A value of the scene that the file does not give at the time it was saved at fails the run with its error, which names the
// controller and the time, and the node where the reader knows it (PIPELINE::MAX::BUILTIN::EValueAtTime), rather than an
// output made of a value of another time
int main(int argc, char **argv)
{
	try
	{
		return exportMain(argc, argv);
	}
	catch (const PIPELINE::MAX::BUILTIN::EValueAtTime &e)
	{
		fprintf(stderr, "ERROR: %s; nothing more of the file is written\n", e.what());
		return 1;
	}
}

#endif /* PMB_ZONE_NO_MAIN */

/* end of file */

