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

#ifndef NL_WATER_MODEL_H
#define NL_WATER_MODEL_H

#include "nel/misc/types_nl.h"
#include "nel/misc/polygon.h"
#include "nel/3d/u_water.h"
//
#include "nel/3d/transform_shape.h"
#include "nel/3d/material.h"
#include "nel/3d/vertex_buffer.h"
#include "nel/3d/texture_emboss.h"
#include "nel/3d/driver.h"
#include "nel/3d/water_reflection_manager.h"


namespace MISC
{
	class CVector;
}

namespace NL3D {


class CWaterPoolManager;
class CWaterShape;
class IDriver;
class CVertexBufferReadWrite;

/**
 * A water surface
 *
 * In order to get precise reflections, we tesselate the shape by projecting it on screen, and by subdividing it by a fixed size grid.
 * For each grid cell :
 * - if it is entirely inside the projected shape, it is displayed as it
 * - if is outside,  no-op
 * - when it intersect the projected shape border, we generate some triangles by clipping the grid cell against the projected shape
 *
 * \author Nicolas Vizerie
 * \author Nevrax France
 * \date 2001
 */
class CWaterModel : public CTransformShape
{
public:
	/// ctor
	CWaterModel();

	// dtor
	~CWaterModel() NL_OVERRIDE;

	// to call the first time after the shape & the matrix  has been set
	void init()
	{
		updateDiffuseMapMatrix(true);
	}

	// register this model
	static void registerBasic();
	static CTransform *creator() { return new CWaterModel; }

	// get default tracks
	virtual ITrack* getDefaultTrack (uint valueId) NL_OVERRIDE;

	/// inherited from UWaterInstance
	virtual uint32	getWaterHeightMapID() const;

	/// inherited from UWaterInstance
	virtual float	getHeightFactor() const;

	/// inherited from UWaterInstance
	virtual float   getHeight(const NLMISC::CVector2f &pos);

	/// inherited from UWaterInstance
	virtual float   getAttenuatedHeight(const NLMISC::CVector2f &pos, const NLMISC::CVector &viewer);

	/// \name CTransform traverse specialisation
	// @{
	virtual void	traverseRender() NL_OVERRIDE;
	virtual	bool	clip() NL_OVERRIDE;
	// @}

	// get num wanted vertices for current frame (& precache clipped triangles)
	uint getNumWantedVertices();

	// fill vertex buffer with this shape datas, and returns pointer to next free location
	uint fillVB(void *dataStart, uint startTri, IDriver &drv);

	/** Whether the water is drawn with the water shader of the driver and the vertex programs of the shape. Where the
	 * display refused one of the programs it is drawn as by a driver without the shader. */
	static bool usesWaterShader(IDriver &drv);

	// setup vertex buffer before render; planarUVs adds a TexCoord0 channel
	// for realtime planar reflection UVs on the water-shader path
	static void setupVertexBuffer(CVertexBuffer &vb, uint numWantedVertices, IDriver *drv, bool baseChannelUVs);
	/** True when this surface wants the per-vertex reflectivity base channel
	  * in the water VB: reflection-capable shapes (fallback continuity) and
	  * shapes flagged for calculated reflectivity over the artist envmap. */
	bool wantsCalcReflectivityUVs() const;
	/** True when this surface may use a realtime planar reflection, and
	  * keeps the calculated reflectivity when it falls back to its envmap:
	  * reflection is enabled in the scene, and the shape has the artist flag,
	  * matches the scene's reflection shape list, or the force-all override
	  * is on. */
	bool isReflectionCapable() const;
	/** Lets the shared water material drop the last realtime reflection
	  * texture it holds, so that freed render targets are released at once
	  * (every water draw sets that stage again before use). */
	static void releasePlanarReflectionTexture();

	// For Debug purpose
	void	debugDumpMem(void* &clippedPolyBegin, void* &clippedPolyEnd);
	void	debugClearClippedPoly();

protected:
	friend class CWaterShape;
	/// Returns false, with nothing set up, when the driver refuses the vertex program
	bool setupMaterialNVertexShader(IDriver *drv, CWaterShape *shape, const NLMISC::CVector &obsPos, bool above, float zHeight);
	//
	void setupSimpleRender(CWaterShape *shape, const NLMISC::CVector &obsPos, bool above);
	// compute the clipped poly for cards that have vertex shaders
	void computeClippedPoly();
	// simple rendering version
	//void doSimpleRender(IDriver *drv);
private:
	static NLMISC::CRefPtr<IDriver> _CurrDrv;
	CSmartPtr<CTextureEmboss> _EmbossTexture;
	// Matrix to compute uv of diffuse map
	NLMISC::CVector2f		  _ColorMapMatColumn0, _ColorMapMatColumn1, _ColorMapMatPos;
	uint64					  _MatrixUpdateDate;
	// vertex buffer for simple rendering
	static CMaterial		  _WaterMat; // STATIC GPU RESOURCE: Blocks multiple driver instances
	static CMaterial		  _SimpleWaterMat; // STATIC GPU RESOURCE: Blocks multiple driver instances
	// grid cells that are exactly inside the poly
	NLMISC::CPolygon2D::TRasterVect	 _Inside;
	sint							 _MinYInside;
	// water surface clipped by frustum
	NLMISC::CPolygon		   _ClippedPoly;
	// active realtime planar reflection for this surface's plane, or NULL
	// (set during getNumWantedVertices() — inside the render traversal,
	// where the traversal camera state is fresh — from the scene's water
	// reflection manager; valid for the current render only)
	const CWaterReflectionManager::CActiveReflection *_PlanarReflection;
	// whether the shape matches the reflection shape list, as of list version
	// _ReflShapesVersion (recomputed when the scene's list changes)
	mutable uint32			   _ReflShapesVersion;
	mutable bool			   _ReflShapeListed;
	// link into list of water model to display
public:
	CWaterModel **_Prev;
	CWaterModel *_Next;
private:
	// clipped tris of the shape after it has been projected on grid, all packed in a single vector
	std::vector<NLMISC::CVector2f> _ClippedTris;
	// for each clipped tri, gives it number of vertices
	std::vector<uint>		   _ClippedTriNumVerts;
	// vertex range into global vb for current render
	uint32					   _StartTri;
	uint32                     _NumTris;
public:
	// for use by CScene
	void unlink();
	void link();
private:
	void updateDiffuseMapMatrix(bool force = false);
	uint fillVBHard(void *dataStart, uint startIndex);
	uint fillVBSoft(void *dataStart, uint startIndex);
};

//=====================================================================================================================

/// This model can create wave where it is located. It has no display...
class CWaveMakerModel : public CTransformShape
{
	public:

	CWaveMakerModel();

	// register this model
	static void		registerBasic();

	static CTransform *creator() { return new CWaveMakerModel; }

	// get default tracks
	virtual ITrack* getDefaultTrack (uint valueId) NL_OVERRIDE;

	/// \name CTransform traverse specialisation
	// @{
	/** this do :
	 *  - call CTransformShape::traverseAnimDetail()
	 *  - perform perturbation
	 */
	virtual void	traverseAnimDetail() NL_OVERRIDE;
	// @}

protected:

	friend class	CWaveMakerShape;
	TAnimationTime  _Time;
	uint64          _LastFrameId; // avoid double-accumulation in stereo
};

// tmp for debug
extern uint8 *waterVBEnd;

} // NL3D


#endif // NL_WATER_MODEL_H

/* End of water_model.h */
