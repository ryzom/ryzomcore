// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2010  Winch Gate Property Limited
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

#include "nel/3d/mrm_builder.h"
#include "nel/3d/mrm_parameters.h"

using namespace NLMISC;
using namespace std;

#ifdef DEBUG_NEW
#define new DEBUG_NEW
#endif

namespace NL3D
{


// ***************************************************************************
// ***************************************************************************
// Tools Methods.
// ***************************************************************************
// ***************************************************************************


// ***************************************************************************
static bool	findElement(vector<sint>	&array, sint elt)
{
	return find(array.begin(), array.end(), elt) != array.end();
}
// ***************************************************************************
static bool	deleteElement(vector<sint>	&array, sint elt)
{
	bool	found=false;
	vector<sint>::iterator	it=array.begin();

	while(  (it=find(array.begin(), array.end(), elt)) != array.end() )
		found=true, array.erase(it);

	return found;
	// Do not use remove<> since it desn't modify size ... (???)
	// This doesn't seem to work.
	//return remove(array.begin(), array.end(), elt)!=array.end();
}

// ***************************************************************************

// ***************************************************************************
// ***************************************************************************
// Edge Cost methods.
// ***************************************************************************
// ***************************************************************************


// ***************************************************************************
bool	CMRMBuilder::vertexHasOneWedge(sint numvertex)
{
	CMRMVertex	&vert= TmpVertices[numvertex];
	for(sint attId=0;attId<NumAttributes;attId++)
	{
		sint	numwedge=-1;
		for(sint i=0;i<(sint)vert.SharedFaces.size();i++)
		{
			sint	w= TmpFaces[vert.SharedFaces[i]].getAssociatedWedge(attId, numvertex);
			if(numwedge>=0 && numwedge!=w)	return false;
			else	numwedge=w;
		}
	}
	return true;
}
// ***************************************************************************
bool	CMRMBuilder::vertexHasOneMaterial(sint numvertex)
{
	sint	matId=-1;
	CMRMVertex	&vert= TmpVertices[numvertex];
	for(sint i=0;i<(sint)vert.SharedFaces.size();i++)
	{
		sint	m= TmpFaces[vert.SharedFaces[i]].MaterialId;
		if(matId>=0 && matId!=m)	return false;
		else	matId=m;
	}
	return true;
}
// ***************************************************************************
bool	CMRMBuilder::vertexContinue(sint numvertex)
{
	return vertexHasOneWedge(numvertex) && vertexHasOneMaterial(numvertex);
}
// ***************************************************************************
bool	CMRMBuilder::vertexClosed(sint numvertex)
{
	CMRMVertex	&vert= TmpVertices[numvertex];
	map<CMRMEdge, sint>		EdgeShare;
	// Init to 0.
	sint i;
	for(i=0;i<(sint)vert.SharedFaces.size();i++)
	{
		CMRMFaceBuild		&f=TmpFaces[vert.SharedFaces[i]];
		EdgeShare[f.getEdge(0)]= 0;
		EdgeShare[f.getEdge(1)]= 0;
		EdgeShare[f.getEdge(2)]= 0;
	}
	// Inc count.
	for(i=0;i<(sint)vert.SharedFaces.size();i++)
	{
		CMRMFaceBuild		&f=TmpFaces[vert.SharedFaces[i]];
		EdgeShare[f.getEdge(0)]++;
		EdgeShare[f.getEdge(1)]++;
		EdgeShare[f.getEdge(2)]++;
	}
	// Test open edges.
	for(i=0;i<(sint)vert.SharedFaces.size();i++)
	{
		CMRMFaceBuild		&f=TmpFaces[vert.SharedFaces[i]];
		sint	v0= f.Corner[0].Vertex;
		sint	v1= f.Corner[1].Vertex;
		sint	v2= f.Corner[2].Vertex;
		if(EdgeShare[f.getEdge(0)]<2 && (v0==numvertex || v1==numvertex)) return false;
		if(EdgeShare[f.getEdge(1)]<2 && (v1==numvertex || v2==numvertex)) return false;
		if(EdgeShare[f.getEdge(2)]<2 && (v0==numvertex || v2==numvertex)) return false;
	}
	return true;
}
// ***************************************************************************
bool	CMRMBuilder::edgeContinue(const CMRMEdge &edge)
{
	sint v0= edge.v0;
	sint v1= edge.v1;
	CMRMVertex	&Vertex1=TmpVertices[v0];

	// build list sharing edge.
	vector<sint>	deletedFaces;
	sint i;
	for(i=0;i<(sint)Vertex1.SharedFaces.size();i++)
	{
		sint	numFace= Vertex1.SharedFaces[i];
		if(TmpFaces[numFace].hasVertex(v1))
			deletedFaces.push_back(numFace);
	}

	sint	matId=-1;
	// test if faces have same material.
	for(i=0;i<(sint)deletedFaces.size();i++)
	{
		sint	m;
		m= TmpFaces[deletedFaces[i]].MaterialId;
		if(matId>=0 && matId!=m)	return false;
		else	matId=m;
	}

	// test if faces have same wedge (for all att).
	for(sint attId=0;attId<NumAttributes;attId++)
	{
		sint	numwedge1=-1,numwedge2=-1;
		for(i=0;i<(sint)deletedFaces.size();i++)
		{
			sint	w;
			w= TmpFaces[deletedFaces[i]].getAssociatedWedge(attId, v0);
			if(numwedge1>=0 && numwedge1!=w)	return false;
			else	numwedge1=w;
			w= TmpFaces[deletedFaces[i]].getAssociatedWedge(attId, v1);
			if(numwedge2>=0 && numwedge2!=w)	return false;
			else	numwedge2=w;
		}
	}

	return true;
}
// ***************************************************************************
// a * (1 - t) + b * t, each float operation rounded alike in every build (see CMRMArithmetic)
static CVector interpolate(const CVector &a, const CVector &b, float t)
{
	const float s = CMRMArithmetic::sub(1.f, t);
	return CVector(CMRMArithmetic::add(CMRMArithmetic::mul(a.x, s), CMRMArithmetic::mul(b.x, t)),
	    CMRMArithmetic::add(CMRMArithmetic::mul(a.y, s), CMRMArithmetic::mul(b.y, t)),
	    CMRMArithmetic::add(CMRMArithmetic::mul(a.z, s), CMRMArithmetic::mul(b.z, t)));
}

// ***************************************************************************
static CVectorH interpolate(const CVectorH &a, const CVectorH &b, float t)
{
	const float s = CMRMArithmetic::sub(1.f, t);
	return CVectorH(CMRMArithmetic::add(CMRMArithmetic::mul(a.x, s), CMRMArithmetic::mul(b.x, t)),
	    CMRMArithmetic::add(CMRMArithmetic::mul(a.y, s), CMRMArithmetic::mul(b.y, t)),
	    CMRMArithmetic::add(CMRMArithmetic::mul(a.z, s), CMRMArithmetic::mul(b.z, t)),
	    CMRMArithmetic::add(CMRMArithmetic::mul(a.w, s), CMRMArithmetic::mul(b.w, t)));
}

// ***************************************************************************
// The weights of the planes that hold the features of the mesh in place. A plane through an edge of a feature, square to
// a face of the edge, goes into the quadrics of the two vertices of the edge with this weight times the squared length
// of the edge: against the planes of the faces, weighted by their area, it keeps the feature where it is, sliding along
// itself.
// An open border (an edge of one face), a border between materials, a seam of a UV set:
static const double NL3D_MRM_WEIGHT_BORDER = 1000.0;
// A crease: a seam of the normals (a break of the smoothing) or of the colours, or an edge where the normals of the two
// faces differ by more than NL3D_MRM_SHARP_COS (30 degrees):
static const double NL3D_MRM_WEIGHT_CREASE = 100.0;
static const double NL3D_MRM_SHARP_COS = 0.866;
// The part of the squared length of an edge in its cost, which orders by size the collapses of flat areas, where the
// quadric error is zero: far below any error that matters.
static const double NL3D_MRM_LENGTH_WEIGHT = 1e-12;
// The weight of the squared bound of the distance of the original vertices (edgeBound), times the area of the faces of
// the quadric, in the cost; the planes of the borders and seams weigh 1000 times the squared length of their edges, those
// of the creases 100 times
static const double NL3D_MRM_BOUND_WEIGHT = 1000.0;
// A collapse that turns the normal of a face it keeps by more than this (its cosine) turns the face over
static const double NL3D_MRM_FLIP_COS = 0.2;
// The rays that tell inner vertices and faces: their count over the sphere, and the cosine with the normal below which a
// direction is out of the hemisphere of a vertex or a face
static const uint NL3D_MRM_RAY_COUNT = 96;
static const float NL3D_MRM_RAY_MIN_COS = 0.1f;
// The normal of a wedge of a coarser level is made again from its faces where it is further from theirs than this (its
// cosine, 30 degrees); a normal nearer stays, so that the level adds no wedge for it
static const double NL3D_MRM_NORMAL_KEEP_COS = 0.866;

// ***************************************************************************
void CMRMBuilder::initQuadrics()
{
	// The normal of each face, for the features below, and its area into the quadrics of its three vertices. The planes
	// of the faces are not in the quadrics: the bound of the distance of the original vertices (edgeBound) holds the
	// faces, the quadrics hold the features.
	std::vector<double> normals(TmpFaces.size() * 3, 0.0);
	for (uint f = 0; f < TmpFaces.size(); ++f)
	{
		const CMRMFaceBuild &face = TmpFaces[f];
		const CVector &p0 = TmpVertices[face.Corner[0].Vertex].Current;
		const CVector &p1 = TmpVertices[face.Corner[1].Vertex].Current;
		const CVector &p2 = TmpVertices[face.Corner[2].Vertex].Current;
		const double e1[3] = { (double)p1.x - p0.x, (double)p1.y - p0.y, (double)p1.z - p0.z };
		const double e2[3] = { (double)p2.x - p0.x, (double)p2.y - p0.y, (double)p2.z - p0.z };
		double n[3] = { e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0] };
		const double len = sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
		if (len <= 0.0)
			continue;
		n[0] /= len;
		n[1] /= len;
		n[2] /= len;
		normals[f * 3] = n[0];
		normals[f * 3 + 1] = n[1];
		normals[f * 3 + 2] = n[2];
		for (uint c = 0; c < 3; ++c)
			TmpVertices[face.Corner[c].Vertex].Quadric.Area += 0.5 * len;
	}

	// The features: for each edge of a face that is an open border, a border of materials, a seam or a crease, the plane
	// through the edge square to the face, into the quadrics of the two vertices
	for (uint f = 0; f < TmpFaces.size(); ++f)
	{
		const double *n = &normals[f * 3];
		if (n[0] == 0.0 && n[1] == 0.0 && n[2] == 0.0)
			continue;
		CMRMFaceBuild &face = TmpFaces[f];
		for (uint k = 0; k < 3; ++k)
		{
			const sint v0 = face.Corner[k].Vertex;
			const sint v1 = face.Corner[(k + 1) % 3].Vertex;
			const CMRMVertex &vertex0 = TmpVertices[v0];
			double weight = 0.0;
			uint others = 0;
			for (uint i = 0; i < vertex0.SharedFaces.size(); ++i)
			{
				const sint g = vertex0.SharedFaces[i];
				CMRMFaceBuild &other = TmpFaces[g];
				if (g == (sint)f || !other.hasVertex(v1))
					continue;
				++others;
				if (other.MaterialId != face.MaterialId)
					weight = max(weight, NL3D_MRM_WEIGHT_BORDER);
				for (sint attId = 0; attId < NumAttributes; attId++)
				{
					if (other.getAssociatedWedge(attId, v0) != face.getAssociatedWedge(attId, v0)
					    || other.getAssociatedWedge(attId, v1) != face.getAssociatedWedge(attId, v1))
						weight = max(weight, _AttributeKinds[attId] == AttributeUv ? NL3D_MRM_WEIGHT_BORDER : NL3D_MRM_WEIGHT_CREASE);
				}
				const double *m = &normals[g * 3];
				if ((m[0] != 0.0 || m[1] != 0.0 || m[2] != 0.0) && n[0] * m[0] + n[1] * m[1] + n[2] * m[2] < NL3D_MRM_SHARP_COS)
					weight = max(weight, NL3D_MRM_WEIGHT_CREASE);
			}
			if (others == 0)
				weight = NL3D_MRM_WEIGHT_BORDER;
			if (weight == 0.0)
				continue;
			const CVector &pa = vertex0.Current;
			const CVector &pb = TmpVertices[v1].Current;
			const double dir[3] = { (double)pb.x - pa.x, (double)pb.y - pa.y, (double)pb.z - pa.z };
			double m[3] = { dir[1] * n[2] - dir[2] * n[1], dir[2] * n[0] - dir[0] * n[2], dir[0] * n[1] - dir[1] * n[0] };
			const double len = sqrt(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
			if (len <= 0.0)
				continue;
			m[0] /= len;
			m[1] /= len;
			m[2] /= len;
			const double d = -(m[0] * pa.x + m[1] * pa.y + m[2] * pa.z);
			const double w = weight * (dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]);
			TmpVertices[v0].Quadric.addPlane(m[0], m[1], m[2], d, w);
			TmpVertices[v1].Quadric.addPlane(m[0], m[1], m[2], d, w);
		}
	}
}

// ***************************************************************************
float CMRMBuilder::edgeInterValue(const CMRMEdge &edge)
{
	CMRMVertex &vertex1 = TmpVertices[edge.v0], &vertex2 = TmpVertices[edge.v1];

	// **** If at least one vertex of the edge is on a mesh sewing interface, the interface decides
	if (_HasMeshInterfaces && (vertex1.InterfaceLink.InterfaceId >= 0 || vertex2.InterfaceLink.InterfaceId >= 0))
	{
		// If this is an edge of a mesh sewing interface
		if (vertex1.InterfaceLink.InterfaceId == vertex2.InterfaceLink.InterfaceId)
		{
			// Then the edge is one of the sewing interface mesh. must do special things for it
			CMRMSewingMesh &sewingMesh = _SewingMeshes[vertex1.InterfaceLink.InterfaceId];

			// get the sewing edge id
			CMRMEdge sewingEdge;
			sewingEdge.v0 = vertex1.InterfaceLink.InterfaceVertexId;
			sewingEdge.v1 = vertex2.InterfaceLink.InterfaceVertexId;

			// Get the edge in the sewing mesh which is said to be collapsed
			uint vertToCollapse;
			sint collapseId = sewingMesh.mustCollapseEdge(_CurrentLodComputed, sewingEdge, vertToCollapse);
			// if exist: if it is v0 which must collapse, then InterValue=1
			if (collapseId >= 0)
				return vertToCollapse == (uint)sewingEdge.v0 ? 1.f : 0.f;
			// This should not happens. But it is still possible if this edge don't want to collapse but if their
			// is no more choice. Take a default value
			return 0.f;
		}
		// must collapse to the vertex on the sewing interface (as if it was open)
		// NB: it is possible that both vertices are on a different sewing interface... still collapse (must have to)
		return vertex1.InterfaceLink.InterfaceId >= 0 ? 0.f : 1.f;
	}

	// **** If one vertex is "open", ie his shared faces do not represent a closed Fan, then interpolate to this one,
	// so the mesh has the same silhouette.
	const bool vc1 = vertexClosed(edge.v0);
	const bool vc2 = vertexClosed(edge.v1);
	if (!vc1 && vc2)
		return 0.f;
	if (vc1 && !vc2)
		return 1.f;

	// **** Do the same test but with vertex continue: it is preferable to not move the boundaries of a material, or a
	// mapping (the wedges the collapse keeps around the vertex it moves keep their values)
	const bool vt1 = vertexContinue(edge.v0);
	const bool vt2 = vertexContinue(edge.v1);
	if (!vt1 && vt2)
		return 0.f;
	if (vt1 && !vt2)
		return 1.f;

	// **** Else the end of the edge where the quadric error is the least: the collapse keeps one of the two vertices
	// where it is, with its wedges and its skin weights. A place between the two measures no better, and the values it
	// makes grow the vertex buffer of the mesh, which the skin manager bounds for a skinned mesh.
	CMRMQuadric quadric = vertex1.Quadric;
	quadric.add(vertex2.Quadric);
	const double error1 = quadric.error(vertex1.Current.x, vertex1.Current.y, vertex1.Current.z);
	const double error2 = quadric.error(vertex2.Current.x, vertex2.Current.y, vertex2.Current.z);
	return error2 < error1 ? 1.f : 0.f;
}

// ***************************************************************************
double CMRMBuilder::edgeError(const CMRMEdge &edge, float interValue, double *area) const
{
	const CMRMVertex &vertex1 = TmpVertices[edge.v0], &vertex2 = TmpVertices[edge.v1];
	CMRMQuadric quadric = vertex1.Quadric;
	quadric.add(vertex2.Quadric);
	if (area)
		*area = quadric.Area;
	const CVector p = interpolate(vertex1.Current, vertex2.Current, interValue);
	const double error = quadric.error(p.x, p.y, p.z);
	const double d[3] = { (double)vertex2.Current.x - vertex1.Current.x, (double)vertex2.Current.y - vertex1.Current.y,
		(double)vertex2.Current.z - vertex1.Current.z };
	return (error > 0.0 ? error : 0.0) + NL3D_MRM_LENGTH_WEIGHT * (d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
}

// ***************************************************************************
// Moller: do the triangles a and b (three points of three doubles each) cross, not in one plane? A vertex of one on the
// plane of the other within a part in 1e12 counts as on it.
static bool trianglesCross(const double a[3][3], const double b[3][3])
{
	double n[2][3], d[2], dist[2][3];
	const double(*t[2])[3] = { a, b };
	for (uint k = 0; k < 2; ++k)
	{
		const double *p0 = t[k][0], *p1 = t[k][1], *p2 = t[k][2];
		const double u[3] = { p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2] }, w[3] = { p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2] };
		n[k][0] = u[1] * w[2] - u[2] * w[1], n[k][1] = u[2] * w[0] - u[0] * w[2], n[k][2] = u[0] * w[1] - u[1] * w[0];
		d[k] = -(n[k][0] * p0[0] + n[k][1] * p0[1] + n[k][2] * p0[2]);
	}
	for (uint k = 0; k < 2; ++k)
	{
		// the distances of the vertices of one to the plane of the other
		const double(*o)[3] = t[1 - k];
		const double *m = n[k];
		const double scale = sqrt(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]) * 1e-12
		    * (1.0 + fabs(o[0][0]) + fabs(o[0][1]) + fabs(o[0][2]));
		uint pos = 0, neg = 0;
		for (uint i = 0; i < 3; ++i)
		{
			double e = m[0] * o[i][0] + m[1] * o[i][1] + m[2] * o[i][2] + d[k];
			if (fabs(e) <= scale)
				e = 0.0;
			dist[1 - k][i] = e;
			pos += e > 0.0, neg += e < 0.0;
		}
		if (pos == 3 || neg == 3 || (pos == 0 && neg == 0))
			return false;
	}
	// the interval each cuts on the line of the two planes
	const double dir[3] = { n[0][1] * n[1][2] - n[0][2] * n[1][1], n[0][2] * n[1][0] - n[0][0] * n[1][2], n[0][0] * n[1][1] - n[0][1] * n[1][0] };
	double lo[2], hi[2];
	for (uint k = 0; k < 2; ++k)
	{
		double p[3];
		for (uint i = 0; i < 3; ++i)
			p[i] = dir[0] * t[k][i][0] + dir[1] * t[k][i][1] + dir[2] * t[k][i][2];
		const double *e = dist[k];
		lo[k] = 1e300, hi[k] = -1e300;
		for (uint i = 0; i < 3; ++i)
		{
			if (e[i] == 0.0)
				lo[k] = std::min(lo[k], p[i]), hi[k] = std::max(hi[k], p[i]);
			for (uint j = i + 1; j < 3; ++j)
			{
				if ((e[i] > 0.0 && e[j] < 0.0) || (e[i] < 0.0 && e[j] > 0.0))
				{
					const double x = p[i] + (p[j] - p[i]) * e[i] / (e[i] - e[j]);
					lo[k] = std::min(lo[k], x), hi[k] = std::max(hi[k], x);
				}
			}
		}
		if (lo[k] > hi[k])
			return false;
	}
	const double tol = 1e-9 * (fabs(lo[0]) + fabs(hi[0]) + fabs(lo[1]) + fabs(hi[1]));
	return hi[0] > lo[1] + tol && hi[1] > lo[0] + tol;
}

// ***************************************************************************
static double pointTriangleDistance(const double p[3], const double a[3], const double b[3], const double c[3])
{
	// Ericson, the point of the triangle nearest to p
	const double ab[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, ac[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
	const double ap[3] = { p[0] - a[0], p[1] - a[1], p[2] - a[2] };
	const double d1 = ab[0] * ap[0] + ab[1] * ap[1] + ab[2] * ap[2], d2 = ac[0] * ap[0] + ac[1] * ap[1] + ac[2] * ap[2];
	double q[3];
	const double bp[3] = { p[0] - b[0], p[1] - b[1], p[2] - b[2] }, cp[3] = { p[0] - c[0], p[1] - c[1], p[2] - c[2] };
	const double d3 = ab[0] * bp[0] + ab[1] * bp[1] + ab[2] * bp[2], d4 = ac[0] * bp[0] + ac[1] * bp[1] + ac[2] * bp[2];
	const double d5 = ab[0] * cp[0] + ab[1] * cp[1] + ab[2] * cp[2], d6 = ac[0] * cp[0] + ac[1] * cp[1] + ac[2] * cp[2];
	const double vc = d1 * d4 - d3 * d2, vb = d5 * d2 - d1 * d6, va = d3 * d6 - d5 * d4;
	if (d1 <= 0.0 && d2 <= 0.0)
		q[0] = a[0], q[1] = a[1], q[2] = a[2];
	else if (d3 >= 0.0 && d4 <= d3)
		q[0] = b[0], q[1] = b[1], q[2] = b[2];
	else if (vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0)
	{
		const double t = d1 / (d1 - d3);
		q[0] = a[0] + ab[0] * t, q[1] = a[1] + ab[1] * t, q[2] = a[2] + ab[2] * t;
	}
	else if (d6 >= 0.0 && d5 <= d6)
		q[0] = c[0], q[1] = c[1], q[2] = c[2];
	else if (vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0)
	{
		const double t = d2 / (d2 - d6);
		q[0] = a[0] + ac[0] * t, q[1] = a[1] + ac[1] * t, q[2] = a[2] + ac[2] * t;
	}
	else if (va <= 0.0 && (d4 - d3) >= 0.0 && (d5 - d6) >= 0.0)
	{
		const double t = (d4 - d3) / ((d4 - d3) + (d5 - d6));
		q[0] = b[0] + (c[0] - b[0]) * t, q[1] = b[1] + (c[1] - b[1]) * t, q[2] = b[2] + (c[2] - b[2]) * t;
	}
	else
	{
		const double den = va + vb + vc;
		const double v = den > 0.0 ? vb / den : 0.0, w = den > 0.0 ? vc / den : 0.0;
		q[0] = a[0] + ab[0] * v + ac[0] * w, q[1] = a[1] + ab[1] * v + ac[1] * w, q[2] = a[2] + ab[2] * v + ac[2] * w;
	}
	const double d[3] = { p[0] - q[0], p[1] - q[1], p[2] - q[2] };
	return sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
}

// ***************************************************************************
double CMRMBuilder::edgeBound(const CMRMEdge &edge, float interValue)
{
	// the collapse keeps one of the two vertices in place (InterValue 0 or 1)
	const sint keep = interValue >= 0.5f ? edge.v1 : edge.v0;
	const sint gone = interValue >= 0.5f ? edge.v0 : edge.v1;
	// the faces around the vertex kept once the collapse is done: those of the two vertices but the faces of the edge,
	// the vertex gone replaced by the one kept
	std::vector<double> tris;
	for (uint side = 0; side < 2; ++side)
	{
		const CMRMVertex &vertex = TmpVertices[side ? gone : keep];
		for (uint i = 0; i < vertex.SharedFaces.size(); ++i)
		{
			CMRMFaceBuild &face = TmpFaces[vertex.SharedFaces[i]];
			if (face.hasVertex(keep) && face.hasVertex(gone))
				continue;
			for (uint c = 0; c < 3; ++c)
			{
				const sint v = face.Corner[c].Vertex == gone ? keep : face.Corner[c].Vertex;
				tris.push_back(TmpVertices[v].Current.x);
				tris.push_back(TmpVertices[v].Current.y);
				tris.push_back(TmpVertices[v].Current.z);
			}
		}
	}
	if (tris.empty())
		return 0.0;
	double bound = 0.0;
	for (uint side = 0; side < 2; ++side)
	{
		const std::vector<CVector> &samples = TmpVertices[side ? gone : keep].Samples;
		for (uint i = 0; i < samples.size(); ++i)
		{
			const double p[3] = { samples[i].x, samples[i].y, samples[i].z };
			double nearest = 1e300;
			for (uint t = 0; t + 8 < tris.size(); t += 9)
				nearest = std::min(nearest, pointTriangleDistance(p, &tris[t], &tris[t + 3], &tris[t + 6]));
			bound = std::max(bound, nearest);
		}
	}
	return bound;
}

// ***************************************************************************
bool CMRMBuilder::edgeDragsUv(const CMRMEdge &edge, float interValue)
{
	const sint keep = interValue >= 0.5f ? edge.v1 : edge.v0;
	const sint gone = interValue >= 0.5f ? edge.v0 : edge.v1;
	const CMRMVertex &vertex = TmpVertices[gone];
	// the faces of the edge, which the collapse deletes: a wedge of the vertex that goes that one of them holds takes the
	// value of the vertex kept in it
	std::vector<sint> edgeFaces;
	for (uint i = 0; i < vertex.SharedFaces.size(); ++i)
	{
		if (TmpFaces[vertex.SharedFaces[i]].hasVertex(keep))
			edgeFaces.push_back(vertex.SharedFaces[i]);
	}
	for (sint attId = 0; attId < NumAttributes; attId++)
	{
		if (_AttributeKinds[attId] != AttributeUv)
			continue;
		for (uint i = 0; i < vertex.SharedFaces.size(); ++i)
		{
			CMRMFaceBuild &face = TmpFaces[vertex.SharedFaces[i]];
			if (face.hasVertex(keep))
				continue;
			const sint wedge = face.getAssociatedWedge(attId, gone);
			bool held = false;
			for (uint e = 0; e < edgeFaces.size() && !held; ++e)
				held = TmpFaces[edgeFaces[e]].hasWedge(attId, wedge);
			if (!held)
				return true;
		}
	}
	return false;
}

// ***************************************************************************
uint CMRMBuilder::edgeGuards(const CMRMEdge &edge, float interValue)
{
	const sint va = edge.v0, vb = edge.v1;
	CMRMVertex &a = TmpVertices[va], &b = TmpVertices[vb];
	const CVector p = interpolate(a.Current, b.Current, interValue);
	uint guards = 0;
	sint i;

	// The faces of the edge, which the collapse deletes, and their third vertices
	std::vector<sint> edgeFaces, opposite;
	for (i = 0; i < (sint)a.SharedFaces.size(); i++)
	{
		CMRMFaceBuild &face = TmpFaces[a.SharedFaces[i]];
		if (!face.hasVertex(vb))
			continue;
		edgeFaces.push_back(a.SharedFaces[i]);
		for (uint c = 0; c < 3; ++c)
		{
			if (face.Corner[c].Vertex != va && face.Corner[c].Vertex != vb)
				opposite.push_back(face.Corner[c].Vertex);
		}
	}

	// The faces the collapse keeps around the two vertices: turned over in space, or in a UV set
	std::vector<sint> neighbours[2];
	for (uint side = 0; side < 2; ++side)
	{
		const CMRMVertex &vertex = side ? b : a;
		for (i = 0; i < (sint)vertex.SharedFaces.size(); i++)
		{
			CMRMFaceBuild &face = TmpFaces[vertex.SharedFaces[i]];
			for (uint c = 0; c < 3; ++c)
			{
				const sint v = face.Corner[c].Vertex;
				if (v != va && v != vb && !findElement(neighbours[side], v))
					neighbours[side].push_back(v);
			}
			if (face.hasVertex(va) && face.hasVertex(vb))
				continue;

			double before[3][3], after[3][3];
			bool moved[3];
			for (uint c = 0; c < 3; ++c)
			{
				const CVector &q = TmpVertices[face.Corner[c].Vertex].Current;
				moved[c] = face.Corner[c].Vertex == va || face.Corner[c].Vertex == vb;
				const CVector &r = moved[c] ? p : q;
				before[c][0] = q.x, before[c][1] = q.y, before[c][2] = q.z;
				after[c][0] = r.x, after[c][1] = r.y, after[c][2] = r.z;
			}
			double nb[3], na[3];
			{
				const double u[3] = { before[1][0] - before[0][0], before[1][1] - before[0][1], before[1][2] - before[0][2] };
				const double w[3] = { before[2][0] - before[0][0], before[2][1] - before[0][1], before[2][2] - before[0][2] };
				nb[0] = u[1] * w[2] - u[2] * w[1], nb[1] = u[2] * w[0] - u[0] * w[2], nb[2] = u[0] * w[1] - u[1] * w[0];
			}
			{
				const double u[3] = { after[1][0] - after[0][0], after[1][1] - after[0][1], after[1][2] - after[0][2] };
				const double w[3] = { after[2][0] - after[0][0], after[2][1] - after[0][1], after[2][2] - after[0][2] };
				na[0] = u[1] * w[2] - u[2] * w[1], na[1] = u[2] * w[0] - u[0] * w[2], na[2] = u[0] * w[1] - u[1] * w[0];
			}
			const double lb = sqrt(nb[0] * nb[0] + nb[1] * nb[1] + nb[2] * nb[2]);
			const double la = sqrt(na[0] * na[0] + na[1] * na[1] + na[2] * na[2]);
			if (lb > 0.0 && la > 0.0 && nb[0] * na[0] + nb[1] * na[1] + nb[2] * na[2] < NL3D_MRM_FLIP_COS * lb * la)
				guards |= GuardFlip;

			for (sint attId = 0; attId < NumAttributes; attId++)
			{
				if (_AttributeKinds[attId] != AttributeUv)
					continue;
				double uvBefore[3][2], uvAfter[3][2];
				for (uint c = 0; c < 3; ++c)
				{
					const sint wedge = face.Corner[c].Attributes[attId];
					const CVectorH &uv = TmpAttributes[attId][wedge].Current;
					uvBefore[c][0] = uvAfter[c][0] = uv.x;
					uvBefore[c][1] = uvAfter[c][1] = uv.y;
					if (!moved[c])
						continue;
					// a wedge of a deleted face takes the value the collapse interpolates in it; another keeps its own
					for (uint e = 0; e < edgeFaces.size(); ++e)
					{
						CMRMFaceBuild &deleted = TmpFaces[edgeFaces[e]];
						if (!deleted.hasWedge(attId, wedge))
							continue;
						const CVectorH itp = interpolate(TmpAttributes[attId][deleted.getAssociatedWedge(attId, va)].Current,
						    TmpAttributes[attId][deleted.getAssociatedWedge(attId, vb)].Current, interValue);
						uvAfter[c][0] = itp.x;
						uvAfter[c][1] = itp.y;
						break;
					}
				}
				const double areaBefore = (uvBefore[1][0] - uvBefore[0][0]) * (uvBefore[2][1] - uvBefore[0][1])
				    - (uvBefore[1][1] - uvBefore[0][1]) * (uvBefore[2][0] - uvBefore[0][0]);
				const double areaAfter = (uvAfter[1][0] - uvAfter[0][0]) * (uvAfter[2][1] - uvAfter[0][1])
				    - (uvAfter[1][1] - uvAfter[0][1]) * (uvAfter[2][0] - uvAfter[0][0]);
				if ((areaBefore > 0.0 && areaAfter < 0.0) || (areaBefore < 0.0 && areaAfter > 0.0))
					guards |= GuardUvFold;
			}
		}
	}

	// The link condition: the vertices next to both are the third vertices of the faces of the edge only (else the
	// collapse joins two faces into one, or makes an edge of more than two faces), and an edge inside the mesh does not
	// join two vertices of its open borders (else the collapse pinches the mesh)
	for (i = 0; i < (sint)neighbours[0].size(); i++)
	{
		if (findElement(neighbours[1], neighbours[0][i]) && !findElement(opposite, neighbours[0][i]))
		{
			guards |= GuardLink;
			break;
		}
	}
	if (edgeFaces.size() >= 2 && !(guards & GuardLink) && !vertexClosed(va) && !vertexClosed(vb))
		guards |= GuardLink;

	// Crossing: a face the collapse keeps around the two vertices, once done or half way through the geomorph (the
	// vertex that goes moves along the edge), must not cross a face it did not cross before and shares no vertex with
	if (!guards)
	{
		std::vector<sint> changed;
		for (uint side = 0; side < 2; ++side)
		{
			const CMRMVertex &vertex = side ? b : a;
			for (i = 0; i < (sint)vertex.SharedFaces.size(); i++)
			{
				CMRMFaceBuild &face = TmpFaces[vertex.SharedFaces[i]];
				if (!(face.hasVertex(va) && face.hasVertex(vb)) && !findElement(changed, vertex.SharedFaces[i]))
					changed.push_back(vertex.SharedFaces[i]);
			}
		}
		for (uint k = 0; k < changed.size() && !(guards & GuardCross); ++k)
		{
			CMRMFaceBuild &face = TmpFaces[changed[k]];
			double before[3][3], after[3][3], half[3][3];
			double lo[3] = { 1e300, 1e300, 1e300 }, hi[3] = { -1e300, -1e300, -1e300 };
			for (uint c = 0; c < 3; ++c)
			{
				const sint v = face.Corner[c].Vertex;
				const CVector &q = TmpVertices[v].Current;
				const bool moved = v == va || v == vb;
				before[c][0] = q.x, before[c][1] = q.y, before[c][2] = q.z;
				after[c][0] = moved ? p.x : q.x, after[c][1] = moved ? p.y : q.y, after[c][2] = moved ? p.z : q.z;
				for (uint x = 0; x < 3; ++x)
				{
					half[c][x] = 0.5 * (before[c][x] + after[c][x]);
					lo[x] = std::min(lo[x], std::min(before[c][x], after[c][x]));
					hi[x] = std::max(hi[x], std::max(before[c][x], after[c][x]));
				}
			}
			for (uint g = 0; g < TmpFaces.size(); ++g)
			{
				CMRMFaceBuild &other = TmpFaces[g];
				if (other.Deleted || findElement(changed, (sint)g) || findElement(edgeFaces, (sint)g))
					continue;
				if (other.hasVertex(va) || other.hasVertex(vb) || other.hasVertex(face.Corner[0].Vertex) || other.hasVertex(face.Corner[1].Vertex)
				    || other.hasVertex(face.Corner[2].Vertex))
					continue;
				double o[3][3];
				bool overlap = true;
				for (uint x = 0; x < 3 && overlap; ++x)
				{
					double ol = 1e300, oh = -1e300;
					for (uint c = 0; c < 3; ++c)
					{
						const CVector &q = TmpVertices[other.Corner[c].Vertex].Current;
						o[c][x] = x == 0 ? q.x : (x == 1 ? q.y : q.z);
						ol = std::min(ol, o[c][x]), oh = std::max(oh, o[c][x]);
					}
					overlap = oh >= lo[x] && ol <= hi[x];
				}
				if (!overlap)
					continue;
				if ((trianglesCross(after, o) || trianglesCross(half, o)) && !trianglesCross(before, o))
				{
					guards |= GuardCross;
					break;
				}
			}
		}

		// Exposure: a face of three inner vertices must not be seen from outside where it was not, once done or half
		// way through the geomorph
		if (!guards && !_InnerFaces.empty() && edgeExposes(edge, interValue, p, edgeFaces, changed))
			guards |= GuardExpose;
	}

	return guards;
}

// ***************************************************************************
// Does the list hold the element?
static bool holds(const std::vector<sint> &list, sint element) { return std::find(list.begin(), list.end(), element) != list.end(); }

// ***************************************************************************
// Moller and Trumbore, in double: does the ray from o along d meet the triangle a b c (beyond o)?
static bool rayMeetsTriangle(const CVector &o, const CVector &d, const CVector &a, const CVector &b, const CVector &c)
{
	const double e1[3] = { (double)b.x - a.x, (double)b.y - a.y, (double)b.z - a.z };
	const double e2[3] = { (double)c.x - a.x, (double)c.y - a.y, (double)c.z - a.z };
	const double h[3] = { d.y * e2[2] - d.z * e2[1], d.z * e2[0] - d.x * e2[2], d.x * e2[1] - d.y * e2[0] };
	const double det = e1[0] * h[0] + e1[1] * h[1] + e1[2] * h[2];
	if (fabs(det) < 1e-30)
		return false;
	const double inv = 1.0 / det;
	const double s[3] = { (double)o.x - a.x, (double)o.y - a.y, (double)o.z - a.z };
	const double u = (s[0] * h[0] + s[1] * h[1] + s[2] * h[2]) * inv;
	if (u < 0.0 || u > 1.0)
		return false;
	const double q[3] = { s[1] * e1[2] - s[2] * e1[1], s[2] * e1[0] - s[0] * e1[2], s[0] * e1[1] - s[1] * e1[0] };
	const double v = (d.x * q[0] + d.y * q[1] + d.z * q[2]) * inv;
	if (v < 0.0 || u + v > 1.0)
		return false;
	return (e2[0] * q[0] + e2[1] * q[1] + e2[2] * q[2]) * inv > 0.0;
}

// ***************************************************************************
sint CMRMBuilder::firstFaceMet(const CVector &o, const CVector &d, sint skip, sint skipVertex, const std::vector<sint> *deleted,
    const std::vector<sint> *changed, sint va, sint vb, const CVector *p, float along) const
{
	for (uint f = 0; f < TmpFaces.size(); ++f)
	{
		const CMRMFaceBuild &face = TmpFaces[f];
		if (face.Deleted || (sint)f == skip)
			continue;
		if (skipVertex >= 0 && (face.Corner[0].Vertex == skipVertex || face.Corner[1].Vertex == skipVertex || face.Corner[2].Vertex == skipVertex))
			continue;
		if (deleted && holds(*deleted, (sint)f))
			continue;
		CVector c[3];
		const bool moved = changed && holds(*changed, (sint)f);
		for (uint k = 0; k < 3; ++k)
		{
			const sint v = face.Corner[k].Vertex;
			c[k] = TmpVertices[v].Current;
			if (moved && (v == va || v == vb))
				c[k] += (*p - c[k]) * along;
		}
		if (rayMeetsTriangle(o, d, c[0], c[1], c[2]))
			return (sint)f;
	}
	return -1;
}

// ***************************************************************************
void CMRMBuilder::initInnerVertices()
{
	// the normal of each vertex, the sum of the normals of its faces (so weighted by their areas)
	std::vector<CVector> normals(TmpVertices.size(), CVector::Null);
	for (uint f = 0; f < TmpFaces.size(); ++f)
	{
		const CMRMFaceBuild &face = TmpFaces[f];
		const CVector &p0 = TmpVertices[face.Corner[0].Vertex].Current;
		const CVector n = (TmpVertices[face.Corner[1].Vertex].Current - p0) ^ (TmpVertices[face.Corner[2].Vertex].Current - p0);
		for (uint k = 0; k < 3; ++k)
			normals[face.Corner[k].Vertex] += n;
	}
	for (uint v = 0; v < TmpVertices.size(); ++v)
	{
		CMRMVertex &vertex = TmpVertices[v];
		vertex.Inner = false;
		if (vertex.SharedFaces.empty() || normals[v].norm() <= 0.f)
			continue;
		const CVector n = normals[v].normed();
		const CVector o = vertex.Current + n * _RayOffset;
		// the directions nearest to the normal first: a vertex seen from outside is told by its first ray
		std::vector<std::pair<float, uint> > order;
		for (uint k = 0; k < _RayDirections.size(); ++k)
		{
			const float c = _RayDirections[k] * n;
			if (c >= NL3D_MRM_RAY_MIN_COS)
				order.push_back(std::make_pair(-c, k));
		}
		std::sort(order.begin(), order.end());
		if (order.size() < 8)
			continue;
		bool inner = true;
		for (uint k = 0; k < order.size() && inner; ++k)
			inner = firstFaceMet(o, _RayDirections[order[k].second], -1, (sint)v) >= 0;
		vertex.Inner = inner;
	}
}

// ***************************************************************************
void CMRMBuilder::updateInnerFace(sint f)
{
	const CMRMFaceBuild &face = TmpFaces[f];
	if (face.Deleted || !TmpVertices[face.Corner[0].Vertex].Inner || !TmpVertices[face.Corner[1].Vertex].Inner
	    || !TmpVertices[face.Corner[2].Vertex].Inner)
	{
		_InnerFaces.erase(f);
		return;
	}
	const CVector &p0 = TmpVertices[face.Corner[0].Vertex].Current, &p1 = TmpVertices[face.Corner[1].Vertex].Current,
	              &p2 = TmpVertices[face.Corner[2].Vertex].Current;
	const CVector n = (p1 - p0) ^ (p2 - p0);
	if (n.norm() <= 0.f)
	{
		_InnerFaces.erase(f);
		return;
	}
	const CVector nn = n.normed();
	const CVector o = (p0 + p1 + p2) / 3.f + nn * _RayOffset;
	std::vector<sint> &met = _InnerFaces[f];
	met.assign(_RayDirections.size(), -2);
	for (uint k = 0; k < _RayDirections.size(); ++k)
	{
		if (_RayDirections[k] * nn >= NL3D_MRM_RAY_MIN_COS)
			met[k] = firstFaceMet(o, _RayDirections[k], f, -1);
	}
}

// ***************************************************************************
bool CMRMBuilder::edgeExposes(const CMRMEdge &edge, float interValue, const CVector &p, const std::vector<sint> &edgeFaces,
    const std::vector<sint> &changed) const
{
	const sint va = edge.v0, vb = edge.v1;
	const bool keptInner = interValue < 0.5f ? TmpVertices[va].Inner : TmpVertices[vb].Inner;
	// a face is seen once done or half way if a ray of its hemisphere meets no face
	for (uint state = 0; state < 2; ++state)
	{
		const float along = state ? 0.5f : 1.f;
		// the faces the collapse keeps and moves: those of three inner vertices once done, seen from outside where they
		// were not
		for (uint i = 0; i < changed.size(); ++i)
		{
			const CMRMFaceBuild &face = TmpFaces[changed[i]];
			CVector c[3];
			bool inner = true;
			for (uint k = 0; k < 3; ++k)
			{
				const sint v = face.Corner[k].Vertex;
				c[k] = TmpVertices[v].Current;
				if (v == va || v == vb)
				{
					c[k] += (p - c[k]) * along;
					inner = inner && keptInner;
				}
				else
					inner = inner && TmpVertices[v].Inner;
			}
			if (!inner)
				continue;
			// a face already seen from outside before the collapse is no new exposure
			std::map<sint, std::vector<sint> >::const_iterator it = _InnerFaces.find(changed[i]);
			if (it != _InnerFaces.end() && std::find(it->second.begin(), it->second.end(), -1) != it->second.end())
				continue;
			const CVector n = (c[1] - c[0]) ^ (c[2] - c[0]);
			if (n.norm() <= 0.f)
				continue;
			const CVector nn = n.normed();
			const CVector o = (c[0] + c[1] + c[2]) / 3.f + nn * _RayOffset;
			for (uint k = 0; k < _RayDirections.size(); ++k)
			{
				if (_RayDirections[k] * nn >= NL3D_MRM_RAY_MIN_COS
				    && firstFaceMet(o, _RayDirections[k], changed[i], -1, &edgeFaces, &changed, va, vb, &p, along) < 0)
					return true;
			}
		}
		// the other faces of three inner vertices: their rays that met a face the collapse deletes or moves
		for (std::map<sint, std::vector<sint> >::const_iterator it = _InnerFaces.begin(); it != _InnerFaces.end(); ++it)
		{
			const sint f = it->first;
			if (holds(edgeFaces, f) || holds(changed, f))
				continue;
			const CMRMFaceBuild &face = TmpFaces[f];
			bool centreKnown = false;
			CVector o;
			for (uint k = 0; k < it->second.size(); ++k)
			{
				const sint met = it->second[k];
				if (met < 0 || (!holds(edgeFaces, met) && !holds(changed, met)))
					continue;
				if (!centreKnown)
				{
					const CVector &p0 = TmpVertices[face.Corner[0].Vertex].Current, &p1 = TmpVertices[face.Corner[1].Vertex].Current,
					              &p2 = TmpVertices[face.Corner[2].Vertex].Current;
					o = (p0 + p1 + p2) / 3.f + ((p1 - p0) ^ (p2 - p0)).normed() * _RayOffset;
					centreKnown = true;
				}
				if (firstFaceMet(o, _RayDirections[k], f, -1, &edgeFaces, &changed, va, vb, &p, along) < 0)
					return true;
			}
		}
	}
	return false;
}

// ***************************************************************************
void CMRMBuilder::updateInnerFacesAfterCollapse(sint vertex)
{
	const std::vector<sint> &changed = TmpVertices[vertex].SharedFaces;
	// the faces deleted leave, the faces changed are made again
	std::vector<sint> gone;
	for (std::map<sint, std::vector<sint> >::const_iterator it = _InnerFaces.begin(); it != _InnerFaces.end(); ++it)
		if (TmpFaces[it->first].Deleted)
			gone.push_back(it->first);
	for (uint i = 0; i < gone.size(); ++i)
		_InnerFaces.erase(gone[i]);
	for (uint i = 0; i < changed.size(); ++i)
		updateInnerFace(changed[i]);
	// the rays of the others that met a face deleted or changed
	for (std::map<sint, std::vector<sint> >::iterator it = _InnerFaces.begin(); it != _InnerFaces.end(); ++it)
	{
		if (holds(changed, it->first))
			continue;
		const CMRMFaceBuild &face = TmpFaces[it->first];
		const CVector &p0 = TmpVertices[face.Corner[0].Vertex].Current, &p1 = TmpVertices[face.Corner[1].Vertex].Current,
		              &p2 = TmpVertices[face.Corner[2].Vertex].Current;
		const CVector o = (p0 + p1 + p2) / 3.f + ((p1 - p0) ^ (p2 - p0)).normed() * _RayOffset;
		for (uint k = 0; k < it->second.size(); ++k)
		{
			const sint met = it->second[k];
			if (met >= 0 && (TmpFaces[met].Deleted || holds(changed, met)))
				it->second[k] = firstFaceMet(o, _RayDirections[k], it->first, -1);
		}
	}
}

// ***************************************************************************
void CMRMBuilder::pushEdgeUp(const CMRMEdge &edge, float interValue)
{
	// a collapse that takes an inner vertex away comes before the others pushed up: where every collapse left is refused,
	// the inside goes before the outside opens past it
	const sint tier = TmpVertices[interValue < 0.5f ? edge.v1 : edge.v0].Inner ? 1 : 2;
	// every entry of the edge, in the faces of its two vertices (a face may hold the edge twice if two of its corners
	// are on one vertex)
	for (uint side = 0; side < 2; ++side)
	{
		CMRMVertex &vertex = TmpVertices[side ? edge.v1 : edge.v0];
		for (uint i = 0; i < vertex.SharedFaces.size(); ++i)
		{
			CMRMFaceBuild &face = TmpFaces[vertex.SharedFaces[i]];
			for (sint k = 0; k < 3; ++k)
			{
				bool &valid = k == 0 ? face.ValidIt0 : (k == 1 ? face.ValidIt1 : face.ValidIt2);
				ItEdgeMap &it = k == 0 ? face.It0 : (k == 1 ? face.It1 : face.It2);
				if (!valid || !(face.getEdge(k) == edge) || it->first.first != 0)
					continue;
				const float cost = it->first.second;
				EdgeCollapses.erase(it);
				it = EdgeCollapses.insert(TEdgeMap::value_type(TEdgeCost(tier, cost), CMRMEdgeFace(face.getEdge(k), &face)));
			}
		}
	}
}

// ***************************************************************************
TEdgeCost CMRMBuilder::computeEdgeCost(const CMRMEdge &edge)
{
	sint v1 = edge.v0;
	sint v2 = edge.v1;
	// more expensive is the edge, later it will collapse.

	// **** standard cost: the quadric error of the vertex the collapse makes, at the place the collapse puts it (the
	// squared distances to the planes that hold the borders, seams and creases of the mesh the build began with in
	// place), a small part of the squared length of the edge, which orders by size the collapses that move nothing away,
	// and the squared bound of the distance of the original vertices of the two to the faces the collapse leaves around
	// the vertex it keeps, times the area they stand for (NL3D_MRM_BOUND_WEIGHT). A collapse that leaves a corner of the
	// vertex that goes with a UV of its own moves the texels of the corner by the length of the edge: its bound is at
	// least that length.
	double area;
	const float interValue = edgeInterValue(edge);
	double bound = edgeBound(edge, interValue);
	if (edgeDragsUv(edge, interValue))
	{
		const CVector &a = TmpVertices[v1].Current, &b = TmpVertices[v2].Current;
		const double d[3] = { (double)b.x - a.x, (double)b.y - a.y, (double)b.z - a.z };
		bound = max(bound, sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]));
	}
	const double quadricError = edgeError(edge, interValue, &area);
	float cost = (float)(quadricError + NL3D_MRM_BOUND_WEIGHT * area * bound * bound);
	sint tier = 0;

	// **** Interface Sewing cost
	if(_HasMeshInterfaces)
	{
		// if the 2 vertices come from a Sewing Interface mesh (must be a real interface id)
		sint	meshSewingId= TmpVertices[v1].InterfaceLink.InterfaceId;
		if( meshSewingId>=0 && TmpVertices[v2].InterfaceLink.InterfaceId>=0 )
		{
			// if the 2 vertices come from the same Sewing Interface mesh
			if( meshSewingId == TmpVertices[v2].InterfaceLink.InterfaceId )
			{
				// Then the edge is one of the sewing interface mesh. must do special things for it
				CMRMSewingMesh	&sewingMesh= _SewingMeshes[meshSewingId];
				uint	dummy;

				// get the sewing edge id
				CMRMEdge	sewingEdge;
				sewingEdge.v0= TmpVertices[v1].InterfaceLink.InterfaceVertexId;
				sewingEdge.v1= TmpVertices[v2].InterfaceLink.InterfaceVertexId;
				// if the current sewing lod want to collapse this edge
				sint collapseId= sewingMesh.mustCollapseEdge(_CurrentLodComputed, sewingEdge, dummy);
				if(collapseId>=0)
				{
					// Then set a negative priority (ie will collapse as soon as possible). from -N to -1.
					// NB: sort them according to collapseId
					cost= (float)(-sewingMesh.getNumCollapseEdge(_CurrentLodComputed) + collapseId);
				}
				else
				{
					// This edge must not collapse at this Lod, set an infinite priority (hope will never collapse).
					cost= FLT_MAX;
					tier = 3;
				}
			}
			else
			{
				/* The edge is between 2 interfaces but not the same. If we collide it we'll have holes!
					This problem arise if space beetween interfaces is small. eg: if we setup an interface beetween
					hair and head, and another one beetween head and torso, then we'll have this problem in the
					back of the neck.
					The solution is to make a big big cost to hope we'll never collide them (else Holes...)!!
					Don't use FLT_MAX to still have a correct order if we don't have choice...
				*/
				cost*= 10000;
			}
		}
	}

	return TEdgeCost(tier, cost);
}

// ***************************************************************************
// ***************************************************************************
// Collapse Methods.
// ***************************************************************************
// ***************************************************************************


// ***************************************************************************
bool	CMRMBuilder::faceShareWedges(CMRMFaceBuild *face, sint attribId, sint numVertex1, sint numVertex2)
{
	sint	numWedge1= face->getAssociatedWedge(attribId, numVertex1);
	sint	numWedge2= face->getAssociatedWedge(attribId, numVertex2);
	if(numWedge1<0) return false;
	if(numWedge2<0) return false;

	CMRMAttribute	&w1= TmpAttributes[attribId][numWedge1];
	CMRMAttribute	&w2= TmpAttributes[attribId][numWedge2];
	return w1.Shared && w2.Shared && w1.NbSharedFaces>0 && w2.NbSharedFaces>0;
}


// ***************************************************************************
void	CMRMBuilder::insertFaceIntoEdgeList(CMRMFaceBuild &f)
{
	TEdgeCost len;
	if(f.ValidIt0)
	{
		len= computeEdgeCost(f.getEdge(0));
		f. It0= EdgeCollapses.insert( TEdgeMap::value_type( len, CMRMEdgeFace(f.getEdge(0),&f) ) );
	}
	if(f.ValidIt1)
	{
		len= computeEdgeCost(f.getEdge(1));
		f. It1= EdgeCollapses.insert( TEdgeMap::value_type( len, CMRMEdgeFace(f.getEdge(1),&f) ) );
	}
	if(f.ValidIt2)
	{
		len= computeEdgeCost(f.getEdge(2));
		f. It2= EdgeCollapses.insert( TEdgeMap::value_type( len, CMRMEdgeFace(f.getEdge(2),&f) ) );
	}
}
// ***************************************************************************
void	CMRMBuilder::removeFaceFromEdgeList(CMRMFaceBuild &f)
{
	if(f.ValidIt0)
		EdgeCollapses.erase(f.It0);
	if(f.ValidIt1)
		EdgeCollapses.erase(f.It1);
	if(f.ValidIt2)
		EdgeCollapses.erase(f.It2);
}



// ***************************************************************************
struct		CTmpVertexWeight
{
	uint32		MatrixId;
	float		Weight;
	// For find().
	bool	operator==(const CTmpVertexWeight &o) const
	{
		return MatrixId==o.MatrixId;
	}
	// For sort().
	bool	operator<(const CTmpVertexWeight &o) const
	{
		return Weight>o.Weight;
	}

};


// ***************************************************************************
CMesh::CSkinWeight	CMRMBuilder::collapseSkinWeight(const CMesh::CSkinWeight &sw1, const CMesh::CSkinWeight &sw2, float interValue) const
{
	// If fast interpolation.
	if(interValue==0)
		return sw1;
	if(interValue==1)
		return sw2;

	// else, must blend a skinWeight: must identify matrix which exist in the 2 sws, and add new ones.
	uint	nbMats1=0;
	uint	nbMats2=0;
	static vector<CTmpVertexWeight>		sws;
	sws.reserve(NL3D_MESH_SKINNING_MAX_MATRIX * 2);
	sws.clear();

	// For all weights of sw1.
	uint i;
	for(i=0; i<NL3D_MESH_SKINNING_MAX_MATRIX; i++)
	{
		CTmpVertexWeight	vw;
		vw.MatrixId= sw1.MatrixId[i];
		vw.Weight = CMRMArithmetic::mul(sw1.Weights[i], CMRMArithmetic::sub(1.f, interValue));
		// if this weight is not null.
		if(vw.Weight>0)
		{
			// add it to the list.
			sws.push_back(vw);
		}
		// For skinning reduction.
		if(sw1.Weights[i]>0)
			nbMats1++;
	}


	// For all weights of sw1.
	for(i=0; i<NL3D_MESH_SKINNING_MAX_MATRIX; i++)
	{
		CTmpVertexWeight	vw;
		vw.MatrixId= sw2.MatrixId[i];
		vw.Weight= sw2.Weights[i]*(interValue);
		// if this weight is not null.
		if(vw.Weight>0)
		{
			// add it or add influence to the matrix.
			vector<CTmpVertexWeight>::iterator		it= find(sws.begin(), sws.end(), vw);
			if(it== sws.end())
				sws.push_back(vw);
			else
				it->Weight+= vw.Weight;
		}
		// For skinning reduction.
		if(sw2.Weights[i]>0)
			nbMats2++;
	}


	// Then keep just the best.
	// sort by Weight decreasing order.
	sort(sws.begin(), sws.end());

	// clamp the result to the wanted max matrix.
	uint	nbMatsOut = 0;
	switch(_SkinReduction)
	{
	case CMRMParameters::SkinReductionMin:
		nbMatsOut= min(nbMats1, nbMats2);
		break;
	case CMRMParameters::SkinReductionMax:
		nbMatsOut= max(nbMats1, nbMats2);
		break;
	case CMRMParameters::SkinReductionBest:
		nbMatsOut= min( (uint)sws.size(), (uint)NL3D_MESH_SKINNING_MAX_MATRIX );
		break;
	default:
		nlstop;
	};
	// For security.
	nbMatsOut= min(nbMatsOut, (uint)sws.size());
	nlassert(nbMatsOut<=NL3D_MESH_SKINNING_MAX_MATRIX);


	// Then output the result to the skinWeight, normalizing.
	float	sumWeight=0;
	for(i= 0; i<nbMatsOut; i++)
	{
		sumWeight = CMRMArithmetic::add(sumWeight, sws[i].Weight);
	}

	CMesh::CSkinWeight	ret;
	// Fill only needed matrix (other are rested in CMesh::CSkinWeight ctor).
	for(i= 0; i<nbMatsOut; i++)
	{
		ret.MatrixId[i]= sws[i].MatrixId;
		ret.Weights[i]= sws[i].Weight / sumWeight;
	}

	return ret;
}

// ***************************************************************************
sint CMRMBuilder::collapseEdge(const CMRMEdge &edge, float InterValue)
{
	sint i, j;
	sint	edgeV1=edge.v0;
	sint	edgeV2=edge.v1;


	// 0. collapse the vertices.
	//==========================

	// edge.Vertex1 kept, but morphed.
	// edge.Vertex2 deleted, and must know on which vertex it collapse.
	CMRMVertex	&Vertex1=TmpVertices[edgeV1], &Vertex2=TmpVertices[edgeV2];

	// InterValue: where the collapse puts the vertex it keeps, along the edge (see edgeInterValue).

	// Collapse the Vertex.
	//========================
	// (each float operation rounded alike in every build, see CMRMArithmetic: InterValue is anywhere in [0, 1])
	Vertex1.Current = interpolate(Vertex1.Current, Vertex2.Current, InterValue);
	for (i = 0; i < (sint)Vertex1.BSCurrent.size(); ++i)
		Vertex1.BSCurrent[i] = interpolate(Vertex1.BSCurrent[i], Vertex2.BSCurrent[i], InterValue);
	Vertex2.CollapsedTo= edgeV1;
	// The vertex kept carries the error of both, and the original vertices of both
	Vertex1.Quadric.add(Vertex2.Quadric);
	Vertex1.Samples.insert(Vertex1.Samples.end(), Vertex2.Samples.begin(), Vertex2.Samples.end());
	if(_Skinned)
		Vertex1.CurrentSW= collapseSkinWeight(Vertex1.CurrentSW, Vertex2.CurrentSW, InterValue);
	if( _HasMeshInterfaces )
		Vertex1.InterfaceLink= InterValue<0.5f? Vertex1.InterfaceLink : Vertex2.InterfaceLink;
	Vertex1.Inner = InterValue < 0.5f ? Vertex1.Inner : Vertex2.Inner;

	// No list holds a deleted face: the collapse that deletes a face takes it out of the lists of its three vertices
	// (below).
	for (i = 0; i < (sint)Vertex1.SharedFaces.size(); i++)
		nlassert(!TmpFaces[Vertex1.SharedFaces[i]].Deleted);
	for (i = 0; i < (sint)Vertex2.SharedFaces.size(); i++)
		nlassert(!TmpFaces[Vertex2.SharedFaces[i]].Deleted);

	// Build Neighbor faces.
	vector<sint>	neighboorFaces;
	for(i=0;i<(sint)Vertex1.SharedFaces.size();i++)
	{
		sint	numFace= Vertex1.SharedFaces[i];
		if(!findElement(neighboorFaces, numFace))
			neighboorFaces.push_back(numFace);
	}
	for(i=0;i<(sint)Vertex2.SharedFaces.size();i++)
	{
		sint	numFace= Vertex2.SharedFaces[i];
		if(!findElement(neighboorFaces, numFace))
			neighboorFaces.push_back(numFace);
	}

	// Build faces which will be destroyed (may 1 or 2, maybe more for non conventionnal meshes).
	vector<sint>	deletedFaces;
	for(i=0;i<(sint)Vertex1.SharedFaces.size();i++)
	{
		sint	numFace= Vertex1.SharedFaces[i];
		nlassert(!TmpFaces[numFace].Deleted);
		if(TmpFaces[numFace].hasVertex(edgeV2))
			deletedFaces.push_back(numFace);
	}


	// 1. Collapse the wedges.
	//========================

	// For ALL Attributes.
	for(sint attId=0;attId<NumAttributes;attId++)
	{
		// a/ Stock the wedge interpolation in each destroyed face.
		//------------------------------------------------------
		for(i=0;i<(sint)deletedFaces.size();i++)
		{
			CMRMFaceBuild		&face= TmpFaces[deletedFaces[i]];

			CVectorH	&w0= TmpAttributes[attId][ face.getAssociatedWedge(attId, edgeV1) ].Current;
			CVectorH	&w1= TmpAttributes[attId][ face.getAssociatedWedge(attId, edgeV2) ].Current;

			face.InterpolatedAttribute = interpolate(w0, w1, InterValue);

			for (j = 0; j < (sint)face.BSInterpolated.size(); ++j)
			{
				CVectorH &w0 = TmpAttributes[attId][face.getAssociatedWedge(attId, edgeV1)].BSCurrent[j];
				CVectorH &w1 = TmpAttributes[attId][face.getAssociatedWedge(attId, edgeV2)].BSCurrent[j];
				face.BSInterpolated[j] = interpolate(w0, w1, InterValue);
			}
		}


		// b/ Build wedge list to be modify.
		//----------------------------------
		vector<sint>	wedges;

		for(i=0;i<(sint)neighboorFaces.size();i++)
		{
			CMRMFaceBuild	&face= TmpFaces[neighboorFaces[i]];
			sint	numWedge;

			numWedge= face.getAssociatedWedge(attId, edgeV1);
			if(numWedge>=0 && !findElement(wedges, numWedge))
				wedges.push_back(numWedge);

			numWedge= face.getAssociatedWedge(attId, edgeV2);
			if(numWedge>=0 && !findElement(wedges, numWedge))
				wedges.push_back(numWedge);
		}


		// c/ Count numFaces which point on those wedges. (- deleted faces).
		//------------------------------------------------------------------

		for(i=0;i<(sint)wedges.size();i++)
		{
			sint			numWedge= wedges[i];
			CMRMAttribute	&wedge= TmpAttributes[attId][numWedge];

			wedge.NbSharedFaces=0;
			wedge.Shared=false;

			// Count total ref count.
			for(j=0;j<(sint)neighboorFaces.size();j++)
			{
				if(TmpFaces[neighboorFaces[j]].hasWedge(attId, numWedge))
					wedge.NbSharedFaces++;
			}

			// Minus deleted faces.
			for(j=0;j<(sint)deletedFaces.size();j++)
			{
				if(TmpFaces[deletedFaces[j]].hasWedge(attId, numWedge))
				{
					wedge.NbSharedFaces--;
					wedge.Shared=true;
					wedge.InterpolatedFace=deletedFaces[j];
				}
			}
		}


		// d/ Collapse wedge following 3 possibles cases.
		//-----------------------------------------------


		for(i=0;i<(sint)wedges.size();i++)
		{
			sint			numWedge= wedges[i];
			CMRMAttribute	&wedge= TmpAttributes[attId][numWedge];

			// if wedge not shared...
			if(!wedge.Shared)
			{
				// We've got an "exterior wedge" which lost no corner => do not merge it nor delete it.
				// Leave it as the same value (extrapolate it may not be a good solution).
			}
			else
			{
				// if wedge dissapears, notify.
				if(wedge.NbSharedFaces==0)
				{
					wedge.CollapsedTo=-2;
					// Do not change his value. (as specified in Hope article).
				}
				else
				{
					CMRMFaceBuild	&face= TmpFaces[wedge.InterpolatedFace];

					// Must interpolate it.
					wedge.Current= face.InterpolatedAttribute;
					wedge.BSCurrent = face.BSInterpolated;

					// Must merge the wedge of the second vertex on first
					// ONLY IF 2 interpolated wedges are shared and NbSharedFaces!=0.
					if(	numWedge==face.getAssociatedWedge(attId, edgeV2) &&
						faceShareWedges(&face, attId, edgeV1, edgeV2) )
					{
						wedge.CollapsedTo= face.getAssociatedWedge(attId, edgeV1);
					}
				}
			}
		}

	}

	// 3. collapse faces.
	//===================

	// delete face shared by edge.
	for(i=0;i<(sint)deletedFaces.size();i++)
	{
		sint	numFace= deletedFaces[i];
		TmpFaces[numFace].Deleted=true;

		// release edges from list.
		removeFaceFromEdgeList(TmpFaces[numFace]);
		// invalid all it!!
		TmpFaces[numFace].invalidAllIts(EdgeCollapses);


		// delete from vertex1 and 2 the deleted faces.
		deleteElement( Vertex1.SharedFaces, numFace);
		deleteElement( Vertex2.SharedFaces, numFace);
		// and from the third vertex of the face: a list holds the faces its vertex has, which the predicates of the
		// vertex and of its edges (vertexClosed, edgeContinue) read
		for (uint c = 0; c < 3; ++c)
		{
			const sint v = TmpFaces[numFace].Corner[c].Vertex;
			if (v != edgeV1 && v != edgeV2)
				deleteElement(TmpVertices[v].SharedFaces, numFace);
		}
	}


	// must ref correctly the faces.
	for(i=0;i<(sint)neighboorFaces.size();i++)
	{
		CMRMFaceBuild		&face=TmpFaces[neighboorFaces[i]];

		// good vertices
		if(face.Corner[0].Vertex ==edgeV2)	face.Corner[0].Vertex=edgeV1;
		if(face.Corner[1].Vertex ==edgeV2)	face.Corner[1].Vertex=edgeV1;
		if(face.Corner[2].Vertex ==edgeV2)	face.Corner[2].Vertex=edgeV1;
		// nb: doesn't matter if deletedFaces are modified...

		// good wedges
		for(sint attId=0;attId<NumAttributes;attId++)
		{
			sint	newWedge;
			newWedge= TmpAttributes[attId][ face.Corner[0].Attributes[attId] ].CollapsedTo;
			if(newWedge>=0)	face.Corner[0].Attributes[attId]= newWedge;
			newWedge= TmpAttributes[attId][ face.Corner[1].Attributes[attId] ].CollapsedTo;
			if(newWedge>=0)	face.Corner[1].Attributes[attId]= newWedge;
			newWedge= TmpAttributes[attId][ face.Corner[2].Attributes[attId] ].CollapsedTo;
			if(newWedge>=0)	face.Corner[2].Attributes[attId]= newWedge;
		}

		// good edges.
		/* Those ones are updated in collapseEdges(): they are removed from the edgeCollapseList,
			then they are re-inserted with good Vertex indices.
		*/
	}


	// The vertex1 has now the shared env of vertex2.
	Vertex1.SharedFaces.insert(Vertex1.SharedFaces.end(), Vertex2.SharedFaces.begin(),
		Vertex2.SharedFaces.end());


	return (sint)deletedFaces.size();
}


// ***************************************************************************
sint	CMRMBuilder::followVertex(sint i)
{
	CMRMVertex	&vert=TmpVertices[i];
	if(vert.CollapsedTo>=0)
		return followVertex(vert.CollapsedTo);
	else
		return i;
}
// ***************************************************************************
sint	CMRMBuilder::followWedge(sint attribId, sint i)
{
	CMRMAttribute	&wedge= TmpAttributes[attribId][i];
	if(wedge.CollapsedTo>=0)
		return followWedge(attribId, wedge.CollapsedTo);
	else
		return i;
}


// ***************************************************************************
// ***************************************************************************
// Mesh Level method.
// ***************************************************************************
// ***************************************************************************


// ***************************************************************************
CMRMBuilder::CMRMBuilder()
{
	NumAttributes= 0;
	_Skinned= false;
	_HasMeshInterfaces= false;
	for (uint attId = 0; attId < NL3D_MRM_MAX_ATTRIB; ++attId)
		_AttributeKinds[attId] = AttributeUv;
}

// ***************************************************************************
void	CMRMBuilder::init(const CMRMMesh &baseMesh)
{
	sint	i, attId;


	// First clear ALL.
	TmpVertices.clear();
	for(attId=0;attId<NL3D_MRM_MAX_ATTRIB;attId++)
	{
		TmpAttributes[attId].clear();
	}
	TmpFaces.clear();
	EdgeCollapses.clear();


	// resize.
	NumAttributes= baseMesh.NumAttributes;
	TmpVertices.resize(baseMesh.Vertices.size());
	for(attId=0;attId<NumAttributes;attId++)
	{
		TmpAttributes[attId].resize(baseMesh.Attributes[attId].size());
	}
	TmpFaces.resize(baseMesh.Faces.size());


	// Then copy.
	for(i=0;i<(sint)baseMesh.Vertices.size();i++)
	{
		TmpVertices[i].Current= TmpVertices[i].Original= baseMesh.Vertices[i];
		TmpVertices[i].BSCurrent.resize(baseMesh.BlendShapes.size());
		for(uint32 j = 0; j <baseMesh.BlendShapes.size() ;++j)
			TmpVertices[i].BSCurrent[j]= baseMesh.BlendShapes[j].Vertices[i];
		if(_Skinned)
			TmpVertices[i].CurrentSW= TmpVertices[i].OriginalSW= baseMesh.SkinWeights[i];
		if(_HasMeshInterfaces)
			TmpVertices[i].InterfaceLink= baseMesh.InterfaceLinks[i];
	}
	for(attId=0;attId<NumAttributes;attId++)
	{
		for(i=0;i<(sint)baseMesh.Attributes[attId].size();i++)
		{
			TmpAttributes[attId][i].Current= TmpAttributes[attId][i].Original=
			baseMesh.Attributes[attId][i];
			TmpAttributes[attId][i].BSCurrent.resize(baseMesh.BlendShapes.size());
			for(uint32 j = 0; j <baseMesh.BlendShapes.size() ;++j)
				TmpAttributes[attId][i].BSCurrent[j]= baseMesh.BlendShapes[j].Attributes[attId][i];
		}
	}
	for(i=0;i<(sint)baseMesh.Faces.size();i++)
	{
		TmpFaces[i]= baseMesh.Faces[i];
		TmpFaces[i].BSInterpolated.resize(baseMesh.BlendShapes.size());
	}


	// Create vertices sharedFaces.
	for(i=0;i<(sint)TmpFaces.size();i++)
	{
		CMRMFaceBuild		&face= TmpFaces[i];

		TmpVertices[face.Corner[0].Vertex].SharedFaces.push_back(i);
		TmpVertices[face.Corner[1].Vertex].SharedFaces.push_back(i);
		TmpVertices[face.Corner[2].Vertex].SharedFaces.push_back(i);
	}

	// The original vertices each vertex stands for: those of the level before, carried in its coarser mesh, else itself.
	if (baseMesh.Samples.size() == baseMesh.Vertices.size())
	{
		for (i = 0; i < (sint)baseMesh.Vertices.size(); i++)
			TmpVertices[i].Samples = baseMesh.Samples[i];
	}
	else
	{
		for (i = 0; i < (sint)baseMesh.Vertices.size(); i++)
			TmpVertices[i].Samples.assign(1, TmpVertices[i].Current);
	}
	// The quadric errors: those of the level before, carried in its coarser mesh, else made from the faces of this
	// mesh, the one the build begins with.
	if (baseMesh.Quadrics.size() == baseMesh.Vertices.size())
	{
		for (i = 0; i < (sint)baseMesh.Vertices.size(); i++)
			TmpVertices[i].Quadric = baseMesh.Quadrics[i];
	}
	else
	{
		initQuadrics();
	}

	// The inner vertices: those of the level before, carried in its coarser mesh, else told from the faces of this mesh,
	// the one the build begins with; the rays, and the faces of three inner vertices with what their rays meet
	if (_RayDirections.empty())
	{
		for (uint k = 0; k < NL3D_MRM_RAY_COUNT; ++k)
		{
			const float z = 1.f - 2.f * ((float)k + 0.5f) / (float)NL3D_MRM_RAY_COUNT;
			const float r = sqrtf(std::max(0.f, 1.f - z * z)), phi = 2.39996323f * (float)k;
			_RayDirections.push_back(CVector(r * cosf(phi), r * sinf(phi), z));
		}
	}
	{
		CAABBox box;
		for (i = 0; i < (sint)TmpVertices.size(); i++)
		{
			if (i == 0)
				box.setCenter(TmpVertices[i].Current);
			else
				box.extend(TmpVertices[i].Current);
		}
		_RayOffset = 2.e-4f * box.getHalfSize().norm();
	}
	if (baseMesh.Inner.size() == baseMesh.Vertices.size())
	{
		for (i = 0; i < (sint)baseMesh.Vertices.size(); i++)
			TmpVertices[i].Inner = baseMesh.Inner[i] != 0;
	}
	else
	{
		initInnerVertices();
	}
	_InnerFaces.clear();
	for (i = 0; i < (sint)TmpFaces.size(); i++)
		updateInnerFace(i);

	// Compute EdgeCost.
	for(i=0;i<(sint)TmpFaces.size();i++)
	{
		CMRMFaceBuild		&f= TmpFaces[i];
		// At start, valid all edges.
		f. ValidIt0= true;
		f. ValidIt1= true;
		f. ValidIt2= true;
		insertFaceIntoEdgeList(f);
	}
}
// ***************************************************************************
// The sum of the differences of the weights of each matrix of two skin weights (0 to 2)
static float skinWeightDistance(const CMesh::CSkinWeight &sw1, const CMesh::CSkinWeight &sw2)
{
	float distance = 0.f;
	for (uint i = 0; i < NL3D_MESH_SKINNING_MAX_MATRIX; ++i)
	{
		if (sw1.Weights[i] <= 0.f)
			continue;
		float other = 0.f;
		for (uint j = 0; j < NL3D_MESH_SKINNING_MAX_MATRIX; ++j)
		{
			if (sw2.Weights[j] > 0.f && sw2.MatrixId[j] == sw1.MatrixId[i])
				other = sw2.Weights[j];
		}
		distance += fabs(sw1.Weights[i] - other);
	}
	for (uint j = 0; j < NL3D_MESH_SKINNING_MAX_MATRIX; ++j)
	{
		if (sw2.Weights[j] <= 0.f)
			continue;
		bool found = false;
		for (uint i = 0; i < NL3D_MESH_SKINNING_MAX_MATRIX; ++i)
		{
			if (sw1.Weights[i] > 0.f && sw1.MatrixId[i] == sw2.MatrixId[j])
				found = true;
		}
		if (!found)
			distance += sw2.Weights[j];
	}
	return distance;
}

// ***************************************************************************
void	CMRMBuilder::collapseEdges(sint nWantedFaces)
{
	ItEdgeMap		EdgeIt;

	sint	nCurrentFaces=(sint)TmpFaces.size();
	sint	bug0=0,bug2=0,bug3=0;

	while(nCurrentFaces>nWantedFaces)
	{
		bug0++;
		EdgeIt= EdgeCollapses.begin();

		if(EdgeIt== EdgeCollapses.end())
			break;

		// 0. Look if edge already deleted
		//================================
		CMRMEdge	edge=(*EdgeIt).second;

		// Is it valid?? (ie his vertices exist yet??).
		if(TmpVertices[ edge.v0 ].CollapsedTo>=0
			|| TmpVertices[ edge.v1 ].CollapsedTo>=0)
		{
			// \todo yoyo: TODO_BUG: potential bug here...
			CMRMFaceBuild		&f= *(EdgeIt->second.Face);
			nlassert(f.validEdgeIt(EdgeIt->second));
			f.invalidEdgeIt(EdgeIt->second, EdgeCollapses);
			EdgeCollapses.erase(EdgeIt);
			bug2++;
			continue;
		}
		// \todo yoyo: TODO_BUG: potential bug here...
		// If a mesh is "open" it will crash if a "hole collapse"...
		if(edge.v0==edge.v1)
		{
			CMRMFaceBuild		&f= *(EdgeIt->second.Face);
			nlassert(f.validEdgeIt(EdgeIt->second));
			f.invalidEdgeIt(EdgeIt->second, EdgeCollapses);
			EdgeCollapses.erase(EdgeIt);
			bug3++;
			continue;
		}

		// 1. else, the place of the vertex the collapse keeps, and the guards of the collapse: a collapse of the level
		// (not one a mesh interface orders) that turns a face over or breaks the link condition waits behind the others
		// (pushEdgeUp), until a collapse around changes it and its cost is made again
		//===========================
		const TEdgeCost key = EdgeIt->first;
		const float interValue = edgeInterValue(edge);
		CLevelStats *stats = _CurrentLodComputed >= 1 && _CurrentLodComputed <= _LevelStats.size() ? &_LevelStats[_CurrentLodComputed - 1] : NULL;
		if (key.first == 0 && key.second >= 0.f)
		{
			const uint guards = edgeGuards(edge, interValue);
			if (guards)
			{
				if (stats)
				{
					if (guards & GuardFlip)
						++stats->Flips;
					if (guards & GuardUvFold)
						++stats->UvFolds;
					if (guards & GuardLink)
						++stats->Links;
					if (guards & GuardCross)
						++stats->Crossings;
					if (guards & GuardExpose)
						++stats->Exposures;
				}
				pushEdgeUp(edge, interValue);
				nlassert(EdgeCollapses.begin()->first.first != 0 || EdgeCollapses.begin()->first.second != key.second
				    || !(EdgeCollapses.begin()->second == edge));
				continue;
			}
		}

		// OK, collapse it!!
		if (stats)
		{
			double area;
			const double error = edgeError(edge, interValue, &area);
			++stats->Collapses;
			if (key.first == 1 || key.first == 2)
				++stats->Forced;
			if (key.first == 0 && key.second < 0.f)
				++stats->Sewing;
			else
			{
				if (error >= stats->MaxError)
				{
					stats->MaxError = error;
					stats->MaxErrorArea = area;
				}
				stats->LastError = error;
				stats->LastErrorArea = area;
			}
			if (_Skinned && skinWeightDistance(TmpVertices[edge.v0].CurrentSW, TmpVertices[edge.v1].CurrentSW) >= 1.f)
				++stats->SkinCrossings;
			if (edgeDragsUv(edge, interValue))
				++stats->UvDrags;
		}
		sint	vertexCollapsed= edge.v0;
		nCurrentFaces -= collapseEdge(edge, interValue);
		if (!_InnerFaces.empty())
			updateInnerFacesAfterCollapse(vertexCollapsed);

		// 2. Must reorder all his neighborhood.
		//======================================
		CMRMVertex	&vert=TmpVertices[vertexCollapsed];
		sint	i;
		// we delete from list modified edges, and we re-add them with their new value.
		for(i=0;i<(sint)vert.SharedFaces.size();i++)
		{
			CMRMFaceBuild		&f= TmpFaces[vert.SharedFaces[i]];
			removeFaceFromEdgeList(f);
			insertFaceIntoEdgeList(f);
		}

	}

	if (_CurrentLodComputed >= 1 && _CurrentLodComputed <= _LevelStats.size())
		_LevelStats[_CurrentLodComputed - 1].Faces = (uint32)nCurrentFaces;
}
// ***************************************************************************
void	CMRMBuilder::saveCoarserMesh(CMRMMesh &coarserMesh)
{
	sint	i,attId,index;
	// First clear ALL.
	coarserMesh.Vertices.clear();
	coarserMesh.SkinWeights.clear();
	coarserMesh.Quadrics.clear();
	coarserMesh.Samples.clear();
	coarserMesh.Inner.clear();
	coarserMesh.InterfaceLinks.clear();
	for(attId=0;attId<NL3D_MRM_MAX_ATTRIB;attId++)
	{
		coarserMesh.Attributes[attId].clear();
	}
	coarserMesh.Faces.clear();
	coarserMesh.NumAttributes= NumAttributes;

	// Vertices.
	//==========
	index=0;
	for(i=0;i<(sint)TmpVertices.size();i++)
	{
		CMRMVertex	&vert=TmpVertices[i];
		if(vert.CollapsedTo==-1)	// if exist yet.
		{
			vert.CoarserIndex=index;
			coarserMesh.Vertices.push_back(vert.Current);
			coarserMesh.Quadrics.push_back(vert.Quadric);
			coarserMesh.Samples.push_back(vert.Samples);
			coarserMesh.Inner.push_back(vert.Inner ? 1 : 0);
			if(_Skinned)
				coarserMesh.SkinWeights.push_back(vert.CurrentSW);
			if(_HasMeshInterfaces)
				coarserMesh.InterfaceLinks.push_back(vert.InterfaceLink);

			index++;
		}
		else
			vert.CoarserIndex=-1;	// indicate that this vertex no more exist and is to be geomorphed to another.
	}


	// Attributes.
	//============
	for(attId=0;attId<NumAttributes;attId++)
	{
		index=0;
		for(i=0;i<(sint)TmpAttributes[attId].size();i++)
		{
			CMRMAttribute	&wedge= TmpAttributes[attId][i];
			if(wedge.CollapsedTo==-1)	// if exist yet.
			{
				wedge.CoarserIndex=index;
				coarserMesh.Attributes[attId].push_back(wedge.Current);
				index++;
			}
			else if(wedge.CollapsedTo==-2)	// else if totaly destroyed.
			{
				// Insert this wedge in the coarser mesh.
				// NB: the coarser mesh faces do not use it anymore, but FinerMesh use it
				// for geomorph (LODMesh.CoarserFaces may point to it).
				// NB: look at buildFinalMRM(), it works fine for all cases.
				wedge.CoarserIndex=index;
				coarserMesh.Attributes[attId].push_back(wedge.Current);
				index++;
			}
			else
				wedge.CoarserIndex=-1;	// indicate that this wedge no more exist and is to be geomorphed to another.
		}
	}

	// Faces.
	//=======
	for(i=0;i<(sint)TmpFaces.size();i++)
	{
		CMRMFaceBuild	&face=TmpFaces[i];
		if(!face.Deleted)
		{
			CMRMFace	newFace;
			// Material.
			newFace.MaterialId= face.MaterialId;
			for(sint j=0;j<3;j++)
			{
				// Vertex.
				newFace.Corner[j].Vertex= TmpVertices[face.Corner[j].Vertex].CoarserIndex;
				nlassert(newFace.Corner[j].Vertex>=0);
				// Attributes.
				for(attId=0;attId<NumAttributes;attId++)
				{
					sint	oldidx= face.Corner[j].Attributes[attId];
					newFace.Corner[j].Attributes[attId]= TmpAttributes[attId][oldidx].CoarserIndex;
					nlassert(newFace.Corner[j].Attributes[attId]>=0);
				}

			}

			coarserMesh.Faces.push_back(newFace);
		}
	}

}


// ***************************************************************************
void	CMRMBuilder::makeLODMesh(CMRMMeshGeom &lodMesh)
{
	sint	i,j,attId,index,coidx;

	// for all faces of this mesh, find target in the coarser mesh.
	for(i=0;i<(sint)lodMesh.CoarserFaces.size();i++)
	{
		CMRMFace	&face= lodMesh.CoarserFaces[i];

		// For 3 corners.
		for(j=0;j<3;j++)
		{
			// Vertex.
			// The index is yet the index in the finer mesh.
			index= face.Corner[j].Vertex;
			// the index in the coarser mesh is vert.CoarserIndex.
			coidx= TmpVertices[index].CoarserIndex;
			// but if this vertex is collapsed, must find the good index (yet in the finer mesh)
			if(coidx==-1)
			{
				// find to which we must collapse.
				index= followVertex(index);
				// and so we have the coarser index. this one must be valid.
				coidx= TmpVertices[index].CoarserIndex;
				nlassert(coidx>=0);
			}
			// update corner of CoarserFace.
			face.Corner[j].Vertex= coidx;


			// Do exactly same thing for all attributes.
			for(attId=0;attId<NumAttributes;attId++)
			{
				index= face.Corner[j].Attributes[attId];
				coidx= TmpAttributes[attId][index].CoarserIndex;
				if(coidx==-1)
				{
					index= followWedge(attId, index);
					coidx= TmpAttributes[attId][index].CoarserIndex;
					nlassert(coidx>=0);
				}
				face.Corner[j].Attributes[attId]= coidx;
			}
		}
	}

}

// ***************************************************************************
// Transform source blend shapes to source blend shapes modified (just calculate new vertex/attr position)
/*void	CMRMBuilder::computeBsVerticesAttributes(vector<CMRMMesh> &srcBsMeshs, vector<CMRMMesh> &bsMeshsMod)
{
	sint	i, j, k, attId;

	bsMeshsMod.resize (srcBsMeshs.size());
	for (k = 0; k < (sint)srcBsMeshs.size(); ++k)
	{
		CMRMMesh &rBsMesh = srcBsMeshs[k];
		CMRMMesh &rBsMeshMod = bsMeshsMod[k];

		// Calculate modified vertices with the linear equation back tracking help
		rBsMeshMod.Vertices.resize (rBsMesh.Vertices.size());
		for (i = 0; i < (sint)rBsMesh.Vertices.size(); ++i)
		{
			CLinearEquation &LinEq = TmpVertices[i].CurrentLinEq;
			rBsMeshMod.Vertices[i] = CVector(0.0f, 0.0f, 0.0f);
			for (j = 0; j < (sint)LinEq.Elts.size(); ++j)
			{
				rBsMeshMod.Vertices[i] += LinEq.Elts[j].factor * rBsMesh.Vertices[LinEq.Elts[j].index];
			}
		}

		// All attributes
		rBsMeshMod.NumAttributes = NumAttributes;
		for (attId = 0; attId < NumAttributes; attId++)
		{
			rBsMeshMod.Attributes[attId].resize (rBsMesh.Attributes[attId].size());
			for (i = 0; i < (sint)rBsMesh.Attributes[attId].size(); ++i)
			{
				CLinearEquation &LinEq = TmpAttributes[attId][i].CurrentLinEq;
				rBsMeshMod.Attributes[attId][i] = CVectorH(0.0f, 0.0f, 0.0f, 0.0f);
				for (j = 0; j < (sint)LinEq.Elts.size(); ++j)
				{
					rBsMeshMod.Attributes[attId][i].x += LinEq.Elts[j].factor * rBsMesh.Attributes[attId][LinEq.Elts[j].index].x;
					rBsMeshMod.Attributes[attId][i].y += LinEq.Elts[j].factor * rBsMesh.Attributes[attId][LinEq.Elts[j].index].y;
					rBsMeshMod.Attributes[attId][i].z += LinEq.Elts[j].factor * rBsMesh.Attributes[attId][LinEq.Elts[j].index].z;
					rBsMeshMod.Attributes[attId][i].w += LinEq.Elts[j].factor * rBsMesh.Attributes[attId][LinEq.Elts[j].index].w;
				}
			}
		}
	}
}*/

// ***************************************************************************
// Transform source Blend Shape Meshes Modified into coarser blend shape mesh (compact vertices)
void	CMRMBuilder::makeCoarserBS (vector<CMRMBlendShape> &csBsMeshs)
{
	uint32 i, k;
	sint32 nSizeVert, nSizeAttr, attId;

	// Calculate size of vertices array
	nSizeVert = 0;
	for (i = 0; i < TmpVertices.size(); ++i)
		if(TmpVertices[i].CoarserIndex > nSizeVert)
			nSizeVert = TmpVertices[i].CoarserIndex;
	++nSizeVert;

	for (k = 0; k < csBsMeshs.size(); ++k)
	{
		CMRMBlendShape &rBsCoarserMesh = csBsMeshs[k];

		rBsCoarserMesh.Vertices.resize (nSizeVert);
		rBsCoarserMesh.NumAttributes = NumAttributes;

		// Vertices
		for(i = 0; i < TmpVertices.size(); ++i)
		{
			CMRMVertex &vert = TmpVertices[i];
			if (vert.CoarserIndex != -1)
			{
				rBsCoarserMesh.Vertices[vert.CoarserIndex] = vert.BSCurrent[k];
			}
		}

		for (attId = 0; attId < NumAttributes; attId++)
		{
			// Calculate size of attribute attId array
			nSizeAttr = 0;
			for(i = 0; i < TmpAttributes[attId].size(); i++)
				if (TmpAttributes[attId][i].CoarserIndex > nSizeAttr)
					nSizeAttr = TmpAttributes[attId][i].CoarserIndex;
			++nSizeAttr;

			rBsCoarserMesh.Attributes[attId].resize (nSizeAttr);

			for (i = 0; i < TmpAttributes[attId].size(); i++)
			{
				CMRMAttribute &wedge = TmpAttributes[attId][i];
				if (wedge.CoarserIndex != -1)
				{
					rBsCoarserMesh.Attributes[attId][wedge.CoarserIndex] = wedge.BSCurrent[k];
				}
			}
		}
	}
}

// ***************************************************************************
// The normals of a mesh made again from its faces where they turned from them: the normal of the faces around each
// normal wedge is the sum of the normals of the faces that use it, each the cross product of two of its edges (so
// weighted by its area), normalised; it replaces the wedge's normal where the two are further apart than
// NL3D_MRM_NORMAL_KEEP_COS, and remade tells the wedges it replaced. A wedge no face uses keeps its value.
static void remakeNormals(const std::vector<CMRMFace> &faces, const std::vector<CVector> &vertices, sint attId,
    std::vector<CVectorH> &normals, std::vector<bool> &remade)
{
	remade.assign(normals.size(), false);
	std::vector<double> sum(normals.size() * 3, 0.0);
	for (uint f = 0; f < faces.size(); ++f)
	{
		const CVector &p0 = vertices[faces[f].Corner[0].Vertex];
		const CVector &p1 = vertices[faces[f].Corner[1].Vertex];
		const CVector &p2 = vertices[faces[f].Corner[2].Vertex];
		const double e1[3] = { (double)p1.x - p0.x, (double)p1.y - p0.y, (double)p1.z - p0.z };
		const double e2[3] = { (double)p2.x - p0.x, (double)p2.y - p0.y, (double)p2.z - p0.z };
		const double n[3] = { e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0] };
		for (uint c = 0; c < 3; ++c)
		{
			const sint w = faces[f].Corner[c].Attributes[attId];
			sum[w * 3] += n[0];
			sum[w * 3 + 1] += n[1];
			sum[w * 3 + 2] += n[2];
		}
	}
	for (uint w = 0; w < normals.size(); ++w)
	{
		const double *s = &sum[w * 3];
		const double len = sqrt(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]);
		if (len <= 0.0)
			continue;
		const CVectorH &old = normals[w];
		const double oldLen = sqrt((double)old.x * old.x + (double)old.y * old.y + (double)old.z * old.z);
		const double c = oldLen > 0.0 ? (s[0] * old.x + s[1] * old.y + s[2] * old.z) / (len * oldLen) : -1.0;
		if (c < NL3D_MRM_NORMAL_KEEP_COS)
		{
			normals[w] = CVectorH((float)(s[0] / len), (float)(s[1] / len), (float)(s[2] / len), normals[w].w);
			remade[w] = true;
		}
	}
}

// ***************************************************************************
void	CMRMBuilder::makeFromMesh(const CMRMMesh &baseMesh, CMRMMeshGeom &lodMesh, CMRMMesh &coarserMesh, sint nWantedFaces)
{
	// Init Tmp values in MRM builder.
	init(baseMesh);

	// compute MRM too next tgt face.
	collapseEdges(nWantedFaces);

	// save the coarser mesh.
	saveCoarserMesh(coarserMesh);
	// Build coarser BlendShapes.
	coarserMesh.BlendShapes.resize(baseMesh.BlendShapes.size());
	makeCoarserBS(coarserMesh.BlendShapes);

	// The normals of the coarser mesh made again from its faces where they turned from them: the vertex a collapse keeps
	// carries the normal of its place in the finer mesh, which the faces of the coarser one may have left (a dark band
	// where a fold was collapsed). A blend shape keeps the move of its normal (its normal less the mesh's) on the wedges
	// the mesh remakes, and its normal on the others: a wedge the level keeps as it was keeps the values of its blend
	// shapes too (the final build takes a wedge of equal values of the mesh in two levels for one, blend shapes and all:
	// buildFinalMRM), and a blend shape that moves no normal moves none in any level.
	for (sint attId = 0; attId < NumAttributes; ++attId)
	{
		if (_AttributeKinds[attId] != AttributeNormal)
			continue;
		std::vector<CVectorH> &normals = coarserMesh.Attributes[attId];
		const std::vector<CVectorH> before = normals;
		std::vector<bool> remade;
		remakeNormals(coarserMesh.Faces, coarserMesh.Vertices, attId, normals, remade);
		for (uint k = 0; k < coarserMesh.BlendShapes.size(); ++k)
		{
			std::vector<CVectorH> &shape = coarserMesh.BlendShapes[k].Attributes[attId];
			for (uint w = 0; w < normals.size() && w < shape.size(); ++w)
			{
				if (!remade[w])
					continue;
				// the mesh's new normal plus the shape's move (each float operation rounded alike in every build)
				shape[w].x = CMRMArithmetic::add(normals[w].x, CMRMArithmetic::sub(shape[w].x, before[w].x));
				shape[w].y = CMRMArithmetic::add(normals[w].y, CMRMArithmetic::sub(shape[w].y, before[w].y));
				shape[w].z = CMRMArithmetic::add(normals[w].z, CMRMArithmetic::sub(shape[w].z, before[w].z));
			}
		}
	}

	// build the lodMesh (baseMesh, with vertex/Attributes collapse infos).
	lodMesh= baseMesh;
	makeLODMesh(lodMesh);

	// end for this level.
}



// ***************************************************************************
// ***************************************************************************
// Global MRM Level method.
// ***************************************************************************
// ***************************************************************************


// ***************************************************************************
void	CMRMBuilder::buildAllLods(const CMRMMesh &baseMesh, std::vector<CMRMMeshGeom> &lodMeshs,
								  uint nWantedLods, uint divisor)
{
	sint	nFaces= (sint)baseMesh.Faces.size();
	sint	nBaseFaces;
	sint	i;
	CMRMMesh srcMesh = baseMesh;

	// coarsest LOD will have those number of faces.
	nBaseFaces=nFaces/divisor;
	nBaseFaces=max(nBaseFaces,4);

	// must have at least 2 LOD to be really intersting. But the rest of the process work too with only one Lod!!
	nlassert(nWantedLods>=1);
	lodMeshs.resize(nWantedLods);
	_LevelStats.clear();
	_LevelStats.resize(nWantedLods);
	_LevelStats[nWantedLods - 1].Faces = (uint32)nFaces;

	// If only one lod asked, must init some Tmp Global values (like NumAttributes)
	if(nWantedLods==1)
	{
		_CurrentLodComputed= 0;
		init(baseMesh);
	}

	// must fill all LODs, from end to start. do not proces last lod since it will be the coarsest mesh.
	for(i=nWantedLods-1;i>0;i--)
	{
		sint	nbWantedFaces;

		// for sewing computing
		_CurrentLodComputed= i;

		// Linear.
		nbWantedFaces= nBaseFaces + (nFaces-nBaseFaces) * (i-1)/(nWantedLods-1);
		nbWantedFaces=max(nbWantedFaces,4);

		// Build this LOD.
		CMRMMesh	csMesh;
		// The mesh
		makeFromMesh(srcMesh, lodMeshs[i], csMesh, nbWantedFaces);

		// next mesh to process is csMesh.
		srcMesh = csMesh;
	}
	// the first lodMedsh gets the coarsest mesh.
	lodMeshs[0]= srcMesh;
}

// ***************************************************************************
// Write the blend shape values of a final wedge: 1 if the wedge was written before with other values, else 0
static uint writeShapeWedge(std::vector<CMRMMeshFinal::CWedge> &wedges, std::vector<bool> &written, sint index, const CMRMMeshFinal::CWedge &value,
    sint numAttributes)
{
	CMRMMeshFinal::CWedge &wedge = wedges[index];
	bool other = false;
	if (written[index])
	{
		other = wedge.Vertex != value.Vertex;
		for (sint attId = 0; attId < numAttributes && !other; ++attId)
			other = wedge.Attributes[attId] != value.Attributes[attId];
	}
	written[index] = true;
	wedge.Vertex = value.Vertex;
	for (sint attId = 0; attId < numAttributes; ++attId)
		wedge.Attributes[attId] = value.Attributes[attId];
	return other ? 1 : 0;
}

// ***************************************************************************
void	CMRMBuilder::buildFinalMRM(std::vector<CMRMMeshGeom> &lodMeshs, CMRMMeshFinal &finalMRM)
{
	sint	i,j;
	sint	lodId, attId;
	sint	nLods= (sint)lodMeshs.size();

	// Init.
	// ===============
	finalMRM.reset();
	finalMRM.NumAttributes= NumAttributes;
	finalMRM.Skinned= _Skinned;
	CMRMMeshFinal::CWedge::NumAttributesToCompare= NumAttributes;
	CMRMMeshFinal::CWedge::CompareSkinning= _Skinned;
	finalMRM.Lods.resize(nLods);


	// Build Wedges, and faces index.
	// ===============
	// for all lods.
	for(lodId=0; lodId<nLods; lodId++)
	{
		CMRMMeshGeom	&lodMesh= lodMeshs[lodId];
		CMRMMeshGeom	&lodMeshPrec= lodMeshs[lodId==0?0:lodId-1];
		// for all face corner.
		for(i=0; i<(sint)lodMesh.Faces.size();i++)
		{
			// The current face.
			CMRMFace	&face= lodMesh.Faces[i];
			// the current face, but which points to the prec LOD vertices/attributes.
			CMRMFace	&faceCoarser= lodMesh.CoarserFaces[i];
			// for 3 corners.
			for(j=0;j<3;j++)
			{
				CMRMCorner	&corner= face.Corner[j];
				CMRMCorner	&cornerCoarser= faceCoarser.Corner[j];
				// start and end wedge (geomorph), maybe same.
				CMRMMeshFinal::CWedge		wedgeStart;
				CMRMMeshFinal::CWedge		wedgeEnd;

				// fill wedgeStart with values from lodMesh.
				wedgeStart.Vertex= lodMesh.Vertices[corner.Vertex];
				if(_Skinned)
					wedgeStart.VertexSkin= lodMesh.SkinWeights[corner.Vertex];
				for(attId=0; attId<NumAttributes; attId++)
				{
					wedgeStart.Attributes[attId]= lodMesh.Attributes[attId][corner.Attributes[attId]];
				}

				// if geomorph possible (ie not lod 0).
				if(lodId>0)
				{
					// fill wedgeEnd with values from coarser lodMesh.
					wedgeEnd.Vertex= lodMeshPrec.Vertices[cornerCoarser.Vertex];
					if(_Skinned)
						wedgeEnd.VertexSkin= lodMeshPrec.SkinWeights[cornerCoarser.Vertex];
					for(attId=0; attId<NumAttributes; attId++)
					{
						wedgeEnd.Attributes[attId]= lodMeshPrec.Attributes[attId][cornerCoarser.Attributes[attId]];
					}
				}
				else
				{
					// no geomorph.
					wedgeEnd= wedgeStart;
				}

				// find/insert wedge, and get Ids. NB: if start/end same, same indices.
				sint	wedgeStartId= finalMRM.findInsertWedge(wedgeStart);
				sint	wedgeEndId= finalMRM.findInsertWedge(wedgeEnd);

				// store in TmpCorner.
				corner.WedgeStartId= wedgeStartId;
				corner.WedgeEndId= wedgeEndId;
			}
		}

		// Here, the number of wedge indicate the max number of wedge this LOD needs.
		finalMRM.Lods[lodId].NWedges= (sint)finalMRM.Wedges.size();
	}


	// Count NBWedges necessary for geomorph, and compute Dest geomorph wedges ids.
	// ===============
	// the number of geomorph required for one LOD.
	sint	sglmGeom;
	// the number of geomorph required for all LOD (max of sglmGeom).
	sint	sglmGeomMax= 0;

	// Do not process lod 0, since no geomorph.
	for(lodId=1; lodId<nLods; lodId++)
	{
		CMRMMeshGeom	&lodMesh= lodMeshs[lodId];

		// reset the GeomMap, the one which indicate if we have already inserted a geomorph.
		_GeomMap.clear();
		sglmGeom= 0;

		// for all face corner.
		for(i=0; i<(sint)lodMesh.Faces.size();i++)
		{
			// The current face.
			CMRMFace	&face= lodMesh.Faces[i];
			// for 3 corners.
			for(j=0;j<3;j++)
			{
				CMRMCorner	&corner= face.Corner[j];

				// if not same wedge Ids, this is a geomorphed wedge.
				if(corner.WedgeStartId != corner.WedgeEndId)
				{
					// search if it exist yet in the set.
					CMRMWedgeGeom	geom;
					geom.Start= corner.WedgeStartId;
					geom.End= corner.WedgeEndId;
					sint	geomDest= sglmGeom;
					// if don't find this geom in the set, then it is a new one.
					TGeomMap::const_iterator	it= _GeomMap.find(geom);
					if(it == _GeomMap.end())
					{
						_GeomMap.insert( make_pair(geom, geomDest) );
						sglmGeom++;
					}
					else
						geomDest= it->second;

					// store this Geom Id in the corner.
					corner.WedgeGeomId= geomDest;
				}
			}
		}

		// take the max.
		sglmGeomMax= max(sglmGeomMax, sglmGeom);
	}


	// inform the finalMRM.
	finalMRM.NGeomSpace= sglmGeomMax;


	// decal all wedges/ face index.
	// ===============
	// insert an empty space for dest geomorph.
	finalMRM.Wedges.insert(finalMRM.Wedges.begin(), sglmGeomMax, CMRMMeshFinal::CWedge());

	// Parse all faces corner of All lods, and decal Start/End Wedge index.
	for(lodId=0; lodId<nLods; lodId++)
	{
		CMRMMeshGeom	&lodMesh= lodMeshs[lodId];

		// for all face corner.
		for(i=0; i<(sint)lodMesh.Faces.size();i++)
		{
			// The current face.
			CMRMFace	&face= lodMesh.Faces[i];
			// for 3 corners.
			for(j=0;j<3;j++)
			{
				CMRMCorner	&corner= face.Corner[j];

				// decal indices.
				corner.WedgeStartId+= sglmGeomMax;
				corner.WedgeEndId+= sglmGeomMax;
			}
		}

		// increment too the number of wedge required for this Lod.
		finalMRM.Lods[lodId].NWedges+= sglmGeomMax;
	}


	// fill faces.
	// ===============
	// Parse all faces corner of All lods, and build Faces/Geomorphs..
	for(lodId=0; lodId<nLods; lodId++)
	{
		CMRMMeshGeom			&lodMesh= lodMeshs[lodId];
		CMRMMeshFinal::CLod		&lodDest= finalMRM.Lods[lodId];

		// alloc final faces of this LOD.
		lodDest.Faces.resize(lodMesh.Faces.size());

		// reset the GeomMap, the one which indicate if we have already inserted a geomorph.
		_GeomMap.clear();

		// for all face corner.
		for(i=0; i<(sint)lodMesh.Faces.size();i++)
		{
			// The current face.
			CMRMFace	&face= lodMesh.Faces[i];
			// The dest face.
			CMRMMeshFinal::CFace		&faceDest= lodDest.Faces[i];
			// fill good material.
			faceDest.MaterialId= face.MaterialId;

			// for 3 corners.
			for(j=0;j<3;j++)
			{
				CMRMCorner	&corner= face.Corner[j];

				// if not same wedge Ids, this is a geomorphed wedge.
				if(corner.WedgeStartId != corner.WedgeEndId)
				{
					// geomorph, so point to geomorphed wedge.
					faceDest.WedgeId[j]= corner.WedgeGeomId;

					// Build the geomorph, add it to the list (if not yet inserted).
					CMRMWedgeGeom	geom;
					geom.Start= corner.WedgeStartId;
					geom.End=	corner.WedgeEndId;
					// if don't find this geom in the set, then it is a new one.
					TGeomMap::const_iterator	it= _GeomMap.find(geom);
					if(it == _GeomMap.end())
					{
						// mark it as inserted.
						_GeomMap.insert( make_pair(geom, corner.WedgeGeomId) );
						// and we must insert this geom in the array.
						nlassert( corner.WedgeGeomId==(sint)lodDest.Geomorphs.size() );
						lodDest.Geomorphs.push_back(geom);
					}
				}
				else
				{
					// no geomorph, so just point to good wedge.
					faceDest.WedgeId[j]= corner.WedgeStartId;
				}
			}
		}
	}


	// process all wedges, and compute NSkinMatUsed, skipping geomorphs.
	// ===============
	// NB: this works because weights are sorted from biggest to lowest.
	if(_Skinned)
	{
		for(i=finalMRM.NGeomSpace; i<(sint)finalMRM.Wedges.size();i++)
		{
			CMRMMeshFinal::CWedge	&wedge= finalMRM.Wedges[i];
			for(j=0; j<NL3D_MESH_SKINNING_MAX_MATRIX; j++)
			{
				if(wedge.VertexSkin.Weights[j]==0)
					break;
			}
			nlassert(j>0);
			wedge.NSkinMatUsed= j;
		}
	}

	// Blend Shape Stuff
	// Each final wedge takes the blend shape values of the corners that reach it. Two corners of the levels reach one
	// final wedge with equal blend shape values (findInsertWedge takes two wedges of equal values of the mesh for one):
	// one that does not is counted (CLevelStats::BlendShapeConflicts), and the values written last are kept.
	finalMRM.MRMBlendShapesFinals.resize (lodMeshs[0].BlendShapes.size());
	std::vector<std::vector<bool> > written(finalMRM.MRMBlendShapesFinals.size(), std::vector<bool>(finalMRM.Wedges.size(), false));
	for (lodId = 0; lodId < nLods; ++lodId)
	{
		CMRMMeshGeom &lodMesh= lodMeshs[lodId];
		CMRMMeshGeom &lodMeshPrec= lodMeshs[lodId==0?0:lodId-1];
		uint conflicts = 0;

		// for all face corner.
		for (i = 0; i < (sint)lodMesh.Faces.size(); ++i)
		{
			// The current face.
			CMRMFace &face = lodMesh.Faces[i];
			// the current face, but which points to the prec LOD vertices/attributes.
			CMRMFace &faceCoarser = lodMesh.CoarserFaces[i];
			// for 3 corners.
			for (j = 0; j < 3; ++j)
			{
				CMRMCorner &corner = face.Corner[j];
				CMRMCorner &cornerCoarser = faceCoarser.Corner[j];

				sint startDestIndex = corner.WedgeStartId;

				for (sint k = 0; k < (sint)finalMRM.MRMBlendShapesFinals.size(); ++k)
				{
					CMRMMeshFinal::CMRMBlendShapeFinal &rBSFinal = finalMRM.MRMBlendShapesFinals[k];

					rBSFinal.Wedges.resize (finalMRM.Wedges.size());
					// Fill WedgeStart used by this corner.
					CMRMMeshFinal::CWedge value;
					value.Vertex = lodMesh.BlendShapes[k].Vertices[corner.Vertex];
					for (attId = 0; attId < NumAttributes; ++attId)
					{
						value.Attributes[attId] = lodMesh.BlendShapes[k].Attributes[attId][corner.Attributes[attId]];
					}
					conflicts += writeShapeWedge(rBSFinal.Wedges, written[k], startDestIndex, value, NumAttributes);

					// If geomorph, must fill the end too
					if(lodId>0 && corner.WedgeStartId != corner.WedgeEndId)
					{
						sint endDestIndex = corner.WedgeEndId;

						value.Vertex = lodMeshPrec.BlendShapes[k].Vertices[cornerCoarser.Vertex];
						for (attId = 0; attId < NumAttributes; ++attId)
						{
							value.Attributes[attId] = lodMeshPrec.BlendShapes[k].Attributes[attId][cornerCoarser.Attributes[attId]];
						}
						conflicts += writeShapeWedge(rBSFinal.Wedges, written[k], endDestIndex, value, NumAttributes);
					}
				}

			}
		}
		if (lodId < (sint)_LevelStats.size())
			_LevelStats[lodId].BlendShapeConflicts = conflicts;
	}
}



// ***************************************************************************
// ***************************************************************************
// Interface to MeshBuild Part.
// ***************************************************************************
// ***************************************************************************



// ***************************************************************************
sint			CMRMBuilder::findInsertAttributeInBaseMesh(CMRMMesh &baseMesh, sint attId, sint vertexId, const CVectorH &att)
{
	// find this attribute in the map.
	CAttributeKey	key;
	key.VertexId= vertexId;
	key.Attribute= att;
	TAttributeMap::iterator		it= _AttributeMap[attId].find(key);

	// if attribute not found in the map, then insert a new one.
	if(it==_AttributeMap[attId].end())
	{
		sint	idx= (sint)baseMesh.Attributes[attId].size();
		// insert into the array.
		baseMesh.Attributes[attId].push_back(att);
		// insert into the map.
		_AttributeMap[attId].insert(make_pair(key, idx));
		return idx;
	}
	else
	{
		// return the one found.
		return it->second;
	}
}


// ***************************************************************************
sint			CMRMBuilder::findInsertNormalInBaseMesh(CMRMMesh &baseMesh, sint attId, sint vertexId, const CVector &normal)
{
	CVectorH	att;
	att= normal;
	att.w= 0;
	return findInsertAttributeInBaseMesh(baseMesh, attId, vertexId, att);
}


// ***************************************************************************
sint			CMRMBuilder::findInsertColorInBaseMesh(CMRMMesh &baseMesh, sint attId, sint vertexId, CRGBA col)
{
	CVectorH	att;
	att.x= col.R;
	att.y= col.G;
	att.z= col.B;
	att.w= col.A;
	return findInsertAttributeInBaseMesh(baseMesh, attId, vertexId, att);
}


// ***************************************************************************
sint			CMRMBuilder::findInsertUvwInBaseMesh(CMRMMesh &baseMesh, sint attId, sint vertexId, const NLMISC::CUVW &uvw)
{
	CVectorH	att;
	att.x= uvw.U;
	att.y= uvw.V;
	att.z= uvw.W;
	att.w= 0;
	return findInsertAttributeInBaseMesh(baseMesh, attId, vertexId, att);
}


// ***************************************************************************
CRGBA			CMRMBuilder::attToColor(const CVectorH &att) const
{
	CRGBA	ret;
	float	tmp;
	tmp= att.x; clamp(tmp, 0, 255);
	ret.R= (uint8)(uint)tmp;
	tmp= att.y; clamp(tmp, 0, 255);
	ret.G= (uint8)(uint)tmp;
	tmp= att.z; clamp(tmp, 0, 255);
	ret.B= (uint8)(uint)tmp;
	tmp= att.w; clamp(tmp, 0, 255);
	ret.A= (uint8)(uint)tmp;

	return ret;
}


// ***************************************************************************
NLMISC::CUVW			CMRMBuilder::attToUvw(const CVectorH &att) const
{
	return CUVW(att.x, att.y, att.z);
}


// ***************************************************************************
uint32			CMRMBuilder::buildMrmBaseMesh(const CMesh::CMeshBuild &mbuild, CMRMMesh &baseMesh)
{
	sint		i,j,k;
	sint		nFaces;
	sint		attId;
	// build the supported VertexFormat.
	uint32		retVbFlags= CVertexBuffer::PositionFlag;


	// reset the baseMesh.
	baseMesh= CMRMMesh();
	// reset Tmp.
	for(attId=0; attId<NL3D_MRM_MAX_ATTRIB;attId++)
		_AttributeMap[attId].clear();


	// Compute number of attributes used by the MeshBuild.
	// ========================
	// Compute too
	if(mbuild.VertexFlags & CVertexBuffer::NormalFlag)
	{
		_AttributeKinds[baseMesh.NumAttributes] = AttributeNormal;
		baseMesh.NumAttributes++;
		retVbFlags|= CVertexBuffer::NormalFlag;
	}
	if(mbuild.VertexFlags & CVertexBuffer::PrimaryColorFlag)
	{
		_AttributeKinds[baseMesh.NumAttributes] = AttributeColor;
		baseMesh.NumAttributes++;
		retVbFlags|= CVertexBuffer::PrimaryColorFlag;
	}
	if(mbuild.VertexFlags & CVertexBuffer::SecondaryColorFlag)
	{
		_AttributeKinds[baseMesh.NumAttributes] = AttributeColor;
		baseMesh.NumAttributes++;
		retVbFlags|= CVertexBuffer::SecondaryColorFlag;
	}
	for(k=0; k<CVertexBuffer::MaxStage;k++)
	{
		uint flag=CVertexBuffer::TexCoord0Flag<<k;
		if(mbuild.VertexFlags & flag)
		{
			nlassert(baseMesh.NumAttributes < NL3D_MRM_MAX_ATTRIB);
			_AttributeKinds[baseMesh.NumAttributes] = AttributeUv;
			baseMesh.NumAttributes++;
			retVbFlags|=flag;
		}
	}
	nlassert(baseMesh.NumAttributes<=NL3D_MRM_MAX_ATTRIB);


	// Fill basics: Vertices and Faces materials / index to vertices.
	// ========================
	// Just copy vertices.
	baseMesh.Vertices= mbuild.Vertices;
	// Just copy SkinWeights.
	if(_Skinned)
		baseMesh.SkinWeights= mbuild.SkinWeights;
	// Just copy InterfaceLinks
	if(_HasMeshInterfaces)
		baseMesh.InterfaceLinks= mbuild.InterfaceLinks;
	// Resize faces.
	nFaces= (sint)mbuild.Faces.size();
	baseMesh.Faces.resize(nFaces);
	for(i=0; i<nFaces; i++)
	{
		// copy material Id.
		baseMesh.Faces[i].MaterialId= mbuild.Faces[i].MaterialId;
		// Copy Vertex index.
		for(j=0; j<3; j++)
		{
			baseMesh.Faces[i].Corner[j].Vertex= mbuild.Faces[i].Corner[j].Vertex;
		}
	}

	// Resolve attributes discontinuities and Fill attributes of the baseMesh.
	// ========================
	// For all corners.
	for(i=0; i<nFaces; i++)
	{
		for(j=0; j<3; j++)
		{
			const CMesh::CCorner	&srcCorner= mbuild.Faces[i].Corner[j];
			CMRMCorner				&destCorner= baseMesh.Faces[i].Corner[j];
			attId= 0;

			// For all activated attributes in mbuild, find/insert the attribute in the baseMesh.
			// NB: 2 attributes are said to be different if they have not the same value OR if they don't lie
			// on the same vertex. This is very important for MRM computing.
			if(mbuild.VertexFlags & CVertexBuffer::NormalFlag)
			{
				destCorner.Attributes[attId]= findInsertNormalInBaseMesh(baseMesh, attId, destCorner.Vertex, srcCorner.Normal);
				attId++;
			}
			if(mbuild.VertexFlags & CVertexBuffer::PrimaryColorFlag)
			{
				destCorner.Attributes[attId]= findInsertColorInBaseMesh(baseMesh, attId, destCorner.Vertex, srcCorner.Color);
				attId++;
			}
			if(mbuild.VertexFlags & CVertexBuffer::SecondaryColorFlag)
			{
				destCorner.Attributes[attId]= findInsertColorInBaseMesh(baseMesh, attId, destCorner.Vertex, srcCorner.Specular);
				attId++;
			}
			for(k=0; k<CVertexBuffer::MaxStage;k++)
			{
				if(mbuild.VertexFlags & (CVertexBuffer::TexCoord0Flag<<k))
				{
					destCorner.Attributes[attId]= findInsertUvwInBaseMesh(baseMesh, attId, destCorner.Vertex, srcCorner.Uvws[k]);
					attId++;
				}
			}
		}
	}



	// End. clear Tmp infos.
	// ========================
	// reset Tmp.
	for(attId=0; attId<NL3D_MRM_MAX_ATTRIB;attId++)
		_AttributeMap[attId].clear();

	return	retVbFlags;
}



// ***************************************************************************
CMesh::CSkinWeight	CMRMBuilder::normalizeSkinWeight(const CMesh::CSkinWeight &sw) const
{
	uint	nbMats= 0;
	static vector<CTmpVertexWeight>		sws;
	sws.reserve(NL3D_MESH_SKINNING_MAX_MATRIX);
	sws.clear();

	// For all weights of sw1.
	uint i;
	for(i=0; i<NL3D_MESH_SKINNING_MAX_MATRIX; i++)
	{
		CTmpVertexWeight	vw;
		vw.MatrixId= sw.MatrixId[i];
		vw.Weight= sw.Weights[i];
		// if this weight is not null.
		if(vw.Weight>0)
		{
			// add it to the list.
			sws.push_back(vw);
			nbMats++;
		}
	}

	// sort by Weight decreasing order.
	sort(sws.begin(), sws.end());


	// Then output the result to the skinWeight, normalizing.
	float	sumWeight=0;
	for(i= 0; i<nbMats; i++)
	{
		sumWeight+= sws[i].Weight;
	}

	CMesh::CSkinWeight	ret;
	// Fill only needed matrix (other are rested in CMesh::CSkinWeight ctor).
	for(i= 0; i<nbMats; i++)
	{
		ret.MatrixId[i]= sws[i].MatrixId;
		ret.Weights[i]= sws[i].Weight / sumWeight;
	}

	return ret;
}


// ***************************************************************************
void			CMRMBuilder::normalizeBaseMeshSkin(CMRMMesh &baseMesh) const
{
	nlassert(_Skinned);

	for(uint i=0; i<baseMesh.SkinWeights.size(); i++)
	{
		baseMesh.SkinWeights[i]= normalizeSkinWeight(baseMesh.SkinWeights[i]);
	}
}



// ***************************************************************************
void			CMRMBuilder::buildMeshBuildMrm(const CMRMMeshFinal &finalMRM, CMeshMRMGeom::CMeshBuildMRM &mbuild, uint32 vbFlags, uint32 nbMats, const CMesh::CMeshBuild &mb)
{
	sint	i,j,k;
	sint	attId;

	// reset the mbuild.
	mbuild= CMeshMRMGeom::CMeshBuildMRM();
	// Setup VB.

	bool useFormatExt = false;
	// Check whether there are texture coordinates with more than 2 compnents, which force us to use an extended vertex format
	for (k = 0; k < CVertexBuffer::MaxStage; ++k)
	{
		if (
			(vbFlags & (CVertexBuffer::TexCoord0Flag << k))
			&& mb.NumCoords[k] != 2)
		{
			useFormatExt = true;
			break;
		}
	}

	uint numTexCoordUsed = 0;


	for (k = 0; k < CVertexBuffer::MaxStage; ++k)
	{
		if (vbFlags & (CVertexBuffer::TexCoord0Flag << k))
		{
			numTexCoordUsed = k;
		}
	}

	if (!useFormatExt)
	{
		// setup standard format
		mbuild.VBuffer.setVertexFormat(vbFlags);
	}
	else // setup extended format
	{
		mbuild.VBuffer.clearValueEx();
		if (vbFlags & CVertexBuffer::PositionFlag) mbuild.VBuffer.addValueEx(CVertexBuffer::Position, CVertexBuffer::Float3);
		if (vbFlags & CVertexBuffer::NormalFlag) mbuild.VBuffer.addValueEx(CVertexBuffer::Normal, CVertexBuffer::Float3);
		if (vbFlags & CVertexBuffer::PrimaryColorFlag) mbuild.VBuffer.addValueEx(CVertexBuffer::PrimaryColor, CVertexBuffer::UChar4);
		if (vbFlags & CVertexBuffer::SecondaryColorFlag) mbuild.VBuffer.addValueEx(CVertexBuffer::SecondaryColor, CVertexBuffer::UChar4);
		if (vbFlags & CVertexBuffer::WeightFlag) mbuild.VBuffer.addValueEx(CVertexBuffer::Weight, CVertexBuffer::Float4);
		if (vbFlags & CVertexBuffer::PaletteSkinFlag) mbuild.VBuffer.addValueEx(CVertexBuffer::PaletteSkin, CVertexBuffer::UChar4);
		if (vbFlags & CVertexBuffer::FogFlag) mbuild.VBuffer.addValueEx(CVertexBuffer::Fog, CVertexBuffer::Float1);

		for (k = 0; k < CVertexBuffer::MaxStage; ++k)
		{
			if (vbFlags & (CVertexBuffer::TexCoord0Flag << k))
			{
				switch(mb.NumCoords[k])
				{
					case 2:
						mbuild.VBuffer.addValueEx((CVertexBuffer::TValue) (CVertexBuffer::TexCoord0 + k), CVertexBuffer::Float2);
					break;
					case 3:
						mbuild.VBuffer.addValueEx((CVertexBuffer::TValue) (CVertexBuffer::TexCoord0 + k), CVertexBuffer::Float3);
					break;
					default:
						nlassert(0);
					break;
				}
			}
		}
		mbuild.VBuffer.initEx();
	}

	// Copy the UVRouting
	for (i=0; i<CVertexBuffer::MaxStage; i++)
	{
		mbuild.VBuffer.setUVRouting (i, mb.UVRouting[i]);
	}

	// Setup the VertexBuffer.
	// ========================
	// resize the VB.
	mbuild.VBuffer.setNumVertices((uint32)finalMRM.Wedges.size());
	// Setup SkinWeights.
	if(_Skinned)
		mbuild.SkinWeights.resize(finalMRM.Wedges.size());

	CVertexBufferReadWrite vba;
	mbuild.VBuffer.lock (vba);

	// fill the VB.
	for(i=0; i<(sint)finalMRM.Wedges.size(); i++)
	{
		const CMRMMeshFinal::CWedge	&wedge= finalMRM.Wedges[i];

		// setup Vertex.
		vba.setVertexCoord(i, wedge.Vertex);

		// seutp attributes.
		attId= 0;

		// For all activated attributes in mbuild, retriev the attribute from the finalMRM.
		if(vbFlags & CVertexBuffer::NormalFlag)
		{
			vba.setNormalCoord(i, wedge.Attributes[attId] );
			attId++;
		}
		if(vbFlags & CVertexBuffer::PrimaryColorFlag)
		{
			vba.setColor(i, attToColor(wedge.Attributes[attId]) );
			attId++;
		}
		if(vbFlags & CVertexBuffer::SecondaryColorFlag)
		{
			vba.setSpecular(i, attToColor(wedge.Attributes[attId]) );
			attId++;
		}
		for(k=0; k<CVertexBuffer::MaxStage;k++)
		{
			if(vbFlags & (CVertexBuffer::TexCoord0Flag<<k))
			{
				switch(mb.NumCoords[k])
				{
					case 2:
						vba.setTexCoord(i, k, (CUV) attToUvw(wedge.Attributes[attId]) );
					break;
					case 3:
					{
						CUVW uvw = attToUvw(wedge.Attributes[attId]);
						vba.setValueFloat3Ex((CVertexBuffer::TValue) (CVertexBuffer::TexCoord0 + k), i, uvw.U, uvw.V, uvw.W);
					}
					break;
					default:
						nlassert(0);
					break;
				}
				attId++;
			}
		}

		// Setup SkinWeights.
		if(_Skinned)
		{
			mbuild.SkinWeights[i]= wedge.VertexSkin;
		}
	}


	// Build Lods.
	// ========================
	// resize
	mbuild.Lods.resize(finalMRM.Lods.size());
	// fill.
	for(i=0; i<(sint)finalMRM.Lods.size(); i++)
	{
		const CMRMMeshFinal::CLod	&srcLod= finalMRM.Lods[i];
		CMeshMRMGeom::CLod			&destLod= mbuild.Lods[i];

		// Basic.
		//---------

		// Copy NWedges infos.
		destLod.NWedges= srcLod.NWedges;
		// Copy Geomorphs infos.
		destLod.Geomorphs= srcLod.Geomorphs;


		// Reorder faces by rdrpass.
		//---------

		// First count the number of faces used by this LOD for each material
		vector<sint>	matCount;
		// resize, and reset to 0.
		matCount.clear();
		matCount.resize(nbMats, 0);
		// For each face of this Lods, incr the mat face counter.
		for(j= 0; j<(sint)srcLod.Faces.size(); j++)
		{
			sint	matId= srcLod.Faces[j].MaterialId;
			nlassert(matId>=0);
			nlassert(matId<(sint)nbMats);
			// increment the refcount of this material by this LOD.
			matCount[matId]++;
		}

		// Then for each material not empty, create a rdrPass, and ref it for this material.
		vector<sint>	rdrPassIndex;	// material to rdrPass map.
		rdrPassIndex.resize(nbMats);
		for(j=0; j<(sint)nbMats; j++)
		{
			if(matCount[j]==0)
				rdrPassIndex[j]= -1;
			else
			{
				// map material to rdrPass.
				sint	idRdrPass= (sint)destLod.RdrPass.size();
				rdrPassIndex[j]= idRdrPass;
				// create a rdrPass.
				destLod.RdrPass.push_back(CMeshMRMGeom::CRdrPass());
				// assign the good materialId to this rdrPass.
				destLod.RdrPass[idRdrPass].MaterialId= j;
				// reserve the array of faces of this rdrPass.
				destLod.RdrPass[idRdrPass].PBlock.reserve(3*matCount[j]);
			}
		}

		// Then for each face, add it to the good rdrPass of this Lod.
		for(j= 0; j<(sint)srcLod.Faces.size(); j++)
		{
			sint	matId= srcLod.Faces[j].MaterialId;
			sint	idRdrPass= rdrPassIndex[matId];
			// add this face to the good rdrPass.
			sint	w0= srcLod.Faces[j].WedgeId[0];
			sint	w1= srcLod.Faces[j].WedgeId[1];
			sint	w2= srcLod.Faces[j].WedgeId[2];
			CIndexBuffer &ib = destLod.RdrPass[idRdrPass].PBlock;
			uint index = ib.getNumIndexes();
			ib.setNumIndexes(index+3);
			CIndexBufferReadWrite ibaWrite;
			ib.lock (ibaWrite);
			ibaWrite.setTri(index, w0, w1, w2);
		}


		// Build skin info for this Lod.
		//---------
		for(j=0; j<NL3D_MESH_SKINNING_MAX_MATRIX; j++)
		{
			destLod.InfluencedVertices[j].clear();
		}
		destLod.MatrixInfluences.clear();
		if(_Skinned)
		{
			// This is the set which tell what wedge has already been inserted.
			set<uint>	wedgeInfSet;

			// First, build the list of vertices influenced by this Lod.
			for(j= 0; j<(sint)srcLod.Faces.size(); j++)
			{
				for(k=0; k<3; k++)
				{
					sint	wedgeId= srcLod.Faces[j].WedgeId[k];
					// If it is a geomorph
					if(wedgeId<finalMRM.NGeomSpace)
					{
						// add the start and end to the list (if not here). NB: wedgeId is both the id
						// of the dest wedge, and the id of the geomorph.
						sint	wedgeStartId= destLod.Geomorphs[wedgeId].Start;
						sint	wedgeEndId= destLod.Geomorphs[wedgeId].End;
						uint	nMatUsedStart= finalMRM.Wedges[wedgeStartId].NSkinMatUsed;
						uint	nMatUsedEnd= finalMRM.Wedges[wedgeEndId].NSkinMatUsed;

						// if insertion in the set work, add to the good array.
						if( wedgeInfSet.insert(wedgeStartId).second )
							destLod.InfluencedVertices[nMatUsedStart-1].push_back(wedgeStartId);
						if( wedgeInfSet.insert(wedgeEndId).second )
							destLod.InfluencedVertices[nMatUsedEnd-1].push_back(wedgeEndId);
					}
					else
					{
						uint	nMatUsed= finalMRM.Wedges[wedgeId].NSkinMatUsed;

						// just add this wedge to the list (if not here).
						// if insertion in the set work, add to the array.
						if( wedgeInfSet.insert(wedgeId).second )
							destLod.InfluencedVertices[nMatUsed-1].push_back(wedgeId);
					}
				}
			}

			// Optimisation: for better cache, sort the destLod.InfluencedVertices in increasing order.
			for(j=0; j<NL3D_MESH_SKINNING_MAX_MATRIX; j++)
			{
				sort(destLod.InfluencedVertices[j].begin(), destLod.InfluencedVertices[j].end());
			}


			// Then Build the MatrixInfluences array, for all thoses Influenced Vertices only.
			// This is the map MatrixId -> MatrixInfId.
			map<uint, uint>		matrixInfMap;

			// For all influenced vertices, flags matrix they use.
			uint	iSkinMat;
			for(iSkinMat= 0; iSkinMat<NL3D_MESH_SKINNING_MAX_MATRIX; iSkinMat++)
			{
				for(j= 0; j<(sint)destLod.InfluencedVertices[iSkinMat].size(); j++)
				{
					uint	wedgeId= destLod.InfluencedVertices[iSkinMat][j];

					// take the original wedge.
					const CMRMMeshFinal::CWedge	&wedge= finalMRM.Wedges[wedgeId];
					// For all matrix with not null influence...
					for(k= 0; k<NL3D_MESH_SKINNING_MAX_MATRIX; k++)
					{
						float	matWeight= wedge.VertexSkin.Weights[k];

						// This check the validity of skin weights sort. If false, problem before in the algo.
						if((uint)k<iSkinMat+1)
						{
							nlassert( matWeight>0 );
						}
						else
						{
							nlassert( matWeight==0 );
						}
						// if not null influence.
						if(matWeight>0)
						{
							uint	matId= wedge.VertexSkin.MatrixId[k];

							// search/insert the matrixInfId.
							map<uint, uint>::iterator	it= matrixInfMap.find(matId);
							if( it==matrixInfMap.end() )
							{
								uint matInfId= (uint)destLod.MatrixInfluences.size();
								matrixInfMap.insert( make_pair(matId, matInfId) );
								// create the new MatrixInfluence.
								destLod.MatrixInfluences.push_back(matId);
							}
						}
					}
				}
			}

		}

	}

	// Indicate Skinning.
	mbuild.Skinned= _Skinned;



	bool useTgSpace = mb.MeshVertexProgram != nullptr ? mb.MeshVertexProgram->needTangentSpace() : false;

	// Construct Blend Shapes
	//// mbuild <- finalMRM
	mbuild.BlendShapes.resize (finalMRM.MRMBlendShapesFinals.size());
	for (k = 0; k < (sint)mbuild.BlendShapes.size(); ++k)
	{
		CBlendShape &rBS = mbuild.BlendShapes[k];
		sint32 nNbVertVB = (sint32)finalMRM.Wedges.size();
		bool bIsDeltaPos = false;
		rBS.deltaPos.resize (nNbVertVB, CVector(0.0f,0.0f,0.0f));
		bool bIsDeltaNorm = false;
		rBS.deltaNorm.resize (nNbVertVB, CVector(0.0f,0.0f,0.0f));
		bool bIsDeltaUV = false;
		rBS.deltaUV.resize (nNbVertVB, CUV(0.0f,0.0f));
		bool bIsDeltaCol = false;
		rBS.deltaCol.resize (nNbVertVB, CRGBAF(0.0f,0.0f,0.0f,0.0f));
		bool bIsDeltaTgSpace = false;
		if (useTgSpace)
		{
			rBS.deltaTgSpace.resize(nNbVertVB, CVector::Null);
		}

		rBS.VertRefs.resize (nNbVertVB, 0xffffffff);

		for (i = 0; i < nNbVertVB; i++)
		{
			const CMRMMeshFinal::CWedge	&rWedgeRef = finalMRM.Wedges[i];
			const CMRMMeshFinal::CWedge	&rWedgeTar = finalMRM.MRMBlendShapesFinals[k].Wedges[i];

			CVector delta = rWedgeTar.Vertex - rWedgeRef.Vertex;
			CVectorH attr;

			if (delta.norm() > 0.001f)
			{
				rBS.deltaPos[i] = delta;
				rBS.VertRefs[i] = i;
				bIsDeltaPos = true;
			}

			attId = 0;
			if (vbFlags & CVertexBuffer::NormalFlag)
			{
				attr = rWedgeRef.Attributes[attId];
				CVector NormRef = CVector(attr.x, attr.y, attr.z);
				attr = rWedgeTar.Attributes[attId];
				CVector NormTar = CVector(attr.x, attr.y, attr.z);
				delta = NormTar - NormRef;
				if (delta.norm() > 0.001f)
				{
					rBS.deltaNorm[i] = delta;
					rBS.VertRefs[i] = i;
					bIsDeltaNorm = true;
				}
				attId++;
			}

			if (vbFlags & CVertexBuffer::PrimaryColorFlag)
			{
				attr = rWedgeRef.Attributes[attId];
				CRGBAF RGBARef = CRGBAF(attr.x/255.0f, attr.y/255.0f, attr.z/255.0f, attr.w/255.0f);
				attr = rWedgeTar.Attributes[attId];
				CRGBAF RGBATar = CRGBAF(attr.x/255.0f, attr.y/255.0f, attr.z/255.0f, attr.w/255.0f);
				CRGBAF deltaRGBA = RGBATar - RGBARef;
				if ((deltaRGBA.R*deltaRGBA.R + deltaRGBA.G*deltaRGBA.G +
					deltaRGBA.B*deltaRGBA.B + deltaRGBA.A*deltaRGBA.A) > 0.0001f)
				{
					rBS.deltaCol[i] = deltaRGBA;
					rBS.VertRefs[i] = i;
					bIsDeltaCol = true;
				}
				attId++;
			}

			if (vbFlags & CVertexBuffer::SecondaryColorFlag)
			{	// Nothing to do !
				attId++;
			}

			// Do that only for the UV0
			if (vbFlags & CVertexBuffer::TexCoord0Flag)
			{
				attr = rWedgeRef.Attributes[attId];
				CUV UVRef = CUV(attr.x, attr.y);
				attr = rWedgeTar.Attributes[attId];
				CUV UVTar = CUV(attr.x, attr.y);
				CUV deltaUV = UVTar - UVRef;
				if ((deltaUV.U*deltaUV.U + deltaUV.V*deltaUV.V) > 0.0001f)
				{
					rBS.deltaUV[i] = deltaUV;
					rBS.VertRefs[i] = i;
					bIsDeltaUV = true;
				}
				attId++;
			}

			if (useTgSpace)
			{
				attr = rWedgeRef.Attributes[attId];
				CVector TgSpaceRef = CVector(attr.x, attr.y, attr.z);
				attr = rWedgeTar.Attributes[attId];
				CVector TgSpaceTar = CVector(attr.x, attr.y, attr.z);
				delta = TgSpaceTar - TgSpaceRef;
				if (delta.norm() > 0.001f)
				{
					rBS.deltaTgSpace[i] = delta;
					rBS.VertRefs[i] = i;
					bIsDeltaTgSpace = true;
				}
				attId++;
			}

		} // End of all vertices added in blend shape

		// Delete unused items and calculate the number of vertex used (blended)

		sint32 nNbVertUsed = nNbVertVB;
		sint32 nDstPos = 0;
		for (j = 0; j < nNbVertVB; ++j)
		{
			if (rBS.VertRefs[j] == 0xffffffff) // Is vertex UNused
			{
				--nNbVertUsed;
			}
			else // Vertex used
			{
				if (nDstPos != j)
				{
					rBS.VertRefs[nDstPos]	= rBS.VertRefs[j];
					rBS.deltaPos[nDstPos]	= rBS.deltaPos[j];
					rBS.deltaNorm[nDstPos]	= rBS.deltaNorm[j];
					rBS.deltaUV[nDstPos]	= rBS.deltaUV[j];
					rBS.deltaCol[nDstPos]	= rBS.deltaCol[j];
					if (useTgSpace)
					{
						rBS.deltaTgSpace[nDstPos]	= rBS.deltaTgSpace[j];
					}
				}
				++nDstPos;
			}
		}

		if (bIsDeltaPos)
			rBS.deltaPos.resize (nNbVertUsed);
		else
			rBS.deltaPos.resize (0);

		if (bIsDeltaNorm)
			rBS.deltaNorm.resize (nNbVertUsed);
		else
			rBS.deltaNorm.resize (0);

		if (bIsDeltaUV)
			rBS.deltaUV.resize (nNbVertUsed);
		else
			rBS.deltaUV.resize (0);

		if (bIsDeltaCol)
			rBS.deltaCol.resize (nNbVertUsed);
		else
			rBS.deltaCol.resize (0);

		if (bIsDeltaTgSpace)
			rBS.deltaTgSpace.resize (nNbVertUsed);
		else
			rBS.deltaTgSpace.resize (0);


		rBS.VertRefs.resize (nNbVertUsed);

	}
}

// ***************************************************************************
void			CMRMBuilder::buildMeshBuildMrm(const CMRMMeshFinal &finalMRM, CMeshMRMSkinnedGeom::CMeshBuildMRM &mbuild, uint32 vbFlags, uint32 nbMats, const CMesh::CMeshBuild &mb)
{
	sint	i,j,k;
	sint	attId;

	// reset the mbuild.
	mbuild= CMeshMRMSkinnedGeom::CMeshBuildMRM();
	// Setup VB.

	bool useFormatExt = false;
	// Check whether there are texture coordinates with more than 2 compnents, which force us to use an extended vertex format
	for (k = 0; k < CVertexBuffer::MaxStage; ++k)
	{
		if (
			(vbFlags & (CVertexBuffer::TexCoord0Flag << k))
			&& mb.NumCoords[k] != 2)
		{
			useFormatExt = true;
			break;
		}
	}

	uint numTexCoordUsed = 0;


	for (k = 0; k < CVertexBuffer::MaxStage; ++k)
	{
		if (vbFlags & (CVertexBuffer::TexCoord0Flag << k))
		{
			numTexCoordUsed = k;
		}
	}

	if (!useFormatExt)
	{
		// setup standard format
		mbuild.VBuffer.setVertexFormat(vbFlags);
	}
	else // setup extended format
	{
		mbuild.VBuffer.clearValueEx();
		if (vbFlags & CVertexBuffer::PositionFlag) mbuild.VBuffer.addValueEx(CVertexBuffer::Position, CVertexBuffer::Float3);
		if (vbFlags & CVertexBuffer::NormalFlag) mbuild.VBuffer.addValueEx(CVertexBuffer::Normal, CVertexBuffer::Float3);
		if (vbFlags & CVertexBuffer::PrimaryColorFlag) mbuild.VBuffer.addValueEx(CVertexBuffer::PrimaryColor, CVertexBuffer::UChar4);
		if (vbFlags & CVertexBuffer::SecondaryColorFlag) mbuild.VBuffer.addValueEx(CVertexBuffer::SecondaryColor, CVertexBuffer::UChar4);
		if (vbFlags & CVertexBuffer::WeightFlag) mbuild.VBuffer.addValueEx(CVertexBuffer::Weight, CVertexBuffer::Float4);
		if (vbFlags & CVertexBuffer::PaletteSkinFlag) mbuild.VBuffer.addValueEx(CVertexBuffer::PaletteSkin, CVertexBuffer::UChar4);
		if (vbFlags & CVertexBuffer::FogFlag) mbuild.VBuffer.addValueEx(CVertexBuffer::Fog, CVertexBuffer::Float1);

		for (k = 0; k < CVertexBuffer::MaxStage; ++k)
		{
			if (vbFlags & (CVertexBuffer::TexCoord0Flag << k))
			{
				switch(mb.NumCoords[k])
				{
					case 2:
						mbuild.VBuffer.addValueEx((CVertexBuffer::TValue) (CVertexBuffer::TexCoord0 + k), CVertexBuffer::Float2);
					break;
					case 3:
						mbuild.VBuffer.addValueEx((CVertexBuffer::TValue) (CVertexBuffer::TexCoord0 + k), CVertexBuffer::Float3);
					break;
					default:
						nlassert(0);
					break;
				}
			}
		}
		mbuild.VBuffer.initEx();
	}

	// Copy the UVRouting
	for (i=0; i<CVertexBuffer::MaxStage; i++)
	{
		mbuild.VBuffer.setUVRouting (i, mb.UVRouting[i]);
	}

	// Setup the VertexBuffer.
	// ========================
	// resize the VB.
	mbuild.VBuffer.setNumVertices((uint32)finalMRM.Wedges.size());

	CVertexBufferReadWrite vba;
	mbuild.VBuffer.lock (vba);

	// Setup SkinWeights.
	if(_Skinned)
		mbuild.SkinWeights.resize(finalMRM.Wedges.size());

	// fill the VB.
	for(i=0; i<(sint)finalMRM.Wedges.size(); i++)
	{
		const CMRMMeshFinal::CWedge	&wedge= finalMRM.Wedges[i];

		// setup Vertex.
		vba.setVertexCoord(i, wedge.Vertex);

		// seutp attributes.
		attId= 0;

		// For all activated attributes in mbuild, retrieve the attribute from the finalMRM.
		if(vbFlags & CVertexBuffer::NormalFlag)
		{
			vba.setNormalCoord(i, wedge.Attributes[attId] );
			attId++;
		}
		if(vbFlags & CVertexBuffer::PrimaryColorFlag)
		{
			vba.setColor(i, attToColor(wedge.Attributes[attId]) );
			attId++;
		}
		if(vbFlags & CVertexBuffer::SecondaryColorFlag)
		{
			vba.setSpecular(i, attToColor(wedge.Attributes[attId]) );
			attId++;
		}
		for(k=0; k<CVertexBuffer::MaxStage;k++)
		{
			if(vbFlags & (CVertexBuffer::TexCoord0Flag<<k))
			{
				switch(mb.NumCoords[k])
				{
					case 2:
						vba.setTexCoord(i, k, (CUV) attToUvw(wedge.Attributes[attId]) );
					break;
					case 3:
					{
						CUVW uvw = attToUvw(wedge.Attributes[attId]);
						vba.setValueFloat3Ex((CVertexBuffer::TValue) (CVertexBuffer::TexCoord0 + k), i, uvw.U, uvw.V, uvw.W);
					}
					break;
					default:
						nlassert(0);
					break;
				}
				attId++;
			}
		}

		// Setup SkinWeights.
		if(_Skinned)
		{
			mbuild.SkinWeights[i]= wedge.VertexSkin;
		}
	}


	// Build Lods.
	// ========================
	// resize
	mbuild.Lods.resize(finalMRM.Lods.size());
	// fill.
	for(i=0; i<(sint)finalMRM.Lods.size(); i++)
	{
		const CMRMMeshFinal::CLod	&srcLod= finalMRM.Lods[i];
		CMeshMRMSkinnedGeom::CLod			&destLod= mbuild.Lods[i];

		// Basic.
		//---------

		// Copy NWedges infos.
		destLod.NWedges= srcLod.NWedges;
		// Copy Geomorphs infos.
		destLod.Geomorphs= srcLod.Geomorphs;


		// Reorder faces by rdrpass.
		//---------

		// First count the number of faces used by this LOD for each material
		vector<sint>	matCount;
		// resize, and reset to 0.
		matCount.clear();
		matCount.resize(nbMats, 0);
		// For each face of this Lods, incr the mat face counter.
		for(j= 0; j<(sint)srcLod.Faces.size(); j++)
		{
			sint	matId= srcLod.Faces[j].MaterialId;
			nlassert(matId>=0);
			nlassert(matId<(sint)nbMats);
			// increment the refcount of this material by this LOD.
			matCount[matId]++;
		}

		// Then for each material not empty, create a rdrPass, and ref it for this material.
		vector<sint>	rdrPassIndex;	// material to rdrPass map.
		rdrPassIndex.resize(nbMats);
		for(j=0; j<(sint)nbMats; j++)
		{
			if(matCount[j]==0)
				rdrPassIndex[j]= -1;
			else
			{
				// map material to rdrPass.
				sint	idRdrPass= (sint)destLod.RdrPass.size();
				rdrPassIndex[j]= idRdrPass;
				// create a rdrPass.
				destLod.RdrPass.push_back(CMeshMRMSkinnedGeom::CRdrPass());
				// assign the good materialId to this rdrPass.
				destLod.RdrPass[idRdrPass].MaterialId= j;
				// reserve the array of faces of this rdrPass.
				destLod.RdrPass[idRdrPass].PBlock.reserve(3*matCount[j]);
			}
		}

		// Then for each face, add it to the good rdrPass of this Lod.
		for(j= 0; j<(sint)srcLod.Faces.size(); j++)
		{
			sint	matId= srcLod.Faces[j].MaterialId;
			sint	idRdrPass= rdrPassIndex[matId];
			// add this face to the good rdrPass.
			sint	w0= srcLod.Faces[j].WedgeId[0];
			sint	w1= srcLod.Faces[j].WedgeId[1];
			sint	w2= srcLod.Faces[j].WedgeId[2];
			destLod.RdrPass[idRdrPass].PBlock.push_back (w0);
			destLod.RdrPass[idRdrPass].PBlock.push_back (w1);
			destLod.RdrPass[idRdrPass].PBlock.push_back (w2);
		}


		// Build skin info for this Lod.
		//---------
		for(j=0; j<NL3D_MESH_SKINNING_MAX_MATRIX; j++)
		{
			destLod.InfluencedVertices[j].clear();
		}
		destLod.MatrixInfluences.clear();
		if(_Skinned)
		{
			// This is the set which tell what wedge has already been inserted.
			set<uint>	wedgeInfSet;

			// First, build the list of vertices influenced by this Lod.
			for(j= 0; j<(sint)srcLod.Faces.size(); j++)
			{
				for(k=0; k<3; k++)
				{
					sint	wedgeId= srcLod.Faces[j].WedgeId[k];
					// If it is a geomorph
					if(wedgeId<finalMRM.NGeomSpace)
					{
						// add the start and end to the list (if not here). NB: wedgeId is both the id
						// of the dest wedge, and the id of the geomorph.
						sint	wedgeStartId= destLod.Geomorphs[wedgeId].Start;
						sint	wedgeEndId= destLod.Geomorphs[wedgeId].End;
						uint	nMatUsedStart= finalMRM.Wedges[wedgeStartId].NSkinMatUsed;
						uint	nMatUsedEnd= finalMRM.Wedges[wedgeEndId].NSkinMatUsed;

						// if insertion in the set work, add to the good array.
						if( wedgeInfSet.insert(wedgeStartId).second )
							destLod.InfluencedVertices[nMatUsedStart-1].push_back(wedgeStartId);
						if( wedgeInfSet.insert(wedgeEndId).second )
							destLod.InfluencedVertices[nMatUsedEnd-1].push_back(wedgeEndId);
					}
					else
					{
						uint	nMatUsed= finalMRM.Wedges[wedgeId].NSkinMatUsed;

						// just add this wedge to the list (if not here).
						// if insertion in the set work, add to the array.
						if( wedgeInfSet.insert(wedgeId).second )
							destLod.InfluencedVertices[nMatUsed-1].push_back(wedgeId);
					}
				}
			}

			// Optimisation: for better cache, sort the destLod.InfluencedVertices in increasing order.
			for(j=0; j<NL3D_MESH_SKINNING_MAX_MATRIX; j++)
			{
				sort(destLod.InfluencedVertices[j].begin(), destLod.InfluencedVertices[j].end());
			}


			// Then Build the MatrixInfluences array, for all thoses Influenced Vertices only.
			// This is the map MatrixId -> MatrixInfId.
			map<uint, uint>		matrixInfMap;

			// For all influenced vertices, flags matrix they use.
			uint	iSkinMat;
			for(iSkinMat= 0; iSkinMat<NL3D_MESH_SKINNING_MAX_MATRIX; iSkinMat++)
			{
				for(j= 0; j<(sint)destLod.InfluencedVertices[iSkinMat].size(); j++)
				{
					uint	wedgeId= destLod.InfluencedVertices[iSkinMat][j];

					// take the original wedge.
					const CMRMMeshFinal::CWedge	&wedge= finalMRM.Wedges[wedgeId];
					// For all matrix with not null influence...
					for(k= 0; k<NL3D_MESH_SKINNING_MAX_MATRIX; k++)
					{
						float	matWeight= wedge.VertexSkin.Weights[k];

						// This check the validity of skin weights sort. If false, problem before in the algo.
						if((uint)k<iSkinMat+1)
						{
							nlassert( matWeight>0 );
						}
						else
						{
							nlassert( matWeight==0 );
						}
						// if not null influence.
						if(matWeight>0)
						{
							uint	matId= wedge.VertexSkin.MatrixId[k];

							// search/insert the matrixInfId.
							map<uint, uint>::iterator	it= matrixInfMap.find(matId);
							if( it==matrixInfMap.end() )
							{
								uint matInfId= (uint)destLod.MatrixInfluences.size();
								matrixInfMap.insert( make_pair(matId, matInfId) );
								// create the new MatrixInfluence.
								destLod.MatrixInfluences.push_back(matId);
							}
						}
					}
				}
			}

		}

	}

	// Indicate Skinning.
	mbuild.Skinned= _Skinned;



	bool useTgSpace = mb.MeshVertexProgram != nullptr ? mb.MeshVertexProgram->needTangentSpace() : false;

	// Construct Blend Shapes
	//// mbuild <- finalMRM
	mbuild.BlendShapes.resize (finalMRM.MRMBlendShapesFinals.size());
	for (k = 0; k < (sint)mbuild.BlendShapes.size(); ++k)
	{
		CBlendShape &rBS = mbuild.BlendShapes[k];
		sint32 nNbVertVB = (sint32)finalMRM.Wedges.size();
		bool bIsDeltaPos = false;
		rBS.deltaPos.resize (nNbVertVB, CVector(0.0f,0.0f,0.0f));
		bool bIsDeltaNorm = false;
		rBS.deltaNorm.resize (nNbVertVB, CVector(0.0f,0.0f,0.0f));
		bool bIsDeltaUV = false;
		rBS.deltaUV.resize (nNbVertVB, CUV(0.0f,0.0f));
		bool bIsDeltaCol = false;
		rBS.deltaCol.resize (nNbVertVB, CRGBAF(0.0f,0.0f,0.0f,0.0f));
		bool bIsDeltaTgSpace = false;
		if (useTgSpace)
		{
			rBS.deltaTgSpace.resize(nNbVertVB, CVector::Null);
		}

		rBS.VertRefs.resize (nNbVertVB, 0xffffffff);

		for (i = 0; i < nNbVertVB; i++)
		{
			const CMRMMeshFinal::CWedge	&rWedgeRef = finalMRM.Wedges[i];
			const CMRMMeshFinal::CWedge	&rWedgeTar = finalMRM.MRMBlendShapesFinals[k].Wedges[i];

			CVector delta = rWedgeTar.Vertex - rWedgeRef.Vertex;
			CVectorH attr;

			if (delta.norm() > 0.001f)
			{
				rBS.deltaPos[i] = delta;
				rBS.VertRefs[i] = i;
				bIsDeltaPos = true;
			}

			attId = 0;
			if (vbFlags & CVertexBuffer::NormalFlag)
			{
				attr = rWedgeRef.Attributes[attId];
				CVector NormRef = CVector(attr.x, attr.y, attr.z);
				attr = rWedgeTar.Attributes[attId];
				CVector NormTar = CVector(attr.x, attr.y, attr.z);
				delta = NormTar - NormRef;
				if (delta.norm() > 0.001f)
				{
					rBS.deltaNorm[i] = delta;
					rBS.VertRefs[i] = i;
					bIsDeltaNorm = true;
				}
				attId++;
			}

			if (vbFlags & CVertexBuffer::PrimaryColorFlag)
			{
				attr = rWedgeRef.Attributes[attId];
				CRGBAF RGBARef = CRGBAF(attr.x/255.0f, attr.y/255.0f, attr.z/255.0f, attr.w/255.0f);
				attr = rWedgeTar.Attributes[attId];
				CRGBAF RGBATar = CRGBAF(attr.x/255.0f, attr.y/255.0f, attr.z/255.0f, attr.w/255.0f);
				CRGBAF deltaRGBA = RGBATar - RGBARef;
				if ((deltaRGBA.R*deltaRGBA.R + deltaRGBA.G*deltaRGBA.G +
					deltaRGBA.B*deltaRGBA.B + deltaRGBA.A*deltaRGBA.A) > 0.0001f)
				{
					rBS.deltaCol[i] = deltaRGBA;
					rBS.VertRefs[i] = i;
					bIsDeltaCol = true;
				}
				attId++;
			}

			if (vbFlags & CVertexBuffer::SecondaryColorFlag)
			{	// Nothing to do !
				attId++;
			}

			// Do that only for the UV0
			if (vbFlags & CVertexBuffer::TexCoord0Flag)
			{
				attr = rWedgeRef.Attributes[attId];
				CUV UVRef = CUV(attr.x, attr.y);
				attr = rWedgeTar.Attributes[attId];
				CUV UVTar = CUV(attr.x, attr.y);
				CUV deltaUV = UVTar - UVRef;
				if ((deltaUV.U*deltaUV.U + deltaUV.V*deltaUV.V) > 0.0001f)
				{
					rBS.deltaUV[i] = deltaUV;
					rBS.VertRefs[i] = i;
					bIsDeltaUV = true;
				}
				attId++;
			}

			if (useTgSpace)
			{
				attr = rWedgeRef.Attributes[attId];
				CVector TgSpaceRef = CVector(attr.x, attr.y, attr.z);
				attr = rWedgeTar.Attributes[attId];
				CVector TgSpaceTar = CVector(attr.x, attr.y, attr.z);
				delta = TgSpaceTar - TgSpaceRef;
				if (delta.norm() > 0.001f)
				{
					rBS.deltaTgSpace[i] = delta;
					rBS.VertRefs[i] = i;
					bIsDeltaTgSpace = true;
				}
				attId++;
			}

		} // End of all vertices added in blend shape

		// Delete unused items and calculate the number of vertex used (blended)

		sint32 nNbVertUsed = nNbVertVB;
		sint32 nDstPos = 0;
		for (j = 0; j < nNbVertVB; ++j)
		{
			if (rBS.VertRefs[j] == 0xffffffff) // Is vertex UNused
			{
				--nNbVertUsed;
			}
			else // Vertex used
			{
				if (nDstPos != j)
				{
					rBS.VertRefs[nDstPos]	= rBS.VertRefs[j];
					rBS.deltaPos[nDstPos]	= rBS.deltaPos[j];
					rBS.deltaNorm[nDstPos]	= rBS.deltaNorm[j];
					rBS.deltaUV[nDstPos]	= rBS.deltaUV[j];
					rBS.deltaCol[nDstPos]	= rBS.deltaCol[j];
					if (useTgSpace)
					{
						rBS.deltaTgSpace[nDstPos]	= rBS.deltaTgSpace[j];
					}
				}
				++nDstPos;
			}
		}

		if (bIsDeltaPos)
			rBS.deltaPos.resize (nNbVertUsed);
		else
			rBS.deltaPos.resize (0);

		if (bIsDeltaNorm)
			rBS.deltaNorm.resize (nNbVertUsed);
		else
			rBS.deltaNorm.resize (0);

		if (bIsDeltaUV)
			rBS.deltaUV.resize (nNbVertUsed);
		else
			rBS.deltaUV.resize (0);

		if (bIsDeltaCol)
			rBS.deltaCol.resize (nNbVertUsed);
		else
			rBS.deltaCol.resize (0);

		if (bIsDeltaTgSpace)
			rBS.deltaTgSpace.resize (nNbVertUsed);
		else
			rBS.deltaTgSpace.resize (0);


		rBS.VertRefs.resize (nNbVertUsed);

	}
}

// ***************************************************************************
void CMRMBuilder::buildBlendShapes (CMRMMesh& baseMesh,
									std::vector<CMesh::CMeshBuild*> &bsList, uint32 VertexFlags)
{
	uint32 i, j, k, m, destIndex;
	uint32 attId;
	CVectorH vh;
	vector<CMRMBlendShape>	&bsMeshes= baseMesh.BlendShapes;

	bsMeshes.resize (bsList.size());

	for (i = 0; i < bsList.size(); ++i)
	{
		// Construct a blend shape like a mrm mesh
		nlassert (baseMesh.Vertices.size() == bsList[i]->Vertices.size());
		bsMeshes[i].Vertices.resize (baseMesh.Vertices.size());
		bsMeshes[i].Vertices = bsList[i]->Vertices;

		bsMeshes[i].NumAttributes = baseMesh.NumAttributes;
		for (j = 0; j < (uint32)bsMeshes[i].NumAttributes; ++j)
			bsMeshes[i].Attributes[j].resize(baseMesh.Attributes[j].size());

		// For all corners parse the faces (given by the baseMesh) and construct blend shape mrm meshes
		for (j = 0; j < baseMesh.Faces.size(); ++j)
		for (k = 0; k < 3; ++k)
		{
			const CMesh::CCorner &srcCorner = bsList[i]->Faces[j].Corner[k];
			CMRMCorner	&neutralCorner = baseMesh.Faces[j].Corner[k];

			attId= 0;

			if (VertexFlags & CVertexBuffer::NormalFlag)
			{
				destIndex = neutralCorner.Attributes[attId];
				vh.x = srcCorner.Normal.x;
				vh.y = srcCorner.Normal.y;
				vh.z = srcCorner.Normal.z;
				vh.w = 0.0f;
				bsMeshes[i].Attributes[attId].operator[](destIndex) = vh;
				attId++;
			}
			if (VertexFlags & CVertexBuffer::PrimaryColorFlag)
			{
				destIndex = neutralCorner.Attributes[attId];
				vh.x = srcCorner.Color.R;
				vh.y = srcCorner.Color.G;
				vh.z = srcCorner.Color.B;
				vh.w = srcCorner.Color.A;
				bsMeshes[i].Attributes[attId].operator[](destIndex) = vh;
				attId++;
			}
			if (VertexFlags & CVertexBuffer::SecondaryColorFlag)
			{
				destIndex = neutralCorner.Attributes[attId];
				vh.x = srcCorner.Specular.R;
				vh.y = srcCorner.Specular.G;
				vh.z = srcCorner.Specular.B;
				vh.w = srcCorner.Specular.A;
				bsMeshes[i].Attributes[attId].operator[](destIndex) = vh;
				attId++;
			}
			for (m = 0; m < CVertexBuffer::MaxStage; ++m)
			{
				if (VertexFlags & (CVertexBuffer::TexCoord0Flag<<m))
				{
					destIndex = neutralCorner.Attributes[attId];
					vh.x = srcCorner.Uvws[m].U;
					vh.y = srcCorner.Uvws[m].V;
					vh.z = srcCorner.Uvws[m].W;
					vh.w = 0.0f;
					bsMeshes[i].Attributes[attId].operator[](destIndex) = vh;
					attId++;
				}
			}
		}
	}
}


// ***************************************************************************
void	CMRMBuilder::compileMRM(const CMesh::CMeshBuild &mbuild, std::vector<CMesh::CMeshBuild*> &bsList,
								const CMRMParameters &params, CMeshMRMGeom::CMeshBuildMRM &mrmMesh,
								uint numMaxMaterial)
{
	// The quadric errors in double, alike in every build
	CMRMDoublePrecision precision;

	// Temp data.
	CMRMMesh						baseMesh;
	vector<CMRMMeshGeom>			lodMeshs;
	CMRMMeshFinal					finalMRM;
	vector<CMRMMeshFinal>			finalBsMRM;
	uint32	vbFlags;


	nlassert(params.DistanceFinest>=0);
	nlassert(params.DistanceMiddle > params.DistanceFinest);
	nlassert(params.DistanceCoarsest > params.DistanceMiddle);


	// Copy some parameters.
	_SkinReduction= params.SkinReduction;

	// Skinning??
	_Skinned= ((mbuild.VertexFlags & CVertexBuffer::PaletteSkinFlag)==CVertexBuffer::PaletteSkinFlag);
	// Skinning is OK only if SkinWeights are of same size as vertices.
	_Skinned= _Skinned && ( mbuild.Vertices.size()==mbuild.SkinWeights.size() );

	// MeshInterface setuped ?
	_HasMeshInterfaces= buildMRMSewingMeshes(mbuild, params.NLods, params.Divisor);

	// from mbuild, build an internal MRM mesh representation.
	// vbFlags returned is the VBuffer format supported by CMRMBuilder.
	// NB: skinning is removed because skinning is made in software in CMeshMRMGeom.
	vbFlags= buildMrmBaseMesh(mbuild, baseMesh);

	// Construct all blend shapes in the same way we have constructed the basemesh mrm
	buildBlendShapes (baseMesh, bsList, vbFlags);

	// If skinned, must ensure that skin weights have weights in ascending order.
	if(_Skinned)
	{
		normalizeBaseMeshSkin(baseMesh);
	}

	// from this baseMesh, builds all LODs of the MRM, with geomorph info. NB: vertices/wedges are duplicated.
	buildAllLods (	baseMesh, lodMeshs, params.NLods, params.Divisor );

	// From this array of LOD, build a finalMRM, by regrouping identical vertices/wedges, and compute index geomorphs.
	buildFinalMRM(lodMeshs, finalMRM);

	// From this finalMRM, build output: a CMeshBuildMRM.
	buildMeshBuildMrm(finalMRM, mrmMesh, vbFlags, numMaxMaterial, mbuild);

	// Copy degradation control params.
	mrmMesh.DistanceFinest= params.DistanceFinest;
	mrmMesh.DistanceMiddle= params.DistanceMiddle;
	mrmMesh.DistanceCoarsest= params.DistanceCoarsest;
}


// ***************************************************************************
void	CMRMBuilder::compileMRM(const CMesh::CMeshBuild &mbuild, std::vector<CMesh::CMeshBuild*> &bsList,
								const CMRMParameters &params, CMeshMRMSkinnedGeom::CMeshBuildMRM &mrmMesh,
								uint numMaxMaterial)
{
	// The quadric errors in double, alike in every build
	CMRMDoublePrecision precision;

	// Temp data.
	CMRMMesh						baseMesh;
	vector<CMRMMeshGeom>			lodMeshs;
	CMRMMeshFinal					finalMRM;
	vector<CMRMMeshFinal>			finalBsMRM;
	uint32	vbFlags;


	nlassert(params.DistanceFinest>=0);
	nlassert(params.DistanceMiddle > params.DistanceFinest);
	nlassert(params.DistanceCoarsest > params.DistanceMiddle);


	// Copy some parameters.
	_SkinReduction= params.SkinReduction;

	// Skinning??
	_Skinned= ((mbuild.VertexFlags & CVertexBuffer::PaletteSkinFlag)==CVertexBuffer::PaletteSkinFlag);
	// Skinning is OK only if SkinWeights are of same size as vertices.
	_Skinned= _Skinned && ( mbuild.Vertices.size()==mbuild.SkinWeights.size() );

	// MeshInterface setuped ?
	_HasMeshInterfaces= buildMRMSewingMeshes(mbuild, params.NLods, params.Divisor);

	// from mbuild, build an internal MRM mesh representation.
	// vbFlags returned is the VBuffer format supported by CMRMBuilder.
	// NB: skinning is removed because skinning is made in software in CMeshMRMGeom.
	vbFlags= buildMrmBaseMesh(mbuild, baseMesh);

	// Construct all blend shapes in the same way we have constructed the basemesh mrm
	buildBlendShapes (baseMesh, bsList, vbFlags);

	// If skinned, must ensure that skin weights have weights in ascending order.
	if(_Skinned)
	{
		normalizeBaseMeshSkin(baseMesh);
	}

	// from this baseMesh, builds all LODs of the MRM, with geomorph info. NB: vertices/wedges are duplicated.
	buildAllLods (	baseMesh, lodMeshs, params.NLods, params.Divisor );

	// From this array of LOD, build a finalMRM, by regrouping identical vertices/wedges, and compute index geomorphs.
	buildFinalMRM(lodMeshs, finalMRM);

	// From this finalMRM, build output: a CMeshBuildMRM.
	buildMeshBuildMrm(finalMRM, mrmMesh, vbFlags, numMaxMaterial, mbuild);

	// Copy degradation control params.
	mrmMesh.DistanceFinest= params.DistanceFinest;
	mrmMesh.DistanceMiddle= params.DistanceMiddle;
	mrmMesh.DistanceCoarsest= params.DistanceCoarsest;
}


// ***************************************************************************
// ***************************************************************************
// MRM Interface system
// ***************************************************************************
// ***************************************************************************

// ***************************************************************************
bool	CMRMBuilder::buildMRMSewingMeshes(const CMesh::CMeshBuild &mbuild, uint nWantedLods, uint divisor)
{
	nlassert(nWantedLods>=1);
	nlassert(divisor>=1);
	if(mbuild.Interfaces.empty())
		return false;
	// must have same size
	if(mbuild.InterfaceLinks.size()!=mbuild.Vertices.size())
		return false;

	// **** For each interface, MRM-ize it and store.
	_SewingMeshes.resize(mbuild.Interfaces.size());
	for(uint i=0;i<mbuild.Interfaces.size();i++)
	{
		_SewingMeshes[i].build(mbuild.Interfaces[i], nWantedLods, divisor);
	}


	return true;
}


} // NL3D
