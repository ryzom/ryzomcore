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
//   - converts each COLLISION-flagged node's evaluated mesh to world space (object TM: the
//     node's world transform composed with its object-offset, matching every other tri-mesh
//     reader in this project),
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
#include "../pipeline_max_export_common/old_param_block.h"
#include "../pipeline_max_export_common/edit_mesh_mod.h"
#include "../pipeline_max_export_common/xref_resolve.h"
#include "../pipeline_max_export_common/parametric_mesh.h"
#include "../pipeline_max_export_common/spline_shape.h"
#include "../pipeline_max_export_common/spline_mesh.h"
#include "../pipeline_max_export_common/db_path.h"
#include "../pipeline_max_export_common/max_load.h"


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

// Constructor for the Edit Mesh created-faces path (see EDITMESH::applyEdits): a created SFace's
// FaceFlags carries matID in the high 16 bits and edge-visibility in the low bits, exactly the
// packing extractObjectMesh reads for base-mesh faces — decoded the same way here so a mesh with
// added Edit-Mesh topology exports its added faces with the right material + edge bits.
struct SRawFaceFromCreated
{
	SRawFace operator()(uint32 vBase, const EDITMESH::SFace &cf) const
	{
		SRawFace f;
		f.V[0] = cf.V[0] + vBase; f.V[1] = cf.V[1] + vBase; f.V[2] = cf.V[2] + vBase;
		f.MatId = cf.FaceFlags >> 16;
		f.Vis0 = (cf.FaceFlags & 2) != 0; // EDGE_B → Visibility[0]
		f.Vis1 = (cf.FaceFlags & 4) != 0; // EDGE_C → Visibility[1]
		f.Vis2 = (cf.FaceFlags & 1) != 0; // EDGE_A → Visibility[2]
		return f;
	}
};

struct SModOp
{
	int Type; // 0 = Edit Mesh, 1 = Mirror, 2 = XForm
	EDITMESH::SEdits Edits;
	MAXMATH::Matrix3M GizmoTM;
	MAXMATH::Matrix3M CtxTM;
	sint MirrorAxis;
	float MirrorOffset;
	bool MirrorCopy;
};

// Mirror modifier (mods.dlm (0xef92aa7c, 0x511bbe75)), ported from pipeline_max_export_ig.
void applyMirror(const SModOp &op, std::vector<NLMISC::CVector> &verts, std::vector<SRawFace> &faces)
{
	MAXMATH::Matrix3M objToGizmo = op.CtxTM * MAXMATH::inverseM3(op.GizmoTM);
	MAXMATH::Matrix3M gizmoToObj = MAXMATH::inverseM3(objToGizmo);
	static const float FLIPS[6][3] = {
		{ -1, 1, 1 }, { 1, -1, 1 }, { 1, 1, -1 }, { -1, -1, 1 }, { 1, -1, -1 }, { -1, 1, -1 }
	};
	const float *f = FLIPS[op.MirrorAxis >= 0 && op.MirrorAxis < 6 ? op.MirrorAxis : 0];
	uint32 nv = (uint32)verts.size(), nf = (uint32)faces.size();
	std::vector<NLMISC::CVector> mirrored(nv);
	#define M3_XFORM(M, ix, iy, iz, ox, oy, oz) \
		ox = (ix) * (M).m[0][0] + (iy) * (M).m[1][0] + (iz) * (M).m[2][0] + (M).m[3][0]; \
		oy = (ix) * (M).m[0][1] + (iy) * (M).m[1][1] + (iz) * (M).m[2][1] + (M).m[3][1]; \
		oz = (ix) * (M).m[0][2] + (iy) * (M).m[1][2] + (iz) * (M).m[2][2] + (M).m[3][2];
	for (uint32 i = 0; i < nv; ++i)
	{
		float gx, gy, gz, ox, oy, oz;
		M3_XFORM(objToGizmo, verts[i].x, verts[i].y, verts[i].z, gx, gy, gz)
		gx = gx * f[0] + (f[0] < 0 ? op.MirrorOffset : 0.0f);
		gy = gy * f[1] + (f[1] < 0 ? op.MirrorOffset : 0.0f);
		gz = gz * f[2] + (f[2] < 0 ? op.MirrorOffset : 0.0f);
		M3_XFORM(gizmoToObj, gx, gy, gz, ox, oy, oz)
		mirrored[i] = NLMISC::CVector(ox, oy, oz);
	}
	#undef M3_XFORM
	if (op.MirrorCopy)
	{
		verts.insert(verts.end(), mirrored.begin(), mirrored.end());
		for (uint32 i = 0; i < nf; ++i)
		{
			SRawFace t = faces[i];
			t.V[0] = faces[i].V[0] + nv; t.V[1] = faces[i].V[2] + nv; t.V[2] = faces[i].V[1] + nv;
			bool v0 = t.Vis0; t.Vis0 = t.Vis1; t.Vis1 = v0; // edge winding flip: (a,b,c)->(a,c,b)
			faces.push_back(t);
		}
	}
	else
	{
		verts.swap(mirrored);
		for (uint32 i = 0; i < nf; ++i)
		{
			std::swap(faces[i].V[1], faces[i].V[2]);
			bool v0 = faces[i].Vis0; faces[i].Vis0 = faces[i].Vis1; faces[i].Vis1 = v0;
		}
	}
}

// XForm modifier ((0x25215824, 0)): every vertex through its gizmo in the frame of its mod context,
// v * ctxTM * gizmo * ctxTM^-1, in the arithmetic of the shape export's evaluation (MESHEVAL's XForm), so that both
// exports put a vertex at the same place
void applyXForm(const SModOp &op, std::vector<NLMISC::CVector> &verts)
{
	const MAXMATH::Matrix3M full = op.CtxTM * op.GizmoTM * MAXMATH::inverseM3(op.CtxTM);
	for (size_t i = 0; i < verts.size(); ++i)
	{
		NLMISC::CVector &v = verts[i];
		const float x = v.x * full.m[0][0] + v.y * full.m[1][0] + v.z * full.m[2][0] + full.m[3][0];
		const float y = v.x * full.m[0][1] + v.y * full.m[1][1] + v.z * full.m[2][1] + full.m[3][1];
		const float z = v.x * full.m[0][2] + v.y * full.m[1][2] + v.z * full.m[2][2] + full.m[3][2];
		v.x = x;
		v.y = y;
		v.z = z;
	}
}

// Apply an Edit Mesh modifier's decoded edit-record to an object-space mesh; delegates to the
// shared EDITMESH::applyEdits (moves → face deletes → vert deletes with face reindexing →
// created verts appended → created faces appended). Cmb passes `appendCreatedFaces=true` because
// its `.cmb` output needs the added topology with the right matID + edge-visibility bits — via
// SRawFaceFromCreated (the field remap matches extractObjectMesh's base-mesh decode). Design-doc
// §10w corrected the created-verts/created-faces chunk-ID mapping (0x0130 verts, 0x0208/0x0210
// faces — the earlier "0x0210 = verts" reading was backwards); shared decode picks up that fix.
// Apply the 0x0220 per-face attribute-change records to the input face set (matID + edge
// visibility rewrites — the mechanism §10w and the earlier §10v had missed). Runs BEFORE the
// shared applyEdits sees the faces because that path is templated on the face type and can't
// reach into cmb-specific matID / edge-vis fields; the shared decode exposes the records via
// SEdits::FaceAttribs. Corpus signal that pinned this: `fy_hall_reunion`'s reference `.cmb` has
// matID 60/59/58/57 across its faces where the raw base mesh has matID 0 uniformly — 0x0220's
// (Values >> 5) & 0xFFFF reproduces the reference's matID column exactly on this file.
void applyFaceAttribs(const EDITMESH::SEdits &e, std::vector<SRawFace> &faces)
{
	for (uint i = 0; i < e.FaceAttribs.size(); ++i)
	{
		const EDITMESH::SFaceAttribChange &fa = e.FaceAttribs[i];
		if (fa.Index >= faces.size()) continue;
		SRawFace &f = faces[fa.Index];
		if (fa.applyMatId()) f.MatId = fa.matId();
		// Edge visibility bits — the mesh face records edge_A/B/C directly (extractObjectMesh
		// remapped them to Visibility[0..2] = (EDGE_B, EDGE_C, EDGE_A), see the field decode);
		// re-apply an update in the SAME mapping so the roundtrip stays consistent.
		if (fa.applyEdge(0)) f.Vis2 = fa.edgeVis(0); // EDGE_A → Visibility[2]
		if (fa.applyEdge(1)) f.Vis0 = fa.edgeVis(1); // EDGE_B → Visibility[0]
		if (fa.applyEdge(2)) f.Vis1 = fa.edgeVis(2); // EDGE_C → Visibility[1]
		// applyHidden: cmb output has no hidden concept; the reference collision extraction
		// doesn't consult it either. Ignore.
	}
}

void applyEditMeshEdits(const EDITMESH::SEdits &e, std::vector<NLMISC::CVector> &verts, std::vector<SRawFace> &faces, const std::string &nodeName)
{
	// Apply per-face attribute changes to the input face set first (matID / edge-vis rewrites
	// per 0x0220), then the shared moves/deletes/created-verts/created-faces sequence.
	applyFaceAttribs(e, faces);
	// facesMode=1: append 0x0208 created faces (base-topology). 0x0210 records are decoded but
	// deliberately not applied — they're map-1 texture-face records, not base faces.
	const uint notApplied = EDITMESH::applyEdits(e, verts, faces, SRawFaceFromCreated(), 1);
	if (notApplied)
		fprintf(stderr, "WARNING: mesh '%s' Edit Mesh has %u clone, face or vertex delete records on vertices the "
		                "evaluated mesh does not have or still uses; they are not applied\n",
		    nodeName.c_str(), notApplied);
}

// Extract one node's OBJECT-SPACE mesh, evaluating any Edit Mesh/Mirror modifier stack found on
// the way down (OSM/WSM Derived wrappers). Mirrors pipeline_max_export_ig's nodeWorldMesh chain
// walk, minus the final world-space transform (extractNodeMesh below handles that with the
// node's own TM, matching every other tri-mesh reader in this project).
bool extractObjectMesh(INode &node, CSceneClass *rawObj, std::vector<NLMISC::CVector> &verts,
	std::vector<SRawFace> &faces, std::string &err)
{
	std::vector<SModOp> opStack; // collected outermost-first
	CSceneClass *obj = rawObj;
	int guard = 16;
	while (obj && guard-- > 0)
	{
		// An XRef object anywhere in the walk goes on into the object of its source node, whose
		// modifiers are collected as those of the node (a nested XRef is the next step of the walk):
		// the object the export plugin evaluates. --ligo mode's collision nodes routinely land on
		// XRef sources; without this, ~6 of the 1201 brick files produced no output at all
		// (design-doc §10v). Shared with pipeline_max_export_ig via xref_resolve.h.
		if (isXRefObject(obj))
		{
			XREFRESOLVE::SSource source;
			if (!XREFRESOLVE::findSource(obj, source, err))
				return false;
			obj = source.Object;
			continue;
		}
		CDerivedObject *derived = dynamic_cast<CDerivedObject *>(obj);
		if (!derived) break;
		for (uint m = 0; m < derived->modifierCount(); ++m)
		{
			NLMISC::CClassId mcid = derived->modifier(m)->classDesc()->classId();
			CStorageContainer *app = derived->modApp(m);
			if (mcid == NLMISC::CClassId(0x00000050, 0x00000000)) // Edit Mesh
			{
				SModOp op;
				op.Type = 0;
				if (app && EDITMESH::readModApp(app, op.Edits))
					opStack.push_back(op);
			}
			else if (mcid == NLMISC::CClassId(0xef92aa7c, 0x511bbe75)) // Mirror
			{
				SModOp op;
				op.Type = 1;
				op.GizmoTM = MAXMATH::Matrix3M::identity();
				op.CtxTM = MAXMATH::Matrix3M::identity();
				op.MirrorAxis = 0;
				op.MirrorOffset = 0.0f;
				op.MirrorCopy = false;
				CReferenceMaker *mrm = dynamic_cast<CReferenceMaker *>(derived->modifier(m));
				for (uint r = 0; mrm && r < mrm->nbReferences(); ++r)
				{
					CSceneClass *ref = dynamic_cast<CSceneClass *>(mrm->getReference(r));
					if (!ref) continue;
					if (ref->classDesc()->superClassId() == 0x8)
					{
						std::map<sint32, OLDPBLOCK::SParam> params;
						OLDPBLOCK::readOldParamBlock(ref, params);
						op.MirrorAxis = (sint)OLDPBLOCK::paramInt(params, 0);
						op.MirrorCopy = OLDPBLOCK::paramInt(params, 1) != 0;
						op.MirrorOffset = OLDPBLOCK::paramFloat(params, 2);
					}
					else if (CControlPRS *prm = dynamic_cast<CControlPRS *>(ref))
					{
						MAXMATH::Point3M gp = MAXSCENE::posValueAtFileTime(dynamic_cast<CSceneClass *>(prm->positionController()));
						MAXMATH::QuatM gr = MAXSCENE::rotValueAtFileTime(dynamic_cast<CSceneClass *>(prm->rotationController()));
						MAXMATH::ScaleValueM gs = MAXSCENE::scaleValueAtFileTime(dynamic_cast<CSceneClass *>(prm->scaleController()));
						op.GizmoTM = MAXMATH::composePRS(gp, gr, gs);
					}
				}
				CDerivedObject::modAppContextTM(app, &op.CtxTM.m[0][0]);
				opStack.push_back(op);
			}
			else if (mcid == NLMISC::CClassId(0x25215824, 0x00000000)) // XForm
			{
				// the gizmo is the PRS among the modifier's references, over the mod-context TM of its mod app; its value at
				// the time of the file, as the matrices of the node (the export plugin evaluates the stack at its export time)
				SModOp op;
				op.Type = 2;
				op.GizmoTM = MAXMATH::Matrix3M::identity();
				op.CtxTM = MAXMATH::Matrix3M::identity();
				op.MirrorAxis = 0;
				op.MirrorOffset = 0.0f;
				op.MirrorCopy = false;
				CReferenceMaker *xrm = dynamic_cast<CReferenceMaker *>(derived->modifier(m));
				for (uint r = 0; xrm && r < xrm->nbReferences(); ++r)
				{
					if (CControlPRS *prs = dynamic_cast<CControlPRS *>(xrm->getReference(r)))
					{
						MAXMATH::Point3M gp = MAXSCENE::posValueAtFileTime(dynamic_cast<CSceneClass *>(prs->positionController()));
						MAXMATH::QuatM gr = MAXSCENE::rotValueAtFileTime(dynamic_cast<CSceneClass *>(prs->rotationController()));
						MAXMATH::ScaleValueM gs = MAXSCENE::scaleValueAtFileTime(dynamic_cast<CSceneClass *>(prs->scaleController()));
						op.GizmoTM = MAXMATH::composePRS(gp, gr, gs);
					}
				}
				CDerivedObject::modAppContextTM(app, &op.CtxTM.m[0][0]);
				opStack.push_back(op);
			}
			else if (mcid != NLMISC::CClassId(0x000f72b1, 0x00000000)) // UVW Map: geometry-neutral
			{
				fprintf(stderr, "WARNING: node '%s' has unhandled modifier %s; geometry evaluated without it\n",
					ucstring(node.userName()).toUtf8().c_str(), mcid.toString().c_str());
			}
		}
		CSceneClass *base = derived->baseObject();
		if (!base) break;
		obj = base;
	}
	if (!obj) { err = "no base object found"; return false; }

	// A spline under modifiers (an Edit Mesh over a SplineShape, as the source nodes of some XRef objects of the ligo
	// bricks are) is geometry once converted: the mesh of its closed curve with its cap, as the shape export builds it
	// (SPLINEMESH), which the modifiers below then edit
	const bool splineUnderModifiers = obj->classDesc()->superClassId() == 0x00000040 && !opStack.empty(); // SHAPE_CLASS_ID
	CGeomObject *geom = dynamic_cast<CGeomObject *>(obj);
	if (!geom && !splineUnderModifiers)
	{
		err = "base object is not a GeomObject (class " + obj->classDesc()->classId().toString()
		    + ", superclass " + NLMISC::toString(obj->classDesc()->superClassId()) + ")";
		return false;
	}
	NLMISC::CClassId baseCid = obj->classDesc()->classId();
	STORAGE::CGeomBuffers *gb = geom ? geom->geomBuffers() : nullptr;

	if (splineUnderModifiers)
	{
		// material id 0, the edges along the curves visible, those inside the caps not
		SPLINESHAPE::SShape shape;
		if (!SPLINESHAPE::decodeShapeObject(obj, shape))
		{
			err = "its spline (class " + baseCid.toString() + ") is not read";
			return false;
		}
		SPLINEMESH::SSplineMesh sm;
		if (!SPLINEMESH::buildSplineMesh(shape, shape.HaveSteps ? shape.Steps : 0, /*optimize*/ true, /*adaptive*/ false, sm))
		{
			err = "the mesh of its spline (class " + baseCid.toString() + ") is not built";
			return false;
		}
		if (sm.NestedCurves)
			fprintf(stderr, "WARNING: node '%s': its spline has %u closed curves inside others, which the modelling program caps "
			                "as holes; each is capped by itself\n",
			    ucstring(node.userName()).toUtf8().c_str(), sm.NestedCurves);
		verts = sm.Verts;
		faces.resize(sm.Faces.size());
		for (size_t i = 0; i < sm.Faces.size(); ++i)
		{
			faces[i].V[0] = sm.Faces[i].V[0];
			faces[i].V[1] = sm.Faces[i].V[1];
			faces[i].V[2] = sm.Faces[i].V[2];
			faces[i].MatId = 0;
			faces[i].Vis0 = (sm.Faces[i].EdgeVis & 2) != 0; // EDGE_B
			faces[i].Vis1 = (sm.Faces[i].EdgeVis & 4) != 0; // EDGE_C
			faces[i].Vis2 = (sm.Faces[i].EdgeVis & 1) != 0; // EDGE_A
		}
	}
	else if (gb && gb->triVertices() && gb->triFaces())
	{
		// EditableMesh path: tri buffers (0x0914 vertices / 0x0912 faces). Vis bits + matID pack
		// into the face's flags/smoothingGroups word (matID at high 16 bits).
		verts = *gb->triVertices();
		const std::vector<STORAGE::CGeomTriIndexInfo> &rf = *gb->triFaces();
		faces.resize(rf.size());
		for (size_t i = 0; i < rf.size(); ++i)
		{
			const STORAGE::CGeomTriIndexInfo &f = rf[i];
			faces[i].V[0] = f.a; faces[i].V[1] = f.b; faces[i].V[2] = f.c;
			uint32 faceFlags = f.smoothingGroups;
			faces[i].MatId = faceFlags >> 16;
			faces[i].Vis0 = (faceFlags & 2) != 0; // EDGE_B
			faces[i].Vis1 = (faceFlags & 4) != 0; // EDGE_C
			faces[i].Vis2 = (faceFlags & 1) != 0; // EDGE_A
		}
	}
	else if (gb && gb->polyVertices() && gb->polyFaces())
	{
		// EditablePoly path: poly buffers (0x0100 verts / 0x011a faces) triangulated via
		// CGeomObject::triangulatePolyFace, same code path shape's mesh_eval uses. Poly
		// triangulation subdivides the polygon interior with all-edges-visible (the export path
		// reads the low 3 bits only for shading, so all-visible is fine).
		const std::vector<STORAGE::CGeomPolyVertexInfo> &pv = *gb->polyVertices();
		const std::vector<STORAGE::CGeomPolyFaceInfo> &pf = *gb->polyFaces();
		verts.resize(pv.size());
		for (size_t i = 0; i < pv.size(); ++i)
			verts[i] = pv[i].v;
		std::vector<STORAGE::CGeomTriIndex> tris;
		for (size_t i = 0; i < pf.size(); ++i)
		{
			const STORAGE::CGeomPolyFaceInfo &face = pf[i];
			if (face.Vertices.size() < 3) continue;
			tris.clear();
			CGeomObject::triangulatePolyFace(tris, face);
			for (size_t t = 0; t < tris.size(); ++t)
			{
				SRawFace ff;
				ff.V[0] = tris[t].a; ff.V[1] = tris[t].b; ff.V[2] = tris[t].c;
				ff.MatId = (uint32)face.Material;
				ff.Vis0 = ff.Vis1 = ff.Vis2 = true;
				faces.push_back(ff);
			}
		}
	}
	else if (baseCid == PRIMMESH::CLASSID_BOX || baseCid == PRIMMESH::CLASSID_CYLINDER
	         || baseCid == PRIMMESH::CLASSID_SPHERE || baseCid == PRIMMESH::CLASSID_PLANE)
	{
		// Parametric primitive path: locate the ref-0 old-style ParamBlock (superclass 0x8),
		// drive PRIMMESH::buildParametricMesh for ground-truth-exact topology (see design doc
		// §10g's primitive dataset round). The material id of each face its generator gives it, as
		// the plugin takes the id of each face of the mesh the program converts the object to
		// (createCollisionMeshBuild: a cylinder's caps and side, a box's six sides); the edges the
		// primitive shows visible (a box and a plane hide the diagonals of their quads, a cylinder those
		// of its side quads and the spokes of its caps). Base collision nodes are frequently plain
		// Boxes with an Edit Mesh modifier stack on top (§10g), so the modifier evaluation pass below
		// still gets to run.
		CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(obj);
		CSceneClass *pblock = nullptr;
		for (uint r = 0; rm && r < rm->nbReferences(); ++r)
		{
			CSceneClass *ref = dynamic_cast<CSceneClass *>(rm->getReference(r));
			if (ref && ref->classDesc()->superClassId() == 0x8)
			{
				pblock = ref;
				break;
			}
		}
		if (!pblock) { err = "parametric primitive without ref-0 pblock"; return false; }
		std::map<sint32, OLDPBLOCK::SParam> params;
		OLDPBLOCK::readOldParamBlock(pblock, params);

		std::vector<NLMISC::CVector> pverts;
		std::vector<PRIMMESH::SPrimTri> ptris;
		if (!PRIMMESH::buildParametricMesh(baseCid, params, pverts, ptris))
		{
			err = "parametric primitive build failed";
			return false;
		}
		const std::string notBuilt = PRIMMESH::settingsNotBuilt(baseCid, params);
		if (!notBuilt.empty())
			fprintf(stderr, "WARNING: collision node '%s': settings of its primitive the export does not build, the mesh is built "
			                "without them: %s\n",
			    ucstring(node.userName()).toUtf8().c_str(), notBuilt.c_str());
		verts.swap(pverts);
		faces.resize(ptris.size());
		for (size_t i = 0; i < ptris.size(); ++i)
		{
			faces[i].V[0] = ptris[i].V[0];
			faces[i].V[1] = ptris[i].V[1];
			faces[i].V[2] = ptris[i].V[2];
			faces[i].MatId = ptris[i].MatId;
			faces[i].Vis0 = (ptris[i].HiddenEdges & 2) == 0; // EDGE_B
			faces[i].Vis1 = (ptris[i].HiddenEdges & 4) == 0; // EDGE_C
			faces[i].Vis2 = (ptris[i].HiddenEdges & 1) == 0; // EDGE_A
		}
	}
	else
	{
		err = "unsupported base object class " + baseCid.toString();
		return false;
	}

	// Apply modifier ops base-upward (opStack was collected outermost-first, so replay back to
	// front — mirrors pipeline_max_export_ig's nodeWorldMesh). Created verts and faces are
	// applied via the shared EDITMESH::applyEdits; §10v's "created geometry missing" warning is
	// retired — §10w decoded 0x0130/0x0208 and §10z-ter corrected 0x0210 (face-vertex remap, not
	// created map-1 faces) so the output carries all three.
	const char *dbgOps = getenv("PMB_DEBUG_MESH");
	// Empty string ("") = debug every collision node; otherwise match by exact node user name.
	bool dbgThis = dbgOps && (dbgOps[0] == 0 || ucstring(node.userName()).toUtf8() == dbgOps);
	if (dbgThis)
		fprintf(stderr, "DEBUG node %s base=%s stack of %u ops (outermost first)\n",
			ucstring(node.userName()).toUtf8().c_str(), obj->classDesc()->classId().toString().c_str(),
			(uint)opStack.size());
	for (uint i = (uint)opStack.size(); i > 0; --i)
	{
		if (dbgThis)
		{
			const SModOp &op = opStack[i - 1];
			if (op.Type == 0)
				fprintf(stderr, "  op[%u] EditMesh: moves=%u remap=%u attribs=%u createdV=%u createdF=%u delV=%u delF=%u\n",
					i - 1, (uint)op.Edits.Moves.size(), (uint)op.Edits.FaceRemap.size(),
					(uint)op.Edits.FaceAttribs.size(), (uint)op.Edits.CreatedVerts.size(),
					(uint)op.Edits.CreatedFacesA.size(), (uint)op.Edits.DelVerts.size(),
					(uint)op.Edits.DelFaces.size());
			else if (op.Type == 1)
				fprintf(stderr, "  op[%u] Mirror axis=%d offset=%g copy=%d\n",
					i - 1, op.MirrorAxis, op.MirrorOffset, op.MirrorCopy ? 1 : 0);
			else
				fprintf(stderr, "  op[%u] XForm\n", i - 1);
		}
		if (opStack[i - 1].Type == 0)
			applyEditMeshEdits(opStack[i - 1].Edits, verts, faces, ucstring(node.userName()).toUtf8());
		else if (opStack[i - 1].Type == 1)
			applyMirror(opStack[i - 1], verts, faces);
		else
			applyXForm(opStack[i - 1], verts);
		if (dbgThis)
			fprintf(stderr, "    -> %u verts, %u faces\n", (uint)verts.size(), (uint)faces.size());
	}
	return true;
}

// One candidate node plus the appdata this tool cares about, resolved once at selection time.
struct SCandidate
{
	INode *Node;
	CSceneClass *Obj; // raw object reference (node.getReference(1)); modifier stack unwrapped later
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
bool extractNodeMesh(INode &node, CSceneClass *rawObj, MAXSCENE::SNodeTMCache &tmCache, SNodeMesh &out, std::string &err)
{
	std::vector<NLMISC::CVector> objVerts;
	std::vector<SRawFace> objFaces;
	if (!extractObjectMesh(node, rawObj, objVerts, objFaces, err)) return false;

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
		if (!extractNodeMesh(*group[n]->Node, group[n]->Obj, tmCache, mesh, nerr))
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
		CSceneClass *obj = rawObj; // modifier stack (if any) is unwrapped in extractObjectMesh

		bool collision = APPDATA::getScriptAppDataInt(node, NEL3D_APPDATA_COLLISION, 0) == 1;
		bool exterior = APPDATA::getScriptAppDataInt(node, NEL3D_APPDATA_COLLISION_EXTERIOR, 0) == 1;
		if (!collision && !exterior) continue; // not selected by the export script at all
		if (!isGeometryNode(rawObj)) continue; // a shape or a helper without modifiers is no node of the scene's geometry

		SCandidate c;
		c.Node = node;
		c.Obj = obj;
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
static int exportMain(int argc, char **argv)
{
	// the arguments in UTF-8, whatever the code page of the system: the editor gives paths in any script
	NLMISC::CUtf8Arguments utf8Arguments(argc, argv);
	bool ligoMode = false;
	bool frameGiven = false;
	uint32 givenFrame = 0;
	std::vector<std::string> args;
	for (int i = 1; i < argc; ++i)
	{
		std::string a = argv[i];
		if (a == "--ligo") ligoMode = true;
		else if (a == "--db" && i + 1 < argc) { DBPATH::setDefaultRoot(argv[++i]); }
		else if (a == "--frame" && i + 1 < argc)
		{
			std::string why;
			if (!PMAXLOAD::parseFrameOption(argv[++i], givenFrame, why))
			{
				std::cerr << why << "\n";
				return 1;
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
		else args.push_back(a);
	}
	if (args.size() < 2)
	{
		std::cerr << "usage: pipeline_max_export_cmb [--ligo] [--db <root>] [--path-alias <prefix>=<root>] [--frame <n>] <input.max> <output_dir>\n";
		std::cerr << "exit codes: 0 ok, 1 error, 3 nothing to export (no output written)\n";
		std::cerr << PMAXLOAD::FrameOptionHelp;
		return 1;
	}
	std::string inputPath = args[0];
	std::string outputDir = args[1];
	while (!outputDir.empty() && (outputDir[outputDir.size() - 1] == '/' || outputDir[outputDir.size() - 1] == '\\'))
		outputDir.resize(outputDir.size() - 1);

	std::vector<std::pair<std::string, std::vector<uint8> > > files;
	PMAXLOAD::SLoadedMax lm;
	if (!PMAXLOAD::loadMaxFile(inputPath, lm))
		return 1;
	if (frameGiven && !PMAXLOAD::giveFrame(*lm.Scene, givenFrame, inputPath))
		return 1;
	uint notRead = 0;
	int rc = pmbExportCmbsForGltf(inputPath, lm, ligoMode, files, notRead);
	if (rc == 3)
		std::cerr << "WARNING: no collision geometry in " << inputPath << "\n";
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
		if (!NLMISC::CFile::isUsableFileName(files[i].first + ".cmb", &unusable))
		{
			std::cerr << "ERROR: instance group '" << files[i].first << "': its name cannot name its collision file (" << unusable << "): rename it on its nodes\n";
			hadError = true;
			continue;
		}
		std::string outPath = outputDir + "/" + files[i].first + ".cmb";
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
