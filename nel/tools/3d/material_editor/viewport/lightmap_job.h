/**
 * \file lightmap_job.h
 * \brief The background lightmap calculation of one document for the lightmap preview: a
 * CLightmapContext on a thread of its own, the results handed to the thread of the window as
 * queued events, with the shapes built and every reference to the calculation's scene removed.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 */

/*
 * Copyright (C) 2026 by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE. If not, see
 * <http://www.gnu.org/licenses/>.
 */

#ifndef NL_MATERIAL_EDITOR_LIGHTMAP_JOB_H
#define NL_MATERIAL_EDITOR_LIGHTMAP_JOB_H

#include <QObject>

#include <nel/misc/types_nl.h>
#include <nel/misc/aabbox.h>
#include <nel/misc/atomic.h>
#include <nel/misc/bitmap.h>
#include <nel/misc/matrix.h>
#include <nel/misc/smart_ptr.h>

#include <nel/3d/frustum.h>
#include <nel/3d/lightmap_scene.h>
#include <nel/3d/mesh_lightmapper.h>

#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace NL3D {
class IShape;
}

namespace NLMTLDOC {
class ILightmapSceneSource;
}

/// The key of a lightmap layer: the light group and the animated light of its lights (the
/// lightmapper makes one layer per key, CMeshLightmapper::CLayer).
struct SLightmapLayerKey
{
	uint32 Group = 0;
	std::string AnimatedLight;

	bool operator==(const SLightmapLayerKey &other) const { return Group == other.Group && AnimatedLight == other.AnimatedLight; }
	bool operator<(const SLightmapLayerKey &other) const
	{
		return Group != other.Group ? Group < other.Group : AnimatedLight < other.AnimatedLight;
	}
};

/// One layer of a scene state: its key and the names of its lights, in the order of the scene, with
/// the index of each among the lights of the collected scene (-1 for a light of the editor).
struct SLightmapLayerInfo
{
	SLightmapLayerKey Key;
	std::vector<std::string> Lights;
	std::vector<sint32> Indices;
};

/// How the editor's Scene lights enter a scene state (the layer rule, decided with the scene's own
/// layers): each in a layer of its own, all in one, none.
enum TLightmapEditorMode
{
	EditorLayersUnknown = 0,
	EditorLayersSeparate,
	EditorLayersShared,
	EditorLayersNone
};

/// A light of the editor a run may add: as it is baked in a layer of its own (white, tinted by the
/// view) and as it is baked in the shared layer (with its colours). The run gives the groups.
struct SLightmapEditorLight
{
	std::string Id;
	uint32 Slot = 0;
	NL3D::CLightmapLight Own;
	NL3D::CLightmapLight Shared;
};

/// The name of a light of the editor in a lightmap scene: this prefix, then its id.
extern const char *LightmapEditorPrefix;

/// One receiver of a scene, as the calculation orders them and the view finds its node.
struct SLightmapReceiverInfo
{
	std::string Name;
	/// The box of its first geometry in the world.
	NLMISC::CAABBox Box;
	uint32 Faces = 0;
	bool MultiLod = false;
};

/// One kept layer of a receiver's result.
struct SLightmapResultLayer
{
	/// The lightmap stage of the receiver's LightMap materials.
	uint32 Stage = 0;
	/// The index of the layer in the layer table of the scene state, which is the light group the
	/// shape's light infos name in the view (CScene::setLightGroupColor).
	uint32 Layer = 0;
	/// 8-bit compressed (LMC): the texture uploads as luminance, the material doubles it.
	bool Compressed = false;
	/// The pixels the standalone lightmapper writes into its texture file.
	NLMISC::CBitmap Bitmap;
	/// The materials of the shape its lightmap goes to: of a multi-LOD shape, those of the level the layer is of
	/// (its span of the base, which the shape keeps in its order); 0 materials for every one of the shape.
	uint32 FirstMaterial = 0;
	uint32 NumMaterials = 0;
};

/// The result of one receiver for the view.
struct SLightmapResult
{
	uint32 Receiver = 0;
	std::string Node;
	NL3D::CMeshLightmapper::TStatus Status = NL3D::CMeshLightmapper::StatusFailed;
	std::string Error;
	/// What the view does not show of the receiver as the lightmapper made it; empty when nothing.
	std::string Note;
	/// The lightmapped shape of the receiver, built as the standalone lightmapper builds it (a multi-LOD
	/// receiver's with its levels, each with its own lightmaps). Its materials hold no texture: the view
	/// gives them its own (the document's textures, the lightmap textures of Layers). Null for a receiver
	/// the lightmapper gives no shape (no geometry, cancelled, failed).
	NLMISC::CSmartPtr<NL3D::IShape> Shape;
	/// The kept layers: of a multi-LOD receiver those of each level, a level after the other.
	std::vector<SLightmapResultLayer> Layers;
	NL3D::CMeshLightmapper::CStats Stats;
};

/// What the view asks of a run.
struct SLightmapRun
{
	/// The scene state the run calculates (the view drops what another generation gives).
	uint64 Generation = 0;
	/// A new scene: collected by the source (the model, its edited materials). Null keeps the scene of
	/// the work's last collection.
	std::shared_ptr<NLMTLDOC::ILightmapSceneSource> Source;
	/// The lights of the scene are set again (or for the first time): those of the collected scene but the
	/// excluded ones (each the occurrence-th light of its name), then the editor's by the layer rule:
	/// with Limit the lightmaps a material draws and F the layer keys of the collected scene, each in a
	/// layer of its own when 3 more fit, all in one shared layer when 1 more fits, none otherwise. Their
	/// groups start above the file's and above 2 (the compression colours of a node are for 0 to 2). The
	/// lights are set even when the run is cancelled; the context prepares again before a receiver is
	/// calculated.
	bool SetLights = false;
	std::vector<std::pair<std::string, uint32>> ExcludedFileLights;
	std::vector<SLightmapEditorLight> EditorLights;
	uint32 Limit = 4;
	NL3D::CMeshLightmapper::COptions Options;
	uint32 Threads = 1;
	/// The receivers to calculate; empty for every receiver of the scene. A run that sets the lights
	/// calculates every receiver but those it keeps (Held).
	std::vector<uint32> Receivers;
	/// With SetLights and no source: the receivers whose results the view holds, of the work's last state.
	/// Those that the same lights reach as before, with the same layers, keep their results
	/// (SLightmapMessage::Kept): their calculation would give the same (CLightmapContext::receiverLights).
	std::vector<uint32> Held;
	/// The view, for the order: the receivers in view first, then the largest.
	NLMISC::CMatrix Camera;
	NL3D::CFrustum Frustum;
	/// For the tests: the calculation of this receiver throws (CLightmapContext::setTestFailure).
	uint32 TestFailReceiver = 0;
	NL3D::CLightmapContext::TTestFailure TestFailure = NL3D::CLightmapContext::TestFailNone;
};

/// What a run tells the view, on the thread of the window.
struct SLightmapMessage
{
	enum TKind
	{
		/// The source collected the scene (or failed); it comes back with the message, to be released
		/// on the thread of the window.
		KindCollected,
		/// The layers and the receivers of the scene state, before the context prepares.
		KindLayers,
		/// Progress of the phase (Phase: 0 collecting, 1 preparing, 2 calculating).
		KindProgress,
		/// The result of one receiver.
		KindResult,
		/// The run ended: done, cancelled or failed (Error).
		KindFinished
	};

	TKind Kind = KindProgress;
	uint64 Generation = 0;
	bool Ok = true;
	bool Cancelled = false;
	std::string Error;
	std::shared_ptr<NLMTLDOC::ILightmapSceneSource> Source;
	/// Collected: the lights of the scene, name and key, in order.
	std::vector<std::pair<std::string, SLightmapLayerKey>> SceneLights;
	/// Collected: what the export writes otherwise than the view shows it, one line each (geometries whose lightmaps
	/// are named alike).
	std::vector<std::string> SceneNotes;
	/// Layers: the layer rule as applied, the layer keys of the file it counted, the first group of the
	/// editor's lights.
	TLightmapEditorMode EditorMode = EditorLayersUnknown;
	uint32 FileKeys = 0;
	uint32 EditorGroup = 0;
	std::vector<SLightmapLayerInfo> LayerTable;
	std::vector<SLightmapReceiverInfo> Receivers;
	/// Layers: the receivers of SLightmapRun::Held whose results stay; every other result the view holds is
	/// of an older state.
	std::vector<uint32> Kept;
	int Phase = 0;
	float Fraction = 0.f;
	uint32 Done = 0;
	uint32 Total = 0;
	std::shared_ptr<SLightmapResult> Result;
	/// Finished: the seconds of the run; Collected: of the collection.
	double Seconds = 0.0;
	bool Prepared = false;
};

/// Receives the messages of the works, on the thread of the window.
class ILightmapListener
{
public:
	virtual ~ILightmapListener() { }
	virtual void lightmapMessage(uint64 work, const std::shared_ptr<SLightmapMessage> &message) = 0;
};

/**
 * The calculation of one document. A run goes on a thread of its own (start); one run at a time:
 * the next one starts after the Finished message of the last (join). The context, the collected
 * scene and its lights stay from run to run, so a run after a change of the lights prepares again
 * without collecting and calculates only the receivers the change reaches, and one after a pause
 * calculates only the receivers that were missing.
 *
 * Threads (mesh_lightmapper.h): the thread of a run is the only one that uses the context and the
 * scene while it runs; the view gets nothing of them. A result is built into a shape there, its
 * materials stripped of every texture (those of the scene's materials, the library's lightmap
 * textures) and its vertex program dropped, so nothing the view holds shares a reference count with
 * the scene; the view makes the lightmap textures from the bitmaps. The messages are posted to
 * the context object (the listener) and carry no reference to the work. The source of a collection
 * comes back with the Collected message, so the backend it keeps alive goes on the thread of the
 * window. The work is destroyed on the thread of the window, after its thread ended.
 */
class CLightmapWork
{
public:
	CLightmapWork(ILightmapListener *listener, QObject *context, uint64 id);
	/// Cancels and waits for the thread: for a window that goes.
	~CLightmapWork();

	uint64 id() const { return m_Id; }
	/// A thread was started and not joined yet.
	bool running() const { return m_Thread.joinable(); }
	/// Starts a run; the work must not be running.
	void start(SLightmapRun &run);
	/// Stops the run as soon as it can (the collection between nodes, the context within a fraction
	/// of a second); from the thread of the window. The run then ends with Finished, Cancelled.
	void cancel();
	/// Ends the thread after its Finished message (it has nothing left to do then).
	void join();
	/// The scene was collected and the lights of the last run's state set (prepared or not: a run prepares
	/// the context when it is not): a run without a source calculates it.
	bool hasScene() const { return m_HasScene; }

private:
	CLightmapWork(const CLightmapWork &);
	CLightmapWork &operator=(const CLightmapWork &);

	class CSink;
	class CProgress;

	void run();
	void post(SLightmapMessage *message);
	void buildResult(NL3D::CMeshLightmapper::CReceiverResult &result, SLightmapResult &out, uint64 generation);
	/// The lights of the context's scene, each as the bytes of its record.
	std::vector<std::vector<uint8>> lightRecords() const;
	/// The records of the lights of the context's scene that reach a receiver, in order.
	std::vector<std::vector<uint8>> reachingLights(uint32 receiver, const std::vector<std::vector<uint8>> &records) const;

	ILightmapListener *m_Listener;
	/// The listener as a Qt object, which the messages are posted to; it outlives the thread (it joins it).
	QObject *m_Context;
	uint64 m_Id;
	std::thread m_Thread;
	SLightmapRun m_Run;
	NLMISC::CAtomicInt m_Cancel;
	NL3D::CLightmapContext m_Lightmapper;
	/// The lights of the collected scene, before the bake chose among them.
	std::vector<NL3D::CLightmapLight> m_FileLights;
	std::vector<SLightmapReceiverInfo> m_Receivers;
	/// The layer of each key in the scene state.
	std::vector<SLightmapLayerInfo> m_Layers;
	/// Set by the thread of a run; read by the window after the run ended.
	bool m_HasScene;
};

/// A lightmap texture of the view: the bitmap of a result layer, uploaded as the lightmapper sets
/// its texture up (RGB565, luminance for a compressed layer; linear filtering, no mipmaps, no
/// degradation). Not shared: each layer is its own texture.
class CLightmapTexture : public NL3D::ITexture
{
public:
	CLightmapTexture();
	CLightmapTexture(const NLMISC::CBitmap &bitmap, bool compressed);

	const NLMISC::CBitmap &source() const { return m_Source; }
	void doGenerate(bool async = false) NL_OVERRIDE;
	void serial(NLMISC::IStream &f) NL_OVERRIDE;
	NLMISC_DECLARE_CLASS(CLightmapTexture);

private:
	NLMISC::CBitmap m_Source;
};

/// The order the receivers of a calculation start in (their results come as they are finished): the
/// receivers in view first, then the largest first; equal ones in the order of the scene.
std::vector<uint32> lightmapOrder(const std::vector<SLightmapReceiverInfo> &receivers, const std::vector<uint32> &wanted,
    const NLMISC::CMatrix &camera, const NL3D::CFrustum &frustum);

#endif // NL_MATERIAL_EDITOR_LIGHTMAP_JOB_H
