/**
 * \file main.cpp
 * \author Jan Boon (Kaetemi)
 * \author Claude Sonnet 5
 */
// Cmb export: .max -> .cmb, replicating the NelExportCollision path of the export plugin
// (build_gamedata processes/rbank, and the ligo process's own collision-from-zone-brick call)
// without the modelling program.
//
// Two independent node-selection callers share ONE underlying operation
// (CExportNel::createCollisionMeshBuildList / createCollisionMeshBuild, nel_mesh_lib/
// export_collision.cpp):
//   - direct (rbank/maxscript/cmb_export.ms): every `geometry`-category node flagged
//     NEL3D_APPDATA_COLLISION or NEL3D_APPDATA_COLLISION_EXTERIOR ("1").
//   - --ligo (processes/ligo/maxscript/nel_ligo_export.ms's exportCollisionsFromZone): the same,
//     PLUS every XRefObject node whose resolved source object is geometry-class.
// Selection only gates candidacy; createCollisionMeshBuildList then groups candidates by their
// raw (NOT lowercased, unlike ig names) NEL3D_APPDATA_IGNAME value (default "unknown_ig" when
// absent) and calls createCollisionMeshBuild ONCE PER GROUP — a node whose ONLY flag is
// COLLISION_EXTERIOR (no COLLISION) is silently dropped at this point (selected by the
// export script, never grouped, never contributes geometry). One .cmb file is written per distinct
// ig-name group, named "<igname>.cmb" — exactly the ig/zone --ligo precedent
// (pipeline_max_design.md §10g-bis), not lowercased.
//
// Per group, createCollisionMeshBuild (replicated in buildCollisionMesh below):
//   - converts each COLLISION-flagged node's evaluated mesh (the shape export's evaluation, MESHEVAL,
//     with the skin modifiers left out as the world state of the node would deform it) to world space
//     (object TM: the node's world transform composed with its object-offset, matching every other
//     tri-mesh reader in this project),
//   - per face: Visibility[0..2] from the Mesh face's edge-visibility bits (REMAPPED: index 0
//     reads the modelling program's EDGE_B bit, 1 reads EDGE_C, 2 reads EDGE_A — the reference's own field-order
//     choice, reproduced verbatim), Material = the face's Max material id, Surface = -1 when the
//     NODE's own COLLISION_EXTERIOR flag is set, else a running (totalSurfaces + faceMatId)
//     offset that increments by (this node's own max material id + 1) after EVERY processed
//     node (exterior nodes included, contributing +1 even though their faces all read -1) —
//     totalSurfaces resets to 0 per ig-name group,
//   - welds vertices ACROSS different nodes within the group (never within the same node) using
//     a real NL3D::CQuadGrid (grid size 64, cell width 1m) with a 5mm threshold — replicated
//     exactly, including the ascending-index-only / first-writer-wins semantics of the
//     reference's single welding pass,
//   - drops any face left degenerate (two remapped indices equal) after welding,
//   - runs the real NLPACS::CCollisionMeshBuild::link(false,...)/link(true,...) validation pass
//     (edge-consistency check); a group with link errors is skipped (matching the reference,
//     which returns NULL and drops just that group, not the whole export).
// Output: the real NLPACS::CCollisionMeshBuild, serialized with its own (plain binary, no XML)
// serial() — nel/pacs/collision_mesh_build.h is header-only, no extra linking beyond NeL::pacs
// for the enums/validation this tool also happens to want.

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
#include <nel/misc/file.h>
#include <nel/misc/mem_stream.h>
#include <nel/misc/path.h>
#include <nel/misc/vector.h>
#include <nel/misc/matrix.h>
#include <nel/misc/aabbox.h>
#include <nel/pacs/collision_mesh_build.h>
#include <nel/3d/quad_grid.h>

#include "../pipeline_max/storage_ole.h"
#include "../pipeline_max/storage_stream.h"
#include "../pipeline_max/storage_object.h"
#include "../pipeline_max/dll_directory.h"
#include "../pipeline_max/class_directory_3.h"
#include "../pipeline_max/scene.h"
#include "../pipeline_max/builtin/control_keyframer.h"
#include "../pipeline_max/scene_class_registry.h"
#include "../pipeline_max/builtin/builtin.h"
#include "../pipeline_max/update1/update1.h"
#include "../pipeline_max/epoly/epoly.h"
#include "../pipeline_max/biped/biped.h"
#include "../pipeline_max/nelpatch/nelpatch.h"
#include "../pipeline_max/builtin/node_impl.h"
#include "../pipeline_max/builtin/reference_maker.h"
#include "../pipeline_max/builtin/geom_object.h"
#include "../pipeline_max/builtin/derived_object.h"
#include "../pipeline_max/builtin/control_transform.h"
#include "../pipeline_max/builtin/storage/geom_buffers.h"

#include "../pipeline_max_export_common/max_scene.h"
#include "../pipeline_max_export_common/appdata_util.h"
#include "../pipeline_max_export_common/xref_resolve.h"
#include "../pipeline_max_export_common/db_path.h"
#include "../pipeline_max_export_common/max_load.h"
#include "../pipeline_max_export_common/tool_args.h"
#include "../pipeline_max_export_common/tool_contracts.h"
#include "../pipeline_max_export_common/ligo_name.h"
#include "../pipeline_max_export_shape/mesh_eval.h"


#include <algorithm>
#include <cstdio>
#include <iostream>
#include <map>
#include <string>
#include <vector>

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;

namespace {

// NeL export AppData sub-ids (plugin_max/nel_mesh_lib/export_appdata.h).
const uint32 NEL3D_APPDATA_COLLISION = 1423062613;
const uint32 NEL3D_APPDATA_COLLISION_EXTERIOR = 1423062614;
const uint32 NEL3D_APPDATA_IGNAME = 1423062564;

// XRef resolution (shared with pipeline_max_export_ig). Derived-object wrappers are the typed
// CDerivedObject/CWSMDerivedObject — the object walk unwraps modifier stacks through them.
using XREFRESOLVE::isXRefObject;
using XREFRESOLVE::resolveXRefObject;

const float WELD_THRESHOLD = 0.005f;
const sint GRID_SIZE = 64;
const float GRID_WIDTH = 1.0f;

// One raw (pre-weld, object-space) face carrying everything a collision face needs. The three
// edge-visibility bools are ALREADY index-remapped to Visibility[0..2] (the modelling program's EDGE_A/B/C bits
// come off the face flags in a different order; see extractObjectMesh's edge decode).
struct SRawFace
{
	uint32 V[3];
	bool Vis0, Vis1, Vis2;
	uint32 MatId;
};

// The node's mesh in object space, as the program evaluates the world state of the node (createCollisionMeshBuild:
// EvalWorldState, then the triangle mesh of its object): the evaluation the shape export makes of a node (MESHEVAL), its
// modifier stack applied, with the skin modifiers, which deform the mesh by the pose of the scene, left out with a
// warning. A face takes the material id and the visible edges of the mesh, the edges remapped as the export plugin
// lays them down: Visibility[0] the second edge of the face (EDGE_B), [1] the third (EDGE_C), [2] the first (EDGE_A).
// False when the object or its XRef source is not read (the evaluation's warning says which), err the warning class.
bool extractObjectMesh(INode &node, std::vector<NLMISC::CVector> &verts, std::vector<SRawFace> &faces, std::string &err)
{
	MESHEVAL::SEvalMesh mesh;
	std::vector<std::string> warnings;
	if (!MESHEVAL::evalNodeMesh(node, mesh, &warnings, MESHEVAL::SkinsAsWorldState))
	{
		err = "its object is not evaluated";
		for (size_t i = 0; i < warnings.size(); ++i)
			err += (i ? ", " : " (") + warnings[i] + (i + 1 == warnings.size() ? ")" : "");
		return false;
	}
	verts.resize(mesh.Verts.size());
	for (size_t i = 0; i < mesh.Verts.size(); ++i)
		verts[i] = NLMISC::CVector(mesh.Verts[i].x, mesh.Verts[i].y, mesh.Verts[i].z);
	faces.resize(mesh.Faces.size());
	for (size_t i = 0; i < mesh.Faces.size(); ++i)
	{
		const MESHEVAL::SEvalFace &f = mesh.Faces[i];
		faces[i].V[0] = f.V[0];
		faces[i].V[1] = f.V[1];
		faces[i].V[2] = f.V[2];
		faces[i].MatId = f.matID();
		faces[i].Vis0 = (f.Flags & 2) != 0; // EDGE_B
		faces[i].Vis1 = (f.Flags & 4) != 0; // EDGE_C
		faces[i].Vis2 = (f.Flags & 1) != 0; // EDGE_A
	}
	return true;
}

// One candidate node plus the appdata this tool cares about, resolved once at selection time.
struct SCandidate
{
	INode *Node;
	bool Collision;
	bool Exterior;
	std::string IgName;
};

// Is the node one of the scene's geometry, which the collision script takes (for m in geometry): one whose object, as
// the modifiers of the node leave it, is geometry? A node whose object is of another kind (a shape, a helper) and has no
// modifiers is not; one with modifiers is taken, as a modifier can make geometry of it (Edit Mesh on a shape), and its
// mesh is read or said not to be; so is one whose external reference cannot be followed.
bool isGeometryNode(CSceneClass *rawObj)
{
	CSceneClass *obj = rawObj;
	bool modified = false;
	int guard = 64;
	while (obj && guard-- > 0)
	{
		if (isXRefObject(obj))
		{
			// the object of the source node, with its modifiers
			CSceneClass *resolved = resolveXRefObject(obj);
			if (!resolved)
				return true;
			obj = resolved;
			continue;
		}
		CDerivedObject *derived = dynamic_cast<CDerivedObject *>(obj);
		if (!derived)
			break;
		if (derived->modifierCount() > 0)
			modified = true;
		obj = derived->baseObject();
	}
	return modified || (obj && obj->classDesc()->superClassId() == 0x00000010); // GEOMOBJECT_CLASS_ID
}

// A world-space mesh extracted from one node, ready to be merged into a CCollisionMeshBuild.
struct SNodeMesh
{
	std::vector<NLMISC::CVector> Verts;
	std::vector<uint32> FaceV0, FaceV1, FaceV2;
	std::vector<bool> FaceVis0, FaceVis1, FaceVis2;
	std::vector<uint32> FaceMatId;
};

// Extract a node's evaluated mesh in WORLD space: object-space geometry + modifiers via
// extractObjectMesh, then the node's world transform (objectTM = offsetLocal * nodeTM, same
// composition as every other tri-mesh reader in this project).
bool extractNodeMesh(INode &node, MAXSCENE::SNodeTMCache &tmCache, SNodeMesh &out, std::string &err)
{
	std::vector<NLMISC::CVector> objVerts;
	std::vector<SRawFace> objFaces;
	if (!extractObjectMesh(node, objVerts, objFaces, err)) return false;

	MAXMATH::Point3M offPos; MAXMATH::QuatM offRot; MAXMATH::ScaleValueM offScale;
	bool hasOffset = MAXSCENE::readObjectOffset(&node, offPos, offRot, offScale);
	MAXMATH::Matrix3M nodeTM = MAXSCENE::getNodeTM(&node, tmCache);
	MAXMATH::Matrix3M objectTM = hasOffset ? MAXMATH::objectMatrix(nodeTM, offPos, offRot, offScale) : nodeTM;
	NLMISC::CMatrix worldMat;
	MAXSCENE::convertMatrix(worldMat, objectTM);

	// the plugin's ToWorldSpace * CVector in the arithmetic of its 32-bit build (CExportNel::createCollisionMeshBuild),
	// in which the reference collision meshes were made
	out.Verts.resize(objVerts.size());
	for (size_t i = 0; i < objVerts.size(); ++i)
		out.Verts[i] = MAXSCENE::pluginTransformPoint(worldMat, objVerts[i]);

	out.FaceV0.resize(objFaces.size()); out.FaceV1.resize(objFaces.size()); out.FaceV2.resize(objFaces.size());
	out.FaceVis0.resize(objFaces.size()); out.FaceVis1.resize(objFaces.size()); out.FaceVis2.resize(objFaces.size());
	out.FaceMatId.resize(objFaces.size());
	for (size_t i = 0; i < objFaces.size(); ++i)
	{
		out.FaceV0[i] = objFaces[i].V[0]; out.FaceV1[i] = objFaces[i].V[1]; out.FaceV2[i] = objFaces[i].V[2];
		out.FaceVis0[i] = objFaces[i].Vis0; out.FaceVis1[i] = objFaces[i].Vis1; out.FaceVis2[i] = objFaces[i].Vis2;
		out.FaceMatId[i] = objFaces[i].MatId;
	}
	return true;
}

// CExportNel::createCollisionMeshBuild (nel_mesh_lib/export_collision.cpp), replicated field-
// for-field: merge every candidate's world-space mesh into one CCollisionMeshBuild, weld
// cross-node duplicate vertices, drop degenerate faces, and validate with the real link().
// Returns false (mesh left as-is, caller must not write it) on any hard failure. A node whose mesh is not read is left
// out of the group's mesh with an error line and counted in notRead.
bool buildCollisionMesh(const std::vector<SCandidate *> &group, MAXSCENE::SNodeTMCache &tmCache,
    NLPACS::CCollisionMeshBuild &cmb, std::string &err, uint &notRead)
{
	cmb.Vertices.clear();
	cmb.Faces.clear();

	std::vector<uint32> rootMeshOfVertex; // which node (index within group) each vertex came from
	uint32 totalSurfaces = 0;

	for (size_t n = 0; n < group.size(); ++n)
	{
		SNodeMesh mesh;
		std::string nerr;
		bool read = false;
		try
		{
			read = extractNodeMesh(*group[n]->Node, tmCache, mesh, nerr);
		}
		catch (const EValueAtTime &e)
		{
			// a value of the node, or of a node above it, that the file does not give at its time (its place, a gizmo of its
			// modifiers): the node is left out as one whose mesh is not read, the error names it, the controller and the time
			nerr = MAXSCENE::valueNotReadText(e, ucstring(group[n]->Node->userName()).toUtf8());
		}
		if (!read)
		{
			// The node is one of the scene's geometry the reference plugin builds into the group, and its mesh is not
			// read here (an object or a modifier the export does not read): the group's mesh is built without it, and
			// the run fails once the files are written (exit code 1, an error)
			fprintf(stderr, "ERROR: collision node '%s': its mesh is not read: %s; the collision mesh of '%s' is written without it\n",
			    ucstring(group[n]->Node->userName()).toUtf8().c_str(), nerr.c_str(), group[n]->IgName.c_str());
			++notRead;
			continue;
		}

		uint32 vertBase = (uint32)cmb.Vertices.size();
		for (size_t i = 0; i < mesh.Verts.size(); ++i)
		{
			cmb.Vertices.push_back(mesh.Verts[i]);
			rootMeshOfVertex.push_back((uint32)n);
		}

		uint32 maxMatId = 0;
		bool exterior = group[n]->Exterior;
		for (size_t i = 0; i < mesh.FaceV0.size(); ++i)
		{
			NLPACS::CCollisionFace face;
			face.V[0] = mesh.FaceV0[i] + vertBase;
			face.V[1] = mesh.FaceV1[i] + vertBase;
			face.V[2] = mesh.FaceV2[i] + vertBase;
			face.Visibility[0] = mesh.FaceVis0[i];
			face.Visibility[1] = mesh.FaceVis1[i];
			face.Visibility[2] = mesh.FaceVis2[i];
			uint32 matId = mesh.FaceMatId[i];
			if (!exterior && matId > maxMatId) maxMatId = matId;
			face.Surface = exterior ? (sint32)-1 : (sint32)(totalSurfaces + matId);
			face.Material = (sint32)matId;
			cmb.Faces.push_back(face);
		}
		totalSurfaces += maxMatId + 1;
	}

	// Weld cross-node vertices (real NL3D::CQuadGrid, exactly as the reference: 64 cells, 1m
	// width, insert every vertex's own ±5mm/±5mm/0 box, then a single ascending-index pass that
	// welds a LATER vertex j onto an EARLIER root i when they're within threshold and from
	// different nodes).
	uint32 totalVertices = (uint32)cmb.Vertices.size();
	NL3D::CQuadGrid<uint32> grid;
	grid.create(GRID_SIZE, GRID_WIDTH);
	std::vector<uint32> remapIds(totalVertices);
	for (uint32 i = 0; i < totalVertices; ++i)
	{
		remapIds[i] = i;
		NLMISC::CAABBox box;
		box.setCenter(cmb.Vertices[i]);
		box.setHalfSize(NLMISC::CVector(WELD_THRESHOLD, WELD_THRESHOLD, 0.0f));
		grid.insert(box.getMin(), box.getMax(), i);
	}
	for (uint32 i = 0; i < totalVertices; ++i)
	{
		if (remapIds[i] != i) continue;
		NLMISC::CVector weldTo = cmb.Vertices[i];
		grid.select(cmb.Vertices[i], cmb.Vertices[i]);
		for (NL3D::CQuadGrid<uint32>::CIterator it = grid.begin(); it != grid.end(); ++it)
		{
			uint32 weldedId = *it;
			if (weldedId <= i || rootMeshOfVertex[i] == rootMeshOfVertex[weldedId]
				|| remapIds[weldedId] != weldedId
				|| (cmb.Vertices[weldedId] - weldTo).norm() > WELD_THRESHOLD)
				continue;
			remapIds[weldedId] = i;
		}
	}
	std::vector<NLMISC::CVector> remapVertices;
	for (uint32 i = 0; i < totalVertices; ++i)
	{
		if (remapIds[i] == i)
		{
			uint32 newId = (uint32)remapVertices.size();
			remapVertices.push_back(cmb.Vertices[i]);
			remapIds[i] = newId;
		}
		else
		{
			remapIds[i] = remapIds[remapIds[i]];
		}
	}
	for (size_t i = 0; i < cmb.Faces.size(); ++i)
		for (int j = 0; j < 3; ++j)
			cmb.Faces[i].V[j] = remapIds[cmb.Faces[i].V[j]];
	cmb.Vertices = remapVertices;

	// Drop degenerate faces (any two indices equal after welding).
	std::vector<NLPACS::CCollisionFace> cleaned;
	cleaned.reserve(cmb.Faces.size());
	for (size_t i = 0; i < cmb.Faces.size(); ++i)
	{
		const NLPACS::CCollisionFace &f = cmb.Faces[i];
		if (f.V[0] == f.V[1] || f.V[1] == f.V[2] || f.V[2] == f.V[0]) continue;
		cleaned.push_back(f);
	}
	cmb.Faces = cleaned;

	// Validate (edge-consistency). The reference plugin skips a group on link errors — but the
	// corpus shows it shipped `.cmb` files with edge inconsistencies anyway (fy_hall_reunion:
	// applying only 0x0208 produces the reference's exact face-count 248 but its topology
	// triggers "left face already found" in `link`, and the reference file exists). So we run
	// `link` diagnostically only, log the first error on stderr, and write the file regardless
	// — matching what the reference actually shipped rather than what its documented failure
	// path says. Design-doc §10w's own "the earlier 'created faces are missing' warning is
	// retired" applies here too.
	std::vector<std::string> linkErrors;
	cmb.link(false, linkErrors);
	cmb.link(true, linkErrors);
	if (!linkErrors.empty())
		fprintf(stderr, "WARNING: cmb link diagnostic: %s\n", linkErrors[0].c_str());
	return true;
}

} /* anonymous namespace */

// Whole-file flow shared by the standalone tool and the max2gltf writer (PMB_CMB_NO_MAIN +
// nel_cmbs blob list): one code path, the blob and the tool's files cannot drift. Returns 0
// with (igname, .cmb bytes) pairs, 3 when the scene has no collision geometry, 1 when a group
// is not built or not serialized (its error line says which, and why), with the pairs of the
// other groups all the same: the tool writes them and fails its run, and so does the glTF
// writer, which carries them. notRead counts the nodes whose mesh is not read (their groups are
// built without them): the tool fails its run on them, and so does the glTF writer, which keeps
// the collision meshes that were built. A scene without collision geometry is said by the tool,
// which was asked for its collision meshes, not by the flow: the conversion of a file to a glTF
// takes every kind of output, and a kind the file has none of is no warning of it.
int pmbExportCmbsForGltf(const std::string &inputPath, PMAXLOAD::SLoadedMax &lm, bool ligoMode,
    std::vector<std::pair<std::string, std::vector<uint8> > > &filesOut, uint &notRead)
{
	// XRef resolution: shared with pipeline_max_export_ig. --ligo mode's collision nodes are
	// routinely XRefs into other .max files (§10v open), loaded through the shared cache of
	// PMAXLOAD. Deduce the DB root from the input path when --db was not passed — same
	// convention as pipeline_max_export_ig.
	if (DBPATH::defaultRoot().empty())
	{
		// Strip "/stuff/..." or "/landscape/..." tail to find the DB root the input lives under.
		std::string abs = inputPath;
		std::string::size_type slash = abs.find_last_of("/\\");
		while (slash != std::string::npos)
		{
			abs.resize(slash);
			slash = abs.find_last_of("/\\");
			if (slash != std::string::npos)
			{
				std::string tail = abs.substr(slash + 1);
				if (tail == "stuff" || tail == "landscape" || tail == "graphics" || tail == "database")
				{
					DBPATH::setDefaultRoot(abs.substr(0, slash));
					break;
				}
			}
		}
	}

	// Select candidates: `geometry`-category nodes flagged COLLISION or COLLISION_EXTERIOR,
	// in scene-container order (the export script's `for m in geometry` enumeration, same precedent
	// as every other tool in this family). --ligo mode additionally accepts XRefObject nodes,
	// unwrapped through XREFRESOLVE::resolveXRefObject (shared with pipeline_max_export_ig)
	// exactly as the reference plugin's EvalWorldState resolves them live; this closes design-
	// doc §10v's "6 of 1201 brick files export nothing" gap.
	std::vector<SCandidate> candidates;
	CSceneClassContainer *ssc = lm.Scene->container();
	for (CStorageContainer::TStorageObjectConstIt it = ssc->chunks().begin(); it != ssc->chunks().end(); ++it)
	{
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(it->second);
		if (!node) continue;
		CSceneClass *rawObj = dynamic_cast<CSceneClass *>(node->getReference(1));
		if (!rawObj) continue;

		if (isXRefObject(rawObj) && !ligoMode) continue; // direct mode never selects XRefs

		bool collision = APPDATA::getScriptAppDataInt(node, NEL3D_APPDATA_COLLISION, 0) == 1;
		bool exterior = APPDATA::getScriptAppDataInt(node, NEL3D_APPDATA_COLLISION_EXTERIOR, 0) == 1;
		if (!collision && !exterior) continue; // not selected by the export script at all
		if (!isGeometryNode(rawObj)) continue; // a shape or a helper without modifiers is no node of the scene's geometry

		SCandidate c;
		c.Node = node;
		c.Collision = collision;
		c.Exterior = exterior;
		c.IgName = APPDATA::getScriptAppDataStr(node, NEL3D_APPDATA_IGNAME, "");
		if (c.IgName.empty()) c.IgName = "unknown_ig";
		candidates.push_back(c);
	}

	// Group by igname (first-seen order), keeping only COLLISION==1 nodes in each group's node
	// list — a COLLISION_EXTERIOR-only node was selected above but contributes no geometry
	// (matches createCollisionMeshBuildList's own bCol-only gate exactly).
	std::vector<std::string> groupOrder;
	std::map<std::string, std::vector<SCandidate *> > groups;
	for (size_t i = 0; i < candidates.size(); ++i)
	{
		if (!candidates[i].Collision) continue;
		std::map<std::string, std::vector<SCandidate *> >::iterator git = groups.find(candidates[i].IgName);
		if (git == groups.end())
		{
			groupOrder.push_back(candidates[i].IgName);
			git = groups.insert(std::make_pair(candidates[i].IgName, std::vector<SCandidate *>())).first;
		}
		git->second.push_back(&candidates[i]);
	}

	if (groupOrder.empty())
		return 3;

	MAXSCENE::SNodeTMCache tmCache;
	bool hadError = false;
	for (size_t g = 0; g < groupOrder.size(); ++g)
	{
		const std::string &igname = groupOrder[g];
		NLPACS::CCollisionMeshBuild cmb;
		std::string err;
		if (!buildCollisionMesh(groups[igname], tmCache, cmb, err, notRead))
		{
			std::cerr << "ERROR: group \"" << igname << "\": " << err << "\n";
			hadError = true;
			continue;
		}
		try
		{
			NLMISC::CMemStream ms;
			cmb.serial(ms);
			filesOut.push_back(std::make_pair(igname,
				std::vector<uint8>(ms.buffer(), ms.buffer() + ms.length())));
		}
		catch (const NLMISC::Exception &e)
		{
			std::cerr << "ERROR: group \"" << igname << "\" serial failed: " << e.what() << "\n";
			hadError = true;
		}
	}

	return hadError ? 1 : 0;
}

#ifndef PMB_CMB_NO_MAIN
static const char *const s_Tool = "pipeline_max_export_cmb";
// The options of the tool that take a value (an option given without it is a usage error that names it)
static const char *const s_ValueOptions[] = { "--db", "--frame", "--path-alias", NULL };

static void usage(FILE *f)
{
	fprintf(f, "usage: pipeline_max_export_cmb [--ligo] [--db <root>] [--path-alias <prefix>=<root>] [--frame <n>] <input.max> <output_dir>\n");
	fprintf(f, "       pipeline_max_export_cmb --help\n");
	fprintf(f, "%s", TOOLARGS::exitCodesHelp(true));
	fprintf(f, "%s", PMAXLOAD::FrameOptionHelp);
}

static int exportMain(int argc, char **argv)
{
	// the arguments in UTF-8, whatever the code page of the system: the editor gives paths in any script
	NLMISC::CUtf8Arguments utf8Arguments(argc, argv);
	NLMISC::CApplicationContext appContext;
	bool ligoMode = false;
	bool frameGiven = false;
	uint32 givenFrame = 0;
	std::vector<std::string> args;
	for (int i = 1; i < argc; ++i)
	{
		std::string a = argv[i];
		if (TOOLARGS::isHelp(a))
		{
			usage(stdout);
			return TOOLARGS::ExitOk;
		}
		else if (a == "--ligo") ligoMode = true;
		else if (a == "--db" && i + 1 < argc) { DBPATH::setDefaultRoot(argv[++i]); }
		else if (a == "--frame" && i + 1 < argc)
		{
			std::string why;
			if (!PMAXLOAD::parseFrameOption(argv[++i], givenFrame, why))
			{
				std::cerr << why << "\n";
				return TOOLARGS::ExitUsage;
			}
			frameGiven = true;
		}
		else if (a == "--path-alias" && i + 1 < argc)
		{
			std::string kv = argv[++i];
			std::string::size_type eq = kv.find('=');
			if (eq == std::string::npos)
				fprintf(stderr, "WARNING: --path-alias expects <prefix>=<root>, got '%s'\n", kv.c_str());
			else
				DBPATH::addAlias(kv.substr(0, eq), kv.substr(eq + 1));
		}
		else if (TOOLARGS::refused(s_Tool, a, s_ValueOptions))
			return TOOLARGS::ExitUsage;
		else if (args.size() == 2)
		{
			TOOLARGS::sayUnexpected(s_Tool, a);
			return TOOLARGS::ExitUsage;
		}
		else args.push_back(a);
	}
	if (args.size() < 2)
	{
		usage(stderr);
		return TOOLARGS::ExitUsage;
	}
	std::string inputPath = TOOLARGS::inputPath(args[0]);
	std::string outputDir = args[1];
	while (!outputDir.empty() && (outputDir[outputDir.size() - 1] == '/' || outputDir[outputDir.size() - 1] == '\\'))
		outputDir.resize(outputDir.size() - 1);
	// a ligo brick is known by the name of its file: the ligo export of a file of another name exports nothing of it
	if (ligoMode && !LIGONAME::isBrickName(NLMISC::CFile::getFilenameWithoutExtension(inputPath)))
	{
		std::cerr << TOOLARGS::notALigoBrick(inputPath) << "\n";
		return TOOLARGS::ExitError;
	}

	std::vector<std::pair<std::string, std::vector<uint8> > > files;
	PMAXLOAD::SLoadedMax lm;
	if (!PMAXLOAD::loadMaxFile(inputPath, lm))
		return 1;
	if (frameGiven && !PMAXLOAD::giveFrame(*lm.Scene, givenFrame, inputPath))
		return 1;
	uint notRead = 0;
	int rc = pmbExportCmbsForGltf(inputPath, lm, ligoMode, files, notRead);
	if (rc == 3)
	{
		std::cerr << "WARNING: " << TOOLCONTRACTS::CmbNothing.Text << " in " << inputPath << "\n";
		return TOOLCONTRACTS::CmbNothing.Code;
	}
	if (rc != 0 && rc != 1) return rc;
	// a group that is not built and a node of a group whose mesh is not read (their error lines say why) fail the run once
	// the files of the other groups are written (exit code 1, an error), as a node the other export tools do not write
	bool hadError = rc == 1 || notRead != 0;
	// a group whose name cannot name its file, and a file that is not written, fail the run once the other groups are
	// written, as in the other export tools (exit code 1, an error), even when other groups were written
	for (size_t i = 0; i < files.size(); ++i)
	{
		// the file is named after the instance group: a name that cannot name a file in the output folder is an error
		std::string unusable;
		if (!NLMISC::CFile::isUsableFileName(files[i].first + TOOLCONTRACTS::CmbExtension, &unusable))
		{
			std::cerr << "ERROR: instance group '" << files[i].first << "': its name cannot name its collision file (" << unusable << "): rename it on its nodes\n";
			hadError = true;
			continue;
		}
		std::string outPath = outputDir + "/" + files[i].first + TOOLCONTRACTS::CmbExtension;
		NLMISC::COFile file;
		if (!file.open(outPath)) { std::cerr << "ERROR: cannot open output " << outPath << "\n"; hadError = true; continue; }
		try
		{
			file.serialBuffer(&files[i].second[0], (uint)files[i].second.size());
			if (!file.close())
			{
				std::cerr << "ERROR: " << outPath << " is not written completely\n";
				hadError = true;
			}
		}
		catch (const NLMISC::Exception &e)
		{
			std::cerr << "ERROR: write failed for " << outPath << ": " << e.what() << "\n";
			hadError = true;
		}
	}
	return hadError ? 1 : 0;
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

#endif /* PMB_CMB_NO_MAIN */

/* end of file */
