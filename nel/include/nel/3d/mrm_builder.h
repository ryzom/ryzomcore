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

#ifndef NL_MRM_BUILDER_H
#define NL_MRM_BUILDER_H

#include "nel/misc/types_nl.h"
#include "nel/misc/uv.h"
#include "nel/3d/mrm_mesh.h"
#include "nel/3d/mrm_internal.h"
#include "nel/3d/mrm_parameters.h"
#include "nel/3d/mesh.h"
#include "nel/3d/mesh_mrm.h"
#include "nel/3d/mesh_mrm_skinned.h"
#include <map>


namespace NL3D
{



// ***************************************************************************
/**
 * The class for building MRMs.
 * \author Lionel Berenguier
 * \author Nevrax France
 * \date 2000
 */
class CMRMBuilder
{
public:

	/// Constructor
	CMRMBuilder();



	/** Compile a MRM mesh info.
	 *	\param mbuild the input mesh
	 *	\param params the parameters of MRM process.
	 *	\param mrmMesh the result MRM mesh.
	 */
	void	compileMRM( const CMesh::CMeshBuild &mbuild, std::vector<CMesh::CMeshBuild*> &bsList,
						const CMRMParameters &params, CMeshMRMGeom::CMeshBuildMRM &mrmMesh,
						uint numMaxMaterial);



	/** Compile a MRM skinned mesh info.
	 *	\param mbuild the input mesh
	 *	\param params the parameters of MRM process.
	 *	\param mrmMesh the result MRM mesh.
	 */
	void	compileMRM( const CMesh::CMeshBuild &mbuild, std::vector<CMesh::CMeshBuild*> &bsList,
						const CMRMParameters &params, CMeshMRMSkinnedGeom::CMeshBuildMRM &mrmMesh,
						uint numMaxMaterial);

	/// What the last compileMRM did to make each level, for measurements (nothing of it is in the mesh)
	struct CLevelStats
	{
		/// The faces of the level
		uint32 Faces;
		/// The collapses that made it from the next finer level, those of them a mesh interface ordered, and those done
		/// although a guard had pushed them up (no other collapse was left)
		uint32 Collapses, Sewing, Forced;
		/// The collapses each guard pushed up (a collapse may count under several, and again after a change around it)
		uint32 Flips, UvFolds, Links, Crossings, Exposures;
		/// The collapses of two vertices whose skin weights differ by 1 or more (the sum of the differences per matrix)
		uint32 SkinCrossings;
		/// The writes of the level's corners to the blend shape values of a final wedge that another corner (of the
		/// level or of a coarser one) wrote with other values, the wedge being one by the values of the mesh
		/// (buildFinalMRM): the values written last are kept, the others lost
		uint32 BlendShapeConflicts;
		/// The collapses that left a corner of the vertex that went with a UV of its own (edgeDragsUv)
		uint32 UvDrags;
		/// The largest quadric error of a collapse of the level, and the area of the faces of its quadric; the same for the
		/// last collapse of the level
		double MaxError, MaxErrorArea, LastError, LastErrorArea;

		CLevelStats()
		    : Faces(0)
		    , Collapses(0)
		    , Sewing(0)
		    , Forced(0)
		    , Flips(0)
		    , UvFolds(0)
		    , Links(0)
		    , Crossings(0)
		    , Exposures(0)
		    , SkinCrossings(0)
		    , BlendShapeConflicts(0)
		    , UvDrags(0)
		    , MaxError(0.0)
		    , MaxErrorArea(0.0)
		    , LastError(0.0)
		    , LastErrorArea(0.0)
		{
		}
	};
	/// One per level, 0 the coarsest
	const std::vector<CLevelStats> &getLevelStats() const { return _LevelStats; }

	// ****************************
private:
// Mesh Level Part.

	/// \name Mesh Level Tmp Values.
	// @{
	// The vertices of the MRMMesh.
	std::vector<CMRMVertex>		TmpVertices;
	// The attributes of the MRMMesh.
	std::vector<CMRMAttribute>	TmpAttributes[NL3D_MRM_MAX_ATTRIB];
	// The number of used attributes of the MRMMesh.
	sint						NumAttributes;
	// The faces of the MRMMesh.
	std::vector<CMRMFaceBuild>	TmpFaces;
	// Ordered list of Edge collapse.
	TEdgeMap					EdgeCollapses;

	// Say if the current build must compute skinning information.
	bool						_Skinned;
	/// If the current build is skinned, control the quality of the skinning redcution.
	CMRMParameters::TSkinReduction	_SkinReduction;

	/// What each attribute of the mesh is (set by buildMrmBaseMesh)
	enum TAttributeKind
	{
		AttributeNormal,
		AttributeColor,
		AttributeUv
	};
	TAttributeKind _AttributeKinds[NL3D_MRM_MAX_ATTRIB];

	std::vector<CLevelStats> _LevelStats;

	/// The directions of the rays that tell inner vertices and faces (a Fibonacci sphere), and how far off a surface a
	/// ray begins
	std::vector<CVector> _RayDirections;
	float _RayOffset;
	/// The faces of the level whose three vertices are inner, each with, per direction, a face its ray from the centre
	/// meets: -1 none (the face is seen that way), -2 a direction out of the hemisphere of its normal
	std::map<sint, std::vector<sint> > _InnerFaces;

	// @}


	/// \name Edge Cost methods.
	// @{
	bool	vertexHasOneWedge(sint numvertex);
	bool	vertexHasOneMaterial(sint numvertex);
	bool	vertexContinue(sint numvertex);
	bool vertexClosed(sint numvertex);
	bool edgeContinue(const CMRMEdge &edge);
	TEdgeCost computeEdgeCost(const CMRMEdge &edge);
	/// The quadric errors of the vertices, from the planes of the borders, seams and creases of the faces, and their areas
	void initQuadrics();
	/// Where the collapse of the edge puts the vertex it keeps (InterValue: 0 at edge.v0, 1 at edge.v1)
	float edgeInterValue(const CMRMEdge &edge);
	/// The quadric error of the vertex the collapse of the edge makes at that place, and a small part of its length; the
	/// area of the faces of the quadric in area if not NULL
	double edgeError(const CMRMEdge &edge, float interValue, double *area = NULL) const;
	/// The largest distance of the original vertices the two vertices of the edge stand for to the faces around the
	/// vertex its collapse keeps in place, once done
	double edgeBound(const CMRMEdge &edge, float interValue);
	/// Would the collapse of the edge to that place leave a corner of the vertex that goes with a UV wedge no face of the
	/// edge holds (across a seam of the UV set, or a border of materials, from those faces)? The corner keeps its UV at
	/// the place of the vertex kept: the texture of its faces is dragged by the length of the edge.
	bool edgeDragsUv(const CMRMEdge &edge, float interValue);
	/// What a collapse of the edge to that place would break: GuardFlip, a face it keeps turned over; GuardUvFold, a face
	/// it keeps turned over in a UV set; GuardLink, the link condition; GuardCross, a face it keeps crossing another;
	/// GuardExpose, a face of three inner vertices it lets be seen from outside
	enum
	{
		GuardFlip = 1,
		GuardUvFold = 2,
		GuardLink = 4,
		GuardCross = 8,
		GuardExpose = 16
	};
	uint edgeGuards(const CMRMEdge &edge, float interValue);
	/// Put the entries of the edge behind the collapses of the level: tier 1 if its collapse to that place takes an inner
	/// vertex away, else tier 2
	void pushEdgeUp(const CMRMEdge &edge, float interValue);
	/// Tell the inner vertices of the mesh the build begins with (CMRMVertex::Inner)
	void initInnerVertices();
	/// The first face of the level the ray from o along d meets (-1 if none), but the face skip and the faces of the vertex
	/// skipVertex; with a collapse in view (va, vb, p), the faces deleted skipped and the corners on va and vb of the faces
	/// changed moved toward p by along (0 before the collapse, 1 done)
	sint firstFaceMet(const CVector &o, const CVector &d, sint skip, sint skipVertex, const std::vector<sint> *deleted = NULL,
	    const std::vector<sint> *changed = NULL, sint va = -1, sint vb = -1, const CVector *p = NULL, float along = 0.f) const;
	/// Make the entry of the face in _InnerFaces again (its rays and the faces they meet), or take it out if its vertices
	/// are not all inner or it is deleted
	void updateInnerFace(sint face);
	/// Would the collapse of the edge to p, once done or half way through the geomorph, let a face of three inner vertices
	/// be seen from outside (a ray of its hemisphere meet no face where it met one)? edgeFaces: the faces it deletes,
	/// changed: the faces it keeps around the two vertices
	bool edgeExposes(const CMRMEdge &edge, float interValue, const CVector &p, const std::vector<sint> &edgeFaces,
	    const std::vector<sint> &changed) const;
	/// After a collapse that changed the faces of the vertex: their entries in _InnerFaces, and the rays of the others that
	/// met a face changed or deleted
	void updateInnerFacesAfterCollapse(sint vertex);
	// @}


	/// \name Collapse methods.
	// @{
	bool	faceShareWedges(CMRMFaceBuild *face, sint attribId, sint numVertex1, sint numVertex2);
	void	insertFaceIntoEdgeList(CMRMFaceBuild &tmpf);
	void	removeFaceFromEdgeList(CMRMFaceBuild &f);
	sint collapseEdge(const CMRMEdge &edge, float interValue); // return num of deleted faces.
	sint	followVertex(sint i);
	sint	followWedge(sint attribId, sint i);
	CMesh::CSkinWeight	collapseSkinWeight(const CMesh::CSkinWeight &sw1, const CMesh::CSkinWeight &sw2, float InterValue) const;
	// @}


	/// \name Mesh Level methods.
	// @{
	void	init(const CMRMMesh &baseMesh);
	void	collapseEdges(sint nWantedFaces);
	void	makeLODMesh(CMRMMeshGeom &lodMesh);
	void	saveCoarserMesh(CMRMMesh &coarserMesh);
	/// this is the root call to compute a single lodMesh and the coarserMesh from a baseMesh.
	void	makeFromMesh(const CMRMMesh &baseMesh, CMRMMeshGeom &lodMesh, CMRMMesh &coarserMesh, sint nWantedFaces);
	// @}


	void	computeBsVerticesAttributes(std::vector<CMRMMesh> &srcBsMeshs, std::vector<CMRMMesh> &srcBsMeshsMod);
	void	makeCoarserBS (std::vector<CMRMBlendShape> &csBsMeshs);


	/// \name Mesh Interfaces computing
	// @{
	bool						_HasMeshInterfaces;
	// the sewing meshes
	std::vector<CMRMSewingMesh>	_SewingMeshes;
	// The current Lod
	uint						_CurrentLodComputed;

	// true if the build has some Mesh sewing interface setup.
	bool	buildMRMSewingMeshes(const CMesh::CMeshBuild &mbuild, uint nWantedLods, uint divisor);

	// @}


private:
// MRM Level Part.

	/// \name MRM Level Variables.
	// @{
	// Our comparator of CMRMWedgeGeom.
	struct	CGeomPred
	{
		bool	operator()(const CMRMWedgeGeom &a, const CMRMWedgeGeom &b) const
		{
			if(a.Start!=b.Start)
				return a.Start<b.Start;
			return a.End<b.End;
		}
	};

	// The map of geomorph. for one LOD only;
	typedef std::map<CMRMWedgeGeom, sint, CGeomPred>		TGeomMap;
	TGeomMap			_GeomMap;
	// @}


	/// \name MRM Level Methods.
	// @{
	/** build the blend shapes in the same way we constructed the base mesh mrm
	 */
	void buildBlendShapes (CMRMMesh &baseMesh, std::vector<CMesh::CMeshBuild*> &bsList, uint32 VertexFlags);

	/** build all LODs from a baseMesh. NB: the coarsestMesh is stored in lodMeshs[0], and has no geomorph info since it is
	 * the coarsest mesh. nWantedLods are created (including the coarsestMesh).
	 * \param lodMeshs array created by the function (size of nWantedlods).
	 * \param nWantedLods number of LODs wanted.
	 * \param divisor the coarsestMesh will have  baseMesh.Faces.size()/divisor  faces.
	 */
	void	buildAllLods(	const CMRMMesh &baseMesh, std::vector<CMRMMeshGeom> &lodMeshs,
							uint nWantedLods= 10, uint divisor= 50 );

	/** given a list of LODs, compress/reorganize data, and store in finalMRM mesh.
	 *
	 */
	void	buildFinalMRM(std::vector<CMRMMeshGeom> &lodMeshs, CMRMMeshFinal &finalMRM);

	// @}



private:
// Interface to MeshBuild Part.

	/// \name Top Level methods.
	// @{


	/// Temp map Attribute/AttributeId .
	struct	CAttributeKey
	{
		sint		VertexId;
		CVectorH	Attribute;

		bool	operator<(const CAttributeKey &o) const
		{
			if(VertexId!=o.VertexId)
				return VertexId<o.VertexId;
			return Attribute<o.Attribute;
		}
	};
	typedef std::map<CAttributeKey, sint>		TAttributeMap;
	TAttributeMap		_AttributeMap[NL3D_MRM_MAX_ATTRIB];
	sint			findInsertAttributeInBaseMesh(CMRMMesh &baseMesh, sint attId, sint vertexId, const CVectorH &att);
	sint			findInsertNormalInBaseMesh(CMRMMesh &baseMesh, sint attId, sint vertexId, const CVector &normal);
	sint			findInsertColorInBaseMesh(CMRMMesh &baseMesh, sint attId, sint vertexId, CRGBA col);
	sint			findInsertUvwInBaseMesh(CMRMMesh &baseMesh, sint attId, sint vertexId, const NLMISC::CUVW &uvw);
	CRGBA			attToColor(const CVectorH &att) const;
	NLMISC::CUVW	attToUvw(const CVectorH &att) const;


	/** from a meshBuild, compute a CMRMMesh. This is the first stage of the algo.
	 *	\return the vertexFormat supported by CMRMBuilder.
	 */
	uint32			buildMrmBaseMesh(const CMesh::CMeshBuild &mbuild, CMRMMesh &baseMesh);

	/** from a final MRM Mesh representation, compute a CMeshBuildMRM. This is the last stage of the algo.
	 *	\param vbFlags the vertex format returned by earlier call too buildMrmBaseMesh().
	 *	\param nbMats the number of materials of original MeshBuild.
	 */
	void			buildMeshBuildMrm(const CMRMMeshFinal &finalMRM, CMeshMRMGeom::CMeshBuildMRM &mbuild, uint32 vbFlags, uint32 nbMats, const CMesh::CMeshBuild &mb);

	/** from a final MRM Mesh representation, compute a CMeshBuildMRM. This is the last stage of the algo.
	 *	\param vbFlags the vertex format returned by earlier call too buildMrmBaseMesh().
	 *	\param nbMats the number of materials of original MeshBuild.
	 */
	void			buildMeshBuildMrm(const CMRMMeshFinal &finalMRM, CMeshMRMSkinnedGeom::CMeshBuildMRM &mbuild, uint32 vbFlags, uint32 nbMats, const CMesh::CMeshBuild &mb);


	void			normalizeBaseMeshSkin(CMRMMesh &baseMesh) const;
	CMesh::CSkinWeight	normalizeSkinWeight(const CMesh::CSkinWeight &sw) const;

	// @}

};


} // NL3D


#endif // NL_MRM_BUILDER_H

/* End of mrm_builder.h */
