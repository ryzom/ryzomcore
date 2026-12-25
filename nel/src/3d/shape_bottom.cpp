// NeL - MMORPG Framework <https://wiki.ryzom.dev/>
// Copyright (C) 2026  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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

#include "nel/3d/shape_bottom.h"
#include "nel/3d/mesh.h"
#include "nel/3d/mesh_geom.h"
#include "nel/3d/mesh_mrm.h"
#include "nel/3d/mesh_multi_lod.h"

#include "nel/misc/matrix.h"
#include "nel/misc/vectord.h"

#include <map>
#include <set>
#include <limits>

using namespace NLMISC;

#ifdef DEBUG_NEW
#define new DEBUG_NEW
#endif

namespace NL3D {

const float CShapeBottom::LevelTolerance = 0.01f;
const float CShapeBottom::GroundTolerance = 0.01f;

namespace {

struct CPositionLess
{
	bool operator()(const CVector &a, const CVector &b) const
	{
		if (a.x != b.x) return a.x < b.x;
		if (a.y != b.y) return a.y < b.y;
		return a.z < b.z;
	}
};

uint32 findRoot(std::vector<uint32> &parents, uint32 id)
{
	uint32 root = id;
	while (parents[root] != root)
		root = parents[root];
	while (parents[id] != root)
	{
		uint32 next = parents[id];
		parents[id] = root;
		id = next;
	}
	return root;
}

void addIndexedTriangles(const CVertexBuffer &vb, const CIndexBuffer &primitive, const std::vector<CMRMWedgeGeom> *geomorphs, std::vector<CTriangle> &tris)
{
	CVertexBufferRead vba;
	vb.lock(vba);
	CIndexBufferRead iba;
	primitive.lock(iba);
	const uint numVertices = vb.getNumVertices();
	const uint numTris = primitive.getNumIndexes() / 3;
	const bool indices32 = iba.getFormat() == CIndexBuffer::Indices32;
	const uint32 *indexPtr32 = (const uint32 *)iba.getPtr();
	const uint16 *indexPtr16 = (const uint16 *)iba.getPtr();
	for (uint tri = 0; tri < numTris; ++tri)
	{
		CVector v[3];
		bool valid = true;
		for (uint corner = 0; corner < 3; ++corner)
		{
			uint32 index = indices32 ? indexPtr32[tri * 3 + corner] : (uint32)indexPtr16[tri * 3 + corner];
			// The first vertices of a MRM lod are blended between two others, and are at the first of them when the lod is complete
			if (geomorphs && index < geomorphs->size())
				index = (*geomorphs)[index].Start;
			if (index >= numVertices)
			{
				valid = false;
				break;
			}
			v[corner] = *vba.getVertexCoordPointer(index);
		}
		if (valid)
			tris.push_back(CTriangle(v[0], v[1], v[2]));
	}
}

} // anonymous namespace

// ***************************************************************************
CShapeBottom::CShapeBottom()
{
	clear();
}

// ***************************************************************************
void CShapeBottom::clear()
{
	Vertices.clear();
	Edges.clear();
	MinZ = 0.f;
	MaxZ = 0.f;
	Radius = 0.f;
	NumRings = 0;
}

// ***************************************************************************
bool CShapeBottom::build(const IShape &shape)
{
	clear();

	const CMesh *mesh = dynamic_cast<const CMesh *>(&shape);
	const CMeshMRM *meshMRM = dynamic_cast<const CMeshMRM *>(&shape);
	const CMeshMultiLod *meshMulti = dynamic_cast<const CMeshMultiLod *>(&shape);
	if (mesh)
	{
		addMeshGeom(mesh->getMeshGeom());
	}
	else if (meshMRM)
	{
		addMeshGeom(meshMRM->getMeshGeom());
	}
	else if (meshMulti)
	{
		// Every lod is seen at some distance, and each has its own end. The coarse mesh is a few
		// large faces that stand for the shape far away, and its corners are not where the shape ends.
		for (uint slot = 0; slot < meshMulti->getNumSlotMesh(); ++slot)
		{
			if (!(meshMulti->getSlotFlags(slot) & CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot::CoarseMesh))
				addMeshGeom(meshMulti->getMeshGeom(slot));
		}
	}
	return !Vertices.empty();
}

// ***************************************************************************
void CShapeBottom::addMeshGeom(const IMeshGeom &meshGeom)
{
	std::vector<CTriangle> tris;
	const CMeshGeom *geom = dynamic_cast<const CMeshGeom *>(&meshGeom);
	const CMeshMRMGeom *geomMRM = dynamic_cast<const CMeshMRMGeom *>(&meshGeom);
	if (geom)
	{
		const CVertexBuffer &vb = geom->getVertexBuffer();
		for (uint block = 0; block < geom->getNbMatrixBlock(); ++block)
			for (uint pass = 0; pass < geom->getNbRdrPass(block); ++pass)
				addIndexedTriangles(vb, geom->getRdrPassPrimitiveBlock(block, pass), NULL, tris);
	}
	else if (geomMRM && geomMRM->getNbLod() > 0)
	{
		// The most detailed lod
		const CVertexBuffer &vb = geomMRM->getVertexBuffer();
		const uint lod = geomMRM->getNbLod() - 1;
		for (uint pass = 0; pass < geomMRM->getNbRdrPass(lod); ++pass)
			addIndexedTriangles(vb, geomMRM->getRdrPassPrimitiveBlock(lod, pass), &geomMRM->getGeomorphs(lod), tris);
	}
	addTriangles(tris);
}

// ***************************************************************************
void CShapeBottom::addTriangles(const std::vector<CTriangle> &tris)
{
	if (tris.empty())
		return;

	// One vertex for each position
	typedef std::map<CVector, uint32, CPositionLess> TPositionMap;
	TPositionMap positionMap;
	std::vector<CVector> positions;
	std::vector<uint32> triVertices(tris.size() * 3);
	for (uint tri = 0; tri < tris.size(); ++tri)
	{
		const CVector *v[3] = { &tris[tri].V0, &tris[tri].V1, &tris[tri].V2 };
		for (uint corner = 0; corner < 3; ++corner)
		{
			std::pair<TPositionMap::iterator, bool> res = positionMap.insert(std::make_pair(*v[corner], (uint32)positions.size()));
			if (res.second)
				positions.push_back(*v[corner]);
			triVertices[tri * 3 + corner] = res.first->second;
		}
	}

	// The lowest and the highest height
	float minZ = positions[0].z;
	float maxZ = positions[0].z;
	for (uint i = 1; i < positions.size(); ++i)
	{
		minZ = std::min(minZ, positions[i].z);
		maxZ = std::max(maxZ, positions[i].z);
	}
	if (minZ > GroundTolerance)
		return;
	const float levelZ = minZ + LevelTolerance;

	// The open edges: the edges that only one triangle has
	typedef std::map<std::pair<uint32, uint32>, uint32> TEdgeMap;
	TEdgeMap edges;
	for (uint tri = 0; tri < tris.size(); ++tri)
	{
		const uint32 *v = &triVertices[tri * 3];
		if (v[0] == v[1] || v[1] == v[2] || v[2] == v[0])
			continue;
		for (uint corner = 0; corner < 3; ++corner)
		{
			uint32 a = v[corner];
			uint32 b = v[(corner + 1) % 3];
			if (a > b)
				std::swap(a, b);
			++edges[std::make_pair(a, b)];
		}
	}

	// The rings: the vertices that open edges join
	std::vector<uint32> parents(positions.size());
	std::vector<bool> onOpenEdge(positions.size(), false);
	for (uint i = 0; i < parents.size(); ++i)
		parents[i] = i;
	for (TEdgeMap::const_iterator it = edges.begin(); it != edges.end(); ++it)
	{
		if (it->second != 1)
			continue;
		onOpenEdge[it->first.first] = true;
		onOpenEdge[it->first.second] = true;
		uint32 rootA = findRoot(parents, it->first.first);
		uint32 rootB = findRoot(parents, it->first.second);
		if (rootA != rootB)
			parents[rootB] = rootA;
	}

	// A ring is an end in the ground when all of it is under the height of the origin
	std::vector<bool> ringRises(positions.size(), false);
	for (uint i = 0; i < positions.size(); ++i)
	{
		if (onOpenEdge[i] && positions[i].z > GroundTolerance)
			ringRises[findRoot(parents, i)] = true;
	}

	// Add the bottom of this mesh to what there is
	typedef std::map<CVector, uint32, CPositionLess> TKnownMap;
	TKnownMap known;
	for (uint i = 0; i < Vertices.size(); ++i)
		known[Vertices[i]] = i;
	if (Vertices.empty() || minZ < MinZ)
		MinZ = minZ;
	MaxZ = std::max(MaxZ, maxZ);
	const uint32 notInBottom = std::numeric_limits<uint32>::max();
	std::vector<uint32> bottomIndices(positions.size(), notInBottom);
	for (uint i = 0; i < positions.size(); ++i)
	{
		bool inBottom = positions[i].z <= levelZ;
		if (onOpenEdge[i])
		{
			uint32 root = findRoot(parents, i);
			if (!ringRises[root])
			{
				inBottom = true;
				if (root == i)
					++NumRings;
			}
		}
		if (!inBottom)
			continue;
		std::pair<TKnownMap::iterator, bool> res = known.insert(std::make_pair(positions[i], (uint32)Vertices.size()));
		if (res.second)
		{
			Vertices.push_back(positions[i]);
			Radius = std::max(Radius, CVector(positions[i].x, positions[i].y, 0.f).norm());
		}
		bottomIndices[i] = res.first->second;
	}

	// The edges between vertices of the bottom
	std::set<std::pair<uint32, uint32> > knownEdges(Edges.begin(), Edges.end());
	for (TEdgeMap::const_iterator it = edges.begin(); it != edges.end(); ++it)
	{
		uint32 a = bottomIndices[it->first.first];
		uint32 b = bottomIndices[it->first.second];
		if (a == notInBottom || b == notInBottom || a == b)
			continue;
		if (a > b)
			std::swap(a, b);
		if (knownEdges.insert(std::make_pair(a, b)).second)
			Edges.push_back(std::make_pair(a, b));
	}
}

// ***************************************************************************
void CShapeBottom::getPoints(const CMatrix &matrix, float edgeStep, std::vector<CVector> &points) const
{
	points.resize(Vertices.size());
	for (uint i = 0; i < Vertices.size(); ++i)
		points[i] = matrix * Vertices[i];
	for (uint i = 0; i < Edges.size(); ++i)
	{
		const CVector a = points[Edges[i].first];
		const CVector b = points[Edges[i].second];
		const uint numSteps = (uint)ceilf((b - a).norm() / edgeStep);
		for (uint step = 1; step < numSteps; ++step)
			points.push_back(a + (b - a) * ((float)step / (float)numSteps));
	}
}

// ***************************************************************************
// ***************************************************************************

namespace {

// The height of a triangle that faces up over or under a point, false if the point is not over or under it
bool getHeightOnTriangle(const CTriangle &tri, float x, float y, float &height)
{
	const CVector normal = (tri.V1 - tri.V0) ^ (tri.V2 - tri.V0);
	if (normal.z <= 0.f)
		return false;
	if ((tri.V1.x - tri.V0.x) * (y - tri.V0.y) - (tri.V1.y - tri.V0.y) * (x - tri.V0.x) < 0.f) return false;
	if ((tri.V2.x - tri.V1.x) * (y - tri.V1.y) - (tri.V2.y - tri.V1.y) * (x - tri.V1.x) < 0.f) return false;
	if ((tri.V0.x - tri.V2.x) * (y - tri.V2.y) - (tri.V0.y - tri.V2.y) * (x - tri.V2.x) < 0.f) return false;
	height = tri.V0.z - (normal.x * (x - tri.V0.x) + normal.y * (y - tri.V0.y)) / normal.z;
	return true;
}

// The ground as a solid
class CGroundSolid
{
public:
	CGroundSolid(const std::vector<CTriangle> &tris)
	{
		m_Tris.reserve(tris.size());
		for (uint i = 0; i < tris.size(); ++i)
		{
			CTri tri;
			tri.V[0] = tris[i].V0;
			tri.V[1] = tris[i].V1;
			tri.V[2] = tris[i].V2;
			tri.Normal = (tri.V[1] - tri.V[0]) ^ (tri.V[2] - tri.V[0]);
			if (tri.Normal.sqrnorm() > 0.0)
				m_Tris.push_back(tri);
		}
	}

	// A point just under the ground the origin stands on, false if there is no ground there
	bool setAnchor(double depth)
	{
		bool found = false;
		double ground = 0.0;
		for (uint i = 0; i < m_Tris.size(); ++i)
		{
			double height;
			if (getHeight(m_Tris[i], 0.0, 0.0, height) && (!found || fabs(height) < fabs(ground)))
			{
				found = true;
				ground = height;
			}
		}
		m_Anchor = CVectorD(0.0, 0.0, ground - depth);
		return found;
	}

	// A point is inside when the line to it from the anchor crosses the ground an even number of times, and there is ground over it
	bool isInside(const CVectorD &point) const
	{
		uint crossings = 0;
		bool groundOver = false;
		for (uint i = 0; i < m_Tris.size(); ++i)
		{
			const CTri &tri = m_Tris[i];
			if (crosses(tri, m_Anchor, point))
				++crossings;
			double height;
			if (!groundOver && getHeight(tri, point.x, point.y, height) && height >= point.z)
				groundOver = true;
		}
		return groundOver && !(crossings & 1);
	}

	// The nearest point of the ground, and how far it is
	double getNearest(const CVectorD &point, CVectorD &nearest) const
	{
		double best = std::numeric_limits<double>::max();
		for (uint i = 0; i < m_Tris.size(); ++i)
		{
			const CVectorD candidate = getNearestOnTriangle(m_Tris[i], point);
			const double sqrDist = (candidate - point).sqrnorm();
			if (sqrDist < best)
			{
				best = sqrDist;
				nearest = candidate;
			}
		}
		return sqrt(best);
	}

	bool empty() const { return m_Tris.empty(); }

private:
	struct CTri
	{
		CVectorD V[3];
		CVectorD Normal;
	};

	static bool getHeight(const CTri &tri, double x, double y, double &height)
	{
		if (tri.Normal.z <= 0.0)
			return false;
		for (uint i = 0; i < 3; ++i)
		{
			const CVectorD &a = tri.V[i];
			const CVectorD &b = tri.V[(i + 1) % 3];
			if ((b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x) < 0.0)
				return false;
		}
		height = tri.V[0].z - (tri.Normal.x * (x - tri.V[0].x) + tri.Normal.y * (y - tri.V[0].y)) / tri.Normal.z;
		return true;
	}

	// On which side of the line from a to b an edge passes. Two triangles that share an edge get opposite answers
	// from the same numbers, so a line that passes through the edge crosses one of them, and only one.
	static bool edgeSide(const CVectorD &a, const CVectorD &b, const CVectorD &v0, const CVectorD &v1)
	{
		const bool flip = (v1.x != v0.x) ? (v1.x < v0.x) : ((v1.y != v0.y) ? (v1.y < v0.y) : (v1.z < v0.z));
		const CVectorD &lo = flip ? v1 : v0;
		const CVectorD &hi = flip ? v0 : v1;
		const bool positive = ((b - a) * ((lo - a) ^ (hi - a))) > 0.0;
		return flip ? !positive : positive;
	}

	static bool crosses(const CTri &tri, const CVectorD &a, const CVectorD &b)
	{
		const bool sideA = ((a - tri.V[0]) * tri.Normal) > 0.0;
		const bool sideB = ((b - tri.V[0]) * tri.Normal) > 0.0;
		if (sideA == sideB)
			return false;
		const bool side0 = edgeSide(a, b, tri.V[0], tri.V[1]);
		const bool side1 = edgeSide(a, b, tri.V[1], tri.V[2]);
		const bool side2 = edgeSide(a, b, tri.V[2], tri.V[0]);
		return side0 == side1 && side1 == side2;
	}

	static CVectorD getNearestOnTriangle(const CTri &tri, const CVectorD &p)
	{
		const CVectorD &a = tri.V[0];
		const CVectorD &b = tri.V[1];
		const CVectorD &c = tri.V[2];
		const CVectorD ab = b - a;
		const CVectorD ac = c - a;
		const CVectorD ap = p - a;
		const double d1 = ab * ap;
		const double d2 = ac * ap;
		if (d1 <= 0.0 && d2 <= 0.0)
			return a;
		const CVectorD bp = p - b;
		const double d3 = ab * bp;
		const double d4 = ac * bp;
		if (d3 >= 0.0 && d4 <= d3)
			return b;
		const double vc = d1 * d4 - d3 * d2;
		if (vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0)
			return a + ab * (d1 / (d1 - d3));
		const CVectorD cp = p - c;
		const double d5 = ab * cp;
		const double d6 = ac * cp;
		if (d6 >= 0.0 && d5 <= d6)
			return c;
		const double vb = d5 * d2 - d1 * d6;
		if (vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0)
			return a + ac * (d2 / (d2 - d6));
		const double va = d3 * d6 - d5 * d4;
		if (va <= 0.0 && (d4 - d3) >= 0.0 && (d5 - d6) >= 0.0)
			return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
		const double denom = 1.0 / (va + vb + vc);
		return a + ab * (vb * denom) + ac * (vc * denom);
	}

	std::vector<CTri> m_Tris;
	CVectorD m_Anchor;
};

} // anonymous namespace

// ***************************************************************************
float CShapeBottomGround::getPull(const std::vector<CVector> &points, float margin) const
{
	float pull = 0.f;
	for (uint i = 0; i < points.size(); ++i)
	{
		const CVector &point = points[i];
		bool found = false;
		float ground = 0.f;
		for (uint j = 0; j < Triangles.size(); ++j)
		{
			float height;
			if (getHeightOnTriangle(Triangles[j], point.x, point.y, height) && (!found || fabsf(height) < fabsf(ground)))
			{
				found = true;
				ground = height;
			}
		}
		if (found)
			pull = std::max(pull, point.z - (ground - margin));
	}
	return pull;
}

// ***************************************************************************
bool CShapeBottomGround::getMove(const std::vector<CVector> &points, float margin, float maxMove, CVector &move) const
{
	move = CVector::Null;
	CGroundSolid solid(Triangles);
	if (solid.empty() || !solid.setAnchor(2.0 * (double)margin))
		return false;

	// A point that is brought inside ends a little deeper than the margin, so that it stays in at the next look
	const double target = (double)margin + 0.001;
	CVectorD total(0.0, 0.0, 0.0);
	for (uint iteration = 0; iteration < 64; ++iteration)
	{
		// The point that is the furthest out, or the least deep
		sint worst = -1;
		double worstDepth = (double)margin;
		CVectorD worstNearest;
		for (uint i = 0; i < points.size(); ++i)
		{
			const CVectorD point = CVectorD(points[i]) + total;
			CVectorD nearest;
			const double dist = solid.getNearest(point, nearest);
			const double depth = solid.isInside(point) ? dist : -dist;
			if (depth < worstDepth)
			{
				worst = (sint)i;
				worstDepth = depth;
				worstNearest = nearest;
			}
		}
		if (worst < 0)
		{
			move = CVector((float)total.x, (float)total.y, (float)total.z);
			return total.norm() <= (double)maxMove;
		}

		// Out: through the nearest place of the ground. In, but not deep enough: away from it.
		const CVectorD point = CVectorD(points[worst]) + total;
		CVectorD step = (worstDepth < 0.0) ? (worstNearest - point) : (point - worstNearest);
		// The instance never goes up: a point under an edge of the ground goes in sideways
		if (step.z > 0.0)
			step.z = 0.0;
		const double length = step.norm();
		if (length < 1e-6)
			return false;
		const double dist = fabs(worstDepth);
		total += step * ((worstDepth < 0.0) ? ((dist + target) / length) : ((target - dist) / length));
		if (total.norm() > 2.0 * (double)maxMove)
			return false;
	}
	return false;
}

} // NL3D

/* end of file */
