// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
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

#ifndef NL_MESH_LIGHTMAPPER_H
#define NL_MESH_LIGHTMAPPER_H

#include "nel/misc/types_nl.h"
#include "nel/misc/bitmap.h"
#include "nel/misc/rgba.h"
#include "nel/misc/smart_ptr.h"
#include "nel/3d/lightmap_scene.h"
#include "nel/3d/texture_file.h"

#include <string>
#include <vector>

namespace NL3D
{

/**
 * Standalone mesh lightmapper — the lightmap computation the reference exporter plugin ran at
 * export time (nel_mesh_lib calc_lm/calc_lm_plane/calc_lm_rt), ported onto pure NeL types.
 * Operates on a CLightmapScene (the 1_export scene-graph intermediate): per receiver
 * geometry, computes the lightmap layers (one per light group/animation), packs them into
 * lightmap textures, rewrites the receiver's lightmap UV channel to the packed atlas, and gives
 * the LightMap-shaded material setup (textures, LMC compression, light info map). The
 * receiver's CMeshBuild/CMeshBaseBuild come out ready for the normal shape build (CMesh::build
 * & co — which is why the input is pre-build state).
 *
 * The algorithm is a faithful port of the original: same face grouping (material,
 * smoothing group, planarity), same lumel-space normalization, same plane packing, same
 * two-pass lighting with oversampling, same raytraced shadows with transparency sampling.
 * Do not "improve" it here. What was validated: the output of the port, through the lightmap
 * scene files of the headless exporter, against the lightmaps of the reference exporter plugin
 * over 108 scenes and 1012 receivers (pipeline_max_corpus_test/lightmap_corpus.py, July 2026: of
 * the lightmap textures 445 byte-identical, 97 within its tolerance, 615 the same once repacked
 * and 865 beyond it; the light lists of 837 of 870 logs the same). The stained glass tint was
 * missing from the port's side of that comparison: the scene files carry the flag from version 1.
 * Later changes keep the output of the port byte for byte, but for corrected defects.
 *
 * A calculation runs in a CLightmapContext, in memory: nothing is read from or written to disk
 * except the transparency textures of the shadow-casting materials, which the calculation loads
 * through NLMISC::CPath at their first hit, as the original did. The writing of the lightmap
 * textures and logs is the caller's (shape_lightmapper writes exactly the files of the export).
 */
class CMeshLightmapper
{
public:
	/// Build-step options (from the project build configuration, not from the scene file)
	struct COptions
	{
		/// Compute raytraced shadows
		bool			bShadow;
		/// Lumel size in world units (0.25 = 4 lumels per meter)
		float			rLumelSize;
		/// Oversampling factor (1, 2, 4 or 8)
		sint32			nOverSampling;
		/// Lighting mode: 0 = normal, 1 = soft shadows on directional lights
		sint32 nExportLighting;
		/// Nearest-filter debug mode flag stored on the generated textures
		bool bShowLumel;

		COptions()
		{
			bShadow = false;
			rLumelSize = 0.25f;
			nOverSampling = 1;
			nExportLighting = 0;
			bShowLumel = false;
		}
	};

	/// What a context is doing
	enum TPhase
	{
		PhasePrepare = 0, ///< building the scene-wide data (CLightmapContext::prepare)
		PhaseCalculate, ///< calculating receivers
		PhaseDone ///< finished (or cancelled)
	};

	struct CProgress
	{
		TPhase Phase;
		/// Done part of the phase, 0 to 1. Within a phase it never decreases, and the phases come
		/// in the order of TPhase.
		float Fraction;
		/// Receivers finished and to calculate in the calculate call (0 when preparing)
		uint32 ReceiversDone;
		uint32 ReceiversTotal;
	};

	/// Progress of a context
	class IProgressCallback
	{
	public:
		virtual ~IProgressCallback() { }
		/** Called by the threads that prepare and calculate, never by two at the same time.
		 *	Keep it short. It must not call the context but for CLightmapContext::cancel (another
		 *	call is refused: CLightmapContext's threading). It may throw. A call from within a
		 *	receiver's calculation (its fraction, on whichever thread calculates it) makes that
		 *	receiver fail with the exception's message. The other calls (the start of a phase, a
		 *	receiver done, the end) are on the thread that called prepare or calculate: the exception
		 *	leaves that call, after its workers were stopped and joined and the scene was put back as
		 *	it was; the context stays usable (a calculate left so delivered only part of its results).
		 */
		virtual void progress(const CProgress &progress) = 0;
	};

	enum TStatus
	{
		StatusLit = 0, ///< lightmaps computed (a multi-LOD receiver: for at least one of its levels)
		StatusNoLightmapFaces, ///< no face has a LightMap material: the shape builds unlit
		StatusNoMapping, ///< the lightmap UVs are missing or out of range: the shape builds unlit
		StatusNoGeometry, ///< the receiver has no geometry
		StatusCancelled, ///< the calculation was cancelled
		StatusFailed ///< the calculation failed, Error says why
	};

	/// Short name of a status ("lit", "no-lightmap-faces", ...)
	static const char *statusName(TStatus status);

	/// A light of a layer, in the order of the light list log
	struct CLayerLight
	{
		std::string Name;
		uint32 LightGroup;
		std::string AnimatedLight;
	};

	/// A kept lightmap layer of a receiver (layers that are black everywhere are dropped)
	struct CLayer
	{
		/// Index of the layer among the receiver's light keys (dropped layers count)
		uint32 Layer;
		/// The lightmap stage the layer has on the receiver's LightMap materials
		uint32 Stage;
		/// The layer key: the light group and animated light of its first light. HasLights is
		/// false only for a layer without lights (then the materials get no light info).
		bool HasLights;
		uint32 LightGroup;
		std::string AnimatedLight;
		std::vector<CLayerLight> Lights;
		/// Name of the lightmap texture (the file the export writes, without directory)
		std::string TextureName;
		/// 8-bit compressed layer and its colours (ambient as set on the material, halved)
		bool Compressed;
		NLMISC::CRGBA LmcAmbient;
		NLMISC::CRGBA LmcDiffuse;
		/// The pixels, RGBA (the alpha is the coverage mask): the content of the texture file
		NLMISC::CBitmap Bitmap;
		/// The texture the materials get: its name and upload settings, no pixels. A viewer gives
		/// the materials its own texture of Bitmap instead.
		NLMISC::CSmartPtr<CTextureFile> Texture;

		CLayer();
	};

	/// Time spent per phase of a receiver and its sizes
	enum TStat
	{
		StatLights = 0, ///< the lights that reach the receiver
		StatWorld, ///< the receiver's raytrace world
		StatFaces, ///< lightmapped faces, mapping check, light keys
		StatSmooth, ///< grouping the faces by smoothing
		StatPlanes, ///< the charts (planes) and their per-layer copies
		StatLight1, ///< lighting the chart interiors (rays)
		StatLight2, ///< lighting the chart borders (rays)
		StatOverSample, ///< the oversampling passes
		StatUniform, ///< collapsing uniform charts
		StatPack, ///< packing the charts in the atlas
		StatOutput, ///< the layer bitmaps and the material setup
		StatCount
	};

	struct CStats
	{
		double Seconds[StatCount];
		double Total;
		uint64 Rays;
		uint64 Tested; ///< triangles tested by the point and spot light rays
		uint32 Faces;
		uint32 Lights;
		uint32 Layers;
		uint32 Planes;
		uint32 WorldMeshes;
		uint32 AtlasWidth;
		uint32 AtlasHeight;

		CStats();
		static const char *name(TStat stat);
		/// Adds the times and the counts of another calculation (the largest atlas is kept)
		void add(const CStats &other);
	};

	/** A level of a multi-LOD receiver: the geometry of one slot of its shape (a CLightmapReceiverGeom),
	 *	calculated as the export plugin calculated each slot of such a shape: on its own, its lightmaps
	 *	named after the node of the slot, its LightMap materials those of its span of the receiver's base.
	 */
	struct CLevelResult
	{
		/// Index in CLightmapReceiver::Geoms: the slot of the shape
		uint32 Geom;
		/// The node of the slot (CLightmapReceiverGeom::NodeName)
		std::string NodeName;
		/// StatusLit, StatusNoLightmapFaces or StatusNoMapping; the receiver's status when it was
		/// cancelled or failed
		TStatus Status;
		/// The geometry of the slot, lightmapped when Status is StatusLit, else as in the scene
		CMesh::CMeshBuild MeshBuild;
		/// Kept layers, in stage order
		std::vector<CLayer> Layers;
		/// The span of the level's materials in the base (CLightmapReceiverGeom::FirstMaterial and NumMaterials)
		uint32 FirstMaterial;
		uint32 NumMaterials;
		CStats Stats;

		CLevelResult();
	};

	/// The result of one receiver
	struct CReceiverResult
	{
		/// Index in CLightmapScene::Receivers
		uint32 Receiver;
		std::string NodeName;
		TStatus Status;
		std::string Error;
		/// The receiver's geometry (its first geom), lightmapped when Status is StatusLit, else as
		/// in the scene: the mesh build of the shape. Empty for a multi-LOD receiver (Levels).
		CMesh::CMeshBuild MeshBuild;
		/// Kept layers, in stage order. Empty for a multi-LOD receiver (Levels).
		std::vector<CLayer> Layers;
		/// First material of the geometry's span (CLightmapReceiverGeom::FirstMaterial) and their number
		/// (CLightmapReceiverGeom::NumMaterials; 0: to the end of the base)
		uint32 FirstMaterial;
		uint32 NumMaterials;
		/** A multi-LOD receiver (CLightmapReceiver::MultiLod): its levels, one per geometry of the receiver,
		 *	in the order of its Geoms (the slots of the shape). Status is then StatusLit when a level is lit,
		 *	else the status of the first level, and Stats holds the levels' added up. A cancelled or failed
		 *	receiver's levels hold the geometries as in the scene. Empty for any other receiver.
		 */
		std::vector<CLevelResult> Levels;
		CStats Stats;

		CReceiverResult();
		/** Sets up the LightMap materials of a copy of the receiver's base build as the export
		 *	did (lightmap stages, compression colours, light info map, unlit and white); for a
		 *	multi-LOD receiver those of each lit level, each in its span, in the order of the
		 *	levels. Does nothing unless Status is StatusLit.
		 */
		void applyToBaseBuild(CMeshBase::CMeshBaseBuild &baseBuild) const;
	};

	/// Receives the results of CLightmapContext::calculate
	class IResultSink
	{
	public:
		virtual ~IResultSink() { }
		/** Called on the thread that called calculate, one result at a time, in the order of the
		 *	list or as the receivers are finished (CLightmapContext::setResultOrder). The result may
		 *	be swapped out; it is destroyed after the call. It must not call the context but for
		 *	scene(), receiverLights() and cancel(): another call is refused (CLightmapContext's
		 *	threading), as workers still use the scene and its prepared data. It may throw: the
		 *	exception leaves calculate after its workers were stopped and joined and the scene was put
		 *	back as it was; the results not delivered are dropped and the context stays usable.
		 */
		virtual void receiverDone(CReceiverResult &result) = 0;
	};

	/// The object-to-world matrix of a mesh build (default transform composition)
	static NLMISC::CMatrix getObjectToWorldMatrix(const CMesh::CMeshBuild *pMB,
		const CMeshBase::CMeshBaseBuild *pMBB);

	/// Transform a mesh build's vertices and normals to world coordinates (in place)
	static void convertToWorldCoordinate(CMesh::CMeshBuild *pMB,
		CMeshBase::CMeshBaseBuild *pMBB,
		const NLMISC::CVector &translation = NLMISC::CVector(0.0f, 0.0f, 0.0f));
};

/**
 * One lightmap calculation over one scene, in memory.
 *
 * The context owns its scene (swapScene). prepare() builds the scene-wide data once: the
 * occluders, the exclusions of the lights, the triangle hierarchy of the raytrace. Then
 * calculate() computes receivers, one or a set, on one or several threads; a receiver's result
 * depends only on the scene and the options, never on the receivers calculated before it, their
 * order or the thread count. The scene is only read: a receiver can be calculated again, with
 * other options; another scene needs swapScene and prepare again.
 *
 * Threads: a context is used from one thread at a time (cancel() from any thread). While it
 * prepares or calculates, the other threads must not change its scene, nor touch the textures
 * of the scene's materials (no driver upload or release of them: keep them out of any rendered
 * shape; the calculation generates the transparency textures and reads their pixels), nor the
 * mesh vertex programs of the receivers' mesh builds (a result's mesh build is a copy that
 * shares them), nor change the NLMISC::CPath search paths (the textures are looked up while
 * calculating). The workers change no reference count of the scene's objects: a calculate call
 * on several threads takes the vertex programs out of the receivers' mesh builds before its
 * workers start, gives each result its receiver's on the calling thread before the sink gets it,
 * and puts them back when the workers are done; the results' lightmap textures are new objects.
 * The context keeps no other state shared with NL3D: no
 * driver, scene or texture manager is used, and two contexts may run at the same time on scenes
 * that share no texture object and no vertex program (a copy of a CLightmapScene shares the
 * textures of its materials, which a context generates, and the vertex programs of its receivers,
 * whose reference counts the calling threads change: collect or load each scene apart). The texture files are found
 * through NLMISC::CPath and read as by the asynchronous loading, which allows it.
 *
 * While prepare, calculate or swapScene runs, another of these calls, or a setter, is refused (a
 * warning says why; prepare and swapScene return false, calculate returns false without calling the
 * sink, the one-receiver calculate gives a failed result): the sink, the progress callback or another
 * thread calling the context would otherwise free or change what the workers use. Nothing thrown on a
 * worker leaves it: a receiver whose calculation throws (out of memory included) comes as a failed
 * result with the reason; an exception of the sink or the progress callback on the calling thread
 * leaves the call once its workers are joined and the scene is as it was.
 */
class CLightmapContext
{
public:
	/// The order the results of a calculate call over several receivers reach the sink in
	enum TResultOrder
	{
		/// The order of the list (the default: a tool's outputs and logs keep their order)
		ResultsInListOrder = 0,
		/// As the receivers are finished (a view that shows each result as soon as it can): a large
		/// receiver early in the list holds back no other
		ResultsAsFinished
	};

	CLightmapContext();
	~CLightmapContext();

	/** A hook for the tests of the failure paths alone (those of this library and of its callers): how
	 *	the calculation of one receiver is made to throw on the thread that calculates it, before it
	 *	starts. It changes nothing unless setTestFailure sets it; no tool sets it.
	 */
	enum TTestFailure
	{
		TestFailNone = 0,
		/// a std::runtime_error
		TestFailException,
		/// a std::bad_alloc
		TestFailOutOfMemory,
		/// a value of a type that is no exception class
		TestFailOther
	};

	/// Gives the context a scene, swapped in (scene gets the previous one). The context is no
	/// longer prepared. False, nothing swapped, when refused (a call in progress).
	bool swapScene(CLightmapScene &scene);
	const CLightmapScene &scene() const;

	void setOptions(const CMeshLightmapper::COptions &options);
	const CMeshLightmapper::COptions &options() const;

	/// Threads of a calculate call over several receivers (0 or 1: the calling thread)
	void setThreadCount(uint32 threads);
	uint32 threadCount() const;

	/// The order of the results of a calculate call over several receivers (on one thread both are
	/// the order of the list). The results are the same in either order.
	void setResultOrder(TResultOrder order);
	TResultOrder resultOrder() const;

	/// Progress callback (nullptr for none); the context does not own it
	void setProgressCallback(CMeshLightmapper::IProgressCallback *callback);

	/// The hook of the tests of the failure paths (TTestFailure): the calculation of this receiver
	/// throws; TestFailNone, the default, for none.
	void setTestFailure(uint32 receiver, TTestFailure failure);

	/** Builds the scene-wide data. Returns false when cancelled (the context is then not
	 *	prepared) or refused. Again only after the scene changed.
	 */
	bool prepare();
	bool isPrepared() const;

	/// One receiver, on the calling thread; the context must be prepared
	void calculate(uint32 receiver, CMeshLightmapper::CReceiverResult &result);

	/** Several receivers (indices into the scene's receivers), on threadCount() threads. The
	 *	results go to the sink on the calling thread, one at a time, in the order resultOrder()
	 *	says. When cancelled, the receivers not finished come with StatusCancelled and it returns
	 *	false; refused, it returns false and calls the sink for none.
	 */
	bool calculate(const std::vector<uint32> &receivers, CMeshLightmapper::IResultSink &sink);
	/// Every receiver of the scene, listed in order
	bool calculateAll(CMeshLightmapper::IResultSink &sink);

	/** The lights of the scene that reach a receiver, as its calculation selects them (indices
	 *	into the scene's lights, in their order): not excluded from the receiver by name, and an
	 *	ambient or directional light, or a point or spot light whose range meets the receiver's
	 *	box. A receiver's result depends on these lights only, with the occluders and the options:
	 *	when another light of the scene is added, removed or changed, its result stays the same.
	 *	For a multi-LOD receiver, the lights that reach any of its levels. Empty for a receiver
	 *	without geometry. Needs no prepare; not while the context calculates.
	 */
	void receiverLights(uint32 receiver, std::vector<uint32> &lights) const;

	/** Stops prepare or calculate as soon as possible (a fraction of a second); from any thread.
	 *	The context stays usable: clearCancel() before the next call.
	 */
	void cancel();
	void clearCancel();
	bool isCancelled() const;

private:
	CLightmapContext(const CLightmapContext &);
	CLightmapContext &operator=(const CLightmapContext &);

	struct CImpl;
	CImpl *m_Impl;
};

} // NL3D

#endif // NL_MESH_LIGHTMAPPER_H

/* End of mesh_lightmapper.h */
