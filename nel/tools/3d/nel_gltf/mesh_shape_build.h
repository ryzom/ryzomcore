/**
 * \file mesh_shape_build.h
 * \brief The mesh-path shape build of the export toolchain — pre-build CMeshBuild data to the
 * built CMeshBase (CMesh / CMeshMRM / CMeshMRMSkinned) or per-lod IMeshGeom, with the exact
 * branch rules the reference plugin uses. The direct shape exporter and the glTF reader each
 * replay this sequence on identical inputs to produce byte-identical .shape files; it is
 * defined once so the branch rules (isCompatible gate, morph-target override, the
 * skin-manager post-MRM vertex-count bail-out, optimizeMaterialUsage) cannot drift.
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

#ifndef NL_GLTF_MESH_SHAPE_BUILD_H
#define NL_GLTF_MESH_SHAPE_BUILD_H

#include <nel/misc/types_nl.h>
#include <nel/3d/mesh.h>
#include <nel/3d/mrm_parameters.h>

#include <string>
#include <vector>

namespace NL3D {
	class IMeshGeom;
	class IMeshVertexProgram;
}

namespace NLSCENEPROPS {
	class INodePropSource;
}

namespace NLGLTF {

/// The vertex program of the mesh of a node, from the node's properties, as the reference exporter plugin builds it at
/// the end of buildMeshInterface: none for the program 0, the wind tree program (CMeshVPWindTree) for the program 1.
/// Its parameters are those of the node's wind tree properties: a frequency, a wind factor of a frequency, a distance
/// in XY and one in Z are a number of ticks (a slider of 0 to 100 in the dialog), taken over 100 and times their scale
/// (the frequency scale for the first two, the distance scale for the others), and a bias goes from -2 to 2 over the 100
/// ticks; the specular lighting is its switch. Each level of a multi-LOD shape has the program of its own node. A node
/// one of whose materials takes a program of its own (\a materialProgram: a shader of per-pixel lighting) has none of
/// the node's: the plugin gives the mesh the material's program in its place (which this build does not make). NULL
/// for no program. A program the plugin has none of (another number: it stops the export on it) is none, and
/// \a problem, when given, receives what to say of it (empty else).
NL3D::IMeshVertexProgram *nodeVertexProgram(const NLSCENEPROPS::INodePropSource &props, bool materialProgram, std::string *problem = NULL);

/// IMeshGeom for one multilod slot: CMeshMRMGeom (with an empty morph-target list) when the
/// slot wants MRM, else CMeshGeom — built against the PARENT context's material count. Caller
/// owns the returned pointer until CMeshMultiLod::build takes it. `params` is read only when
/// `wantMrm`.
NL3D::IMeshGeom *buildMeshGeom(NL3D::CMesh::CMeshBuild &mb, uint numMaxMaterial,
                               bool wantMrm, const NL3D::CMRMParameters &params);

/// Why the MRM builder does not take these numbers, in words with the values; empty when it takes them. The
/// builder ends the program on a finest distance below 0, a middle distance that is not above the finest, a
/// coarsest that is not above the middle, and a count of steps or a divisor below 1: a caller asks here first, and
/// builds no shape of a node with such numbers.
std::string mrmParametersProblem(const NL3D::CMRMParameters &params);

/// The flags IsOpaque and IsTransparent of a slot of a multi-LOD shape (CMeshMultiLodBuild::CBuildSlot), from the
/// materials its mesh is built against, \a count materials of the base mesh from \a first: transparent when one of
/// them blends, opaque when one does not, as the reference exporter plugin sets them. The instance of a multi-LOD
/// shape takes its render passes from the slot it draws (CMeshMultiLodInstance): a slot with neither flag is drawn
/// in neither pass once it is no longer blending.
uint8 lodSlotOpacityFlags(const std::vector<NL3D::CMaterial> &materials, uint first, uint count);

/// The single-mesh shape build: CMeshMRMSkinned when compatible and no morph targets, CMeshMRM
/// when `wantMrm` (a non-empty bsList forces this branch via the isCompatible gate — how the
/// visage files ship as CMeshMRM-with-SkinWeights), plain CMesh otherwise;
/// optimizeMaterialUsage fills `materialRemap`. Returns NULL with *skipReason =
/// "skinned-maxverts" when MRM construction grows the vertex count past
/// NL3D_MESH_SKIN_MANAGER_MAXVERTICES (CMeshMRMSkinnedGeom::compileRunTime clears
/// _RuntimeCompiled) — the authoring must be fixed (LOD_MRM=0 or split the mesh). Does not
/// consume bsList (caller owns and deletes); NL3D exceptions propagate. `params` is read only
/// when `wantMrm`.
NL3D::CMeshBase *buildMeshShape(NL3D::CMeshBase::CMeshBaseBuild &bbm,
                                NL3D::CMesh::CMeshBuild &mb,
                                std::vector<NL3D::CMesh::CMeshBuild *> &bsList,
                                bool wantMrm, const NL3D::CMRMParameters &params,
                                std::vector<sint> &materialRemap,
                                std::string *skipReason);

} /* namespace NLGLTF */

#endif /* NL_GLTF_MESH_SHAPE_BUILD_H */

/* end of file */
