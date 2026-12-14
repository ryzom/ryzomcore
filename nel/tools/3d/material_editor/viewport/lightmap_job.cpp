/**
 * \file lightmap_job.cpp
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

#include <QCoreApplication>
#include <QMetaObject>

#include "viewport/lightmap_job.h"

#include "doc/backend.h"

#include <nel/misc/debug.h>
#include <nel/misc/mem_stream.h>
#include <nel/misc/time_nl.h>

#include <nel/3d/material.h>
#include <nel/3d/mesh_base.h>
#include <nel/3d/mesh_multi_lod.h>
#include <nel/3d/shape.h>

#include "../../shape_lightmapper/lightmap_writer.h"

#include <algorithm>
#include <map>

const char *LightmapEditorPrefix = "nl_material_editor:";

namespace {

/// Whether a box of the world is in the view: not wholly behind one plane of the frustum.
bool boxInView(const NLMISC::CAABBox &box, const NLMISC::CMatrix &camera, const NL3D::CFrustum &frustum)
{
	const NLMISC::CMatrix toCamera = camera.inverted();
	const NLMISC::CVector min = box.getMin();
	const NLMISC::CVector max = box.getMax();
	// the planes in the camera's axes (x right, y forward, z up): near, left, right, bottom, top, far
	uint outside[6] = { 0, 0, 0, 0, 0, 0 };
	for (uint c = 0; c < 8; ++c)
	{
		const NLMISC::CVector corner((c & 1) ? max.x : min.x, (c & 2) ? max.y : min.y, (c & 4) ? max.z : min.z);
		const NLMISC::CVector p = toCamera * corner;
		const float depth = frustum.Perspective ? p.y / frustum.Near : 1.f;
		outside[0] += p.y < frustum.Near ? 1 : 0;
		outside[1] += p.x < frustum.Left * depth ? 1 : 0;
		outside[2] += p.x > frustum.Right * depth ? 1 : 0;
		outside[3] += p.z < frustum.Bottom * depth ? 1 : 0;
		outside[4] += p.z > frustum.Top * depth ? 1 : 0;
		outside[5] += p.y > frustum.Far ? 1 : 0;
	}
	for (uint plane = 0; plane < 6; ++plane)
	{
		if (outside[plane] == 8)
			return false;
	}
	return true;
}

} // namespace

std::vector<uint32> lightmapOrder(const std::vector<SLightmapReceiverInfo> &receivers, const std::vector<uint32> &wanted,
    const NLMISC::CMatrix &camera, const NL3D::CFrustum &frustum)
{
	std::vector<uint32> order;
	if (wanted.empty())
	{
		for (uint32 i = 0; i < (uint32)receivers.size(); ++i)
			order.push_back(i);
	}
	else
	{
		for (uint32 receiver : wanted)
		{
			if (receiver < receivers.size())
				order.push_back(receiver);
		}
	}
	std::vector<bool> inView(receivers.size(), false);
	for (uint32 receiver : order)
		inView[receiver] = boxInView(receivers[receiver].Box, camera, frustum);
	std::stable_sort(order.begin(), order.end(), [&receivers, &inView](uint32 a, uint32 b) {
		if (inView[a] != inView[b])
			return (bool)inView[a];
		return receivers[a].Faces > receivers[b].Faces;
	});
	return order;
}

// ---------------------------------------------------------------------------------------------
// CLightmapTexture

CLightmapTexture::CLightmapTexture()
{
}

CLightmapTexture::CLightmapTexture(const NLMISC::CBitmap &bitmap, bool compressed)
    : m_Source(bitmap)
{
	// as the lightmapper sets its texture up
	setUploadFormat(compressed ? NL3D::ITexture::Luminance : NL3D::ITexture::RGB565);
	setFilterMode(NL3D::ITexture::Linear, NL3D::ITexture::LinearMipMapOff);
	// no degradation: ITexture::allowDegradation is false
	if (compressed)
		loadGrayscaleAsAlpha(false);
}

void CLightmapTexture::doGenerate(bool async)
{
	(void)async;
	static_cast<NLMISC::CBitmap &>(*this) = m_Source;
}

void CLightmapTexture::serial(NLMISC::IStream &f)
{
	(void)f;
	nlstop;
}

// ---------------------------------------------------------------------------------------------
// CLightmapWork

/// The results of a calculate call, built and posted as they come (on the thread of the run).
class CLightmapWork::CSink : public NL3D::CMeshLightmapper::IResultSink
{
public:
	CSink(CLightmapWork &work, uint64 generation)
	    : m_Work(work)
	    , m_Generation(generation)
	{
	}
	void receiverDone(NL3D::CMeshLightmapper::CReceiverResult &result) override
	{
		SLightmapMessage *message = new SLightmapMessage();
		message->Kind = SLightmapMessage::KindResult;
		message->Generation = m_Generation;
		message->Result = std::make_shared<SLightmapResult>();
		try
		{
			m_Work.buildResult(result, *message->Result, m_Generation);
		}
		catch (const std::exception &e)
		{
			message->Result->Status = NL3D::CMeshLightmapper::StatusFailed;
			message->Result->Error = std::string("the lightmapped shape could not be built: ") + e.what();
			message->Result->Shape = nullptr;
		}
		m_Work.post(message);
	}

private:
	CLightmapWork &m_Work;
	uint64 m_Generation;
};

/// The progress of the context, posted when it moved by a percent or a receiver.
class CLightmapWork::CProgress : public NL3D::CMeshLightmapper::IProgressCallback
{
public:
	CProgress(CLightmapWork &work, uint64 generation)
	    : m_Work(work)
	    , m_Generation(generation)
	{
	}
	void progress(const NL3D::CMeshLightmapper::CProgress &progress) override
	{
		const int phase = progress.Phase == NL3D::CMeshLightmapper::PhasePrepare ? 1 : 2;
		if (progress.Phase == NL3D::CMeshLightmapper::PhaseDone)
			return;
		if (phase == m_Phase && progress.ReceiversDone == m_Done && progress.Fraction < m_Fraction + 0.01f)
			return;
		m_Phase = phase;
		m_Done = progress.ReceiversDone;
		m_Fraction = progress.Fraction;
		SLightmapMessage *message = new SLightmapMessage();
		message->Kind = SLightmapMessage::KindProgress;
		message->Generation = m_Generation;
		message->Phase = phase;
		message->Fraction = progress.Fraction;
		message->Done = progress.ReceiversDone;
		message->Total = progress.ReceiversTotal;
		m_Work.post(message);
	}

private:
	CLightmapWork &m_Work;
	uint64 m_Generation;
	int m_Phase = -1;
	uint32 m_Done = 0;
	float m_Fraction = -1.f;
};

CLightmapWork::CLightmapWork(ILightmapListener *listener, QObject *context, uint64 id)
    : m_Listener(listener)
    , m_Context(context)
    , m_Id(id)
    , m_HasScene(false)
{
	m_Cancel.store(0);
	// each result is shown as soon as it is there: a large receiver holds back no other
	m_Lightmapper.setResultOrder(NL3D::CLightmapContext::ResultsAsFinished);
}

CLightmapWork::~CLightmapWork()
{
	cancel();
	join();
}

void CLightmapWork::start(SLightmapRun &run)
{
	nlassert(!m_Thread.joinable());
	m_Cancel.store(0);
	m_Lightmapper.clearCancel();
	// the run is the work's while its thread runs: the source in it goes back with Collected
	m_Run = std::move(run);
	run = SLightmapRun();
	m_Thread = std::thread([this]() { this->run(); });
}

void CLightmapWork::cancel()
{
	m_Cancel.store(1);
	m_Lightmapper.cancel();
}

void CLightmapWork::join()
{
	if (m_Thread.joinable())
		m_Thread.join();
}

void CLightmapWork::post(SLightmapMessage *message)
{
	std::shared_ptr<SLightmapMessage> shared(message);
	ILightmapListener *listener = m_Listener;
	const uint64 id = m_Id;
	// to the thread of the window: the message moves into the posted call, so this thread keeps no
	// reference to it (what it carries is released on the thread of the window)
	QMetaObject::invokeMethod(
	    m_Context, [listener, id, shared = std::move(shared)]() { listener->lightmapMessage(id, shared); }, Qt::QueuedConnection);
}

void CLightmapWork::run()
{
	// an error or an assertion of the code it runs becomes an exception here, as in NeL's own threads
	NLMISC::attachExceptionHandler();
	SLightmapRun &run = m_Run;
	const NLMISC::TTicks started = NLMISC::CTime::getPerformanceTime();
	std::string failure;
	bool prepared = false;

	// A change of the lights leaves the results of the receivers the change does not reach: a result
	// depends on the lights that reach its receiver only (CLightmapContext::receiverLights), so the same
	// lights in the same order and the same layers give the same lightmaps
	const bool keepable = !run.Source && run.SetLights && m_HasScene && !run.Held.empty();
	std::vector<std::vector<std::vector<uint8>>> heldLights;
	std::vector<SLightmapLayerKey> heldKeys;
	if (keepable)
	{
		const std::vector<std::vector<uint8>> records = lightRecords();
		for (uint32 receiver : run.Held)
			heldLights.push_back(reachingLights(receiver, records));
		for (const SLightmapLayerInfo &layer : m_Layers)
			heldKeys.push_back(layer.Key);
	}
	std::vector<uint32> kept;
	// the end of a run that cannot go on: a call the context refused (CLightmapContext's threading) is said, never
	// taken for a cancel
	const auto failed = [this, &run](const std::string &error) {
		SLightmapMessage *finished = new SLightmapMessage();
		finished->Kind = SLightmapMessage::KindFinished;
		finished->Generation = run.Generation;
		finished->Ok = false;
		finished->Cancelled = false;
		finished->Error = error;
		post(finished);
	};

	// a new scene: the source collects it (the shared shape build, for a .max file)
	if (run.Source)
	{
		const NLMISC::TTicks collecting = NLMISC::CTime::getPerformanceTime();
		NL3D::CLightmapScene scene;
		std::string error;
		const uint64 generation = run.Generation;
		float reported = -1.f;
		const std::function<void(float)> progress = [this, generation, &reported](float fraction) {
			if (fraction < reported + 0.02f && fraction < 1.f)
				return;
			reported = fraction;
			SLightmapMessage *message = new SLightmapMessage();
			message->Kind = SLightmapMessage::KindProgress;
			message->Generation = generation;
			message->Phase = 0;
			message->Fraction = fraction;
			post(message);
		};
		bool ok = false;
		try
		{
			ok = run.Source->collect(scene, error, &m_Cancel, progress);
		}
		catch (const std::exception &e)
		{
			ok = false;
			error = std::string("reading the scene stopped: ") + e.what();
		}
		const bool cancelled = !ok && error.empty();
		SLightmapMessage *collected = new SLightmapMessage();
		collected->Kind = SLightmapMessage::KindCollected;
		collected->Generation = run.Generation;
		collected->Ok = ok;
		collected->Cancelled = cancelled;
		collected->Error = error;
		collected->Seconds = NLMISC::CTime::ticksToSecond(NLMISC::CTime::getPerformanceTime() - collecting);
		// the source and what it keeps alive go on the thread of the window
		collected->Source = std::move(run.Source);
		if (!ok)
		{
			post(collected);
			SLightmapMessage *finished = new SLightmapMessage();
			finished->Kind = SLightmapMessage::KindFinished;
			finished->Generation = run.Generation;
			finished->Ok = false;
			finished->Cancelled = cancelled;
			finished->Error = error;
			post(finished);
			return;
		}
		m_FileLights = scene.Lights;
		for (const NL3D::CLightmapLight &light : scene.Lights)
		{
			SLightmapLayerKey key;
			key.Group = light.LightGroup;
			key.AnimatedLight = light.AnimatedLight;
			collected->SceneLights.push_back(std::make_pair(light.Name, key));
		}
		// geometries whose lightmaps are named alike: the view shows each with its own, the export writes one set
		{
			std::vector<NL3D::CLightmapNameClash> clashes;
			NL3D::findLightmapNameClashes(scene, clashes);
			for (const NL3D::CLightmapNameClash &clash : clashes)
				collected->SceneNotes.push_back("In the export, " + NL3D::lightmapNameClashText(scene, clash)
				    + ". The view shows each with the lightmaps calculated for it.");
		}
		m_Receivers.clear();
		for (const NL3D::CLightmapReceiver &receiver : scene.Receivers)
		{
			SLightmapReceiverInfo info;
			info.Name = receiver.NodeName;
			info.MultiLod = receiver.MultiLod;
			if (!receiver.Geoms.empty())
			{
				const NL3D::CMesh::CMeshBuild &build = receiver.Geoms[0].MeshBuild;
				const NLMISC::CMatrix toWorld = NL3D::CMeshLightmapper::getObjectToWorldMatrix(&build, &receiver.BaseBuild);
				for (size_t v = 0; v < build.Vertices.size(); ++v)
				{
					if (v == 0)
						info.Box.setCenter(toWorld * build.Vertices[v]);
					else
						info.Box.extend(toWorld * build.Vertices[v]);
				}
				info.Faces = (uint32)build.Faces.size();
			}
			m_Receivers.push_back(info);
		}
		post(collected);
		// the scene goes into the context with its lights below
		scene.Lights.clear();
		m_HasScene = false;
		if (!m_Lightmapper.swapScene(scene))
		{
			failed("the lightmapper was busy and did not take the scene; switch Lightmaps off and on to calculate again");
			return;
		}
		run.SetLights = true;
	}

	// the lights are set also when the run is cancelled (it takes no time): the context holds the state of
	// the run then, prepared or not, and a run after it calculates without collecting
	if (run.SetLights)
	{
		NL3D::CLightmapScene scene;
		if (!m_Lightmapper.swapScene(scene))
		{
			failed("the lightmapper was busy and did not give back the scene for its lights; switch Lightmaps off and on to calculate again");
			return;
		}
		// the file's lights but the excluded ones, by name and occurrence, in the order of the scene
		scene.Lights.clear();
		std::vector<sint32> indices;
		std::map<std::string, uint32> seen;
		std::vector<SLightmapLayerKey> fileKeys;
		uint32 topGroup = 0;
		for (size_t i = 0; i < m_FileLights.size(); ++i)
		{
			const NL3D::CLightmapLight &light = m_FileLights[i];
			SLightmapLayerKey key;
			key.Group = light.LightGroup;
			key.AnimatedLight = light.AnimatedLight;
			if (std::find(fileKeys.begin(), fileKeys.end(), key) == fileKeys.end())
				fileKeys.push_back(key);
			topGroup = std::max(topGroup, light.LightGroup);
			const uint32 occurrence = seen[light.Name]++;
			if (std::find(run.ExcludedFileLights.begin(), run.ExcludedFileLights.end(), std::make_pair(light.Name, occurrence)) != run.ExcludedFileLights.end())
				continue;
			scene.Lights.push_back(light);
			indices.push_back((sint32)i);
		}
		// the layer rule: the file's layers count whole, whichever of their lights are on
		const uint32 room = run.Limit > (uint32)fileKeys.size() ? run.Limit - (uint32)fileKeys.size() : 0;
		const TLightmapEditorMode mode = room >= 3 ? EditorLayersSeparate : (room >= 1 ? EditorLayersShared : EditorLayersNone);
		const uint32 editorGroup = std::max(m_FileLights.empty() ? 0u : topGroup + 1, 3u);
		for (const SLightmapEditorLight &editor : run.EditorLights)
		{
			if (mode == EditorLayersNone)
				break;
			NL3D::CLightmapLight light = mode == EditorLayersSeparate ? editor.Own : editor.Shared;
			light.Name = std::string(LightmapEditorPrefix) + editor.Id;
			light.AnimatedLight.clear();
			light.LightGroup = editorGroup + (mode == EditorLayersSeparate ? editor.Slot : 0);
			scene.Lights.push_back(light);
			indices.push_back(-1);
		}
		// the layers of this state, in the order the lightmapper makes them (the first light of a key)
		m_Layers.clear();
		for (size_t i = 0; i < scene.Lights.size(); ++i)
		{
			const NL3D::CLightmapLight &light = scene.Lights[i];
			SLightmapLayerKey key;
			key.Group = light.LightGroup;
			key.AnimatedLight = light.AnimatedLight;
			size_t index = 0;
			while (index < m_Layers.size() && !(m_Layers[index].Key == key))
				++index;
			if (index == m_Layers.size())
			{
				m_Layers.push_back(SLightmapLayerInfo());
				m_Layers.back().Key = key;
			}
			m_Layers[index].Lights.push_back(light.Name);
			m_Layers[index].Indices.push_back(indices[i]);
		}
		if (!m_Lightmapper.swapScene(scene))
		{
			// the scene is out of the context: the next run collects it again
			m_HasScene = false;
			failed("the lightmapper was busy and did not take the scene with its lights; switch Lightmaps off and on to calculate again");
			return;
		}
		m_HasScene = true;
		if (keepable)
		{
			bool sameLayers = heldKeys.size() == m_Layers.size();
			for (size_t i = 0; sameLayers && i < m_Layers.size(); ++i)
				sameLayers = heldKeys[i] == m_Layers[i].Key;
			const std::vector<std::vector<uint8>> records = lightRecords();
			for (size_t i = 0; sameLayers && i < run.Held.size(); ++i)
			{
				if (reachingLights(run.Held[i], records) == heldLights[i])
					kept.push_back(run.Held[i]);
			}
		}
		SLightmapMessage *layers = new SLightmapMessage();
		layers->Kind = SLightmapMessage::KindLayers;
		layers->Generation = run.Generation;
		layers->LayerTable = m_Layers;
		layers->Receivers = m_Receivers;
		layers->Kept = kept;
		layers->EditorMode = mode;
		layers->FileKeys = (uint32)fileKeys.size();
		layers->EditorGroup = editorGroup;
		post(layers);
	}

	// the receivers to calculate: after the lights were set, every one but those kept
	std::vector<uint32> wanted = run.Receivers;
	if (run.SetLights)
	{
		wanted.clear();
		for (uint32 receiver = 0; receiver < (uint32)m_Receivers.size(); ++receiver)
		{
			if (std::find(kept.begin(), kept.end(), receiver) == kept.end())
				wanted.push_back(receiver);
		}
	}
	bool calculated = false;
	if (m_HasScene && !(m_Cancel.load() != 0) && run.SetLights && wanted.empty())
	{
		// the change of the lights reaches no receiver
		calculated = true;
	}
	else if (m_HasScene && !(m_Cancel.load() != 0))
	{
		CProgress progress(*this, run.Generation);
		m_Lightmapper.setProgressCallback(&progress);
		// the scene-wide data, once per state of the lights (a cancelled run leaves the state unprepared)
		bool ready = m_Lightmapper.isPrepared();
		if (!ready)
		{
			ready = m_Lightmapper.prepare();
			prepared = ready;
			// false and not cancelled: refused
			if (!ready && m_Cancel.load() == 0)
				failure = "the lightmapper was busy and did not prepare the scene; switch Lightmaps off and on to calculate again";
		}
		if (ready)
		{
			m_Lightmapper.setOptions(run.Options);
			m_Lightmapper.setThreadCount(run.Threads);
			m_Lightmapper.setTestFailure(run.TestFailReceiver, run.TestFailure);
			const std::vector<uint32> order = lightmapOrder(m_Receivers, wanted, run.Camera, run.Frustum);
			CSink sink(*this, run.Generation);
			try
			{
				calculated = m_Lightmapper.calculate(order, sink);
				// false and not cancelled: refused, no result given
				if (!calculated && m_Cancel.load() == 0)
					failure = "the lightmapper was busy and did not start the calculation; switch Lightmaps off and on to calculate again";
			}
			catch (const std::exception &e)
			{
				failure = std::string("the calculation stopped: ") + e.what();
			}
		}
		m_Lightmapper.setProgressCallback(nullptr);
	}
	else if (!m_HasScene && !(m_Cancel.load() != 0))
	{
		failure = "there is no scene to calculate (it was not read)";
	}

	SLightmapMessage *finished = new SLightmapMessage();
	finished->Kind = SLightmapMessage::KindFinished;
	finished->Generation = run.Generation;
	finished->Ok = calculated && failure.empty();
	finished->Cancelled = failure.empty() && !calculated;
	finished->Error = failure;
	finished->Prepared = prepared;
	finished->Seconds = NLMISC::CTime::ticksToSecond(NLMISC::CTime::getPerformanceTime() - started);
	post(finished);
}

std::vector<std::vector<uint8>> CLightmapWork::lightRecords() const
{
	std::vector<std::vector<uint8>> records;
	for (const NL3D::CLightmapLight &light : m_Lightmapper.scene().Lights)
	{
		// every field of the light, as the scene stream keeps it
		NL3D::CLightmapLight copy = light;
		NLMISC::CMemStream stream(false);
		copy.serial(stream);
		records.push_back(std::vector<uint8>(stream.buffer(), stream.buffer() + stream.length()));
	}
	return records;
}

std::vector<std::vector<uint8>> CLightmapWork::reachingLights(uint32 receiver, const std::vector<std::vector<uint8>> &records) const
{
	std::vector<uint32> indices;
	m_Lightmapper.receiverLights(receiver, indices);
	std::vector<std::vector<uint8>> lights;
	for (uint32 index : indices)
		lights.push_back(index < records.size() ? records[index] : std::vector<uint8>());
	return lights;
}

void CLightmapWork::buildResult(NL3D::CMeshLightmapper::CReceiverResult &result, SLightmapResult &out, uint64 generation)
{
	(void)generation;
	out.Receiver = result.Receiver;
	out.Node = result.NodeName;
	out.Status = result.Status;
	out.Error = result.Error;
	out.Stats = result.Stats;
	switch (result.Status)
	{
	case NL3D::CMeshLightmapper::StatusLit:
	case NL3D::CMeshLightmapper::StatusNoLightmapFaces:
	case NL3D::CMeshLightmapper::StatusNoMapping:
		break;
	default:
		// no shape: no geometry, cancelled, failed
		return;
	}
	const NL3D::CLightmapScene &scene = m_Lightmapper.scene();
	if (result.Receiver >= scene.Receivers.size())
	{
		out.Status = NL3D::CMeshLightmapper::StatusFailed;
		out.Error = "the result names a receiver the scene does not have";
		return;
	}
	const NL3D::CLightmapReceiver &receiver = scene.Receivers[result.Receiver];

	// The layers by their place in the layer table: the view switches and tints a layer through the
	// light group of that number (no animated light of the view binds to them). Those of a level of a
	// multi-LOD receiver go to the materials of the level.
	const auto addLayers = [this, &out](std::vector<NL3D::CMeshLightmapper::CLayer> &layers, uint32 firstMaterial, uint32 numMaterials) {
		for (NL3D::CMeshLightmapper::CLayer &layer : layers)
		{
			uint32 index = 0;
			SLightmapLayerKey key;
			key.Group = layer.LightGroup;
			key.AnimatedLight = layer.AnimatedLight;
			while (index < m_Layers.size() && !(m_Layers[index].Key == key))
				++index;
			SLightmapResultLayer view;
			view.Stage = layer.Stage;
			view.Layer = index;
			view.Compressed = layer.Compressed;
			view.Bitmap = layer.Bitmap;
			view.FirstMaterial = firstMaterial;
			view.NumMaterials = numMaterials;
			out.Layers.push_back(view);
			layer.LightGroup = index;
			layer.AnimatedLight.clear();
		}
	};
	// the vertex programs of the receiver are shared with the scene's mesh builds: the view gets none
	bool program = false;
	if (result.Levels.empty())
	{
		addLayers(result.Layers, 0, 0);
		program = result.MeshBuild.MeshVertexProgram != nullptr;
		result.MeshBuild.MeshVertexProgram = nullptr;
	}
	std::vector<uint32> coarseLit;
	for (NL3D::CMeshLightmapper::CLevelResult &level : result.Levels)
	{
		// (the span of a level always ends: the materials after it are those of the later levels)
		const uint32 count = level.NumMaterials ? level.NumMaterials : (uint32)receiver.BaseBuild.Materials.size() - std::min(level.FirstMaterial, (uint32)receiver.BaseBuild.Materials.size());
		addLayers(level.Layers, level.FirstMaterial, count);
		program = program || level.MeshBuild.MeshVertexProgram != nullptr;
		level.MeshBuild.MeshVertexProgram = nullptr;
		if (level.Status == NL3D::CMeshLightmapper::StatusLit && level.Geom < receiver.Geoms.size()
		    && (receiver.Geoms[level.Geom].SlotFlags & NL3D::CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot::CoarseMesh))
			coarseLit.push_back(level.Geom + 1);
	}
	if (program)
		out.Note = "its vertex program is not shown in the lightmap preview";
	// a coarse mesh has no lightmap UVs: the game draws it without the lightmaps its LightMap materials name, the view as a
	// mesh with them
	for (uint32 level : coarseLit)
	{
		out.Note += (out.Note.empty() ? "" : "; ")
		    + NLMISC::toString("its level %u is a coarse mesh, which has no lightmap UVs: the game draws it with the coarse meshes, without "
		                       "lightmaps, and the view's picture of its lightmaps is not the game's",
		        level);
	}

	// The shape as the standalone lightmapper builds it, from the recipe of the receiver
	NL3D::CLightmapReceiver recipe;
	recipe.NodeName = receiver.NodeName;
	recipe.BaseBuild = receiver.BaseBuild;
	recipe.MultiLod = receiver.MultiLod;
	recipe.StaticLod = receiver.StaticLod;
	recipe.WantMrm = receiver.WantMrm;
	recipe.MrmNLods = receiver.MrmNLods;
	recipe.MrmDivisor = receiver.MrmDivisor;
	recipe.MrmSkinReduction = receiver.MrmSkinReduction;
	recipe.MrmDistanceFinest = receiver.MrmDistanceFinest;
	recipe.MrmDistanceMiddle = receiver.MrmDistanceMiddle;
	recipe.MrmDistanceCoarsest = receiver.MrmDistanceCoarsest;
	recipe.MaterialNames = receiver.MaterialNames;
	recipe.AnimatedMaterials = receiver.AnimatedMaterials;
	recipe.AutoAnim = receiver.AutoAnim;
	recipe.DistMax = receiver.DistMax;
	recipe.CoarseOutput = receiver.CoarseOutput;
	// the slots of a multi-LOD receiver, without their geometries: those are the result's levels
	if (receiver.MultiLod)
	{
		for (const NL3D::CLightmapReceiverGeom &geom : receiver.Geoms)
		{
			recipe.Geoms.push_back(NL3D::CLightmapReceiverGeom());
			NL3D::CLightmapReceiverGeom &slot = recipe.Geoms.back();
			slot.NodeName = geom.NodeName;
			slot.DistMax = geom.DistMax;
			slot.BlendLength = geom.BlendLength;
			slot.SlotFlags = geom.SlotFlags;
			slot.GeomMrm = geom.GeomMrm;
			slot.MrmNLods = geom.MrmNLods;
			slot.MrmDivisor = geom.MrmDivisor;
			slot.MrmSkinReduction = geom.MrmSkinReduction;
			slot.MrmDistanceFinest = geom.MrmDistanceFinest;
			slot.MrmDistanceMiddle = geom.MrmDistanceMiddle;
			slot.MrmDistanceCoarsest = geom.MrmDistanceCoarsest;
			slot.FirstMaterial = geom.FirstMaterial;
			slot.NumMaterials = geom.NumMaterials;
		}
	}
	std::string error;
	NL3D::IShape *shape = SLMWRITER::buildReceiverShape(recipe, result, error);
	// the recipe's copies of the scene's materials go here, on the thread of the run
	recipe.BaseBuild.Materials.clear();
	if (!shape)
	{
		out.Status = NL3D::CMeshLightmapper::StatusFailed;
		out.Error = "the lightmapped shape could not be built: " + error;
		return;
	}
	// nothing of the shape refers to the scene's textures or the library's lightmap textures: the view
	// gives the materials their textures
	if (NL3D::CMeshBase *mesh = dynamic_cast<NL3D::CMeshBase *>(shape))
	{
		for (uint m = 0; m < mesh->getNbMaterial(); ++m)
		{
			NL3D::CMaterial &material = mesh->getMaterial(m);
			// (a LightMap material has a texture in stage 0 only, which setTexture asserts)
			for (uint stage = 0; stage < NL3D::IDRV_MAT_MAXTEXTURES; ++stage)
			{
				if (material.getTexture((uint8)stage))
					material.setTexture((uint8)stage, nullptr);
			}
			for (uint stage = 0; stage < material._LightMaps.size(); ++stage)
				material.setLightMap(stage, nullptr);
		}
	}
	out.Shape = shape;
}
