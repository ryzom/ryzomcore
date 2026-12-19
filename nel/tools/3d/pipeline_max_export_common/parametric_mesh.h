/**
 * \file parametric_mesh.h
 * \brief Ground-truth-exact topology generation for the modelling program's parametric primitives
 * (Box/Cylinder/Sphere/Plane). Shared by pipeline_max_export_ig (cluster/portal geometry evaluation)
 * and pipeline_max_export_shape (a node whose base object is a parametric primitive exports as a
 * plain CMesh — the ~50 direct-shape-primitive references in the workspace corpus, §10i handoff).
 * Vertex order, face order and windings are pinned to the ground-truth dataset a script of the
 * modelling program dumped (`gen_prim_mesh_dataset.ms`, ~/prim_mesh_dataset, 2026-07-06) — see the
 * design doc §10g primitive dataset round for the derivation.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 4.7 (1M context)
 * \author Grok 4.5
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

#ifndef PIPELINE_MAX_EXPORT_COMMON_PARAMETRIC_MESH_H
#define PIPELINE_MAX_EXPORT_COMMON_PARAMETRIC_MESH_H

#include <nel/misc/types_nl.h>
#include <nel/misc/class_id.h>
#include <nel/misc/vector.h>

#include <map>
#include <string>
#include <vector>

#include "old_param_block.h"

namespace PRIMMESH {

/// A parametric-primitive triangle: three vertex indices in the caller-provided vertex list plus
/// the 0-based material id and smoothing-group bitmask the modelling program's own primitive builder
/// assigns to it (corpus-validated against ~/shape_export_dataset/manifest.txt: plain_box /
/// primuv_box(_multiseg) / primuv_cyl / primuv_sphere / primuv_plane). The 0-based `MatId` is the low
/// half-word of the matID field of the program's face flags (its script's face material id is
/// `MatId + 1`); `SmGroup` is the raw smoothing-group bitmask.
///
/// The collision export takes the material id and the edge visibility (HiddenEdges) of each face, the
/// shape export the material id and the smoothing groups.
struct SPrimTri
{
	// clang-format off
	uint32 V[3];
	uint32 MatId;   ///< 0-based; the program's script counts from 1 (MatId + 1)
	uint32 SmGroup; ///< smoothing-group bitmask, one bit per group
	// clang-format on
	/// The hidden edges (1: V0-V1, 2: V1-V2, 4: V2-V0): the box and the plane hide the diagonals of their quads, the
	/// cylinder those of its side quads and the spokes of its caps; 0 (every edge visible) for the sphere, whose edges
	/// are not known
	uint32 HiddenEdges;
};

/// Well-known parametric-primitive class ids.
extern const NLMISC::CClassId CLASSID_BOX;      ///< {0x10, 0}
extern const NLMISC::CClassId CLASSID_CYLINDER; ///< {0x12, 0}
extern const NLMISC::CClassId CLASSID_SPHERE;   ///< {0x11, 0}
extern const NLMISC::CClassId CLASSID_PLANE;    ///< {0x081f1dfc, 0x77566f65}

/// Build a parametric primitive's mesh (object space) from its old-style ParamBlock parameters.
/// Vertices + tris are appended verbatim; returns true iff the class id is a recognised primitive and
/// `params` gives every parameter the generator builds it from (parametersNotGiven: no value stands in
/// for one the file does not give). `params` is the read output of OLDPARAMBLOCK::readPBlockParams on
/// the object's ref-0 pblock (or the constants of its ParamBlock2, by the same indices).
///
/// Topology summary (see the design doc §10g primitive dataset round for the derivation):
///  - Box: bottom grid + top grid (ix fastest, x/y ascending) + hs-1 middle perimeter rings
///    walking P00 → +x → +y → −x → −y. Bottom/top cells (a, a+row, a+row+1)+(a+row+1, a+1, a) /
///    (a, a+1, a+1+row)+(a+1+row, a+row, a). Sides grouped per side (−y, +x, +y, −x), per level
///    bottom-up, per segment: (lo1, lo2, up2)+(up2, up1, lo1). Negative height flips every
///    winding; negative length/width only flip coordinates.
///  - Cylinder: bottom center, rings bottom-up at k·2π/sides from +x CCW, top center. Caps:
///    bottom (c, r[k+1], r[k]), top (tc, t[k], t[k+1]). Sides (lo[k], up[k+1], up[k])+
///    (lo[k], lo[k+1], up[k+1]).
///  - Sphere: top pole, rings top-down with meridians starting at +Y CCW, bottom pole. Fans +
///    quad rows (u[k], lo[k], lo[k+1])+(u[k], lo[k+1], u[k+1]).
///  - Plane: grid at z=0 (ix fastest); per cell (d, a, c)+(b, c, a).
///
/// When `uvVerts` is non-NULL, the "generate mapping coords" UVs are also emitted (the Cylinder's
/// sides from 0 to 1 around it with the seam towards +Y, the quad across it with u - 1 at its earlier
/// ring vertex; the seam handling of its caps and of the Sphere is per primitive). `uvVerts`
/// receives exactly `3 x tris.size()` entries, one UV per triangle corner in tri order (corner c
/// of tri t is `(*uvVerts)[t*3 + c]`); the caller builds a map channel whose face t maps its 3
/// corners to `t*3 + {0,1,2}`. No dedup here: the consuming mesh build dedups the final vertex
/// buffer on (pos, normal, UV), so the per-corner VALUE is what matters. Box UVs come from the
/// primitive's three grids, the side picked by the face normal (-X, +Y and -Z run u the other way;
/// box01.shape byte-identical with it); Plane UVs are `(0.5+x/w, 0.5+y/l)`.
///
/// When `uvFaces` is also non-NULL, a generator that knows the primitive's own map vert numbering
/// (the Box: three shared grids; the hemisphere Sphere: one grid) fills `uvVerts` with those map
/// verts and `uvFaces` with three indices per triangle; the others leave `uvFaces` empty and keep
/// the per-corner layout. Edit Mesh map channel records index the primitive's numbering, so they
/// need the shared form.
bool buildParametricMesh(const NLMISC::CClassId &cid,
                         const std::map<sint32, OLDPBLOCK::SParam> &params,
                         std::vector<NLMISC::CVector> &verts,
                         std::vector<SPrimTri> &tris,
                         std::vector<NLMISC::CVector> *uvVerts = nullptr,
                         std::vector<uint32> *uvFaces = nullptr);

/// The settings of a primitive that buildParametricMesh leaves out, for a warning to name them, empty when there are
/// none: a cylinder's cap segments other than one (parameter 3), whose caps are built of one ring, and its slice
/// (parameter 6, from and to 7 and 8), whose whole circle is built. No file of the graphics folder has either.
std::string settingsNotBuilt(const NLMISC::CClassId &cid, const std::map<sint32, OLDPBLOCK::SParam> &params);

/// The parameters a primitive's generator builds from that `params` does not give (a parameter that is animated, which
/// the readers of the blocks leave out, or one the block does not store), named with their index for a message
/// ("length (0), height (2)"), empty when it gives them all or the class is no primitive. buildParametricMesh refuses
/// such a primitive: the mesh of a size or a count the file does not give is not known.
std::string parametersNotGiven(const NLMISC::CClassId &cid, const std::map<sint32, OLDPBLOCK::SParam> &params);

} /* namespace PRIMMESH */

#endif /* PIPELINE_MAX_EXPORT_COMMON_PARAMETRIC_MESH_H */

/* end of file */
