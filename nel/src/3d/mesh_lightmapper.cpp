// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2010-2026  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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
#include <exception>
#include <list>
#include <map>
#include <new>
#include <set>
#include <stdexcept>
#include <vector>

#include "nel/misc/time_nl.h"
#include "nel/misc/triangle.h"
#include "nel/misc/bsphere.h"
#include "nel/misc/path.h"
#include "nel/misc/common.h"
#include "nel/misc/atomic.h"
#include "nel/misc/mutex.h"
#include "nel/misc/thread.h"
#include "nel/3d/quad_tree.h"
#include "nel/3d/scene_group.h"
#include "nel/3d/texture_file.h"
#include "nel/3d/light.h"
#include "nel/3d/quad_grid.h"
#include "nel/3d/mesh_lightmapper.h"

#include "mesh_lightmapper_plane.h"
#include "mesh_lightmapper_rt.h"

using namespace std;
using namespace NLMISC;

namespace NL3D
{

#define MAXLIGHTMAPSIZE		1024

// TOOLS
// *****

class CLightmapJob;

// The state of one receiver's calculation: the original's module statics (gOptions, and
// vGlobalPos, subtracted from all positions to get more precision) and the job it is part of
struct SLMCalc
{
	CMeshLightmapper::COptions Options;
	CVector GlobalPos;
	CLightmapJob *Job;
	/// The receive shadows flag of the geometry calculated (the original read it from the base build, which
	/// held the flags of the node calculated)
	bool RcvShadows;

	SLMCalc()
	    : Job(nullptr)
	    , RcvShadows(false)
	{
	}
};

// Cancel flag and progress of one receiver's calculation; abort, when given, stops it as cancel does
// (a calculate call that ends on an exception of its calling thread)
class CLightmapJob
{
public:
	CLightmapJob(const CAtomicInt &cancel, const CAtomicInt *abort = nullptr)
	    : m_Cancel(cancel)
	    , m_Abort(abort)
	{
	}
	virtual ~CLightmapJob() { }
	bool cancelled() const { return m_Cancel.load() != 0 || (m_Abort && m_Abort->load() != 0); }
	/// Done part of this receiver, 0 to 1
	virtual void progress(float fraction) { (void)fraction; }

private:
	const CAtomicInt &m_Cancel;
	const CAtomicInt *m_Abort;
};

// ***********************************************************************************************
// SGradient
// ***********************************************************************************************
struct SGradient
{
	// Vertex gradient
	double InitPx, InitPy, InitPz;
	double GraduPx, GradvPx;
	double GraduPy, GradvPy;
	double GraduPz, GradvPz;
	// Normal gradient
	double InitNx, InitNy, InitNz;
	double GraduNx, GradvNx;
	double GraduNy, GradvNy;
	double GraduNz, GradvNz;
	// Color gradient
	double InitR, InitG, InitB;
	double GraduR, GradvR;
	double GraduG, GradvG;
	double GraduB, GradvB;
	// Initial u,v
	double InitU, InitV;

	// -----------------------------------------------------------------------------------------------
	void init( CMesh::CFace *pF, vector<CVector>& vVertices, CVector &n1, CVector &n2, CVector &n3 )
	{
		double	u1 = pF->Corner[0].Uvws[1].U,
				v1 = pF->Corner[0].Uvws[1].V,
				u2 = pF->Corner[1].Uvws[1].U,
				v2 = pF->Corner[1].Uvws[1].V,
				u3 = pF->Corner[2].Uvws[1].U,
				v3 = pF->Corner[2].Uvws[1].V;
		CVector p1 = vVertices[pF->Corner[0].Vertex],
				p2 = vVertices[pF->Corner[1].Vertex],
				p3 = vVertices[pF->Corner[2].Vertex];

		CRGBA	c1 = pF->Corner[0].Color,
				c2 = pF->Corner[1].Color,
				c3 = pF->Corner[2].Color;

		double GradDen = ( (u3-u1)*(v2-v1) - (u2-u1)*(v3-v1) );

		if ( fabs (GradDen) > 0.000001 )
			GradDen = 1.0 / GradDen;

		this->InitU = u1;
		this->InitV = v1;

		this->InitPx = p1.x;
		this->InitPy = p1.y;
		this->InitPz = p1.z;

		this->InitNx = n1.x;
		this->InitNy = n1.y;
		this->InitNz = n1.z;

		this->InitR = c1.R;
		this->InitG = c1.G;
		this->InitB = c1.B;

		// Gradients for the vertex

		this->GraduPx = ( (p3.x-p1.x)*(v2-v1)-(p2.x-p1.x)*(v3-v1) ) * GradDen;
		this->GradvPx = ( (p2.x-p1.x)*(u3-u1)-(p3.x-p1.x)*(u2-u1) ) * GradDen;

		this->GraduPy = ( (p3.y-p1.y)*(v2-v1)-(p2.y-p1.y)*(v3-v1) ) * GradDen;
		this->GradvPy = ( (p2.y-p1.y)*(u3-u1)-(p3.y-p1.y)*(u2-u1) ) * GradDen;

		this->GraduPz = ( (p3.z-p1.z)*(v2-v1)-(p2.z-p1.z)*(v3-v1) ) * GradDen;
		this->GradvPz = ( (p2.z-p1.z)*(u3-u1)-(p3.z-p1.z)*(u2-u1) ) * GradDen;

		// The same for the normal
						
		this->GraduNx = ( (n3.x-n1.x)*(v2-v1)-(n2.x-n1.x)*(v3-v1) ) * GradDen;
		this->GradvNx = ( (n2.x-n1.x)*(u3-u1)-(n3.x-n1.x)*(u2-u1) ) * GradDen;

		this->GraduNy = ( (n3.y-n1.y)*(v2-v1)-(n2.y-n1.y)*(v3-v1) ) * GradDen;
		this->GradvNy = ( (n2.y-n1.y)*(u3-u1)-(n3.y-n1.y)*(u2-u1) ) * GradDen;

		this->GraduNz = ( (n3.z-n1.z)*(v2-v1)-(n2.z-n1.z)*(v3-v1) ) * GradDen;
		this->GradvNz = ( (n2.z-n1.z)*(u3-u1)-(n3.z-n1.z)*(u2-u1) ) * GradDen;

		// The same for the color

		this->GraduR = ( (c3.R-c1.R)*(v2-v1)-(c2.R-c1.R)*(v3-v1) ) * GradDen;
		this->GradvR = ( (c2.R-c1.R)*(u3-u1)-(c3.R-c1.R)*(u2-u1) ) * GradDen;

		this->GraduG = ( (c3.G-c1.G)*(v2-v1)-(c2.G-c1.G)*(v3-v1) ) * GradDen;
		this->GradvG = ( (c2.G-c1.G)*(u3-u1)-(c3.G-c1.G)*(u2-u1) ) * GradDen;

		this->GraduB = ( (c3.B-c1.B)*(v2-v1)-(c2.B-c1.B)*(v3-v1) ) * GradDen;
		this->GradvB = ( (c2.B-c1.B)*(u3-u1)-(c3.B-c1.B)*(u2-u1) ) * GradDen;
		
	}

	// -----------------------------------------------------------------------------------------------
	CVector getInterpolatedVertex( double u, double v )
	{
		CVector vRet;
		vRet.x = (float)(this->GraduPx*(u-this->InitU) + this->GradvPx*(v-this->InitV) + this->InitPx);
		vRet.y = (float)(this->GraduPy*(u-this->InitU) + this->GradvPy*(v-this->InitV) + this->InitPy);
		vRet.z = (float)(this->GraduPz*(u-this->InitU) + this->GradvPz*(v-this->InitV) + this->InitPz);
		return vRet;
	}

	// -----------------------------------------------------------------------------------------------
	CVector getInterpolatedNormal( double u, double v )
	{
		CVector vRet;
		vRet.x = (float)(this->GraduNx*(u-this->InitU) + this->GradvNx*(v-this->InitV) + this->InitNx);
		vRet.y = (float)(this->GraduNy*(u-this->InitU) + this->GradvNy*(v-this->InitV) + this->InitNy);
		vRet.z = (float)(this->GraduNz*(u-this->InitU) + this->GradvNz*(v-this->InitV) + this->InitNz);
		vRet.normalize();
		return vRet;
	}

	// -----------------------------------------------------------------------------------------------
	CRGBAF getInterpolatedColor( double u, double v )
	{
		CRGBAF vRet;
		vRet.R = (float)(this->GraduR*(u-this->InitU) + this->GradvR*(v-this->InitV) + this->InitR);
		vRet.G = (float)(this->GraduG*(u-this->InitU) + this->GradvG*(v-this->InitV) + this->InitG);
		vRet.B = (float)(this->GraduB*(u-this->InitU) + this->GradvB*(v-this->InitV) + this->InitB);

		if (vRet.R < 0.0f)
			vRet.R = 0.0f;
		if (vRet.G < 0.0f)
			vRet.G = 0.0f;
		if (vRet.B < 0.0f)
			vRet.B = 0.0f;

		if (vRet.R > 255.0f)
			vRet.R = 255.0f;
		if (vRet.G > 255.0f)
			vRet.G = 255.0f;
		if (vRet.B > 255.0f)
			vRet.B = 255.0f;

		return vRet;
	}

	// -----------------------------------------------------------------------------------------------
	// Uin and Vin are out of the face pF so calculate a U,V in face
	CVector getInterpolatedVertexInFace( double Uin, double Vin, CMesh::CFace *pF )
	{
		double Uout, Vout;
		double Utmp, Vtmp;
		double u1 = pF->Corner[0].Uvws[1].U, v1 = pF->Corner[0].Uvws[1].V;
		double u2 = pF->Corner[1].Uvws[1].U, v2 = pF->Corner[1].Uvws[1].V;
		double u3 = pF->Corner[2].Uvws[1].U, v3 = pF->Corner[2].Uvws[1].V;
		double rDist = 10000000.0f, rDistTmp, factor;
		// Get the nearest point from (Uin,Vin) to the face pF
		rDistTmp = sqrt( (Uin-u1)*(Uin-u1) + (Vin-v1)*(Vin-v1) );
		if( rDistTmp < rDist )
		{
			rDist = rDistTmp;
			Uout = u1;	Vout = v1;
		}
		rDistTmp = sqrt( (Uin-u2)*(Uin-u2) + (Vin-v2)*(Vin-v2) );
		if( rDistTmp < rDist )
		{
			rDist = rDistTmp;
			Uout = u2;	Vout = v2;
		}
		rDistTmp = sqrt( (Uin-u3)*(Uin-u3) + (Vin-v3)*(Vin-v3) );
		if( rDistTmp < rDist )
		{
			rDist = rDistTmp;
			Uout = u3;	Vout = v3;
		}

		factor = ( (Uin-u1)*(u2-u1) + (Vin-v1)*(v2-v1) ) / ( (u2-u1)*(u2-u1) + (v2-v1)*(v2-v1) );
		if( ( factor >= 0.0 ) && ( factor <= 1.0 ) )
		{
			Utmp = u1+(u2-u1)*factor; Vtmp = v1+(v2-v1)*factor;
			rDistTmp = sqrt( (Uin-Utmp)*(Uin-Utmp) + (Vin-Vtmp)*(Vin-Vtmp) );
			if( rDistTmp < rDist )
			{ rDist = rDistTmp; Uout = Utmp; Vout = Vtmp; }
		}

		factor = ( (Uin-u2)*(u3-u2) + (Vin-v2)*(v3-v2) ) / ( (u3-u2)*(u3-u2) + (v3-v2)*(v3-v2) );
		if( ( factor >= 0.0 ) && ( factor <= 1.0 ) )
		{
			Utmp = u2+(u3-u2)*factor; Vtmp = v2+(v3-v2)*factor;
			rDistTmp = sqrt( (Uin-Utmp)*(Uin-Utmp) + (Vin-Vtmp)*(Vin-Vtmp) );
			if( rDistTmp < rDist )
			{ rDist = rDistTmp; Uout = Utmp; Vout = Vtmp; }
		}

		factor = ( (Uin-u3)*(u1-u3) + (Vin-v3)*(v1-v3) ) / ( (u1-u3)*(u1-u3) + (v1-v3)*(v1-v3) );
		if( ( factor >= 0.0 ) && ( factor <= 1.0 ) )
		{
			Utmp = u3+(u1-u3)*factor; Vtmp = v3+(v1-v3)*factor;
			rDistTmp = sqrt( (Uin-Utmp)*(Uin-Utmp) + (Vin-Vtmp)*(Vin-Vtmp) );
			if( rDistTmp < rDist )
			{ rDist = rDistTmp; Uout = Utmp; Vout = Vtmp; }
		}

		// Calculate the 3d point
		return getInterpolatedVertex( Uout, Vout );
	}

};

// -----------------------------------------------------------------------------------------------
// -----------------------------------------------------------------------------------------------

// -----------------------------------------------------------------------------------------------
// -----------------------------------------------------------------------------------------------
/*
void SortFaceByTextureName(vector<CMesh::CFace*> &AllFaces, CMesh::CMeshBuild *pMB, CMeshBase::CMeshBaseBuild *pMBB)
{
	int i, j;
	int nNbFace = AllFaces.size();

	for( i = 0; i < nNbFace-1; ++i )
	for( j = i+1; j < nNbFace; ++j )
	{
		ITexture *pT = pMBB->Materials[AllFaces[i]->MaterialId].getTexture(0);
		CTextureFile *pTF = dynamic_cast<CTextureFile *>(pT);
		string namei = "Default";
		if( pTF != NULL )
			namei = pTF->getFileName();
		pT = pMBB->Materials[AllFaces[j]->MaterialId].getTexture(0);
		pTF = dynamic_cast<CTextureFile *>(pT);
		string namej = "Default";
		if( pTF != NULL )
			namej = pTF->getFileName();
		if( namei < namej )
		{
			CMesh::CFace *pFaceTemp = AllFaces[i];
			AllFaces[i] = AllFaces[j];
			AllFaces[j] = pFaceTemp;
		}
	}
}

// -----------------------------------------------------------------------------------------------
// TextureNames is an array which indicates the number of faces that follows which have the same texture name
void ComputeAreaOfTextureName(vector<sint32> &TextureNames, vector<CMesh::CFace*> &AllFaces, CMesh::CMeshBuild *pMB, 
							  CMeshBase::CMeshBaseBuild *pMBB)
{
	int i, nNbFace = AllFaces.size();
	TextureNames.resize(nNbFace);
	ITexture *pT = pMBB->Materials[AllFaces[0]->MaterialId].getTexture(0);
	CTextureFile *pTF = dynamic_cast<CTextureFile *>(pT);
	string CurrentName = "Default";
	sint32 lastface = 0, nNbTexName = 0;
	if( pTF != NULL )
		CurrentName = pTF->getFileName();
	for( i = 0; i < nNbFace; ++i )
	{
		ITexture *pT = pMBB->Materials[AllFaces[i]->MaterialId].getTexture(0);
		CTextureFile *pTF = dynamic_cast<CTextureFile *>(pT);
		string namei = "Default";
		if( pTF != NULL )
			namei = pTF->getFileName();
		if( ( namei != CurrentName ) || ( i == (nNbFace-1) ) )
		{
			CurrentName = namei;
			TextureNames[nNbTexName] = i-lastface;
			nNbTexName++;
			lastface = i;
		}
	}
	TextureNames[nNbTexName-1] += 1;
	TextureNames.resize( nNbTexName );
}
*/
// -----------------------------------------------------------------------------------------------
void ClearFaceWithNoLM(CMesh::CMeshBuild *pMB, const CMeshBase::CMeshBaseBuild *pMBB, vector<CMesh::CFace *> &ZeFaces)
{
	sint32 i;
	vector<CMesh::CFace*>::iterator ItParseI = ZeFaces.begin();
	sint32 nNbFace = ZeFaces.size();
	
	for( i = 0; i < nNbFace; ++i )
	{
		CMesh::CFace *pF = *ItParseI;
		if( pMBB->Materials[pF->MaterialId].getShader() != CMaterial::LightMap )
		{
			ItParseI = ZeFaces.erase( ItParseI );
			nNbFace--;
			i--;
		}
		else
		{
			++ItParseI;
		}
	}
}


// -----------------------------------------------------------------------------------------------
void SortFaceByMaterialId(  vector<sint32> &FaceGroup, vector<CMesh::CFace*>::iterator ItFaces, sint32 nNbFace )
{
	int i, j;
	sint32 nMatID;

	// Bubble sort face

	vector<CMesh::CFace*>::iterator ItParseI = ItFaces;
	for( i = 0; i < nNbFace-1; ++i )
	{
		vector<CMesh::CFace*>::iterator ItParseJ = ItParseI;
		++ItParseJ;
		for( j = i+1; j < nNbFace; ++j )
		{
			if( (*ItParseI)->MaterialId < (*ItParseJ)->MaterialId )
			{
				CMesh::CFace *pFaceTemp = *ItParseI;
				*ItParseI = *ItParseJ;
				*ItParseJ = pFaceTemp;
			}
			++ItParseJ;
		}
		++ItParseI;
	}

	// Indicates the groups
	
	FaceGroup.resize( nNbFace );
	ItParseI = ItFaces;
	j = 0; nMatID = (*ItParseI)->MaterialId; ++ItParseI;
	FaceGroup[j] = 1;
	for( i = 1; i < nNbFace; ++i )
	{
		if( (*ItParseI)->MaterialId != nMatID )
		{
			nMatID = (*ItParseI)->MaterialId; ++j;
			FaceGroup[j] = 1;
		}
		else
		{
			FaceGroup[j] ++;
		}
		++ItParseI;
	}
	FaceGroup.resize( j+1 );
}

// -----------------------------------------------------------------------------------------------
// Test if the 2 faces are continuous (same vertex, same normal (if wanted), same uv (if wanted))
bool FaceContinuous( CMesh::CFace *pF1, CMesh::CFace *pF2, bool bTestUV = true, bool bTestNormal = true )
{
	sint8 i, j, inext, jnext;
	sint8 F1c[2] = { -1, -1 };
	sint8 F2c[2] = { -1, -1 };

	// Is there a vertices continuity
	for( j = 0; j < 3; ++j )
	for( i = 0; i < 3; ++i )
	{
		inext = (i == 2) ? 0 : (i+1);
		jnext = (j == 2) ? 0 : (j+1);
		if( (pF1->Corner[j].Vertex == pF2->Corner[i].Vertex) && 
			(pF1->Corner[jnext].Vertex == pF2->Corner[inext].Vertex) )
		{
			F1c[0] = j; F1c[1] = jnext;
			F2c[0] = i; F2c[1] = inext;
			break;
		}
		if( (pF1->Corner[j].Vertex == pF2->Corner[inext].Vertex) && 
			(pF1->Corner[jnext].Vertex == pF2->Corner[i].Vertex) )
		{
			F1c[0] = jnext;	F1c[1] = j;
			F2c[0] = i;		F2c[1] = inext;
			break;
		}
	}
	// No -> out
	if( F1c[0] == -1 ) 
		return false;
	// Here we get the vertex continuity between F1c[0] and F2c[0], and, F1c[1] and F2c[1]
	// Is there a normal continuity
	if( bTestNormal )
	for( i = 0; i < 2; ++i )
	{
		CVector n1 = pF1->Corner[F1c[i]].Normal;
		CVector n2 = pF2->Corner[F2c[i]].Normal;
		// is n1 equal to n2 ?
		double epsilon = 1.0 - (n1*n2); // theorically n1*n2 equal to 1.0 but epsilon error
		if( epsilon > 0.001 )
			return false;
	}
	// Is there a mapping continuity
	if( bTestUV )
	for( i = 0; i < 2; ++i )
	{
		if((fabs( pF1->Corner[F1c[i]].Uvws[1].U - pF2->Corner[F2c[i]].Uvws[1].U) > 0.001) ||
		   (fabs( pF1->Corner[F1c[i]].Uvws[1].V - pF2->Corner[F2c[i]].Uvws[1].V) > 0.001) )
		   return false;
	}
	return true;
}

struct FaceNext
{
	CMesh::CFace *face;
	vector<sint32> cont;
	uint8 nNbCont;
	bool added;
};

// -----------------------------------------------------------------------------------------------
void SortFaceBySMoothGroup( vector<sint32> &FaceGroup, vector<CMesh::CFace*>::iterator ItFaces, uint32 nNbFace )
{
	uint32 i, j, k, nCurSG_NbFace, nCurSG_NbFaceLeft, nGroupNb;
	vector<FaceNext> FacesNext;
	vector<FaceNext> FacesFinal;



	vector<CMesh::CFace*>::iterator ItParseI = ItFaces;
	FacesNext.resize (nNbFace);
	FacesFinal.resize (nNbFace);
	for (i = 0; i < nNbFace; ++i, ++ItParseI)
	{
		FacesNext[i].face = *ItParseI;
		FacesNext[i].cont.reserve(3);
		FacesNext[i].added = false;
	}

	// The continuous pairs (FaceContinuous without the UV test, the later face first), found
	// among the faces that share a vertex (a pair without a common vertex is never continuous),
	// in the order of the original loop over all pairs: j, then the i after it
	vector<pair<sint32, uint32> > byVertex;
	byVertex.reserve(nNbFace * 3);
	for (i = 0; i < nNbFace; ++i)
		for (k = 0; k < 3; ++k)
			byVertex.push_back(make_pair(FacesNext[i].face->Corner[k].Vertex, i));
	std::sort(byVertex.begin(), byVertex.end());
	vector<uint32> candidates;
	for (j = 0; j < nNbFace; ++j)
	{
		candidates.clear();
		for (k = 0; k < 3; ++k)
		{
			pair<sint32, uint32> key(FacesNext[j].face->Corner[k].Vertex, 0);
			for (vector<pair<sint32, uint32> >::const_iterator it = std::lower_bound(byVertex.begin(), byVertex.end(), key);
			    it != byVertex.end() && it->first == key.first; ++it)
				if (it->second > j)
					candidates.push_back(it->second);
		}
		std::sort(candidates.begin(), candidates.end());
		candidates.erase(std::unique(candidates.begin(), candidates.end()), candidates.end());
		for (uint32 c = 0; c < candidates.size(); ++c)
		{
			i = candidates[c];
			if (FaceContinuous(FacesNext[i].face, FacesNext[j].face, false))
			{
				FacesNext[j].cont.resize (FacesNext[j].cont.size()+1);
				FacesNext[j].cont[FacesNext[j].cont.size()-1] = i;

				FacesNext[i].cont.resize (FacesNext[i].cont.size()+1);
				FacesNext[i].cont[FacesNext[i].cont.size()-1] = j;
			}
		}
	}


	FaceGroup.resize (nNbFace);
	for( j = 0; j < nNbFace; ++j )
		FaceGroup[j] = 1;
	nGroupNb = 0;

	i = 0;
	for (j = 0; j < nNbFace; ++j)
	{
		if (FacesNext[j].added == false)
		{
			FacesFinal[i] = FacesNext[j];
			FacesNext[j].added = true;
			nCurSG_NbFace = 1;
			for (nCurSG_NbFaceLeft = 1; nCurSG_NbFaceLeft > 0; --nCurSG_NbFaceLeft)
			{
				for (k = 0; k < FacesFinal[i].cont.size(); ++k)
					if (FacesNext[FacesFinal[i].cont[k]].added == false)
					{
						FacesNext[FacesFinal[i].cont[k]].added = true;
						FacesFinal[i+nCurSG_NbFaceLeft] = FacesNext[FacesFinal[i].cont[k]];
						++nCurSG_NbFace;
						++nCurSG_NbFaceLeft;
					}
				++i;
			}
			FaceGroup[nGroupNb] = nCurSG_NbFace;
			++nGroupNb;
		}
	}
	FaceGroup.resize(nGroupNb);

	ItParseI = ItFaces;
	for (i = 0; i < nNbFace; ++i, ++ItParseI)
		*ItParseI = FacesFinal[i].face;
}


// -----------------------------------------------------------------------------------------------
void SortFaceByTextureSurface( int offset, int nNbFace, vector<CMesh::CFace*> &AllFaces )
{
	int i, j;

	for( i = 0; i < nNbFace-1; ++i )
	for( j = i+1; j < nNbFace; ++j )
	if( AllFaces[i]->MaterialId == AllFaces[j]->MaterialId )
	{
		// Texture surface of the i face = .5*|(u1-u0)*(v2-v0)-(v1-v0)*(u2-u0)|
		// in fact this is lightmap mapping surface
		double surfacei = 0.5*fabs(
		(AllFaces[i]->Corner[1].Uvws[1].U - AllFaces[i]->Corner[0].Uvws[1].U)*
		(AllFaces[i]->Corner[2].Uvws[1].V - AllFaces[i]->Corner[0].Uvws[1].V)-
		(AllFaces[i]->Corner[1].Uvws[1].V - AllFaces[i]->Corner[0].Uvws[1].V)*
		(AllFaces[i]->Corner[2].Uvws[1].U - AllFaces[i]->Corner[0].Uvws[1].U) );
		double surfacej = 0.5*fabs(
		(AllFaces[j]->Corner[1].Uvws[1].U - AllFaces[j]->Corner[0].Uvws[1].U)*
		(AllFaces[j]->Corner[2].Uvws[1].V - AllFaces[j]->Corner[0].Uvws[1].V)-
		(AllFaces[j]->Corner[1].Uvws[1].V - AllFaces[j]->Corner[0].Uvws[1].V)*
		(AllFaces[j]->Corner[2].Uvws[1].U - AllFaces[j]->Corner[0].Uvws[1].U) );
		if( surfacei < surfacej )
		{
			CMesh::CFace *pFaceTemp = AllFaces[i];
			AllFaces[i] = AllFaces[j];
			AllFaces[j] = pFaceTemp;
		}
	}
}

// -----------------------------------------------------------------------------------------------
bool isInTriangleOrEdge(double x, double y, double xt1, double yt1, double xt2, double yt2, double xt3, double yt3)
{
	// Test vector T1X and T1T2
	double sign1 = ((xt2-xt1)*(y-yt1) - (yt2-yt1)*(x-xt1));
	// Test vector T2X and T2T3
	double sign2 = ((xt3-xt2)*(y-yt2) - (yt3-yt2)*(x-xt2));
	// Test vector T3X and T3T1
	double sign3 = ((xt1-xt3)*(y-yt3) - (yt1-yt3)*(x-xt3));
	if( (sign1 <= 0.0)&&(sign2 <= 0.0)&&(sign3 <= 0.0) )
		return true;
	if( (sign1 >= 0.0)&&(sign2 >= 0.0)&&(sign3 >= 0.0) )
		return true;
	return false;
}

// -----------------------------------------------------------------------------------------------
bool isInTriangle(double x, double y, double xt1, double yt1, double xt2, double yt2, double xt3, double yt3)
{
	// Test vector T1X and T1T2
	double sign1 = ((xt2-xt1)*(y-yt1) - (yt2-yt1)*(x-xt1));
	// Test vector T2X and T2T3
	double sign2 = ((xt3-xt2)*(y-yt2) - (yt3-yt2)*(x-xt2));
	// Test vector T3X and T3T1
	double sign3 = ((xt1-xt3)*(y-yt3) - (yt1-yt3)*(x-xt3));
	if( (sign1 < 0.0)&&(sign2 < 0.0)&&(sign3 < 0.0) )
		return true;
	if( (sign1 > 0.0)&&(sign2 > 0.0)&&(sign3 > 0.0) )
		return true;
	return false;
}

// Segment line intersection P1P2 and P3P4
// -----------------------------------------------------------------------------------------------
bool segmentIntersection(double x1, double y1, double x2, double y2, double x3, double y3, double x4, double y4)
{
	double denominator = (y4-y3)*(x2-x1) - (x4-x3)*(y2-y1);
	if( denominator == 0.0 )
		return false; // The segment are colinear
	double k = ((x4-x3)*(y1-y3) - (y4-y3)*(x1-x3) ) / denominator;
	if( (k<=0.0) || (k>=1.0) ) return false;
	k = ( (x2-x1)*(y1-y3) - (y2-y1)*(x1-x3) ) / denominator;
	if( (k<=0.0) || (k>=1.0) ) return false;
	return true;
}

// -----------------------------------------------------------------------------------------------
bool vertexInSquare(double xs, double ys, double ws, double hs, double xv, double yv)
{
	if ((fabs(xv - xs) < ws) && (fabs(yv - ys) < hs))
		return true;
	else
		return false;
}

// -----------------------------------------------------------------------------------------------
// Automatic mapping of a face (dont remove)
void MapFace( CMesh::CFace *pFace, vector<CVector> &Vertices, float rRatio )
{
	CVector V01 = Vertices[pFace->Corner[1].Vertex] - Vertices[pFace->Corner[0].Vertex];
	CVector V02 = Vertices[pFace->Corner[2].Vertex] - Vertices[pFace->Corner[0].Vertex];
	CVector n = V01 ^ V02;
	n.normalize();
	
	// Quantize the normal

	// Table of unitary vector with relevant direction to map The I vector represent the plane normal
	// and the J,K vector the U,V vector
	CMatrix QuantizationTbl[3]; 
	QuantizationTbl[0].identity();
	QuantizationTbl[1].identity(); QuantizationTbl[1].rotateZ((float)(Pi/2.0));
	QuantizationTbl[2].identity(); QuantizationTbl[2].rotateY((float)(Pi/2.0));

	float fMax = 0.0f;
	int pos = 0;
	for( int i = 0; i < 3; ++i )
	{
		if( fMax < fabsf(QuantizationTbl[i].getI()*n) )
		{
			fMax = fabsf(QuantizationTbl[i].getI()*n);
			pos = i;
		}
	}

	// Map with the i_th vector from the quantization table
	// Projection of the 3 vertices of the triangle on the plane 
	// defined by the quantized vector (as the plane normal) and the origin (as a point in the plane)

	// This is equivalent to a base changement with annulation of the I vector
	CMatrix invMat = QuantizationTbl[pos].inverted();
	CVector newPtinUVBasis = invMat.mulPoint(Vertices[pFace->Corner[0].Vertex]);
	pFace->Corner[0].Uvws[1].U = newPtinUVBasis.y / rRatio;
	pFace->Corner[0].Uvws[1].V = newPtinUVBasis.z / rRatio;
	newPtinUVBasis = invMat.mulPoint(Vertices[pFace->Corner[1].Vertex]);
	pFace->Corner[1].Uvws[1].U = newPtinUVBasis.y / rRatio;
	pFace->Corner[1].Uvws[1].V = newPtinUVBasis.z / rRatio;
	newPtinUVBasis = invMat.mulPoint(Vertices[pFace->Corner[2].Vertex]);
	pFace->Corner[2].Uvws[1].U = newPtinUVBasis.y / rRatio;
	pFace->Corner[2].Uvws[1].V = newPtinUVBasis.z / rRatio;	
}

// -----------------------------------------------------------------------------------------------
CMatrix CMeshLightmapper::getObjectToWorldMatrix( const CMesh::CMeshBuild *pMB, const CMeshBase::CMeshBaseBuild *pMBB )
{
	CMatrix m1;

	m1.identity();
	// T*P
	m1.translate (pMBB->DefaultPos + pMBB->DefaultPivot);
	// R*S*P-1.
	m1.rotate (pMBB->DefaultRotQuat);
	m1.scale (pMBB->DefaultScale);
	m1.translate (-pMBB->DefaultPivot);

	return m1;
}

// -----------------------------------------------------------------------------------------------
float getUVDist( CUV& UV1, CUV& UV2 )
{
	return sqrtf( (UV2.U - UV1.U)*(UV2.U - UV1.U) + (UV2.V - UV1.V)*(UV2.V - UV1.V) );
}

// -----------------------------------------------------------------------------------------------
double calculateTriangleSurface( CVector &p1, CVector &p2, CVector &p3 )
{
	CVector n = ((p2-p1)^(p3-p1));
	return 0.5 * n.norm(); // Half of the norm
}

// -----------------------------------------------------------------------------------------------
void MoveFaceUV1( vector<CMesh::CFace*>::iterator ItFace, sint32 nNbFace, double rOffsU, double rOffsV )
{
	sint32 i,j ;
	for( i = 0; i < nNbFace; ++i )
	{
		CMesh::CFace *pF = (*ItFace);
		for( j = 0; j < 3; ++j )
		{
			pF->Corner[j].Uvws[1].U += (float)rOffsU;
			pF->Corner[j].Uvws[1].V += (float)rOffsV;
		}
		++ItFace;
	}
}

// -----------------------------------------------------------------------------------------------
void MultiplyFaceUV1( vector<CMesh::CFace*>::iterator ItFace, sint32 nNbFace, double rFactor )
{
	sint32 i,j ;
	for( i = 0; i < nNbFace; ++i )
	{
		CMesh::CFace *pF = (*ItFace);
		for( j = 0; j < 3; ++j )
		{
			pF->Corner[j].Uvws[1].U *= (float)rFactor;
			pF->Corner[j].Uvws[1].V *= (float)rFactor;
		}
		++ItFace;
	}
}

// -----------------------------------------------------------------------------------------------
bool PutFaceUV1InLumelCoord( double rRatioLightMap, vector<CVector> &Vertices, 
						    vector<CMesh::CFace*>::iterator ItFace, sint32 nNbFace )
{
	sint32 i, j;
	double SpaceSurf = 0.0, TextureSurf = 0.0;
	vector<CMesh::CFace*>::iterator ItParseI = ItFace;
	for( i = 0; i < nNbFace; ++i )
	{
		CVector p1, p2, p3;
		CMesh::CFace* pF = (*ItParseI);
		p1 = Vertices[pF->Corner[0].Vertex];
		p2 = Vertices[pF->Corner[1].Vertex];
		p3 = Vertices[pF->Corner[2].Vertex];
		SpaceSurf += calculateTriangleSurface( p1, p2, p3 );
		p1.x = pF->Corner[0].Uvws[1].U; p1.y = pF->Corner[0].Uvws[1].V; p1.z = 0.0f;
		p2.x = pF->Corner[1].Uvws[1].U; p2.y = pF->Corner[1].Uvws[1].V; p2.z = 0.0f;
		p3.x = pF->Corner[2].Uvws[1].U; p3.y = pF->Corner[2].Uvws[1].V; p3.z = 0.0f;
		TextureSurf += calculateTriangleSurface( p1, p2, p3 );
		// Next face
		++ItParseI;
	}
	if( TextureSurf < 0.00001 )
		return false;
	double LMTextRatio = sqrt(SpaceSurf / TextureSurf) * (1.0/rRatioLightMap);

	ItParseI = ItFace;
	for( i = 0; i < nNbFace; ++i )
	{
		CMesh::CFace* pF = (*ItParseI);
		for( j = 0; j < 3; ++j ) // Express the UVs in lumel for each corner
		{
			pF->Corner[j].Uvws[1].U *= (float)LMTextRatio;
			pF->Corner[j].Uvws[1].V *= (float)LMTextRatio;
		}
		++ItParseI;
	}
	return true;
}

// -----------------------------------------------------------------------------------------------
void PutFaceUV1InTextureCoord( sint32 TextureSizeX, sint32 TextureSizeY, 
								vector<CMesh::CFace*>::iterator ItFace, sint32 nNbFace )
{
	sint32 i,j;
	for( i = 0; i < nNbFace; ++i )
	{
		for( j = 0; j < 3; ++j )
		{
			CMesh::CFace *pF = *ItFace;
			pF->Corner[j].Uvws[1].U /= (float)TextureSizeX;
			pF->Corner[j].Uvws[1].V /= (float)TextureSizeY;
		}
		// Next face
		++ItFace;
	}
}

// -----------------------------------------------------------------------------------------------
bool IsFaceCoverFace( CMesh::CFace *pF1, CMesh::CFace *pF2 )
{
	sint32 i, j;

	for( j = 0; j < 3; ++j )
	for( i = 0; i < 3; ++i )
		if( segmentIntersection(pF1->Corner[i].Uvws[1].U, pF1->Corner[i].Uvws[1].V, 
								pF1->Corner[(i+1)%3].Uvws[1].U, pF1->Corner[(i+1)%3].Uvws[1].V, 
								pF2->Corner[j].Uvws[1].U, pF2->Corner[j].Uvws[1].V, 
								pF2->Corner[(j+1)%3].Uvws[1].U, pF2->Corner[(j+1)%3].Uvws[1].V ) )
			return true;

	for( i = 0; i < 3; ++i )
		if( isInTriangle(	pF1->Corner[i].Uvws[1].U, pF1->Corner[i].Uvws[1].V, 
							pF2->Corner[0].Uvws[1].U, pF2->Corner[0].Uvws[1].V, 
							pF2->Corner[1].Uvws[1].U, pF2->Corner[1].Uvws[1].V, 
							pF2->Corner[2].Uvws[1].U, pF2->Corner[2].Uvws[1].V ) )
			return true;

	for( i = 0; i < 3; ++i )
		if( isInTriangle(	pF2->Corner[i].Uvws[1].U, pF2->Corner[i].Uvws[1].V, 
							pF1->Corner[0].Uvws[1].U, pF1->Corner[0].Uvws[1].V, 
							pF1->Corner[1].Uvws[1].U, pF1->Corner[1].Uvws[1].V, 
							pF1->Corner[2].Uvws[1].U, pF1->Corner[2].Uvws[1].V ) )
			return true;

	return false;
}

// -----------------------------------------------------------------------------------------------
// The faces of the plane being built, by the cells of their lightmap UV boxes: does one of them
// cover a face (IsFaceCoverFace)? Two faces whose boxes do not meet never cover each other
// (the segments cross, or a vertex lies inside the other face, only within both boxes), so only
// the faces of the cells the face's box meets are tested; the answer is the scan's.
class CPlaneCover
{
public:
	CPlaneCover(const vector<CMesh::CFace *> &faces)
	    : m_Faces(faces)
	    , m_Stamps(faces.size(), 0)
	    , m_Stamp(0)
	{
		m_Boxes.resize(faces.size());
		for (uint32 i = 0; i < faces.size(); ++i)
		{
			CBox &b = m_Boxes[i];
			const CMesh::CFace *f = faces[i];
			b.MinU = b.MaxU = f->Corner[0].Uvws[1].U;
			b.MinV = b.MaxV = f->Corner[0].Uvws[1].V;
			for (uint c = 1; c < 3; ++c)
			{
				b.MinU = std::min(b.MinU, (double)f->Corner[c].Uvws[1].U);
				b.MaxU = std::max(b.MaxU, (double)f->Corner[c].Uvws[1].U);
				b.MinV = std::min(b.MinV, (double)f->Corner[c].Uvws[1].V);
				b.MaxV = std::max(b.MaxV, (double)f->Corner[c].Uvws[1].V);
			}
			// The tests round: a margin keeps the boxes of every pair they may report
			double m = 1e-6 * (fabs(b.MinU) + fabs(b.MaxU) + fabs(b.MinV) + fabs(b.MaxV)) + 1e-9;
			b.MinU -= m;
			b.MaxU += m;
			b.MinV -= m;
			b.MaxV += m;
		}
	}

	void clear()
	{
		m_Cells.clear();
		m_Big.clear();
	}

	void add(uint32 face)
	{
		sint32 x0, x1, y0, y1;
		if (!cells(face, x0, x1, y0, y1))
		{
			m_Big.push_back(face);
			return;
		}
		for (sint32 y = y0; y <= y1; ++y)
			for (sint32 x = x0; x <= x1; ++x)
				m_Cells[cellKey(x, y)].push_back(face);
	}

	// Does a face of the plane cover the face?
	bool covers(uint32 face)
	{
		if (++m_Stamp == 0)
		{
			std::fill(m_Stamps.begin(), m_Stamps.end(), 0);
			m_Stamp = 1;
		}
		for (uint32 i = 0; i < m_Big.size(); ++i)
			if (test(m_Big[i], face))
				return true;
		sint32 x0, x1, y0, y1;
		if (!cells(face, x0, x1, y0, y1))
		{
			// A huge box: every face of the plane
			for (map<uint64, vector<uint32> >::const_iterator it = m_Cells.begin(); it != m_Cells.end(); ++it)
				for (uint32 i = 0; i < it->second.size(); ++i)
					if (test(it->second[i], face))
						return true;
			return false;
		}
		for (sint32 y = y0; y <= y1; ++y)
			for (sint32 x = x0; x <= x1; ++x)
			{
				map<uint64, vector<uint32> >::const_iterator it = m_Cells.find(cellKey(x, y));
				if (it == m_Cells.end())
					continue;
				for (uint32 i = 0; i < it->second.size(); ++i)
					if (test(it->second[i], face))
						return true;
			}
		return false;
	}

private:
	struct CBox
	{
		double MinU, MaxU, MinV, MaxV;
	};
	enum
	{
		CellSize = 16,
		MaxCells = 256
	};

	static uint64 cellKey(sint32 x, sint32 y) { return ((uint64)(uint32)x << 32) | (uint64)(uint32)y; }

	bool cells(uint32 face, sint32 &x0, sint32 &x1, sint32 &y0, sint32 &y1) const
	{
		const CBox &b = m_Boxes[face];
		const double limit = 1e8;
		if (!(fabs(b.MinU) < limit && fabs(b.MaxU) < limit && fabs(b.MinV) < limit && fabs(b.MaxV) < limit))
			return false;
		x0 = (sint32)floor(b.MinU / CellSize);
		x1 = (sint32)floor(b.MaxU / CellSize);
		y0 = (sint32)floor(b.MinV / CellSize);
		y1 = (sint32)floor(b.MaxV / CellSize);
		return (double)(x1 - x0 + 1) * (double)(y1 - y0 + 1) <= MaxCells;
	}

	// IsFaceCoverFace (plane face first, as the scan called it), once per face and query
	bool test(uint32 planeFace, uint32 face)
	{
		if (m_Stamps[planeFace] == m_Stamp)
			return false;
		m_Stamps[planeFace] = m_Stamp;
		const CBox &a = m_Boxes[planeFace], &b = m_Boxes[face];
		if (a.MaxU < b.MinU || b.MaxU < a.MinU || a.MaxV < b.MinV || b.MaxV < a.MinV)
			return false;
		return IsFaceCoverFace(m_Faces[planeFace], m_Faces[face]);
	}

	const vector<CMesh::CFace *> &m_Faces;
	vector<CBox> m_Boxes;
	map<uint64, vector<uint32> > m_Cells;
	vector<uint32> m_Big;
	vector<uint32> m_Stamps;
	uint32 m_Stamp;
};

// -----------------------------------------------------------------------------------------------
// Groups the faces in planes (UV-continuous, non-overlapping charts), breadth first. For each face
// taken from the queue, the original scanned every face after the current plane in position
// order and took the continuous ones (FaceContinuous) that cover no face of the plane, swapping
// each taken face to the end of the plane. Here the same faces are taken in the same order and
// swapped the same way: the continuous ones are found among the faces that share a vertex index
// with it (a face without a common vertex is never continuous), visited in their position order
// (a swap moves only a face the scan has passed), and the cover test asks CPlaneCover.
bool SortFaceByPlane(vector<sint32> &FaceGroup, vector<CMesh::CFace *>::iterator ItFace, sint32 nNbFace, const SLMCalc &ctx)
{
	sint32 j, nGroupNb = 0;
	FaceGroup.resize( nNbFace );
	for( j = 0; j < nNbFace; ++j )
		FaceGroup[j] = 1;

	// Faces by id (their position at the start); positions of the ids and ids at the positions
	vector<CMesh::CFace *> faces(nNbFace);
	vector<sint32> pos(nNbFace), atPos(nNbFace);
	vector<pair<sint32, sint32> > byVertex;
	byVertex.reserve(nNbFace * 3);
	vector<CMesh::CFace *>::iterator ItParse = ItFace;
	for (j = 0; j < nNbFace; ++j, ++ItParse)
	{
		faces[j] = *ItParse;
		pos[j] = j;
		atPos[j] = j;
		for (uint c = 0; c < 3; ++c)
			byVertex.push_back(make_pair((sint32)faces[j]->Corner[c].Vertex, j));
	}
	std::sort(byVertex.begin(), byVertex.end());
	CPlaneCover cover(faces);

	sint32 nCurGrpBeg = 0, nCurGrpEnd = 0; // positions
	sint32 nGroupOffset = 1;
	list<sint32> lifo;
	vector<sint32> candidates;
	for( nGroupOffset = 1; nGroupOffset <= nNbFace; )
	{
		if (ctx.Job->cancelled())
			return false;
		lifo.push_front(atPos[nCurGrpBeg]);
		cover.clear();
		cover.add(atPos[nCurGrpBeg]);
		// Do a complete plane : Graph traversal in width
		while( ! lifo.empty() )
		{
			CMesh::CFace *pFace = faces[lifo.back()];
			lifo.pop_back();

			// The faces from nGroupOffset on that share a vertex with pFace, in position order
			const sint32 nStart = nGroupOffset;
			candidates.clear();
			for (uint c = 0; c < 3; ++c)
			{
				pair<sint32, sint32> key((sint32)pFace->Corner[c].Vertex, -1);
				for (vector<pair<sint32, sint32> >::const_iterator it = std::lower_bound(byVertex.begin(), byVertex.end(), key);
				    it != byVertex.end() && it->first == key.first; ++it)
					if (pos[it->second] >= nStart)
						candidates.push_back(pos[it->second]);
			}
			std::sort(candidates.begin(), candidates.end());
			candidates.erase(std::unique(candidates.begin(), candidates.end()), candidates.end());

			for (uint32 q = 0; q < candidates.size(); ++q)
			{
				const sint32 nPos = candidates[q];
				const sint32 id = atPos[nPos];
				if (FaceContinuous(pFace, faces[id]))
				{
					// Is this face cover other face present in the current group ?
					// The face do not cover other face -> add it to current group
					if (!cover.covers(id))
					{
						lifo.push_front(id);
						++nCurGrpEnd;
						const sint32 other = atPos[nCurGrpEnd];
						atPos[nCurGrpEnd] = id;
						pos[id] = nCurGrpEnd;
						atPos[nPos] = other;
						pos[other] = nPos;
						nGroupOffset += 1;
						FaceGroup[nGroupNb] += 1;
						cover.add(id);
					}
				}
			}
		}
		++nCurGrpEnd;
		nCurGrpBeg = nCurGrpEnd;
		++nGroupNb;
		nGroupOffset += 1;
	}
	FaceGroup.resize( nGroupNb );

	ItParse = ItFace;
	for (j = 0; j < nNbFace; ++j, ++ItParse)
		*ItParse = faces[atPos[j]];
	return true;
}

// -----------------------------------------------------------------------------------------------
void SortPlanesBySurface( vector<SLMPlane*> &planes )
{
	uint32 i, j;

	// No plane (every smoothing group had a mapping problem): planes.size()-1 wraps, and with a
	// 64-bit size the loop below would never end (the 32-bit original left it after 2^32 empty
	// turns, sorting nothing)
	if (planes.empty())
		return;

	for( i = 0; i < planes.size()-1; ++i )
	for( j = i+1; j < planes.size(); ++j )
	{
		if( (planes[i]->w *planes[i]->h) < (planes[j]->w *planes[j]->h) )
		{
			SLMPlane *tmp = planes[i];
			planes[i] = planes[j];
			planes[j] = tmp;
		}
	}
}

// -----------------------------------------------------------------------------------------------
void ModifyLMPlaneWithOverSampling( SLMPlane *pPlane, double rOverSampling, bool bCreateMask )
{
	uint32 i, j;
	vector<CMesh::CFace*>::iterator ItFace = pPlane->faces.begin();
	uint32 nNbFace = pPlane->faces.size();

	pPlane->stretch( rOverSampling );

	MultiplyFaceUV1( ItFace, nNbFace, rOverSampling );

	if( bCreateMask )
	{
		// Reset the mask
		for( j = 0; j < pPlane->w*pPlane->h; ++j )
			pPlane->msk[j] = 0;

		ItFace = pPlane->faces.begin();
		// Recreate the form
		for( i = 0; i < nNbFace; ++i )
		{
			CMesh::CFace *pF = *ItFace;

			TTicks ttTemp3 = CTime::getPerformanceTime();
			pPlane->createFromFace (pF);

			++ItFace;
		}
	}
}

// -----------------------------------------------------------------------------------------------
void PlaceLMPlaneInLMPLane( SLMPlane &Dst, SLMPlane &Src )
{
	TTicks ttTemp = CTime::getPerformanceTime();
	while( true )
	{
		if( ! Src.tryAllPosToPutIn( Dst ) )
		{
			if( ( Dst.w < MAXLIGHTMAPSIZE ) || ( Dst.h < MAXLIGHTMAPSIZE ) )
			{
				if( Dst.w < Dst.h )
					Dst.resize( Dst.w*2, Dst.h );
				else
					Dst.resize( Dst.w, Dst.h*2 );
			}
			else
			{
				// ERROR: we reached the maximum texture size
				break;
			}
		}
		else
		{
			// We found a position
			Src.putIn( Dst );
			break;
		}
	}
}

// -----------------------------------------------------------------------------------------------
CRGBAF LightAVertex(uint8 &rtVal, CVector &pRT, CVector &p, CVector &n,
    vector<sint32> &vLights, vector<SLightBuild> &AllLights,
    CRTWorld &wrt, bool bDoubleSided, bool bRcvShadows, const SLMCalc &ctx)
{
	CRGBAF rgbafRet;
					
	rgbafRet.R = rgbafRet.G = rgbafRet.B = rgbafRet.A = 0.0;
	// Color calculation
	for( uint32 nLight = 0; nLight < vLights.size(); ++nLight )
	{
		SLightBuild &rLight = AllLights[vLights[nLight]];
		CRGBAF lightAmbiCol = CRGBAF(0.0f, 0.0f, 0.0f, 0.0f);
		CRGBAF lightDiffCol = CRGBAF(0.0f, 0.0f, 0.0f, 0.0f);
		CRGBAF lightSpecCol = CRGBAF(0.0f, 0.0f, 0.0f, 0.0f);
		CRGBAF RTFactor = CRGBAF(0.0f, 0.0f, 0.0f, 0.0f);
		float light_intensity = 0.0;

		switch( rLight.Type )
		{
			case SLightBuild::LightAmbient:
				lightAmbiCol.R = rLight.Ambient.R / 255.0f;
				lightAmbiCol.G = rLight.Ambient.G / 255.0f;
				lightAmbiCol.B = rLight.Ambient.B / 255.0f;
				lightAmbiCol.A = rLight.Ambient.A / 255.0f;
				light_intensity = 1.0;
			break;
			case SLightBuild::LightPoint:
			{
				CVector p_light = rLight.Position - p;
				float p_light_distance = p_light.norm();
				if( p_light_distance < rLight.rRadiusMin )
					light_intensity = 1.0f;
				else
				if( p_light_distance > rLight.rRadiusMax )
					light_intensity = 0.0f;
				else
					light_intensity = 1.0f - (p_light_distance-rLight.rRadiusMin)/(rLight.rRadiusMax-rLight.rRadiusMin);
				p_light.normalize();

				if( bDoubleSided && (n*p_light < 0.0f) )
				{
					p_light = -p_light;
				}
				light_intensity *= rLight.rMult;
				lightAmbiCol.R = light_intensity * rLight.Ambient.R / 255.0f;
				lightAmbiCol.G = light_intensity * rLight.Ambient.G / 255.0f;
				lightAmbiCol.B = light_intensity * rLight.Ambient.B / 255.0f;
				lightAmbiCol.A = light_intensity * rLight.Ambient.A / 255.0f;
				light_intensity *= max(0.0f, n*p_light);
				lightDiffCol.R = light_intensity * rLight.Diffuse.R / 255.0f;
				lightDiffCol.G = light_intensity * rLight.Diffuse.G / 255.0f;
				lightDiffCol.B = light_intensity * rLight.Diffuse.B / 255.0f;
				lightDiffCol.A = light_intensity * rLight.Diffuse.A / 255.0f;
			}
			break;
			case SLightBuild::LightDir:
			{	
				CVector p_light = - rLight.Direction;
				p_light.normalize();
				if( bDoubleSided && (n*p_light < 0.0f) )
				{
					p_light = -p_light;
				}
				light_intensity = rLight.rMult;
				lightAmbiCol.R = light_intensity * rLight.Ambient.R / 255.0f;
				lightAmbiCol.G = light_intensity * rLight.Ambient.G / 255.0f;
				lightAmbiCol.B = light_intensity * rLight.Ambient.B / 255.0f;
				lightAmbiCol.A = light_intensity * rLight.Ambient.A / 255.0f;
				light_intensity *= max(0.0f, n*p_light);
				lightDiffCol.R = light_intensity * rLight.Diffuse.R / 255.0f;
				lightDiffCol.G = light_intensity * rLight.Diffuse.G / 255.0f;
				lightDiffCol.B = light_intensity * rLight.Diffuse.B / 255.0f;
				lightDiffCol.A = light_intensity * rLight.Diffuse.A / 255.0f;

			}
			break;
			case SLightBuild::LightSpot:
			{
				CVector p_light = rLight.Position - p;
				float p_light_distance = p_light.norm();
				if( p_light_distance < rLight.rRadiusMin )
					light_intensity = 1.0f;
				else
				if( p_light_distance > rLight.rRadiusMax )
					light_intensity = 0.0f;
				else
					light_intensity = 1.0f - (p_light_distance-rLight.rRadiusMin)/(rLight.rRadiusMax-rLight.rRadiusMin);
				p_light.normalize();

				float ang = acosf( p_light * (-rLight.Direction) );
				if( ang > rLight.rFallof )
					light_intensity = 0.0f;
				else
				if( ang > rLight.rHotspot )
					light_intensity *= 1.0f - (ang-rLight.rHotspot)/(rLight.rFallof-rLight.rHotspot);
				light_intensity *= rLight.rMult;

				if( bDoubleSided && (n*p_light < 0.0f) )
				{
					p_light = -p_light;
				}
				lightAmbiCol.R = light_intensity * rLight.Ambient.R / 255.0f;
				lightAmbiCol.G = light_intensity * rLight.Ambient.G / 255.0f;
				lightAmbiCol.B = light_intensity * rLight.Ambient.B / 255.0f;
				lightAmbiCol.A = light_intensity * rLight.Ambient.A / 255.0f;
				light_intensity *= max(0.0f, n*p_light);
				lightDiffCol.R = light_intensity * rLight.Diffuse.R / 255.0f;
				lightDiffCol.G = light_intensity * rLight.Diffuse.G / 255.0f;
				lightDiffCol.B = light_intensity * rLight.Diffuse.B / 255.0f;
				lightDiffCol.A = light_intensity * rLight.Diffuse.A / 255.0f;

				// Apply projected image if some
			    if ((rLight.ProjBitmap->getHeight() != 0) && (light_intensity > 0.0f))
			    {
					// Make the plane where the texture is
					CPlane plane; // Projection plane
					CVector ori = rLight.Position + rLight.mProj.getK();
					CVector norm = rLight.mProj.getK();
					plane.make( norm, ori );
					CVector inter = plane.intersect( rLight.Position, p );
					// Intersection conversion in i,j coordinate system with ori as origin
					//float dotSize = gOptions.rLumelSize * (rLight.Position-inter).norm() / (rLight.Position-p).norm();
					float x = -(inter-ori)*rLight.mProj.getI();
					float y = (inter-ori)*rLight.mProj.getJ();
					// Normalization x [-tan(fallof),tan(fallof)] -> [0,1]
					x = ((x / tanf( rLight.rFallof ))+1.0f)/2.0f;
					y = ((y / tanf( rLight.rFallof ))+1.0f)/2.0f;

				    CRGBAF col = rLight.ProjBitmap->getColor(x, y);
				    lightDiffCol.R *= col.R;
					lightDiffCol.G *= col.G;
					lightDiffCol.B *= col.B;
					lightDiffCol.A *= col.A;
				}
			}
			break;
			default:
			break;
		}
		if( light_intensity > 0.0f )
		{
			if (bRcvShadows && rLight.bCastShadow && ctx.Options.bShadow)
				RTFactor = wrt.raytrace(pRT, vLights[nLight], rtVal, ctx.Options.nExportLighting == 1);
			else
				RTFactor = CRGBAF(1.0f, 1.0f, 1.0f, 1.0f);
		}
		
		rgbafRet.R += lightAmbiCol.R + lightDiffCol.R * RTFactor.R;
		if( rgbafRet.R > 2.0f ) rgbafRet.R = 2.0;
		rgbafRet.G += lightAmbiCol.G + lightDiffCol.G * RTFactor.G;
		if( rgbafRet.G > 2.0f ) rgbafRet.G = 2.0;
		rgbafRet.B += lightAmbiCol.B + lightDiffCol.B * RTFactor.B;
		if( rgbafRet.B > 2.0f ) rgbafRet.B = 2.0;
		rgbafRet.A += lightAmbiCol.A + lightDiffCol.A * RTFactor.A;
		if( rgbafRet.A > 2.0f ) rgbafRet.A = 2.0;
	}
	return rgbafRet;
}

// -----------------------------------------------------------------------------------------------
bool segmentIntersectBSphere( CVector &p1, CVector &p2, CBSphere &bs )
{
	// Is one point is in the sphere ?
	CVector r = bs.Center - p1;
	float f;
	if( r.norm() <= bs.Radius )
		return true;
	r = bs.Center - p2;
	if( r.norm() <= bs.Radius )
		return true;
	// Is the orthogonal projection of the center on the segment is in the sphere ?
	r = p2 - p1;
	f = r.norm();
	f = ( r * (bs.Center - p1) ) / ( f * f );
	if( ( f >= 0.0 ) && ( f <= 1.0 ) )
	{
		r = bs.Center - (p1 + r*f);
		if( r.norm() <= bs.Radius )
			return true;
	}
	return false;
}

// -----------------------------------------------------------------------------------------------
bool FirstLight(CMesh::CMeshBuild *pMB, const CMeshBase::CMeshBaseBuild *pMBB, SLMPlane &Plane, vector<CVector> &vVertices,
    CMatrix &ToWorldMat, vector<sint32> &vLights, vector<SLightBuild> &AllLights,
    uint32 nLayerNb, CRTWorld &wrt, const SLMCalc &ctx)
{
	// Fill interiors
	vector<CMesh::CFace*>::iterator ItFace = Plane.faces.begin();
	uint32 nNbFace = Plane.faces.size();
	uint32 i;
	sint32 j, k;
	double rMinU = 1000000.0, rMaxU = -1000000.0, rMinV = 1000000.0, rMaxV = -1000000.0;
	sint32 nPosMinU, nPosMaxU, nPosMinV, nPosMaxV;
	CMesh::CFace *pF;
	SGradient g;
	
	for( i = 0; i < Plane.w*Plane.h; ++i )
		if( Plane.msk[i] != 0 )
			Plane.msk[i] = 1;

	for( i = 0; i < nNbFace; ++i )
	{
		if (ctx.Job->cancelled())
			return false;

		pF = *ItFace;

		bool doubleSided = pMBB->Materials[pF->MaterialId].getDoubleSided();
		CRGBA matDiff = pMBB->Materials[pF->MaterialId].getDiffuse();
		
		// Select bounding square of the triangle
		for( j = 0; j < 3; ++j )
		{
			if( rMinU > pF->Corner[j].Uvws[1].U ) rMinU = pF->Corner[j].Uvws[1].U;
			if( rMaxU < pF->Corner[j].Uvws[1].U ) rMaxU = pF->Corner[j].Uvws[1].U;
			if( rMinV > pF->Corner[j].Uvws[1].V ) rMinV = pF->Corner[j].Uvws[1].V;
			if( rMaxV < pF->Corner[j].Uvws[1].V ) rMaxV = pF->Corner[j].Uvws[1].V;
		}
		nPosMaxU = ((sint32)floor( rMaxU + 0.5 ));
		nPosMaxV = ((sint32)floor( rMaxV + 0.5 ));
		nPosMinU = ((sint32)floor( rMinU - 0.5 ));
		nPosMinV = ((sint32)floor( rMinV - 0.5 ));

		CVector n1 = ToWorldMat.mulVector( pF->Corner[0].Normal );
		CVector n2 = ToWorldMat.mulVector( pF->Corner[1].Normal );
		CVector n3 = ToWorldMat.mulVector( pF->Corner[2].Normal );
	
		g.init( pF, vVertices, n1, n2, n3 );

		// Process all the interior
		for( k = nPosMinV; k <= nPosMaxV; ++k )
		for( j = nPosMinU; j <= nPosMaxU; ++j )
		if( Plane.msk[j-Plane.x + (k-Plane.y)*Plane.w] == 1 )
		{
			if( isInTriangleOrEdge( j+0.5, k+0.5,
									pF->Corner[0].Uvws[1].U, pF->Corner[0].Uvws[1].V,
									pF->Corner[1].Uvws[1].U, pF->Corner[1].Uvws[1].V,
									pF->Corner[2].Uvws[1].U, pF->Corner[2].Uvws[1].V ) )
			{
				CVector p = g.getInterpolatedVertex( j+0.5, k+0.5);
				CVector n = g.getInterpolatedNormal( j+0.5, k+0.5);
				CRGBAF vl = g.getInterpolatedColor( j+0.5, k+0.5);
				uint8 rtVal = Plane.ray[j-Plane.x + (k-Plane.y)*Plane.w];
				CRGBAF col = LightAVertex(rtVal, p, p, n, vLights, AllLights, wrt, doubleSided, ctx.RcvShadows, ctx);
				Plane.ray[j-Plane.x + (k-Plane.y)*Plane.w] = rtVal;
				Plane.col[j-Plane.x + (k-Plane.y)*Plane.w+Plane.w*Plane.h*nLayerNb].R = col.R*(vl.R/255.0f)*(matDiff.R/255.0f);
				Plane.col[j-Plane.x + (k-Plane.y)*Plane.w+Plane.w*Plane.h*nLayerNb].G = col.G*(vl.G/255.0f)*(matDiff.G/255.0f);
				Plane.col[j-Plane.x + (k-Plane.y)*Plane.w+Plane.w*Plane.h*nLayerNb].B = col.B*(vl.B/255.0f)*(matDiff.B/255.0f);
				Plane.col[j-Plane.x + (k-Plane.y)*Plane.w+Plane.w*Plane.h*nLayerNb].A = 1.0f;
				// Darken the plane to indicate pixel is calculated
				Plane.msk[j-Plane.x + (k-Plane.y)*Plane.w] = 2;
			}
		}
		// Next Face
		++ItFace;
	}
	return true;
}

// -----------------------------------------------------------------------------------------------
// The faces continuous with each face of the planes of a SecondLight call (FaceContinuous with
// its UV and normal tests, the face first as SecondLight calls it): how many of its own plane,
// and those of the other planes in the order of SecondLight's loops (planes, then faces). They
// do not depend on the lumel: SecondLight searched them again at each border lumel of the face.
// A face without a common vertex is never continuous: the candidates share a vertex index.
class CFaceLinks
{
public:
	struct CLink
	{
		uint32 Plane;
		uint32 Face;
		bool operator<(const CLink &o) const { return Plane != o.Plane ? Plane < o.Plane : Face < o.Face; }
		bool operator==(const CLink &o) const { return Plane == o.Plane && Face == o.Face; }
	};
	struct CLinks
	{
		bool Done;
		uint32 OwnCount;
		vector<CLink> Others;
		CLinks()
		    : Done(false)
		    , OwnCount(0)
		{
		}
	};

	CFaceLinks(vector<SLMPlane *>::iterator itPlanes, uint32 nbPlanes)
	    : m_Planes(itPlanes)
	{
		m_Links.resize(nbPlanes);
		for (uint32 p = 0; p < nbPlanes; ++p)
		{
			const SLMPlane *plane = *(m_Planes + p);
			m_Links[p].resize(plane->faces.size());
			for (uint32 f = 0; f < plane->faces.size(); ++f)
				for (uint32 c = 0; c < 3; ++c)
				{
					CVertexRef ref;
					ref.Vertex = plane->faces[f]->Corner[c].Vertex;
					ref.Link.Plane = p;
					ref.Link.Face = f;
					m_ByVertex.push_back(ref);
				}
		}
		std::sort(m_ByVertex.begin(), m_ByVertex.end());
	}

	const CLinks &get(uint32 plane, uint32 face)
	{
		CLinks &links = m_Links[plane][face];
		if (links.Done)
			return links;
		links.Done = true;
		CMesh::CFace *pF1 = (*(m_Planes + plane))->faces[face];
		m_Candidates.clear();
		for (uint32 c = 0; c < 3; ++c)
		{
			CVertexRef key;
			key.Vertex = pF1->Corner[c].Vertex;
			key.Link.Plane = 0;
			key.Link.Face = 0;
			for (vector<CVertexRef>::const_iterator it = std::lower_bound(m_ByVertex.begin(), m_ByVertex.end(), key);
			    it != m_ByVertex.end() && it->Vertex == key.Vertex; ++it)
				m_Candidates.push_back(it->Link);
		}
		std::sort(m_Candidates.begin(), m_Candidates.end());
		m_Candidates.erase(std::unique(m_Candidates.begin(), m_Candidates.end()), m_Candidates.end());
		for (uint32 i = 0; i < m_Candidates.size(); ++i)
		{
			const CLink &l = m_Candidates[i];
			CMesh::CFace *pF2 = (*(m_Planes + l.Plane))->faces[l.Face];
			if (l.Plane == plane)
			{
				if (l.Face != face && FaceContinuous(pF1, pF2))
					++links.OwnCount;
			}
			else if (FaceContinuous(pF1, pF2))
			{
				links.Others.push_back(l);
			}
		}
		return links;
	}

private:
	struct CVertexRef
	{
		sint32 Vertex;
		CLink Link;
		bool operator<(const CVertexRef &o) const { return Vertex != o.Vertex ? Vertex < o.Vertex : Link < o.Link; }
	};
	vector<SLMPlane *>::iterator m_Planes;
	vector<vector<CLinks> > m_Links;
	vector<CVertexRef> m_ByVertex;
	vector<CLink> m_Candidates;
};

// -----------------------------------------------------------------------------------------------
bool SecondLight(CMesh::CMeshBuild *pMB, const CMeshBase::CMeshBaseBuild *pMBB,
    vector<SLMPlane *>::iterator ItPlanes, uint32 nNbPlanes,
    vector<CVector> &vVertices, CMatrix &ToWorldMat,
    vector<sint32> &vLights, vector<SLightBuild> &AllLights,
    uint32 nLayerNb, CRTWorld &wrt, const SLMCalc &ctx)
{
	// Fill interiors
	uint32 nPlanes1;
	CFaceLinks links(ItPlanes, nNbPlanes);

	vector<SLMPlane*>::iterator ItPlanes1 = ItPlanes;
	for( nPlanes1 = 0; nPlanes1 < nNbPlanes; ++nPlanes1 )
	{
		uint32 i;
		sint32 j, k;
		sint32 nPosMinU, nPosMaxU, nPosMinV, nPosMaxV;
		SGradient g;
		
		SLMPlane *pP1 = *ItPlanes1;
		vector<CMesh::CFace*>::iterator ItParseI = pP1->faces.begin();
		uint32 nNbFace1 = pP1->faces.size();
		for( i = 0; i < nNbFace1; ++i )
		{
			if (ctx.Job->cancelled())
				return false;

			CMesh::CFace *pF1 = *ItParseI;
			double rMinU = 1000000.0, rMaxU = -1000000.0, rMinV = 1000000.0, rMaxV = -1000000.0;
			bool doubleSided = pMBB->Materials[pF1->MaterialId].getDoubleSided();
			CRGBA matDiff = pMBB->Materials[pF1->MaterialId].getDiffuse();

			// Select bounding square of the triangle
			for( j = 0; j < 3; ++j )
			{
				if( rMinU > pF1->Corner[j].Uvws[1].U ) rMinU = pF1->Corner[j].Uvws[1].U;
				if( rMaxU < pF1->Corner[j].Uvws[1].U ) rMaxU = pF1->Corner[j].Uvws[1].U;
				if( rMinV > pF1->Corner[j].Uvws[1].V ) rMinV = pF1->Corner[j].Uvws[1].V;
				if( rMaxV < pF1->Corner[j].Uvws[1].V ) rMaxV = pF1->Corner[j].Uvws[1].V;
			}
			nPosMaxU = ((sint32)floor( rMaxU + 0.5 ));
			nPosMaxV = ((sint32)floor( rMaxV + 0.5 ));
			nPosMinU = ((sint32)floor( rMinU - 0.5 ));
			nPosMinV = ((sint32)floor( rMinV - 0.5 ));

			CVector n1 = ToWorldMat.mulVector( pF1->Corner[0].Normal );
			CVector n2 = ToWorldMat.mulVector( pF1->Corner[1].Normal );
			CVector n3 = ToWorldMat.mulVector( pF1->Corner[2].Normal );
	
			g.init( pF1, vVertices, n1, n2, n3 );

			double	lumx1 = pF1->Corner[0].Uvws[1].U, lumy1 = pF1->Corner[0].Uvws[1].V, 
					lumx2 = pF1->Corner[1].Uvws[1].U, lumy2 = pF1->Corner[1].Uvws[1].V, 
					lumx3 = pF1->Corner[2].Uvws[1].U, lumy3 = pF1->Corner[2].Uvws[1].V;

			// Process all the exterior and try to link with other planes
			for( k = nPosMinV; k < nPosMaxV; ++k )
			for( j = nPosMinU; j < nPosMaxU; ++j )
			if( ( pP1->msk[j-pP1->x   + (k-pP1->y)*pP1->w]   == 1 ) ||
				( pP1->msk[1+j-pP1->x + (k-pP1->y)*pP1->w]   == 1 ) ||
				( pP1->msk[1+j-pP1->x + (1+k-pP1->y)*pP1->w] == 1 ) ||
				( pP1->msk[j-pP1->x   + (1+k-pP1->y)*pP1->w] == 1 ) )
			if( segmentIntersection(j+0.5, k+0.5, j+1.5, k+0.5, lumx1, lumy1, lumx2, lumy2) ||
				segmentIntersection(j+0.5, k+0.5, j+1.5, k+0.5, lumx2, lumy2, lumx3, lumy3) ||
				segmentIntersection(j+0.5, k+0.5, j+1.5, k+0.5, lumx3, lumy3, lumx1, lumy1) ||
	
				segmentIntersection(j+0.5, k+0.5, j+0.5, k+1.5, lumx1, lumy1, lumx2, lumy2) ||
				segmentIntersection(j+0.5, k+0.5, j+0.5, k+1.5, lumx2, lumy2, lumx3, lumy3) ||
				segmentIntersection(j+0.5, k+0.5, j+0.5, k+1.5, lumx3, lumy3, lumx1, lumy1) ||
	
				segmentIntersection(j+1.5, k+1.5, j+1.5, k+0.5, lumx1, lumy1, lumx2, lumy2) ||
				segmentIntersection(j+1.5, k+1.5, j+1.5, k+0.5, lumx2, lumy2, lumx3, lumy3) ||
				segmentIntersection(j+1.5, k+1.5, j+1.5, k+0.5, lumx3, lumy3, lumx1, lumy1) ||
	
				segmentIntersection(j+1.5, k+1.5, j+0.5, k+1.5, lumx1, lumy1, lumx2, lumy2) ||
				segmentIntersection(j+1.5, k+1.5, j+0.5, k+1.5, lumx2, lumy2, lumx3, lumy3) ||
				segmentIntersection(j+1.5, k+1.5, j+0.5, k+1.5, lumx3, lumy3, lumx1, lumy1) ||

				vertexInSquare(j+0.5, k+0.5, 1.0, 1.0, lumx1, lumy1) || 
				vertexInSquare(j+0.5, k+0.5, 1.0, 1.0, lumx2, lumy2) || 
				vertexInSquare(j+0.5, k+0.5, 1.0, 1.0, lumx3, lumy3)							)

			{
				// If all segment of the current face are linked with a face in this plane, no need to continue
				const CFaceLinks::CLinks &faceLinks = links.get(nPlanes1, i);
				if (faceLinks.OwnCount >= 3)
					continue;
				// Get the face on the other plane with a common segment
				for (uint32 q = 0; q < faceLinks.Others.size(); ++q)
				{
					SLMPlane *pP2 = *(ItPlanes + faceLinks.Others[q].Plane);
					{
						{
							for( uint32 o = 0; o < 4; ++o )
							{
								sint32 nAbsX = j + (o/2), nAbsY = k + (o%2);
								// Is it a pixel to treat and pixel in the 2nd plane
								if( ( pP1->msk[nAbsX-pP1->x + (nAbsY-pP1->y)*pP1->w] == 1 ) &&
									(nAbsX >= pP2->x) && (nAbsX < (pP2->x+(sint32)pP2->w) ) &&
									(nAbsY >= pP2->y) && (nAbsY < (pP2->y+(sint32)pP2->h) ) )
								{
									// Is it an interior calculated pixel ?
									if( pP2->msk[nAbsX-pP2->x + (nAbsY-pP2->y)*pP2->w] == 2 )
									{ // Yes -> ok so get it
										pP1->col[nAbsX-pP1->x + (nAbsY-pP1->y)*pP1->w+pP1->w*pP1->h*nLayerNb] = 
											pP2->col[nAbsX-pP2->x + (nAbsY-pP2->y)*pP2->w+pP2->w*pP2->h*nLayerNb];
										pP1->msk[nAbsX-pP1->x + (nAbsY-pP1->y)*pP1->w] = 3;
										pP1->ray[nAbsX-pP1->x + (nAbsY-pP1->y)*pP1->w] = 
											pP2->ray[nAbsX-pP2->x + (nAbsY-pP2->y)*pP2->w];
									}
									else
									if( pP2->msk[nAbsX-pP2->x + (nAbsY-pP2->y)*pP2->w] == 1 )
									{ // No -> Add extrapolated value
										CVector iv = g.getInterpolatedVertex( ((double)nAbsX)+0.5, ((double)nAbsY)+0.5);
										CVector in = g.getInterpolatedNormal( ((double)nAbsX)+0.5, ((double)nAbsY)+0.5);
										CRGBAF vl = g.getInterpolatedColor( j+0.5, k+0.5);
										CVector rv = g.getInterpolatedVertexInFace( ((double)nAbsX)+0.5, ((double)nAbsY)+0.5, pF1 );
										uint8 rtVal = pP2->ray[nAbsX-pP2->x + (nAbsY-pP2->y)*pP2->w];
										CRGBAF col = LightAVertex(rtVal, rv, iv, in, vLights, AllLights, wrt, doubleSided, ctx.RcvShadows, ctx);
										pP2->ray[nAbsX-pP2->x + (nAbsY-pP2->y)*pP2->w] = rtVal;
										//float f = 1.0f;
										pP2->col[nAbsX-pP2->x + (nAbsY-pP2->y)*pP2->w+pP2->w*pP2->h*nLayerNb].R += col.R*(vl.R/255.0f)*(matDiff.R/255.0f);
										pP2->col[nAbsX-pP2->x + (nAbsY-pP2->y)*pP2->w+pP2->w*pP2->h*nLayerNb].G += col.G*(vl.G/255.0f)*(matDiff.G/255.0f);
										pP2->col[nAbsX-pP2->x + (nAbsY-pP2->y)*pP2->w+pP2->w*pP2->h*nLayerNb].B += col.B*(vl.B/255.0f)*(matDiff.B/255.0f);
										pP2->col[nAbsX-pP2->x + (nAbsY-pP2->y)*pP2->w+pP2->w*pP2->h*nLayerNb].A += 1.0f;
									}
								}
							}
						}
					}
				}

				for( sint32 o = 0; o < 4; ++o )
				{
					sint32 nAbsX = j + (o/2), nAbsY = k + (o%2);
					if( pP1->msk[nAbsX-pP1->x + (nAbsY-pP1->y)*pP1->w] == 1 )
					{
						CVector iv = g.getInterpolatedVertex( ((double)nAbsX)+0.5, ((double)nAbsY)+0.5);
						CVector in = g.getInterpolatedNormal( ((double)nAbsX)+0.5, ((double)nAbsY)+0.5);
						CRGBAF vl = g.getInterpolatedColor( j+0.5, k+0.5);
						CVector rv = g.getInterpolatedVertexInFace( ((double)nAbsX)+0.5, ((double)nAbsY)+0.5, pF1 );
						uint8 rtVal = pP1->ray[nAbsX-pP1->x + (nAbsY-pP1->y)*pP1->w];
						CRGBAF col = LightAVertex(rtVal, rv, iv, in, vLights, AllLights, wrt, doubleSided, ctx.RcvShadows, ctx);
						pP1->ray[nAbsX-pP1->x + (nAbsY-pP1->y)*pP1->w] = rtVal;
						//float f = 1.0f;
						pP1->col[nAbsX-pP1->x + (nAbsY-pP1->y)*pP1->w+pP1->w*pP1->h*nLayerNb].R += col.R*(vl.R/255.0f)*(matDiff.R/255.0f);
						pP1->col[nAbsX-pP1->x + (nAbsY-pP1->y)*pP1->w+pP1->w*pP1->h*nLayerNb].G += col.G*(vl.G/255.0f)*(matDiff.G/255.0f);
						pP1->col[nAbsX-pP1->x + (nAbsY-pP1->y)*pP1->w+pP1->w*pP1->h*nLayerNb].B += col.B*(vl.B/255.0f)*(matDiff.B/255.0f);
						pP1->col[nAbsX-pP1->x + (nAbsY-pP1->y)*pP1->w+pP1->w*pP1->h*nLayerNb].A += 1.0f;
					}
				}
			}
			// Next Face
			++ItParseI;
		}
		++ItPlanes1;
	}
	// All planes are done so now we have to average the value of lumels grouping severals normals
	ItPlanes1 = ItPlanes;
	for( nPlanes1 = 0; nPlanes1 < nNbPlanes; ++nPlanes1 )
	{
		uint32 j, k;
		SLMPlane *pP1 = *ItPlanes1;
		
		for( k = 0; k < pP1->h; ++k )
		for( j = 0; j < pP1->w; ++j )
		{
			if( pP1->msk[j+k*pP1->w] == 1 )
			{
				sint32 nNbNormals = (sint32)pP1->col[j + k*pP1->w+pP1->w*pP1->h*nLayerNb].A;

				// Avoid divid by zero
				if (nNbNormals)
				{
					pP1->col[j + k*pP1->w+pP1->w*pP1->h*nLayerNb].R /= nNbNormals;
					pP1->col[j + k*pP1->w+pP1->w*pP1->h*nLayerNb].G /= nNbNormals;
					pP1->col[j + k*pP1->w+pP1->w*pP1->h*nLayerNb].B /= nNbNormals;
				}
				pP1->col[j + k*pP1->w+pP1->w*pP1->h*nLayerNb].A = 1.0f;
				pP1->msk[j + k*pP1->w] = 4;
			}
		}
		++ItPlanes1;
	}
	return true;
}

// -----------------------------------------------------------------------------------------------
bool isAllFaceMapped( vector<CMesh::CFace*>::iterator ItFace, sint32 nNbFaces )
{
	sint32 i, j;

	vector<CMesh::CFace*>::iterator ItParseI = ItFace;
	for( i = 0; i < nNbFaces; ++i )
	{
		CMesh::CFace *pF = *ItParseI;
		for( j = 0; j < 3; ++j )
		{
			if( (fabsf(pF->Corner[j].Uvws[1].U) > 64.0) || 
				(fabsf(pF->Corner[j].Uvws[1].V) > 64.0) )
				return false;
		}
		++ItParseI;
	}
	double TextureSurf = 0.0f;
	ItParseI = ItFace;
	for( i = 0; i < nNbFaces; ++i )
	{
		CMesh::CFace *pF = *ItParseI;
		CVector p1, p2, p3;
		p1.x = pF->Corner[0].Uvws[1].U; p1.y = pF->Corner[0].Uvws[1].V; p1.z = 0.0f;
		p2.x = pF->Corner[1].Uvws[1].U; p2.y = pF->Corner[1].Uvws[1].V; p2.z = 0.0f;
		p3.x = pF->Corner[2].Uvws[1].U; p3.y = pF->Corner[2].Uvws[1].V; p3.z = 0.0f;
		TextureSurf += calculateTriangleSurface( p1, p2, p3 );
		++ItParseI;
	}
	if( fabs(TextureSurf) < 0.000001 )
		return false;
	return true;
}

// -----------------------------------------------------------------------------------------------
CAABBox getMeshBBox(const CMesh::CMeshBuild &rMB, const CMeshBase::CMeshBaseBuild &rMBB, bool bNeedToTransform, const SLMCalc &ctx)
{
	CAABBox meshBox;
	if( bNeedToTransform )
	{
		CMatrix MBMatrix = CMeshLightmapper::getObjectToWorldMatrix (&rMB, &rMBB);
		MBMatrix.movePos(-ctx.GlobalPos);

		for( uint32 j = 0; j < rMB.Vertices.size(); ++j )
			if( j == 0 )
				meshBox.setCenter( MBMatrix * rMB.Vertices[j] );
			else
				meshBox.extend( MBMatrix * rMB.Vertices[j] );
	}
	else
	{
		for( uint32 j = 0; j < rMB.Vertices.size(); ++j )
			if( j == 0 )
				meshBox.setCenter( rMB.Vertices[j] );
			else
				meshBox.extend( rMB.Vertices[j] );
	}
	return meshBox;
}

// -----------------------------------------------------------------------------------------------
CAABBox getLightBBox( CVector &vPos, float rRadius )
{
	CAABBox lightBox;
	lightBox.setCenter( vPos );
	lightBox.extend( vPos - CVector(rRadius,0,0) );
	lightBox.extend( vPos + CVector(rRadius,0,0) );
	lightBox.extend( vPos - CVector(0,rRadius,0) );
	lightBox.extend( vPos + CVector(0,rRadius,0) );
	lightBox.extend( vPos - CVector(0,0,rRadius) );
	lightBox.extend( vPos + CVector(0,0,rRadius) );
	return lightBox;
}

// -----------------------------------------------------------------------------------------------
bool isLightCanCastShadowOnBox( SLightBuild &rSLB, CAABBox &b )
{
	switch( rSLB.Type )
	{
		case SLightBuild::LightAmbient: // No need an ambient light...
			// No ambient handled for the moment
		break;
		case SLightBuild::LightSpot: // For the moment spot like point
		case SLightBuild::LightPoint:
		{
			CAABBox lightBox = getLightBBox( rSLB.Position, rSLB.rRadiusMax );
			if( lightBox.intersect( b ) )
				return true;

			if( b.include( lightBox.getMin() ) )
				return true;

			if( lightBox.include( b.getMin() ) )
				return true;
		}
		break;
		case SLightBuild::LightDir:
			// Attenuation not handled (ask cyril later)
		break;
	}
	return false;
}

// -----------------------------------------------------------------------------------------------
bool isInteractionLightMesh( SLightBuild &rSLB, CAABBox &meshBox)
{
	if (rSLB.Type == SLightBuild::LightAmbient)
		return true;

	if (rSLB.Type == SLightBuild::LightDir)
	{
		// Construct acceleration for a dir light to not select all nodes in scene
		rSLB.rDirRadius = meshBox.getHalfSize().norm();
		rSLB.Position = meshBox.getCenter();
		return true;
	}
	return isLightCanCastShadowOnBox( rSLB, meshBox );
}

// -----------------------------------------------------------------------------------------------
bool isInteractionLightMesh(SLightBuild &rSLB, const CMesh::CMeshBuild &rMB, const CMeshBase::CMeshBaseBuild &rMBB, const SLMCalc &ctx)
{
	CAABBox		meshBox;

	meshBox = getMeshBBox(rMB, rMBB, true, ctx);

	return isInteractionLightMesh(rSLB, meshBox);
}


// -----------------------------------------------------------------------------------------------
// Get all lights that can cast shadows on the current mesh
void getLightInteract(CMesh::CMeshBuild *pMB, const CMeshBase::CMeshBaseBuild *pMBB, vector<SLightBuild> &AllLights, vector<vector<sint32> > &vvLights, const SLMCalc &ctx)
{
	uint32 nNbGroup = 0;
	vector<sint32> vlbTmp;
	uint32 i, j;

	for( i = 0; i < AllLights.size(); ++i )
	{
		if (isInteractionLightMesh(AllLights[i], *pMB, *pMBB, ctx))
		{
			// Is the light name already exist
			for( j = 0; j < nNbGroup; ++j )
				if ((AllLights[vvLights[j].operator[](0)].Src->AnimatedLight == AllLights[i].Src->AnimatedLight) && (AllLights[vvLights[j].operator[](0)].LightGroup == AllLights[i].LightGroup))
					break;

			// The light name does not exist create a new group
			if ( j == nNbGroup )
			{
				vvLights.push_back( vlbTmp ); // Static lighting
				vvLights[nNbGroup].push_back( i );
				++nNbGroup;
			}
			else
			{
				vvLights[j].push_back( i );
			}
		}
	}
}

// -----------------------------------------------------------------------------------------------
void CMeshLightmapper::convertToWorldCoordinate (CMesh::CMeshBuild *pMB, CMeshBase::CMeshBaseBuild *pMBB, const CVector &translation)
{
	uint32 j, k;
	CMatrix MBMatrix = CMeshLightmapper::getObjectToWorldMatrix (pMB, pMBB);
	MBMatrix.movePos (translation);
	// Update vertices
	for( j = 0; j < pMB->Vertices.size(); ++j )
		pMB->Vertices[j] = MBMatrix * pMB->Vertices[j];
	// Update normals
	MBMatrix.invert();
	MBMatrix.transpose();
	for( j = 0; j < pMB->Faces.size(); ++j )
		for( k = 0; k < 3 ; ++k )
			pMB->Faces[j].Corner[k].Normal = 
								MBMatrix.mulVector( pMB->Faces[j].Corner[k].Normal );
}

// -----------------------------------------------------------------------------------------------
// Is the box b1 can cast shadow on the box b2 with the light l ?
bool isBoxCanCastShadowOnBoxWithLight( CAABBox &b1, CAABBox &b2, SLightBuild &l )
{
	// if the light is included in the box b2
	return isLightCanCastShadowOnBox( l, b1 );
}

// -----------------------------------------------------------------------------------------------
static void supprLightNoInteractOne(vector<SLightBuild> &vLights, const CMesh::CMeshBuild *pMB, const CMeshBase::CMeshBaseBuild *pMBB, const string &nodeName, const SLMCalc &ctx)
{
	uint32 i;

	// temp result
	vector<SLightBuild> result;
	result.reserve(vLights.size());

	// build the bb of the shape only one time
	CAABBox		meshBox;
	meshBox = getMeshBBox(*pMB, *pMBB, true, ctx);

	// for all lights
	for( i = 0; i < vLights.size(); ++i )
	{
		bool bInteract = false;

		if (vLights[i].Src->setExclusion.find(nodeName) != vLights[i].Src->setExclusion.end())
		{
			bInteract = false;
		}
		else
		{
			if( isInteractionLightMesh( vLights[i], meshBox) )
			{
				bInteract = true;			
			}
		}
		if( bInteract )
		{
			result.push_back(vLights[i]);
		}
	}

	// copy result
	vLights= result;
}

// -----------------------------------------------------------------------------------------------
// Add information for ont mesh to reference all the lights that interact with him
static void addLightInfo(CMeshBase::CMeshBaseBuild *pMBB, const string &animatedLight, uint lightGroup, uint8 nMatNb, uint8 nStageNb)
{
	/* Search in the light mesh info the good light group. Add the material stage if it exists. 
	 * Else, add a new entry in the light group. */

	const uint count = pMBB->LightInfoMap.size ();
	uint i;
	for (i=0; i<count; i++)
	{
		CMeshBase::CLightMapInfoList &info = pMBB->LightInfoMap[i];
		if ( (info.AnimatedLight == animatedLight) && (info.LightGroup == lightGroup) )
		{
			// This one, append the material stage
			CMeshBase::CLightMapInfoList::CMatStage temp;
			temp.MatId = nMatNb;
			temp.StageId = nStageNb;
			info.StageList.push_back (temp);
			break;
		}
	}
	
	// Not found ?
	if (i == count)
	{
		// Add a new entry

		CMeshBase::CLightMapInfoList info;
		info.LightGroup = lightGroup;
		info.AnimatedLight = animatedLight;
		CMeshBase::CLightMapInfoList::CMatStage temp;
		temp.MatId = nMatNb;
		temp.StageId = nStageNb;
		info.StageList.push_back (temp);
		pMBB->LightInfoMap.push_back (info);
	}
}

// -----------------------------------------------------------------------------------------------
// -----------------------------------------------------------------------------------------------
// -----------------------------------------------------------------------------------------------
// -----------------------------------------------------------------------------------------------

// In : set of faces
// Out : planes
/*
void computeSetOfFaces (vector<SLMPlane*>&planes, )
*/

// Object that touch the reference object
struct SSurObj
{
	CMesh::CMeshBuild *pMB;
	CMeshBase::CMeshBaseBuild *pMBB;
	vector<CMesh::CFace*> faces;
};

// Get the objects next to one
/*
void sans_majuscule_au_debut_LinkToObjectAround (CMesh::CMeshBuild *pMB, CMeshBase::CMeshBaseBuild *pMBB, 
												 vector<CVector>& vertices,
												 SWorldRT& wrt)
{
	CAABBox ref = getMeshBBox (*pMB, *pMBB, true);
	vector<SSurObj> objs;
	uint32 i, k, l, m;

	for( i = 0; wrt.vMB.size(); ++i)
	{
		if (ref.intersect (getMeshBBox (*wrt.vMB[i], *wrt.vMBB[i], false)))
		{
			SSurObj oTmp;
			vector<sint32> ivert;
			oTmp.pMB = wrt.vMB[i];
			oTmp.pMBB = wrt.vMBB[i];
			// check a vertex continuity (precision is 1 centimeter)
			for (k = 0; k < vertices.size(); ++k)
			for (l = 0; l < wrt.vMB[i]->Vertices.size(); ++l)
			{
				float dist = (vertices[k] - wrt.vMB[i]->Vertices[l]).norm();
				if (dist < 0.01)
				{
					ivert.push_back (l);
				}
			}
			
			if (!ivert.empty())
			{
				// Get all faces that contains at least one shared vertex
				for (k = 0; k < wrt.vMB[i]->Faces.size(); ++k)
				for (l = 0; l < ivert.size(); ++l)
				{
					if ((wrt.vMB[i]->Faces[k].Corner[0].Vertex == ivert[l]) ||
						(wrt.vMB[i]->Faces[k].Corner[1].Vertex == ivert[l]) ||
						(wrt.vMB[i]->Faces[k].Corner[2].Vertex == ivert[l]))
					{
						bool bToAdd = true;
						// Check if the face is not already added
						for (m = 0; m < oTmp.faces.size(); ++m)
						if (oTmp.faces[m] == &wrt.vMB[i]->Faces[k])
						{
							bToAdd = false;
							break;
						}
						if (bToAdd)
							oTmp.faces.push_back (&wrt.vMB[i]->Faces[k]);
					}
				}
				// Add object
				objs.push_back (oTmp);
			}
		}
	}

	// Here objs contains the objects of the worldRT structure that touch the reference mesh
	// And it contains the pointer to the face that must be rendered to give continuity to our object
}
*/

// -----------------------------------------------------------------------------------------------
// The charts of a calculation (deleted with it, also when it stops early)
struct CPlaneList
{
	vector<SLMPlane *> Planes;
	~CPlaneList()
	{
		for (uint32 i = 0; i < Planes.size(); ++i)
			delete Planes[i];
	}
};

// Time of the phases of a receiver
class CPhaseTimer
{
public:
	CPhaseTimer(CMeshLightmapper::CStats &stats)
	    : m_Stats(stats)
	    , m_Last(CTime::getPerformanceTime())
	{
	}
	void tick(CMeshLightmapper::TStat stat)
	{
		TTicks now = CTime::getPerformanceTime();
		m_Stats.Seconds[stat] += CTime::ticksToSecond(now - m_Last);
		m_Last = now;
	}

private:
	CMeshLightmapper::CStats &m_Stats;
	TTicks m_Last;
};

// -----------------------------------------------------------------------------------------------
// The lights of the scene that reach a receiver geometry, in the frame of its calculation: sets
// ctx.GlobalPos (the receiver's position rounded down to the metre, subtracted from all positions
// to get more precision) and gives the lights of the scene less it, without those that do not
// reach the receiver.
static void selectReceiverLights(const CLightmapScene &scene, const CMesh::CMeshBuild *pMB, const CMeshBase::CMeshBaseBuild *pMBB,
    const string &nodeName, SLMCalc &ctx, vector<SLightBuild> &AllLights)
{
	CMatrix mtmp = CMeshLightmapper::getObjectToWorldMatrix(pMB, pMBB);
	ctx.GlobalPos = mtmp.getPos();
	ctx.GlobalPos.x = (float)((int)ctx.GlobalPos.x);
	ctx.GlobalPos.y = (float)((int)ctx.GlobalPos.y);
	ctx.GlobalPos.z = (float)((int)ctx.GlobalPos.z);

	// Select meshes to test for raytrace
	// Get all lightmap lights from the scene graph. The reference exporter plugin converted the
	// lights of the modelling program AFTER vGlobalPos was set, baking the -vGlobalPos translation
	// into every light position (its SLightBuild conversion: "Position = position - vGlobalPos"); the scene graph
	// stores world positions, so apply the same translation here.
	AllLights.resize(scene.Lights.size());
	for (uint32 i = 0; i < AllLights.size(); ++i)
	{
		AllLights[i].init(scene.Lights[i], i);
		AllLights[i].Position -= ctx.GlobalPos;
	}
	// Get all lights L that have influence over the mesh selected
	supprLightNoInteractOne(AllLights, pMB, pMBB, nodeName, ctx);
}

// -----------------------------------------------------------------------------------------------
// -----------------------------------------------------------------------------------------------
// -----------------------------------------------------------------------------------------------
// -----------------------------------------------------------------------------------------------
// Caclulate the lightmap of the specified mesh build: pZeMeshBuild is the receiver geometry
// (lightmapped in place), the base build is only read; the lightmap layers and the setup of
// the materials go to layers (CReceiverResult::applyToBaseBuild does the material setup the
// original did in place). The lightmap files are the caller's. castShadows and rcvShadows are the
// shadow flags of the geometry's node (the original read them from the base build, which held
// those of the node calculated).
static CMeshLightmapper::TStatus calculateLM(CMesh::CMeshBuild *pZeMeshBuild, const CMeshBase::CMeshBaseBuild *pZeMeshBaseBuild,
    const CRTScene &rtScene, const CLightmapReceiverGeom &geom, bool castShadows, bool rcvShadows,
    const CMeshLightmapper::COptions &options,
    CMeshLightmapper::CStats &stats, std::vector<CMeshLightmapper::CLayer> &layers, CLightmapJob &job)
{
	nldebug("Calculate LM: '%s'", geom.NodeName.c_str());

	const CLightmapScene &scene = *rtScene.Scene;
	CPhaseTimer timer(stats);

	uint32 i, j;

	// **** Retrieve Shape Node properties (from the scene-graph receiver record)
	float rLumelSizeMul = geom.LumelSizeMul;
	// 8Bits LightMap Compression
	bool	lmcEnabled= geom.LmcEnabled;
	enum	{NumLightGroup= 3};
	CRGBA	lmcAmbient[NumLightGroup];
	CRGBA	lmcDiffuse[NumLightGroup];
	for(i=0;i<NumLightGroup;i++)
	{
		lmcAmbient[i]= geom.LmcAmbient[i];
		lmcDiffuse[i]= geom.LmcDiffuse[i];
	}


	// **** Read options
	SLMCalc ctx;
	ctx.Options = options;
	ctx.Job = &job;
	ctx.RcvShadows = rcvShadows;

	if (rLumelSizeMul > 0.0f)
		ctx.Options.rLumelSize *= rLumelSizeMul;

	//if (gOptions.nExportLighting == 1)
	//	return calculateLMRad (pZeMeshBuild, pZeMeshBaseBuild, ZeNode, ip, tvTime, absolutePath, gOptions);

	vector<SLightBuild> AllLights;
	selectReceiverLights(scene, pZeMeshBuild, pZeMeshBaseBuild, geom.NodeName, ctx, AllLights);
	stats.Lights = (uint32)AllLights.size();
	timer.tick(CMeshLightmapper::StatLights);

	// Get all meshes that are influenced by the lights L. The LOD exclusion sets
	// (the original's addChildLodNode/addParentLodNode walks of the modelling program's scene) were resolved
	// at export time into geom.ExcludeOccluders; the receiver itself is included, as its
	// pristine build (the geometry of the scene record).
	CRTWorld WorldRT(rtScene); // The world for raytrace, over the scene's
	WorldRT.build(AllLights, -ctx.GlobalPos, geom.ExcludeOccluders, geom.NodeName,
	    geom.MeshBuild, *pZeMeshBaseBuild, castShadows);
	stats.WorldMeshes = WorldRT.meshCount();
	timer.tick(CMeshLightmapper::StatWorld);
	if (job.cancelled())
		return CMeshLightmapper::StatusCancelled;
	job.progress(0.05f);

	CMeshLightmapper::TStatus status = CMeshLightmapper::StatusLit;
	//for( nNode=0; nNode < nNbMesh; ++nNode )
	{
		// First order face by Material and by texture surface
		CMesh::CMeshBuild *pMB = pZeMeshBuild;
		const CMeshBase::CMeshBaseBuild *pMBB = pZeMeshBaseBuild;
		vector<CMesh::CFace*> AllFaces;
		CMatrix MBMatrix = CMeshLightmapper::getObjectToWorldMatrix (pMB, pMBB);
		MBMatrix.movePos(-ctx.GlobalPos);
		vector<CVector> AllVertices; // All vertices in world space
		vector<sint32> FaceGroupByMat; // Number of faces with the same properties
		uint32 nNbFace = pMB->Faces.size(), nNbVertex = pMB->Vertices.size();
		sint32 offsetMat, offsetSmooth, offsetPlane;
		CPlaneList AllPlanesList;
		vector<SLMPlane *> &AllPlanes = AllPlanesList.Planes;
		sint32 AllPlanesPrevSize;
		vector< vector<sint32> > vvLights;

		// Select Lights interacting with the node
		getLightInteract(pMB, pMBB, AllLights, vvLights, ctx);

		AllPlanes.clear();
		// Make Geometry like we want
		// Make a vector of pointer to all the faces of the MeshBuild
		AllFaces.resize( nNbFace );
		for( i = 0; i < nNbFace; ++i )
			AllFaces[i] = &pMB->Faces[i];
		// Make All vertices of the mesh in the world basis
		AllVertices.resize(nNbVertex);
		for( i = 0; i < nNbVertex; ++i )
			AllVertices[i] = MBMatrix * pMB->Vertices[i];
		// Invert and transpose for use of futur normal
		MBMatrix.invert();
		MBMatrix.transpose();

		// Bubble sort pointer to the faces (Material sorting)
		ClearFaceWithNoLM( pMB, pMBB, AllFaces );
		if( AllFaces.empty() )
		{
			timer.tick(CMeshLightmapper::StatFaces);
			return CMeshLightmapper::StatusNoLightmapFaces;
		}

		SortFaceByMaterialId (FaceGroupByMat, AllFaces.begin(), AllFaces.size());
		if( ! isAllFaceMapped (AllFaces.begin(), AllFaces.size() ) )
		{
			string thetext;
			thetext = "Warning ";
			thetext += geom.NodeName;
			thetext = "have all faces NOT mapped (UV2)";
			//MessageBox( NULL, thetext.c_str(), "LightMap ERROR", MB_OK|MB_ICONERROR );
			timer.tick(CMeshLightmapper::StatFaces);
			return CMeshLightmapper::StatusNoMapping;
		}
		stats.Faces = (uint32)AllFaces.size();
		stats.Layers = (uint32)vvLights.size();
		timer.tick(CMeshLightmapper::StatFaces);

		// Progress: the lighting of every face for every layer
		const double progressUnits = (double)AllFaces.size() * (double)std::max((size_t)1, vvLights.size());
		double progressDone = 0.0;

		// PATCH
		FaceGroupByMat.resize(1);
		FaceGroupByMat[0] = AllFaces.size();

		offsetMat = 0;
		for( uint32 nMat = 0; nMat < FaceGroupByMat.size(); ++nMat )
		{
			vector<sint32> FaceGroupBySmooth;

			// Sort faces by smoothing group
			SortFaceBySMoothGroup( FaceGroupBySmooth, AllFaces.begin()+offsetMat, FaceGroupByMat[nMat] );
			timer.tick(CMeshLightmapper::StatSmooth);

			offsetSmooth = offsetMat;
			for( uint32 nSmoothNb = 0; nSmoothNb < FaceGroupBySmooth.size(); ++nSmoothNb )
			{
				sint32 nPlaneNb, nLight;
				vector<sint32> FaceGroupByPlane;

				if (!PutFaceUV1InLumelCoord(ctx.Options.rLumelSize, AllVertices,
				        AllFaces.begin() + offsetSmooth, FaceGroupBySmooth[nSmoothNb]))
				{
					// Make an error message
					string sTmp = "Warning : ";
					sTmp += geom.NodeName;
					sTmp += " has mapping problem";

					// Script trace
					nlwarning("%s", sTmp.c_str());

					// Feedback is here ?
					// (the original continues without moving offsetSmooth past the group: the
					// following groups take their faces from this position on; reproduced)
					progressDone += (double)FaceGroupBySmooth[nSmoothNb] * (double)std::max((size_t)1, vvLights.size());
					continue;
				}

				if (!SortFaceByPlane(FaceGroupByPlane, AllFaces.begin() + offsetSmooth, FaceGroupBySmooth[nSmoothNb], ctx))
					return CMeshLightmapper::StatusCancelled;
				//AllPlanes.resize( FaceGroupByPlane.size() );

				//SortPlanesBySurface( FaceGroupByPlane, AllFaces.begin()+offsetSmooth, FaceGroupBySmooth[nSmoothNb] );

				AllPlanesPrevSize = AllPlanes.size();
				AllPlanes.resize(AllPlanesPrevSize + FaceGroupByPlane.size(), nullptr);

				offsetPlane = offsetSmooth;
				for( nPlaneNb = 0; nPlaneNb < (sint)FaceGroupByPlane.size(); ++nPlaneNb )
				{
					AllPlanes[AllPlanesPrevSize+nPlaneNb] = new SLMPlane;
					for( nLight = 0; nLight < ((sint32)vvLights.size()-1); ++nLight )
						AllPlanes[AllPlanesPrevSize+nPlaneNb]->newLayer();
					// Fill planes (part of lightmap)
					AllPlanes[AllPlanesPrevSize + nPlaneNb]->createFromFaceGroup(AllFaces.begin() + offsetPlane,
					    FaceGroupByPlane[nPlaneNb]);
					// Next group of face with the same plane in the same smooth group of the same material
					offsetPlane += FaceGroupByPlane[nPlaneNb];
				}
				timer.tick(CMeshLightmapper::StatPlanes);
				// Make join between all planes (all planes must be created)
				for( nLight = 0; nLight < (sint)vvLights.size(); ++nLight )
				{
					CPlaneList TempPlanesList;
					vector<SLMPlane *> &TempPlanes = TempPlanesList.Planes;
					TempPlanes.resize(FaceGroupByPlane.size(), nullptr);
					for( nPlaneNb = 0; nPlaneNb < (sint)FaceGroupByPlane.size(); ++nPlaneNb )
					{
						TempPlanes[nPlaneNb] = new SLMPlane;
						TempPlanes[nPlaneNb]->createFromPlane (*AllPlanes[AllPlanesPrevSize+nPlaneNb]);
					}
					timer.tick(CMeshLightmapper::StatPlanes);
					for( nPlaneNb = 0; nPlaneNb < (sint)FaceGroupByPlane.size(); ++nPlaneNb )
					{
						// Light the LightMap for the plane (interior only)
						if (!FirstLight(pMB, pMBB, *TempPlanes[nPlaneNb],
						        AllVertices, MBMatrix, vvLights[nLight], AllLights,
						        0, WorldRT, ctx))
							return CMeshLightmapper::StatusCancelled;
					}
					timer.tick(CMeshLightmapper::StatLight1);
					// Make extoriors
					if (!SecondLight(pMB, pMBB, TempPlanes.begin(), FaceGroupByPlane.size(),
					        AllVertices, MBMatrix, vvLights[nLight], AllLights,
					        0, WorldRT, ctx))
						return CMeshLightmapper::StatusCancelled;
					timer.tick(CMeshLightmapper::StatLight2);

					// Oversampling optimization
					if (ctx.Options.nOverSampling > 1)
					{
						for( nPlaneNb = 0; nPlaneNb < (sint)FaceGroupByPlane.size(); ++nPlaneNb )
						{
							// Detect which pixels need to be& oversampled
							TempPlanes[nPlaneNb]->contourDetect();
							// Enlarge image
							ModifyLMPlaneWithOverSampling(TempPlanes[nPlaneNb], ctx.Options.nOverSampling, true);
							// And the contour detection and the mask
							TempPlanes[nPlaneNb]->andRayWidthMask();
						}

						for( nPlaneNb = 0; nPlaneNb < (sint)FaceGroupByPlane.size(); ++nPlaneNb )
							if (!FirstLight(pMB, pMBB, *TempPlanes[nPlaneNb],
							        AllVertices, MBMatrix, vvLights[nLight], AllLights,
							        0, WorldRT, ctx))
								return CMeshLightmapper::StatusCancelled;
						if (!SecondLight(pMB, pMBB, TempPlanes.begin(), FaceGroupByPlane.size(),
						        AllVertices, MBMatrix, vvLights[nLight], AllLights,
						        0, WorldRT, ctx))
							return CMeshLightmapper::StatusCancelled;

						for( nPlaneNb = 0; nPlaneNb < (sint)FaceGroupByPlane.size(); ++nPlaneNb )
							ModifyLMPlaneWithOverSampling(TempPlanes[nPlaneNb],
							    1.0 / ((double)ctx.Options.nOverSampling), false);
						timer.tick(CMeshLightmapper::StatOverSample);
					}


					for( nPlaneNb = 0; nPlaneNb < (sint)FaceGroupByPlane.size(); ++nPlaneNb )
						TempPlanes[nPlaneNb]->copyFirstLayerTo(*AllPlanes[AllPlanesPrevSize+nPlaneNb],(uint8)nLight);
					timer.tick(CMeshLightmapper::StatPlanes);

					progressDone += (double)FaceGroupBySmooth[nSmoothNb];
					job.progress((float)(0.05 + 0.85 * std::min(1.0, progressDone / progressUnits)));
				}

				// Next group of face with the same smooth group and the same material
				offsetSmooth += FaceGroupBySmooth[nSmoothNb];
			}
			// Next group of face with the same material
			offsetMat += FaceGroupByMat[nMat];
		}

		// Create the lightmap

		// Optimize the planes if we can (if a plane contains the same color)
		for (i = 0; i < AllPlanes.size(); ++i)
		{
			SLMPlane *pPlane = AllPlanes[i];
			bool bIsGoodForOptimization = true;
			for (j = 0; j < pPlane->nNbLayerUsed; ++j)
			{
				CRGBAF rAverage = pPlane->getAverageColor ((uint8)j);
				if (!pPlane->isSameColorAs((uint8)j, rAverage, 1.0f/256.0f))
				{
					bIsGoodForOptimization = false;
					break;
				}
			}
			if (bIsGoodForOptimization)
			{
				vector<CRGBAF> allColors;
				uint32 k;

				for (j = 0; j < pPlane->nNbLayerUsed; ++j)
					allColors.push_back(pPlane->getAverageColor ((uint8)j));

				for (j = 0; j < pPlane->faces.size(); ++j)
					for (k = 0; k < 3; ++k)
					{
						float u, v;
						u = pPlane->faces[j]->Corner[k].Uvws[1].U - (float)pPlane->x - 0.5f;
						u = u / (float)pPlane->w;

						v = pPlane->faces[j]->Corner[k].Uvws[1].V - (float)pPlane->y - 0.5f;
						v = v / (float)pPlane->h;

						if (u < 0.0f)
							u = 0.0f;
						if (u > 1.0f)
							u = 1.0f;

						if (v < 0.0f)
							v = 0.0f;
						if (v > 1.0f)
							v = 1.0f;

						pPlane->faces[j]->Corner[k].Uvws[1].U = u + (float)pPlane->x + 0.5f;
						pPlane->faces[j]->Corner[k].Uvws[1].V = v + (float)pPlane->y + 0.5f;
					}
				pPlane->resize (2,2);
				for (j = 0; j < pPlane->nNbLayerUsed; ++j)
					for (k = 0; k < 4; ++k)
					pPlane->col[k+j*4] = allColors[j];

				for (k = 0; k < 4; ++k)
					pPlane->msk[k] = 1; // Just set the mask to a non zero value
			}
		}
		stats.Planes = (uint32)AllPlanes.size();
		timer.tick(CMeshLightmapper::StatUniform);

		// Place the planes in the lightmap
		SLMPlane LightMap;
		SortPlanesBySurface( AllPlanes );
		for( i = 0; i < AllPlanes.size(); ++i )
		{
			if (job.cancelled())
				return CMeshLightmapper::StatusCancelled;
			// Put in the basis of the plane
			MoveFaceUV1(AllPlanes[i]->faces.begin(), AllPlanes[i]->faces.size(),
			    -AllPlanes[i]->x, -AllPlanes[i]->y);
			PlaceLMPlaneInLMPLane( LightMap, *AllPlanes[i] );
			LightMap.nNbLayerUsed = AllPlanes[i]->nNbLayerUsed;
			// Put in the new basis
			MoveFaceUV1(AllPlanes[i]->faces.begin(), AllPlanes[i]->faces.size(),
			    AllPlanes[i]->x, AllPlanes[i]->y);
			delete AllPlanes[i];
			AllPlanes[i] = nullptr;
		}
		stats.AtlasWidth = LightMap.w;
		stats.AtlasHeight = LightMap.h;
		timer.tick(CMeshLightmapper::StatPack);
		job.progress(0.95f);

		// The lightmap layers
		// Assign the name of the lightmap

		// Get the name of the source scene project
		const std::string &projectName = scene.ProjectName;

		// Update UV coords to Texture space
		PutFaceUV1InTextureCoord( LightMap.w, LightMap.h, AllFaces.begin(), AllFaces.size() );
		uint32 nLightMapNb = 0;
		for (j = 0; j < LightMap.nNbLayerUsed; ++j)
		{
			CRGBA	lmcLayerAmbient= CRGBA::Black;
			CRGBA	lmcLayerDiffuse= CRGBA::White;
			if (lmcEnabled)
			{
				// get the compress color term according to light group
				if( !vvLights.empty() && !vvLights[j].empty() )
				{
					// Take the first light that is not an ambiant light
					SLightBuild &rTmpLB = AllLights[vvLights[j][0]];
					if(rTmpLB.LightGroup<NumLightGroup)
					{
						lmcLayerAmbient= lmcAmbient[rTmpLB.LightGroup];
						lmcLayerDiffuse= lmcDiffuse[rTmpLB.LightGroup];
					}
				}
			}

			// if lightmap compression enabled, must not skip this layer if the ambient term is not black!
			if (!LightMap.isAllBlack((uint8)j) || lmcLayerAmbient!=CRGBA::Black)
			{
				layers.push_back(CMeshLightmapper::CLayer());
				CMeshLightmapper::CLayer &layer = layers.back();
				layer.Layer = j;
				layer.Stage = nLightMapNb;

				CTextureFile *pLightMap = new CTextureFile();
				layer.Texture = pLightMap;
				//string sSaveName = AllMeshBuilds[nNode].second->GetName();
				string sSaveName = geom.NodeName;
				char tmp[32];
				sSaveName += "_";
				sprintf( tmp, "%d", nLightMapNb );
				sSaveName += tmp;
				sSaveName += ".tga";

				// Concat name of the project with name of the file.
				// REFERENCE BUG REPRODUCED: the original wrote
				//   sSaveName = (const char*)projectName + string("_") + sSaveName;
				// where projectName was a UTF-16 (ucchar) buffer from _wsplitpath —
				// reinterpreted as a C string it terminates after the FIRST character
				// ("m" from "ma_acc_ascenseur"). Every reference lightmap texture carries
				// that single-letter project prefix (m_ma_acc_ascenseur_0.tga), while the
				// lightmap LOG file (through a correct ucstring conversion) carries the
				// full stem. Byte-compatibility with the reference data requires keeping it.
				sSaveName = projectName.substr(0, 1) + "_" + sSaveName;
				sSaveName = toLowerAscii (sSaveName);

				// Remove spaces
				uint i;
				for (i=0; i<sSaveName.length(); i++)
				{
					if (sSaveName[i] == ' ')
						sSaveName[i] = '_';
				}

				pLightMap->setFileName (sSaveName);
				layer.TextureName = pLightMap->getFileName();
				// (the original wrote the texture file here, into the export lighting directory,
				// after removing the files of the same name for every layer when this is the
				// first layer; the caller writes layer.Bitmap)

				// Convert
				if (lmcEnabled)
				{
					// compress to 8 bits
					LightMap.copyColToBitmap8x2(&layer.Bitmap, j, lmcLayerAmbient, lmcLayerDiffuse);
					// In fact the output is 32 bits because we need the alpha channel
					// to indicate where the lightmap parts are.
					layer.Bitmap.loadGrayscaleAsAlpha(false);
					pLightMap->loadGrayscaleAsAlpha(false);
				}
				else
					// cust copy to 32 bits
					LightMap.copyColToBitmap32(&layer.Bitmap, j);

				// The light list of the layer (the lightmap log of the original)
				if (!vvLights.empty())
				{
					for (uint l = 0; l < vvLights[j].size(); ++l)
					{
						const SLightBuild &light = AllLights[vvLights[j][l]];
						CMeshLightmapper::CLayerLight info;
						info.Name = light.Src->Name;
						info.LightGroup = light.LightGroup;
						info.AnimatedLight = light.Src->AnimatedLight;
						layer.Lights.push_back(info);
					}
				}

				if (lmcEnabled)
					pLightMap->setUploadFormat (ITexture::Luminance);
				else
					pLightMap->setUploadFormat (ITexture::RGB565);

				pLightMap->setFilterMode (ITexture::Linear, ITexture::LinearMipMapOff);
				pLightMap->setAllowDegradation (false);
				if (ctx.Options.bShowLumel)
					pLightMap->setFilterMode (ITexture::Nearest, ITexture::NearestMipMapOff);

				// Setup all material of the object: recorded for applyToBaseBuild
				// If some light for this layer
				layer.HasLights = !vvLights.empty() && !vvLights[j].empty();
				if (layer.HasLights)
				{
					layer.LightGroup = AllLights[vvLights[j].operator[](0)].LightGroup;
					layer.AnimatedLight = AllLights[vvLights[j].operator[](0)].Src->AnimatedLight;
				}
				// Set the light factor if it is a 8 bits lightmap
				layer.Compressed = lmcEnabled;
				if (lmcEnabled)
				{
					// Divide by 2 the ambient color in the material. see compute
					CRGBA mA;
					mA.modulateFromui(lmcLayerAmbient, 127);
					layer.LmcAmbient = mA;
					layer.LmcDiffuse = lmcLayerDiffuse;
				}
				++nLightMapNb;
			}
		}
		// Next mesh
	}


	// End of the lighting process for this node we have to export the data
	CMesh::CMeshBuild *pMB = pZeMeshBuild;
	pMB->VertexFlags |= CVertexBuffer::TexCoord1Flag;
	// (the LightMap materials become unlit and white: applyToBaseBuild)

	stats.Rays = WorldRT.Rays;
	stats.Tested = WorldRT.Tested;
	timer.tick(CMeshLightmapper::StatOutput);
	job.progress(1.0f);
	return status;
}

// ***********************************************************************************************
// Results
// ***********************************************************************************************

const char *CMeshLightmapper::statusName(TStatus status)
{
	switch (status)
	{
	case StatusLit: return "lit";
	case StatusNoLightmapFaces: return "no-lightmap-faces";
	case StatusNoMapping: return "no-mapping";
	case StatusNoGeometry: return "no-geometry";
	case StatusCancelled: return "cancelled";
	case StatusFailed: return "failed";
	}
	return "unknown";
}

CMeshLightmapper::CLayer::CLayer()
    : Layer(0)
    , Stage(0)
    , HasLights(false)
    , LightGroup(0)
    , Compressed(false)
    , LmcAmbient(CRGBA::Black)
    , LmcDiffuse(CRGBA::White)
{
}

CMeshLightmapper::CStats::CStats()
    : Total(0.0)
    , Rays(0)
    , Tested(0)
    , Faces(0)
    , Lights(0)
    , Layers(0)
    , Planes(0)
    , WorldMeshes(0)
    , AtlasWidth(0)
    , AtlasHeight(0)
{
	for (uint i = 0; i < StatCount; ++i)
		Seconds[i] = 0.0;
}

const char *CMeshLightmapper::CStats::name(TStat stat)
{
	static const char *names[StatCount] = { "lights", "world", "faces", "smooth", "planes", "light1",
		"light2", "oversample", "uniform", "pack", "output" };
	return (stat < StatCount) ? names[stat] : "unknown";
}

void CMeshLightmapper::CStats::add(const CStats &other)
{
	for (uint i = 0; i < StatCount; ++i)
		Seconds[i] += other.Seconds[i];
	Total += other.Total;
	Rays += other.Rays;
	Tested += other.Tested;
	Faces += other.Faces;
	Lights += other.Lights;
	Layers += other.Layers;
	Planes += other.Planes;
	WorldMeshes += other.WorldMeshes;
	if ((uint64)other.AtlasWidth * other.AtlasHeight > (uint64)AtlasWidth * AtlasHeight)
	{
		AtlasWidth = other.AtlasWidth;
		AtlasHeight = other.AtlasHeight;
	}
}

CMeshLightmapper::CLevelResult::CLevelResult()
    : Geom(0)
    , Status(StatusFailed)
    , FirstMaterial(0)
    , NumMaterials(0)
{
}

CMeshLightmapper::CReceiverResult::CReceiverResult()
    : Receiver(0)
    , Status(StatusFailed)
    , FirstMaterial(0)
    , NumMaterials(0)
{
}

// The material setup of the original for the layers of one geometry, in its order, on a copy of the
// receiver's base build
static void applyLayersToBaseBuild(CMeshBase::CMeshBaseBuild &baseBuild, const std::vector<CMeshLightmapper::CLayer> &Layers, uint32 FirstMaterial,
    uint32 NumMaterials)
{
	CMeshBase::CMeshBaseBuild *pMBB = &baseBuild;
	uint32 i;
	// the materials of the geometry: its span of the base, not those the geometries of later slots added
	const uint32 materialsEnd = NumMaterials ? std::min((uint32)pMBB->Materials.size(), FirstMaterial + NumMaterials) : (uint32)pMBB->Materials.size();
	for (uint32 l = 0; l < Layers.size(); ++l)
	{
		const CMeshLightmapper::CLayer &layer = Layers[l];
		// Setup all material of the object
		for (i = FirstMaterial; i < materialsEnd; ++i)
			if (pMBB->Materials[i].getShader() == CMaterial::LightMap)
			{
				pMBB->Materials[i].setLightMap(layer.Stage, layer.Texture);

				// If some light for this layer
				if (layer.HasLights)
				{
					// Set the light factor if it is a 8 bits lightmap
					if (layer.Compressed)
					{
						pMBB->Materials[i].setLMCColors(layer.Stage, layer.LmcAmbient, layer.LmcDiffuse);
						pMBB->Materials[i].setLightMapMulx2(true);
					}

					addLightInfo(pMBB, layer.AnimatedLight, layer.LightGroup, (uint8)i, (uint8)layer.Stage);
				}
			}
	}

	// Build the mesh with the build interface
	for (i = FirstMaterial; i < materialsEnd; ++i)
		if (pMBB->Materials[i].getShader() == CMaterial::LightMap)
		{
			pMBB->Materials[i].setLighting(false);
			pMBB->Materials[i].setColor(CRGBA(255, 255, 255, 255));
		}
}

void CMeshLightmapper::CReceiverResult::applyToBaseBuild(CMeshBase::CMeshBaseBuild &baseBuild) const
{
	if (Status != StatusLit)
		return;
	if (Levels.empty())
	{
		applyLayersToBaseBuild(baseBuild, Layers, FirstMaterial, NumMaterials);
		return;
	}
	// the export set up the materials of each slot after the lightmaps of the slot, a slot after the other
	for (uint32 l = 0; l < Levels.size(); ++l)
	{
		if (Levels[l].Status == StatusLit)
			applyLayersToBaseBuild(baseBuild, Levels[l].Layers, Levels[l].FirstMaterial, Levels[l].NumMaterials);
	}
}

// ***********************************************************************************************
// CLightmapContext
// ***********************************************************************************************

namespace {

// The progress of a calculate call, reported in the callback under a lock
class CProgressState
{
public:
	CProgressState(CMeshLightmapper::IProgressCallback *callback, CMutex &mutex)
	    : m_Callback(callback)
	    , m_Mutex(mutex)
	    , m_Total(0)
	    , m_Done(0)
	    , m_Sum(0.0)
	    , m_Reported(-1.0f)
	    , m_Phase(CMeshLightmapper::PhaseCalculate)
	{
	}

	void start(CMeshLightmapper::TPhase phase, uint32 total)
	{
		m_Phase = phase;
		m_Total = total;
		m_Done = 0;
		m_Sum = 0.0;
		m_Slots.clear();
		m_Slots.resize(total, 0.0f);
		m_Reported = -1.0f;
		report(true);
	}

	// Done part of one receiver (slot); never goes back. The callback may throw: the lock is released
	// (on a worker, the receiver then fails with the exception)
	void update(uint32 slot, float fraction)
	{
		CAutoMutex<CMutex> lock(m_Mutex);
		if (!m_Callback)
			return;
		if (slot < m_Slots.size() && fraction > m_Slots[slot])
		{
			m_Sum += fraction - m_Slots[slot];
			m_Slots[slot] = fraction;
			report(false);
		}
	}

	void receiverDone(uint32 slot)
	{
		CAutoMutex<CMutex> lock(m_Mutex);
		if (slot < m_Slots.size())
		{
			m_Sum += 1.0f - m_Slots[slot];
			m_Slots[slot] = 1.0f;
		}
		++m_Done;
		report(true);
	}

	void finish()
	{
		CAutoMutex<CMutex> lock(m_Mutex);
		if (!m_Callback)
			return;
		CMeshLightmapper::CProgress p;
		p.Phase = CMeshLightmapper::PhaseDone;
		p.Fraction = 1.0f;
		p.ReceiversDone = m_Done;
		p.ReceiversTotal = m_Total;
		m_Callback->progress(p);
	}

	/// No call of the callback any more (a calculate call that ends on an exception: its workers stop)
	void silence()
	{
		CAutoMutex<CMutex> lock(m_Mutex);
		m_Callback = nullptr;
	}

private:
	// Called with the lock held
	void report(bool force)
	{
		if (!m_Callback)
			return;
		float fraction = m_Total ? (float)(m_Sum / (double)m_Total) : 1.0f;
		if (fraction > 1.0f)
			fraction = 1.0f;
		if (fraction < m_Reported)
			fraction = m_Reported;
		if (!force && fraction < m_Reported + 0.001f)
			return;
		m_Reported = fraction;
		CMeshLightmapper::CProgress p;
		p.Phase = m_Phase;
		p.Fraction = fraction;
		p.ReceiversDone = m_Done;
		p.ReceiversTotal = m_Total;
		m_Callback->progress(p);
	}

	CMeshLightmapper::IProgressCallback *m_Callback;
	CMutex &m_Mutex;
	uint32 m_Total;
	uint32 m_Done;
	double m_Sum;
	float m_Reported;
	CMeshLightmapper::TPhase m_Phase;
	vector<float> m_Slots;
};

// One receiver of a calculate call
class CReceiverJob : public CLightmapJob
{
public:
	CReceiverJob(const CAtomicInt &cancel, const CAtomicInt *abort, CProgressState *progress, uint32 slot)
	    : CLightmapJob(cancel, abort)
	    , m_Progress(progress)
	    , m_Slot(slot)
	{
	}
	virtual void progress(float fraction) NL_OVERRIDE
	{
		if (m_Progress)
			m_Progress->update(m_Slot, fraction);
	}

private:
	CProgressState *m_Progress;
	uint32 m_Slot;
};

// One level of a multi-LOD receiver: the cancel of the receiver's calculation, its progress within the
// part of the level
class CLevelJob : public CLightmapJob
{
public:
	CLevelJob(CLightmapJob &receiver, float start, float span)
	    : CLightmapJob(receiver)
	    , m_Receiver(receiver)
	    , m_Start(start)
	    , m_Span(span)
	{
	}
	virtual void progress(float fraction) NL_OVERRIDE { m_Receiver.progress(m_Start + fraction * m_Span); }

private:
	CLightmapJob &m_Receiver;
	float m_Start;
	float m_Span;
};

// The levels of a multi-LOD receiver into its result, as the export plugin lightmapped the slots of such
// a shape: each slot on its own, against the base of the shape, whose materials of the slot are its span.
// A level that fails or is cancelled makes the receiver's result so, its levels then the geometries as
// in the scene.
void computeLevels(const CRTScene &rtScene, const CLightmapReceiver &recv, const CMeshLightmapper::COptions &options,
    CMeshLightmapper::CReceiverResult &result, CLightmapJob &job)
{
	const uint32 count = (uint32)recv.Geoms.size();
	result.Levels.resize(count);
	// the levels share the progress of the receiver by their faces
	double total = 0.0;
	for (uint32 g = 0; g < count; ++g)
	{
		const CLightmapReceiverGeom &geom = recv.Geoms[g];
		CMeshLightmapper::CLevelResult &level = result.Levels[g];
		level.Geom = g;
		level.NodeName = geom.NodeName;
		level.FirstMaterial = geom.FirstMaterial;
		level.NumMaterials = geom.NumMaterials;
		level.MeshBuild = geom.MeshBuild;
		total += (double)std::max((size_t)1, geom.MeshBuild.Faces.size());
	}
	// StatusCancelled or StatusFailed once the calculation stopped
	CMeshLightmapper::TStatus stopped = job.cancelled() ? CMeshLightmapper::StatusCancelled : CMeshLightmapper::StatusLit;
	double done = 0.0;
	uint32 g = 0;
	try
	{
		for (; g < count && stopped == CMeshLightmapper::StatusLit; ++g)
		{
			const CLightmapReceiverGeom &geom = recv.Geoms[g];
			CMeshLightmapper::CLevelResult &level = result.Levels[g];
			const double part = (double)std::max((size_t)1, geom.MeshBuild.Faces.size());
			CLevelJob levelJob(job, (float)(done / total), (float)(part / total));
			TTicks t0 = CTime::getPerformanceTime();
			// (with the shadow flags of its own node: the base keeps those of the last slot)
			level.Status = calculateLM(&level.MeshBuild, &recv.BaseBuild, rtScene, geom, geom.CastShadows, geom.RcvShadows, options, level.Stats,
			    level.Layers, levelJob);
			level.Stats.Total = CTime::ticksToSecond(CTime::getPerformanceTime() - t0);
			result.Stats.add(level.Stats);
			done += part;
			if (level.Status == CMeshLightmapper::StatusCancelled)
				stopped = CMeshLightmapper::StatusCancelled;
			else if (level.Status != CMeshLightmapper::StatusLit)
				level.Layers.clear();
		}
	}
	catch (const std::exception &e)
	{
		// (NLMISC::Exception too)
		stopped = CMeshLightmapper::StatusFailed;
		result.Error = toString("its level %u ('%s'): %s", g + 1, recv.Geoms[g].NodeName.c_str(), e.what());
	}
	if (stopped != CMeshLightmapper::StatusLit)
	{
		result.Status = stopped;
		// a receiver that is not calculated builds its shape from the geometries as they are in the scene
		for (uint32 l = 0; l < count; ++l)
		{
			CMeshLightmapper::CLevelResult &level = result.Levels[l];
			level.Status = result.Status;
			level.Layers.clear();
			level.MeshBuild = recv.Geoms[l].MeshBuild;
		}
		return;
	}
	result.Status = result.Levels[0].Status;
	for (uint32 l = 0; l < count; ++l)
	{
		if (result.Levels[l].Status == CMeshLightmapper::StatusLit)
			result.Status = CMeshLightmapper::StatusLit;
	}
}

// The calculation of one receiver, from the prepared scene. True when the result's mesh build (its
// levels' for a multi-LOD receiver) is the receiver's geometry (lightmapped or as in the scene), false
// when it has none.
bool computeReceiver(const CRTScene &rtScene, uint32 receiver, const CMeshLightmapper::COptions &options,
    CMeshLightmapper::CReceiverResult &result, CLightmapJob &job)
{
	const CLightmapScene &scene = *rtScene.Scene;
	result = CMeshLightmapper::CReceiverResult();
	result.Receiver = receiver;
	if (receiver >= scene.Receivers.size())
	{
		result.Status = CMeshLightmapper::StatusFailed;
		result.Error = toString("receiver %u is not in the scene (%u receivers)", receiver, (uint32)scene.Receivers.size());
		return false;
	}
	const CLightmapReceiver &recv = scene.Receivers[receiver];
	result.NodeName = recv.NodeName;
	if (recv.Geoms.empty())
	{
		result.Status = CMeshLightmapper::StatusNoGeometry;
		return false;
	}
	if (recv.MultiLod)
	{
		TTicks t0 = CTime::getPerformanceTime();
		computeLevels(rtScene, recv, options, result, job);
		result.Stats.Total = CTime::ticksToSecond(CTime::getPerformanceTime() - t0);
		return true;
	}
	if (job.cancelled())
	{
		result.Status = CMeshLightmapper::StatusCancelled;
		return false;
	}

	const CLightmapReceiverGeom &geom = recv.Geoms[0];
	result.FirstMaterial = geom.FirstMaterial;
	result.NumMaterials = geom.NumMaterials;
	result.MeshBuild = geom.MeshBuild;
	TTicks t0 = CTime::getPerformanceTime();
	try
	{
		result.Status = calculateLM(&result.MeshBuild, &recv.BaseBuild, rtScene, geom, recv.BaseBuild.bCastShadows, recv.BaseBuild.bRcvShadows, options,
		    result.Stats, result.Layers, job);
	}
	catch (const NLMISC::Exception &e)
	{
		result.Status = CMeshLightmapper::StatusFailed;
		result.Error = e.what();
	}
	catch (const std::exception &e)
	{
		result.Status = CMeshLightmapper::StatusFailed;
		result.Error = e.what();
	}
	result.Stats.Total = CTime::ticksToSecond(CTime::getPerformanceTime() - t0);
	if (result.Status != CMeshLightmapper::StatusLit)
	{
		// Unlit receivers build their shape from the geometry as it is in the scene
		result.Layers.clear();
		if (result.Status == CMeshLightmapper::StatusCancelled || result.Status == CMeshLightmapper::StatusFailed)
			result.MeshBuild = geom.MeshBuild;
	}
	return true;
}

/** The vertex programs of the receivers of a calculate call, held by the calling thread while the
 *	workers copy the receivers' mesh builds: the reference counts of NLMISC::CSmartPtr are not
 *	atomic, and two receivers may share a vertex program (CLightmapContext's rule: the workers change
 *	no reference count of the scene's objects). The calling thread gives each result the vertex
 *	program of its receiver before the sink gets it, and puts them back into the scene at the end.
 */
class CHeldVertexPrograms
{
public:
	explicit CHeldVertexPrograms(CLightmapScene &scene)
	    : m_Scene(scene)
	{
	}

	/// Takes the vertex programs out of the mesh builds of the receivers (of every geometry of a
	/// multi-LOD receiver, whose levels copy them all)
	void take(const vector<uint32> &receivers)
	{
		m_Held.resize(m_Scene.Receivers.size());
		for (uint32 i = 0; i < receivers.size(); ++i)
		{
			const uint32 r = receivers[i];
			if (r >= m_Scene.Receivers.size() || m_Scene.Receivers[r].Geoms.empty())
				continue;
			CLightmapReceiver &recv = m_Scene.Receivers[r];
			const size_t geoms = recv.MultiLod ? recv.Geoms.size() : 1;
			m_Held[r].resize(geoms);
			for (size_t g = 0; g < geoms; ++g)
			{
				CMesh::CMeshBuild &mb = recv.Geoms[g].MeshBuild;
				if (mb.MeshVertexProgram == nullptr)
					continue;
				m_Held[r][g] = mb.MeshVertexProgram;
				mb.MeshVertexProgram = nullptr;
			}
		}
	}

	/// A result as computeReceiver gives it: its mesh build gets the receiver's vertex program, each
	/// level of a multi-LOD receiver its geometry's
	void give(CMeshLightmapper::CReceiverResult &result, bool geometry) const
	{
		if (!geometry || result.Receiver >= m_Held.size())
			return;
		const vector<CSmartPtr<IMeshVertexProgram> > &held = m_Held[result.Receiver];
		if (result.Levels.empty())
		{
			if (!held.empty())
				result.MeshBuild.MeshVertexProgram = held[0];
			return;
		}
		for (size_t l = 0; l < result.Levels.size(); ++l)
		{
			if (result.Levels[l].Geom < held.size())
				result.Levels[l].MeshBuild.MeshVertexProgram = held[result.Levels[l].Geom];
		}
	}

	/// Puts the vertex programs back into the scene (the workers are done)
	void restore()
	{
		for (uint32 r = 0; r < m_Held.size(); ++r)
		{
			for (size_t g = 0; g < m_Held[r].size(); ++g)
			{
				if (m_Held[r][g] != nullptr)
					m_Scene.Receivers[r].Geoms[g].MeshBuild.MeshVertexProgram = m_Held[r][g];
			}
		}
		m_Held.clear();
	}

private:
	CLightmapScene &m_Scene;
	/// Per receiver, per geometry
	vector<vector<CSmartPtr<IMeshVertexProgram> > > m_Held;
};

} // namespace

struct CLightmapContext::CImpl
{
	CLightmapScene Scene;
	CMeshLightmapper::COptions Options;
	uint32 Threads;
	CLightmapContext::TResultOrder Order;
	CMeshLightmapper::IProgressCallback *Callback;
	CAtomicInt Cancel;
	CMutex Mutex;
	CRTScene RT;
	bool Prepared;
	/// 1 while a call changes or uses the context (prepare, calculate, swapScene): another one, from the
	/// sink, the progress callback or another thread, is refused
	CAtomicInt Busy;
	/// For the tests: the receiver whose calculation throws, and how
	uint32 TestFailReceiver;
	CLightmapContext::TTestFailure TestFailure;

	CImpl()
	    : Threads(1)
	    , Order(CLightmapContext::ResultsInListOrder)
	    , Callback(nullptr)
	    , Prepared(false)
	    , TestFailReceiver(0)
	    , TestFailure(CLightmapContext::TestFailNone)
	{
		Cancel.store(0);
		Busy.store(0);
	}
};

namespace {

/// Why a receiver failed on the thread that calculated it, outside the calculation's own handling
enum TWorkFailure
{
	WorkFailureNone = 0,
	WorkFailureOutOfMemory,
	WorkFailureException,
	WorkFailureUnknown
};

/// The test hook (CLightmapContext::setTestFailure): throws for its receiver, before its calculation
void throwTestFailure(CLightmapContext::TTestFailure failure)
{
	switch (failure)
	{
	case CLightmapContext::TestFailException:
		throw std::runtime_error("the test failure of the receiver");
	case CLightmapContext::TestFailOutOfMemory:
		throw std::bad_alloc();
	case CLightmapContext::TestFailOther:
		throw 42;
	default:
		break;
	}
}

/** One receiver on the thread that calculates it: every exception becomes the failure of the
 *	receiver (out of memory named as such), none leaves the thread. result is null when it failed so.
 */
TWorkFailure computeGuarded(const CRTScene &rtScene, uint32 receiver, const CMeshLightmapper::COptions &options,
    CLightmapJob &job, CLightmapContext::TTestFailure testFailure, CMeshLightmapper::CReceiverResult *&result,
    bool &geometry, std::string &message)
{
	result = nullptr;
	geometry = false;
	try
	{
		throwTestFailure(testFailure);
		result = new CMeshLightmapper::CReceiverResult();
		geometry = computeReceiver(rtScene, receiver, options, *result, job);
		return WorkFailureNone;
	}
	catch (const std::bad_alloc &)
	{
		delete result;
		result = nullptr;
		return WorkFailureOutOfMemory;
	}
	catch (const std::exception &e)
	{
		delete result;
		result = nullptr;
		try
		{
			message = e.what();
		}
		catch (...)
		{
		}
		return WorkFailureException;
	}
	catch (...)
	{
		delete result;
		result = nullptr;
		return WorkFailureUnknown;
	}
}

/// The failed result of a receiver that failed outside the calculation (computeGuarded), made on the
/// calling thread: its mesh build is the receiver's geometry as in the scene, as for any failed result
void makeFailedResult(const CLightmapScene &scene, uint32 receiver, TWorkFailure failure, const std::string &message,
    CMeshLightmapper::CReceiverResult &result, bool &geometry)
{
	result = CMeshLightmapper::CReceiverResult();
	result.Receiver = receiver;
	result.Status = CMeshLightmapper::StatusFailed;
	switch (failure)
	{
	case WorkFailureOutOfMemory:
		result.Error = "out of memory while the receiver was calculated";
		break;
	case WorkFailureException:
		result.Error = "the calculation of the receiver stopped: " + (message.empty() ? std::string("an exception without a message") : message);
		break;
	default:
		result.Error = "the calculation of the receiver stopped on an exception of an unknown type";
		break;
	}
	geometry = false;
	if (receiver < scene.Receivers.size())
	{
		const CLightmapReceiver &recv = scene.Receivers[receiver];
		result.NodeName = recv.NodeName;
		if (!recv.Geoms.empty() && !recv.MultiLod)
		{
			result.FirstMaterial = recv.Geoms[0].FirstMaterial;
			result.NumMaterials = recv.Geoms[0].NumMaterials;
			result.MeshBuild = recv.Geoms[0].MeshBuild;
			geometry = true;
		}
		else if (!recv.Geoms.empty())
		{
			result.Levels.resize(recv.Geoms.size());
			for (uint32 g = 0; g < recv.Geoms.size(); ++g)
			{
				CMeshLightmapper::CLevelResult &level = result.Levels[g];
				level.Geom = g;
				level.NodeName = recv.Geoms[g].NodeName;
				level.Status = CMeshLightmapper::StatusFailed;
				level.FirstMaterial = recv.Geoms[g].FirstMaterial;
				level.NumMaterials = recv.Geoms[g].NumMaterials;
				level.MeshBuild = recv.Geoms[g].MeshBuild;
			}
			geometry = true;
		}
	}
}

// A calculate call over several receivers on several threads
struct CBatch
{
	const CRTScene *RT;
	const CMeshLightmapper::COptions *Options;
	const vector<uint32> *Receivers;
	const CAtomicInt *Cancel;
	CProgressState *Progress;
	uint32 TestFailReceiver;
	CLightmapContext::TTestFailure TestFailure;
	CAtomicInt Next;
	/// Set when the call ends on an exception of its calling thread: the workers stop as cancelled
	CAtomicInt Abort;
	vector<CMeshLightmapper::CReceiverResult *> Results;
	/// Per slot: whether the result's mesh build is the receiver's geometry, and why it failed when it has
	/// no result (set before Done)
	vector<uint8> Geometry;
	vector<uint8> Failure;
	vector<std::string> FailureMessage;
	CAtomicInt *Done; // per slot: 1 when its result is in Results
	/// The slots in the order they were finished: entry k is the slot + 1 of the k-th finished, 0 until then
	CAtomicInt Finished;
	CAtomicInt *FinishedSlots;

	CBatch()
	    : RT(nullptr)
	    , Options(nullptr)
	    , Receivers(nullptr)
	    , Cancel(nullptr)
	    , Progress(nullptr)
	    , TestFailReceiver(0)
	    , TestFailure(CLightmapContext::TestFailNone)
	    , Done(nullptr)
	    , FinishedSlots(nullptr)
	{
		Next.store(0);
		Abort.store(0);
		Finished.store(0);
	}
	~CBatch()
	{
		for (uint32 i = 0; i < Results.size(); ++i)
			delete Results[i];
		delete[] Done;
		delete[] FinishedSlots;
	}

	// Calculate receivers until none is left; nothing thrown leaves this function
	void work()
	{
		for (;;)
		{
			int slot = Next.fetchAdd(1);
			if (slot < 0 || slot >= (int)Receivers->size())
				return;
			const uint32 receiver = (*Receivers)[slot];
			CReceiverJob job(*Cancel, &Abort, Progress, (uint32)slot);
			CMeshLightmapper::CReceiverResult *result;
			bool geometry;
			Failure[slot] = (uint8)computeGuarded(*RT, receiver, *Options, job, receiver == TestFailReceiver ? TestFailure : CLightmapContext::TestFailNone,
			    result, geometry, FailureMessage[slot]);
			Geometry[slot] = geometry ? 1 : 0;
			Results[slot] = result;
			Done[slot].store(1);
			const int place = Finished.fetchAdd(1);
			FinishedSlots[place].store(slot + 1);
		}
	}
};

class CBatchRunnable : public IRunnable
{
public:
	CBatchRunnable(CBatch &batch)
	    : m_Batch(batch)
	{
	}
	virtual void run() NL_OVERRIDE { m_Batch.work(); }

private:
	CBatch &m_Batch;
};

/** The workers of a batch and the vertex programs held for it: on every exit of the calling thread's
 *	code (the end, or an exception of the sink or of the progress callback), the workers are stopped
 *	and joined, the vertex programs go back into the scene and the progress callback is called no more;
 *	the results not handed over are deleted with the batch.
 */
class CBatchWorkers
{
public:
	CBatchWorkers(CBatch &batch, CHeldVertexPrograms &held, CProgressState &progress)
	    : m_Batch(batch)
	    , m_Held(held)
	    , m_Progress(progress)
	    , m_Ended(false)
	{
	}

	void start(uint32 threads)
	{
		for (uint32 t = 0; t < threads; ++t)
		{
			m_Runnables.push_back(nullptr);
			m_Runnables.back() = new CBatchRunnable(m_Batch);
			m_Workers.push_back(nullptr);
			m_Workers.back() = IThread::create(m_Runnables.back());
			m_Workers.back()->start();
		}
	}

	/// Every result was handed over
	void end() { m_Ended = true; }

	~CBatchWorkers()
	{
		if (!m_Ended)
		{
			m_Progress.silence();
			m_Batch.Abort.store(1);
		}
		for (uint32 t = 0; t < m_Workers.size(); ++t)
		{
			if (m_Workers[t])
			{
				m_Workers[t]->wait();
				delete m_Workers[t];
			}
		}
		for (uint32 t = 0; t < m_Runnables.size(); ++t)
			delete m_Runnables[t];
		m_Held.restore();
	}

private:
	CBatchWorkers(const CBatchWorkers &);
	CBatchWorkers &operator=(const CBatchWorkers &);

	CBatch &m_Batch;
	CHeldVertexPrograms &m_Held;
	CProgressState &m_Progress;
	vector<CBatchRunnable *> m_Runnables;
	vector<IThread *> m_Workers;
	bool m_Ended;
};

/// Marks the context busy for one call; refused when it already is (Acquired false)
class CBusyCall
{
public:
	explicit CBusyCall(CAtomicInt &busy)
	    : m_Busy(busy)
	    , Acquired(busy.exchange(1) == 0)
	{
	}
	~CBusyCall()
	{
		if (Acquired)
			m_Busy.store(0);
	}

private:
	CBusyCall(const CBusyCall &);
	CBusyCall &operator=(const CBusyCall &);
	CAtomicInt &m_Busy;

public:
	const bool Acquired;
};

const char *s_BusyReason = "the lightmap context is in use by another call (its sink or its progress callback called it, or another thread)";
}

CLightmapContext::CLightmapContext()
    : m_Impl(new CImpl())
{
}

CLightmapContext::~CLightmapContext()
{
	delete m_Impl;
}

bool CLightmapContext::swapScene(CLightmapScene &scene)
{
	CBusyCall busy(m_Impl->Busy);
	if (!busy.Acquired)
	{
		nlwarning("CLightmapContext::swapScene refused: %s", s_BusyReason);
		return false;
	}
	m_Impl->RT.clear();
	m_Impl->Prepared = false;
	std::swap(m_Impl->Scene.ProjectName, scene.ProjectName);
	m_Impl->Scene.Lights.swap(scene.Lights);
	m_Impl->Scene.Occluders.swap(scene.Occluders);
	m_Impl->Scene.Receivers.swap(scene.Receivers);
	return true;
}

const CLightmapScene &CLightmapContext::scene() const
{
	return m_Impl->Scene;
}

void CLightmapContext::setOptions(const CMeshLightmapper::COptions &options)
{
	if (m_Impl->Busy.load() != 0)
	{
		nlwarning("CLightmapContext::setOptions refused: %s", s_BusyReason);
		return;
	}
	m_Impl->Options = options;
}

const CMeshLightmapper::COptions &CLightmapContext::options() const
{
	return m_Impl->Options;
}

void CLightmapContext::setThreadCount(uint32 threads)
{
	if (m_Impl->Busy.load() != 0)
	{
		nlwarning("CLightmapContext::setThreadCount refused: %s", s_BusyReason);
		return;
	}
	m_Impl->Threads = threads ? threads : 1;
}

uint32 CLightmapContext::threadCount() const
{
	return m_Impl->Threads;
}

void CLightmapContext::setResultOrder(TResultOrder order)
{
	if (m_Impl->Busy.load() != 0)
	{
		nlwarning("CLightmapContext::setResultOrder refused: %s", s_BusyReason);
		return;
	}
	m_Impl->Order = order;
}

CLightmapContext::TResultOrder CLightmapContext::resultOrder() const
{
	return m_Impl->Order;
}

void CLightmapContext::setProgressCallback(CMeshLightmapper::IProgressCallback *callback)
{
	if (m_Impl->Busy.load() != 0)
	{
		nlwarning("CLightmapContext::setProgressCallback refused: %s", s_BusyReason);
		return;
	}
	m_Impl->Callback = callback;
}

void CLightmapContext::setTestFailure(uint32 receiver, TTestFailure failure)
{
	if (m_Impl->Busy.load() != 0)
	{
		nlwarning("CLightmapContext::setTestFailure refused: %s", s_BusyReason);
		return;
	}
	m_Impl->TestFailReceiver = receiver;
	m_Impl->TestFailure = failure;
}

bool CLightmapContext::prepare()
{
	CImpl &d = *m_Impl;
	CBusyCall busy(d.Busy);
	if (!busy.Acquired)
	{
		nlwarning("CLightmapContext::prepare refused: %s", s_BusyReason);
		return false;
	}
	d.Prepared = false;
	CProgressState progress(d.Callback, d.Mutex);
	progress.start(CMeshLightmapper::PhasePrepare, 1);

	// The occluders, the exclusions of the lights, the transparency textures (generated at their
	// first hit, as in the original), the triangle hierarchy
	if (!d.RT.build(d.Scene, &d.Cancel))
	{
		d.RT.clear();
		progress.finish();
		return false;
	}
	d.Prepared = true;
	progress.receiverDone(0);
	return true;
}

bool CLightmapContext::isPrepared() const
{
	return m_Impl->Prepared;
}

void CLightmapContext::calculate(uint32 receiver, CMeshLightmapper::CReceiverResult &result)
{
	CImpl &d = *m_Impl;
	CBusyCall busy(d.Busy);
	if (!busy.Acquired || !d.Prepared)
	{
		result = CMeshLightmapper::CReceiverResult();
		result.Receiver = receiver;
		result.Status = CMeshLightmapper::StatusFailed;
		result.Error = !busy.Acquired ? std::string(s_BusyReason) : std::string("the lightmap context is not prepared (CLightmapContext::prepare)");
		return;
	}
	CProgressState progress(d.Callback, d.Mutex);
	progress.start(CMeshLightmapper::PhaseCalculate, 1);
	CReceiverJob job(d.Cancel, nullptr, &progress, 0);
	CMeshLightmapper::CReceiverResult *computed;
	bool geometry;
	std::string message;
	const TWorkFailure failure = computeGuarded(d.RT, receiver, d.Options, job, receiver == d.TestFailReceiver ? d.TestFailure : TestFailNone, computed,
	    geometry, message);
	if (computed)
	{
		std::swap(result, *computed);
		delete computed;
	}
	else
	{
		makeFailedResult(d.Scene, receiver, failure, message, result, geometry);
	}
	progress.receiverDone(0);
	progress.finish();
}

bool CLightmapContext::calculate(const vector<uint32> &receivers, CMeshLightmapper::IResultSink &sink)
{
	CImpl &d = *m_Impl;
	CBusyCall busy(d.Busy);
	if (!busy.Acquired)
	{
		// the sink is not called: it may be the caller
		nlwarning("CLightmapContext::calculate refused: %s", s_BusyReason);
		return false;
	}
	if (!d.Prepared)
	{
		for (uint32 i = 0; i < receivers.size(); ++i)
		{
			CMeshLightmapper::CReceiverResult result;
			result.Receiver = receivers[i];
			result.Status = CMeshLightmapper::StatusFailed;
			result.Error = "the lightmap context is not prepared (CLightmapContext::prepare)";
			sink.receiverDone(result);
		}
		return false;
	}
	CProgressState progress(d.Callback, d.Mutex);
	progress.start(CMeshLightmapper::PhaseCalculate, (uint32)receivers.size());

	if (d.Threads <= 1 || receivers.size() <= 1)
	{
		for (uint32 i = 0; i < receivers.size(); ++i)
		{
			CMeshLightmapper::CReceiverResult result;
			CReceiverJob job(d.Cancel, nullptr, &progress, i);
			CMeshLightmapper::CReceiverResult *computed;
			bool geometry;
			std::string message;
			const TWorkFailure failure = computeGuarded(d.RT, receivers[i], d.Options, job,
			    receivers[i] == d.TestFailReceiver ? d.TestFailure : TestFailNone, computed, geometry, message);
			if (computed)
			{
				std::swap(result, *computed);
				delete computed;
			}
			else
			{
				makeFailedResult(d.Scene, receivers[i], failure, message, result, geometry);
			}
			progress.receiverDone(i);
			sink.receiverDone(result);
		}
	}
	else
	{
		CBatch batch;
		batch.RT = &d.RT;
		batch.Options = &d.Options;
		batch.Receivers = &receivers;
		batch.Cancel = &d.Cancel;
		batch.Progress = &progress;
		batch.TestFailReceiver = d.TestFailReceiver;
		batch.TestFailure = d.TestFailure;
		batch.Results.resize(receivers.size(), nullptr);
		batch.Geometry.resize(receivers.size(), 0);
		batch.Failure.resize(receivers.size(), WorkFailureNone);
		batch.FailureMessage.resize(receivers.size());
		batch.Done = new CAtomicInt[receivers.size()];
		batch.FinishedSlots = new CAtomicInt[receivers.size()];
		for (uint32 i = 0; i < receivers.size(); ++i)
		{
			batch.Done[i].store(0);
			batch.FinishedSlots[i].store(0);
		}

		// The workers copy the receivers' mesh builds: their vertex programs stay with this thread. The
		// workers are joined and the vertex programs put back on every way out of this block.
		CHeldVertexPrograms held(d.Scene);
		CBatchWorkers workers(batch, held, progress);
		held.take(receivers);
		workers.start(std::min(d.Threads, (uint32)receivers.size()));

		// Hand the results over one at a time, in the order of the list or as they are finished
		const bool asFinished = d.Order == ResultsAsFinished;
		for (uint32 i = 0; i < receivers.size(); ++i)
		{
			uint32 slot = i;
			if (asFinished)
			{
				int finished;
				while ((finished = batch.FinishedSlots[i].load()) == 0)
					nlSleep(1);
				slot = (uint32)(finished - 1);
			}
			while (!batch.Done[slot].load())
				nlSleep(1);
			CMeshLightmapper::CReceiverResult failed;
			CMeshLightmapper::CReceiverResult *result = batch.Results[slot];
			bool geometry = batch.Geometry[slot] != 0;
			if (!result)
			{
				makeFailedResult(d.Scene, receivers[slot], (TWorkFailure)batch.Failure[slot], batch.FailureMessage[slot], failed, geometry);
				result = &failed;
			}
			held.give(*result, geometry);
			progress.receiverDone(slot);
			sink.receiverDone(*result);
			if (result != &failed)
			{
				batch.Results[slot] = nullptr;
				delete result;
			}
		}
		workers.end();
	}
	progress.finish();
	return d.Cancel.load() == 0;
}

bool CLightmapContext::calculateAll(CMeshLightmapper::IResultSink &sink)
{
	vector<uint32> receivers(m_Impl->Scene.Receivers.size());
	for (uint32 i = 0; i < receivers.size(); ++i)
		receivers[i] = i;
	return calculate(receivers, sink);
}

void CLightmapContext::receiverLights(uint32 receiver, std::vector<uint32> &lights) const
{
	lights.clear();
	const CLightmapScene &scene = m_Impl->Scene;
	if (receiver >= scene.Receivers.size())
		return;
	const CLightmapReceiver &recv = scene.Receivers[receiver];
	// as computeReceiver: this gives no lit result
	if (recv.Geoms.empty())
		return;
	// as calculateLM selects them, for each geometry it calculates
	const size_t geoms = recv.MultiLod ? recv.Geoms.size() : 1;
	std::set<uint32> reachingAny;
	for (size_t g = 0; g < geoms; ++g)
	{
		const CLightmapReceiverGeom &geom = recv.Geoms[g];
		SLMCalc ctx;
		ctx.Options = m_Impl->Options;
		ctx.Job = nullptr;
		vector<SLightBuild> reaching;
		selectReceiverLights(scene, &geom.MeshBuild, &recv.BaseBuild, geom.NodeName, ctx, reaching);
		for (uint32 i = 0; i < reaching.size(); ++i)
			reachingAny.insert(reaching[i].SceneIndex);
	}
	lights.assign(reachingAny.begin(), reachingAny.end());
}

void CLightmapContext::cancel()
{
	m_Impl->Cancel.store(1);
}

void CLightmapContext::clearCancel()
{
	m_Impl->Cancel.store(0);
}

bool CLightmapContext::isCancelled() const
{
	return m_Impl->Cancel.load() != 0;
}

} // NL3D

/* End of mesh_lightmapper.cpp */
