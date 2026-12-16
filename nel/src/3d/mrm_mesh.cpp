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

#include "nel/3d/mrm_mesh.h"
#include <algorithm>

using namespace std;

#ifdef DEBUG_NEW
#define new DEBUG_NEW
#endif

namespace NL3D
{


// ***************************************************************************
uint CMRMMeshFinal::CWedge::NumAttributesToCompare= 0;
bool CMRMMeshFinal::CWedge::CompareSkinning= false;

// ***************************************************************************
CMRMQuadric::CMRMQuadric()
{
	for (uint i = 0; i < 10; ++i)
		A[i] = 0.0;
}

// ***************************************************************************
void CMRMQuadric::addPlane(double a, double b, double c, double d, double w)
{
	A[0] += w * a * a;
	A[1] += w * a * b;
	A[2] += w * a * c;
	A[3] += w * a * d;
	A[4] += w * b * b;
	A[5] += w * b * c;
	A[6] += w * b * d;
	A[7] += w * c * c;
	A[8] += w * c * d;
	A[9] += w * d * d;
}

// ***************************************************************************
void CMRMQuadric::add(const CMRMQuadric &o)
{
	for (uint i = 0; i < 10; ++i)
		A[i] += o.A[i];
}

// ***************************************************************************
double CMRMQuadric::error(double x, double y, double z) const
{
	return A[0] * x * x + 2.0 * A[1] * x * y + 2.0 * A[2] * x * z + 2.0 * A[3] * x + A[4] * y * y + 2.0 * A[5] * y * z
	    + 2.0 * A[6] * y + A[7] * z * z + 2.0 * A[8] * z + A[9];
}

// ***************************************************************************
double CMRMQuadric::minimumOnSegment(const double p[3], const double d[3]) const
{
	// E(p + t d) = E(p) + 2 t B(d, p) + t^2 B(d, d), B the bilinear form of the quadric (d has no homogeneous part)
	const double dd = A[0] * d[0] * d[0] + A[4] * d[1] * d[1] + A[7] * d[2] * d[2]
	    + 2.0 * (A[1] * d[0] * d[1] + A[2] * d[0] * d[2] + A[5] * d[1] * d[2]);
	const double dp = d[0] * (A[0] * p[0] + A[1] * p[1] + A[2] * p[2] + A[3])
	    + d[1] * (A[1] * p[0] + A[4] * p[1] + A[5] * p[2] + A[6]) + d[2] * (A[2] * p[0] + A[5] * p[1] + A[7] * p[2] + A[8]);
	// a quadric flat along the segment (its planes all hold its direction) gives every point of it the same error:
	// the middle
	const double scale = (A[0] + A[4] + A[7]) * (d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
	if (!(dd > 1e-12 * scale) || !(dd > 0.0))
		return 0.5;
	const double t = -dp / dd;
	return t < 0.0 ? 0.0 : (t > 1.0 ? 1.0 : t);
}

// ***************************************************************************
CMRMMesh::CMRMMesh()
{
	NumAttributes= 0;
}



// ***************************************************************************
sint	CMRMMeshFinal::findInsertWedge(const CWedge &w)
{
	sint	ret;
	TWedgeMap::iterator		it;
	it= _WedgeMap.find(w);

	// if not found, must add it.
	if(it==_WedgeMap.end())
	{
		ret= (sint)Wedges.size();
		// insert into the map, with good id.
		_WedgeMap.insert(make_pair(w, ret));
		// add it to the array.
		Wedges.push_back(w);
	}
	else
	{
		ret= it->second;
	}

	return ret;
}

// ***************************************************************************
CMRMMeshFinal::CWedge::CWedge()
{
	Vertex = NLMISC::CVector::Null;
	NSkinMatUsed = 0;
	for (uint k = 0; k < NL3D_MRM_MAX_ATTRIB; ++k)
	{
		Attributes[k].set(0, 0, 0, 0);
	}
}

} // NL3D
