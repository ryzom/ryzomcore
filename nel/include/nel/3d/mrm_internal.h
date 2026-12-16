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

#ifndef NL_MRM_INTERNAL_H
#define NL_MRM_INTERNAL_H

#include "nel/misc/types_nl.h"
#include "nel/3d/mrm_mesh.h"

#ifdef _MSC_VER
#include <float.h>
#endif

namespace NL3D
{

// ***************************************************************************
struct CLinearEquation
{
	struct Element
	{
		uint32	index;
		float	factor;

		Element(uint32 i, float f)
		{
			index = i;
			factor = f;
		}
	};

	std::vector<Element> Elts;

	void init(uint32 ii)
	{
		clear();
		Elts.push_back (Element(ii, 1.0f));
	}

	// this = this + eq * factor
	void add(CLinearEquation& eq, float factor)
	{
		Element tmp(0, 0.0f);

		for (uint32 i = 0; i < eq.Elts.size(); ++i)
		{
			tmp.index = eq.Elts[i].index;
			tmp.factor = factor * eq.Elts[i].factor;
			Elts.push_back (tmp);
		}
	}

	// this = this * factor
	void mul (float factor)
	{
		for (uint32 i = 0; i < Elts.size(); ++i)
			Elts[i].factor *= factor;
	}

	void clear()
	{
		NLMISC::contReset (Elts);
	}
};

// ***************************************************************************
/**
 * The float arithmetic of the values that order the collapses of an MRM build: the choice of the edges a mesh interface
 * loses at each level. Two builds of the exporter must make the same mesh of the same input: a 64-bit build rounds
 * each float operation to float, and a 32-bit build that keeps float expressions on the x87 unit rounds them only
 * where its code stores a float, at the precision the unit is set to. These compute what the CVector operators compute
 * in the 64-bit build, each operation of two floats done in double and rounded to float by a cast: that is the float
 * operation at any precision of the x87 unit (24, 53 or 64 bits), so both builds store the same bits.
 */
struct CMRMArithmetic
{
	/// a + b, a - b, a * b and a / b, rounded to float
	static float add(float a, float b);
	static float sub(float a, float b);
	static float mul(float a, float b);
	static float div(float a, float b);
	/// a - b, each coordinate rounded
	static NLMISC::CVector sub(const NLMISC::CVector &a, const NLMISC::CVector &b);
	/// a ^ b, as CVector::operator^: each coordinate the difference of two rounded products, rounded
	static NLMISC::CVector cross(const NLMISC::CVector &a, const NLMISC::CVector &b);
	/// a * b, as CVector::operator*: (a.x * b.x + a.y * b.y) + a.z * b.z, each operation rounded
	static float dot(const NLMISC::CVector &a, const NLMISC::CVector &b);
	/// CVector::norm: the square root of the sum of the squares (as dot), rounded
	static float norm(const NLMISC::CVector &v);
	/// CVector::normalize: each coordinate times the reciprocal of the norm; a vector of norm 0 is left as it is
	static void normalize(NLMISC::CVector &v);
};

// ***************************************************************************
/**
 * The precision of the double operations of an MRM build. The quadric errors of the collapses and the level detail are
 * sums, products, quotients and logarithms of doubles, rounded to the nearest. A 64-bit build computes each operation in
 * double; a 32-bit build that keeps them on the x87 unit computes them at the precision the unit is set to, which the
 * program that calls the build decides (24, 53 or 64 bits). At 53 bits each operation of the unit gives the double of
 * the 64-bit build (the range of the exponent aside, which the values of a mesh never reach).
 *
 * For its lifetime it sets the x87 unit to 53 bits and the x87 and SSE units to the rounding to the nearest; at its end
 * it writes back the control words it found, all their bits (precision, rounding, exception masks, and the denormal
 * control of the SSE unit), so the caller gets its control words as it left them. The sticky exception flags are
 * status, not control: they are not saved.
 */
class CMRMDoublePrecision
{
public:
#if defined(_MSC_VER) && defined(_M_IX86)
	CMRMDoublePrecision()
	{
		unsigned int x87, sse;
		__control87_2(0, 0, &m_SavedX87, &m_SavedSse);
		__control87_2(_PC_53 | _RC_NEAR, _MCW_PC | _MCW_RC, &x87, NULL);
		__control87_2(_RC_NEAR, _MCW_RC, NULL, &sse);
	}
	~CMRMDoublePrecision()
	{
		unsigned int x87, sse;
		__control87_2(m_SavedX87, _MCW_EM | _MCW_IC | _MCW_RC | _MCW_PC, &x87, NULL);
		__control87_2(m_SavedSse, _MCW_EM | _MCW_RC | _MCW_DN, NULL, &sse);
	}

private:
	unsigned int m_SavedX87, m_SavedSse;
#elif defined(_MSC_VER)
	CMRMDoublePrecision()
	{
		unsigned int cw;
		_controlfp_s(&m_Saved, 0, 0);
		_controlfp_s(&cw, _RC_NEAR, _MCW_RC);
	}
	~CMRMDoublePrecision()
	{
		unsigned int cw;
		_controlfp_s(&cw, m_Saved, _MCW_EM | _MCW_RC | _MCW_DN);
	}

private:
	unsigned int m_Saved;
#endif
};

// ***************************************************************************
/**
 * An internal mesh vertex representation for MRM building.
 * \author Lionel Berenguier
 * \author Nevrax France
 * \date 2000
 */
struct	CMRMVertex
{
public:
	// Original / Dest position.
	CVector					Current,Original;
	std::vector<CVector>	BSCurrent;
	// For Skinning.
	CMesh::CSkinWeight		CurrentSW, OriginalSW;
	std::vector<sint>		SharedFaces;
	sint					CollapsedTo;
	// Final index in the coarser mesh.
	sint					CoarserIndex;

	// The link to the current meshInterface vertex.
	CMesh::CInterfaceLink	InterfaceLink;

	// The quadric error of the vertex: the planes that hold the borders, seams and creases of the mesh the build began
	// with, of the vertices collapsed into this one, and the area of their faces
	CMRMQuadric Quadric;
	// The original vertices this one stands for, collapsed into it (their positions in the mesh the build began with)
	std::vector<CVector> Samples;
	// Seen from nowhere in the mesh the build began with: every ray from it over the hemisphere of its normal meets a
	// face (the inside of a closed mouth, an eye under its lids); the vertex a collapse keeps takes the flag of the place
	// it keeps
	bool Inner;

public:
	CMRMVertex()
	{
		CollapsedTo = -1;
		Inner = false;
	}
};


// ***************************************************************************
/**
 * An internal mesh vertex attribute (UV, color, normal...) representation for MRM building.
 * \author Lionel Berenguier
 * \author Nevrax France
 * \date 2000
 */
struct	CMRMAttribute
{
public:
	CVectorH		Current,Original;
	std::vector<CVectorH>		BSCurrent;
	sint			CollapsedTo;		// -2 <=> "must interpolate from Current to Original".
	// Final index in the coarser mesh.
	sint			CoarserIndex;

public:
	// temporary data in construction:
	sint			InterpolatedFace;
	sint			NbSharedFaces;
	bool			Shared;
	// A wedge is said "shared" if after edge is collapsed, he lost corners.
	// If NbSharedFaces==0, this wedge has been entirely destroyed.

public:
	CMRMAttribute() {CollapsedTo=-1;}
};


// ***************************************************************************
/**
 * An internal mesh edge Index representation for MRM building.
 * \author Lionel Berenguier
 * \author Nevrax France
 * \date 2000
 */
struct	CMRMEdge
{
	sint	v0,v1;
	CMRMEdge() {}
	CMRMEdge(sint a, sint b) {v0= a; v1=b;}
	bool operator==(const CMRMEdge &o) const
	{
		// Order means nothing  ( (v0,v1) == (v1,v0) ).... Kick it.
		return (v0==o.v0 && v1==o.v1) || (v0==o.v1 && v1==o.v0);
	}
	bool operator<(const CMRMEdge &o) const
	{
		// Order means nothing  ( (v0,v1) == (v1,v0) ).... Kick it.
		sint max0= std::max(v0,v1);
		sint min0= std::min(v0,v1);
		sint max1= std::max(o.v0,o.v1);
		sint min1= std::min(o.v0,o.v1);
		if(max0!=max1)
			return max0<max1;
		else
			return min0<min1;
	}
};


// ***************************************************************************
struct	CMRMFaceBuild;
/**
 * A tuple Edge/Face.
 * \author Lionel Berenguier
 * \author Nevrax France
 * \date 2000
 */
struct	CMRMEdgeFace : public CMRMEdge
{
	CMRMFaceBuild		*Face;
	CMRMEdgeFace();
	CMRMEdgeFace(sint a, sint b, CMRMFaceBuild *f)
	{
		v0=a; v1=b;
		Face= f;
	}
	CMRMEdgeFace(const CMRMEdge &e, CMRMFaceBuild *f) : CMRMEdge(e)
	{
		Face= f;
	}

};


// ***************************************************************************
/**
 * The map of edge collapses.
 * \author Lionel Berenguier
 * \author Nevrax France
 * \date 2000
 */
// The key of an edge in the map: a tier (0 the collapses of the level; 1 those a guard of the collapse pushed up that
// take an inner vertex away, 2 the others a guard pushed up; 3 those a mesh interface keeps for a coarser level), then
// the cost.
typedef std::pair<sint, float> TEdgeCost;
typedef std::multimap<TEdgeCost, CMRMEdgeFace> TEdgeMap;
typedef	TEdgeMap::iterator					ItEdgeMap;


// ***************************************************************************
/**
 * An internal mesh extended face representation for MRM building.
 * \author Lionel Berenguier
 * \author Nevrax France
 * \date 2000
 */
struct	CMRMFaceBuild : public CMRMFace
{
public:
	// temporary data in construction:
	// The interpolated attrbute of the face.
	CVectorH		InterpolatedAttribute;
	std::vector<CVectorH>	BSInterpolated;

	// Is this face deleted in the current MRM collapse?
	bool			Deleted;
	// The iterator of the edges in the EdgeCollapse list.
	ItEdgeMap		It0, It1, It2;
	// The mirror value of iterator: are they valid???
	bool			ValidIt0, ValidIt1, ValidIt2;


public:
	CMRMFaceBuild()
	{
		Deleted=false;
		ValidIt0= ValidIt1= ValidIt2= false;
	}
	CMRMFaceBuild &operator=(const CMRMFace &f)
	{
		(CMRMFace &)(*this)=f;
		return *this;
	}

	// Edges.
	//=======
	sint	getAssociatedEdge(const CMRMEdge &edge) const
	{
		sint v0= edge.v0;
		sint v1= edge.v1;
		if(Corner[0].Vertex==v0 && Corner[1].Vertex==v1)	return 0;
		if(Corner[0].Vertex==v1 && Corner[1].Vertex==v0)	return 0;
		if(Corner[1].Vertex==v0 && Corner[2].Vertex==v1)	return 1;
		if(Corner[1].Vertex==v1 && Corner[2].Vertex==v0)	return 1;
		if(Corner[0].Vertex==v0 && Corner[2].Vertex==v1)	return 2;
		if(Corner[0].Vertex==v1 && Corner[2].Vertex==v0)	return 2;
		return -1;
	}
	bool	hasEdge(const CMRMEdge &edge) const
	{
		return getAssociatedEdge(edge)!=-1;
	}
	CMRMEdge	getEdge(sint eId) const
	{
		if(eId==0) return CMRMEdge(Corner[0].Vertex, Corner[1].Vertex);
		if(eId==1) return CMRMEdge(Corner[1].Vertex, Corner[2].Vertex);
		if(eId==2) return CMRMEdge(Corner[2].Vertex, Corner[0].Vertex);
		nlstop;
		return CMRMEdge(-1,-1);
	}
	void	invalidAllIts(TEdgeMap &edgeMap)
	{
		ValidIt0= ValidIt1= ValidIt2= false;
		It0= edgeMap.end();
		It1= edgeMap.end();
		It2= edgeMap.end();
	}
	void	invalidEdgeIt(const CMRMEdge &e, TEdgeMap &edgeMap)
	{
		if(e== getEdge(0))
			It0= edgeMap.end(), ValidIt0= false;
		else if(e== getEdge(1))
			It1= edgeMap.end(), ValidIt1= false;
		else if(e== getEdge(2))
			It2= edgeMap.end(), ValidIt2= false;
		else nlstop;
	}
	bool	validEdgeIt(const CMRMEdge &e)
	{
		if(e== getEdge(0)) return ValidIt0;
		if(e== getEdge(1)) return ValidIt1;
		if(e== getEdge(2)) return ValidIt2;
		nlstop;
		return false;
	}

	// Vertices.
	//==========
	bool	hasVertex(sint	numvertex)
	{
		return Corner[0].Vertex==numvertex || Corner[1].Vertex==numvertex || Corner[2].Vertex==numvertex;
	}


	// Wedges.
	//==========
	bool	hasWedge(sint attribId, sint numwedge)
	{
		return Corner[0].Attributes[attribId]==numwedge ||
			Corner[1].Attributes[attribId]==numwedge ||
			Corner[2].Attributes[attribId]==numwedge;
	}
	sint	getAssociatedWedge(sint attribId, sint numvertex)
	{
		if(Corner[0].Vertex==numvertex)	return Corner[0].Attributes[attribId];
		if(Corner[1].Vertex==numvertex)	return Corner[1].Attributes[attribId];
		if(Corner[2].Vertex==numvertex)	return Corner[2].Attributes[attribId];
		return -1;
	}
};


// ***************************************************************************
/**
 * An internal polygon with LOD information for Interface system
 */
class	CMRMSewingMesh
{
	struct	CLod
	{
		// A list of edge that must be collapsed for this Lod. NB: sorted from first to collapse to last to collapse
		std::vector<CMRMEdge>	EdgeToCollapse;
	};

	// A list of Lods.
	std::vector<CLod>	_Lods;

public:

	/** Build a MRM sewing mesh from a CMeshBuild interface.
	 */
	void	build(const CMesh::CInterface &meshInt, uint nWantedLods, uint divisor);

	/** >=0 if the lod has this edge to collapse. -1 else. NB: order of collapse is returned.
	 *	\param vertToCollapse is the vertex id which must be collapsed to the other (ie the one which moves/dissapear)
	 */
	sint	mustCollapseEdge(uint lod, const CMRMEdge &edge, uint &vertToCollapse) const;

	/// get the number of edge to collapse for a lod
	sint	getNumCollapseEdge(uint lod) const;

};




} // NL3D


#endif // NL_MRM_INTERNAL_H

/* End of mrm_internal.h */
