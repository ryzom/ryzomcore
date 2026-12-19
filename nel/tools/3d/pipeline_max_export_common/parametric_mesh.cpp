/**
 * \file parametric_mesh.cpp
 * \brief See parametric_mesh.h.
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

#include "parametric_mesh.h"

#include <cmath>
#include <algorithm>

#include <nel/misc/common.h>

namespace PRIMMESH {

const NLMISC::CClassId CLASSID_BOX(0x00000010, 0x00000000);
const NLMISC::CClassId CLASSID_CYLINDER(0x00000012, 0x00000000);
const NLMISC::CClassId CLASSID_SPHERE(0x00000011, 0x00000000);
const NLMISC::CClassId CLASSID_PLANE(0x081f1dfc, 0x77566f65);

// The Box map verts as the primitive numbers them: three grids, one per axis pair, (lsegs + 1) x
// (hsegs + 1) for the X sides, (wsegs + 1) x (hsegs + 1) for the Y sides and (wsegs + 1) x (lsegs + 1)
// for the Z sides, each running from 0 to 1, opposite sides sharing their grid. A face picks its grid
// by the main axis of its normal and each corner its grid point by rounding its position; the -X, +Y
// and -Z sides run u the other way.
static void boxSharedUVs(const std::vector<NLMISC::CVector> &verts, const std::vector<SPrimTri> &tris,
                         float l, float w, float h, sint ws, sint ls, sint hs,
                         std::vector<NLMISC::CVector> &uvVerts, std::vector<uint32> &uvFaces)
{
	const sint lp = ls + 1, wp = ws + 1, hp = hs + 1;
	const sint xbase = 0, ybase = lp * hp, zbase = lp * hp + hp * wp;
	const NLMISC::CVector va(-w * 0.5f, -l * 0.5f, 0.0f); // the corner the vertices were built from
	if (w == 0.0f) w = 0.0001f;
	if (l == 0.0f) l = 0.0001f;
	if (h == 0.0f) h = 0.0001f;
	const float dw = 1.0f / (float)ws, dl = 1.0f / (float)ls, dh = 1.0f / (float)hs;
	uvVerts.clear();
	float v = 0.0f;
	for (sint iz = 0; iz < hp; ++iz, v += dh)
	{
		float u = 0.0f;
		for (sint iy = 0; iy < lp; ++iy, u += dl)
			uvVerts.push_back(NLMISC::CVector(u, v, 0.0f));
	}
	v = 0.0f;
	for (sint iz = 0; iz < hp; ++iz, v += dh)
	{
		float u = 0.0f;
		for (sint ix = 0; ix < wp; ++ix, u += dw)
			uvVerts.push_back(NLMISC::CVector(u, v, 0.0f));
	}
	v = 0.0f;
	for (sint iy = 0; iy < lp; ++iy, v += dl)
	{
		float u = 0.0f;
		for (sint ix = 0; ix < wp; ++ix, u += dw)
			uvVerts.push_back(NLMISC::CVector(u, v, 0.0f));
	}
	uvFaces.resize(tris.size() * 3);
	for (uint t = 0; t < tris.size(); ++t)
	{
		const NLMISC::CVector &p0 = verts[tris[t].V[0]], &p1 = verts[tris[t].V[1]], &p2 = verts[tris[t].V[2]];
		const NLMISC::CVector n = (p0 - p2) ^ (p1 - p0);
		const float ax = fabsf(n.x), ay = fabsf(n.y), az = fabsf(n.z);
		const int axis = (ax >= ay && ax >= az) ? 0 : (ay >= az ? 1 : 2);
		const bool neg = axis == 0 ? n.x < 0.0f : (axis == 1 ? n.y < 0.0f : n.z < 0.0f);
		for (uint c = 0; c < 3; ++c)
		{
			const NLMISC::CVector &p = verts[tris[t].V[c]];
			sint iu, iv, index;
			switch (axis)
			{
			case 0:
				iu = (sint)(((float)ls * (p.y - va.y) / l) + 0.5f);
				iv = (sint)(((float)hs * (p.z - va.z) / h) + 0.5f);
				if (neg) iu = ls - iu;
				index = xbase + iv * lp + iu;
				break;
			case 1:
				iu = (sint)(((float)ws * (p.x - va.x) / w) + 0.5f);
				iv = (sint)(((float)hs * (p.z - va.z) / h) + 0.5f);
				if (!neg) iu = ws - iu;
				index = ybase + iv * wp + iu;
				break;
			default:
				iu = (sint)(((float)ws * (p.x - va.x) / w) + 0.5f);
				iv = (sint)(((float)ls * (p.y - va.y) / l) + 0.5f);
				if (neg) iu = ws - iu;
				index = zbase + iv * wp + iu;
				break;
			}
			uvFaces[t * 3 + c] = (index >= 0 && index < (sint)uvVerts.size()) ? (uint32)index : 0;
		}
	}
}

bool buildParametricMesh(const NLMISC::CClassId &cid,
                         const std::map<sint32, OLDPBLOCK::SParam> &params,
                         std::vector<NLMISC::CVector> &verts,
                         std::vector<SPrimTri> &tris,
                         std::vector<NLMISC::CVector> *uvVerts,
                         std::vector<uint32> *uvFaces)
{
	if (uvFaces) uvFaces->clear();
	using OLDPBLOCK::paramFloat;
	using OLDPBLOCK::paramInt;
	// a size or a count the file does not give is not taken as zero
	if (!parametersNotGiven(cid, params).empty())
		return false;

	// A Box, Sphere or Cylinder makes its map channel only when its "generate mapping coordinates" is on (parameter 6, 6
	// and 9 of their blocks): without it the mesh has no map channel, and the export plugin leaves the UVs of its corners
	// at zero (the coarse meshes of pr_s1_rotaflore_a and its kin, boxes whose single triangle an Edit Mesh keeps)
	const sint genUVsParam = cid == CLASSID_BOX || cid == CLASSID_SPHERE ? 6 : (cid == CLASSID_CYLINDER ? 9 : -1);
	if (genUVsParam >= 0 && !paramInt(params, genUVsParam))
	{
		if (uvVerts) uvVerts->clear();
		uvVerts = nullptr;
		uvFaces = nullptr;
	}

	// Box (0x10, 0): params 0/1/2 = length/width/height, 3/4/5 = w/l/h segments.
	if (cid == CLASSID_BOX)
	{
		float l = paramFloat(params, 0), w = paramFloat(params, 1), h = paramFloat(params, 2);
		sint ws = std::max(1, paramInt(params, 3));
		sint ls = std::max(1, paramInt(params, 4));
		sint hs = std::max(1, paramInt(params, 5));
		float dx = w / ws, dy = l / ls, dz = h / hs;
		float x0 = -w / 2.0f, y0 = -l / 2.0f;
		sint row = ws + 1;
		sint gridN = (ws + 1) * (ls + 1);
		verts.clear();
		for (sint iy = 0; iy <= ls; ++iy)
			for (sint ix = 0; ix <= ws; ++ix)
				verts.push_back(NLMISC::CVector(x0 + dx * ix, y0 + dy * iy, 0.0f));
		for (sint iy = 0; iy <= ls; ++iy)
			for (sint ix = 0; ix <= ws; ++ix)
				verts.push_back(NLMISC::CVector(x0 + dx * ix, y0 + dy * iy, h));
		std::vector<sint> perIx, perIy;
		for (sint ix = 0; ix < ws; ++ix) { perIx.push_back(ix); perIy.push_back(0); }
		for (sint iy = 0; iy < ls; ++iy) { perIx.push_back(ws); perIy.push_back(iy); }
		for (sint ix = ws; ix > 0; --ix) { perIx.push_back(ix); perIy.push_back(ls); }
		for (sint iy = ls; iy > 0; --iy) { perIx.push_back(0); perIy.push_back(iy); }
		sint perN = (sint)perIx.size();
		for (sint r = 1; r < hs; ++r)
			for (sint k = 0; k < perN; ++k)
				verts.push_back(NLMISC::CVector(x0 + dx * perIx[k], y0 + dy * perIy[k], dz * r));
		#define BOX_RING(v, k) ((v) == 0 ? perIy[(k) % perN] * row + perIx[(k) % perN] \
			: ((v) == hs ? gridN + perIy[(k) % perN] * row + perIx[(k) % perN] \
			: 2 * gridN + ((v) - 1) * perN + ((k) % perN)))
		tris.clear();
		if (uvVerts) uvVerts->clear();
		bool flip = h < 0.0f;
		// Per-side (matId, smoothing-group) tables — corpus-validated against
		// ~/shape_export_dataset/manifest.txt (plain_box, primuv_box, primuv_box_multiseg): the modelling
		// program's Box primitive assigns a distinct matId + smoothing group per face type.
		//   Bottom (z=0):  matId 1, sg 0x02  (script mid=2)
		//   Top (z=h):     matId 0, sg 0x04  (mid=1)
		//   -Y side:       matId 4, sg 0x08  (mid=5)
		//   +X side:       matId 3, sg 0x10  (mid=4)
		//   +Y side:       matId 5, sg 0x20  (mid=6)
		//   -X side:       matId 2, sg 0x40  (mid=3)
		// Perimeter side order in the generator is (-y, +x, +y, -x) — same order as the sideStart
		// table below — so side-index k (0..3) → (matId, sg) = sideAttr[k].
		static const uint32 sideMat[4] = { 4, 3, 5, 2 };
		static const uint32 sideSg[4]  = { 0x08, 0x10, 0x20, 0x40 };
		uint32 curMat = 0;
		uint32 curSg = 0;
		// Triangles in the flip-aware winding; the UVs follow from the finished mesh (boxSharedUVs). Each triangle hides
		// the diagonal of its quad, the edge from its third corner to its first (4), as the meshes the program makes of a box
		// have it (the editable meshes of the test scene converted from boxes of one and of four height segments); swapping
		// the first two corners of a box of negative height takes the diagonal to the second edge (2)
		#define BOX_TRI(a, b, c) do { \
			sint _a = (a), _b = (b), _c = (c); \
			sint _o0 = flip ? _b : _a, _o1 = flip ? _a : _b; \
			SPrimTri _t = { { (uint32)_o0, (uint32)_o1, (uint32)_c }, curMat, curSg, flip ? 2u : 4u }; \
			tris.push_back(_t); \
		} while (0)
		// Negative height inverts the cap roles: the z=0 grid is now functionally the TOP face
		// (facing +Z after the winding flip) and the z=h grid is the BOTTOM, so the matId/sg pairs
		// swap (box01.max, h < 0). The UVs need no swap: they go by the face normal.
		uint32 matLow = flip ? 0 : 1;
		uint32 sgLow = flip ? 0x04 : 0x02;
		uint32 matHigh = flip ? 1 : 0;
		uint32 sgHigh = flip ? 0x02 : 0x04;
		curMat = matLow; curSg = sgLow;
		for (sint iy = 0; iy < ls; ++iy)
			for (sint ix = 0; ix < ws; ++ix)
			{
				sint a = iy * row + ix;
				BOX_TRI(a, a + row, a + row + 1);
				BOX_TRI(a + row + 1, a + 1, a);
			}
		curMat = matHigh; curSg = sgHigh;
		for (sint iy = 0; iy < ls; ++iy)
			for (sint ix = 0; ix < ws; ++ix)
			{
				sint a = gridN + iy * row + ix;
				BOX_TRI(a, a + 1, a + 1 + row);
				BOX_TRI(a + 1 + row, a + row, a);
			}
		sint sideStart[4] = { 0, ws, ws + ls, 2 * ws + ls };
		sint sideLen[4] = { ws, ls, ws, ls };
		for (sint sd = 0; sd < 4; ++sd)
		{
			curMat = sideMat[sd];
			curSg = sideSg[sd];
			// sd 0/2 = -Y/+Y faces (span x,z); sd 1/3 = +X/-X faces (span y,z).
			for (sint v = 0; v < hs; ++v)
				for (sint k = 0; k < sideLen[sd]; ++k)
				{
					sint pk = sideStart[sd] + k;
					sint lo1 = BOX_RING(v, pk), lo2 = BOX_RING(v, pk + 1);
					sint up1 = BOX_RING(v + 1, pk), up2 = BOX_RING(v + 1, pk + 1);
					BOX_TRI(lo1, lo2, up2);
					BOX_TRI(up2, up1, lo1);
				}
		}
		#undef BOX_TRI
		#undef BOX_RING
		if (uvVerts)
		{
			std::vector<NLMISC::CVector> grid;
			std::vector<uint32> gridFaces;
			boxSharedUVs(verts, tris, l, w, h, ws, ls, hs, grid, gridFaces);
			if (uvFaces)
			{
				uvVerts->swap(grid);
				uvFaces->swap(gridFaces);
			}
			else
			{
				// per corner: corner c of tri t is (*uvVerts)[t*3 + c]
				uvVerts->resize(gridFaces.size());
				for (uint i = 0; i < gridFaces.size(); ++i)
					(*uvVerts)[i] = grid[gridFaces[i]];
			}
		}
		return true;
	}

	// Cylinder (0x12, 0): params 0/1 = radius/height, 2/3 = height/cap segments, 4 = sides.
	if (cid == CLASSID_CYLINDER)
	{
		float r = paramFloat(params, 0), h = paramFloat(params, 1);
		sint hs = std::max(1, paramInt(params, 2));
		sint sides = std::max(3, paramInt(params, 4));
		float dz = h / hs;
		// a cylinder of negative height runs its rings the other way round (clockwise), which keeps its faces turned
		// outwards: the collision mesh of col_exterieur (zonematerial-bassin-new_village_c, height -30.73) has the
		// vertices its Edit Mesh kept and cloned there. A ring vertex in the program's arithmetic: the step 2 pi / sides
		// in single precision, the angle the sum of the steps in single precision, each coordinate the cosine (the
		// sine) of the angle times the radius, rounded once, as the reference collision meshes of the lacustre villages
		// have them to the bit
		float delta = 2.0f * (float)NLMISC::Pi / (float)sides;
		if (h < 0.0f)
			delta = -delta;
		verts.clear();
		verts.push_back(NLMISC::CVector(0.0f, 0.0f, 0.0f));
		for (sint v = 0; v <= hs; ++v)
		{
			float a = 0.0f;
			for (sint k = 0; k < sides; ++k)
			{
				verts.push_back(NLMISC::CVector((float)(cos((double)a) * r), (float)(sin((double)a) * r), dz * v));
				a += delta;
			}
		}
		uint32 tc = (uint32)verts.size();
		verts.push_back(NLMISC::CVector(0.0f, 0.0f, h));
		#define CYL_RING(v, k) (1 + (v) * sides + ((k) % sides))
		tris.clear();
		if (uvVerts) uvVerts->clear();
		// Cylinder matId/sg tables (~/shape_export_dataset primuv_cyl):
		//   bottom cap: matId 1, sg 0x01 (mid=2)
		//   sides:      matId 2, sg 0x08 (mid=3, all sides share one smoothing group so a cylinder
		//                                  renders smooth around its perimeter)
		//   top cap:    matId 0, sg 0x01 (mid=1)
		uint32 curMat = 0;
		uint32 curSg = 0;
		// The hidden edges: the spokes of the caps, as the reference collision meshes of the lacustre villages have them
		// on the bottom caps, and the diagonals of the side quads (1: V0-V1, 4: V2-V0)
		uint32 curHidden = 0;
		// clang-format off
		// The program's "Generate Mapping Coords" for Cylinder unwraps the whole cylinder onto a strip:
		//   u = fract(0.75 + k/N) — offset places the seam at k = N/4 (Y+ direction), the
		//     program's conventional cylinder UV origin. Corpus-validated against primuv_cyl (sides=8):
		//     u_ring[0..7] = 0.75, 0.875, 0.0, 0.125, 0.25, 0.375, 0.5, 0.625.
		//   v = z / h  (bottom cap collapses to v=0, side varies with z, top cap collapses to v=1)
		//   Bottom cap center: (0.5, 0). Top cap center: (0.5, 1).
		//
		// Seam handling — some cap-fan tris cross the k = N/4 boundary (u_A of one corner is on
		// one side of the seam, u_B on the other). In the manifest this shows up as an extra UV
		// vert with u < 0 (e.g. U27 = -0.125): the "later" corner keeps continuity by shifting
		// its u by -1. Rule: for each tri, keep adjacent corners' u values within 0.5 of the
		// previous corner by adding ±1 as needed.
		#define CYL_U_BASE(k) (0.75f + (float)((k) % sides) / (float)sides)
		#define CYL_V_SIDE(v) ((float)(v) / (float)hs)
		float cylTriUV[3] = { 0.f, 0.f, 0.f };
		#define CYL_TRI(a, b, c) do { \
			SPrimTri _t = { { (uint32)(a), (uint32)(b), (uint32)(c) }, curMat, curSg, curHidden }; \
			tris.push_back(_t); \
			if (uvVerts) { \
				uvVerts->push_back(NLMISC::CVector(cylTriUV[0], 0.f, 0.f)); \
				uvVerts->push_back(NLMISC::CVector(cylTriUV[1], 0.f, 0.f)); \
				uvVerts->push_back(NLMISC::CVector(cylTriUV[2], 0.f, 0.f)); \
			} \
		} while (0)
		// Fill (u, v) into the two-buffer output. If uvVerts is null, the tri push doesn't read.
		#define CYL_TRI_UV(a, b, c, ua, va, ub, vb, uc, vc) do { \
			SPrimTri _t = { { (uint32)(a), (uint32)(b), (uint32)(c) }, curMat, curSg, curHidden }; \
			tris.push_back(_t); \
			if (uvVerts) { \
				float _uA = (ua), _uB = (ub), _uC = (uc); \
				/* seam fix: keep consecutive |Δu| <= 0.5 within the tri */ \
				while (_uB - _uA > 0.5f) _uB -= 1.0f; \
				while (_uA - _uB > 0.5f) _uB += 1.0f; \
				while (_uC - _uB > 0.5f) _uC -= 1.0f; \
				while (_uB - _uC > 0.5f) _uC += 1.0f; \
				uvVerts->push_back(NLMISC::CVector(_uA, (va), 0.f)); \
				uvVerts->push_back(NLMISC::CVector(_uB, (vb), 0.f)); \
				uvVerts->push_back(NLMISC::CVector(_uC, (vc), 0.f)); \
			} \
		} while (0)
		(void)cylTriUV; // silence unused
		curMat = 1; curSg = 0x01;
		curHidden = 1 | 4;
		for (sint k = 0; k < sides; ++k)
		{
			// Bottom cap fan tri (center, ring[k+1], ring[k]) — v=0 for cap corners.
			CYL_TRI_UV(0, CYL_RING(0, k + 1), CYL_RING(0, k),
			           0.5f, 0.0f,
			           CYL_U_BASE(k + 1), 0.0f,
			           CYL_U_BASE(k), 0.0f);
		}
		curMat = 2; curSg = 0x08;
		for (sint v = 0; v < hs; ++v)
			for (sint k = 0; k < sides; ++k)
			{
				// The sides run u from 0 to 1 around the cylinder, the seam where u passes 1 (towards +Y): u is
				// fract(0.75 + k/N), and the quad across the seam takes the u of its corners on ring vertex k minus 1,
				// as the reference export of an 18-sided cylinder has its sides (the quad of k = 4 and 5)
				float uk = CYL_U_BASE(k), uk1 = CYL_U_BASE(k + 1);
				if (uk >= 1.0f) uk -= 1.0f;
				if (uk1 >= 1.0f) uk1 -= 1.0f;
				if (uk1 < uk) uk -= 1.0f;
				curHidden = 1;
				CYL_TRI_UV(CYL_RING(v, k), CYL_RING(v + 1, k + 1), CYL_RING(v + 1, k),
				           uk, CYL_V_SIDE(v),
				           uk1, CYL_V_SIDE(v + 1),
				           uk, CYL_V_SIDE(v + 1));
				curHidden = 4;
				CYL_TRI_UV(CYL_RING(v, k), CYL_RING(v, k + 1), CYL_RING(v + 1, k + 1),
				           uk, CYL_V_SIDE(v),
				           uk1, CYL_V_SIDE(v),
				           uk1, CYL_V_SIDE(v + 1));
			}
		curMat = 0; curSg = 0x01;
		curHidden = 1 | 4;
		for (sint k = 0; k < sides; ++k)
		{
			// Top cap fan tri (topCenter, ring[k], ring[k+1]) — v=1 for cap corners.
			CYL_TRI_UV(tc, CYL_RING(hs, k), CYL_RING(hs, k + 1),
			           0.5f, 1.0f,
			           CYL_U_BASE(k), 1.0f,
			           CYL_U_BASE(k + 1), 1.0f);
		}
		#undef CYL_TRI
		#undef CYL_TRI_UV
		#undef CYL_U_BASE
		#undef CYL_V_SIDE
		#undef CYL_RING
		// clang-format on
		return true;
	}

	// Sphere (0x11, 0): params 0/1 = radius/segments, 2 = smooth, 3 = hemisphere (0..1),
	// 4 = squash (chop keeps segment density, squash redistributes), 5 = recenter (base-to-pivot).
	if (cid == CLASSID_SPHERE)
	{
		float r = paramFloat(params, 0);
		sint segs = std::max(4, paramInt(params, 1));
		float hemiParam = paramFloat(params, 3);
		sint squash = paramInt(params, 4);
		sint recenter = paramInt(params, 5);
		// Hemisphere path — the sphere primitive's own build (SphereObject::BuildMesh), non-pie form,
		// float accumulation kept as in the source (alt/secang step, last ring altitude forced to
		// hemi). Discovered via the 4 primes_racines sky domes (base sphere must build rows=9
		// rings, hemi=0.5, so the Map Extender cache face count lines up — §10z-quatorze skies).
		if (hemiParam >= 0.00001f)
		{
			if (hemiParam >= 1.0f) hemiParam = 0.9999f;
			float hemi = (1.0f - hemiParam) * (float)NLMISC::Pi;
			float basedelta = 2.0f * (float)NLMISC::Pi / (float)segs;
			float delta2 = basedelta;
			float delta = squash ? 2.0f * hemi / (float)(segs - 2) : basedelta;
			sint rows = squash ? (segs / 2 - 1) : (sint)(hemi / delta) + 1;
			// Legacy A_PLUGIN1 start angle (+Y) — same convention the full-sphere path below uses,
			// corpus-validated (§10g primitive dataset).
			float startAng = (float)NLMISC::Pi / 2.0f;
			verts.clear();
			verts.push_back(NLMISC::CVector(0.0f, 0.0f, r));
			float alt = delta;
			for (sint ix = 1; ix <= rows; ++ix)
			{
				if (ix == rows) alt = hemi;
				float za = (float)cos(alt) * r;
				float secrad = (float)sin(alt) * r;
				float secang = startAng;
				for (sint jx = 0; jx < segs; ++jx)
				{
					verts.push_back(NLMISC::CVector((float)cos(secang) * secrad, (float)sin(secang) * secrad, za));
					secang += delta2;
				}
				alt += delta;
			}
			uint32 bp = (uint32)verts.size();
			verts.push_back(NLMISC::CVector(0.0f, 0.0f, (float)cos(hemi) * r));
			if (recenter)
			{
				// "Base To Pivot" — put the flat part of the hemisphere at z=0.
				float shift = (float)cos(hemi) * r;
				for (uint i = 0; i < verts.size(); ++i)
					verts[i].z -= shift;
			}
			#define SPHH_RING(i, k) (1 + ((i) - 1) * segs + ((k) % segs))
			// clang-format off
			// Texture v advances by basedelta per ROW INDEX (the primitive's genUVs loop does NOT clamp
			// the last row's alt to hemi — texture squashes uniformly); u = k/segs like the full
			// sphere. Per-tri seam shift shared with the full-sphere macro below.
			#define SPHH_V(i) (1.0f - (float)(i) * basedelta / (float)NLMISC::Pi)
			// clang-format on
			tris.clear();
			if (uvVerts) uvVerts->clear();
			uint32 curMat = 1, curSg = 0x01;
			#define SPHH_TRI_UV(a, b, c, ua, va, ub, vb, uc, vc) do { \
				SPrimTri _t = { { (uint32)(a), (uint32)(b), (uint32)(c) }, curMat, curSg }; \
				tris.push_back(_t); \
				if (uvVerts) { \
					float _uA = (ua), _uB = (ub), _uC = (uc); \
					while (_uB - _uA > 0.5f) _uB -= 1.0f; \
					while (_uA - _uB > 0.5f) _uB += 1.0f; \
					while (_uC - _uB > 0.5f) _uC -= 1.0f; \
					while (_uB - _uC > 0.5f) _uC += 1.0f; \
					uvVerts->push_back(NLMISC::CVector(_uA, (va), 0.f)); \
					uvVerts->push_back(NLMISC::CVector(_uB, (vb), 0.f)); \
					uvVerts->push_back(NLMISC::CVector(_uC, (vc), 0.f)); \
				} \
			} while (0)
			#define SPHH_U(k) ((float)((k) % segs) / (float)segs)
			// Top pole fan — smG 1, matID 1 (surface).
			for (sint k = 0; k < segs; ++k)
				SPHH_TRI_UV(0, SPHH_RING(1, k), SPHH_RING(1, k + 1),
				            SPHH_U(k), 1.0f,
				            SPHH_U(k), SPHH_V(1),
				            SPHH_U(k + 1), SPHH_V(1));
			// Middle quad rows — smG 1, matID 1.
			for (sint i = 1; i < rows; ++i)
				for (sint k = 0; k < segs; ++k)
				{
					SPHH_TRI_UV(SPHH_RING(i, k), SPHH_RING(i + 1, k), SPHH_RING(i + 1, k + 1),
					            SPHH_U(k), SPHH_V(i),
					            SPHH_U(k), SPHH_V(i + 1),
					            SPHH_U(k + 1), SPHH_V(i + 1));
					SPHH_TRI_UV(SPHH_RING(i, k), SPHH_RING(i + 1, k + 1), SPHH_RING(i, k + 1),
					            SPHH_U(k), SPHH_V(i),
					            SPHH_U(k + 1), SPHH_V(i + 1),
					            SPHH_U(k + 1), SPHH_V(i));
				}
			// Bottom conic cap — the hemisphere cut disc: smG 2, matID 0 (the primitive's !noHemi cap
			// attributes, distinct from the full sphere's smG 1 / matID 1 cap).
			curMat = 0; curSg = 0x02;
			for (sint k = 0; k < segs; ++k)
				SPHH_TRI_UV(bp, SPHH_RING(rows, k + 1), SPHH_RING(rows, k),
				            SPHH_U(k), SPHH_V(rows + 1),
				            SPHH_U(k + 1), SPHH_V(rows),
				            SPHH_U(k), SPHH_V(rows));
			if (uvVerts && uvFaces)
			{
				// The primitive's own map verts: a (rows + 2) x (segs + 1) grid, row i at v(i), column j at
				// u = j / segs (column segs is the seam copy at u = 1), faces in the order above.
				const sint t1 = segs + 1;
				uvVerts->clear();
				for (sint i = 0; i < rows + 2; ++i)
					for (sint j = 0; j <= segs; ++j)
						uvVerts->push_back(NLMISC::CVector((float)j / (float)segs, SPHH_V(i), 0.0f));
				uvFaces->clear();
				for (sint k = 0; k < segs; ++k)
				{
					uvFaces->push_back(k);
					uvFaces->push_back(t1 + k);
					uvFaces->push_back(t1 + k + 1);
				}
				for (sint i = 1; i < rows; ++i)
					for (sint k = 0; k < segs; ++k)
					{
						const uint32 na = i * t1 + k, nb = na + t1, nc = nb + 1, nd = na + 1;
						uvFaces->push_back(na); uvFaces->push_back(nb); uvFaces->push_back(nc);
						uvFaces->push_back(na); uvFaces->push_back(nc); uvFaces->push_back(nd);
					}
				for (sint k = 0; k < segs; ++k)
				{
					uvFaces->push_back((rows + 1) * t1 + k);
					uvFaces->push_back(rows * t1 + k + 1);
					uvFaces->push_back(rows * t1 + k);
				}
			}
			#undef SPHH_U
			#undef SPHH_TRI_UV
			#undef SPHH_V
			#undef SPHH_RING
			return true;
		}
		sint rows = segs / 2;
		verts.clear();
		verts.push_back(NLMISC::CVector(0.0f, 0.0f, r));
		for (sint i = 1; i < rows; ++i)
		{
			double phi = NLMISC::Pi * i / rows;
			float z = r * (float)cos(phi);
			float rr = r * (float)sin(phi);
			for (sint k = 0; k < segs; ++k)
			{
				double a = NLMISC::Pi / 2.0 + 2.0 * NLMISC::Pi * k / segs;
				verts.push_back(NLMISC::CVector(rr * (float)cos(a), rr * (float)sin(a), z));
			}
		}
		uint32 bp = (uint32)verts.size();
		verts.push_back(NLMISC::CVector(0.0f, 0.0f, -r));
		if (recenter)
		{
			// The primitive applies the base-to-pivot shift for the full sphere too: hemi = π, shift = −r.
			for (uint i = 0; i < verts.size(); ++i)
				verts[i].z += r;
		}
		#define SPH_RING(i, k) (1 + ((i) - 1) * segs + ((k) % segs))
		tris.clear();
		if (uvVerts) uvVerts->clear();
		// clang-format off
		// Sphere: matId 1, sg 0x01 uniformly across the surface (~/shape_export_dataset primuv_sphere).
		// The program's "Generate Mapping Coords" for Sphere: rectangular strip UV, corpus-validated against
		// primuv_sphere (segs=16, rows=8):
		//   u_wrap(k) = k / segs                 (seam at k=0/segs = +Y direction, NO offset unlike
		//                                         Cylinder — corpus-validated)
		//   Ring i (i=1..rows-1) v = 1 - i/rows  (NOT z/r — the program maps by index, not latitude angle)
		//   Top pole v=1, bottom pole v=0.
		//   Pole-fan tri k: pole corner gets u = k/segs (the LOWER-k side of the tri).
		//   Seam-crossing rule: within a tri, keep consecutive |Δu| <= 0.5 by shifting by ±1
		//   (the wrap corner gets u=1.0 instead of 0.0 in the last-side fan tri).
		#define SPH_U_BASE(k) ((float)((k) % segs) / (float)segs)
		#define SPH_V_ROW(i)  (1.0f - (float)(i) / (float)rows)
		#define SPH_TRI_UV(a, b, c, ua, va, ub, vb, uc, vc) do { \
			SPrimTri _t = { { (uint32)(a), (uint32)(b), (uint32)(c) }, 1, 0x01 }; \
			tris.push_back(_t); \
			if (uvVerts) { \
				float _uA = (ua), _uB = (ub), _uC = (uc); \
				while (_uB - _uA > 0.5f) _uB -= 1.0f; \
				while (_uA - _uB > 0.5f) _uB += 1.0f; \
				while (_uC - _uB > 0.5f) _uC -= 1.0f; \
				while (_uB - _uC > 0.5f) _uC += 1.0f; \
				uvVerts->push_back(NLMISC::CVector(_uA, (va), 0.f)); \
				uvVerts->push_back(NLMISC::CVector(_uB, (vb), 0.f)); \
				uvVerts->push_back(NLMISC::CVector(_uC, (vc), 0.f)); \
			} \
		} while (0)
		// clang-format on
		// Top pole fan
		for (sint k = 0; k < segs; ++k)
			SPH_TRI_UV(0, SPH_RING(1, k), SPH_RING(1, k + 1),
			           SPH_U_BASE(k), 1.0f,
			           SPH_U_BASE(k), SPH_V_ROW(1),
			           SPH_U_BASE(k + 1), SPH_V_ROW(1));
		// Middle quad rows
		for (sint i = 1; i < rows - 1; ++i)
			for (sint k = 0; k < segs; ++k)
			{
				SPH_TRI_UV(SPH_RING(i, k), SPH_RING(i + 1, k), SPH_RING(i + 1, k + 1),
				           SPH_U_BASE(k), SPH_V_ROW(i),
				           SPH_U_BASE(k), SPH_V_ROW(i + 1),
				           SPH_U_BASE(k + 1), SPH_V_ROW(i + 1));
				SPH_TRI_UV(SPH_RING(i, k), SPH_RING(i + 1, k + 1), SPH_RING(i, k + 1),
				           SPH_U_BASE(k), SPH_V_ROW(i),
				           SPH_U_BASE(k + 1), SPH_V_ROW(i + 1),
				           SPH_U_BASE(k + 1), SPH_V_ROW(i));
			}
		// Bottom pole fan
		for (sint k = 0; k < segs; ++k)
			SPH_TRI_UV(bp, SPH_RING(rows - 1, k + 1), SPH_RING(rows - 1, k),
			           SPH_U_BASE(k), 0.0f,
			           SPH_U_BASE(k + 1), SPH_V_ROW(rows - 1),
			           SPH_U_BASE(k), SPH_V_ROW(rows - 1));
		#undef SPH_TRI_UV
		#undef SPH_U_BASE
		#undef SPH_V_ROW
		#undef SPH_RING
		return true;
	}

	// Plane (0x081f1dfc, 0x77566f65): params 0/1 = length/width, 2/3 = length/width segments.
	if (cid == CLASSID_PLANE)
	{
		float l = paramFloat(params, 0), w = paramFloat(params, 1);
		sint ls = std::max(1, paramInt(params, 2));
		sint ws = std::max(1, paramInt(params, 3));
		float dx = w / ws, dy = l / ls;
		float x0 = -w / 2.0f, y0 = -l / 2.0f;
		sint row = ws + 1;
		verts.clear();
		for (sint iy = 0; iy <= ls; ++iy)
			for (sint ix = 0; ix <= ws; ++ix)
				verts.push_back(NLMISC::CVector(x0 + dx * ix, y0 + dy * iy, 0.0f));
		tris.clear();
		if (uvVerts) uvVerts->clear();
		// Plane: matId 0, sg 0x01 uniformly (~/shape_export_dataset primuv_plane). UV per corner =
		// (0.5+x/w, 0.5+y/l) — planar mapping over the plane's own XY extent. Both triangles of a cell hide the diagonal
		// (a, c), their second edge (2), as the meshes the program makes of a plane have it (the editable meshes of the test
		// scene converted from planes of one and of two segments each way)
		#define PLANE_UV(IDX) (uvVerts ? uvVerts->push_back(NLMISC::CVector(0.5f + verts[IDX].x / w, 0.5f + verts[IDX].y / l, 0.0f)) : ((void)0))
		for (sint iy = 0; iy < ls; ++iy)
			for (sint ix = 0; ix < ws; ++ix)
			{
				uint32 a = iy * row + ix;
				uint32 b = a + 1;
				uint32 c = a + row + 1;
				uint32 d = a + row;
				SPrimTri t1 = { { d, a, c }, 0, 0x01, 2 };
				tris.push_back(t1);
				PLANE_UV(d); PLANE_UV(a); PLANE_UV(c);
				SPrimTri t2 = { { b, c, a }, 0, 0x01, 2 };
				tris.push_back(t2);
				PLANE_UV(b); PLANE_UV(c); PLANE_UV(a);
			}
		#undef PLANE_UV
		return true;
	}

	return false;
}

std::string parametersNotGiven(const NLMISC::CClassId &cid, const std::map<sint32, OLDPBLOCK::SParam> &params)
{
	// the parameters each generator reads, by index (a cylinder's slice angles only when its slice is on)
	struct SParamName
	{
		sint32 Index;
		const char *Name;
	};
	static const SParamName s_Box[] = { { 0, "length" }, { 1, "width" }, { 2, "height" }, { 3, "width segments" },
		{ 4, "length segments" }, { 5, "height segments" }, { 6, "generate mapping coordinates" }, { -1, nullptr } };
	static const SParamName s_Cylinder[] = { { 0, "radius" }, { 1, "height" }, { 2, "height segments" },
		{ 3, "cap segments" }, { 4, "sides" }, { 6, "slice on" }, { 9, "generate mapping coordinates" }, { -1, nullptr } };
	static const SParamName s_Slice[] = { { 7, "slice from" }, { 8, "slice to" }, { -1, nullptr } };
	static const SParamName s_Sphere[] = { { 0, "radius" }, { 1, "segments" }, { 3, "hemisphere" }, { 4, "squash" },
		{ 5, "base to pivot" }, { 6, "generate mapping coordinates" }, { -1, nullptr } };
	static const SParamName s_Plane[] = { { 0, "length" }, { 1, "width" }, { 2, "length segments" },
		{ 3, "width segments" }, { -1, nullptr } };
	const SParamName *lists[2] = { nullptr, nullptr };
	if (cid == CLASSID_BOX)
		lists[0] = s_Box;
	else if (cid == CLASSID_CYLINDER)
	{
		lists[0] = s_Cylinder;
		if (OLDPBLOCK::paramInt(params, 6) != 0)
			lists[1] = s_Slice;
	}
	else if (cid == CLASSID_SPHERE)
		lists[0] = s_Sphere;
	else if (cid == CLASSID_PLANE)
		lists[0] = s_Plane;
	std::string out;
	for (uint l = 0; l < 2; ++l)
		for (const SParamName *p = lists[l]; p && p->Name; ++p)
			if (params.find(p->Index) == params.end())
				out += NLMISC::toString("%s%s (%d)", out.empty() ? "" : ", ", p->Name, p->Index);
	return out;
}

std::string settingsNotBuilt(const NLMISC::CClassId &cid, const std::map<sint32, OLDPBLOCK::SParam> &params)
{
	std::string out;
	if (cid == CLASSID_CYLINDER)
	{
		const sint32 capSegments = OLDPBLOCK::paramInt(params, 3);
		if (capSegments > 1)
			out += NLMISC::toString("cap segments %d (its caps are built of one ring)", capSegments);
		if (OLDPBLOCK::paramInt(params, 6) != 0)
			out += NLMISC::toString("%sslice from %g to %g as stored (its whole circle is built)", out.empty() ? "" : ", ",
			    OLDPBLOCK::paramFloat(params, 7), OLDPBLOCK::paramFloat(params, 8));
	}
	return out;
}

} /* namespace PRIMMESH */

/* end of file */
