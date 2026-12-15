/**
 * \file mesh_build.h
 * \brief CMeshBuild / CMeshBaseBuild construction from the evaluated Max mesh — the headless
 * counterpart of CExportNel::buildBaseMeshInterface + buildMeshInterface (plugin_max/
 * nel_mesh_lib/export_mesh.cpp), including the Max buildRenderNormals smoothing-group normal
 * computation and the per-corner UV/color extraction with material channel remapping.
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

#ifndef PIPELINE_MAX_EXPORT_SHAPE_MESH_BUILD_H
#define PIPELINE_MAX_EXPORT_SHAPE_MESH_BUILD_H

#include <nel/misc/types_nl.h>
#include <nel/3d/mesh.h>
#include <nel/3d/mrm_parameters.h>

#include "scene_lib.h"
#include "mesh_eval.h"
#include "material_build.h"

namespace MESHBUILD {

using namespace SCENELIB;

// buildBaseMeshInterface replication: flags, materials, default transformation.
void buildBaseMeshInterface(NL3D::CMeshBase::CMeshBaseBuild &buildMesh, MATBUILD::SMaxMeshBaseBuild &maxBaseBuild,
                            INode &node, SNodeTMCache &tmCache, const MAXMATH::Matrix3M &nodeBasis,
                            bool exportLighting);

// The normal of each corner of the faces of a mesh in its object space, before the export matrix: the face normal for
// a face without smoothing groups, else the normal its smoothing groups take at the vertex (the angle-weighted sum of
// the normals of the faces of the vertex whose groups are linked to the face's by shared bits, through any number of
// faces). 3 floats a corner, face by face (the normals buildMeshInterface transforms).
void localCornerNormals(const MESHEVAL::SEvalMesh &mesh, std::vector<float> &out);

// The point and normal transforms of the export plugin's 32-bit build, in which the reference exports were made: the
// NeL functions it calls (NLMISC::CMatrix * CVector, CMatrix::invert through CMatrix::slowInvert33, CPlane * CMatrix,
// CVector::normalize) compiled with their expressions evaluated in double precision and each assignment to a float
// rounding once, where the same NeL code built for 64 bits rounds every operation. NeL is not changed: these follow
// it in the arithmetic of that build.

// The plugin's CMatrix * CVector of a matrix that has a rotation part: each coordinate the dot product of the point
// with a row of the 3x3 in double precision, rounded, then plus the translation when the matrix has one, rounded
NLMISC::CVector pluginTransformPoint(const NLMISC::CMatrix &m, const NLMISC::CVector &v);

// The 3x3 of the inverse of a matrix as the plugin's CMatrix::slowInvert33 makes it: a[i][j] is the entry a(i+1)(j+1)
struct SPluginInverse33
{
	float a[3][3];
};
void pluginInverse33(const NLMISC::CMatrix &m, SPluginInverse33 &inv);

// A normal through the inverse as the plugin turns it: CPlane(n, 0) * inverse, getNormal, normalize
NLMISC::CVector pluginTransformNormal(const SPluginInverse33 &inv, const float n[3]);

// buildMeshInterface replication over the evaluated mesh. Vertices land in the node-offset
// local space (objectToLocal) for plain meshes, or in WORLD space (objectTM) when `skinned` —
// the reference exports skinned meshes in world space (export_mesh.cpp:671); the runtime
// deforms them by the skin weights, not the node transform.
//
// `morphFinalSpace` non-NULL = build a MORPH TARGET (reference getBSMeshBuild →
// createMeshBuild(..., masterNodeMat, isMorphTarget=true)): the non-skinned export space gets
// the caller's finalSpace right-multiplied — `toExportSpace = objectToLocal * finalSpace`, the
// reference's literal composition (export_mesh.cpp:725). For a skinned source node, finalSpace
// = the SOURCE node's NodeTM, which lands the target in the source's world frame
// (objectToLocal·nodeTM == objectTM for the source itself — why the reference's non-skinned
// formula + finalSpace equals the skinned world space on the base mesh).
//
// `newBasis` non-NULL = the reference's newBasis (export_mesh.cpp:649, :725): the non-skinned export space gets it
// left-multiplied, `toExportSpace = newBasis * objectToLocal * finalSpace`. The mesh of a LOD node is built so, with
// the basis lodNodeBasis gives, in the space of the node that holds the LOD list. A skinned mesh is in world space
// and takes no basis, as in the reference.
// Radial normals as the reference builds them: a face in a smoothing group 29 to 32 whose row RadialNormal28..31
// names a pivot node takes at each corner the direction from the pivot to the vertex (in object space, summed over
// the radial groups of the face and normalized). A name no node has keeps the group radial around the origin of the
// object, with a warning. A name several nodes have takes the nearest of them to the node (the translations of the
// transforms, in world space), with a warning that says which.
void buildMeshInterface(const MESHEVAL::SEvalMesh &mesh, NL3D::CMesh::CMeshBuild &buildMesh,
    const NL3D::CMeshBase::CMeshBaseBuild &buildBaseMesh,
    const MATBUILD::SMaxMeshBaseBuild &maxBaseBuild,
    INode &node, SNodeTMCache &tmCache, bool skinned = false,
    const NLMISC::CMatrix *morphFinalSpace = nullptr,
    const NLMISC::CMatrix *newBasis = nullptr);

// The basis of the mesh of a LOD node of a multi-LOD shape, as the reference exporter plugin computes it
// (export_mesh.cpp:283-297, :1351-1358): the mesh of every slot is in the space of the node that holds the LOD list,
// which the game places the shape with. That is inverse(parent) * the LOD node's local matrix, where parent is the
// default transform of the node with the list, the position, the rotation and the scale of the decomposition of its
// local matrix composed again (position * rotation * scale, buildNeLMatrix of the reference), or, when the node with
// the list is skinned, the LOD node's own node matrix.
NLMISC::CMatrix lodNodeBasis(INode &lodNode, INode &lister, SNodeTMCache &tmCache, bool listerSkinned);
// The same from the matrices it is made of: the LOD node's local matrix (to its parent) and its node matrix (world),
// and the position, rotation and scale of the default transform of the node with the list.
NLMISC::CMatrix lodNodeBasis(const NLMISC::CMatrix &lodLocal, const NLMISC::CMatrix &lodNodeTM, const NLMISC::CVector &listerScale,
    const NLMISC::CQuat &listerRot, const NLMISC::CVector &listerPos, bool listerSkinned);

// The index of the nearest of candidates, given as their squared distances (the first of those at the least distance
// when several are at it); \a tied: how many others are at that same distance. 0 for none.
size_t nearestOfSquaredDistances(const std::vector<double> &squared, uint &tied);

// buildMRMParameters replication (appdata-driven).
void buildMRMParameters(CSceneClass *node, NL3D::CMRMParameters &params);

// A coarse mesh slot (the Coarse mesh switch of a LOD node) is drawn by the coarse mesh manager, which takes
// meshes of one vertex format. As the reference exporter plugin does, such a slot is built without skin, never
// as MRM, and in that format.
bool isCoarseMeshSlot(CSceneClass *node);
// The vertex format of a coarse mesh slot (NL3D_COARSEMESH_VERTEX_FORMAT_EXPORT): the position and the first
// texture coordinate.
sint32 coarseMeshVertexFormat();

// Morpher blend-shape targets — the reference's getBSMeshBuild (export_mesh.cpp:1192): for each
// non-NULL Morpher ref 101+i, evaluate the TARGET node through the non-skinned mesh path with
// finalSpace = the SOURCE node's NodeTM when the source is skinned (else Identity) — landing the
// target's verts in the same space as the source's build — then copy the source's (welded)
// corner normals onto every corner whose vertex is an interface vertex (the reference computes
// them off a fresh base MeshBuild in the objectToLocal·finalSpace frame, which equals the
// skinned world frame; our export buildMesh IS that frame with the weld applied, so it serves
// as the base directly). Targets that fail to evaluate or whose vertex count diverges from the
// base are skipped with a warning — NL3D's CMRMBuilder::buildBlendShapes dereferences and
// asserts equal counts (the reference could rely on live Max never failing there). Caller owns
// (and deletes) the returned builds.
void buildBSList(INode &node, SNodeTMCache &tmCache,
                 const std::vector<CSceneClass *> &mods,
                 const NL3D::CMesh::CMeshBuild &exportMesh, bool skinned,
                 bool exportLighting,
                 std::vector<NL3D::CMesh::CMeshBuild *> &bsList);

// getLocalMatrix: nodeTM * Inverse(parentTM) in Max float math.
using MAXSCENE::getLocalMatrix;

} /* namespace MESHBUILD */

#endif /* PIPELINE_MAX_EXPORT_SHAPE_MESH_BUILD_H */

/* end of file */
