// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2020-2026  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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

#ifndef NL_MESH_LIGHTMAPPER_RT_H
#define NL_MESH_LIGHTMAPPER_RT_H

// Private header of the CMeshLightmapper port (source: nel_mesh_lib calc_lm_rt.h).
//
// The original built, for every receiver, a raytrace world of the whole scene: a world-space
// copy of every occluder that interacts with one of the receiver's lights, and one accelerator
// per light over all their faces. Here the scene-wide part is built once per scene (CRTScene:
// the occluders, the transparency textures, a triangle hierarchy over every shadow-casting
// triangle), and a receiver's world (CRTWorld) only holds what depends on the receiver: the
// lights as they reach it, which occluders take part, its own geometry, the vertices of the
// occluders its rays touch in its precision frame, and the directional light accelerators.
//
// The results are the original's, bit for bit: the precision frame of each receiver (every
// position translated by the receiver's integer position, the vGlobalPos of the original) is
// kept, the directional accelerators are built as before, and a point or spot light ray tests
// exactly the triangles the original accelerator held in the ray's grid cell, in the order it
// tested them (see CRTWorld::raytrace). The hierarchy only finds them faster: it returns every
// triangle a ray can hit within the tolerance of NLMISC::CTriangle::intersect, and each one is
// kept only if the original grid cell held it.

#include "nel/3d/mesh.h"
#include "nel/3d/quad_grid.h"
#include "nel/3d/lightmap_scene.h"

#include "nel/misc/vector.h"
#include "nel/misc/matrix.h"
#include "nel/misc/aabbox.h"
#include "nel/misc/bsphere.h"
#include "nel/misc/triangle.h"
#include "nel/misc/plane.h"
#include "nel/misc/uv.h"

#include <set>
#include <string>
#include <vector>

#include "nel/misc/atomic.h"
#include "nel/misc/mutex.h"

namespace NL3D
{

// ***********************************************************************************************
/// A scene light as it reaches one receiver (the original's SLightBuild): positions are in the
/// receiver's precision frame, and a directional light carries the receiver's cylinder.
struct SLightBuild
{
	enum
	{
		LightAmbient = CLightmapLight::LightAmbient,
		LightPoint = CLightmapLight::LightPoint,
		LightDir = CLightmapLight::LightDir,
		LightSpot = CLightmapLight::LightSpot
	};

	const CLightmapLight *Src;
	uint32 SceneIndex;

	CLightmapLight::EType Type;
	NLMISC::CVector Position;
	NLMISC::CVector Direction;
	float rRadiusMin, rRadiusMax;
	float rHotspot, rFallof;
	NLMISC::CRGBA Ambient;
	NLMISC::CRGBA Diffuse;
	NLMISC::CRGBA Specular;
	bool bCastShadow;
	bool bAmbientOnly;
	float rMult;
	const NLMISC::CBitmap *ProjBitmap;
	NLMISC::CMatrix mProj;
	float rSoftShadowRadius;
	float rSoftShadowConeLength;
	uint32 LightGroup;

	/// Directional light accelerator: radius of the receiver's cylinder
	float rDirRadius;

	SLightBuild();
	void init(const CLightmapLight &src, uint32 sceneIndex);
};

// ***********************************************************************************************
// Light representation for the raytrace
class CRTLight
{

public:

	enum EType { RTLightAmbient, RTLightPoint, RTLightDir, RTLightSpot };
	EType Type;
	NLMISC::CVector Position;
	NLMISC::CVector Direction;

	float rSoftShadowRadius;
	float rSoftShadowConeLength;
};

// ***********************************************************************************************
/** A ray is a cone/cylinder coming from the vertex to evaluate against a directional light
 *	The cone start at vertex, and end at a certain distance, then start the cylinder.
 *	This is to allow fast grid lookup acceleration (a "cone only" shape may produce a to big radius for grid lookup with large scene)
 */
class CRTRay
{

public:

	void initDirectionnal	(uint32 nNbSide, const NLMISC::CVector &vVertex, const NLMISC::CVector &lightDir, float rRadius, float rDistCyl);

	void clip	(const NLMISC::CTriangle& t); // Warning : t is transformed with the _InvVertexMat matrix

	float getArea ();

private:

	NLMISC::CMatrix			_InvVertexMat;
	float					_DistCyl;
	// Cone and Cylinder Clipping pyramids
	enum	{NumConePlanes= 2, NumCylinderPlanes= 1};
	NLMISC::CPlane			_ConePyramid[NumConePlanes];
	NLMISC::CPlane			_CylinderPyramid[NumCylinderPlanes];

public:

	// Representation of a convex shape
	struct SConvexShape
	{
		std::vector<NLMISC::CUV> Vertices;
	};

	std::vector<SConvexShape> Shapes;

private:

	void	clipProjected(const NLMISC::CVector &v0, const NLMISC::CVector &v1, const NLMISC::CVector &v2);

	bool isShapeMustBeClippedByTriangle (SConvexShape&scs, NLMISC::CUV tri[3]);
	void clipShape (SConvexShape& ShapeIn, NLMISC::CUV Tri[3], std::vector<SConvexShape> &ShapesOut);
	NLMISC::CUV getLineIntersection (const NLMISC::CUV &l1p1, const NLMISC::CUV &l1p2,
									const NLMISC::CUV &l2p1, const NLMISC::CUV &l2p2);

	void weldVertices (SConvexShape&scs);
};

// ***********************************************************************************************
// An element of the accelerators: a face, the world-space vertices of its mesh, its materials
struct SGridCell
{
	const NL3D::CMesh::CFace *pF;
	const NLMISC::CVector *Vertices;
	const NL3D::CMeshBase::CMeshBaseBuild *pMBB;
};

// ***********************************************************************************************
// Light accelerator interface to speed up raytrace
class IRTLightAccel
{
public:
	virtual ~IRTLightAccel() { }

	// Creation
	virtual void		insert (NLMISC::CTriangle &tri, SGridCell &cell) = 0;

	// Selection
	virtual void		select (NLMISC::CVector &v) = 0;
	virtual void		select (NLMISC::CVector &v, float rRadius) = 0;
	virtual SGridCell	getSel() = 0;
	virtual void		nextSel() = 0;
	virtual bool		isEndSel() = 0;
};

// ***********************************************************************************************
// Light accelerator for directionnal lights
class CRTLightAccelDir : public IRTLightAccel
{

public:

	float rMin, rMax;	// distance min and max from the light position to clip all rays
						// the distance is given in the direction of the light direction

public:

	// Creation
	CRTLightAccelDir();
	virtual ~CRTLightAccelDir() NL_OVERRIDE;

	void		create (int nSize, float rRadius, NLMISC::CVector &vDirection);
	void		insert (NLMISC::CTriangle &tri, SGridCell &cell) NL_OVERRIDE;

	// Selection
	void		select (NLMISC::CVector &v) NL_OVERRIDE;
	void		select (NLMISC::CVector &v, float rRadius) NL_OVERRIDE;
	SGridCell	getSel () NL_OVERRIDE;
	void		nextSel () NL_OVERRIDE;
	bool		isEndSel () NL_OVERRIDE;

private:

	NL3D::CQuadGrid<SGridCell> grid;
	NLMISC::CMatrix invMat;
	NL3D::CQuadGrid<SGridCell>::CIterator itSel;

};

// ***********************************************************************************************
/** The cells of the original point and spot light accelerator: six 64x64 quad grids on the faces
 *	of a cube around the light. A triangle (relative to the light) is held by the cells of the
 *	bounding box of its projection on each face, a ray (relative to the light) selects the one
 *	cell its end point projects in. Same planes, bases and arithmetic as the original insertion
 *	and selection; constant, shared by every light and receiver.
 */
class CRTPointCells
{
public:
	CRTPointCells();

	/// The grid and the cell a ray selects (false when the vector is in no grid, a NaN vector)
	bool locate(const NLMISC::CVector &v, uint32 &grid, sint32 &cellX, sint32 &cellY) const;

	/// Does the original accelerator hold the triangle in that cell of that grid?
	bool holds(const NLMISC::CTriangle &tri, uint32 grid, sint32 cellX, sint32 cellY) const;

private:
	enum
	{
		GridCount = 6,
		GridSize = 64
	};
	NLMISC::CMatrix _Basis[GridCount];
	NLMISC::CPlane _Pyramid[GridCount][4];
	NLMISC::CPlane _GridPlane[GridCount];
	float _EltSize;

	void selectQuads(uint32 grid, const NLMISC::CVector &bboxmin, const NLMISC::CVector &bboxmax,
	    sint &x0, sint &x1, sint &y0, sint &y1) const;
};

// ***********************************************************************************************
/** Bounding volume hierarchy over triangles, in absolute double precision coordinates, with
 *	conservative boxes: a query returns every triangle whose box meets the segment.
 */
class CRTTriangleBVH
{
public:
	struct CRef
	{
		uint32 Mesh;
		uint32 Face;
	};

	CRTTriangleBVH();

	void clear();
	/// A triangle with its box (built by triangleBox); unbounded triangles are always returned
	void add(uint32 mesh, uint32 face, const double bmin[3], const double bmax[3], bool unbounded);
	void build();
	bool empty() const { return _Refs.empty() && _Always.empty(); }
	uint32 size() const { return (uint32)(_Refs.size() + _Always.size()); }
	/// Triangles without a useful bound, returned by every query
	uint32 unboundedCount() const { return (uint32)_Always.size(); }

	/// Appends to out every triangle whose box meets the segment p0 + t * (p1 - p0), t in [t0, t1],
	/// and the unbounded triangles when withUnbounded
	void query(const double p0[3], const double p1[3], double t0, double t1, std::vector<CRef> &out,
	    bool withUnbounded = true) const;
	const std::vector<CRef> &unbounded() const { return _Always; }

	/** The box of every point NLMISC::CTriangle::intersect accepts as a hit on the triangle a, b, c
	 *	(absolute coordinates) when it is computed in single precision in a frame whose vertices
	 *	differ from these by at most shapeMargin, with an evaluation error of at most evalMargin.
	 *	Returns false when no useful bound exists (the triangle must then be added as unbounded).
	 */
	static bool triangleBox(const double a[3], const double b[3], const double c[3], double shapeMargin,
	    double evalMargin, double bmin[3], double bmax[3]);

private:
	struct CNode
	{
		float Min[3];
		float Max[3];
		uint32 First; // leaf: first ref; inner node: right child (the left child follows the node)
		uint32 Count; // leaf: number of refs; inner node: 0
	};
	struct CItem
	{
		CRef Ref;
		float Min[3];
		float Max[3];
		float Center[3];
	};

	std::vector<CItem> _Items;
	std::vector<CRef> _Refs;
	std::vector<float> _RefBoxes; // 6 floats per ref, in _Refs order
	std::vector<CRef> _Always;
	std::vector<CNode> _Nodes;

	uint32 buildNode(uint32 first, uint32 count, uint32 depth);
};

// ***********************************************************************************************
/** The scene-wide part of the raytrace world, built once per scene and then only read: the
 *	occluders as every receiver sees them, the exclusions of the lights, the hierarchy over every
 *	shadow-casting occluder triangle. Several receiver worlds can read it at the same time.
 */
class CRTScene
{
public:
	struct COccluder
	{
		const std::string *Name;
		const CMesh::CMeshBuild *MB;
		const CMeshBase::CMeshBaseBuild *MBB;
		/// CMeshLightmapper::getObjectToWorldMatrix of the occluder
		NLMISC::CMatrix ToWorld;
		/// World box as the original's addMesh computed it, before the receiver's translation
		NLMISC::CAABBox Box;
		/// Casts shadows and has vertices (the original's addMesh filters)
		bool Candidate;
		/// Absolute bounding sphere and largest triangle bounding sphere (directional light culling)
		double SphereCenter[3];
		double SphereRadius;
		double MaxTriangleRadius;
	};

	CRTScene();
	~CRTScene();

	/// Build from a scene; the scene must stay unchanged while this is used. Returns false
	/// when cancelled (cancel is polled).
	bool build(const CLightmapScene &scene, const NLMISC::CAtomicInt *cancel);
	void clear();

	/** A transparency texture of the scene's materials is about to be sampled: generate it at its
	 *	first use, as the original did at its first hit (generating gives the same pixels at any
	 *	time). Several threads may call it.
	 */
	void useTexture(ITexture *texture) const;

	const CLightmapScene *Scene;
	std::vector<COccluder> Occluders;
	/// Per scene light, per occluder: 1 when the light's exclusion list names the occluder
	std::vector<std::vector<uint8> > LightExcludes;
	/// Every triangle of the candidate occluders
	CRTTriangleBVH Triangles;
	/// Bound of the difference between absolute coordinates and those of any receiver frame
	double Margin;
	/// Size of the scene and of its object coordinates (CExtent::size)
	double Extent;
	CRTPointCells PointCells;

	/// Bounds of the absolute coordinates and of the object coordinate terms
	struct CExtent
	{
		double Min[3];
		double Max[3];
		bool Any;
		double ObjectTerm;
		CExtent()
		    : Any(false)
		    , ObjectTerm(0.0)
		{
			Min[0] = Min[1] = Min[2] = Max[0] = Max[1] = Max[2] = 0.0;
		}
		void add(double x, double y, double z);
		/// Diameter of the points plus the largest object term
		double size() const;
	};

private:
	// The slot-0 textures of the blending or alpha tested materials (sorted), and whether each
	// was prepared for sampling
	std::vector<ITexture *> _Textures;
	NLMISC::CAtomicInt *_TextureReady;
	mutable NLMISC::CMutex _TextureMutex;
	CRTScene(const CRTScene &);
	CRTScene &operator=(const CRTScene &);

public:
	/// Absolute coordinates of a mesh's vertices (double), added to the extent
	static void absoluteVertices(const NLMISC::CMatrix &toWorld, const CMesh::CMeshBuild &mb,
	    std::vector<double> &out, CExtent &extent);
	/// Bounding sphere of a set of absolute vertices and the largest triangle bounding sphere
	static void meshSpheres(const std::vector<double> &verts, const CMesh::CMeshBuild &mb,
	    double center[3], double &radius, double &maxTriangleRadius);
	/// Adds every triangle of a mesh to a hierarchy
	static void addTriangles(CRTTriangleBVH &bvh, uint32 mesh, const std::vector<double> &verts,
	    const CMesh::CMeshBuild &mb, double margin);
};

// ***********************************************************************************************
/** The raytrace world of one receiver, over a shared CRTScene. Owned by the thread that computes
 *	the receiver; touches nothing of the shared scene but what it reads.
 */
class CRTWorld
{
public:
	CRTWorld(const CRTScene &scene);
	~CRTWorld();

	/** Build the receiver's world: the occluders not excluded by name and the receiver itself
	 *	(its own pristine build, when its node casts shadows: includeCastShadows) that interact
	 *	with one of the lights, and the directional light accelerators (the original's
	 *	CRTWorld::build).
	 */
	void build(std::vector<SLightBuild> &AllLights, const NLMISC::CVector &trans,
	    const std::set<std::string> &excludeNames,
	    const std::string &includeName,
	    const CMesh::CMeshBuild &includeMB, const CMeshBase::CMeshBaseBuild &includeMBB, bool includeCastShadows);

	// Raytrace the vertex vVertex from light nLightNb
	NLMISC::CRGBAF raytrace(NLMISC::CVector &vVertex, sint32 nLightNb, uint8 &rtVal, bool bSoftShadow);

	/// Number of meshes in the world (the original's vMB), rays cast, triangles tested
	uint32 meshCount() const { return _MeshCount; }
	uint64 Rays;
	uint64 Tested;

private:
	const CRTScene &_Scene;
	NLMISC::CVector GlobalTrans;
	double _Origin[3]; // absolute position of the receiver frame (-GlobalTrans)

	std::vector<uint8> _Admitted; // per scene occluder: in the world
	bool _SelfAdmitted;
	const CMesh::CMeshBuild *_SelfMB;
	const CMeshBase::CMeshBaseBuild *_SelfMBB;
	NLMISC::CMatrix _SelfToWorld;
	// The triangles bounded in the receiver's own frame (exact single precision shapes): the
	// receiver's and the scene triangles the shared hierarchy could not bound
	CRTTriangleBVH _LocalTriangles;
	bool _LocalTrianglesBuilt;
	uint32 _MeshCount;

	// World-space vertices in the receiver frame, per scene occluder and the receiver last,
	// computed when first needed
	std::vector<std::vector<NLMISC::CVector> > _Vertices;
	std::vector<uint8> _VerticesDone;
	// The planes testCell makes of the faces (the same CPlane::make), per mesh when first needed
	std::vector<std::vector<NLMISC::CPlane> > _Planes;
	std::vector<uint8> _PlanesDone;

	// Lights in the world
	std::vector<IRTLightAccel *> vLightAccel; // directional lights only
	std::vector<CRTLight> vLight;
	std::vector<const SLightBuild *> _Lights;
	std::vector<uint8> _SelfExcluded; // per light

	// Query scratch
	struct CCandidate
	{
		uint32 Mesh;
		uint32 Face;
		NLMISC::CVector Hit;
		bool operator<(const CCandidate &o) const { return Mesh != o.Mesh ? Mesh > o.Mesh : Face > o.Face; }
	};
	std::vector<CRTTriangleBVH::CRef> _Query;
	std::vector<CCandidate> _Candidates;

	const std::vector<NLMISC::CVector> &vertices(uint32 mesh);
	const std::vector<NLMISC::CPlane> &planes(uint32 mesh);
	const CMesh::CMeshBuild &meshBuild(uint32 mesh) const;
	const CMeshBase::CMeshBaseBuild &baseBuild(uint32 mesh) const;
	void localTriangles();
	void addLocalTriangle(uint32 mesh, uint32 face);
	void gatherPointCandidates(uint32 nLightNb, NLMISC::CVector &vLightPos, NLMISC::CVector &vVertexPos);
	bool inPointCell(uint32 nLightNb, const CCandidate &c, uint32 grid, sint32 cellX, sint32 cellY);

	// All we need for the raytrace

	void testCell(NLMISC::CRGBAF &retValue, SGridCell &cell, NLMISC::CVector &vLightPos,
	    NLMISC::CVector &vVertexPos, uint8 &rtVal);
	void testCellHit(NLMISC::CRGBAF &retValue, SGridCell &cell, NLMISC::CTriangle &t,
	    NLMISC::CVector &hit, uint8 &rtVal);

	// All we need for the build

	bool intersectionTriangleSphere(NLMISC::CTriangle &t, NLMISC::CBSphere &s) const;

	bool intersectionSphereCylinder(NLMISC::CBSphere &s, NLMISC::CVector &cyCenter,
	    NLMISC::CVector &cyDir, float cyRadius) const;

	bool isInteractionWithLight(const SLightBuild &rSLB, NLMISC::CAABBox &meshBox) const;

	// Conservative test: can a triangle of the mesh pass the directional light's cylinder test?
	bool meshNearCylinder(uint32 mesh, const SLightBuild &rLight) const;
};

} // NL3D

#endif // NL_MESH_LIGHTMAPPER_RT_H

/* End of mesh_lightmapper_rt.h */
