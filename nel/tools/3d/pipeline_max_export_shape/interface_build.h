/**
 * \file interface_build.h
 * \brief Interface-mesh border weld — the headless counterpart of
 * CExportNel::applyInterfaceToMeshBuild (plugin_max/nel_mesh_lib/export_mesh_interface.cpp).
 *
 * Nodes with NEL3D_APPDATA_INTERFACE_FILE name another .max whose meshes are flat border
 * polygons ("interfaces"). Every vertex of the exported mesh within
 * NEL3D_APPDATA_INTERFACE_THRESHOLD of an interface vertex (in world space) is border-welded, to the nearest interface
 * vertex of all the interfaces of the file (findWeld):
 *
 *  - The MRM bookkeeping is filled either way: CMeshBuild::Interfaces (the interface polygons
 *    in object space), InterfaceLinks (per-vertex interface/vertex ids), InterfaceVertexFlag,
 *    plus the CMeshMRMSkinned packed-vertex align of every linked vertex (the reference
 *    pack/unpack round-trip that snaps linked positions onto the packed grid so interface
 *    vertices agree across separately-exported meshes).
 *  - Normal correction, two variants gated by
 *    NEL3D_APPDATA_GET_INTERFACE_NORMAL_FROM_SCENE_OBJECTS (corpus: 1 on 265 of 286
 *    instances — the SCENE variant is dominant):
 *      0 → interface normals: welding corners snap POSITION to the interface vertex and take
 *          its polygon-edge normal (prev/next edge × polygon avg normal, normalized sum).
 *      1 → scene normals: for each welding corner, collect the faces of the scene (tree order from
 *          the scene root, evaluated world-space, of the nodes the sweep takes: sweepRule) sharing a
 *          smoothing group with the corner's face and having any vertex within threshold of the
 *          corner; the corner normal becomes the area-weighted sum of those face normals (positions
 *          do NOT snap).
 *
 * The interface .max resolves through DBPATH (authored "R:\graphics\..." form, ".max" appended
 * when the extension is missing); loaded scenes and their border polys are cached per path.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5
 */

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

#ifndef PIPELINE_MAX_EXPORT_SHAPE_INTERFACE_BUILD_H
#define PIPELINE_MAX_EXPORT_SHAPE_INTERFACE_BUILD_H

#include <nel/misc/types_nl.h>
#include <nel/misc/aabbox.h>
#include <nel/misc/matrix.h>
#include <nel/3d/mesh.h>

#include <vector>

#include "scene_lib.h"

namespace IFACEBUILD {

/// A vertex of an interface polygon: its position in world space and its normal, the normalised sum of the previous and
/// the next border edge crossed with the average normal of the polygon (export_mesh_interface.cpp CMeshInterfaceVertex)
struct SInterfaceVert
{
	NLMISC::CVector Pos;
	NLMISC::CVector Normal;
};

/// One interface polygon of an interface file: its border vertices in the order of the border (CMeshInterface)
struct SMeshInterface
{
	std::vector<SInterfaceVert> Verts;
	void buildBBox(NLMISC::CAABBox &dest) const;
};

/// The interface vertex a vertex at `pos` (world space) welds to: of the vertices of all the interfaces, the nearest one
/// whose distance to `pos` is below `threshold`; of two at the same distance, the one of the first interface, then the
/// first of that interface. Two vertices of an interface may be closer to each other than the threshold: a vertex on the
/// second welds to the second. False when no vertex is within the threshold. The distances in the plugin's arithmetic
/// (MAXSCENE::pluginNorm), compared as the plugin compares them (FindInterfaceWeld, export_mesh_interface.cpp).
bool findWeld(const std::vector<SMeshInterface> &interfaces, const NLMISC::CVector &pos, float threshold, uint &interfaceId,
    uint &vertexId);

/// The MRM bookkeeping of the weld (ApplyMeshInterfacesForMRM): the interfaces in object space on the build, and every
/// vertex that welds linked to its interface vertex (findWeld), flagged, and put through the packed-vertex round trip of
/// CMeshMRMSkinned. `toWorldMat` as for applyInterfaceToMeshBuild; InterfaceVertexFlag sized by the caller.
void applyForMRM(const std::vector<SMeshInterface> &interfaces, NL3D::CMesh::CMeshBuild &mbuild,
    const MAXSCENE::SPluginMatrix &toWorldMat, float threshold);

/// The normals of a weld without the scene (ApplyMeshInterfacesUsingInterfaceNormals): each corner whose vertex welds
/// (findWeld, from where the vertex is when its corner comes) takes the position and the normal of its interface vertex,
/// back in object space.
void applyUsingInterfaceNormals(const std::vector<SMeshInterface> &interfaces, NL3D::CMesh::CMeshBuild &mbuild,
    const MAXSCENE::SPluginMatrix &toWorldMat, float threshold);

/// What the scene-normals sweep does with a node
enum TSweepRule
{
	/// Its faces are taken
	SweepTaken,
	/// Its object converts to no triangle mesh: a light, a camera, the target of one, a space warp, a helper of the program
	SweepNoMesh,
	/// Left out: a Biped Object
	SweepBipedObject,
	/// Left out: a helper that is not renderable
	SweepHelperNotRenderable
};

/// The rule of the scene-normals sweep, the one of the export plugin (IsLeftOutOfSceneNormals, export_mesh_interface.cpp):
/// the sweep takes the faces of every node whose object converts to a triangle mesh, except a Biped Object
/// (PMAX_EXPORT_IDS::CLASSID_BIPED_OBJECT: a part of a biped, its center of mass, its footsteps) and a helper (by its
/// superclass) that is not renderable (CNodeImpl::isRenderable). Everything else is taken: a mesh flagged not to export, as a
/// file keeps the other side of a seam in it for its normals, a mesh that is not renderable, and a geometry whose transform
/// is that of a biped but whose object is another one. The object is the one at the bottom of the stack (XREFRESOLVE::baseObjectOf).
///
/// The rule says nothing of what the tools can evaluate: a node it takes whose faces they do not have is named in a warning of
/// the weld (applyUsingSceneNormals). A renderable helper of a class the program does not have is such a node, as the file does
/// not say whether it converts to a mesh.
TSweepRule sweepRule(PIPELINE::MAX::BUILTIN::INode &node);

/// The normals of a weld from the scene (ApplyMeshInterfacesUsingSceneNormals): each corner of the mesh of `node` whose vertex
/// welds (findWeld) takes the area-weighted normal of the faces of its scene, of the nodes sweepRule takes, that share a
/// smoothing group with its face and have a vertex within `threshold` of it; one without such a face keeps its normal. The nodes
/// the rule takes whose mesh or place is not evaluated (an object the tools do not build, a node linked under one whose
/// transform is not read) are left out, and named in one warning. A node linked under a part of a biped is where the part
/// stands at the time the scene is read at (BIPANIM::bipedPoseAt).
void applyUsingSceneNormals(PIPELINE::MAX::BUILTIN::INode &node, const std::vector<SMeshInterface> &interfaces,
    NL3D::CMesh::CMeshBuild &mbuild, const MAXSCENE::SPluginMatrix &toWorldMat, float threshold, SCENELIB::SNodeTMCache &tmCache);

/// Whether the node carries a (non-empty) interface file appdata.
bool useInterfaceMesh(PIPELINE::MAX::BUILTIN::INode &node);

/// Interface-weld world matrix per the reference call sites (export_mesh.cpp:1111): Identity
/// for skinned meshes (their VBs are already world space), else worldObjectTM * FromExportSpace
/// (maps the build's local/offset-space verts back to world). `newBasis`: the basis the mesh was built with
/// (MESHBUILD::buildMeshInterface), part of the export space it maps back from (export_mesh.cpp:1118-1122).
/// The product and the inverse are the plugin's (MAXSCENE::SPluginMatrix).
MAXSCENE::SPluginMatrix interfaceToWorldMat(PIPELINE::MAX::BUILTIN::INode &node,
    SCENELIB::SNodeTMCache &tmCache, bool skinned,
    const MAXSCENE::SPluginMatrix *newBasis = nullptr);

/// Apply the interface weld to a built CMeshBuild. `toWorldMat` maps the buildMesh's vertex
/// space to world (Identity for skinned meshes — their VBs are already world — else
/// worldObjectTM * Inverse(toExportSpace), same as the reference call sites). Reads the
/// interface file / threshold / scene-normals appdata off `node`; no-op when absent, warns
/// and skips on invalid threshold or unresolvable interface file. `tmCache` is the CURRENT
/// scene's TM cache (for the scene-normals variant's face sweep). Every matrix, vector and distance is computed in the
/// arithmetic of the plugin's 32-bit build (MAXSCENE::SPluginMatrix, pluginCross, pluginNorm, pluginNormed), the corners
/// of the faces of the scene as the modelling program transforms a point, and the candidate faces of a corner are those
/// of the plugin's quad grid in the order it selects them, which is the order their normals are added in.
void applyInterfaceToMeshBuild(PIPELINE::MAX::BUILTIN::INode &node,
    NL3D::CMesh::CMeshBuild &buildMesh,
    const MAXSCENE::SPluginMatrix &toWorldMat,
    SCENELIB::SNodeTMCache &tmCache);

/// Drop all cached interface scenes (per-process cache; call between files if memory matters).
void clearInterfaceCache();

} /* namespace IFACEBUILD */

#endif /* PIPELINE_MAX_EXPORT_SHAPE_INTERFACE_BUILD_H */

/* end of file */
