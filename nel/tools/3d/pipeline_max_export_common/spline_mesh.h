/**
 * \file spline_mesh.h
 * \brief Shape-superclass (spline) → TriObject mesh conversion, replicating what the
 * reference exporter triggers via os.obj->ConvertToType(triObjectClassID) on a shape node:
 *  - OPEN splines convert to an EMPTY mesh (0 verts / 0 faces) — the corpus references store
 *    literally empty CMesh shapes for them (tr_wea_hache2m_trail_00, shape02/03).
 *  - CLOSED splines convert to a capped mesh: tessellate each spline to a polygon (steps /
 *    optimize / adaptive from the shape's interpolation params), project onto the XY plane
 *    (the modelling program's shape objects are conceptually 2D in their local XY — corpus-proven: the two
 *    closed splines whose XY projection self-intersects, shape02/03, export EMPTY from the real
 *    modelling program while every other projection choice caps them), then ear-clip with the
 *    MINIMUM-INTERIOR-ANGLE valid-ear rule (ties → LAST minimal ear in ring order; polygon
 *    with negative XY area processes the REVERSED ring; triangles emitted (prev, ear, next)
 *    verbatim — cap winding follows the spline direction). Verified face-for-face against the
 *    corpus references (shape01/04/05/06/07 + mirrors — 61 triangles, zero deviation).
 *  - Rectangle (0x1065) generates its knots from the pblock length/width/fillet per the development kit
 *    sample source (rectangl.cpp BuildShape) — it stores no BezierShape chunks.
 *
 * See pipeline_max_design.md (spline-mesh session) for the derivation and GT method.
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

#ifndef PIPELINE_MAX_EXPORT_COMMON_SPLINE_MESH_H
#define PIPELINE_MAX_EXPORT_COMMON_SPLINE_MESH_H

#include <nel/misc/types_nl.h>
#include <nel/misc/vector.h>

#include <string>
#include <vector>

#include "spline_shape.h"

namespace SPLINEMESH {

/// One cap triangle (indices into the tessellated vertex list).
struct SCapTri
{
	uint32 V[3];
	/// The visible edges, as the edge visibility bits of a face (1: V0-V1, 2: V1-V2, 4: V2-V0): the edges along the
	/// curve, not those inside the cap
	uint32 EdgeVis;
};

/// Result of the shape→mesh conversion. A mesh without faces is a valid result, the one of the modelling program for a
/// shape without a closed curve and for one whose cap fails (see buildSplineMesh).
struct SSplineMesh
{
	std::vector<NLMISC::CVector> Verts;
	std::vector<SCapTri> Faces;
	/// The closed curves that lie inside another: the modelling program makes holes of them in the cap around them,
	/// which is not known here; they are capped by themselves (the caller says so)
	uint32 NestedCurves;
	/// What of the mesh is not known to be the modelling program's, for the caller to say; empty for most shapes
	std::vector<std::string> NotKnown;
	SSplineMesh()
	    : NestedCurves(0)
	{
	}
};

/// Tessellate one spline to its polygon points (no closing duplicate). `steps` / `optimize` /
/// `adaptive` are the shape's interpolation params (BezierShape chunks 0x1050/0x1060/0x1070).
/// steps == 0 → knots only. Straight segments contribute no intermediate points, as the program's Optimize leaves
/// them (on in the meshes it made of the splines of the graphics folder): those of line type, those between two corner
/// knots (the program puts the handles of a corner knot on the lines to its neighbours) and those whose handles are on
/// their knots.
void tessellateSpline(const SPLINESHAPE::SSpline &spline, sint steps, bool optimize,
                      bool adaptive, std::vector<NLMISC::CVector> &outPts);

/// Whether a surface made of a curve is smooth across one of its points, as the points of the curves the modelling
/// program extrudes are flagged
enum TPointSmoothness
{
	/// A corner or a Bezier corner knot, or a knot of another kind whose two handles lie on it (a square of Bezier knots
	/// with their handles on them is extruded with a group change at every knot)
	PointCorner,
	/// A point between two knots, or a knot that is neither a corner nor a Bezier corner and whose handles lie off it
	PointSmooth,
	/// A knot that is neither a corner nor a Bezier corner with one of its handles on it and the other off it: not known
	/// here
	PointUnknown
};

/// The points of tessellateSpline, and for each whether a surface made of the curve is smooth across it.
void tessellateSpline(const SPLINESHAPE::SSpline &spline, sint steps, bool optimize, bool adaptive,
    std::vector<NLMISC::CVector> &outPts, std::vector<TPointSmoothness> &outSmooth);

/// Cap one closed polygon with the corpus-proven morph-cap rule of the modelling program. Returns false when the
/// capper gets stuck. It does not decide whether the program caps the polygon: the ears of some polygons that cross
/// themselves in XY can all be cut, on which the program's cap fails (buildSplineMesh). Emitted triangles index into `pts`.
bool capPolygon(const std::vector<NLMISC::CVector> &pts, std::vector<SCapTri> &outTris);

/// The curves of a shape as the modelling program lays them out for the meshes it makes of them (a cap, an extrusion):
/// the points of each curve (tessellateSpline) in curve order; a closed curve of three points or more counter-clockwise
/// in XY, or clockwise when it lies inside an odd number of such curves (a hole), its points reversed where it runs the
/// other way; an open curve as it is.
struct SLaidCurves
{
	std::vector<std::vector<NLMISC::CVector> > Points;
	/// Per point, whether a surface is smooth across it (tessellateSpline)
	std::vector<std::vector<TPointSmoothness> > Smooth;
	/// Closed with three points or more: the curves a cap covers
	std::vector<bool> Closed;
	/// Closed and inside another closed curve (see SSplineMesh::NestedCurves)
	std::vector<bool> Nested;
	/// Its points are in the reverse of the order they are stored in
	std::vector<bool> Reversed;
};
void layCurves(const SPLINESHAPE::SShape &shape, sint steps, bool optimize, bool adaptive, SLaidCurves &out);

/// Full conversion: decoded shape (+ interpolation params) → mesh. No closed curve → empty mesh (whether the program
/// keeps the points of its open curves is not known: no file of the graphics folder shows it).
/// Otherwise, as the counts the Edit Mesh modifiers of the graphics folder record and the reference collision meshes
/// show: the points of every curve, open ones included, are vertices in curve order; each closed curve is capped,
/// its faces in curve order (a curve inside another one by itself, see SSplineMesh::NestedCurves); a closed curve is
/// laid counter-clockwise in XY, its points reversed when it runs clockwise, and a hole clockwise; the edges along a
/// curve are visible, those inside a cap not.
///
/// The cap fails where the projection of a closed curve on XY crosses itself, and the mesh has the vertices and no face
/// then (whether other closed curves of the shape are capped is not known: none is, and SSplineMesh::NotKnown says it).
/// An Edit Mesh records the counts of the mesh it was made on: over the ring Shape01 of the head interface file of
/// the Tryker men, a curve of 32 points that crosses itself at two small loops, it recorded 32 vertices and no face, and
/// its created faces are all the faces of the ring. The cap of an Extrude fails on such curves as well (buildExtrudedMesh).
/// Over every curve of the graphics folder that does not cross itself, an Edit Mesh recorded the faces of the cap. The
/// record says what the mesh was when the Edit Mesh was made, not what it is: it is a witness of this rule, and no input
/// (15 nodes hold the count of the knots alone of curves that have steps now).
bool buildSplineMesh(const SPLINESHAPE::SShape &shape, sint steps, bool optimize, bool adaptive,
                     SSplineMesh &out);

/// The settings of an Extrude modifier that shape the mesh it makes of a shape
struct SExtrusion
{
	/// The distance along the local z of the shape, and the levels of vertices it is cut into (at least 1)
	float Amount;
	sint32 Segments;
	/// Caps asked for at the start and at the end, and of the grid kind (else of the morph kind)
	bool CapStart, CapEnd, GridCap;
	/// Material ids generated: 2 for the sides, else 0
	bool GenMatIds;
	/// Smoothing groups across the smooth points of the curves, else none
	bool Smooth;
	/// Mapping coordinates (channel 1) generated, and in real-world sizes (the length along the curve and the distance)
	/// rather than 0 to 1
	bool Mapping, RealWorldMapping;
	SExtrusion()
	    : Amount(0.f)
	    , Segments(1)
	    , CapStart(false)
	    , CapEnd(false)
	    , GridCap(false)
	    , GenMatIds(false)
	    , Smooth(false)
	    , Mapping(false)
	    , RealWorldMapping(false)
	{
	}
};

/// A face of an extruded mesh: its vertices, its visible edges (as SCapTri::EdgeVis), smoothing group, material id and
/// map face (into SExtrudedMesh::MapVerts, when mapping coordinates are generated)
struct SExtrudedFace
{
	uint32 V[3];
	uint32 EdgeVis;
	uint32 SmGroup;
	uint32 MatId;
	uint32 T[3];
};

struct SExtrudedMesh
{
	std::vector<NLMISC::CVector> Verts;
	std::vector<SExtrudedFace> Faces;
	std::vector<NLMISC::CVector> MapVerts;
};

/// The mesh an Extrude modifier makes of a shape, as the modelling program lays it out, for an Edit Mesh above it to
/// find the vertices and faces it was recorded on. The curves as layCurves gives them (a closed curve that turns clockwise
/// in XY reversed as a whole), but a closed curve whose projection on XY crosses itself and turns as much one way as the
/// other, or lies on a line, as it is stored; where the direction is not known (the projection touches itself, crosses
/// itself and turns, is too close to a line or has too little area to tell, or such a curve is beside other closed
/// curves), false with why. Per curve, its points at each level from the lowest (at the amount when that is negative, else at 0) to the highest, one level per segment; then per
/// curve and per segment the sides, two faces between each pair of points next to each other (the first with its edges
/// 0 and 1 visible, the second with its edges 1 and 2). Mapping coordinates: per curve and level, a map vertex per point
/// and one more closing a closed curve, u the length along the curve over its whole length (the lengths of its pieces
/// taken in double precision and added in single precision), v the level over the segments. Caps are not built: where
/// they are asked for, the sides alone are made only for a shape of one closed curve whose projection on XY crosses
/// itself, on which the program's cap fails; otherwise false with why (the program caps simple curves and curves on a line
/// in XY; caps of the grid kind, caps on curves inside others, and a crossing curve beside others are not known here).
/// Returns false too where smoothing is asked for across a knot whose smoothness is not known here (PointUnknown).
bool buildExtrudedMesh(const SPLINESHAPE::SShape &shape, sint steps, bool optimize, bool adaptive, const SExtrusion &extrusion,
    SExtrudedMesh &out, std::string &why);

} /* namespace SPLINEMESH */

#endif /* PIPELINE_MAX_EXPORT_COMMON_SPLINE_MESH_H */

/* end of file */
