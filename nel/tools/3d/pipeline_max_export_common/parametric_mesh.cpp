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

#include "max_math.h"
#include "uvw_map_mod.h"

namespace PRIMMESH {

const NLMISC::CClassId CLASSID_BOX(0x00000010, 0x00000000);
const NLMISC::CClassId CLASSID_CYLINDER(0x00000012, 0x00000000);
const NLMISC::CClassId CLASSID_SPHERE(0x00000011, 0x00000000);
const NLMISC::CClassId CLASSID_PLANE(0x081f1dfc, 0x77566f65);

// The vertices of a grid of ws by ls cells from (x0, y0), row by row, each coordinate the sum of its steps in single
// precision
static void gridVertices(std::vector<NLMISC::CVector> &verts, float x0, float y0, float z, float dx, float dy, sint ws, sint ls)
{
	float y = y0;
	for (sint iy = 0; iy <= ls; ++iy, y += dy)
	{
		float x = x0;
		for (sint ix = 0; ix <= ws; ++ix, x += dx)
			verts.push_back(NLMISC::CVector(x, y, z));
	}
}

// The mapping of a primitive into the caller's form: its own map verts with three indices per triangle where the caller
// takes the indices, else a map vert per corner (corner c of triangle t is uvVerts[t * 3 + c])
static void storeMapping(std::vector<NLMISC::CVector> &mapVerts, std::vector<uint32> &mapFaces,
    std::vector<NLMISC::CVector> &uvVerts, std::vector<uint32> *uvFaces)
{
	if (uvFaces)
	{
		uvVerts.swap(mapVerts);
		uvFaces->swap(mapFaces);
		return;
	}
	uvVerts.resize(mapFaces.size());
	for (size_t i = 0; i < mapFaces.size(); ++i)
		uvVerts[i] = mapVerts[mapFaces[i]];
}

// The map verts of a Box as the primitive numbers them: three grids, one per axis pair, (lsegs + 1) x
// (hsegs + 1) for the X sides, (wsegs + 1) x (hsegs + 1) for the Y sides and (wsegs + 1) x (lsegs + 1)
// for the Z sides, each running from 0 to 1, opposite sides sharing their grid. A Plane has the same
// three grids, those of a height of no segments, and uses the third.
static void boxMapGrids(sint ws, sint ls, sint hs, std::vector<NLMISC::CVector> &uvVerts)
{
	const sint lp = ls + 1, wp = ws + 1, hp = hs + 1;
	const float dw = 1.0f / (float)ws, dl = 1.0f / (float)ls, dh = hs ? 1.0f / (float)hs : 0.0f;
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
}

// The mapping of a Box (boxMapGrids): a face picks its grid by the main axis of its normal and each corner its grid point by
// rounding its position; the -X, +Y and -Z sides run u the other way.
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
	boxMapGrids(ws, ls, hs, uvVerts);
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

static void addTri(std::vector<SPrimTri> &tris, uint32 a, uint32 b, uint32 c, uint32 matId, uint32 smGroup, uint32 hiddenEdges)
{
	const SPrimTri tri = { { a, b, c }, matId, smGroup, hiddenEdges };
	tris.push_back(tri);
}

// The arc a sliced primitive keeps, in radians: the slice cuts from `from` to `to` counterclockwise, the arc runs from `to` on
// to `from`. A slice between equal angles cuts nothing. In the program's arithmetic, as its sliced cylinders and spheres have
// it to the bit.
static float slicedArc(float from, float to)
{
	const float turn = 2.0f * (float)NLMISC::Pi;
	if (from > to)
		return from - to;
	const float past = turn + from;
	float arc = past - to;
	while (arc <= 0.0f) // (angles more than a turn apart: not seen)
		arc += turn;
	return arc;
}

static void addMapFace(std::vector<uint32> &mapFaces, sint a, sint b, sint c)
{
	mapFaces.push_back((uint32)a);
	mapFaces.push_back((uint32)b);
	mapFaces.push_back((uint32)c);
}

// A ring of a sphere of radius r at an altitude (0 at the top pole): `count` vertices from the angle `start` on,
// counterclockwise from above, and with `axis` one on the axis after them. In the program's arithmetic: the angle the sum of
// its steps in single precision, the radius of the ring kept in double precision, each coordinate rounded once. To the bit for
// the spheres the program printed.
static void sphereRing(std::vector<NLMISC::CVector> &verts, float r, float altitude, float start, float step, sint count, bool axis)
{
	const double ringRadius = sin((double)altitude) * r;
	const float z = (float)(cos((double)altitude) * r);
	float angle = start;
	for (sint k = 0; k < count; ++k)
	{
		verts.push_back(NLMISC::CVector((float)(cos((double)angle) * ringRadius), (float)(sin((double)angle) * ringRadius), z));
		angle += step;
	}
	if (axis)
		verts.push_back(NLMISC::CVector(0.0f, 0.0f, z));
}

// The mapping coordinates of a Cylinder are those a cylindrical UVW Map gives its mesh (UVWMAP::projectMap), its size the
// radius and the height, turned by a quarter so that the seam lies towards +Y: u runs from 0.75 at +X, v from 0 at the
// bottom to 1 at the top. The caps are mapped like the sides, their centres at u 1/2, and share the map verts of the rings;
// a face across the seam takes map verts of its own at u - 1. To the bit, the map verts and their numbering, for the
// Cylinders the program printed.
static void cylinderMapping(const std::vector<NLMISC::CVector> &verts, const std::vector<SPrimTri> &tris, float radius, float height,
    std::vector<NLMISC::CVector> &mapVerts, std::vector<uint32> &mapFaces)
{
	using namespace MAXMATH;
	std::vector<Point3M> points(verts.size());
	for (size_t i = 0; i < verts.size(); ++i)
	{
		points[i].x = verts[i].x;
		points[i].y = verts[i].y;
		points[i].z = verts[i].z;
	}
	std::vector<sint32> faceVerts(tris.size() * 3);
	for (size_t t = 0; t < tris.size(); ++t)
		for (uint c = 0; c < 3; ++c)
			faceVerts[t * 3 + c] = (sint32)tris[t].V[c];
	Matrix3M size = Matrix3M::identity();
	size.m[0][0] = size.m[1][1] = radius;
	size.m[2][2] = height;
	Matrix3M centre = Matrix3M::identity();
	centre.m[3][2] = height * 0.5f;
	UVWMAP::SProjection projection;
	projection.Type = UVWMAP::MAP_CYLINDRICAL;
	projection.ObjectToMap = inverseM3(size * rotateAxisM3(Matrix3M::identity(), 2, -(double)((float)NLMISC::Pi * 0.5f)) * centre);
	std::map<int, UVWMAP::SMeshView::SChannel> maps;
	UVWMAP::SMeshView mesh;
	mesh.Verts = &points;
	mesh.FaceVerts = &faceVerts;
	mesh.FaceFlags = NULL;
	mesh.FaceSel = NULL;
	mesh.Maps = &maps;
	UVWMAP::projectMap(projection, mesh, 1);
	mapVerts.swap(maps[1].UVs);
	mapFaces.assign(maps[1].FaceUVs.begin(), maps[1].FaceUVs.end());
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
	using OLDPBLOCK::paramOn;
	// a size or a count the file does not give is not taken as zero
	if (!parametersNotGiven(cid, params).empty())
		return false;

	// A primitive makes its map channel only when its "generate mapping coordinates" is on (parameter 9 of a Cylinder's
	// block, 6 of the others'): without it the mesh has no map channel, and the export plugin leaves the UVs of its corners
	// at zero (the coarse meshes of pr_s1_rotaflore_a and its kin, boxes whose single triangle an Edit Mesh keeps)
	if (!paramOn(params, cid == CLASSID_CYLINDER ? 9 : 6))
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
		// The coordinates of a grid add up its steps in single precision; the sides of a ring start each at its corner and add
		// the steps up or take them off, so that a ring's vertices are not always those of the grids
		verts.clear();
		gridVertices(verts, x0, y0, 0.0f, dx, dy, ws, ls);
		gridVertices(verts, x0, y0, h, dx, dy, ws, ls);
		std::vector<sint> perIx, perIy;
		for (sint ix = 0; ix < ws; ++ix) { perIx.push_back(ix); perIy.push_back(0); }
		for (sint iy = 0; iy < ls; ++iy) { perIx.push_back(ws); perIy.push_back(iy); }
		for (sint ix = ws; ix > 0; --ix) { perIx.push_back(ix); perIy.push_back(ls); }
		for (sint iy = ls; iy > 0; --iy) { perIx.push_back(0); perIy.push_back(iy); }
		sint perN = (sint)perIx.size();
		for (sint r = 1; r < hs; ++r)
		{
			const float z = dz * r;
			float x = x0, y = y0;
			for (sint ix = 0; ix < ws; ++ix, x += dx)
				verts.push_back(NLMISC::CVector(x, y, z));
			x = -x0;
			for (sint iy = 0; iy < ls; ++iy, y += dy)
				verts.push_back(NLMISC::CVector(x, y, z));
			y = -y0;
			for (sint ix = 0; ix < ws; ++ix, x -= dx)
				verts.push_back(NLMISC::CVector(x, y, z));
			x = x0;
			for (sint iy = 0; iy < ls; ++iy, y -= dy)
				verts.push_back(NLMISC::CVector(x, y, z));
		}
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
		// table below — so side-index k (0..3) → (matId, sg) = sideAttr[k]; a negative size, see below.
		const uint32 sideMat[4] = { w < 0.0f ? 5u : 4u, l < 0.0f ? 2u : 3u, w < 0.0f ? 4u : 5u, l < 0.0f ? 3u : 2u };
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
		// The smoothing group of a face goes by the grid it was made of, its material id by the way it faces, as its UVs do
		// (up 0, down 1, -X 2, +X 3, -Y 4, +Y 5). The two part in a box of a negative size: a negative height turns the
		// winding, so that the grid at z = 0 faces up (box01.max), and a negative length or width leaves the winding and
		// mirrors the box, whose faces then look inwards.
		const bool lowFacesUp = flip != ((l < 0.0f) != (w < 0.0f));
		uint32 matLow = lowFacesUp ? 0 : 1;
		uint32 sgLow = 0x02;
		uint32 matHigh = lowFacesUp ? 1 : 0;
		uint32 sgHigh = 0x04;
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
			storeMapping(grid, gridFaces, *uvVerts, uvFaces);
		}
		return true;
	}

	// Cylinder (0x12, 0): params 0/1 = radius/height, 2/3 = height/cap segments, 4 = sides, 5 = smooth, 6 = slice on,
	// 7/8 = slice from/to (radians), 9 = generate mapping coordinates.
	if (cid == CLASSID_CYLINDER)
	{
		const float r = paramFloat(params, 0), h = paramFloat(params, 1);
		const sint hs = std::max(1, paramInt(params, 2));
		const sint cs = std::max(1, paramInt(params, 3));
		const sint sides = std::max(3, paramInt(params, 4));
		const bool smooth = params.find(5) == params.end() || paramOn(params, 5);
		const bool sliced = paramOn(params, 6);
		// The rings from the bottom up: those inside the bottom cap from its centre outwards, those of the side, those inside
		// the top cap inwards. A whole cylinder has one more vertex at each end, the centres of its caps; a sliced one has one
		// on its axis before each ring, those evenly spaced over its height, and its rings have a vertex at both ends of the arc.
		const sint inner = cs - 1, rings = 2 * inner + hs + 1;
		// A ring vertex in the program's arithmetic: the angle the sum of the steps in single precision, each coordinate the
		// cosine (the sine) of the angle times the radius of the ring, rounded once, as the reference collision meshes of the
		// lacustre villages have them to the bit. A cylinder of negative height runs its rings the other way round (clockwise,
		// a sliced one from the other end of its arc), which keeps its faces turned outwards: the collision mesh of
		// col_exterieur (zonematerial-bassin-new_village_c, height -30.73) has the vertices its Edit Mesh kept and cloned there.
		float start = 0.0f, arc = 2.0f * (float)NLMISC::Pi;
		if (sliced)
		{
			start = paramFloat(params, 8);
			arc = slicedArc(paramFloat(params, 7), start);
			if (h < 0.0f)
				start += arc;
		}
		float step = arc / (float)sides;
		if (h < 0.0f)
			step = -step;
		const sint ringSize = sliced ? sides + 1 : sides, stride = sliced ? ringSize + 1 : ringSize;
		verts.clear();
		if (!sliced)
			verts.push_back(NLMISC::CVector(0.0f, 0.0f, 0.0f));
		for (sint i = 0; i < rings; ++i)
		{
			double radius = r; // (kept in double precision)
			float z;
			if (i < inner)
			{
				const float share = (float)(i + 1) / (float)cs;
				radius = (double)r * share;
				z = 0.0f;
			}
			else if (i <= inner + hs)
			{
				const float share = (float)(i - inner) / (float)hs;
				z = h * share;
			}
			else
			{
				const float share = (float)(i - inner - hs) / (float)cs;
				radius = (double)r * (1.0f - share);
				z = h;
			}
			if (sliced)
			{
				const float share = (float)i / (float)(rings - 1);
				verts.push_back(NLMISC::CVector(0.0f, 0.0f, h * share));
			}
			float a = start;
			for (sint k = 0; k < ringSize; ++k)
			{
				verts.push_back(NLMISC::CVector((float)(cos((double)a) * radius), (float)(sin((double)a) * radius), z));
				a += step;
			}
		}
		if (!sliced)
			verts.push_back(NLMISC::CVector(0.0f, 0.0f, h));
#define CYL_RING(i, k) (uint32)(1 + (i) * stride + (k) % ringSize)
		const uint32 bottom = 0, top = sliced ? (uint32)((rings - 1) * stride) : (uint32)verts.size() - 1;
		// Material ids and smoothing groups: the bottom cap 1 and group 1, the sides 2 and group 8 (one group: the side is
		// smooth all around; none without smooth), the top cap 0 and group 1, the walls of a slice 3 and 4 and groups 2 and 4.
		// Of the caps the faces around the centre have these ids, and the bands around those the id of the other cap.
		// The hidden edges (1: V0-V1, 2: V1-V2, 4: V2-V0): the diagonals of the quads, and the spokes of a cap of one segment,
		// except at the ends of an arc. A cap of more segments shows its spokes, but for one a slice hides.
		tris.clear();
		const uint32 spokes = cs == 1 ? 1 | 4 : 0;
		for (sint k = 0; k < sides; ++k)
		{
			uint32 hidden = spokes;
			if (sliced && k == 0)
				hidden &= ~4u;
			if (sliced && k == sides - 1)
				hidden = 4;
			addTri(tris, bottom, CYL_RING(0, k + 1), CYL_RING(0, k), 1, 0x01, hidden);
		}
		for (sint i = 0; i + 1 < rings; ++i)
		{
			const bool side = i >= inner && i < inner + hs;
			const uint32 matId = side ? 2 : (i < inner ? 0 : 1), smGroup = side ? (smooth ? 0x08 : 0) : 0x01;
			const uint32 axis = (uint32)(i * stride), axisUp = axis + (uint32)stride;
			if (sliced)
			{
				addTri(tris, axis, CYL_RING(i + 1, 0), axisUp, 3, 0x02, 1 | 2);
				addTri(tris, axis, CYL_RING(i, 0), CYL_RING(i + 1, 0), 3, 0x02, 1 | 4);
			}
			for (sint k = 0; k < sides; ++k)
			{
				addTri(tris, CYL_RING(i, k), CYL_RING(i + 1, k + 1), CYL_RING(i + 1, k), matId, smGroup, 1);
				addTri(tris, CYL_RING(i, k), CYL_RING(i, k + 1), CYL_RING(i + 1, k + 1), matId, smGroup, 4);
			}
			if (sliced)
			{
				addTri(tris, CYL_RING(i, sides), axisUp, CYL_RING(i + 1, sides), 4, 0x04, 1 | 2);
				addTri(tris, CYL_RING(i, sides), axis, axisUp, 4, 0x04, 1 | 4);
			}
		}
		for (sint k = 0; k < sides; ++k)
		{
			uint32 hidden = spokes;
			if (sliced && k == sides - 1)
				hidden &= ~4u;
			if (sliced && k == 0)
				hidden = 4;
			addTri(tris, top, CYL_RING(rings - 1, k), CYL_RING(rings - 1, k + 1), 0, 0x01, hidden);
		}
#undef CYL_RING
		if (uvVerts)
		{
			std::vector<NLMISC::CVector> mapVerts;
			std::vector<uint32> mapFaces;
			cylinderMapping(verts, tris, r, h, mapVerts, mapFaces);
			storeMapping(mapVerts, mapFaces, *uvVerts, uvFaces);
		}
		return true;
	}

	// Sphere (0x11, 0): params 0/1 = radius/segments, 2 = smooth, 3 = hemisphere (0..1),
	// 4 = squash (chop keeps segment density, squash redistributes), 5 = recenter (base-to-pivot),
	// 6 = generate mapping coordinates, 7 = slice on, 8/9 = slice from/to (radians).
	if (cid == CLASSID_SPHERE)
	{
		const float r = paramFloat(params, 0);
		const sint segs = std::max(4, paramInt(params, 1));
		const uint32 smooth = params.find(2) == params.end() || paramOn(params, 2) ? 0x01 : 0;
		float hemiParam = paramFloat(params, 3);
		const bool hemisphere = hemiParam >= 0.00001f;
		if (hemiParam >= 1.0f)
			hemiParam = 0.9999f;
		const bool sliced = paramOn(params, 7);
		// The rings from the top pole down, `step` radians of altitude apart, and below the last one the pole, or for a
		// hemisphere the centre of the disc it is cut at (altitude `cut`, which its last ring has). The steps of the altitude
		// add up in single precision, as those around a ring do (sphereRing).
		const float overSegments = 1.0f / (float)segs;
		const float turnStep = 2.0f * (float)NLMISC::Pi * overSegments;
		const float cut = hemisphere ? (1.0f - hemiParam) * (float)NLMISC::Pi : (float)NLMISC::Pi;
		const bool squash = hemisphere && paramOn(params, 4);
		const float step = squash ? 2.0f * cut / (float)(segs - 2) : turnStep;
		const sint rings = !hemisphere || squash ? segs / 2 - 1 : (sint)(cut / step) + 1;
		// Around, a whole sphere has segs vertices; a sliced one the two ends of its arc and, after them, one on the axis
		float start = (float)NLMISC::Pi / 2.0f, aroundStep = turnStep;
		if (sliced)
		{
			// (the arc of a sphere cut from the larger angle to the smaller is measured between the two taken from a whole turn)
			const float turn = 2.0f * (float)NLMISC::Pi, from = paramFloat(params, 8), to = paramFloat(params, 9);
			aroundStep = (from > to ? slicedArc(turn - to, turn - from) : slicedArc(from, to)) * overSegments;
			start += to;
		}
		const sint ringSize = sliced ? segs + 2 : segs;
		verts.clear();
		verts.push_back(NLMISC::CVector(0.0f, 0.0f, r));
		float altitude = step;
		for (sint i = 1; i <= rings; ++i)
		{
			sphereRing(verts, r, hemisphere && i == rings ? cut : altitude, start, aroundStep, sliced ? segs + 1 : segs, sliced);
			altitude += step;
		}
		// (the disc of a sliced hemisphere has the axis vertex of the last ring for its centre)
		const bool ownBottom = !hemisphere || !sliced;
		const uint32 bottom = ownBottom ? (uint32)verts.size() : (uint32)verts.size() - 1;
		const float bottomCos = (float)cos((double)cut);
		if (ownBottom)
			verts.push_back(NLMISC::CVector(0.0f, 0.0f, bottomCos * r));
		if (paramOn(params, 5))
		{
			// "Base To Pivot": the flat part of a hemisphere, or the bottom of a sphere, at z = 0
			const float base = (float)(cos((double)cut) * r);
			for (size_t i = 0; i < verts.size(); ++i)
				verts[i].z -= base;
		}
// Material id 1 and smoothing group 1 (none without smooth), the disc of a hemisphere id 0 and group 2, the walls of a
// slice ids 2 and 3 and groups 4 and 8 (without smooth the disc and the walls are assumed to keep theirs, as the caps
// and walls of a cylinder do). Hidden are the diagonals of the quads; every spoke is visible.
#define SPH_RING(i, k) (uint32)(1 + (i) * ringSize + (k) % ringSize)
		tris.clear();
		for (sint k = 0; k < ringSize; ++k)
			addTri(tris, 0, SPH_RING(0, k), SPH_RING(0, k + 1), k < segs ? 1 : 2 + k - segs, k < segs ? smooth : 4u << (k - segs), 0);
		for (sint i = 0; i + 1 < rings; ++i)
		{
			for (sint k = 0; k < ringSize; ++k)
			{
				const uint32 matId = k < segs ? 1 : 2 + k - segs, smGroup = k < segs ? smooth : 4u << (k - segs);
				addTri(tris, SPH_RING(i, k), SPH_RING(i + 1, k), SPH_RING(i + 1, k + 1), matId, smGroup, 4);
				addTri(tris, SPH_RING(i, k), SPH_RING(i + 1, k + 1), SPH_RING(i, k + 1), matId, smGroup, 1);
			}
		}
		const sint bottomFaces = ownBottom ? ringSize : segs;
		for (sint k = 0; k < bottomFaces; ++k)
			addTri(tris, bottom, SPH_RING(rings - 1, k + 1), SPH_RING(rings - 1, k), k < segs ? (hemisphere ? 0 : 1) : 2 + k - segs,
			    k < segs ? (hemisphere ? 0x02 : smooth) : 4u << (k - segs), 0);
#undef SPH_RING
		if (uvVerts)
		{
			// Its map verts: a grid of rings + 2 rows (the poles, or the centre of the disc, one each) by segs + 1 columns (the
			// last the seam's copy at u = 1). u is the angle around from the first vertex over 2 pi, v 1 at the top less the
			// altitude over pi, the altitude of the row in steps of a whole sphere, also in a hemisphere, whatever its last ring.
			// Both angles add up in single precision and are multiplied with the single precision reciprocals: the reference
			// export has all 21 columns and 11 rows of a sphere of 20 segments so to the bit, the last column at 1.00000024. A
			// sliced sphere has three columns more, at u 1, 0 and 1: its first wall runs between the first two of them, its second
			// between the last two. A face of a pole takes the column of its first ring vertex there, one of a wall the middle one.
			const sint columns = sliced ? segs + 4 : segs + 1;
			const float overTurn = 1.0f / (2.0f * (float)NLMISC::Pi), overPi = 1.0f / (float)NLMISC::Pi;
			std::vector<NLMISC::CVector> mapVerts;
			std::vector<uint32> mapFaces;
			float down = 0.0f;
			for (sint i = 0; i < rings + 2; ++i)
			{
				const float fromTop = down * overPi;
				float turn = 0.0f;
				for (sint j = 0; j <= segs; ++j)
				{
					mapVerts.push_back(NLMISC::CVector(turn * overTurn, 1.0f - fromTop, 0.0f));
					turn += aroundStep;
				}
				for (sint j = segs + 1; j < columns; ++j)
					mapVerts.push_back(NLMISC::CVector(j == segs + 2 ? 0.0f : 1.0f, 1.0f - fromTop, 0.0f));
				down += turnStep;
			}
// (the column of ring vertex k, and the one a pole's face takes)
#define SPH_COLUMN(k) ((k) < segs ? (k) : (k) + 1)
#define SPH_POLE_COLUMN(k) ((k) < segs ? (k) : segs + 2)
			for (sint k = 0; k < ringSize; ++k)
				addMapFace(mapFaces, SPH_POLE_COLUMN(k), columns + SPH_COLUMN(k), columns + SPH_COLUMN(k) + 1);
			for (sint i = 1; i < rings; ++i)
			{
				for (sint k = 0; k < ringSize; ++k)
				{
					const sint upper = i * columns + SPH_COLUMN(k), lower = upper + columns;
					addMapFace(mapFaces, upper, lower, lower + 1);
					addMapFace(mapFaces, upper, lower + 1, upper + 1);
				}
			}
			for (sint k = 0; k < bottomFaces; ++k)
				addMapFace(mapFaces, (rings + 1) * columns + SPH_POLE_COLUMN(k), rings * columns + SPH_COLUMN(k) + 1, rings * columns + SPH_COLUMN(k));
#undef SPH_POLE_COLUMN
#undef SPH_COLUMN
			storeMapping(mapVerts, mapFaces, *uvVerts, uvFaces);
		}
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
		gridVertices(verts, x0, y0, 0.0f, dx, dy, ws, ls);
		const uint32 matId = (l < 0.0f) != (w < 0.0f) ? 1 : 0;
		tris.clear();
		// Plane: sg 0x01, matId 0, or 1 where a negative size makes it face down (as a Box, whose generator it shares). Both triangles of a cell hide the diagonal
		// (a, c), their second edge (2), as the meshes the program makes of a plane have it (the editable meshes of the test
		// scene converted from planes of one and of two segments each way). Its map verts are those of a Box (boxSharedUVs)
		for (sint iy = 0; iy < ls; ++iy)
			for (sint ix = 0; ix < ws; ++ix)
			{
				uint32 a = iy * row + ix;
				uint32 b = a + 1;
				uint32 c = a + row + 1;
				uint32 d = a + row;
				addTri(tris, d, a, c, matId, 0x01, 2);
				addTri(tris, b, c, a, matId, 0x01, 2);
			}
		if (uvVerts)
		{
			std::vector<NLMISC::CVector> grid;
			std::vector<uint32> gridFaces;
			boxSharedUVs(verts, tris, l, w, 0.0f, ws, ls, 0, grid, gridFaces);
			storeMapping(grid, gridFaces, *uvVerts, uvFaces);
		}
		return true;
	}

	return false;
}

std::string parametersNotGiven(const NLMISC::CClassId &cid, const std::map<sint32, OLDPBLOCK::SParam> &params)
{
	// the parameters each generator reads, by index (the angles of a slice only when it is on)
	struct SParamName
	{
		sint32 Index;
		const char *Name;
	};
	static const SParamName s_Box[] = { { 0, "length" }, { 1, "width" }, { 2, "height" }, { 3, "width segments" },
		{ 4, "length segments" }, { 5, "height segments" }, { 6, "generate mapping coordinates" }, { -1, nullptr } };
	static const SParamName s_Cylinder[] = { { 0, "radius" }, { 1, "height" }, { 2, "height segments" },
		{ 3, "cap segments" }, { 4, "sides" }, { 6, "slice on" }, { 9, "generate mapping coordinates" }, { -1, nullptr } };
	static const SParamName s_CylinderSlice[] = { { 7, "slice from" }, { 8, "slice to" }, { -1, nullptr } };
	static const SParamName s_SphereSlice[] = { { 8, "slice from" }, { 9, "slice to" }, { -1, nullptr } };
	static const SParamName s_Sphere[] = { { 0, "radius" }, { 1, "segments" }, { 3, "hemisphere" }, { 4, "squash" },
		{ 5, "base to pivot" }, { 6, "generate mapping coordinates" }, { -1, nullptr } };
	static const SParamName s_Plane[] = { { 0, "length" }, { 1, "width" }, { 2, "length segments" },
		{ 3, "width segments" }, { 6, "generate mapping coordinates" }, { -1, nullptr } };
	const SParamName *lists[2] = { nullptr, nullptr };
	if (cid == CLASSID_BOX)
		lists[0] = s_Box;
	else if (cid == CLASSID_CYLINDER)
	{
		lists[0] = s_Cylinder;
		if (OLDPBLOCK::paramOn(params, 6))
			lists[1] = s_CylinderSlice;
	}
	else if (cid == CLASSID_SPHERE)
	{
		lists[0] = s_Sphere;
		if (OLDPBLOCK::paramOn(params, 7))
			lists[1] = s_SphereSlice;
	}
	else if (cid == CLASSID_PLANE)
		lists[0] = s_Plane;
	std::string out;
	for (uint l = 0; l < 2; ++l)
		for (const SParamName *p = lists[l]; p && p->Name; ++p)
			if (params.find(p->Index) == params.end())
				out += NLMISC::toString("%s%s (%d)", out.empty() ? "" : ", ", p->Name, p->Index);
	return out;
}

} /* namespace PRIMMESH */

/* end of file */
