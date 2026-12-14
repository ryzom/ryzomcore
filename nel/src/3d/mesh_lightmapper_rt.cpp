// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2019-2026  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as
// published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.

#include "std3d.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "nel/misc/triangle.h"
#include "nel/misc/bsphere.h"
#include "nel/misc/plane.h"
#include "nel/misc/atomic.h"
#include "nel/3d/texture_file.h"
#include "nel/3d/mesh_lightmapper.h"

#include "mesh_lightmapper_rt.h"

using namespace std;
using namespace NLMISC;

namespace NL3D
{

// ***********************************************************************************************
// SLightBuild
// ***********************************************************************************************

SLightBuild::SLightBuild()
    : Src(nullptr)
    , SceneIndex(0)
    , Type(CLightmapLight::LightPoint)
    , rRadiusMin(0.f)
    , rRadiusMax(0.f)
    , rHotspot(0.f)
    , rFallof(0.f)
    , bCastShadow(false)
    , bAmbientOnly(false)
    , rMult(1.f)
    , ProjBitmap(nullptr)
    , rSoftShadowRadius(0.f)
    , rSoftShadowConeLength(0.f)
    , LightGroup(0)
    , rDirRadius(0.f)
{
}

void SLightBuild::init(const CLightmapLight &src, uint32 sceneIndex)
{
	Src = &src;
	SceneIndex = sceneIndex;
	Type = src.Type;
	Position = src.Position;
	Direction = src.Direction;
	rRadiusMin = src.rRadiusMin;
	rRadiusMax = src.rRadiusMax;
	rHotspot = src.rHotspot;
	rFallof = src.rFallof;
	Ambient = src.Ambient;
	Diffuse = src.Diffuse;
	Specular = src.Specular;
	bCastShadow = src.bCastShadow;
	bAmbientOnly = src.bAmbientOnly;
	rMult = src.rMult;
	ProjBitmap = &src.ProjBitmap;
	mProj = src.mProj;
	rSoftShadowRadius = src.rSoftShadowRadius;
	rSoftShadowConeLength = src.rSoftShadowConeLength;
	LightGroup = src.LightGroup;
	rDirRadius = 0.f;
}

// ***********************************************************************************************
// CRTPointCells
// ***********************************************************************************************

// The grid indices of the original CRTLightAccelPoint
enum
{
	kUp = 0,
	kDown,
	kLeft,
	kRight,
	kFront,
	kBack
};

// -----------------------------------------------------------------------------------------------
CRTPointCells::CRTPointCells()
{
	// The grid bases of the original constructor (kUp keeps the identity)
	CMatrix tmp;
	CVector I, J, K;

	I = CVector(1, 0, 0);
	J = CVector(0, -1, 0);
	K = CVector(0, 0, -1);
	tmp.identity();
	tmp.setRot(I, J, K, true);
	_Basis[kDown] = tmp;

	I = CVector(0, 0, 1);
	J = CVector(0, 1, 0);
	K = CVector(-1, 0, 0);
	tmp.identity();
	tmp.setRot(I, J, K, true);
	_Basis[kLeft] = tmp;

	I = CVector(0, 0, -1);
	J = CVector(0, 1, 0);
	K = CVector(1, 0, 0);
	tmp.identity();
	tmp.setRot(I, J, K, true);
	_Basis[kRight] = tmp;

	I = CVector(1, 0, 0);
	J = CVector(0, 0, 1);
	K = CVector(0, -1, 0);
	tmp.identity();
	tmp.setRot(I, J, K, true);
	_Basis[kFront] = tmp;

	I = CVector(1, 0, 0);
	J = CVector(0, 0, -1);
	K = CVector(0, 1, 0);
	tmp.identity();
	tmp.setRot(I, J, K, true);
	_Basis[kBack] = tmp;

	// create(64): every grid 64x64, element size 1/64
	_EltSize = 1.0f / ((float)GridSize);

	// The clip pyramids and projection planes of the original insertion
	CPlane *p;
	p = _Pyramid[kUp];
	p[0].make(CVector(0, 0, 0), CVector(-1, -1, +1), CVector(+1, -1, +1));
	p[1].make(CVector(0, 0, 0), CVector(+1, -1, +1), CVector(+1, +1, +1));
	p[2].make(CVector(0, 0, 0), CVector(+1, +1, +1), CVector(-1, +1, +1));
	p[3].make(CVector(0, 0, 0), CVector(-1, +1, +1), CVector(-1, -1, +1));
	_GridPlane[kUp].make(CVector(0, 0, 1), CVector(0, 0, 0.5));
	p = _Pyramid[kDown];
	p[0].make(CVector(0, 0, 0), CVector(+1, -1, -1), CVector(-1, -1, -1));
	p[1].make(CVector(0, 0, 0), CVector(-1, -1, -1), CVector(-1, +1, -1));
	p[2].make(CVector(0, 0, 0), CVector(-1, +1, -1), CVector(+1, +1, -1));
	p[3].make(CVector(0, 0, 0), CVector(+1, +1, -1), CVector(+1, -1, -1));
	_GridPlane[kDown].make(CVector(0, 0, -1), CVector(0, 0, -0.5));
	p = _Pyramid[kLeft];
	p[0].make(CVector(0, 0, 0), CVector(-1, -1, -1), CVector(-1, -1, +1));
	p[1].make(CVector(0, 0, 0), CVector(-1, -1, +1), CVector(-1, +1, +1));
	p[2].make(CVector(0, 0, 0), CVector(-1, +1, +1), CVector(-1, +1, -1));
	p[3].make(CVector(0, 0, 0), CVector(-1, +1, -1), CVector(-1, -1, -1));
	_GridPlane[kLeft].make(CVector(-1, 0, 0), CVector(-0.5, 0, 0));
	p = _Pyramid[kRight];
	p[0].make(CVector(0, 0, 0), CVector(+1, -1, +1), CVector(+1, -1, -1));
	p[1].make(CVector(0, 0, 0), CVector(+1, -1, -1), CVector(+1, +1, -1));
	p[2].make(CVector(0, 0, 0), CVector(+1, +1, -1), CVector(+1, +1, +1));
	p[3].make(CVector(0, 0, 0), CVector(+1, +1, +1), CVector(+1, -1, +1));
	_GridPlane[kRight].make(CVector(1, 0, 0), CVector(0.5, 0, 0));
	p = _Pyramid[kFront];
	p[0].make(CVector(0, 0, 0), CVector(-1, -1, -1), CVector(+1, -1, -1));
	p[1].make(CVector(0, 0, 0), CVector(+1, -1, -1), CVector(+1, -1, +1));
	p[2].make(CVector(0, 0, 0), CVector(+1, -1, +1), CVector(-1, -1, +1));
	p[3].make(CVector(0, 0, 0), CVector(-1, -1, +1), CVector(-1, -1, -1));
	_GridPlane[kFront].make(CVector(0, -1, 0), CVector(0, -0.5, 0));
	p = _Pyramid[kBack];
	p[0].make(CVector(0, 0, 0), CVector(+1, +1, +1), CVector(+1, +1, -1));
	p[1].make(CVector(0, 0, 0), CVector(+1, +1, -1), CVector(-1, +1, -1));
	p[2].make(CVector(0, 0, 0), CVector(-1, +1, -1), CVector(-1, +1, +1));
	p[3].make(CVector(0, 0, 0), CVector(-1, +1, +1), CVector(+1, +1, +1));
	_GridPlane[kBack].make(CVector(0, 1, 0), CVector(0, 0.5, 0));
}

// -----------------------------------------------------------------------------------------------
// CQuadGrid<T>::selectQuads after the change of basis (the cells an insertion or a selection covers)
void CRTPointCells::selectQuads(uint32 grid, const CVector &bboxmin, const CVector &bboxmax,
    sint &x0, sint &x1, sint &y0, sint &y1) const
{
	CVector bmin = _Basis[grid] * bboxmin;
	CVector bmax = _Basis[grid] * bboxmax;

	CVector bminp, bmaxp;
	bminp = bmin;
	bmaxp = bmax;
	bmin.minof(bminp, bmaxp);
	bmax.maxof(bminp, bmaxp);
	bmin /= _EltSize;
	bmax /= _EltSize;
	x0 = (sint)(floor(bmin.x));
	x1 = (sint)(ceil(bmax.x));
	y0 = (sint)(floor(bmin.y));
	y1 = (sint)(ceil(bmax.y));

	// Very special case where the bbox.size==0 AND position is JUST on an edge of a case.
	if (x0 == x1)
		x1++;
	if (y0 == y1)
		y1++;

	// Manage tiling.
	const sint size = GridSize;
	if (x1 - x0 >= size)
		x0 = 0, x1 = size;
	else
	{
		x0 &= size - 1;
		x1 &= size - 1;
		if (x1 <= x0)
			x1 += size;
	}
	if (y1 - y0 >= size)
		y0 = 0, y1 = size;
	else
	{
		y0 &= size - 1;
		y1 &= size - 1;
		if (y1 <= y0)
			y1 += size;
	}
}

// -----------------------------------------------------------------------------------------------
// The original CRTLightAccelPoint::select (CVector &v): the last matching grid wins
bool CRTPointCells::locate(const CVector &v, uint32 &grid, sint32 &cellX, sint32 &cellY) const
{
	sint32 nSelGrid = -1;
	if ((-v.z <= v.x) && (v.x <= v.z) && (-v.z <= v.y) && (v.y <= v.z) && (0.0f <= v.z))
		nSelGrid = kUp;
	if ((v.z <= v.x) && (v.x <= -v.z) && (v.z <= v.y) && (v.y <= -v.z) && (v.z <= 0.0f))
		nSelGrid = kDown;
	if ((v.x <= 0.0f) && (v.x <= v.y) && (v.y <= -v.x) && (v.x <= v.z) && (v.z <= -v.x))
		nSelGrid = kLeft;
	if ((0.0f <= v.x) && (-v.x <= v.y) && (v.y <= v.x) && (-v.x <= v.z) && (v.z <= v.x))
		nSelGrid = kRight;
	if ((v.y <= v.x) && (v.x <= -v.y) && (v.y <= 0.0f) && (v.y <= v.z) && (v.z <= -v.y))
		nSelGrid = kFront;
	if ((-v.y <= v.x) && (v.x <= v.y) && (0.0f <= v.y) && (-v.y <= v.z) && (v.z <= v.y))
		nSelGrid = kBack;
	// The original asserts here (a NaN vector selects no grid); no triangle is then tested
	if (nSelGrid < 0)
		return false;
	grid = (uint32)nSelGrid;
	CVector newV = _GridPlane[grid].intersect(CVector(0, 0, 0), v);
	sint x0, x1, y0, y1;
	selectQuads(grid, newV, newV, x0, x1, y0, y1);
	cellX = x0;
	cellY = y0;
	return true;
}

// -----------------------------------------------------------------------------------------------
// The original CRTLightAccelPoint::project for one grid, then CQuadGrid<T>::insert's cells
bool CRTPointCells::holds(const CTriangle &tri, uint32 grid, sint32 cellX, sint32 cellY) const
{
	const CPlane *pyr = _Pyramid[grid];
	CVector vIn[7], vOut[7];
	sint32 i, nOut;
	vIn[0] = tri.V0;
	vIn[1] = tri.V1;
	vIn[2] = tri.V2;
	nOut = pyr[0].clipPolygonFront(vIn, vOut, 3);
	if (nOut == 0) return false;
	for (i = 0; i < nOut; ++i) vIn[i] = vOut[i];
	nOut = pyr[1].clipPolygonFront(vIn, vOut, nOut);
	if (nOut == 0) return false;
	for (i = 0; i < nOut; ++i) vIn[i] = vOut[i];
	nOut = pyr[2].clipPolygonFront(vIn, vOut, nOut);
	if (nOut == 0) return false;
	for (i = 0; i < nOut; ++i) vIn[i] = vOut[i];
	nOut = pyr[3].clipPolygonFront(vIn, vOut, nOut);
	if (nOut < 3)
		return false;

	CVector vMin(1, 1, 1), vMax(-1, -1, -1);
	for (i = 0; i < nOut; ++i)
	{
		vOut[i] = _GridPlane[grid].intersect(CVector(0, 0, 0), vOut[i]);
		if (vMin.x > vOut[i].x) vMin.x = vOut[i].x;
		if (vMin.y > vOut[i].y) vMin.y = vOut[i].y;
		if (vMin.z > vOut[i].z) vMin.z = vOut[i].z;
		if (vMax.x < vOut[i].x) vMax.x = vOut[i].x;
		if (vMax.y < vOut[i].y) vMax.y = vOut[i].y;
		if (vMax.z < vOut[i].z) vMax.z = vOut[i].z;
	}

	sint x0, x1, y0, y1;
	selectQuads(grid, vMin, vMax, x0, x1, y0, y1);
	// The insertion covers the cells x0 .. x1-1 and y0 .. y1-1, wrapped on the grid size
	const sint size = GridSize;
	if (((cellX - x0) & (size - 1)) >= (x1 - x0))
		return false;
	if (((cellY - y0) & (size - 1)) >= (y1 - y0))
		return false;
	return true;
}

// ***********************************************************************************************
// CRTTriangleBVH
// ***********************************************************************************************

CRTTriangleBVH::CRTTriangleBVH()
{
}

// -----------------------------------------------------------------------------------------------
void CRTTriangleBVH::clear()
{
	_Items.clear();
	_Refs.clear();
	_RefBoxes.clear();
	_Always.clear();
	_Nodes.clear();
}

// -----------------------------------------------------------------------------------------------
// Single precision bounds that contain a double precision bound
static float floorFloat(double v)
{
	float f = (float)v;
	if ((double)f > v)
		f = (float)(v - fabs(v) * 1e-7 - 1e-30);
	return f;
}

static float ceilFloat(double v)
{
	float f = (float)v;
	if ((double)f < v)
		f = (float)(v + fabs(v) * 1e-7 + 1e-30);
	return f;
}

void CRTTriangleBVH::add(uint32 mesh, uint32 face, const double bmin[3], const double bmax[3], bool unbounded)
{
	CRef ref;
	ref.Mesh = mesh;
	ref.Face = face;
	if (unbounded)
	{
		_Always.push_back(ref);
		return;
	}
	CItem item;
	item.Ref = ref;
	for (uint i = 0; i < 3; ++i)
	{
		item.Min[i] = floorFloat(bmin[i]);
		item.Max[i] = ceilFloat(bmax[i]);
		item.Center[i] = (float)(0.5 * (bmin[i] + bmax[i]));
	}
	_Items.push_back(item);
}

// -----------------------------------------------------------------------------------------------
namespace {

struct CItemAxisLess
{
	uint Axis;
	template <class T>
	bool operator()(const T &a, const T &b) const
	{
		if (a.Center[Axis] != b.Center[Axis])
			return a.Center[Axis] < b.Center[Axis];
		if (a.Ref.Mesh != b.Ref.Mesh)
			return a.Ref.Mesh < b.Ref.Mesh;
		return a.Ref.Face < b.Ref.Face;
	}
};

}

void CRTTriangleBVH::build()
{
	_Nodes.clear();
	_Refs.clear();
	_RefBoxes.clear();
	if (_Items.empty())
		return;
	_Nodes.reserve(_Items.size() / 2 + 1);
	buildNode(0, (uint32)_Items.size(), 0);
	_Refs.resize(_Items.size());
	_RefBoxes.resize(_Items.size() * 6);
	for (uint32 i = 0; i < _Items.size(); ++i)
	{
		_Refs[i] = _Items[i].Ref;
		for (uint k = 0; k < 3; ++k)
		{
			_RefBoxes[i * 6 + k] = _Items[i].Min[k];
			_RefBoxes[i * 6 + 3 + k] = _Items[i].Max[k];
		}
	}
	vector<CItem>().swap(_Items);
}

uint32 CRTTriangleBVH::buildNode(uint32 first, uint32 count, uint32 depth)
{
	uint32 index = (uint32)_Nodes.size();
	_Nodes.push_back(CNode());
	CNode node;
	float cmin[3], cmax[3];
	for (uint k = 0; k < 3; ++k)
	{
		node.Min[k] = _Items[first].Min[k];
		node.Max[k] = _Items[first].Max[k];
		cmin[k] = cmax[k] = _Items[first].Center[k];
	}
	for (uint32 i = first + 1; i < first + count; ++i)
	{
		const CItem &it = _Items[i];
		for (uint k = 0; k < 3; ++k)
		{
			node.Min[k] = std::min(node.Min[k], it.Min[k]);
			node.Max[k] = std::max(node.Max[k], it.Max[k]);
			cmin[k] = std::min(cmin[k], it.Center[k]);
			cmax[k] = std::max(cmax[k], it.Center[k]);
		}
	}
	uint axis = 0;
	for (uint k = 1; k < 3; ++k)
		if (cmax[k] - cmin[k] > cmax[axis] - cmin[axis])
			axis = k;
	if (count <= 4 || depth >= 48 || cmax[axis] <= cmin[axis])
	{
		node.First = first;
		node.Count = count;
		_Nodes[index] = node;
		return index;
	}
	uint32 half = count / 2;
	CItemAxisLess less;
	less.Axis = axis;
	std::nth_element(_Items.begin() + first, _Items.begin() + first + half, _Items.begin() + first + count, less);
	buildNode(first, half, depth + 1);
	uint32 right = buildNode(first + half, count - half, depth + 1);
	node.First = right;
	node.Count = 0;
	_Nodes[index] = node;
	return index;
}

// -----------------------------------------------------------------------------------------------
// Segment against box (slab test), double precision; inv is 1 / direction (0 for a null component)
static inline bool segmentMeetsBox(const double o[3], const double d[3], const double inv[3], double t0, double t1, const float bmin[3], const float bmax[3])
{
	for (uint k = 0; k < 3; ++k)
	{
		if (d[k] == 0.0)
		{
			if (o[k] < bmin[k] || o[k] > bmax[k])
				return false;
			continue;
		}
		double ta = (bmin[k] - o[k]) * inv[k];
		double tb = (bmax[k] - o[k]) * inv[k];
		if (ta > tb)
			std::swap(ta, tb);
		if (ta > t0)
			t0 = ta;
		if (tb < t1)
			t1 = tb;
		if (t0 > t1)
			return false;
	}
	return true;
}

void CRTTriangleBVH::query(const double p0[3], const double p1[3], double t0, double t1, vector<CRef> &out,
    bool withUnbounded) const
{
	if (withUnbounded)
		for (uint32 i = 0; i < _Always.size(); ++i)
			out.push_back(_Always[i]);
	if (_Nodes.empty())
		return;
	double d[3] = { p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2] };
	double inv[3];
	for (uint k = 0; k < 3; ++k)
		inv[k] = (d[k] != 0.0) ? 1.0 / d[k] : 0.0;
	uint32 stack[128];
	uint32 sp = 0;
	stack[sp++] = 0;
	while (sp)
	{
		uint32 index = stack[--sp];
		const CNode &node = _Nodes[index];
		if (!segmentMeetsBox(p0, d, inv, t0, t1, node.Min, node.Max))
			continue;
		if (node.Count)
		{
			for (uint32 i = node.First; i < node.First + node.Count; ++i)
			{
				const float *box = &_RefBoxes[i * 6];
				if (segmentMeetsBox(p0, d, inv, t0, t1, box, box + 3))
					out.push_back(_Refs[i]);
			}
		}
		else
		{
			stack[sp++] = node.First;
			stack[sp++] = index + 1;
		}
	}
}

// -----------------------------------------------------------------------------------------------
static inline double dlen(const double v[3])
{
	return sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

static inline void dsub(double r[3], const double a[3], const double b[3])
{
	r[0] = a[0] - b[0];
	r[1] = a[1] - b[1];
	r[2] = a[2] - b[2];
}

static inline void dcross(double r[3], const double a[3], const double b[3])
{
	r[0] = a[1] * b[2] - a[2] * b[1];
	r[1] = a[2] * b[0] - a[0] * b[2];
	r[2] = a[0] * b[1] - a[1] * b[0];
}

bool CRTTriangleBVH::triangleBox(const double a[3], const double b[3], const double c[3], double shapeMargin,
    double evalMargin, double bmin[3], double bmax[3])
{
	// NLMISC::CTriangle::intersect accepts a point of the triangle's plane when its distance to
	// each edge line, measured outward, is below EPSILON / edge length (EPSILON = 0.0001), and a
	// segment parameter up to EPSILON beyond the segment. The accepted region is the triangle
	// with each edge moved outward by that offset: a vertex between two edges with offsets oa,
	// ob and angle t moves by at most (oa + ob) / sin t. The single precision evaluation moves
	// the tested point by at most evalMargin (also off the plane: a grazing segment), and the
	// vertices of the frame the triangle is tested in differ from a, b, c by at most shapeMargin,
	// which bounds its edges and angles there.
	double e[3][3];
	dsub(e[0], b, a);
	dsub(e[1], c, b);
	dsub(e[2], a, c);
	double l[3] = { dlen(e[0]), dlen(e[1]), dlen(e[2]) };
	double lmax = std::max(l[0], std::max(l[1], l[2]));
	double lmin = std::min(l[0], std::min(l[1], l[2]));
	if (!(lmin > 4.0 * shapeMargin + 1e-12))
		return false;
	double n[3];
	dcross(n, e[0], e[1]);
	double twiceArea = dlen(n);
	if (!(twiceArea > 0.0))
		return false;
	double off[3];
	for (uint k = 0; k < 3; ++k)
		off[k] = 1.25e-4 / (l[k] - 2.0 * shapeMargin) + 2.0 * evalMargin;
	// sin of the angle at each vertex: 2 * area / (product of the adjacent edge lengths), less
	// what moving the vertices by shapeMargin can take from it
	// vertex a: edges 2 (c->a) and 0 (a->b); b: 0 and 1; c: 1 and 2
	double sinA = twiceArea / (l[2] * l[0]) - 2.0 * shapeMargin * (1.0 / l[2] + 1.0 / l[0]);
	double sinB = twiceArea / (l[0] * l[1]) - 2.0 * shapeMargin * (1.0 / l[0] + 1.0 / l[1]);
	double sinC = twiceArea / (l[1] * l[2]) - 2.0 * shapeMargin * (1.0 / l[1] + 1.0 / l[2]);
	double sinMin = std::min(sinA, std::min(sinB, sinC));
	if (!(sinMin > 1e-9))
		return false;
	double grow = std::max((off[2] + off[0]) / sinA, std::max((off[0] + off[1]) / sinB, (off[1] + off[2]) / sinC));
	grow = grow * 1.25 + 2.0 * shapeMargin + 2.0 * evalMargin + 1e-6 * lmax + 1e-7;
	if (!(grow < 1e3))
		return false;
	for (uint k = 0; k < 3; ++k)
	{
		bmin[k] = std::min(a[k], std::min(b[k], c[k])) - grow;
		bmax[k] = std::max(a[k], std::max(b[k], c[k])) + grow;
	}
	return true;
}

// ***********************************************************************************************
// CRTScene
// ***********************************************************************************************

CRTScene::CRTScene()
    : Scene(nullptr)
    , Margin(0.0)
    , Extent(0.0)
    , _TextureReady(nullptr)
{
}

CRTScene::~CRTScene()
{
	clear();
}

// -----------------------------------------------------------------------------------------------
void CRTScene::clear()
{
	Scene = nullptr;
	Occluders.clear();
	LightExcludes.clear();
	Triangles.clear();
	Margin = 0.0;
	Extent = 0.0;
	_Textures.clear();
	delete[] _TextureReady;
	_TextureReady = nullptr;
}

// -----------------------------------------------------------------------------------------------
void CRTScene::useTexture(ITexture *texture) const
{
	vector<ITexture *>::const_iterator it = std::lower_bound(_Textures.begin(), _Textures.end(), texture);
	nlassert(it != _Textures.end() && *it == texture);
	CAtomicInt &ready = _TextureReady[it - _Textures.begin()];
	if (ready.load())
		return;
	_TextureMutex.enter();
	if (!ready.load())
	{
		if (texture->getWidth() == 0)
			texture->generate();
		ready.store(1);
	}
	_TextureMutex.leave();
}

// -----------------------------------------------------------------------------------------------
void CRTScene::CExtent::add(double x, double y, double z)
{
	double p[3] = { x, y, z };
	for (uint k = 0; k < 3; ++k)
	{
		if (!Any || p[k] < Min[k]) Min[k] = p[k];
		if (!Any || p[k] > Max[k]) Max[k] = p[k];
	}
	Any = true;
}

double CRTScene::CExtent::size() const
{
	if (!Any)
		return ObjectTerm;
	double d[3];
	dsub(d, Max, Min);
	return dlen(d) + ObjectTerm;
}

void CRTScene::absoluteVertices(const CMatrix &toWorld, const CMesh::CMeshBuild &mb, vector<double> &out, CExtent &extent)
{
	CVector I = toWorld.getI(), J = toWorld.getJ(), K = toWorld.getK(), P = toWorld.getPos();
	double scale = (double)I.norm() + (double)J.norm() + (double)K.norm();
	out.resize(mb.Vertices.size() * 3);
	for (uint32 i = 0; i < mb.Vertices.size(); ++i)
	{
		const CVector &v = mb.Vertices[i];
		double x = (double)I.x * v.x + (double)J.x * v.y + (double)K.x * v.z + P.x;
		double y = (double)I.y * v.x + (double)J.y * v.y + (double)K.y * v.z + P.y;
		double z = (double)I.z * v.x + (double)J.z * v.y + (double)K.z * v.z + P.z;
		out[i * 3 + 0] = x;
		out[i * 3 + 1] = y;
		out[i * 3 + 2] = z;
		extent.add(x, y, z);
		extent.ObjectTerm = std::max(extent.ObjectTerm, scale * (double)v.norm());
	}
	extent.add(P.x, P.y, P.z);
}

// -----------------------------------------------------------------------------------------------
void CRTScene::meshSpheres(const vector<double> &verts, const CMesh::CMeshBuild &mb, double center[3], double &radius, double &maxTriangleRadius)
{
	double bmin[3] = { 0, 0, 0 }, bmax[3] = { 0, 0, 0 };
	for (uint32 i = 0; i < mb.Vertices.size(); ++i)
	{
		for (uint k = 0; k < 3; ++k)
		{
			double v = verts[i * 3 + k];
			if (i == 0 || v < bmin[k]) bmin[k] = v;
			if (i == 0 || v > bmax[k]) bmax[k] = v;
		}
	}
	double h[3];
	for (uint k = 0; k < 3; ++k)
	{
		center[k] = 0.5 * (bmin[k] + bmax[k]);
		h[k] = 0.5 * (bmax[k] - bmin[k]);
	}
	radius = dlen(h);
	maxTriangleRadius = 0.0;
	for (uint32 f = 0; f < mb.Faces.size(); ++f)
	{
		const CMesh::CFace &face = mb.Faces[f];
		const double *v0 = &verts[face.Corner[0].Vertex * 3];
		const double *v1 = &verts[face.Corner[1].Vertex * 3];
		const double *v2 = &verts[face.Corner[2].Vertex * 3];
		double c[3];
		for (uint k = 0; k < 3; ++k)
			c[k] = (v0[k] + v1[k] + v2[k]) / 3.0;
		double d[3];
		dsub(d, v0, c);
		double r = dlen(d);
		dsub(d, v1, c);
		r = std::max(r, dlen(d));
		dsub(d, v2, c);
		r = std::max(r, dlen(d));
		maxTriangleRadius = std::max(maxTriangleRadius, r);
	}
}

// -----------------------------------------------------------------------------------------------
void CRTScene::addTriangles(CRTTriangleBVH &bvh, uint32 mesh, const vector<double> &verts, const CMesh::CMeshBuild &mb, double margin)
{
	for (uint32 f = 0; f < mb.Faces.size(); ++f)
	{
		const CMesh::CFace &face = mb.Faces[f];
		// Two equal vertices give the same position in every frame: CPlane::make gives such a
		// triangle a null normal and NLMISC::CTriangle::intersect never accepts a hit on it
		const CVector &v0 = mb.Vertices[face.Corner[0].Vertex];
		const CVector &v1 = mb.Vertices[face.Corner[1].Vertex];
		const CVector &v2 = mb.Vertices[face.Corner[2].Vertex];
		if (v0 == v1 || v1 == v2 || v2 == v0)
			continue;
		double bmin[3], bmax[3];
		bool bounded = CRTTriangleBVH::triangleBox(&verts[face.Corner[0].Vertex * 3], &verts[face.Corner[1].Vertex * 3],
		    &verts[face.Corner[2].Vertex * 3], margin, margin, bmin, bmax);
		bvh.add(mesh, f, bmin, bmax, !bounded);
	}
}

// -----------------------------------------------------------------------------------------------
static bool isCancelled(const CAtomicInt *cancel)
{
	return cancel && cancel->load() != 0;
}

bool CRTScene::build(const CLightmapScene &scene, const CAtomicInt *cancel)
{
	clear();
	Scene = &scene;

	// Occluders, as the original's CRTWorld::addMesh saw them
	Occluders.resize(scene.Occluders.size());
	vector<vector<double> > absolute(scene.Occluders.size());
	CExtent extent;
	for (uint32 i = 0; i < scene.Occluders.size(); ++i)
	{
		const CLightmapSceneMesh &occ = scene.Occluders[i];
		COccluder &o = Occluders[i];
		o.Name = &occ.NodeName;
		o.MB = &occ.MeshBuild;
		o.MBB = &occ.BaseBuild;
		o.ToWorld = CMeshLightmapper::getObjectToWorldMatrix(&occ.MeshBuild, &occ.BaseBuild);
		o.Candidate = occ.BaseBuild.bCastShadows && !occ.MeshBuild.Vertices.empty();
		o.SphereCenter[0] = o.SphereCenter[1] = o.SphereCenter[2] = 0.0;
		o.SphereRadius = 0.0;
		o.MaxTriangleRadius = 0.0;
		if (!o.Candidate)
			continue;
		const CMesh::CMeshBuild &mb = occ.MeshBuild;
		o.Box.setCenter(o.ToWorld * mb.Vertices[0]);
		for (uint32 j = 1; j < mb.Vertices.size(); ++j)
			o.Box.extend(o.ToWorld * mb.Vertices[j]);
		absoluteVertices(o.ToWorld, mb, absolute[i], extent);
		meshSpheres(absolute[i], mb, o.SphereCenter, o.SphereRadius, o.MaxTriangleRadius);
		if (isCancelled(cancel))
			return false;
	}

	// Receivers: their geometry is in the world of their own computation, and their position is
	// the origin of its frame
	for (uint32 r = 0; r < scene.Receivers.size(); ++r)
	{
		const CLightmapReceiver &recv = scene.Receivers[r];
		for (uint32 g = 0; g < recv.Geoms.size(); ++g)
		{
			CMatrix m = CMeshLightmapper::getObjectToWorldMatrix(&recv.Geoms[g].MeshBuild, &recv.BaseBuild);
			vector<double> tmp;
			absoluteVertices(m, recv.Geoms[g].MeshBuild, tmp, extent);
			// the origin of the receiver's frame
			CVector origin = m.getPos();
			extent.add((double)(int)origin.x, (double)(int)origin.y, (double)(int)origin.z);
		}
	}
	for (uint32 l = 0; l < scene.Lights.size(); ++l)
	{
		const CVector &p = scene.Lights[l].Position;
		extent.add(p.x, p.y, p.z);
	}
	Extent = extent.size();
	// A vertex evaluated in single precision in a receiver frame (origin within the scene), against
	// its double precision absolute position less the frame origin: a few rounding steps (2^-24
	// each) on terms bounded by the size of the scene and of the object coordinates
	Margin = 2e-6 * Extent + 1e-6;

	// The transparency textures the shadow rays may sample, the receivers' own materials too (a
	// receiver shadows itself)
	for (uint32 i = 0; i < scene.Occluders.size() + scene.Receivers.size(); ++i)
	{
		const CMeshBase::CMeshBaseBuild &mbb = (i < scene.Occluders.size())
		    ? scene.Occluders[i].BaseBuild
		    : scene.Receivers[i - scene.Occluders.size()].BaseBuild;
		for (uint32 m = 0; m < mbb.Materials.size(); ++m)
		{
			const CMaterial &mat = mbb.Materials[m];
			ITexture *tex = mat.getTexture(0);
			if (tex && (mat.getBlend() || mat.getAlphaTest()))
				_Textures.push_back(tex);
		}
	}
	std::sort(_Textures.begin(), _Textures.end());
	_Textures.erase(std::unique(_Textures.begin(), _Textures.end()), _Textures.end());
	_TextureReady = new CAtomicInt[_Textures.size() + 1];
	for (uint32 i = 0; i < _Textures.size(); ++i)
		_TextureReady[i].store(0);

	// Exclusions of the lights
	LightExcludes.resize(scene.Lights.size());
	for (uint32 l = 0; l < scene.Lights.size(); ++l)
	{
		const set<string> &excl = scene.Lights[l].setExclusion;
		LightExcludes[l].resize(scene.Occluders.size(), 0);
		if (excl.empty())
			continue;
		for (uint32 i = 0; i < scene.Occluders.size(); ++i)
			LightExcludes[l][i] = (excl.find(scene.Occluders[i].NodeName) != excl.end()) ? 1 : 0;
	}

	// The triangles of every candidate occluder
	for (uint32 i = 0; i < Occluders.size(); ++i)
	{
		if (!Occluders[i].Candidate)
			continue;
		addTriangles(Triangles, i, absolute[i], *Occluders[i].MB, Margin);
		vector<double>().swap(absolute[i]);
		if (isCancelled(cancel))
			return false;
	}
	Triangles.build();
	nldebug("Lightmap raytrace scene: %u occluders, %u triangles (%u without bound), margin %g",
	    (uint32)Occluders.size(), Triangles.size(), Triangles.unboundedCount(), Margin);
	return !isCancelled(cancel);
}

// ***********************************************************************************************
// CRTWorld
// ***********************************************************************************************

// -----------------------------------------------------------------------------------------------
CRTWorld::CRTWorld(const CRTScene &scene)
    : Rays(0)
    , Tested(0)
    , _Scene(scene)
    , _SelfAdmitted(false)
    , _SelfMB(nullptr)
    , _SelfMBB(nullptr)
    , _LocalTrianglesBuilt(false)
    , _MeshCount(0)
{
	_Origin[0] = _Origin[1] = _Origin[2] = 0.0;
}

// -----------------------------------------------------------------------------------------------
CRTWorld::~CRTWorld()
{
	uint32 i;

	for (i = 0; i < vLightAccel.size(); ++i)
		if (vLightAccel[i] != nullptr)
			delete vLightAccel[i];
}

// -----------------------------------------------------------------------------------------------
const CMesh::CMeshBuild &CRTWorld::meshBuild(uint32 mesh) const
{
	if (mesh < _Scene.Occluders.size())
		return *_Scene.Occluders[mesh].MB;
	return *_SelfMB;
}

const CMeshBase::CMeshBaseBuild &CRTWorld::baseBuild(uint32 mesh) const
{
	if (mesh < _Scene.Occluders.size())
		return *_Scene.Occluders[mesh].MBB;
	return *_SelfMBB;
}

// -----------------------------------------------------------------------------------------------
// The original converted every world mesh with CMeshLightmapper::convertToWorldCoordinate: the
// same matrix and translation, vertices only (the raytrace never reads the normals)
const vector<CVector> &CRTWorld::vertices(uint32 mesh)
{
	if (!_VerticesDone[mesh])
	{
		const CMesh::CMeshBuild &mb = meshBuild(mesh);
		CMatrix MBMatrix = (mesh < _Scene.Occluders.size()) ? _Scene.Occluders[mesh].ToWorld : _SelfToWorld;
		MBMatrix.movePos(GlobalTrans);
		vector<CVector> &out = _Vertices[mesh];
		out.resize(mb.Vertices.size());
		for (uint32 j = 0; j < mb.Vertices.size(); ++j)
			out[j] = MBMatrix * mb.Vertices[j];
		_VerticesDone[mesh] = 1;
	}
	return _Vertices[mesh];
}

// -----------------------------------------------------------------------------------------------
const vector<CPlane> &CRTWorld::planes(uint32 mesh)
{
	if (!_PlanesDone[mesh])
	{
		const CMesh::CMeshBuild &mb = meshBuild(mesh);
		const vector<CVector> &verts = vertices(mesh);
		vector<CPlane> &out = _Planes[mesh];
		out.resize(mb.Faces.size());
		for (uint32 f = 0; f < mb.Faces.size(); ++f)
		{
			const CMesh::CFace &face = mb.Faces[f];
			out[f].make(verts[face.Corner[0].Vertex], verts[face.Corner[1].Vertex], verts[face.Corner[2].Vertex]);
		}
		_PlanesDone[mesh] = 1;
	}
	return _Planes[mesh];
}

// -----------------------------------------------------------------------------------------------
// A triangle bounded on its vertices in this frame: their exact single precision values, at
// the frame's absolute position
void CRTWorld::addLocalTriangle(uint32 mesh, uint32 face)
{
	const CMesh::CFace &f = meshBuild(mesh).Faces[face];
	const vector<CVector> &verts = vertices(mesh);
	double v[3][3];
	for (uint c = 0; c < 3; ++c)
	{
		const CVector &p = verts[f.Corner[c].Vertex];
		v[c][0] = (double)p.x + _Origin[0];
		v[c][1] = (double)p.y + _Origin[1];
		v[c][2] = (double)p.z + _Origin[2];
	}
	// Two equal vertices never take a hit (see CRTScene::addTriangles)
	if (verts[f.Corner[0].Vertex] == verts[f.Corner[1].Vertex] || verts[f.Corner[1].Vertex] == verts[f.Corner[2].Vertex]
	    || verts[f.Corner[2].Vertex] == verts[f.Corner[0].Vertex])
		return;
	double bmin[3], bmax[3];
	bool bounded = CRTTriangleBVH::triangleBox(v[0], v[1], v[2], 0.0, _Scene.Margin, bmin, bmax);
	_LocalTriangles.add(mesh, face, bmin, bmax, !bounded);
}

void CRTWorld::localTriangles()
{
	if (_LocalTrianglesBuilt)
		return;
	_LocalTrianglesBuilt = true;
	const uint32 nOcc = (uint32)_Scene.Occluders.size();
	const vector<CRTTriangleBVH::CRef> &unbounded = _Scene.Triangles.unbounded();
	for (uint32 i = 0; i < unbounded.size(); ++i)
		if (_Admitted[unbounded[i].Mesh])
			addLocalTriangle(unbounded[i].Mesh, unbounded[i].Face);
	if (_SelfAdmitted)
		for (uint32 f = 0; f < _SelfMB->Faces.size(); ++f)
			addLocalTriangle(nOcc, f);
	_LocalTriangles.build();
}

// -----------------------------------------------------------------------------------------------
bool CRTWorld::meshNearCylinder(uint32 mesh, const SLightBuild &rLight) const
{
	if (mesh >= _Scene.Occluders.size())
		return true; // the receiver itself is always tested triangle by triangle
	const CRTScene::COccluder &o = _Scene.Occluders[mesh];
	// Distance of the mesh sphere center to the cylinder axis (absolute coordinates)
	double p[3] = { (double)rLight.Position.x + _Origin[0], (double)rLight.Position.y + _Origin[1], (double)rLight.Position.z + _Origin[2] };
	double d[3] = { rLight.Direction.x, rLight.Direction.y, rLight.Direction.z };
	double dd = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
	if (!(dd > 0.0))
		return true;
	double cp[3];
	dsub(cp, o.SphereCenter, p);
	double t = (cp[0] * d[0] + cp[1] * d[1] + cp[2] * d[2]) / dd;
	double x[3] = { cp[0] - t * d[0], cp[1] - t * d[1], cp[2] - t * d[2] };
	double dist = dlen(x);
	// A triangle passes when its center is within the cylinder radius plus its own radius, and
	// its center lies within the mesh sphere. Slack for the single precision test in the frame.
	double slack = 8.0 * _Scene.Margin + 1e-5 * (dlen(cp) + o.SphereRadius) + 1e-3;
	return dist - o.SphereRadius <= (double)rLight.rDirRadius + o.MaxTriangleRadius + slack;
}

// -----------------------------------------------------------------------------------------------
void CRTWorld::build(vector<SLightBuild> &AllLights, const CVector &trans,
    const set<string> &excludeNames,
    const string &includeName,
    const CMesh::CMeshBuild &includeMB, const CMeshBase::CMeshBaseBuild &includeMBB, bool includeCastShadows)
{
	uint32 i, j, k;

	GlobalTrans = trans;
	_Origin[0] = -(double)trans.x;
	_Origin[1] = -(double)trans.y;
	_Origin[2] = -(double)trans.z;

	const uint32 nOcc = (uint32)_Scene.Occluders.size();
	_Vertices.clear();
	_Vertices.resize(nOcc + 1);
	_VerticesDone.clear();
	_VerticesDone.resize(nOcc + 1, 0);
	_Planes.clear();
	_Planes.resize(nOcc + 1);
	_PlanesDone.clear();
	_PlanesDone.resize(nOcc + 1, 0);
	_SelfMB = &includeMB;
	_SelfMBB = &includeMBB;
	_SelfToWorld = CMeshLightmapper::getObjectToWorldMatrix(&includeMB, &includeMBB);

	_Lights.resize(AllLights.size());
	for (i = 0; i < AllLights.size(); ++i)
		_Lights[i] = &AllLights[i];

	// The world meshes (the original's addMesh): the occluders not excluded by name that cast
	// shadows and interact with a light, then the receiver itself
	_Admitted.clear();
	_Admitted.resize(nOcc, 0);
	_MeshCount = 0;
	for (i = 0; i < nOcc; ++i)
	{
		const CRTScene::COccluder &o = _Scene.Occluders[i];
		if (*o.Name == includeName)
			continue;
		if (excludeNames.find(*o.Name) != excludeNames.end())
			continue;
		if (!o.Candidate)
			continue;
		CAABBox aabbox = o.Box;
		aabbox.setCenter(aabbox.getCenter() + GlobalTrans);
		for (j = 0; j < AllLights.size(); ++j)
		{
			if (isInteractionWithLight(AllLights[j], aabbox)) // FIXME: This is always true with sunlight!
			{
				_Admitted[i] = 1;
				++_MeshCount;
				break;
			}
		}
	}
	_SelfAdmitted = false;
	if (includeCastShadows && !includeMB.Vertices.empty())
	{
		CAABBox aabbox;
		aabbox.setCenter(_SelfToWorld * includeMB.Vertices[0]);
		for (j = 1; j < includeMB.Vertices.size(); ++j)
			aabbox.extend(_SelfToWorld * includeMB.Vertices[j]);
		aabbox.setCenter(aabbox.getCenter() + GlobalTrans);
		for (j = 0; j < AllLights.size(); ++j)
		{
			if (isInteractionWithLight(AllLights[j], aabbox))
			{
				_SelfAdmitted = true;
				++_MeshCount;
				break;
			}
		}
	}

	// World mesh order of the original: the admitted occluders in scene order, the receiver last
	vector<uint32> worldMeshes;
	for (i = 0; i < nOcc; ++i)
		if (_Admitted[i])
			worldMeshes.push_back(i);
	if (_SelfAdmitted)
		worldMeshes.push_back(nOcc);

	vLight.resize (AllLights.size());
	vLightAccel.resize (AllLights.size());
	_SelfExcluded.resize(AllLights.size());

	for (i = 0; i < AllLights.size(); ++i)
	{
		SLightBuild &rLight = AllLights[i];
		vLight[i].Position = rLight.Position;
		vLight[i].Direction = rLight.Direction;
		vLight[i].rSoftShadowRadius = rLight.rSoftShadowRadius;
		vLight[i].rSoftShadowConeLength = rLight.rSoftShadowConeLength;
		vLightAccel[i] = nullptr;
		_SelfExcluded[i] = (rLight.Src->setExclusion.find(includeName) != rLight.Src->setExclusion.end()) ? 1 : 0;

		switch (rLight.Type)
		{
			// ------------------------
			case SLightBuild::LightAmbient:
				vLight[i].Type = CRTLight::RTLightAmbient;
			break;

			// --------------------------
		    case SLightBuild::LightSpot: // For the moment spot like point
		    case SLightBuild::LightPoint:
			    // The six grids of the original are not built: a ray finds the triangles of its
			    // cell through the scene hierarchy (gatherPointCandidates)
			    vLight[i].Type = CRTLight::RTLightPoint;
			    break;

			// ------------------------
			case SLightBuild::LightDir:
			{
				vLight[i].Type = CRTLight::RTLightDir;
				CRTLightAccelDir *pLAD = new CRTLightAccelDir;
				pLAD->create (64, rLight.rDirRadius/64.0f, rLight.Direction);
			    for (k = 0; k < worldMeshes.size(); ++k)
			    {
				    uint32 mesh = worldMeshes[k];
				    if (mesh < nOcc ? (_Scene.LightExcludes[rLight.SceneIndex][mesh] != 0) : (_SelfExcluded[i] != 0))
					    continue;
				    // No triangle of a mesh away from the cylinder passes the test below
				    if (!meshNearCylinder(mesh, rLight))
					    continue;

				    const CMesh::CMeshBuild &mb = meshBuild(mesh);
				    const vector<CVector> &verts = vertices(mesh);
				    for (j = 0; j < mb.Faces.size(); ++j)
				    {
						SGridCell cell;
					    cell.pF = &(mb.Faces[j]);
					    cell.Vertices = &verts[0];
					    cell.pMBB = &baseBuild(mesh);
					    CTriangle tri = CTriangle(
					        cell.Vertices[cell.pF->Corner[0].Vertex],
					        cell.Vertices[cell.pF->Corner[1].Vertex],
					        cell.Vertices[cell.pF->Corner[2].Vertex]);
					    // Convert the triangle into a sphere
						CBSphere s;
						s.Center = (tri.V0 + tri.V1 + tri.V2)/3.0f;
						s.Radius = (tri.V0-s.Center).norm();
						float tmp = (tri.V1-s.Center).norm();
						if (tmp > s.Radius) s.Radius = tmp;
						tmp = (tri.V2-s.Center).norm();
						if (tmp > s.Radius) s.Radius = tmp;

						if (intersectionSphereCylinder (s, rLight.Position, rLight.Direction, rLight.rDirRadius))
						{
							float t = ((s.Center - rLight.Position)*rLight.Direction) / (rLight.Direction*rLight.Direction);

							if ((t-s.Radius) < pLAD->rMin)
								pLAD->rMin = t - s.Radius;

							if ((t+s.Radius) > pLAD->rMax)
								pLAD->rMax = t + s.Radius;

							pLAD->insert (tri, cell);
						}
					}
				}
				vLightAccel[i] = pLAD;
			}
			break;
		}
	}
}

// -----------------------------------------------------------------------------------------------
/* The triangles of the world the segment hits (testCell's hit test), in the order the original
 * point light accelerator tested the triangles of the ray's cell: its selection put each element
 * of the cell at the front of the selected list in insertion order (the world meshes in order,
 * their faces in order), so they were tested in the reverse of that order. A triangle the
 * segment does not hit is a no-op in testCell whatever its place in the list, so leaving it out
 * changes nothing; the hierarchy returns every triangle the segment can hit; whether the cell
 * held a hit triangle is checked when it comes (inPointCell).
 */
void CRTWorld::gatherPointCandidates(uint32 nLightNb, CVector &vLightPos, CVector &vVertexPos)
{
	const SLightBuild &rLight = *_Lights[nLightNb];
	const uint32 nOcc = (uint32)_Scene.Occluders.size();
	const vector<uint8> &excludes = _Scene.LightExcludes[rLight.SceneIndex];

	double p0[3] = { (double)vLightPos.x + _Origin[0], (double)vLightPos.y + _Origin[1], (double)vLightPos.z + _Origin[2] };
	double p1[3] = { (double)vVertexPos.x + _Origin[0], (double)vVertexPos.y + _Origin[1], (double)vVertexPos.z + _Origin[2] };

	_Query.clear();
	_Scene.Triangles.query(p0, p1, -2e-4, 1.0 + 2e-4, _Query, false);
	localTriangles();
	_LocalTriangles.query(p0, p1, -2e-4, 1.0 + 2e-4, _Query, true);

	_Candidates.clear();
	for (uint32 q = 0; q < _Query.size(); ++q)
	{
		const CRTTriangleBVH::CRef &ref = _Query[q];
		if (ref.Mesh < nOcc ? (!_Admitted[ref.Mesh] || excludes[ref.Mesh]) : (_SelfExcluded[nLightNb] != 0))
			continue;
		const CMesh::CFace &face = meshBuild(ref.Mesh).Faces[ref.Face];
		const vector<CVector> &verts = vertices(ref.Mesh);
		CTriangle t(verts[face.Corner[0].Vertex],
		    verts[face.Corner[1].Vertex],
		    verts[face.Corner[2].Vertex]);
		CCandidate c;
		if (!t.intersect(vLightPos, vVertexPos, c.Hit, planes(ref.Mesh)[ref.Face]))
			continue;
		c.Mesh = ref.Mesh;
		c.Face = ref.Face;
		_Candidates.push_back(c);
	}
	std::sort(_Candidates.begin(), _Candidates.end());
}

// -----------------------------------------------------------------------------------------------
// Was the triangle in the original accelerator's cell? The original insertion: relative to the
// light, the sphere test, the cells of the grid
bool CRTWorld::inPointCell(uint32 nLightNb, const CCandidate &c, uint32 grid, sint32 cellX, sint32 cellY)
{
	const SLightBuild &rLight = *_Lights[nLightNb];
	++Tested;
	const CMesh::CFace &face = meshBuild(c.Mesh).Faces[c.Face];
	const vector<CVector> &verts = vertices(c.Mesh);
	CTriangle tri = CTriangle(
	    verts[face.Corner[0].Vertex] - rLight.Position,
	    verts[face.Corner[1].Vertex] - rLight.Position,
	    verts[face.Corner[2].Vertex] - rLight.Position);
	CBSphere lightSphere(CVector(0, 0, 0), rLight.rRadiusMax);
	if (!intersectionTriangleSphere(tri, lightSphere))
		return false;
	return _Scene.PointCells.holds(tri, grid, cellX, cellY);
}

// -----------------------------------------------------------------------------------------------
CRGBAF CRTWorld::raytrace (NLMISC::CVector &vVertex, sint32 nLightNb, uint8& rtVal, bool bSoftShadow)
{
	++Rays;
	CRGBAF Factor = CRGBAF(1.0f, 1.0f, 1.0f, 1.0f);
	CVector vVertexPos, vLightPos, vSelect;

	CRTLight &rLight = vLight[nLightNb];
	switch (rLight.Type)
	{
		case SLightBuild::LightAmbient:
			Factor = CRGBAF(1.0f, 1.0f, 1.0f, 1.0f);
		break;
		case SLightBuild::LightSpot:
		case SLightBuild::LightPoint:
		{
			CVector light_p = vVertex - rLight.Position;
			float light_p_distance = light_p.norm();
			light_p_distance = light_p_distance - (0.01f+(0.05f*light_p_distance/100.0f)); // Substract n centimeter
			light_p.normalize();
			light_p *= light_p_distance;
			vLightPos = rLight.Position;
			vVertexPos = rLight.Position + light_p;
			vSelect = vVertexPos - vLightPos;
		}
		break;
		case SLightBuild::LightDir:
		{
			float lightdist = ((vVertex - rLight.Position)*rLight.Direction) / (rLight.Direction.norm());
			CRTLightAccelDir *pLAD = (CRTLightAccelDir*)(vLightAccel[nLightNb]);
			lightdist = lightdist - pLAD->rMin;
			vLightPos = vVertex - rLight.Direction*lightdist;
			vVertexPos = vVertex - (0.01f+(0.05f*lightdist/100.0f))*rLight.Direction;
			vSelect = vVertexPos;
		}
		break;
		default:
		break;
	}

	float rSoftShadowRadius = rLight.rSoftShadowRadius;

	// Work with the directionnal light only for now
	if ((bSoftShadow) && (rLight.Type == SLightBuild::LightDir))
	{
		CRTRay RayOfLight;
		float rAreaInit;

		RayOfLight.initDirectionnal(8, vVertex, rLight.Direction, rSoftShadowRadius, rLight.rSoftShadowConeLength);
		rAreaInit = RayOfLight.getArea();
		vLightAccel[nLightNb]->select (vSelect, rSoftShadowRadius);
		while (!vLightAccel[nLightNb]->isEndSel())
		{
			// Get selected element
			SGridCell cell = vLightAccel[nLightNb]->getSel();

			CTriangle t(cell.Vertices[cell.pF->Corner[0].Vertex],
			    cell.Vertices[cell.pF->Corner[1].Vertex],
			    cell.Vertices[cell.pF->Corner[2].Vertex]);

			RayOfLight.clip (t);

			if (RayOfLight.Shapes.empty())
				return CRGBAF(0.0f, 0.0f, 0.0f, 0.0f);

			// Next selected element
			vLightAccel[nLightNb]->nextSel();
		}

		float rVal = RayOfLight.getArea() / rAreaInit; // rVal = AreaNotShadowed / AreaInit

		return CRGBAF(rVal, rVal, rVal, 255.0f);
	}
	else if (rLight.Type == CRTLight::RTLightPoint)
	{
		// Normal shadowing, point and spot lights: the triangles of the original's cell
		uint32 grid;
		sint32 cellX, cellY;
		if (!_Scene.PointCells.locate(vSelect, grid, cellX, cellY))
			return Factor;
		gatherPointCandidates((uint32)nLightNb, vLightPos, vVertexPos);
		for (uint32 c = 0; c < _Candidates.size(); ++c)
		{
			if (!inPointCell((uint32)nLightNb, _Candidates[c], grid, cellX, cellY))
				continue;
			// testCell for a triangle the segment hits
			SGridCell cell;
			cell.pF = &meshBuild(_Candidates[c].Mesh).Faces[_Candidates[c].Face];
			cell.Vertices = &vertices(_Candidates[c].Mesh)[0];
			cell.pMBB = &baseBuild(_Candidates[c].Mesh);
			CTriangle t(cell.Vertices[cell.pF->Corner[0].Vertex],
			    cell.Vertices[cell.pF->Corner[1].Vertex],
			    cell.Vertices[cell.pF->Corner[2].Vertex]);
			testCellHit(Factor, cell, t, _Candidates[c].Hit, rtVal);

			if ((Factor.R == 0.0f) && (Factor.G == 0.0f) && (Factor.B == 0.0f))
				return Factor;
		}
	}
	else if (vLightAccel[nLightNb] != nullptr) // Normal shadowing, directional lights
	{
		vLightAccel[nLightNb]->select (vSelect);
		while (!vLightAccel[nLightNb]->isEndSel())
		{
			// Get selected element
			SGridCell cell = vLightAccel[nLightNb]->getSel();

			testCell (Factor, cell, vLightPos, vVertexPos, rtVal);

			if ((Factor.R == 0.0f) &&
				(Factor.G == 0.0f) &&
				(Factor.B == 0.0f))
				return Factor;

			// Next selected element
			vLightAccel[nLightNb]->nextSel();
		}
	}
	// An ambient light has no accelerator (the original dereferenced none and crashed)

	return Factor;
}

// -----------------------------------------------------------------------------------------------
void CRTWorld::testCell (CRGBAF &retValue, SGridCell &cell, CVector &vLightPos, CVector &vVertexPos, uint8& rtVal)
{
	CVector hit;

	CTriangle t(cell.Vertices[cell.pF->Corner[0].Vertex],
	    cell.Vertices[cell.pF->Corner[1].Vertex],
	    cell.Vertices[cell.pF->Corner[2].Vertex]);
	CPlane plane;
	plane.make( t.V0, t.V1, t.V2 );

	if( t.intersect( vLightPos, vVertexPos, hit, plane ) )
		testCellHit(retValue, cell, t, hit, rtVal);
}

// -----------------------------------------------------------------------------------------------
// The effect of a hit on the triangle t of the cell, at hit (the original testCell's)
void CRTWorld::testCellHit(CRGBAF &retValue, SGridCell &cell, CTriangle &t, CVector &hit, uint8 &rtVal)
{
	{
		const CMaterial &mat = cell.pMBB->Materials[cell.pF->MaterialId];
		if (mat.getBlend() || mat.getAlphaTest())
		{ // This is a transparent face we have to look in the texture
			ITexture *pT = mat.getTexture(0);
			CRGBAF cPixMap;
			if( pT == nullptr)
			{
				retValue *= 1.0f - (mat.getOpacity() / 255.0f);
				cPixMap = CRGBAF(1.0f, 1.0f, 1.0f, 0.0f);
			}
			else
			{
				CVector gradU, gradV;
				t.computeGradient(	cell.pF->Corner[0].Uvws[0].U,
									cell.pF->Corner[1].Uvws[0].U,
									cell.pF->Corner[2].Uvws[0].U, gradU );
				t.computeGradient(	cell.pF->Corner[0].Uvws[0].V,
									cell.pF->Corner[1].Uvws[0].V,
									cell.pF->Corner[2].Uvws[0].V, gradV );
				float u = cell.pF->Corner[0].Uvws[0].U+gradU*(hit-t.V0);
				float v = cell.pF->Corner[0].Uvws[0].V+gradV*(hit-t.V0);
				u = fmodf( u, 1.0f ); if( u < 0.0f ) u += 1.0f;
				v = fmodf( v, 1.0f ); if( v < 0.0f ) v += 1.0f;

				_Scene.useTexture(pT);
				cPixMap = pT->getColor( u,v );
			}
			cPixMap.A *= mat.getOpacity() / 255.0f;
			cPixMap.R *= mat.getDiffuse().R / 255.0f;
			cPixMap.G *= mat.getDiffuse().G / 255.0f;
			cPixMap.B *= mat.getDiffuse().B / 255.0f;
			if (mat.getStainedGlassWindow())
			{
				retValue = (1.0f - cPixMap.A) * (retValue * (1.0f - cPixMap.A) + retValue * cPixMap * cPixMap.A);
			}
			else
			{
				retValue *= (1.0f - cPixMap.A);
			}
			rtVal = 255;
		}
		else
		{ // This is not a transparent face so if we intersect we get shadow
			if( rtVal < 255 ) rtVal += 1;
			retValue = CRGBAF(0.0f, 0.0f, 0.0f, 0.0f);
		}
	}
}

// -----------------------------------------------------------------------------------------------
bool CRTWorld::intersectionTriangleSphere(CTriangle &t, CBSphere &s) const
{
	// if a vertex of the triangle is in the sphere
	CVector v = t.V0 - s.Center;
	float f = v.norm();
	if( f < s.Radius )
		return true;
	v = t.V1 - s.Center;
	f = v.norm();
	if( f < s.Radius )
		return true;
	v = t.V2 - s.Center;
	f = v.norm();
	if( f < s.Radius )
		return true;
	// Ok sonow project the center of the triangle on the plane
	CPlane p;
	p.make( t.V0, t.V1, t.V2 );
	p.normalize();

	CVector newCenter = p.project( s.Center );
	v = newCenter - s.Center;
	float newRadius = v.norm() / s.Radius;
	if( newRadius > 1.0 )
		newRadius = 1.0;
	newRadius = cosf( newRadius * (float)Pi / 2.0f );

	CVector n = p.getNormal();
	CPlane p2;
	p2.make( t.V0, t.V1, t.V0 + n ); p2.normalize();
	f = p2*newCenter;
	p2.make( t.V1, t.V2, t.V1 + n ); p2.normalize();
	float f2 = p2*newCenter;
	p2.make( t.V2, t.V0, t.V2 + n ); p2.normalize();
	float f3 = p2*newCenter;

	// Is the newcenter insied the triangle ?
	if( ( f <= 0.0 ) && ( f2 <= 0.0 ) && ( f3 <= 0.0 ) )
		return true;
	if( ( f >= 0.0 ) && ( f2 >= 0.0 ) && ( f3 >= 0.0 ) )
		return true;

	// Is the newCenter at a distance < newradius from one of the triangle edge ?
	if( ( fabs(f) < newRadius ) || ( fabs(f2) < newRadius ) || ( fabs(f3) < newRadius ) )
		return true;
	return false;
}

// -----------------------------------------------------------------------------------------------
bool CRTWorld::intersectionSphereCylinder(CBSphere &s, CVector &cyCenter, CVector &cyDir, float cyRadius) const
{
	float t = ((s.Center - cyCenter)*cyDir) / (cyDir*cyDir);
	CVector Xp = cyCenter + t*cyDir;
	float d = (s.Center-Xp).norm();
	if (d <= (cyRadius+s.Radius))
		return true;
	else
		return false;
}

// -----------------------------------------------------------------------------------------------
bool CRTWorld::isInteractionWithLight(const SLightBuild &rSLB, CAABBox &meshBox) const
{
	switch( rSLB.Type )
	{
		case SLightBuild::LightAmbient: // No need an ambient light...
			return false;
		break;
		case SLightBuild::LightSpot: // For the moment spot like point
		case SLightBuild::LightPoint:
		{
			// Get light bbox
			CAABBox lightBox;
			lightBox.setCenter( rSLB.Position );
			lightBox.extend( rSLB.Position - CVector(rSLB.rRadiusMax,0,0) );
			lightBox.extend( rSLB.Position + CVector(rSLB.rRadiusMax,0,0) );
			lightBox.extend( rSLB.Position - CVector(0,rSLB.rRadiusMax,0) );
			lightBox.extend( rSLB.Position + CVector(0,rSLB.rRadiusMax,0) );
			lightBox.extend( rSLB.Position - CVector(0,0,rSLB.rRadiusMax) );
			lightBox.extend( rSLB.Position + CVector(0,0,rSLB.rRadiusMax) );

			if( lightBox.intersect( meshBox ) )
				return true;

			if( meshBox.include( lightBox.getMin() ) )
				return true;

			if( lightBox.include( meshBox.getMin() ) )
				return true;
		}
		break;
		case SLightBuild::LightDir:
		{
			// Use acceleration for dir light to not select all nodes in scene
			CBSphere s;
			s.Radius = meshBox.getHalfSize().norm();
			s.Center = meshBox.getCenter();
		    CVector position = rSLB.Position;
		    CVector direction = rSLB.Direction;
		    // Test against the cylinder
		    if (intersectionSphereCylinder(s, position, direction, rSLB.rDirRadius))
			    return true;
		}
		break;
	}
	return false;
}

// ***********************************************************************************************
// Ray representation for soft shadow
// ***********************************************************************************************


// -----------------------------------------------------------------------------------------------
void CRTRay::initDirectionnal	(uint32 nNbSide, const NLMISC::CVector &vVertex, const NLMISC::CVector &lightDir, float rRadius, float rDistCyl)
{
	// Construct the matrix with K= vertex to light direction
	CVector vDirection = -lightDir;
	vDirection.normalize();
	CVector	I = (fabs(vDirection*CVector(1.f,0,0))>0.99)?CVector(0.f,1.f,0.f):CVector(1.f,0.f,0.f);
	CVector	K = vDirection;
	CVector	J = K^I;
	J.normalize();
	I=J^K;
	I.normalize();

	// Setup the Inv Vertex Basis
	_InvVertexMat.identity();
	_InvVertexMat.setRot (I, J, K, true);
	_InvVertexMat.setPos (vVertex);
	_InvVertexMat.invert();

	// Build the clipping pyramids, in vertex space
	CVector		lb(-rRadius, -rRadius, rDistCyl);
	CVector		lt(-rRadius, rRadius, rDistCyl);
	CVector		rb(rRadius, -rRadius, rDistCyl);
	CVector		rt(rRadius, rRadius, rDistCyl);
	// Cone pyramid: perspective and capped at near (for precision and z division) and far (where start the cylinder)
	_ConePyramid[0].make(-CVector::K, CVector(0,0,0.01f));		// near
	_ConePyramid[1].make( CVector::K, CVector(0,0,rDistCyl));	// far
	// NB: don't need the full clip (faster)
	/*_ConePyramid[2].make(CVector::Null, lt, lb);	// left
	_ConePyramid[3].make(CVector::Null, rt, lt);	// top
	_ConePyramid[4].make(CVector::Null, rb, rt);	// right
	_ConePyramid[5].make(CVector::Null, lb, rb);	// bottom*/
	// Cylinder pyramid: orthogonal and capped at near (ie rDistCyl, where start the cylinder) only
	_CylinderPyramid[0].make(-CVector::K, CVector(0,0,rDistCyl));	// near
	// NB: don't need the full clip (faster)
	/*_CylinderPyramid[1].make(-CVector::I, lb);	// left
	_CylinderPyramid[2].make( CVector::I, rb);	// right
	_CylinderPyramid[3].make(-CVector::J, lb);	// bottom
	_CylinderPyramid[4].make( CVector::J, lt);	// top*/

	// Build the initial shape
	Shapes.resize (1);
	SConvexShape &rShp = Shapes[0];
	rShp.Vertices.resize (nNbSide);
	for (uint32 i = 0; i < rShp.Vertices.size(); ++i)
	{
		rShp.Vertices[i].U = rRadius * cosf(i*2.0f*(float)Pi / rShp.Vertices.size());
		rShp.Vertices[i].V = rRadius * sinf(i*2.0f*(float)Pi / rShp.Vertices.size());
	}
	_DistCyl = rDistCyl;
}

// -----------------------------------------------------------------------------------------------
void CRTRay::clip (const CTriangle& t)
{
	sint	i;

	CVector	tv0= _InvVertexMat.mulPoint (t.V0);
	CVector	tv1= _InvVertexMat.mulPoint (t.V1);
	CVector	tv2= _InvVertexMat.mulPoint (t.V2);


	// **** Contribution in the cone part
	nlctassert(NumConePlanes>NumCylinderPlanes);
	CVector		apolyIn[3+NumConePlanes];
	CVector		apolyOut[3+NumConePlanes];
	CVector		*polyIn= apolyIn;
	CVector		*polyOut= apolyOut;
	sint		numVerts;
	polyIn[0]= tv0;
	polyIn[1]= tv1;
	polyIn[2]= tv2;
	numVerts= 3;
	for(i=0;i<NumConePlanes;i++)
	{
		numVerts= _ConePyramid[i].clipPolygonBack(polyIn, polyOut, numVerts);
		swap(polyIn, polyOut);
		// entirely out
		if(!numVerts)
			break;
	}
	// for all result triangles
	for(i=0;i<numVerts-2;i++)
	{
		CVector	v0= polyIn[0];
		CVector	v1= polyIn[i+1];
		CVector	v2= polyIn[i+2];
		// cone: project at z=distCyl
		v0= v0 * _DistCyl / v0.z;
		v1= v1 * _DistCyl / v1.z;
		v2= v2 * _DistCyl / v2.z;
		
		clipProjected(v0,v1,v2);
	}
	

	// **** Contribution in the cylinder part
	polyIn[0]= tv0;
	polyIn[1]= tv1;
	polyIn[2]= tv2;
	numVerts= 3;
	for(i=0;i<NumCylinderPlanes;i++)
	{
		numVerts= _CylinderPyramid[i].clipPolygonBack(polyIn, polyOut, numVerts);
		swap(polyIn, polyOut);
		// entirely out
		if(!numVerts)
			break;
	}
	// for all result triangles
	for(i=0;i<numVerts-2;i++)
	{
		CVector	v0= polyIn[0];
		CVector	v1= polyIn[i+1];
		CVector	v2= polyIn[i+2];
		// cylinder: no projection
		
		clipProjected(v0,v1,v2);
	}
	
}

// -----------------------------------------------------------------------------------------------
void	CRTRay::clipProjected(const NLMISC::CVector &v0, const NLMISC::CVector &v1, const NLMISC::CVector &v2)
{
	CUV	tri[3];

	tri[0].U = v0.x;	tri[0].V = v0.y;
	tri[1].U = v2.x;	tri[1].V = v2.y;
	tri[2].U = v1.x;	tri[2].V = v1.y;
	
	// Backface swapping
	if (((tri[1].U-tri[0].U) * (tri[2].V-tri[0].V) - (tri[1].V-tri[0].V) * (tri[2].U-tri[0].U)) < 0.0f)
	{
		swap(tri[0],tri[1]);
	}
	
	
	// **** Clip the convex shapes
	std::vector<SConvexShape> shapesOut;
	for (uint32 i = 0; i < Shapes.size(); ++i)
	{
		SConvexShape &rShp = Shapes[i];
		
		// Clip each shapes with the triangle
		if (isShapeMustBeClippedByTriangle (rShp, tri))
		{
			std::vector<SConvexShape> shapesTmp;
			shapesTmp.resize (0);
			clipShape (rShp, tri, shapesTmp);
			for (uint32 j = 0; j < shapesTmp.size(); ++j)
				shapesOut.push_back (shapesTmp[j]);
		}
		else // The shape is not clipped by the triangle so must be add it directly
		{
			shapesOut.push_back (rShp);
		}
	}
	
	// We are now like shapesOut
	Shapes = shapesOut;
}

// -----------------------------------------------------------------------------------------------
float CRTRay::getArea ()
{
	float rSize = 0.0f;

	// For all shapes
	for (uint32 i = 0; i < Shapes.size(); ++i)
	{
		SConvexShape &rShp = Shapes[i];

		// Get all triangles from the shapes	
		for (uint32 j = 0; j < rShp.Vertices.size()-2; ++j)
		{
			CUV v1 = rShp.Vertices[j+1] - rShp.Vertices[0];
			CUV v2 = rShp.Vertices[j+2] - rShp.Vertices[0];
			
			rSize += 0.5f * fabsf(v1.U*v2.V - v1.V*v2.U);
		}
	}

	return rSize;
}

// -----------------------------------------------------------------------------------------------
bool CRTRay::isShapeMustBeClippedByTriangle (CRTRay::SConvexShape& scs, CUV tri[3])
{
	uint32 i,j;
	bool bAllVertExt;
	// Is the convex shape vertices are all on a side of the triangle
	for (i = 0; i < 3; ++i)
	{
		CUV &p0 = tri[i];
		CUV &p1 = tri[(i+1)%3];
		bAllVertExt = true;
		for (j = 0; j < scs.Vertices.size(); ++j)
			// Does the vertex j is interior ?
			if (((p1.U-p0.U) * (scs.Vertices[j].V-p0.V) - (p1.V-p0.V) * (scs.Vertices[j].U-p0.U)) > 0.0f)
			{
				bAllVertExt = false; // Yes so all vertex are NOT exterior
				break;
			}
		if (bAllVertExt)
			return false; // Clip not needed because all vertices exterior
	}
	// Is all vertices of the triangle on a side of the convex shape side
	for (i = 0; i < scs.Vertices.size(); ++i)
	{
		CUV &p0 = scs.Vertices[i];
		CUV &p1 = scs.Vertices[(i+1)%scs.Vertices.size()];
		bAllVertExt = true;
		for (j = 0; j < 3; ++j)
			// Does the vertex j is interior ?
			if ((p1.U-p0.U) * (tri[j].V-p0.V) - (p1.V-p0.V) * (tri[j].U-p0.U) > 0.0f)
			{
				bAllVertExt = false; // Yes so all vertex are NOT exterior
				break;
			}
		if (bAllVertExt)
			return false; // Clip not needed because all vertices exterior
	}
	return true;
}

// -----------------------------------------------------------------------------------------------
void CRTRay::clipShape (CRTRay::SConvexShape& ShapeIn, CUV Tri[3], vector<CRTRay::SConvexShape> &ShapesOut)
{
	uint32 i, j, lastj;
	SConvexShape Front, Back, BackInput;
	BackInput = ShapeIn;

	// For each side of the triangle
	for (i = 0; i < 3; ++i)
	{
		CUV &sideV0 = Tri[i];
		CUV &sideV1 = Tri[(i+1)%3];

		// Front is the polygon exterior to the side (which does not contain the triangle)
		Front.Vertices.resize (0);
		Back.Vertices.resize (0);

		lastj = BackInput.Vertices.size()-1;
		bool previousExt = ((sideV1.U-sideV0.U) * (BackInput.Vertices[lastj].V-sideV0.V) 
							- (sideV1.V-sideV0.V) * (BackInput.Vertices[lastj].U-sideV0.U) < 0.0f);
		// BackInput -> Back, Front   split from the current edge
		for (j = 0; j < BackInput.Vertices.size(); ++j)
		{
			bool currentExt = ((sideV1.U-sideV0.U) * (BackInput.Vertices[j].V-sideV0.V) 
								- (sideV1.V-sideV0.V) * (BackInput.Vertices[j].U-sideV0.U) < 0.0f);
			if (currentExt)
			{
				// Vertex j exterior
				if (!previousExt) // Previous vertex interior ?
				{
					// Ok, intersect
					CUV tmp = getLineIntersection (BackInput.Vertices[lastj], BackInput.Vertices[j], sideV0, sideV1);
					Front.Vertices.push_back (tmp);
					Back.Vertices.push_back (tmp);
				}
				// Store new vertex front
				Front.Vertices.push_back (BackInput.Vertices[j]);
			}
			else
			{
				// Vertex j is interior
				if (previousExt) // Previous vertex exterior ?
				{
					// Ok, intersect
					CUV tmp = getLineIntersection (BackInput.Vertices[lastj], BackInput.Vertices[j], sideV0, sideV1);
					Front.Vertices.push_back (tmp);
					Back.Vertices.push_back (tmp);
				}
				// Store new vertex back
				Back.Vertices.push_back (BackInput.Vertices[j]);
			}
			previousExt = currentExt;
			lastj = j;
		}

		// Run through the front and back to weld vertices
		weldVertices (Front);
		weldVertices (Back);

		if(Front.Vertices.size() > 2)
			// Front is a poly that we will out
			ShapesOut.push_back (Front);

		// Get the back poly to the next iteration
		BackInput = Back;
		
		if (BackInput.Vertices.size() < 3)
			return;
	}
}

// -----------------------------------------------------------------------------------------------
void CRTRay::weldVertices (CRTRay::SConvexShape& Shp)
{
	uint32 curVertex = 0;
	for (uint32 j = 0; j < Shp.Vertices.size(); ++j)
	{
		CUV &p0 = Shp.Vertices[j];
		CUV &p1 = Shp.Vertices[(j+1)%Shp.Vertices.size()];
		if (((p1.U-p0.U)*(p1.U-p0.U)+(p1.V-p0.V)*(p1.V-p0.V)) > 0.0001f)
		{
			Shp.Vertices[curVertex] = p0;
			curVertex++;
		}
	}
	Shp.Vertices.resize (curVertex);
}


// -----------------------------------------------------------------------------------------------
CUV CRTRay::getLineIntersection (const CUV &l1p1, const CUV &l1p2, const CUV &l2p1, const CUV &l2p2)
{
	float denominator = (l1p2.U-l1p1.U)*(l2p2.V-l2p1.V) - (l1p2.V-l1p1.V)*(l2p2.U-l2p1.U);
	if (denominator == 0.0)
		return l1p1; // The segment are colinear
	float k = ((l2p1.U-l1p1.U)*(l2p2.V-l2p1.V) - (l2p1.V-l1p1.V)*(l2p2.U-l2p1.U) ) / denominator;
	if (k <= 0.0f)
		return l1p1;
	if (k >= 1.0f)
		return l1p2;

	return l1p1 + (l1p2-l1p1) * k;
}

// ***********************************************************************************************
// Light accelerator for directionnal lights
// ***********************************************************************************************

// -----------------------------------------------------------------------------------------------
CRTLightAccelDir::CRTLightAccelDir()
{
	rMin = 100000.0f;
	rMax = -100000.0f;
}

// -----------------------------------------------------------------------------------------------
CRTLightAccelDir::~CRTLightAccelDir()
{
}

// -----------------------------------------------------------------------------------------------
void CRTLightAccelDir::create (int nSize, float rRadius, CVector &vDirection)
{
	grid.create	( nSize, 2*rRadius );

	CMatrix	tmp;
	CVector	I = (fabs(vDirection*CVector(1.f,0,0))>0.99)?CVector(0.f,1.f,0.f):CVector(1.f,0.f,0.f);
	CVector	K = vDirection;
	CVector	J = K^I;
	J.normalize();
	I=J^K;
	I.normalize();
	
	tmp.identity();
	tmp.setRot (I, J, K, true);
	invMat = tmp;		
	invMat.invert ();

	tmp.identity();
	grid.changeBase (tmp);
}

// -----------------------------------------------------------------------------------------------
void CRTLightAccelDir::insert (CTriangle &tri, SGridCell &cell)
{
	CVector vMin;
	CVector vMax;
	CTriangle t = tri;

	t.V0 = invMat.mulPoint (t.V0);
	t.V1 = invMat.mulPoint (t.V1);
	t.V2 = invMat.mulPoint (t.V2);

	vMin = t.V0; vMax = t.V0;
	
	if (vMin.x > t.V1.x) vMin.x = t.V1.x;
	if (vMin.y > t.V1.y) vMin.y = t.V1.y;
	if (vMin.z > t.V1.z) vMin.z = t.V1.z;
	if (vMin.x > t.V2.x) vMin.x = t.V2.x;
	if (vMin.y > t.V2.y) vMin.y = t.V2.y;
	if (vMin.z > t.V2.z) vMin.z = t.V2.z;

	if (vMax.x < t.V1.x) vMax.x = t.V1.x;
	if (vMax.y < t.V1.y) vMax.y = t.V1.y;
	if (vMax.z < t.V1.z) vMax.z = t.V1.z;
	if (vMax.x < t.V2.x) vMax.x = t.V2.x;
	if (vMax.y < t.V2.y) vMax.y = t.V2.y;
	if (vMax.z < t.V2.z) vMax.z = t.V2.z;

	grid.insert (vMin, vMax, cell);
}

// -----------------------------------------------------------------------------------------------
void CRTLightAccelDir::select (CVector &v)
{
	CVector vSel = v;
	vSel = invMat.mulPoint (vSel);
	grid.select (vSel, vSel);
	itSel = grid.begin();
}

// -----------------------------------------------------------------------------------------------
void CRTLightAccelDir::select (CVector &v, float rRadius)
{
	CVector vSelMin = v, vSelMax;
	vSelMin = invMat.mulPoint (vSelMin);
	vSelMax = vSelMin;

	vSelMin.x -= sqrtf(2.0f)*rRadius;
	vSelMin.y -= sqrtf(2.0f)*rRadius;
	vSelMax.x += sqrtf(2.0f)*rRadius;
	vSelMax.y += sqrtf(2.0f)*rRadius;

	grid.select (vSelMin, vSelMax);
	itSel = grid.begin();
}

// -----------------------------------------------------------------------------------------------
SGridCell CRTLightAccelDir::getSel ()
{
	return *itSel;
}

// -----------------------------------------------------------------------------------------------
void CRTLightAccelDir::nextSel ()
{
	++itSel;
}

// -----------------------------------------------------------------------------------------------
bool CRTLightAccelDir::isEndSel ()
{
	return (itSel == grid.end());
}

} // NL3D

/* End of mesh_lightmapper_rt.cpp */
