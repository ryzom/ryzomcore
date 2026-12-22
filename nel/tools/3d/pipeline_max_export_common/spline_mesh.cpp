/**
 * \file spline_mesh.cpp
 * \brief See spline_mesh.h.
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

#include "spline_mesh.h"

#include <nel/misc/common.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>

using namespace NLMISC;

namespace SPLINEMESH {

// ---------------------------------------------------------------------------------------------

// Cubic bezier point for segment knot[i] → knot[j]: control points are knot i's position, its
// OUT handle, knot j's IN handle, knot j's position (absolute handle positions on disk).
static CVector bez(const SPLINESHAPE::SKnot &a, const SPLINESHAPE::SKnot &b, float t)
{
	float u = 1.0f - t;
	float b0 = u * u * u;
	float b1 = 3.0f * u * u * t;
	float b2 = 3.0f * u * t * t;
	float b3 = t * t * t;
	return a.Knot * b0 + a.OutVec * b1 + b.InVec * b2 + b.Knot * b3;
}

void tessellateSpline(const SPLINESHAPE::SSpline &spline, sint steps, bool optimize,
                      bool adaptive, std::vector<CVector> &outPts)
{
	std::vector<TPointSmoothness> smooth;
	tessellateSpline(spline, steps, optimize, adaptive, outPts, smooth);
}

// Whether a surface is smooth across the knot: not at a corner or a Bezier corner knot, nor at a knot whose two handles
// lie on it; unknown at a knot of another kind with one handle on it
static TPointSmoothness knotSmoothness(const SPLINESHAPE::SKnot &k)
{
	if (k.KType == 1 || k.KType == 3)
		return PointCorner;
	const bool inOn = (k.InVec - k.Knot).sqrnorm() == 0.f;
	const bool outOn = (k.OutVec - k.Knot).sqrnorm() == 0.f;
	if (inOn && outOn)
		return PointCorner;
	return inOn || outOn ? PointUnknown : PointSmooth;
}

void tessellateSpline(const SPLINESHAPE::SSpline &spline, sint steps, bool optimize, bool adaptive,
    std::vector<CVector> &outPts, std::vector<TPointSmoothness> &outSmooth)
{
	// Straight segments are left without intermediate points, as under the program's Optimize, which the meshes it made
	// of the splines of the graphics folder show on; adaptive is treated as plain steps
	(void)optimize;
	(void)adaptive;
	outPts.clear();
	outSmooth.clear();
	const std::vector<SPLINESHAPE::SKnot> &ks = spline.Knots;
	uint n = (uint)ks.size();
	if (n == 0) return;
	uint nSeg = spline.Closed ? n : n - 1;
	for (uint i = 0; i < n; ++i)
	{
		outPts.push_back(ks[i].Knot);
		outSmooth.push_back(knotSmoothness(ks[i]));
		if (i >= nSeg) break;
		uint j = (i + 1) % n;
		// Straight segments contribute no intermediate points: line-type segments, segments between two corner knots
		// (the program puts the handles of a corner knot on the lines to its neighbours) and degenerate handles (both
		// handles on their knots); curve segments get `steps` interior points.
		bool line = ks[i].LType == 1
		    || (ks[i].KType == 1 && ks[j].KType == 1)
		    || ((ks[i].OutVec - ks[i].Knot).sqrnorm() == 0.f
		        && (ks[j].InVec - ks[j].Knot).sqrnorm() == 0.f);
		if (steps > 0 && !line)
		{
			for (sint s = 1; s <= steps; ++s)
			{
				outPts.push_back(bez(ks[i], ks[j], (float)s / (float)(steps + 1)));
				outSmooth.push_back(PointSmooth);
			}
		}
	}
}

// ---------------------------------------------------------------------------------------------
// The corpus-proven Max morph-cap rule (see spline_mesh.h): XY projection, min-interior-angle
// valid ear, last-min tie-break, reversed ring for negative-area polygons, (prev, ear, next)
// emission, stuck → fail.

static inline double cr2(const double *o, const double *a, const double *b)
{
	return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0]);
}

// Whether the point lies inside the closed polygon, in XY (even-odd crossings of a ray along +X)
static bool insideXY(const CVector &pt, const std::vector<CVector> &poly)
{
	bool in = false;
	const uint n = (uint)poly.size();
	for (uint i = 0, j = n - 1; i < n; j = i++)
	{
		const double xi = poly[i].x, yi = poly[i].y, xj = poly[j].x, yj = poly[j].y;
		if ((yi > pt.y) != (yj > pt.y) && pt.x < (xj - xi) * (pt.y - yi) / (yj - yi) + xi)
			in = !in;
	}
	return in;
}

// The edges of a cap triangle that lie on the curve of n points (two points next to each other on it), as the edge
// visibility bits of a face: 1 for V0-V1, 2 for V1-V2, 4 for V2-V0
static uint32 curveEdges(const SCapTri &t, uint n)
{
	uint32 vis = 0;
	for (uint e = 0; e < 3; ++e)
	{
		const uint32 a = t.V[e], b = t.V[(e + 1) % 3];
		if ((a + 1) % n == b || (b + 1) % n == a)
			vis |= 1u << e;
	}
	return vis;
}

bool capPolygon(const std::vector<CVector> &ptsIn, std::vector<SCapTri> &outTris)
{
	outTris.clear();
	uint n = (uint)ptsIn.size();
	if (n < 3) return false;

	// Project onto XY (drop z).
	std::vector<double> px(n), py(n);
	for (uint i = 0; i < n; ++i)
	{
		px[i] = ptsIn[i].x;
		py[i] = ptsIn[i].y;
	}
	double area = 0.0;
	for (uint i = 0; i < n; ++i)
	{
		uint j = (i + 1) % n;
		area += px[i] * py[j] - px[j] * py[i];
	}

	std::vector<uint32> ring(n);
	for (uint i = 0; i < n; ++i)
		ring[i] = i;
	if (area < 0.0)
	{
		for (uint i = 0; i < n; ++i)
			ring[i] = n - 1 - i;
	}

	struct L
	{
		const std::vector<double> &px, &py;
		L(const std::vector<double> &x, const std::vector<double> &y) : px(x), py(y) { }
		double cross(uint32 o, uint32 a, uint32 b) const
		{
			double vo[2] = { px[o], py[o] }, va[2] = { px[a], py[a] }, vb[2] = { px[b], py[b] };
			return cr2(vo, va, vb);
		}
		double angle(uint32 a, uint32 b, uint32 c) const
		{
			double v1x = px[a] - px[b], v1y = py[a] - py[b];
			double v2x = px[c] - px[b], v2y = py[c] - py[b];
			double l1 = sqrt(v1x * v1x + v1y * v1y), l2 = sqrt(v2x * v2x + v2y * v2y);
			if (l1 == 0.0 || l2 == 0.0) return 3.14159265358979323846;
			double d = (v1x * v2x + v1y * v2y) / (l1 * l2);
			if (d > 1.0) d = 1.0;
			if (d < -1.0) d = -1.0;
			return acos(d);
		}
	} g(px, py);

	while (ring.size() > 3)
	{
		sint best = -1;
		double bestAng = 0.0;
		uint rn = (uint)ring.size();
		for (uint j = 0; j < rn; ++j)
		{
			uint32 a = ring[(j + rn - 1) % rn], v = ring[j], c = ring[(j + 1) % rn];
			if (g.cross(a, v, c) <= 0.0) continue; // reflex or degenerate in the CCW ring
			bool ok = true;
			for (uint w = 0; w < rn && ok; ++w)
			{
				uint32 t = ring[w];
				if (t == a || t == v || t == c) continue;
				if (g.cross(a, v, t) >= 0.0 && g.cross(v, c, t) >= 0.0 && g.cross(c, a, t) >= 0.0)
					ok = false;
			}
			if (!ok) continue;
			double ang = g.angle(a, v, c);
			if (best < 0 || ang <= bestAng) // ties → LAST minimal (pinned by the rectangle GT)
			{
				bestAng = ang;
				best = (sint)j;
			}
		}
		if (best < 0)
		{
			// Stuck: no ear left in XY (a projection that crosses itself, or lies on a line)
			outTris.clear();
			return false;
		}
		uint32 a = ring[(best + rn - 1) % rn], v = ring[best], c = ring[(best + 1) % rn];
		SCapTri t;
		t.V[0] = a;
		t.V[1] = v;
		t.V[2] = c;
		t.EdgeVis = curveEdges(t, n);
		outTris.push_back(t);
		ring.erase(ring.begin() + best);
	}
	// Final triangle: same min-angle ear pick decides the rotation.
	{
		uint32 a = ring[0], b = ring[1], c = ring[2];
		double angs[3] = { g.angle(c, a, b), g.angle(a, b, c), g.angle(b, c, a) };
		int k = 0;
		if (angs[1] <= angs[k]) k = 1;
		if (angs[2] <= angs[k]) k = 2;
		SCapTri t;
		if (k == 0) { t.V[0] = c; t.V[1] = a; t.V[2] = b; }
		else if (k == 1) { t.V[0] = a; t.V[1] = b; t.V[2] = c; }
		else { t.V[0] = b; t.V[1] = c; t.V[2] = a; }
		t.EdgeVis = curveEdges(t, n);
		outTris.push_back(t);
	}
	return true;
}

void layCurves(const SPLINESHAPE::SShape &shape, sint steps, bool optimize, bool adaptive, SLaidCurves &out)
{
	const uint nc = (uint)shape.Curves.size();
	out.Points.assign(nc, std::vector<CVector>());
	out.Smooth.assign(nc, std::vector<TPointSmoothness>());
	out.Closed.assign(nc, false);
	out.Nested.assign(nc, false);
	out.Reversed.assign(nc, false);
	for (uint c = 0; c < nc; ++c)
	{
		tessellateSpline(shape.Curves[c], steps, optimize, adaptive, out.Points[c], out.Smooth[c]);
		out.Closed[c] = shape.Curves[c].Closed && out.Points[c].size() >= 3;
	}
	for (uint c = 0; c < nc; ++c)
	{
		if (!out.Closed[c])
			continue;
		// A curve inside another closed curve is a hole of the cap around it. The program lays a curve
		// counter-clockwise in XY, a hole (inside an odd number of others) clockwise: the points of a curve that
		// runs the other way are reversed
		std::vector<CVector> &p = out.Points[c];
		uint inside = 0;
		for (uint o = 0; o < nc; ++o)
			if (o != c && out.Closed[o] && insideXY(p[0], out.Points[o]))
				++inside;
		out.Nested[c] = inside != 0;
		double area = 0.0;
		for (uint i = 0; i < p.size(); ++i)
		{
			const CVector &a = p[i], &b = p[(i + 1) % p.size()];
			area += (double)a.x * b.y - (double)b.x * a.y;
		}
		if ((inside & 1) ? area > 0.0 : area < 0.0)
		{
			std::reverse(p.begin(), p.end());
			std::reverse(out.Smooth[c].begin(), out.Smooth[c].end());
			out.Reversed[c] = true;
		}
	}
}

// How the points of a closed curve lie projected on the XY plane of the shape, which decides whether the program caps the
// curve and the direction it lays the curve in. The reference's cases of the direction, under an Extrude: a pentagon that
// turns clockwise in the ground plane, or in a plane 1 % off the vertical, is reversed; one that turns counter-clockwise keeps its order, and so does a pentagon in a vertical plane
// (on a line in XY) whichever way it turns, and a figure eight in the ground plane (crossing itself, turning as much one
// way as the other); so do the two shoulder rings of the male body interface file, mirror images whose projections are
// such figure eights, one of a negative area (the reference shapes welded to them show both as stored)
enum TXYProjection
{
	/// No two pieces meet but at the points they share: laid by its turn, as layCurves lays it
	XYSimple,
	/// Every point on one line: no turn, laid as stored
	XYOnALine,
	/// Two pieces cross, and the curve turns as much one way as the other: laid as stored
	XYCrossing,
	/// Not known here: points too close to a line to tell, a piece of no length, pieces that touch without crossing, a
	/// crossing curve that turns, or an area whose sign single precision does not resolve
	XYUnknown
};

// The turn from o to a to b in XY: positive counter-clockwise
static double turnXY(const CVector &o, const CVector &a, const CVector &b)
{
	return ((double)a.x - (double)o.x) * ((double)b.y - (double)o.y) - ((double)a.y - (double)o.y) * ((double)b.x - (double)o.x);
}

// Whether c lies within the box of a and b in XY
static bool withinXY(const CVector &a, const CVector &b, const CVector &c)
{
	return std::min(a.x, b.x) <= c.x && c.x <= std::max(a.x, b.x) && std::min(a.y, b.y) <= c.y && c.y <= std::max(a.y, b.y);
}

// The projection of the closed curve of the points, and where it is not known why (what the projection does). crosses: two
// of its pieces cross, whichever way it turns.
static TXYProjection projectionXY(const std::vector<CVector> &p, bool &crosses, std::string &unknown)
{
	crosses = false;
	const uint n = (uint)p.size();
	// On a line: the distance of every point from the line through the first point and the one farthest from it
	uint farthest = 0;
	double farLength = 0.0, magnitude = 0.0;
	for (uint i = 0; i < n; ++i)
	{
		const double dx = (double)p[i].x - p[0].x, dy = (double)p[i].y - p[0].y;
		if (dx * dx + dy * dy > farLength)
		{
			farLength = dx * dx + dy * dy;
			farthest = i;
		}
		magnitude = std::max(magnitude, std::max(fabs((double)p[i].x), fabs((double)p[i].y)));
	}
	if (!farthest)
		return XYOnALine;
	double width = 0.0;
	for (uint i = 0; i < n; ++i)
		width = std::max(width, fabs(turnXY(p[0], p[farthest], p[i])));
	width /= sqrt(farLength);
	if (width == 0.0)
		return XYOnALine;
	if (width <= 4.0 * FLT_EPSILON * magnitude)
	{
		unknown = "lies on a line only up to the rounding of its points";
		return XYUnknown;
	}
	for (uint i = 0; i < n; ++i)
	{
		if (p[i].x == p[(i + 1) % n].x && p[i].y == p[(i + 1) % n].y)
		{
			unknown = "has a piece of no length (a point above or below the next)";
			return XYUnknown;
		}
	}
	// Pieces that cross, or touch, other than the pieces next to each other at the point they share
	bool touching = false;
	for (uint i = 0; i < n; ++i)
	{
		const CVector &a = p[i], &b = p[(i + 1) % n];
		for (uint j = i + 2; j < n; ++j)
		{
			if ((j + 1) % n == i)
				continue;
			const CVector &c = p[j], &d = p[(j + 1) % n];
			const double ta = turnXY(c, d, a), tb = turnXY(c, d, b), tc = turnXY(a, b, c), td = turnXY(a, b, d);
			if (((ta > 0.0 && tb < 0.0) || (ta < 0.0 && tb > 0.0)) && ((tc > 0.0 && td < 0.0) || (tc < 0.0 && td > 0.0)))
				crosses = true;
			else if ((ta == 0.0 && withinXY(c, d, a)) || (tb == 0.0 && withinXY(c, d, b)) || (tc == 0.0 && withinXY(a, b, c))
			    || (td == 0.0 && withinXY(a, b, d)))
				touching = true;
		}
	}
	if (crosses)
	{
		// The turn of the curve: the angles between each piece and the next, which a piece turning back leaves undecided
		double turn = 0.0;
		for (uint i = 0; i < n; ++i)
		{
			const CVector &a = p[(i + n - 1) % n], &b = p[i], &c = p[(i + 1) % n];
			const double e1x = (double)b.x - a.x, e1y = (double)b.y - a.y, e2x = (double)c.x - b.x, e2y = (double)c.y - b.y;
			const double cross = e1x * e2y - e1y * e2x, dot = e1x * e2x + e1y * e2y;
			if (cross == 0.0 && dot < 0.0)
			{
				unknown = "crosses itself and has a piece that turns back along the one before";
				return XYUnknown;
			}
			turn += atan2(cross, dot);
		}
		if (fabs(turn) < 3.14159265358979323846)
			return XYCrossing;
		unknown = "crosses itself and turns more one way than the other";
		return XYUnknown;
	}
	if (touching)
	{
		unknown = "touches itself without crossing";
		return XYUnknown;
	}
	// The sign of the area, as single precision would sum it
	double area = 0.0, terms = 0.0;
	for (uint i = 0; i < n; ++i)
	{
		const CVector &a = p[i], &b = p[(i + 1) % n];
		area += (double)a.x * b.y - (double)b.x * a.y;
		terms += fabs((double)a.x * b.y) + fabs((double)b.x * a.y);
	}
	if (fabs(area) <= (double)(n + 1) * FLT_EPSILON * terms)
	{
		unknown = "has an area whose sign single precision does not resolve";
		return XYUnknown;
	}
	return XYSimple;
}

bool buildSplineMesh(const SPLINESHAPE::SShape &shape, sint steps, bool optimize, bool adaptive,
                     SSplineMesh &out)
{
	out.Verts.clear();
	out.Faces.clear();
	out.NestedCurves = 0;
	out.NotKnown.clear();
	// The points of every curve, and which are capped (closed, three points or more)
	SLaidCurves laid;
	layCurves(shape, steps, optimize, adaptive, laid);
	const uint nc = (uint)laid.Points.size();
	bool anyCap = false;
	for (uint c = 0; c < nc; ++c)
		anyCap = anyCap || laid.Closed[c];
	if (!anyCap)
		return true; // no closed curve → empty mesh

	// The program's cap of the shape fails where the projection of a closed curve on XY crosses itself, also where the ear
	// cutting here would find triangles: the points of the curves stay, without a face
	bool capped = true, anyPlain = false;
	for (uint c = 0; c < nc; ++c)
	{
		if (!laid.Closed[c])
			continue;
		bool crosses;
		std::string unknown;
		const TXYProjection projection = projectionXY(laid.Points[c], crosses, unknown);
		if (!crosses)
		{
			anyPlain = true;
			if (projection == XYUnknown)
				out.NotKnown.push_back(NLMISC::toString("closed curve %u %s in the XY plane of the shape: whether the modelling program caps it, and the "
				                                        "order it has its points in, is not known here (it is capped)",
				    c, unknown.c_str()));
			continue;
		}
		capped = false;
		if (projection == XYCrossing)
		{
			// It turns as much one way as the other: laid as stored
			tessellateSpline(shape.Curves[c], steps, optimize, adaptive, laid.Points[c], laid.Smooth[c]);
		}
		else if (laid.Reversed[c])
		{
			out.NotKnown.push_back(NLMISC::toString("closed curve %u crosses itself in the XY plane of the shape and runs clockwise: the order the "
			                                        "modelling program has its points in is not known here (they are reversed, as those of a "
			                                        "curve that does not cross itself)",
			    c));
		}
	}
	if (!capped && anyPlain)
		out.NotKnown.push_back("one of its closed curves crosses itself in the XY plane of the shape, on which the cap of the modelling program "
		                       "fails: whether it caps the others is not known here, and none is capped");
	for (uint c = 0; c < nc; ++c)
	{
		const std::vector<CVector> &p = laid.Points[c];
		const uint32 base = (uint32)out.Verts.size();
		if (laid.Closed[c] && capped)
		{
			if (laid.Nested[c])
				++out.NestedCurves;
			std::vector<SCapTri> tris;
			if (!capPolygon(p, tris))
			{
				// The ears are cut in XY: a curve that lies on a line there has none, and the program caps it in its own plane
				out.NotKnown.push_back(NLMISC::toString("the cap of closed curve %u, which does not cross itself in the XY plane of the shape, is "
				                                        "not built here (a curve in a vertical plane): the mesh of the shape has no faces",
				    c));
				capped = false;
			}
			for (uint i = 0; i < tris.size(); ++i)
			{
				for (uint k = 0; k < 3; ++k)
					tris[i].V[k] += base;
				out.Faces.push_back(tris[i]);
			}
		}
		out.Verts.insert(out.Verts.end(), p.begin(), p.end());
	}
	if (!capped)
	{
		out.Faces.clear();
		out.NestedCurves = 0;
	}
	return true;
}

// The length of the piece of a curve between two of its points, in double precision
static double pieceLength(const CVector &a, const CVector &b)
{
	const double dx = (double)b.x - (double)a.x;
	const double dy = (double)b.y - (double)a.y;
	const double dz = (double)b.z - (double)a.z;
	return sqrt(dx * dx + dy * dy + dz * dz);
}

bool buildExtrudedMesh(const SPLINESHAPE::SShape &shape, sint steps, bool optimize, bool adaptive, const SExtrusion &extrusion,
    SExtrudedMesh &out, std::string &why)
{
	out.Verts.clear();
	out.Faces.clear();
	out.MapVerts.clear();
	SLaidCurves laid;
	layCurves(shape, steps, optimize, adaptive, laid);
	const uint nc = (uint)laid.Points.size();

	// The direction of each closed curve (TXYProjection): as layCurves lays it where its projection on XY is simple, as it
	// is stored where that projection lies on a line or crosses itself; refused where it is not known. How curves beside
	// others are laid is known for simple projections only (the holes of layCurves).
	bool anyClosed = false, nested = false, crossing = false;
	uint closedCurves = 0;
	bool anyNotSimple = false;
	for (uint c = 0; c < nc; ++c)
	{
		if (!laid.Closed[c])
			continue;
		anyClosed = true;
		++closedCurves;
		nested = nested || laid.Nested[c];
		std::string unknown;
		bool crosses;
		const TXYProjection projection = projectionXY(laid.Points[c], crosses, unknown);
		crossing = crossing || projection == XYCrossing;
		if (projection == XYUnknown)
		{
			why = NLMISC::toString("the projection of closed curve %u on the XY plane of the shape %s: the direction the modelling "
			                       "program lays it in is not known here",
			    c, unknown.c_str());
			return false;
		}
		if (projection != XYSimple)
		{
			anyNotSimple = true;
			tessellateSpline(shape.Curves[c], steps, optimize, adaptive, laid.Points[c], laid.Smooth[c]);
		}
	}
	if (anyNotSimple && closedCurves > 1)
	{
		why = "closed curves whose projections on the XY plane of the shape cross themselves or lie on a line are beside "
		      "other closed curves: how the modelling program lays them is not known here";
		return false;
	}

	// The caps, which are not built here. The program caps the reference's pentagons, in the ground plane, in a vertical
	// plane (on a line in XY, capped in its own plane) and 1 % off it; its cap fails on a curve that crosses itself in XY,
	// the figure eight and the two shoulder rings, whose Edit Mesh was recorded on the sides alone: the sides alone, only
	// for a shape of that one curve
	if ((extrusion.CapStart || extrusion.CapEnd) && anyClosed)
	{
		if (extrusion.GridCap)
		{
			why = "caps of the grid kind are asked for, which are not built here";
			return false;
		}
		if (nested)
		{
			why = "caps are asked for on closed curves inside others, which are not built here";
			return false;
		}
		if (!crossing)
		{
			why = "caps are asked for on closed curves the modelling program caps, which are not built here";
			return false;
		}
		if (nc > 1)
		{
			why = "caps are asked for on a closed curve that crosses itself in the XY plane of the shape beside other curves: "
			      "whether the modelling program caps the shape is not known here";
			return false;
		}
	}

	// The smoothing groups follow whether the sides are smooth across the points the pieces start from (the first point of
	// a closed curve too, which its last piece ends at): a knot with one handle on it is not known there
	if (extrusion.Smooth)
	{
		for (uint c = 0; c < nc; ++c)
		{
			const std::vector<TPointSmoothness> &smooth = laid.Smooth[c];
			const bool closed = shape.Curves[c].Closed;
			for (uint i = closed ? 0 : 1; i + (closed ? 0 : 1) < smooth.size(); ++i)
			{
				if (smooth[i] == PointUnknown)
				{
					why = NLMISC::toString("smoothing is asked for, and a knot of curve %u has one of its handles on it and the other off "
					                       "it, across which the smoothing of the sides is not known here",
					    c);
					return false;
				}
			}
		}
	}

	const sint32 levels = extrusion.Segments < 1 ? 1 : extrusion.Segments;
	const float amount = std::max(-1000000.f, std::min(1000000.f, extrusion.Amount));
	const float zSize = fabsf(amount);
	const float baseZ = amount < 0.f ? amount : 0.f;

	// The vertices, and the map vertices: per curve, its points at each level
	for (uint c = 0; c < nc; ++c)
	{
		const std::vector<CVector> &p = laid.Points[c];
		const uint n = (uint)p.size();
		if (!n)
			continue;
		if (extrusion.Mapping)
		{
			// u: the length along the curve to the point over the length of the whole curve (in real-world sizes the
			// length itself), 1 (the whole length) at the map vertex closing a closed curve and at the last point of an
			// open one; v: the level over the segments (in real-world sizes, times the amount)
			// The length of each piece is taken in double precision and added to a total in single precision, as the
			// modifier sums them
			const bool closed = shape.Curves[c].Closed;
			const uint texPts = n + (closed ? 1 : 0);
			float totalLength = 0.f;
			for (uint i = 0; i + 1 < texPts; ++i)
				totalLength = (float)((double)totalLength + pieceLength(p[i], p[(i + 1) % n]));
			std::vector<float> u(texPts);
			float length = 0.f;
			CVector previous = p[0];
			for (uint tp = 0; tp < texPts; ++tp)
			{
				if (tp == texPts - 1)
				{
					u[tp] = extrusion.RealWorldMapping ? totalLength : 1.f;
				}
				else
				{
					const CVector &point = p[tp % n];
					length = (float)((double)length + pieceLength(previous, point));
					u[tp] = extrusion.RealWorldMapping ? length : length / totalLength;
					previous = point;
				}
			}
			const float vScale = extrusion.RealWorldMapping ? amount : 1.f;
			for (sint32 level = 0; level <= levels; ++level)
			{
				const float v = (float)level / (float)levels;
				for (uint tp = 0; tp < texPts; ++tp)
					out.MapVerts.push_back(CVector(u[tp], vScale * v, 0.f));
			}
		}
		for (sint32 level = 0; level <= levels; ++level)
		{
			const CVector offset(0.f, 0.f, baseZ + (float)level / (float)levels * zSize);
			for (uint v = 0; v < n; ++v)
				out.Verts.push_back(p[v] + offset);
		}
	}

	// The sides: per curve and segment, two faces between each pair of points next to each other. The first piece has
	// smoothing group 0 and the next ones group 1; at each point that is not smooth the group changes, between 1 and 2.
	// The second piece also has group 0 when the point it starts from is smooth, and the last piece of a closed curve when
	// the first point is (the last piece of an open curve does not end there).
	uint32 baseVert = 0, baseTVert = 0;
	for (uint c = 0; c < nc; ++c)
	{
		const uint n = (uint)laid.Points[c].size();
		if (!n)
			continue;
		const std::vector<TPointSmoothness> &smooth = laid.Smooth[c];
		const bool closed = shape.Curves[c].Closed;
		const uint pieces = closed ? n : n - 1;
		const uint segVerts = pieces + (closed ? 0 : 1);
		const uint segTVerts = pieces + 1;
		for (sint32 level = 0; level < levels; ++level)
		{
			uint32 group = 0;
			const bool firstSmooth = smooth[0] == PointSmooth;
			for (uint piece = 0; piece < pieces; ++piece)
			{
				const uint32 v1 = baseVert + piece;
				const uint32 v2 = baseVert + (piece + 1) % segVerts;
				const uint32 v3 = v1 + segVerts;
				const uint32 v4 = v2 + segVerts;
				const bool thisSmooth = smooth[piece] == PointSmooth;
				if (piece > 0 && !thisSmooth)
				{
					++group;
					if (group > 2)
						group = 1;
				}
				uint32 smGroup = 1u << group;
				if (group == 0)
					++group;
				if (piece == 1 && thisSmooth)
					smGroup |= 1;
				if (closed && piece == pieces - 1 && firstSmooth)
					smGroup |= 1;
				const uint32 tv1 = baseTVert + piece;
				const uint32 tv2 = tv1 + 1;
				const uint32 tv3 = tv1 + segTVerts;
				const uint32 tv4 = tv2 + segTVerts;
				SExtrudedFace f;
				f.SmGroup = extrusion.Smooth ? smGroup : 0;
				f.MatId = extrusion.GenMatIds ? 2 : 0;
				f.V[0] = v1;
				f.V[1] = v2;
				f.V[2] = v4;
				f.EdgeVis = 1 | 2;
				f.T[0] = extrusion.Mapping ? tv1 : 0;
				f.T[1] = extrusion.Mapping ? tv2 : 0;
				f.T[2] = extrusion.Mapping ? tv4 : 0;
				out.Faces.push_back(f);
				f.V[0] = v1;
				f.V[1] = v4;
				f.V[2] = v3;
				f.EdgeVis = 2 | 4;
				f.T[0] = extrusion.Mapping ? tv1 : 0;
				f.T[1] = extrusion.Mapping ? tv4 : 0;
				f.T[2] = extrusion.Mapping ? tv3 : 0;
				out.Faces.push_back(f);
			}
			baseVert += segVerts;
			baseTVert += segTVerts;
		}
		baseVert += segVerts;
		baseTVert += segTVerts;
	}
	return true;
}

} /* namespace SPLINEMESH */

/* end of file */
