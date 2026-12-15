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

#include <algorithm>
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
	// Straight segments are left without intermediate points, as under the program's Optimize, which the meshes it made
	// of the splines of the graphics folder show on; adaptive is treated as plain steps
	(void)optimize;
	(void)adaptive;
	outPts.clear();
	const std::vector<SPLINESHAPE::SKnot> &ks = spline.Knots;
	uint n = (uint)ks.size();
	if (n == 0) return;
	uint nSeg = spline.Closed ? n : n - 1;
	for (uint i = 0; i < n; ++i)
	{
		outPts.push_back(ks[i].Knot);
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
				outPts.push_back(bez(ks[i], ks[j], (float)s / (float)(steps + 1)));
		}
	}
}

// ---------------------------------------------------------------------------------------------
// The corpus-proven Max morph-cap rule (see spline_mesh.h): XY projection, min-interior-angle
// valid ear, last-min tie-break, reversed ring for negative-area polygons, (prev, ear, next)
// emission, stuck → fail (empty mesh).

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
			// Stuck (self-intersecting projection): Max's cap fails → empty mesh.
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

bool buildSplineMesh(const SPLINESHAPE::SShape &shape, sint steps, bool optimize, bool adaptive,
                     SSplineMesh &out)
{
	out.Verts.clear();
	out.Faces.clear();
	out.NestedCurves = 0;
	// The points of every curve, and which are capped (closed, three points or more)
	const uint nc = (uint)shape.Curves.size();
	std::vector<std::vector<CVector> > pts(nc);
	std::vector<bool> capped(nc, false);
	bool anyCap = false;
	for (uint c = 0; c < nc; ++c)
	{
		tessellateSpline(shape.Curves[c], steps, optimize, adaptive, pts[c]);
		capped[c] = shape.Curves[c].Closed && pts[c].size() >= 3;
		anyCap = anyCap || capped[c];
	}
	if (!anyCap)
		return true; // no closed curve → empty mesh
	for (uint c = 0; c < nc; ++c)
	{
		std::vector<CVector> &p = pts[c];
		const uint32 base = (uint32)out.Verts.size();
		if (capped[c])
		{
			// A curve inside another capped curve is a hole of the cap around it. The program lays a curve
			// counter-clockwise in XY, a hole (inside an odd number of others) clockwise: the points of a curve that
			// runs the other way are reversed
			uint inside = 0;
			for (uint o = 0; o < nc; ++o)
				if (o != c && capped[o] && insideXY(p[0], pts[o]))
					++inside;
			if (inside)
				++out.NestedCurves;
			double area = 0.0;
			for (uint i = 0; i < p.size(); ++i)
			{
				const CVector &a = p[i], &b = p[(i + 1) % p.size()];
				area += (double)a.x * b.y - (double)b.x * a.y;
			}
			if ((inside & 1) ? area > 0.0 : area < 0.0)
				std::reverse(p.begin(), p.end());
			std::vector<SCapTri> tris;
			if (!capPolygon(p, tris))
			{
				out.Verts.clear();
				out.Faces.clear();
				return true; // cap failed → empty mesh (shape02/03 class)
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
	return true;
}

} /* namespace SPLINEMESH */

/* end of file */
