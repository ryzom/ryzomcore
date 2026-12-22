/**
 * \file ut_mtled_lightmaps.it.cpp
 * \brief The lightmap preview of the view: the background calculation, the layers, the stand-ins
 * shown again exactly, the cancellations, the lightmaps against the standalone lightmapper's, on a
 * scene built in code and on files of the graphics checkout, with every driver.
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

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QLabel>
#include <QPlainTextEdit>
#include <QSettings>
#include <QToolButton>

#include "editor_settings.h"
#include "integration_support.h"
#include "memory_document.h"
#include "review_support.h"
#include "test_tree.h"
#include "ui/lighting_controller.h"
#include "ui/lighting_panel.h"
#include "widgets/rollout.h"
#include "ui/main_window.h"
#include "widgets/tabbed_panel.h"
#include "ui/note_list.h"
#include "ui/sample_cache.h"
#include "ui/session_controller.h"
#include "icons.h"
#include "ui/scene_tree_model.h"
#include "ui/scene_panel.h"
#include "viewport/hidden_window.h"
#include "viewport/lightmap_preview.h"
#include "viewport/sample_renderer.h"
#include "viewport/scene_binding.h"
#include "viewport/viewport_core.h"
#include "viewport/viewport_widget.h"

#include "doc/backend.h"
#include "doc/document.h"
#include "nel_material/material_logic.h"
#include "shape_lightmapper/lightmap_writer.h"

#include <nel/misc/atomic.h>
#include <nel/misc/bitmap.h>
#include <nel/misc/displayer.h>
#include <nel/misc/log.h>
#include <nel/misc/file.h>
#include <nel/misc/mem_stream.h>
#include <nel/misc/path.h>

#include <nel/3d/driver_user.h>
#include <nel/3d/material.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/lightmap_scene.h>
#include <nel/3d/mesh.h>
#include <nel/3d/mesh_base_instance.h>
#include <nel/3d/mesh_lightmapper.h>
#include <nel/3d/mesh_multi_lod.h>
#include <nel/3d/u_driver.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cmath>
#include <cstring>
#include <iostream>
#include <map>
#include <mutex>
#include <thread>

#ifdef NL_OS_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#ifdef _MSC_VER
#pragma comment(lib, "psapi.lib")
#endif
#endif

#include <gtest/gtest.h>

using namespace NL3D;
using NLMISC::CRGBA;
using NLMISC::CVector;

namespace {

const uint32 s_Size = 320;

QString lightmapReviewDir()
{
	const QString dir = QString(MTLED_REVIEW_LIGHTMAPS_OUTPUT);
	QDir().mkpath(dir);
	return dir;
}

// ---------------------------------------------------------------------------------------------
// The scene built in code: a floor and two walls (receivers), a pillar (an occluder), a sun in group 0
// shining toward -X and down, a lamp in group 1 by the back wall

void addQuad(CMesh::CMeshBuild &mb, const CVector &p0, const CVector &p1, const CVector &p2, const CVector &p3, sint32 material)
{
	const uint32 base = (uint32)mb.Vertices.size();
	mb.Vertices.push_back(p0);
	mb.Vertices.push_back(p1);
	mb.Vertices.push_back(p2);
	mb.Vertices.push_back(p3);
	CVector normal = (p1 - p0) ^ (p2 - p0);
	normal.normalize();
	const NLMISC::CUV uv[4] = { NLMISC::CUV(0, 0), NLMISC::CUV(1, 0), NLMISC::CUV(1, 1), NLMISC::CUV(0, 1) };
	const uint32 idx[2][3] = { { 0, 1, 2 }, { 0, 2, 3 } };
	for (uint f = 0; f < 2; ++f)
	{
		CMesh::CFace face;
		face.MaterialId = material;
		face.SmoothGroup = 1;
		for (uint c = 0; c < 3; ++c)
		{
			CMesh::CCorner &corner = face.Corner[c];
			corner.Vertex = base + idx[f][c];
			corner.Normal = normal;
			corner.Uvws[0] = NLMISC::CUVW(uv[idx[f][c]].U, uv[idx[f][c]].V, 0.f);
			corner.Uvws[1] = NLMISC::CUVW(uv[idx[f][c]].U, uv[idx[f][c]].V, 0.f);
			corner.Color = CRGBA::White;
			corner.Specular = CRGBA::Black;
		}
		mb.Faces.push_back(face);
	}
}

void initMeshBuild(CMesh::CMeshBuild &mb, bool lightmapped)
{
	mb.VertexFlags = CVertexBuffer::PositionFlag | CVertexBuffer::NormalFlag | CVertexBuffer::TexCoord0Flag | CVertexBuffer::PrimaryColorFlag;
	if (lightmapped)
		mb.VertexFlags |= CVertexBuffer::TexCoord1Flag;
	for (uint i = 0; i < CVertexBuffer::MaxStage; ++i)
	{
		mb.NumCoords[i] = 2;
		mb.UVRouting[i] = (uint8)i;
	}
}

CMaterial lightmapMaterial()
{
	CMaterial m;
	m.initLighted();
	m.setShader(CMaterial::LightMap);
	m.setDiffuse(CRGBA(255, 255, 255));
	return m;
}

void addPart(CLightmapScene &scene, const std::string &name, const CVector &p0, const CVector &p1, const CVector &p2, const CVector &p3)
{
	CLightmapReceiver recv;
	recv.NodeName = name;
	recv.BaseBuild.Materials.push_back(lightmapMaterial());
	recv.BaseBuild.bCastShadows = true;
	recv.BaseBuild.bRcvShadows = true;
	CLightmapReceiverGeom geom;
	geom.NodeName = name;
	initMeshBuild(geom.MeshBuild, true);
	addQuad(geom.MeshBuild, p0, p1, p2, p3, 0);
	geom.LumelSizeMul = 1.f;
	geom.FirstMaterial = 0;
	recv.Geoms.push_back(geom);
	recv.DistMax = -1.f;
	scene.Receivers.push_back(recv);
	CLightmapSceneMesh occ;
	occ.NodeName = name;
	occ.BaseBuild = recv.BaseBuild;
	occ.MeshBuild = geom.MeshBuild;
	scene.Occluders.push_back(occ);
}

/// The pillar: a cube of a metre over the floor at (2, 2, 1).
const CVector s_PillarMin(1.5f, 1.5f, 0.5f);
const CVector s_PillarMax(2.5f, 2.5f, 1.5f);
/// A point of the floor in the pillar's shadow (the sun shines toward -X and down at 45 degrees), and
/// one in the sun.
const CVector s_InShadow(0.7f, 2.0f, 0.f);
const CVector s_InSun(3.4f, 0.8f, 0.f);
/// The multi-LOD receiver of the room (a strip a little over the floor, through the pillar's shadow): its two
/// levels, a point of it in the shadow and one in the sun
const char *const s_TableLevels[2] = { "table", "table_lod1" };
const CVector s_TableInShadow(0.7f, 2.0f, 0.02f);
const CVector s_TableInSun(3.4f, 2.0f, 0.02f);

/// A multi-LOD receiver as the export writes one: a level per slot, the first of two quads, the second of one, each
/// with the material of its node (the base holds the first level's, then the second's), each an occluder of the scene
/// too, apart from the other's raytrace world. The second level's node receives no shadows: its lightmaps have no
/// shadow of the pillar, the first level's have one.
void addTable(CLightmapScene &scene)
{
	CLightmapReceiver recv;
	recv.NodeName = s_TableLevels[0];
	recv.MultiLod = true;
	recv.BaseBuild.Materials.push_back(lightmapMaterial());
	recv.BaseBuild.Materials.push_back(lightmapMaterial());
	recv.BaseBuild.bCastShadows = true;
	recv.BaseBuild.bRcvShadows = true;
	recv.DistMax = -1.f;
	for (uint32 l = 0; l < 2; ++l)
	{
		CLightmapReceiverGeom geom;
		geom.NodeName = s_TableLevels[l];
		initMeshBuild(geom.MeshBuild, true);
		const float z = 0.02f;
		if (l == 0)
		{
			addQuad(geom.MeshBuild, CVector(0.4f, 1.7f, z), CVector(2.f, 1.7f, z), CVector(2.f, 2.3f, z), CVector(0.4f, 2.3f, z), 0);
			addQuad(geom.MeshBuild, CVector(2.f, 1.7f, z), CVector(3.6f, 1.7f, z), CVector(3.6f, 2.3f, z), CVector(2.f, 2.3f, z), 0);
		}
		else
		{
			addQuad(geom.MeshBuild, CVector(0.4f, 1.7f, z), CVector(3.6f, 1.7f, z), CVector(3.6f, 2.3f, z), CVector(0.4f, 2.3f, z), 1);
		}
		geom.DistMax = l == 0 ? 10.f : 50.f;
		geom.SlotFlags = CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot::IsOpaque;
		geom.LumelSizeMul = 1.f;
		geom.FirstMaterial = l;
		geom.NumMaterials = 1;
		geom.CastShadows = true;
		geom.RcvShadows = l == 0;
		geom.ExcludeOccluders.insert(s_TableLevels[1 - l]);
		recv.Geoms.push_back(geom);
		CLightmapSceneMesh occ;
		occ.NodeName = s_TableLevels[l];
		occ.BaseBuild = recv.BaseBuild;
		occ.MeshBuild = geom.MeshBuild;
		scene.Occluders.push_back(occ);
	}
	scene.Receivers.push_back(recv);
}

CLightmapScene makeRoom(bool table = false)
{
	CLightmapScene scene;
	scene.ProjectName = "room";
	addPart(scene, "floor", CVector(0, 0, 0), CVector(4, 0, 0), CVector(4, 4, 0), CVector(0, 4, 0));
	addPart(scene, "wall_x", CVector(0, 0, 0), CVector(0, 4, 0), CVector(0, 4, 3), CVector(0, 0, 3));
	addPart(scene, "wall_y", CVector(0, 4, 0), CVector(4, 4, 0), CVector(4, 4, 3), CVector(0, 4, 3));
	{
		CLightmapSceneMesh occ;
		occ.NodeName = "pillar";
		CMaterial m;
		m.initLighted();
		occ.BaseBuild.Materials.push_back(m);
		occ.BaseBuild.bCastShadows = true;
		initMeshBuild(occ.MeshBuild, false);
		const CVector &a = s_PillarMin;
		const CVector &b = s_PillarMax;
		addQuad(occ.MeshBuild, CVector(a.x, a.y, b.z), CVector(b.x, a.y, b.z), CVector(b.x, b.y, b.z), CVector(a.x, b.y, b.z), 0);
		addQuad(occ.MeshBuild, CVector(a.x, a.y, a.z), CVector(a.x, b.y, a.z), CVector(b.x, b.y, a.z), CVector(b.x, a.y, a.z), 0);
		addQuad(occ.MeshBuild, CVector(a.x, a.y, a.z), CVector(b.x, a.y, a.z), CVector(b.x, a.y, b.z), CVector(a.x, a.y, b.z), 0);
		addQuad(occ.MeshBuild, CVector(b.x, a.y, a.z), CVector(b.x, b.y, a.z), CVector(b.x, b.y, b.z), CVector(b.x, a.y, b.z), 0);
		addQuad(occ.MeshBuild, CVector(b.x, b.y, a.z), CVector(a.x, b.y, a.z), CVector(a.x, b.y, b.z), CVector(b.x, b.y, b.z), 0);
		addQuad(occ.MeshBuild, CVector(a.x, b.y, a.z), CVector(a.x, a.y, a.z), CVector(a.x, a.y, b.z), CVector(a.x, b.y, b.z), 0);
		scene.Occluders.push_back(occ);
	}
	CLightmapLight sun;
	sun.Name = "sun";
	sun.Type = CLightmapLight::LightDir;
	sun.Direction = CVector(-1.f, 0.f, -1.f).normed();
	sun.Diffuse = CRGBA(230, 220, 200);
	sun.Specular = sun.Diffuse;
	sun.Ambient = CRGBA(0, 0, 0);
	sun.bCastShadow = true;
	sun.LightGroup = 0;
	scene.Lights.push_back(sun);
	CLightmapLight lamp;
	lamp.Name = "lamp";
	lamp.Type = CLightmapLight::LightPoint;
	lamp.Position = CVector(2.f, 3.5f, 2.5f);
	lamp.rRadiusMin = 1.f;
	lamp.rRadiusMax = 5.f;
	lamp.Diffuse = CRGBA(120, 150, 255);
	lamp.Specular = lamp.Diffuse;
	lamp.Ambient = CRGBA(0, 0, 0);
	lamp.bCastShadow = true;
	lamp.LightGroup = 1;
	scene.Lights.push_back(lamp);
	if (table)
		addTable(scene);
	return scene;
}

/// The stand-in of a receiver, as the editor builds it: its geometry with the Normal shader (a multi-LOD shape of
/// its levels for a multi-LOD receiver).
IShape *standIn(const CLightmapReceiver &receiver)
{
	CMeshBase::CMeshBaseBuild base = receiver.BaseBuild;
	for (CMaterial &material : base.Materials)
		material.setShader(CMaterial::Normal);
	if (receiver.MultiLod)
	{
		CMeshMultiLod::CMeshMultiLodBuild build;
		build.BaseMesh = base;
		build.StaticLod = true;
		for (const CLightmapReceiverGeom &geom : receiver.Geoms)
		{
			CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot slot;
			CMesh::CMeshBuild meshBuild = geom.MeshBuild;
			CMeshGeom *meshGeom = new CMeshGeom();
			meshGeom->build(meshBuild, geom.FirstMaterial + geom.NumMaterials);
			slot.MeshGeom = meshGeom;
			slot.DistMax = geom.DistMax;
			slot.Flags = geom.SlotFlags;
			build.LodMeshes.push_back(slot);
		}
		CMeshMultiLod *multiLod = new CMeshMultiLod();
		multiLod->build(build);
		return multiLod;
	}
	CMesh::CMeshBuild build = receiver.Geoms[0].MeshBuild;
	CMesh *mesh = new CMesh();
	mesh->build(base, build);
	return mesh;
}

/// Holds a collection until released (the tests that cancel while it runs); a cancel ends the wait.
class CGate
{
public:
	void wait(const NLMISC::CAtomicInt *cancel)
	{
		std::unique_lock<std::mutex> lock(m_Mutex);
		++Waiting;
		while (!m_Open && !(cancel && cancel->load()))
			m_Released.wait_for(lock, std::chrono::milliseconds(5));
	}
	void release()
	{
		std::lock_guard<std::mutex> lock(m_Mutex);
		m_Open = true;
		m_Released.notify_all();
	}
	void close()
	{
		std::lock_guard<std::mutex> lock(m_Mutex);
		m_Open = false;
		Waiting = 0;
	}
	std::atomic<int> Waiting { 0 };

private:
	std::mutex m_Mutex;
	std::condition_variable m_Released;
	bool m_Open = true;
};

/// A source that gives a copy of a scene, or wraps another source, after its gate. GateUnderLock holds
/// the wrapped source at its first progress, inside its collection (a .max file's holds the shared shape
/// build then).
class CTestSource : public NLMTLDOC::ILightmapSceneSource
{
public:
	CLightmapScene Scene;
	std::shared_ptr<NLMTLDOC::ILightmapSceneSource> Inner;
	CGate *Gate = nullptr;
	CGate *GateUnderLock = nullptr;
	std::atomic<int> *Collections = nullptr;

	bool collect(CLightmapScene &scene, std::string &error, const NLMISC::CAtomicInt *cancel, const std::function<void(float)> &progress) override
	{
		if (Collections)
			++*Collections;
		if (Gate)
			Gate->wait(cancel);
		if (cancel && cancel->load())
			return false;
		if (Inner && GateUnderLock)
		{
			bool held = false;
			const std::function<void(float)> gated = [this, cancel, &progress, &held](float fraction) {
				if (!held)
				{
					held = true;
					GateUnderLock->wait(cancel);
				}
				if (progress)
					progress(fraction);
			};
			return Inner->collect(scene, error, cancel, gated);
		}
		if (Inner)
			return Inner->collect(scene, error, cancel, progress);
		scene = Scene;
		return true;
	}
	bool holdsSharedBuild() const override { return Inner && Inner->holdsSharedBuild(); }
	std::vector<std::string> notes() const override { return Inner ? Inner->notes() : std::vector<std::string>(); }
};

#ifdef NL_OS_WINDOWS

/// The view of a memory document of the scene in code, in a hidden window, with its lighting and its
/// lightmap preview.
class CCodeView
{
public:
	/// table: the room with its multi-LOD receiver
	explicit CCodeView(TViewportDriver driver, bool table = false)
	    : m_Window(s_Size, s_Size)
	    , m_Store(m_Scratch.filePath("settings.ini"), QSettings::IniFormat)
	    , m_Settings(&m_Store)
	    , Document(m_Scratch.filePath("room.max"))
	    , Binding(&Core)
	{
		Scene = makeRoom(table);
		if (!m_Window.isValid())
		{
			Error = "the hidden window could not be made";
		}
		else
		{
			Ready = Core.init(driver, m_Window.child(), s_Size, s_Size, Error);
		}
		Lighting = new CLightingController(&m_Settings, &Core);
		Preview = new CLightmapPreview(Lighting, &Binding, &Core);
		Preview->setSettleDelay(0);
		Lighting->setLightmapPreview(Preview);
		QObject::connect(Preview, &CLightmapPreview::finished, Preview, [this](const QString &) { ++Finished; });
		QObject::connect(&Binding, &CSceneBinding::documentShown, Preview, &CLightmapPreview::setDocument);
		Preview->setSourceFactory([this](IEditorDocument *) {
			SLightmapSource source;
			std::shared_ptr<CTestSource> test = std::make_shared<CTestSource>();
			test->Scene = Scene;
			test->Gate = &Gate;
			test->Collections = &Collections;
			source.Source = test;
			return source;
		});
		NLMTL::CMaterialParams params = NLMTL::newMaterialParams("plaster");
		NLMTL::applyShaderType(params, NLMTL::ShaderLightMap);
		params.Slots[0].Enabled = false;
		const TMaterialId plaster = Document.addMaterial(params);
		NLMISC::CMatrix identity;
		identity.identity();
		for (const CLightmapReceiver &receiver : Scene.Receivers)
			Document.addNode(QString::fromStdString(receiver.NodeName), standIn(receiver), identity,
			    std::vector<TMaterialId>(receiver.BaseBuild.Materials.size(), plaster));
		Binding.setDocument(&Document);
		// over the floor from +X and -Y: the shadow of the pillar and the sun on the floor in sight
		const CVector position(7.f, -3.5f, 6.f);
		const CVector target(1.8f, 2.f, 0.3f);
		const CVector j = (target - position).normed();
		const CVector i = (j ^ CVector::K).normed();
		NLMISC::CMatrix camera;
		camera.identity();
		camera.setRot(i, j, i ^ j, true);
		camera.setPos(position);
		Core.navigation().setMatrix(camera);
		Core.navigation().setTarget(target);
		// the lights of the view off: the stand-ins in an even light, the lightmaps alone
		SLighting lighting;
		lighting.Ambient = CRGBA(90, 90, 90);
		Lighting->setLighting(lighting);
	}
	~CCodeView()
	{
		Preview->shutdown();
		Lighting->setLightmapPreview(nullptr);
		delete Preview;
		Binding.setDocument(nullptr);
		Core.release();
		delete Lighting;
	}

	bool frame(NLMISC::CBitmap &bitmap)
	{
		QApplication::processEvents();
		if (!Core.render(false))
			return false;
		Core.readBack(bitmap);
		return bitmap.getWidth() == s_Size && bitmap.getHeight() == s_Size;
	}

	QPoint pixelOf(const CVector &world)
	{
		Core.updateFrustum();
		const NLMISC::CMatrix view = Core.navigation().getViewMatrix().inverted();
		const CVector p = Core.frustum().project(view * world);
		return QPoint((int)(p.x * (float)s_Size), (int)((1.f - p.y) * (float)s_Size));
	}

	float luma(const NLMISC::CBitmap &frame, const CVector &world)
	{
		const QPoint centre = pixelOf(world);
		double sum = 0.0;
		int count = 0;
		for (int y = centre.y() - 2; y <= centre.y() + 2; ++y)
		{
			for (int x = centre.x() - 2; x <= centre.x() + 2; ++x)
			{
				const CRGBA pixel = frame.getPixelColor(x, y);
				sum += ((double)pixel.R + pixel.G + pixel.B) / 3.0;
				++count;
			}
		}
		return (float)(sum / count);
	}

	bool waitDone(int msecs = 120000)
	{
		return waitUntil(
		    [this]() {
			    const TLightmapState state = Preview->status().State;
			    return !Preview->runningWorks() && (state == LightmapDone || state == LightmapFailed);
		    },
		    msecs);
	}
	bool waitIdle(int msecs = 60000)
	{
		return waitUntil([this]() { return Preview->runningWorks() == 0; }, msecs);
	}
	/// Waits for the end of a calculation after the count before (CLightmapPreview::finished: whatever states the
	/// calculation passed through, however fast), then for every work to end
	bool waitFinished(int before, int msecs = 120000)
	{
		return waitUntil([this, before]() { return Finished > before; }, msecs) && waitDone(msecs);
	}

private:
	CScratchDir m_Scratch;
	CHiddenWindow m_Window;
	QSettings m_Store;
	CEditorSettings m_Settings;

public:
	CViewportCore Core;
	CMemoryDocument Document;
	CSceneBinding Binding;
	CLightingController *Lighting = nullptr;
	CLightmapPreview *Preview = nullptr;
	CLightmapScene Scene;
	CGate Gate;
	/// The ends of the calculations of the shown model.
	int Finished = 0;
	std::atomic<int> Collections { 0 };
	bool Ready = false;
	std::string Error;
};

bool equalFrames(const NLMISC::CBitmap &a, const NLMISC::CBitmap &b)
{
	return a.getWidth() == b.getWidth() && a.getHeight() == b.getHeight() && a.getPixels().size() == b.getPixels().size()
	    && std::memcmp(&a.getPixels()[0], &b.getPixels()[0], a.getPixels().size()) == 0;
}

int nodesLightmapped(CSceneBinding &binding)
{
	int count = 0;
	for (const std::pair<quint32, QString> &node : binding.shownNodes())
		count += binding.isLightmapped(node.first) ? 1 : 0;
	return count;
}

/// On the threads of the preview (the machine's cores but one): the results land as they are finished, the
/// lightmapped shapes come into the view in another order from run to run.
void checkCodeScene(TViewportDriver driver)
{
	CCodeView v(driver);
	if (!v.Ready)
	{
		if (v.Error.find("cannot be loaded") != std::string::npos)
			GTEST_SKIP() << v.Error;
		FAIL() << v.Error;
	}
	const QString tag = QString::fromLatin1(viewportDriverName(driver));
	NLMISC::CBitmap standIn, lit, frame;
	ASSERT_TRUE(v.frame(standIn));
	CSampleRenderer::toImage(standIn).save(lightmapReviewDir() + QString("/code_%1_standin.png").arg(tag));
	// the stand-ins have no shadows: the floor is as bright in the pillar's shadow as in the sun
	EXPECT_NEAR(v.luma(standIn, s_InShadow), v.luma(standIn, s_InSun), 6.f);

	v.Lighting->setLightmaps(true);
	ASSERT_TRUE(v.waitDone()) << v.Preview->status().Text.toStdString();
	ASSERT_EQ(v.Preview->status().State, LightmapDone) << v.Preview->status().Text.toStdString();
	EXPECT_EQ(v.Preview->status().Lit, 3u);
	EXPECT_EQ(nodesLightmapped(v.Binding), 3);
	EXPECT_EQ(v.Preview->counters().Collections, 1u);
	ASSERT_TRUE(v.frame(lit));
	CSampleRenderer::toImage(lit).save(lightmapReviewDir() + QString("/code_%1_lightmaps.png").arg(tag));
	// the shadow of the pillar is in the lightmap
	const float shadow = v.luma(lit, s_InShadow);
	const float sun = v.luma(lit, s_InSun);
	EXPECT_LT(shadow * 2.f, sun) << "shadow " << shadow << " sun " << sun;
	EXPECT_FALSE(equalFrames(standIn, lit));

	// the layers: the sun's group 0 and the lamp's group 1; the sun's switched off without a calculation
	const std::vector<SLightmapLayerState> layers = v.Preview->layers();
	ASSERT_EQ(layers.size(), 2u);
	EXPECT_EQ(layers[0].Id, "group.0");
	EXPECT_EQ(layers[1].Id, "group.1");
	const uint runsBefore = v.Preview->counters().Runs;
	const uint preparesBefore = v.Preview->counters().Prepares;
	QString error;
	const bool off = false, on = true;
	ASSERT_TRUE(v.Preview->setLayer("group.0", &off, nullptr, error)) << error.toStdString();
	ASSERT_TRUE(v.frame(frame));
	EXPECT_LT(v.luma(frame, s_InSun), sun * 0.7f);
	CSampleRenderer::toImage(frame).save(lightmapReviewDir() + QString("/code_%1_sun_layer_off.png").arg(tag));
	ASSERT_TRUE(v.Preview->setLayer("group.0", &on, nullptr, error)) << error.toStdString();
	ASSERT_TRUE(v.frame(frame));
	EXPECT_TRUE(equalFrames(frame, lit));
	// a tint of a layer, the day and night of the game
	const CRGBA red(255, 0, 0);
	ASSERT_TRUE(v.Preview->setLayer("group.0", nullptr, &red, error)) << error.toStdString();
	ASSERT_TRUE(v.frame(frame));
	const CRGBA tinted = frame.getPixelColor(v.pixelOf(s_InSun).x(), v.pixelOf(s_InSun).y());
	EXPECT_GT((int)tinted.R, (int)tinted.G + 20);
	const CRGBA white = CRGBA::White;
	ASSERT_TRUE(v.Preview->setLayer("group.0", nullptr, &white, error));
	EXPECT_EQ(v.Preview->counters().Runs, runsBefore);
	EXPECT_EQ(v.Preview->counters().Prepares, preparesBefore);
	EXPECT_EQ(v.Collections.load(), 1);

	// the Scene sun: switched on it is baked (the scene is prepared again, not collected)
	SLight sceneSun = *v.Lighting->lighting().find("scene.sun");
	sceneSun.Enabled = true;
	sceneSun.Diffuse = CRGBA::White;
	sceneSun.Azimuth = 0.f;
	sceneSun.Elevation = 60.f;
	int finished = v.Finished;
	v.Lighting->updateLight(sceneSun);
	ASSERT_TRUE(v.waitFinished(finished)) << v.Preview->status().Text.toStdString();
	EXPECT_EQ(v.Preview->counters().Runs, runsBefore + 1);
	EXPECT_EQ(v.Collections.load(), 1);
	const TLightmapSceneMode mode = v.Preview->sceneMode();
	// OpenGL draws 256 lightmaps of a material, Direct3D 4: two layers of the file leave room for 2
	EXPECT_EQ(mode, driver == ViewportDirect3d ? SceneModeShared : SceneModeSeparate) << v.Preview->layerRule().toStdString();
	const std::vector<SLightmapLayerState> withSun = v.Preview->layers();
	ASSERT_EQ(withSun.size(), 3u);
	EXPECT_TRUE(withSun[2].Editor);
	EXPECT_EQ(withSun[2].Id, mode == SceneModeSeparate ? std::string("scene.sun") : std::string("scene"));
	EXPECT_EQ(v.Preview->lightUse(*v.Lighting->lighting().find("scene.sun")).Use, LightmapUseBaked);
	ASSERT_TRUE(v.frame(lit));
	CSampleRenderer::toImage(lit).save(lightmapReviewDir() + QString("/code_%1_scene_sun.png").arg(tag));
	// its colour: a tint of its layer in a layer of its own, baked in the shared one
	const uint runs = v.Preview->counters().Runs;
	sceneSun.Diffuse = CRGBA(255, 60, 60);
	finished = v.Finished;
	v.Lighting->updateLight(sceneSun);
	if (mode == SceneModeSeparate)
	{
		QApplication::processEvents();
		ASSERT_TRUE(v.frame(frame));
		EXPECT_FALSE(equalFrames(frame, lit));
		EXPECT_EQ(v.Preview->counters().Runs, runs);
		// and its check: the layer, without a calculation
		sceneSun.Enabled = false;
		v.Lighting->updateLight(sceneSun);
		QApplication::processEvents();
		EXPECT_EQ(v.Preview->counters().Runs, runs);
		EXPECT_EQ(v.Preview->lightUse(*v.Lighting->lighting().find("scene.sun")).Use, LightmapUseBaked);
		sceneSun.Enabled = true;
		v.Lighting->updateLight(sceneSun);
	}
	else
	{
		ASSERT_TRUE(v.waitFinished(finished));
		EXPECT_EQ(v.Preview->counters().Runs, runs + 1);
	}
	// its direction calculates again
	const uint beforeTurn = v.Preview->counters().Runs;
	sceneSun.Azimuth = 120.f;
	finished = v.Finished;
	v.Lighting->updateLight(sceneSun);
	ASSERT_TRUE(v.waitFinished(finished));
	EXPECT_GT(v.Preview->counters().Runs, beforeTurn);
	EXPECT_EQ(v.Collections.load(), 1);
	// the lighting of the stand-ins' picture again
	SLight defaults;
	builtinLight("scene.sun", defaults);
	v.Lighting->updateLight(defaults);
	ASSERT_TRUE(v.waitDone());

	// off: exactly the picture of before
	v.Lighting->setLightmaps(false);
	QApplication::processEvents();
	ASSERT_TRUE(v.frame(frame));
	EXPECT_TRUE(equalFrames(frame, standIn));
	EXPECT_EQ(nodesLightmapped(v.Binding), 0);
}

/// The view node of a name
quint32 viewNodeOf(CSceneBinding &binding, const char *name)
{
	for (const std::pair<quint32, QString> &node : binding.shownNodes())
	{
		if (node.second == QString::fromLatin1(name))
			return node.first;
	}
	return 0;
}

/// A multi-LOD receiver is lightmapped level by level: each level the LOD level selector shows has the lightmaps of its own
/// node (the shadow of the pillar on the strip at the first level, whose node receives shadows; none at the second, whose
/// node does not: the second level drawn with the first's lightmaps would show it), none is its stand-in
void checkMultiLodLevels(TViewportDriver driver)
{
	CCodeView v(driver, true);
	if (!v.Ready)
	{
		if (v.Error.find("cannot be loaded") != std::string::npos)
			GTEST_SKIP() << v.Error;
		FAIL() << v.Error;
	}
	const QString tag = QString::fromLatin1(viewportDriverName(driver));
	const quint32 table = viewNodeOf(v.Binding, s_TableLevels[0]);
	ASSERT_NE(0u, table);
	v.Lighting->setLightmaps(true);
	ASSERT_TRUE(v.waitDone()) << v.Preview->status().Text.toStdString();
	ASSERT_EQ(v.Preview->status().State, LightmapDone) << v.Preview->status().Text.toStdString();
	EXPECT_EQ(v.Preview->status().Lit, 4u) << v.Preview->status().Text.toStdString();
	EXPECT_EQ(nodesLightmapped(v.Binding), 4);
	EXPECT_TRUE(v.Binding.isLightmapped(table));

	// the lightmaps of the levels, a level after the other, each named in the receiver's state
	bool found = false;
	for (const SLightmapReceiverState &state : v.Preview->receivers())
	{
		if (state.Node != QString::fromLatin1(s_TableLevels[0]))
			continue;
		found = true;
		EXPECT_EQ(QString("lit"), state.Status);
		EXPECT_TRUE(state.Shown);
		EXPECT_TRUE(state.Reason.isEmpty()) << state.Reason.toStdString();
		// the sun's and the lamp's layers of each level
		EXPECT_EQ(4u, state.Bitmaps.size());
	}
	EXPECT_TRUE(found);

	for (sint32 level = 1; level <= 2; ++level)
	{
		SCOPED_TRACE(level);
		SViewportOptions options = v.Core.options();
		options.Lod = level == 1 ? LodFinest : level;
		v.Core.setOptions(options);
		v.Binding.beforeFrame();
		NLMISC::CBitmap frame;
		ASSERT_TRUE(v.frame(frame));
		ASSERT_TRUE(v.frame(frame));
		CSampleRenderer::toImage(frame).save(lightmapReviewDir() + QString("/code_%1_multi_lod_level_%2.png").arg(tag).arg(level));
		EXPECT_EQ((uint)(level - 1), v.Binding.lodShownOfNode(table));
		// the pillar's shadow on the strip at the first level: the level is drawn with its lightmaps, not as the stand-in;
		// none at the second, drawn with its own
		const float shadow = v.luma(frame, s_TableInShadow);
		const float sun = v.luma(frame, s_TableInSun);
		if (level == 1)
			EXPECT_LT(shadow * 2.f, sun) << "shadow " << shadow << " sun " << sun;
		else
			EXPECT_GT(shadow, sun * 0.8f) << "shadow " << shadow << " sun " << sun;
	}
}

#endif

} // namespace

// What the preview keys a material by holds the size and time of the texture file of a blended or alpha tested occluder, whose alpha
// makes its shadow: a texture changed on disk (the materials that read it are told as changed) has the scene collected again, the
// ray tracer reading the textures of the new scene; an opaque material's key does not follow its texture's file
TEST(CUTMtledLightmaps, theKeyOfABlendedOccluderFollowsItsTextureFile)
{
	CScratchDir dir;
	ASSERT_TRUE(dir.isValid());
	const QString path = dir.filePath("leaf.tga");
	const auto write = [&path](const QByteArray &bytes) {
		QFile out(path);
		ASSERT_TRUE(out.open(QIODevice::WriteOnly | QIODevice::Truncate));
		out.write(bytes);
	};
	write(QByteArray(64, 'a'));
	{
		// (an hour ago: the file written again below has another time)
		QFile old(path);
		ASSERT_TRUE(old.open(QIODevice::ReadWrite));
		ASSERT_TRUE(old.setFileTime(QDateTime::currentDateTime().addSecs(-3600), QFileDevice::FileModificationTime));
	}
	NL3D::CMaterial tested, blended, opaque;
	for (NL3D::CMaterial *material : { &tested, &blended, &opaque })
	{
		material->initUnlit();
		material->setTexture(0, new NL3D::CTextureFile(path.toUtf8().constData()));
	}
	tested.setAlphaTest(true);
	blended.setBlend(true);
	const QByteArray testedBefore = CLightmapPreview::materialFingerprint(tested);
	const QByteArray blendedBefore = CLightmapPreview::materialFingerprint(blended);
	const QByteArray opaqueBefore = CLightmapPreview::materialFingerprint(opaque);
	EXPECT_EQ(testedBefore, CLightmapPreview::materialFingerprint(tested)) << "the same file, the same key";
	write(QByteArray(96, 'b'));
	EXPECT_NE(testedBefore, CLightmapPreview::materialFingerprint(tested));
	EXPECT_NE(blendedBefore, CLightmapPreview::materialFingerprint(blended));
	EXPECT_EQ(opaqueBefore, CLightmapPreview::materialFingerprint(opaque));
}

namespace {

/// The lightmaps the preview holds, by receiver and stage.
std::vector<std::vector<NLMISC::CBitmap>> heldLightmaps(CLightmapPreview &preview)
{
	std::vector<std::vector<NLMISC::CBitmap>> held;
	for (const SLightmapReceiverState &receiver : preview.receivers())
	{
		held.push_back(std::vector<NLMISC::CBitmap>());
		for (const NLMISC::CBitmap *bitmap : receiver.Bitmaps)
			held.back().push_back(*bitmap);
	}
	return held;
}

bool sameBitmap(const NLMISC::CBitmap &a, const NLMISC::CBitmap &b)
{
	return a.getWidth() == b.getWidth() && a.getHeight() == b.getHeight() && a.getPixels().size() == b.getPixels().size()
	    && (a.getPixels().empty() || std::memcmp(&a.getPixels()[0], &b.getPixels()[0], a.getPixels().size()) == 0);
}

bool sameLightmaps(const std::vector<NLMISC::CBitmap> &a, const std::vector<NLMISC::CBitmap> &b)
{
	if (a.size() != b.size())
		return false;
	for (size_t i = 0; i < a.size(); ++i)
	{
		if (!sameBitmap(a[i], b[i]))
			return false;
	}
	return true;
}

} // namespace

#ifdef NL_OS_WINDOWS

TEST(CUTMtledLightmaps, codeSceneOpenGl)
{
	checkCodeScene(ViewportOpenGl);
}

TEST(CUTMtledLightmaps, multiLodLevelsOpenGl)
{
	checkMultiLodLevels(ViewportOpenGl);
}

TEST(CUTMtledLightmaps, multiLodLevelsOpenGl3)
{
	checkMultiLodLevels(ViewportOpenGl3);
}

TEST(CUTMtledLightmaps, multiLodLevelsDirect3d)
{
	checkMultiLodLevels(ViewportDirect3d);
}

// A node twice a level of a multi-LOD shape: the export writes one set of lightmaps for both, the view shows each level
// with its own; the panel's notes say it, naming the node, the shape and the remedy
TEST(CUTMtledLightmaps, levelsWhoseLightmapsAreNamedAlikeAreANote)
{
	CCodeView v(ViewportOpenGl, true);
	if (!v.Ready)
	{
		if (v.Error.find("cannot be loaded") != std::string::npos)
			GTEST_SKIP() << v.Error;
		FAIL() << v.Error;
	}
	ASSERT_EQ(std::string(s_TableLevels[0]), v.Scene.Receivers.back().NodeName);
	v.Scene.Receivers.back().Geoms[1].NodeName = s_TableLevels[0];
	v.Lighting->setLightmaps(true);
	ASSERT_TRUE(v.waitDone()) << v.Preview->status().Text.toStdString();
	const QStringList notes = v.Preview->status().Notes;
	ASSERT_EQ(1, notes.size()) << notes.join("\n").toStdString();
	EXPECT_TRUE(notes[0].startsWith("In the export, the lightmaps of 'table' (level 1 of 'table') and 'table' (level 2 of 'table') are named "
	                                "alike (r_table_<n>.tga)"))
	    << notes[0].toStdString();
	EXPECT_TRUE(notes[0].contains("Give each level a node of its own. The view shows each with the lightmaps calculated for it."))
	    << notes[0].toStdString();
}

TEST(CUTMtledLightmaps, codeSceneOpenGl3)
{
	checkCodeScene(ViewportOpenGl3);
}

TEST(CUTMtledLightmaps, codeSceneDirect3d)
{
	checkCodeScene(ViewportDirect3d);
}

TEST(CUTMtledLightmaps, cancellations)
{
	CCodeView v(ViewportOpenGl);
	if (!v.Ready)
		GTEST_SKIP() << v.Error;

	// off and on again while the cancelled run still ends: the next run starts when it has
	v.Gate.close();
	v.Lighting->setLightmaps(true);
	ASSERT_TRUE(waitUntil([&v]() { return v.Gate.Waiting.load() > 0; }, 60000));
	v.Lighting->setLightmaps(false);
	QApplication::processEvents();
	v.Lighting->setLightmaps(true);
	QApplication::processEvents();
	EXPECT_EQ(v.Preview->runningWorks(), 1u);
	v.Gate.release();
	ASSERT_TRUE(v.waitDone()) << v.Preview->status().Text.toStdString();
	EXPECT_EQ(v.Preview->status().State, LightmapDone);
	EXPECT_EQ(nodesLightmapped(v.Binding), 3);
	v.Lighting->setLightmaps(false);
	ASSERT_TRUE(v.waitIdle());
	QApplication::processEvents();
	EXPECT_EQ(nodesLightmapped(v.Binding), 0);
	// an edit of what the lightmapper reads while off: the next calculation collects the scene again
	{
		IMaterialEditTarget *plaster = v.Document.materials()->editTarget(v.Document.findMaterial("plaster"));
		plaster->requestEdit(NLMTL::CParamKey(NLMTL::P_cDiffuse), NLMTL::CParamValue::fromColor(NLMTL::CColorF(0.9f, 0.9f, 0.9f)), SInteraction::single());
		QApplication::processEvents();
	}

	// off during a calculation: nothing of it is applied, the stand-ins stay
	const uint appliedBefore = v.Preview->counters().Applied;
	v.Gate.close();
	v.Lighting->setLightmaps(true);
	ASSERT_TRUE(waitUntil([&v]() { return v.Gate.Waiting.load() > 0; }, 60000));
	v.Lighting->setLightmaps(false);
	v.Gate.release();
	ASSERT_TRUE(v.waitIdle());
	QApplication::processEvents();
	EXPECT_EQ(v.Preview->counters().Applied, appliedBefore);
	EXPECT_EQ(nodesLightmapped(v.Binding), 0);
	EXPECT_EQ(v.Preview->status().State, LightmapOff);

	// on again: the scene the work kept is prepared again, not collected
	const int kept = v.Collections.load();
	const int onAgain = v.Finished;
	v.Lighting->setLightmaps(true);
	ASSERT_TRUE(v.waitFinished(onAgain)) << v.Preview->status().Text.toStdString();
	EXPECT_EQ(v.Preview->status().State, LightmapDone);
	EXPECT_EQ(nodesLightmapped(v.Binding), 3);

	// an edit that changes what the lightmapper reads: the scene is collected again; a second one during
	// that collection drops its run, and the next one collects once more
	const TMaterialId plaster = v.Document.findMaterial("plaster");
	IMaterialEditTarget *target = v.Document.materials()->editTarget(plaster);
	ASSERT_NE(target, nullptr);
	v.Gate.close();
	target->requestEdit(NLMTL::CParamKey(NLMTL::P_cDiffuse), NLMTL::CParamValue::fromColor(NLMTL::CColorF(0.5f, 0.5f, 0.5f)), SInteraction::single());
	ASSERT_TRUE(waitUntil([&v]() { return v.Gate.Waiting.load() > 0; }, 60000)) << v.Preview->status().Text.toStdString();
	EXPECT_EQ(nodesLightmapped(v.Binding), 0);
	const uint dropped = v.Preview->counters().Applied;
	target->requestEdit(NLMTL::CParamKey(NLMTL::P_cDiffuse), NLMTL::CParamValue::fromColor(NLMTL::CColorF(0.6f, 0.6f, 0.6f)), SInteraction::single());
	QApplication::processEvents();
	v.Gate.release();
	ASSERT_TRUE(v.waitDone());
	EXPECT_EQ(v.Preview->status().State, LightmapDone);
	EXPECT_EQ(v.Collections.load(), kept + 2);
	EXPECT_EQ(nodesLightmapped(v.Binding), 3);
	EXPECT_EQ(v.Preview->counters().Applied, dropped + 3);
	// an edit only drawn (no change of what the lightmapper reads) calculates nothing
	const uint runs = v.Preview->counters().Runs;
	target->requestEdit(NLMTL::CParamKey(NLMTL::P_bUnlighted), NLMTL::CParamValue::fromBool(true), SInteraction::single());
	QApplication::processEvents();
	QApplication::processEvents();
	EXPECT_EQ(v.Preview->counters().Runs, runs);
	EXPECT_EQ(nodesLightmapped(v.Binding), 3);

	// another model shown during a calculation (as a scene that replaces another): the first one's calculation and
	// results go, the second calculates; the first shown again is calculated again
	CMemoryDocument *other = new CMemoryDocument(QDir::tempPath() + "/other.max");
	{
		NLMTL::CMaterialParams params = NLMTL::newMaterialParams("plaster");
		NLMTL::applyShaderType(params, NLMTL::ShaderLightMap);
		params.Slots[0].Enabled = false;
		const TMaterialId id = other->addMaterial(params);
		NLMISC::CMatrix identity;
		identity.identity();
		for (const CLightmapReceiver &receiver : v.Scene.Receivers)
			other->addNode(QString::fromStdString(receiver.NodeName), standIn(receiver), identity, std::vector<TMaterialId>(1, id));
	}
	v.Gate.close();
	v.Binding.setDocument(other);
	ASSERT_TRUE(waitUntil([&v]() { return v.Gate.Waiting.load() > 0; }, 60000));
	const int collected = v.Collections.load();
	v.Binding.setDocument(&v.Document);
	v.Gate.release();
	ASSERT_TRUE(v.waitDone()) << v.Preview->status().Text.toStdString();
	EXPECT_EQ(v.Preview->status().State, LightmapDone);
	EXPECT_EQ(nodesLightmapped(v.Binding), 3);
	EXPECT_GT(v.Collections.load(), collected) << "the first model shown again is collected again";
	// closing a model during its calculation
	v.Gate.close();
	v.Binding.setDocument(other);
	ASSERT_TRUE(waitUntil([&v]() { return v.Gate.Waiting.load() > 0; }, 60000));
	const uint applied = v.Preview->counters().Applied;
	v.Binding.setDocument(nullptr);
	delete other;
	v.Gate.release();
	ASSERT_TRUE(v.waitIdle());
	QApplication::processEvents();
	EXPECT_EQ(v.Preview->counters().Applied, applied);
	v.Binding.setDocument(&v.Document);
	ASSERT_TRUE(v.waitDone());
	EXPECT_EQ(nodesLightmapped(v.Binding), 3);
}

/// A receiver whose calculation fails (here it throws, as the lightmapper's test hook makes it, an exception or out of
/// memory) comes as a failed result with the reason, which the receiver shows; the others are lit and the
/// calculation ends done, saying how many failed.
TEST(CUTMtledLightmaps, aFailedReceiverShowsItsReason)
{
	CCodeView v(ViewportOpenGl);
	if (!v.Ready)
		GTEST_SKIP() << v.Error;
	const NL3D::CLightmapContext::TTestFailure failures[] = { NL3D::CLightmapContext::TestFailException, NL3D::CLightmapContext::TestFailOutOfMemory };
	for (const NL3D::CLightmapContext::TTestFailure failure : failures)
	{
		SCOPED_TRACE((int)failure);
		v.Preview->setTestReceiverFailure(1, failure);
		const int finished = v.Finished;
		v.Lighting->setLightmaps(true);
		ASSERT_TRUE(v.waitFinished(finished)) << v.Preview->status().Text.toStdString();
		EXPECT_EQ(v.Preview->status().State, LightmapDone) << v.Preview->status().Text.toStdString();
		EXPECT_NE(v.Preview->status().Text.indexOf("1 failed"), -1) << v.Preview->status().Text.toStdString();
		const std::vector<SLightmapReceiverState> receivers = v.Preview->receivers();
		ASSERT_EQ(receivers.size(), 3u);
		EXPECT_EQ(receivers[1].Status, QString("failed"));
		EXPECT_FALSE(receivers[1].Reason.isEmpty());
		if (failure == NL3D::CLightmapContext::TestFailException)
			EXPECT_NE(receivers[1].Reason.indexOf("the test failure of the receiver"), -1) << receivers[1].Reason.toStdString();
		EXPECT_FALSE(receivers[1].Shown);
		EXPECT_TRUE(receivers[0].Shown);
		EXPECT_TRUE(receivers[2].Shown);
		EXPECT_EQ(nodesLightmapped(v.Binding), 2);
		v.Lighting->setLightmaps(false);
		ASSERT_TRUE(v.waitIdle());
		QApplication::processEvents();
	}
	// without the failure every receiver is lit again
	v.Preview->setTestReceiverFailure(0, NL3D::CLightmapContext::TestFailNone);
	const int finished = v.Finished;
	v.Lighting->setLightmaps(true);
	ASSERT_TRUE(v.waitFinished(finished)) << v.Preview->status().Text.toStdString();
	EXPECT_EQ(nodesLightmapped(v.Binding), 3);
}

/// A light of the file that shares its layer: its check calculates again the receivers it reaches, and
/// only those; the others keep their lightmaps, byte for byte those of a calculation of every receiver.
TEST(CUTMtledLightmaps, aSharedLayerLightCalculatesTheReceiversItReaches)
{
	CCodeView v(ViewportOpenGl);
	if (!v.Ready)
		GTEST_SKIP() << v.Error;
	// a small lamp by the back wall, in the group of the room's lamp: it reaches that wall alone
	CLightmapLight wallLamp = v.Scene.Lights[1];
	wallLamp.Name = "wall_lamp";
	wallLamp.Position = CVector(3.5f, 3.9f, 2.5f);
	wallLamp.rRadiusMin = 0.3f;
	wallLamp.rRadiusMax = 0.8f;
	wallLamp.Diffuse = CRGBA(255, 255, 255);
	v.Scene.Lights.push_back(wallLamp);
	// the File set lists the lights of the scene (the memory document reads none of its own)
	std::vector<SLight> fileLights;
	for (const CLightmapLight &light : v.Scene.Lights)
	{
		SLight file;
		file.Name = light.Name;
		file.Kind = light.Type == CLightmapLight::LightDir ? LightDirectional : LightPoint;
		file.Decoded = true;
		file.Enabled = true;
		file.Static = true;
		file.Realtime = false;
		file.LightGroup = light.LightGroup;
		fileLights.push_back(file);
	}
	SLighting lighting = v.Lighting->lighting();
	lighting.setFileLights(fileLights);
	v.Lighting->setLighting(lighting);

	v.Lighting->setLightmaps(true);
	ASSERT_TRUE(v.waitDone()) << v.Preview->status().Text.toStdString();
	ASSERT_EQ(v.Preview->status().State, LightmapDone);
	ASSERT_EQ(v.Preview->layers().size(), 2u);
	const std::vector<std::vector<NLMISC::CBitmap>> all = heldLightmaps(*v.Preview);
	ASSERT_EQ(all.size(), 3u);
	const uint results = v.Preview->counters().Results;
	const uint kept = v.Preview->counters().Kept;
	const uint prepares = v.Preview->counters().Prepares;

	// the wall lamp off: the back wall alone is calculated again, the floor and the other wall keep theirs
	SLight off = *v.Lighting->lighting().find("file.2");
	ASSERT_EQ(off.Name, "wall_lamp");
	off.Enabled = false;
	int finished = v.Finished;
	v.Lighting->updateLight(off);
	ASSERT_TRUE(v.waitFinished(finished)) << v.Preview->status().Text.toStdString();
	ASSERT_EQ(v.Preview->status().State, LightmapDone);
	EXPECT_EQ(v.Preview->counters().Results, results + 1);
	EXPECT_EQ(v.Preview->counters().Kept, kept + 2);
	EXPECT_EQ(v.Preview->counters().Prepares, prepares + 1);
	EXPECT_EQ(v.Collections.load(), 1);
	EXPECT_EQ(nodesLightmapped(v.Binding), 3);
	const std::vector<std::vector<NLMISC::CBitmap>> partial = heldLightmaps(*v.Preview);
	ASSERT_EQ(partial.size(), 3u);
	EXPECT_TRUE(sameLightmaps(partial[0], all[0]));
	EXPECT_TRUE(sameLightmaps(partial[1], all[1]));
	EXPECT_FALSE(sameLightmaps(partial[2], all[2]));

	// the same lightmaps as a calculation of every receiver in this state: off and on again
	v.Lighting->setLightmaps(false);
	ASSERT_TRUE(v.waitIdle());
	QApplication::processEvents();
	const uint before = v.Preview->counters().Results;
	finished = v.Finished;
	v.Lighting->setLightmaps(true);
	ASSERT_TRUE(v.waitFinished(finished)) << v.Preview->status().Text.toStdString();
	EXPECT_EQ(v.Preview->counters().Results, before + 3);
	const std::vector<std::vector<NLMISC::CBitmap>> full = heldLightmaps(*v.Preview);
	ASSERT_EQ(full.size(), 3u);
	for (size_t r = 0; r < 3; ++r)
		EXPECT_TRUE(sameLightmaps(full[r], partial[r])) << "receiver " << r;

	// on again: the back wall alone once more, its lightmaps those of the first calculation
	off.Enabled = true;
	finished = v.Finished;
	v.Lighting->updateLight(off);
	ASSERT_TRUE(v.waitFinished(finished));
	EXPECT_EQ(v.Preview->counters().Results, before + 4);
	const std::vector<std::vector<NLMISC::CBitmap>> again = heldLightmaps(*v.Preview);
	for (size_t r = 0; r < 3; ++r)
		EXPECT_TRUE(sameLightmaps(again[r], all[r])) << "receiver " << r;

	// the room's lamp, which reaches every receiver: all of them
	SLight lamp = *v.Lighting->lighting().find("file.1");
	lamp.Enabled = false;
	finished = v.Finished;
	v.Lighting->updateLight(lamp);
	ASSERT_TRUE(v.waitFinished(finished));
	EXPECT_EQ(v.Preview->counters().Results, before + 7);
	EXPECT_EQ(nodesLightmapped(v.Binding), 3);
}

#endif

// ---------------------------------------------------------------------------------------------
// Files of the graphics checkout

namespace {

/// An interior (two groups, a night spot), an outdoor building (the Sun and an ambient light in group 1,
/// lamps in groups 0 and 2), a building with animated lights in groups 0 and 1, an interior with
/// stained glass.
const char *s_Interior = "stuff/matis/decors/constructions/ma_mairie_annexe.max";
const char *s_Atelier = "stuff/generique/decors/constructions/gen_bt_atelier.max";
const char *s_MultiGroup = "stuff/fyros/decors/constructions/fy_cn_sheriff.max";
const char *s_StainedGlass = "stuff/fyros/decors/constructions/fy_cn_smokehouse.max";

CLightmapPreview *previewOf(CEditorFixture &f)
{
	return f.controller() ? f.controller()->lightmaps() : nullptr;
}

bool waitForLightmaps(CEditorFixture &f, int msecs = 600000)
{
	CLightmapPreview *preview = previewOf(f);
	return waitUntil(
	    [preview]() {
		    const TLightmapState state = preview->status().State;
		    return !preview->runningWorks() && (state == LightmapDone || state == LightmapFailed || state == LightmapUnavailable);
	    },
	    msecs);
}

bool openCorpus(CEditorFixture &f, const char *file, QString &error)
{
	if (!f.Project.copyCorpusFile(file, error) || !f.start(error))
		return false;
	if (!f.viewReady())
	{
		error = "no view: " + f.window()->viewport()->problem();
		return false;
	}
	// (the particle systems of the file left out from the start: they run, the lights they emit light the scene while they
	// do, and the pictures are compared pixel for pixel)
	if (f.window()->viewportOptions().Shown & showBit(ShowParticles))
		f.window()->showAction(ShowParticles)->trigger();
	if (!f.open(file, error))
		return false;
	f.settle();
	return true;
}

/// The bytes of a bitmap as the standalone lightmapper writes it (a 32-bit TGA).
std::vector<uint8> tgaBytes(const NLMISC::CBitmap &bitmap)
{
	NLMISC::CMemStream stream(false);
	const_cast<NLMISC::CBitmap &>(bitmap).writeTGA(stream, 32);
	return std::vector<uint8>(stream.buffer(), stream.buffer() + stream.length());
}

std::vector<uint8> fileBytes(const std::string &path)
{
	std::vector<uint8> bytes;
	NLMISC::CIFile file;
	if (!file.open(path))
		return bytes;
	bytes.resize(file.getFileSize());
	if (!bytes.empty())
		file.serialBuffer(&bytes[0], (uint)bytes.size());
	return bytes;
}

/// The standalone lightmapper's files of each receiver (its node and the texture names by stage).
class CToolFiles : public CMeshLightmapper::IResultSink
{
public:
	std::string Dir;
	std::string Project;
	std::vector<std::pair<std::string, std::vector<std::string>>> Receivers;
	void receiverDone(CMeshLightmapper::CReceiverResult &result) override
	{
		std::string error;
		EXPECT_TRUE(SLMWRITER::writeLightmapFiles(result, Dir, Project, false, error)) << error;
		std::vector<std::string> names;
		for (const CMeshLightmapper::CLayer &layer : result.Layers)
		{
			if (names.size() <= layer.Stage)
				names.resize(layer.Stage + 1);
			names[layer.Stage] = layer.TextureName;
		}
		Receivers.push_back(std::make_pair(result.NodeName, names));
	}
};

/// The options of the standalone lightmapper without options (shape_lightmapper's defaults, the fast settings of the preview).
CMeshLightmapper::COptions toolDefaults()
{
	CMeshLightmapper::COptions options;
	options.bShadow = true;
	options.rLumelSize = 0.25f;
	options.nOverSampling = 1;
	return options;
}

/// Compares the lightmaps the preview holds with the standalone lightmapper's files for the scene of
/// the shown model at the options given (the tool's defaults unless said): through its file (.lmscene) or in memory.
void compareWithTool(CEditorFixture &f, bool throughFile, const CMeshLightmapper::COptions &options = toolDefaults())
{
	CLightmapPreview *preview = previewOf(f);
	QString reason;
	std::unique_ptr<NLMTLDOC::ILightmapSceneSource> source = f.document()->lightmapSceneSource(reason);
	ASSERT_TRUE(source) << reason.toStdString();
	CLightmapScene scene;
	std::string error;
	ASSERT_TRUE(source->collect(scene, error, nullptr, std::function<void(float)>())) << error;
	const std::string dir = NLMISC::CPath::standardizePath(f.Project.scratch().filePath("tool_lightmaps").toStdString(), true);
	QDir().mkpath(QString::fromStdString(dir));
	if (throughFile)
	{
		// as pipeline_max_export_shape --lm-scene and shape_lightmapper exchange it
		const std::string path = dir + "scene.lmscene";
		scene.save(path);
		scene = CLightmapScene();
		scene.load(path);
	}
	CLightmapContext context;
	const std::string project = scene.ProjectName;
	context.swapScene(scene);
	context.setOptions(options);
	ASSERT_TRUE(context.prepare());
	CToolFiles files;
	files.Dir = dir;
	files.Project = project;
	ASSERT_TRUE(context.calculateAll(files));
	const std::vector<SLightmapReceiverState> receivers = preview->receivers();
	ASSERT_EQ(receivers.size(), files.Receivers.size());
	uint compared = 0;
	for (size_t r = 0; r < receivers.size(); ++r)
	{
		ASSERT_EQ(receivers[r].Node.toStdString(), files.Receivers[r].first);
		const std::vector<std::string> &names = files.Receivers[r].second;
		ASSERT_EQ(receivers[r].Bitmaps.size(), names.size()) << files.Receivers[r].first;
		for (size_t s = 0; s < names.size(); ++s)
		{
			const std::vector<uint8> tool = fileBytes(dir + names[s]);
			ASSERT_FALSE(tool.empty()) << names[s];
			EXPECT_TRUE(tgaBytes(*receivers[r].Bitmaps[s]) == tool) << files.Receivers[r].first << " stage " << s << " (" << names[s] << ")";
			++compared;
		}
	}
	EXPECT_GT(compared, 0u);
	std::cout << "compared " << compared << " lightmaps of " << receivers.size() << " receivers with the standalone lightmapper's" << (throughFile ? " (through its file)" : " (in memory)") << std::endl;
}

/// The lightmaps of a file of the corpus with a driver: drawn, shaded, a layer switched off and on again
/// without a calculation (the picture changes, then is the one of before), and the stand-ins again.
/// checkLayerSwitch false: the pictures of the layer switch are saved, not checked (the atelier with the
/// Direct3D driver, see corpusAtelierLayerSwitchDirect3d).
void checkCorpus(const char *file, TViewportDriver driver, bool checkLayerSwitch = true)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	CEditorFixture f(driver);
	QString error;
	if (!openCorpus(f, file, error))
	{
		if (error.startsWith("no view") && error.contains("cannot be loaded"))
			GTEST_SKIP() << error.toStdString();
		FAIL() << error.toStdString();
	}
	CLightmapPreview *preview = previewOf(f);
	ASSERT_TRUE(preview->available());
	f.window()->viewport()->frameAll();
	f.settle();
	const QImage standIn = f.frame();
	const QString tag = QString("%1_%2").arg(QFileInfo(file).completeBaseName(), QString::fromLatin1(viewportDriverName(driver)));
	standIn.save(lightmapReviewDir() + QString("/corpus_%1_standin.png").arg(tag));
	f.window()->lighting()->setLightmaps(true);
	ASSERT_TRUE(waitForLightmaps(f)) << preview->status().Text.toStdString();
	ASSERT_EQ(preview->status().State, LightmapDone) << preview->status().Text.toStdString();
	std::cout << file << " " << viewportDriverName(driver) << ": " << preview->status().Text.toStdString() << std::endl;
	EXPECT_GT(preview->status().Lit, 0u);
	f.settle(100);
	const QImage lit = f.frame();
	lit.save(lightmapReviewDir() + QString("/corpus_%1_lightmaps.png").arg(tag));
	EXPECT_GT(differingPixels(standIn, lit), 200);
	// a receiver lit has a lightmap with shade in it: lumels well apart in brightness
	bool shaded = false;
	for (const SLightmapReceiverState &receiver : preview->receivers())
	{
		for (const NLMISC::CBitmap *bitmap : receiver.Bitmaps)
		{
			const CRGBA *pixels = (const CRGBA *)&bitmap->getPixels()[0];
			int low = 255, high = 0;
			for (uint i = 0; i < bitmap->getWidth() * bitmap->getHeight(); ++i)
			{
				if (pixels[i].A == 0)
					continue;
				const int l = ((int)pixels[i].R + pixels[i].G + pixels[i].B) / 3;
				low = std::min(low, l);
				high = std::max(high, l);
			}
			shaded = shaded || high - low > 60;
		}
	}
	EXPECT_TRUE(shaded);
	// a layer of the file off: the picture changes at once, nothing is calculated
	const std::vector<SLightmapLayerState> layers = preview->layers();
	ASSERT_FALSE(layers.empty());
	const uint runs = preview->counters().Runs;
	const bool off = false, on = true;
	QString refused;
	size_t biggest = 0;
	for (size_t i = 0; i < layers.size(); ++i)
		biggest = layers[i].Receivers > layers[biggest].Receivers ? i : biggest;
	ASSERT_TRUE(preview->setLayer(layers[biggest].Id, &off, nullptr, refused)) << refused.toStdString();
	const QImage without = f.frame();
	without.save(lightmapReviewDir() + QString("/corpus_%1_%2_off.png").arg(tag, QString::fromStdString(layers[biggest].Id)));
	if (checkLayerSwitch)
		EXPECT_GT(differingPixels(lit, without), 50) << layers[biggest].Id;
	else
		std::cout << "the layer " << layers[biggest].Id << " switched off changes " << differingPixels(lit, without) << " pixels (not checked)" << std::endl;
	ASSERT_TRUE(preview->setLayer(layers[biggest].Id, &on, nullptr, refused));
	EXPECT_EQ(preview->counters().Runs, runs);
	const QImage again = f.frame();
	again.save(lightmapReviewDir() + QString("/corpus_%1_%2_on_again.png").arg(tag, QString::fromStdString(layers[biggest].Id)));
	EXPECT_EQ(differingPixels(lit, again, 0), 0) << layers[biggest].Id;
	// off again: exactly the stand-ins
	f.window()->lighting()->setLightmaps(false);
	f.settle(100);
	const QImage back = f.frame();
	back.save(lightmapReviewDir() + QString("/corpus_%1_standin_again.png").arg(tag));
	EXPECT_EQ(differingPixels(standIn, back, 0), 0);
}

} // namespace

TEST(CUTMtledLightmaps, corpusInteriorOpenGl)
{
	checkCorpus(s_Interior, ViewportOpenGl);
}

TEST(CUTMtledLightmaps, corpusAtelierOpenGl)
{
	checkCorpus(s_Atelier, ViewportOpenGl);
}

TEST(CUTMtledLightmaps, corpusMultiGroupOpenGl)
{
	checkCorpus(s_MultiGroup, ViewportOpenGl);
}

TEST(CUTMtledLightmaps, corpusStainedGlassOpenGl)
{
	checkCorpus(s_StainedGlass, ViewportOpenGl);
}

TEST(CUTMtledLightmaps, corpusAtelierOpenGl3)
{
	checkCorpus(s_Atelier, ViewportOpenGl3);
}

TEST(CUTMtledLightmaps, corpusInteriorOpenGl3)
{
	checkCorpus(s_Interior, ViewportOpenGl3);
}

TEST(CUTMtledLightmaps, corpusAtelierDirect3d)
{
	checkCorpus(s_Atelier, ViewportDirect3d, false);
}

/// Disabled: with the Direct3D driver the atelier's materials of one lightmap never follow the factor of its
/// light group, and those of three lightmaps not at the first change after the lit frame (layer group.1 switched
/// off first changes no pixel; OpenGL changes 26912). describeAtelierLayerSwitchDirect3d prints the sequence and
/// the colours; a defect of the driver's LightMap setup (CDriverD3D::setupMaterial).
TEST(CUTMtledLightmaps, DISABLED_corpusAtelierLayerSwitchDirect3d)
{
	checkCorpus(s_Atelier, ViewportDirect3d, true);
}

namespace {

/// The layers of the shown model and the lightmaps of the LightMap materials the view draws, with their factors
void printLightmapState(CEditorFixture &f, CLightmapPreview *preview, const char *when)
{
	std::cout << "== " << when << ": scene mode " << (int)preview->sceneMode() << std::endl;
	for (const SLightmapLayerState &l : preview->layers())
		std::cout << "  layer " << l.Id << " group " << l.Group << " view group " << l.ViewGroup << " receivers " << l.Receivers << " enabled " << l.Enabled
		          << " factor " << (int)l.Factor.R << "," << (int)l.Factor.G << "," << (int)l.Factor.B << std::endl;
	CViewportCore &core = f.window()->viewport()->core();
	for (uint32 id : core.instanceIds())
	{
		NL3D::CMeshBaseInstance *instance = dynamic_cast<NL3D::CMeshBaseInstance *>(core.instance(id).getObjectPtr());
		if (!instance)
			continue;
		for (uint m = 0; m < instance->Materials.size(); ++m)
		{
			const NL3D::CMaterial &material = instance->Materials[m];
			if (material.getShader() != NL3D::CMaterial::LightMap)
				continue;
			std::cout << "  instance " << id << " material " << m << " (texture 0 " << (material.getTexture(0) ? "set" : "none") << ", mulx2 " << material._LightMapsMulx2
			          << "):";
			for (size_t s = 0; s < material._LightMaps.size(); ++s)
			{
				const NL3D::CMaterial::CLightMap &lightmap = material._LightMaps[s];
				std::cout << " [" << s << " factor " << (int)lightmap.Factor.R << "," << (int)lightmap.Factor.G << "," << (int)lightmap.Factor.B << " lmc "
				          << (int)lightmap.LMCAmbient.R << "/" << (int)lightmap.LMCDiffuse.R << "]";
			}
			std::cout << std::endl;
		}
	}
}

/// The atelier lit, then each layer of order switched off (a frame) and on again (a frame), with a driver: the
/// frames, the lit one first; the state of the layers and materials printed at each step
void atelierLayerFrames(TViewportDriver driver, const std::vector<std::string> &order, std::vector<QImage> &frames)
{
	CEditorFixture f(driver);
	QString error;
	ASSERT_TRUE(openCorpus(f, s_Atelier, error)) << error.toStdString();
	CLightmapPreview *preview = previewOf(f);
	f.window()->viewport()->frameAll();
	f.settle();
	f.window()->lighting()->setLightmaps(true);
	ASSERT_TRUE(waitForLightmaps(f)) << preview->status().Text.toStdString();
	f.settle(100);
	frames.push_back(f.frame());
	printLightmapState(f, preview, (std::string(viewportDriverName(driver)) + " lit").c_str());
	QString refused;
	const bool off = false, on = true;
	for (const std::string &layer : order)
	{
		ASSERT_TRUE(preview->setLayer(layer, &off, nullptr, refused)) << refused.toStdString();
		frames.push_back(f.frame());
		printLightmapState(f, preview, (std::string(viewportDriverName(driver)) + " " + layer + " off").c_str());
		ASSERT_TRUE(preview->setLayer(layer, &on, nullptr, refused));
		frames.push_back(f.frame());
	}
}

std::string colourText(const QImage &image, const QPoint &at)
{
	const QColor c = image.pixelColor(at);
	return NLMISC::toString("%d,%d,%d", c.red(), c.green(), c.blue());
}

} // namespace

/// The layer switches of the atelier with Direct3D against OpenGL: per step the pixels that changed from the lit
/// frame, and the colours at the pixels OpenGL changes most. Disabled: it describes what the Direct3D driver draws
/// for its defect (see corpusAtelierLayerSwitchDirect3d), it checks nothing.
TEST(CUTMtledLightmaps, DISABLED_describeAtelierLayerSwitchDirect3d)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	// the order of checkCorpus first (its biggest layer), then the others
	const std::vector<std::string> order = { "group.1", "group.0", "group.2", "group.1" };
	std::vector<QImage> gl, d3d;
	atelierLayerFrames(ViewportOpenGl, order, gl);
	atelierLayerFrames(ViewportDirect3d, order, d3d);
	ASSERT_EQ(gl.size(), d3d.size());
	for (size_t step = 0; step < order.size(); ++step)
	{
		const QImage &glOff = gl[1 + step * 2], &d3dOff = d3d[1 + step * 2];
		const QImage &glOn = gl[2 + step * 2], &d3dOn = d3d[2 + step * 2];
		std::cout << "step " << step + 1 << " " << order[step] << " off: changed pixels OpenGL " << differingPixels(gl[0], glOff) << ", Direct3D "
		          << differingPixels(d3d[0], d3dOff) << "; on again, differing from lit: OpenGL " << differingPixels(gl[0], glOn, 0) << ", Direct3D "
		          << differingPixels(d3d[0], d3dOn, 0) << std::endl;
		// the pixels OpenGL changes most
		std::vector<std::pair<int, QPoint>> changes;
		for (int y = 0; y < glOff.height(); y += 3)
		{
			for (int x = 0; x < glOff.width(); x += 3)
			{
				const QColor a = gl[0].pixelColor(x, y), b = glOff.pixelColor(x, y);
				changes.push_back(std::make_pair(std::abs(a.red() - b.red()) + std::abs(a.green() - b.green()) + std::abs(a.blue() - b.blue()), QPoint(x, y)));
			}
		}
		std::sort(changes.begin(), changes.end(), [](const std::pair<int, QPoint> &a, const std::pair<int, QPoint> &b) { return a.first > b.first; });
		for (size_t i = 0; i < 4 && i < changes.size(); ++i)
		{
			const QPoint at = changes[i].second;
			std::cout << "  pixel " << at.x() << "," << at.y() << ": lit OpenGL " << colourText(gl[0], at) << " Direct3D " << colourText(d3d[0], at) << "; off OpenGL "
			          << colourText(glOff, at) << " Direct3D " << colourText(d3dOff, at) << "; on again OpenGL " << colourText(glOn, at) << " Direct3D " << colourText(d3dOn, at)
			          << std::endl;
		}
	}
}

TEST(CUTMtledLightmaps, corpusStainedGlassDirect3d)
{
	checkCorpus(s_StainedGlass, ViewportDirect3d);
}

TEST(CUTMtledLightmaps, sameLightmapsAsTheStandaloneLightmapper)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	// through the scene file (from version 1 it keeps the stained glass flag of the materials), and the
	// stained glass in memory too
	const char *throughFile[] = { s_Interior, s_Atelier, s_MultiGroup, s_StainedGlass };
	for (const char *file : throughFile)
	{
		SCOPED_TRACE(file);
		CEditorFixture f;
		QString error;
		ASSERT_TRUE(openCorpus(f, file, error)) << error.toStdString();
		f.window()->lighting()->setLightmaps(true);
		ASSERT_TRUE(waitForLightmaps(f));
		ASSERT_EQ(previewOf(f)->status().State, LightmapDone) << previewOf(f)->status().Text.toStdString();
		compareWithTool(f, true);
		if (file == s_StainedGlass)
			compareWithTool(f, false);
	}
}

/// The settings of the lightmaps. As the project builds them, the default: the lightmapper takes the options the process.py of the
/// project that exports the folder of the file gives the shape process, here an oversampling of 2 and the soft shadows of the
/// directional lights (lighting limit 1), and the lightmaps are those of the standalone lightmapper with them. Fast: those of the
/// lightmapper's defaults. The two differ; a change of the setting calculates every receiver again and shows none of the lightmaps of
/// the other meanwhile. A project that exports the file without lighting gives it no lightmaps: none is calculated, and the status says
/// so with the remedy.
TEST(CUTMtledLightmaps, theProjectSettingsOrTheFastOnes)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(openCorpus(f, s_Atelier, error)) << error.toStdString();
	// the project of the folder of the file, and its options of the shape process
	const QString workspaceProject = "integration/lightmaps";
	f.Project.writeWorkspaceProject(workspaceProject, "ShapeSourceDirectories = [ ]\nShapeSourceDirectories += [ \"stuff/generique/decors/constructions\" ]\n");
	const QString options = "ProcessToComplete = [ \"shape\" ]\nShapeExportOptShadow = \"true\"\nShapeExportOptLightingLimit = 1\n"
	                        "ShapeExportOptLumelSize = \"0.25\"\nShapeExportOptOversampling = 2\n";
	f.Project.writeWorkspaceProcess(workspaceProject, "ShapeExportOptExportLighting = \"true\"\n" + options);
	CLightmapPreview *preview = previewOf(f);
	EXPECT_EQ(f.window()->lighting()->lighting().LightmapSettings, LightmapSettingsProject) << "the project's settings are not the default";
	f.window()->lighting()->setLightmaps(true);
	ASSERT_TRUE(waitForLightmaps(f)) << preview->status().Text.toStdString();
	ASSERT_EQ(preview->status().State, LightmapDone) << preview->status().Text.toStdString();
	const SLightmapSettingsUse project = preview->status().Settings;
	EXPECT_TRUE(project.FromProject) << preview->status().Text.toStdString();
	EXPECT_EQ(project.Project.toStdString(), workspaceProject.toStdString());
	EXPECT_TRUE(project.Problems.isEmpty()) << project.Problems.join("\n").toStdString();
	EXPECT_TRUE(project.Options.bShadow);
	EXPECT_EQ(project.Options.rLumelSize, 0.25f);
	EXPECT_EQ(project.Options.nOverSampling, 2);
	EXPECT_EQ(project.Options.nExportLighting, 1);
	EXPECT_TRUE(preview->status().Text.startsWith("Lightmaps (as the project builds them): ")) << preview->status().Text.toStdString();
	EXPECT_TRUE(preview->status().Text.contains("with the settings of integration/lightmaps: shadows, lumels of 0.25 m, oversampling 2, lighting limit 1."))
	    << preview->status().Text.toStdString();
	// the lightmapper got the project's options: the lightmaps are those of the standalone lightmapper with them
	CMeshLightmapper::COptions projectOptions = toolDefaults();
	projectOptions.nOverSampling = 2;
	projectOptions.nExportLighting = 1;
	compareWithTool(f, true, projectOptions);
	const std::vector<std::vector<NLMISC::CBitmap>> projectMaps = heldLightmaps(*preview);
	ASSERT_FALSE(projectMaps.empty());

	// fast: the receivers are calculated again, and the lightmaps of the project's options go at once
	const uint runs = preview->counters().Runs;
	f.window()->lighting()->setLightmapSettings(LightmapSettingsFast);
	ASSERT_TRUE(waitUntil([preview]() { return preview->status().State != LightmapDone; }, 5000)) << preview->status().Text.toStdString();
	for (const SLightmapReceiverState &receiver : preview->receivers())
		EXPECT_FALSE(receiver.Shown) << receiver.Node.toStdString() << ": a lightmap of the other settings is shown";
	ASSERT_TRUE(waitForLightmaps(f)) << preview->status().Text.toStdString();
	ASSERT_EQ(preview->status().State, LightmapDone) << preview->status().Text.toStdString();
	EXPECT_GT(preview->counters().Runs, runs);
	const SLightmapSettingsUse fast = preview->status().Settings;
	EXPECT_EQ(fast.Asked, LightmapSettingsFast);
	EXPECT_FALSE(fast.FromProject);
	EXPECT_TRUE(fast.Problems.isEmpty());
	EXPECT_EQ(fast.Options.nOverSampling, 1);
	EXPECT_EQ(fast.Options.nExportLighting, 0);
	EXPECT_TRUE(preview->status().Text.startsWith("Lightmaps (fast): ")) << preview->status().Text.toStdString();
	EXPECT_TRUE(preview->status().Text.contains("with the lightmapper's defaults: shadows, lumels of 0.25 m, no oversampling, lighting limit 0."))
	    << preview->status().Text.toStdString();
	compareWithTool(f, true);
	const std::vector<std::vector<NLMISC::CBitmap>> fastMaps = heldLightmaps(*preview);
	ASSERT_EQ(fastMaps.size(), projectMaps.size());
	uint differing = 0;
	for (size_t r = 0; r < fastMaps.size(); ++r)
		differing += sameLightmaps(fastMaps[r], projectMaps[r]) ? 0 : 1;
	EXPECT_GT(differing, 0u) << "the project's settings and the fast ones give the same lightmaps";
	std::cout << differing << " of " << fastMaps.size() << " receivers have other lightmaps with the fast settings" << std::endl;

	// the project's again, whose process.py now exports the file without lighting: no lightmaps, said
	f.Project.writeWorkspaceProcess(workspaceProject, "ShapeExportOptExportLighting = \"false\"\n" + options);
	f.window()->lighting()->setLightmapSettings(LightmapSettingsProject);
	ASSERT_TRUE(waitUntil([preview]() { return preview->status().State == LightmapUnavailable && !preview->runningWorks(); }, 60000))
	    << preview->status().Text.toStdString();
	EXPECT_TRUE(preview->status().Text.contains("The project 'integration/lightmaps' exports this file without lighting")) << preview->status().Text.toStdString();
	EXPECT_TRUE(preview->status().Text.contains("choose Fast")) << preview->status().Text.toStdString();
	for (const SLightmapReceiverState &receiver : preview->receivers())
		EXPECT_FALSE(receiver.Shown) << receiver.Node.toStdString();
	// the switch stays there for it
	EXPECT_TRUE(preview->available());
}

/// A file in no project of the build workspace: asked for the project's settings, the lightmaps are calculated with the fast ones, and
/// the status says so, why and the remedy; Fast then gives the same options, which keep the lightmaps and drop the note. The panel's
/// setting drives it, and the settings keep it.
TEST(CUTMtledLightmaps, aFileInNoProjectIsLitWithTheFastSettingsAndSaysWhy)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(openCorpus(f, s_Interior, error)) << error.toStdString();
	// a build workspace whose one project exports another folder
	f.Project.writeWorkspaceProject("integration/other", "ShapeSourceDirectories = [ \"stuff/other\" ]\n");
	f.Project.writeWorkspaceProcess("integration/other", "ShapeExportOptOversampling = 8\n");
	CLightmapPreview *preview = previewOf(f);
	f.window()->lighting()->setLightmaps(true);
	ASSERT_TRUE(waitForLightmaps(f)) << preview->status().Text.toStdString();
	ASSERT_EQ(preview->status().State, LightmapDone) << preview->status().Text.toStdString();
	const SLightmapSettingsUse settings = preview->status().Settings;
	EXPECT_EQ(settings.Asked, LightmapSettingsProject);
	EXPECT_FALSE(settings.FromProject);
	EXPECT_EQ(settings.Options.nOverSampling, 1);
	EXPECT_EQ(settings.Options.nExportLighting, 0);
	EXPECT_TRUE(settings.Options.bShadow);
	ASSERT_EQ(settings.Problems.size(), 1) << settings.Problems.join("\n").toStdString();
	EXPECT_TRUE(settings.Problems[0].contains("No project of the build workspace exports the folder 'stuff/matis/decors/constructions'"))
	    << settings.Problems[0].toStdString();
	EXPECT_TRUE(settings.Problems[0].contains("add it to the ShapeSourceDirectories")) << settings.Problems[0].toStdString();
	const QString text = preview->status().Text;
	EXPECT_TRUE(text.startsWith("Lightmaps (fast: the project's settings are not known): ")) << text.toStdString();
	EXPECT_TRUE(text.contains(settings.Problems[0])) << text.toStdString();
	EXPECT_TRUE(text.contains("Choose Fast")) << text.toStdString();
	compareWithTool(f, true);
	// the panel shows the setting, and its choice is the controller's
	f.window()->showLightingPanel();
	CLightingPanel *panel = f.window()->lightingPanel();
	panel->refresh();
	QApplication::processEvents();
	ASSERT_TRUE(panel->lightmapSettingsCombo());
	EXPECT_EQ(panel->lightmapSettingsCombo()->currentIndex(), (int)LightmapSettingsProject);
	EXPECT_EQ(panel->lightmapSettingsCombo()->currentText().toStdString(), "As the project builds them");
	// the status: a warning in a few words with the reason and the remedy behind it, over the line of the calculation
	const CNoteList *status = panel->noteList();
	ASSERT_EQ(status->lines().size(), 2) << status->fullText().toStdString();
	EXPECT_EQ(status->lineLevel(0), ProblemWarning);
	EXPECT_EQ(status->lines()[0].toStdString(), "Project settings not known");
	EXPECT_TRUE(status->lineToolTip(0).contains(settings.Problems[0])) << status->lineToolTip(0).toStdString();
	EXPECT_TRUE(status->lineToolTip(0).startsWith("The settings of Fast are used. ")) << status->lineToolTip(0).toStdString();
	EXPECT_TRUE(status->lineToolTip(0).contains("Choose Fast")) << status->lineToolTip(0).toStdString();
	EXPECT_EQ(status->lineLevel(1), ProblemInformation);
	EXPECT_EQ(status->lines()[1], preview->status().Label);
	EXPECT_TRUE(status->lineToolTip(1).contains(text)) << status->lineToolTip(1).toStdString();
	const uint runs = preview->counters().Runs;
	emit panel->lightmapSettingsCombo()->activated((int)LightmapSettingsFast);
	f.settle(400);
	EXPECT_EQ(f.window()->lighting()->lighting().LightmapSettings, LightmapSettingsFast);
	EXPECT_EQ(f.settings().lighting().LightmapSettings, LightmapSettingsFast) << "the settings do not keep the choice";
	// the same options: nothing is calculated again, the lightmaps stay, the note goes
	EXPECT_EQ(preview->counters().Runs, runs);
	EXPECT_EQ(preview->status().State, LightmapDone) << preview->status().Text.toStdString();
	EXPECT_TRUE(preview->status().Text.startsWith("Lightmaps (fast): ")) << preview->status().Text.toStdString();
	EXPECT_FALSE(preview->status().Text.contains("not known")) << preview->status().Text.toStdString();
	panel->refresh();
	QApplication::processEvents();
	EXPECT_EQ(panel->lightmapSettingsCombo()->currentIndex(), (int)LightmapSettingsFast);
	EXPECT_EQ(status->lines().size(), 1) << status->fullText().toStdString();
	f.window()->leftTabs()->setCurrentIndex(0);
}

/// The receivers whose calculation failed, in the window: the lightmap status of the Lights tab counts them in a line of its own,
/// marked as an error, with their names and reasons in its tooltip and in its details; the Scene tree marks their nodes with the
/// problem and the reason while the preview is on.
TEST(CUTMtledLightmaps, theFailedReceiversShowInTheWindow)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(openCorpus(f, s_StainedGlass, error)) << error.toStdString();
	CLightmapPreview *preview = previewOf(f);
	ASSERT_TRUE(preview->available());
	preview->setTestReceiverFailure(0, NL3D::CLightmapContext::TestFailException);
	f.window()->lighting()->setLightmaps(true);
	ASSERT_TRUE(waitForLightmaps(f)) << preview->status().Text.toStdString();
	QApplication::processEvents();
	std::vector<SLightmapReceiverState> receivers = preview->receivers();
	ASSERT_FALSE(receivers.empty());
	ASSERT_EQ(receivers[0].Status, QString("failed"));
	// the status bar: an error that waits, and no progress of something that runs
	EXPECT_TRUE(f.window()->errorText().startsWith("Lightmaps: 1 receiver failed.")) << f.window()->errorText().toStdString();
	EXPECT_TRUE(f.window()->errorText().contains("the test failure of the receiver")) << f.window()->errorText().toStdString();
	EXPECT_FALSE(f.window()->lightmapStatusLabel()->isVisible());
	// the Lighting panel
	f.window()->showLightingPanel();
	CLightingPanel *panel = f.window()->lightingPanel();
	panel->refresh();
	QApplication::processEvents();
	// (first, over the warnings and the line of the calculation)
	CNoteList *status = panel->noteList();
	ASSERT_GE(status->lines().size(), 2) << status->fullText().toStdString();
	EXPECT_EQ(status->lines().last(), preview->status().Label);
	EXPECT_EQ(status->lineLevel(0), ProblemError);
	EXPECT_EQ(status->lines()[0], QString("1 receiver failed"));
	const QString tip = status->lineToolTip(0);
	EXPECT_TRUE(tip.contains("Receivers that failed")) << tip.toStdString();
	EXPECT_TRUE(tip.contains(receivers[0].Node + ": ")) << tip.toStdString();
	EXPECT_TRUE(tip.contains("the test failure of the receiver")) << tip.toStdString();
	EXPECT_TRUE(status->hasDetails());
	EXPECT_TRUE(status->detailsBox()->isHidden());
	status->detailsButton()->click();
	QApplication::processEvents();
	EXPECT_FALSE(status->detailsBox()->isHidden());
	EXPECT_TRUE(status->detailsBox()->toPlainText().contains(receivers[0].Node + ": ")) << status->detailsBox()->toPlainText().toStdString();
	status->detailsButton()->click();
	EXPECT_TRUE(status->detailsBox()->isHidden());
	// the Scene tree
	CSceneTreeModel *tree = f.window()->scenePanel()->model();
	ASSERT_NE(receivers[0].ViewNode, 0u);
	ASSERT_TRUE(tree->viewProblems().count(receivers[0].ViewNode));
	const QModelIndex row = tree->indexOfNode(receivers[0].ViewNode);
	ASSERT_TRUE(row.isValid());
	EXPECT_TRUE(tree->data(row, Qt::ToolTipRole).toString().contains("the test failure of the receiver")) << tree->data(row, Qt::ToolTipRole).toString().toStdString();
	const NLMTLDOC::SSceneNode *node = f.controller()->activeScene()->node(receivers[0].ViewNode);
	ASSERT_TRUE(node);
	EXPECT_EQ(qvariant_cast<QIcon>(tree->data(row, Qt::DecorationRole)).cacheKey(), Icons::sceneKindProblem((int)node->Kind).cacheKey());
	// the preview off: no failure is shown
	f.window()->lighting()->setLightmaps(false);
	ASSERT_TRUE(waitUntil([preview]() { return preview->runningWorks() == 0; }, 60000));
	QApplication::processEvents();
	EXPECT_TRUE(tree->viewProblems().empty());
	panel->refresh();
	EXPECT_TRUE(status->isHidden()) << status->fullText().toStdString();
	preview->setTestReceiverFailure(0, NL3D::CLightmapContext::TestFailNone);
}

TEST(CUTMtledLightmaps, closingDuringACalculation)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	CGate gate;
	{
		// the window goes while the scene of a .max file is collected
		std::unique_ptr<CEditorFixture> f(new CEditorFixture());
		QString error;
		ASSERT_TRUE(openCorpus(*f, s_StainedGlass, error)) << error.toStdString();
		gate.close();
		previewOf(*f)->setSourceFactory([&gate](IEditorDocument *document) {
			SLightmapSource real = createLightmapSceneSource(document);
			if (!real.Source)
				return real;
			std::shared_ptr<CTestSource> test = std::make_shared<CTestSource>();
			test->Inner = real.Source;
			test->Gate = &gate;
			real.Source = test;
			return real;
		});
		f->window()->lighting()->setLightmaps(true);
		ASSERT_TRUE(waitUntil([&gate]() { return gate.Waiting.load() > 0; }, 60000));
		QElapsedTimer timer;
		timer.start();
		f.reset();
		// the run stopped at the gate on its cancel: the window did not wait for a collection
		EXPECT_LT(timer.elapsed(), 10000);
	}
	gate.release();
	{
		// the model closes, then the window, while the receivers are calculated
		std::unique_ptr<CEditorFixture> f(new CEditorFixture());
		QString error;
		ASSERT_TRUE(openCorpus(*f, s_StainedGlass, error)) << error.toStdString();
		CLightmapPreview *preview = previewOf(*f);
		preview->setThreadCount(1);
		f->window()->lighting()->setLightmaps(true);
		ASSERT_TRUE(waitUntil([preview]() { return preview->status().State == LightmapCalculating && preview->counters().Results > 0; }, 120000));
		const QString path = f->document()->path();
		f->controller()->session()->close(path);
		QApplication::processEvents();
		ASSERT_TRUE(waitUntil([preview]() { return preview->runningWorks() == 0; }, 60000));
		EXPECT_EQ(preview->status().State, LightmapNoModel);
		f.reset();
	}
}

namespace {

/// Opens a gate after a while unless told to stop first: a window that would wait for what the gate holds
/// fails the test instead of waiting for ever.
class CGateOpener
{
public:
	CGateOpener(CGate &gate, int msecs)
	    : m_Thread([this, &gate, msecs]() {
		    for (int waited = 0; waited < msecs && !m_Stop.load(); waited += 20)
			    std::this_thread::sleep_for(std::chrono::milliseconds(20));
		    gate.release();
	    })
	{
	}
	~CGateOpener()
	{
		m_Stop = true;
		m_Thread.join();
	}

private:
	std::atomic<bool> m_Stop { false };
	std::thread m_Thread;
};

} // namespace

/// The window goes while a load waits for the shared shape build a lightmap collection holds: the calculations are
/// cancelled first, the collection lets go of the build, the load ends and the window goes, without waiting for the
/// collection to run its course.
TEST(CUTMtledLightmaps, exitWhileALoadWaitsForACollection)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	CGate gate;
	gate.close();
	// a window that would wait for what the gate holds waits a minute, and fails below
	CGateOpener opener(gate, 60000);
	std::unique_ptr<CEditorFixture> f(new CEditorFixture());
	QString error;
	ASSERT_TRUE(openCorpus(*f, s_StainedGlass, error)) << error.toStdString();
	previewOf(*f)->setSourceFactory([&gate](IEditorDocument *document) {
		SLightmapSource real = createLightmapSceneSource(document);
		if (!real.Source)
			return real;
		std::shared_ptr<CTestSource> test = std::make_shared<CTestSource>();
		test->Inner = real.Source;
		test->GateUnderLock = &gate;
		real.Source = test;
		return real;
	});
	f->window()->lighting()->setLightmaps(true);
	ASSERT_TRUE(waitUntil([&gate]() { return gate.Waiting.load() > 0; }, 60000));
	// a load again of the scene: past its child process, its thread waits for the shared build the collection holds
	NLMTLDOC::CDocument *document = f->document();
	ASSERT_EQ(f->controller()->revertActive(CSessionController::UnsavedDiscard, error), CSessionController::RevertLoading) << error.toStdString();
	ASSERT_TRUE(waitUntil([document]() { return document->loadState() != NLMTLDOC::LoadProbing; }, 60000));
	ASSERT_EQ(document->loadState(), NLMTLDOC::LoadLoading);
	EXPECT_GT(gate.Waiting.load(), 0);
	QElapsedTimer timer;
	timer.start();
	f.reset();
	EXPECT_LT(timer.elapsed(), 30000) << "the window waited for the collection before the load";
}

/// A model with animated receivers of lightmaps (the rotors of a tavern): its animation plays while the
/// scene is collected and while the results land. The window never waits for the shared shape build the
/// collection holds (the animations come from the load), and a lightmapped shape that replaces a stand-in
/// gets the node's animation bound again, not taken again.
TEST(CUTMtledLightmaps, animationPlaysWhileTheLightmapsCome)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const char *file = "stuff/fyros/decors/constructions/fy_cn_taverne_clusterized.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(openCorpus(f, file, error)) << error.toStdString();
	CSceneBinding *binding = f.controller()->scene();
	ASSERT_TRUE(binding->hasAnimation());
	CLightmapPreview *preview = previewOf(f);
	ASSERT_TRUE(preview->available());
	f.window()->viewport()->frameAll();
	CGate gate;
	gate.close();
	preview->setSourceFactory([&gate](IEditorDocument *document) {
		SLightmapSource real = createLightmapSceneSource(document);
		if (!real.Source)
			return real;
		std::shared_ptr<CTestSource> test = std::make_shared<CTestSource>();
		test->Inner = real.Source;
		test->GateUnderLock = &gate;
		real.Source = test;
		return real;
	});
	CGateOpener opener(gate, 30000);
	f.window()->lighting()->setLightmaps(true);
	ASSERT_TRUE(waitUntil([&gate]() { return gate.Waiting.load() > 0; }, 30000));

	// the collection holds the shared shape build: playing starts at once, and the frames move on
	QElapsedTimer clock;
	clock.start();
	binding->setAnimationPlaying(true);
	const qint64 started = clock.elapsed();
	EXPECT_LT(started, 2000) << "playing waited for the shared shape build";
	ASSERT_TRUE(binding->isAnimationPlaying());
	const int builds = binding->animationBuilds();
	EXPECT_GT(builds, 0);
	f.frame();
	const double before = binding->animationTime();
	f.settle(200);
	f.frame();
	EXPECT_GT(binding->animationTime(), before);
	EXPECT_GT(gate.Waiting.load(), 0);
	EXPECT_EQ(preview->status().State, LightmapCollecting);

	// the results land while the frames are drawn
	const int binds = binding->animationBinds();
	gate.release();
	qint64 longest = 0;
	int frames = 0;
	bool forward = true;
	double last = binding->animationTime();
	QElapsedTimer total;
	total.start();
	while (total.elapsed() < 120000)
	{
		QElapsedTimer turn;
		turn.start();
		QApplication::processEvents(QEventLoop::AllEvents, 20);
		f.frame();
		longest = std::max(longest, turn.elapsed());
		++frames;
		forward = forward && binding->animationTime() >= last;
		last = binding->animationTime();
		if (!preview->runningWorks() && preview->status().State == LightmapDone)
			break;
	}
	ASSERT_EQ(preview->status().State, LightmapDone) << preview->status().Text.toStdString();
	uint animatedLit = 0;
	for (const SPreviewNode &node : f.active()->previewNodes())
		animatedLit += node.HasAnimation && binding->isLightmapped(node.Id) ? 1 : 0;
	const auto lightmapped = [binding]() {
		int count = 0;
		for (const std::pair<quint32, QString> &node : binding->shownNodes())
			count += binding->isLightmapped(node.first) ? 1 : 0;
		return count;
	};
	std::cout << "animation: played after " << started << " ms with the shared build held; " << frames << " frames while the results landed, the longest turn "
	          << longest << " ms; " << animatedLit << " animated node(s) lightmapped, " << builds << " animation(s) taken, "
	          << binding->animationBinds() - binds << " bound again" << std::endl;
	EXPECT_GT(lightmapped(), 0);
	EXPECT_GT(animatedLit, 0u);
	EXPECT_TRUE(forward);
	EXPECT_EQ(binding->animationBuilds(), builds) << "the animations were taken again";
	EXPECT_GE(binding->animationBinds() - binds, (int)animatedLit);
	EXPECT_LT(longest, 1000) << "a turn of the event loop took long while the results landed";
	// and back: the stand-ins with their animations bound again, still not taken again
	f.window()->lighting()->setLightmaps(false);
	f.settle(100);
	EXPECT_EQ(lightmapped(), 0);
	EXPECT_EQ(binding->animationBuilds(), builds);
	binding->setAnimationPlaying(false);
	// a save reads the file again, its animations with it: they are taken again
	emit f.active()->animationsChanged();
	EXPECT_EQ(binding->animationBuilds(), 2 * builds);
}

TEST(CUTMtledLightmaps, samplesAndMemory)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(openCorpus(f, s_Atelier, error)) << error.toStdString();
	CLightmapPreview *preview = previewOf(f);
	// the samples of the Materials panel: the LightMap materials' stand-ins, whatever the switch
	CSampleCache *samples = f.controller()->samples();
	std::vector<TMaterialId> ids;
	for (TMaterialId id : f.active()->materials()->topLevel())
		ids.push_back(id);
	ASSERT_FALSE(ids.empty());
	std::vector<QImage> before;
	for (TMaterialId id : ids)
	{
		SMaterialEntry entry;
		f.active()->materials()->entry(id, entry);
		samples->sample(id, entry.Revision, 64);
	}
	samples->flush();
	for (TMaterialId id : ids)
	{
		SMaterialEntry entry;
		f.active()->materials()->entry(id, entry);
		before.push_back(samples->sample(id, entry.Revision, 64));
	}
	f.window()->lighting()->setLightmaps(true);
	ASSERT_TRUE(waitForLightmaps(f));
	samples->clear();
	for (TMaterialId id : ids)
	{
		SMaterialEntry entry;
		f.active()->materials()->entry(id, entry);
		samples->sample(id, entry.Revision, 64);
	}
	samples->flush();
	for (size_t i = 0; i < ids.size(); ++i)
	{
		SMaterialEntry entry;
		f.active()->materials()->entry(ids[i], entry);
		EXPECT_EQ(samples->sample(ids[i], entry.Revision, 64), before[i]) << "material " << ids[i];
	}

	// twenty times on and off: the driver's textures and the process do not grow
	NL3D::UDriver *driver = f.window()->viewport()->core().driver();
	auto textures = [driver]() {
		std::vector<std::string> used;
		driver->profileTextureUsage(used);
		return used.size();
	};
	auto privateBytes = []() -> uint64 {
#ifdef NL_OS_WINDOWS
		PROCESS_MEMORY_COUNTERS_EX counters;
		if (GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&counters, sizeof(counters)))
			return counters.PrivateUsage;
#endif
		return 0;
	};
	size_t firstTextures = 0;
	uint64 firstBytes = 0;
	for (int cycle = 0; cycle < 20; ++cycle)
	{
		f.window()->lighting()->setLightmaps(false);
		f.settle(20);
		f.frame();
		f.window()->lighting()->setLightmaps(true);
		ASSERT_TRUE(waitForLightmaps(f));
		ASSERT_EQ(preview->status().State, LightmapDone);
		f.settle(20);
		f.frame();
		if (cycle == 1)
		{
			firstTextures = textures();
			firstBytes = privateBytes();
		}
	}
	const size_t lastTextures = textures();
	const uint64 lastBytes = privateBytes();
	std::cout << "textures " << firstTextures << " -> " << lastTextures << ", private bytes " << firstBytes << " -> " << lastBytes << std::endl;
	EXPECT_EQ(lastTextures, firstTextures);
	// a few megabytes of the allocators' own slack, not a scene or its lightmaps per cycle
	EXPECT_LT(lastBytes, firstBytes + 24ull * 1024 * 1024);
}

TEST(CUTMtledLightmaps, aGenericModelHasNone)
{
	CEditorFixture f;
	f.Project.writeObjModel("props/crate.obj");
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	ASSERT_TRUE(f.open("props/crate.obj", error)) << error.toStdString();
	f.settle();
	CLightmapPreview *preview = previewOf(f);
	QString reason;
	EXPECT_FALSE(preview->available(&reason));
	EXPECT_TRUE(reason.contains("carries no lightmap scene")) << reason.toStdString();
	// nor landscape zones: the switch has nothing to light, and says what each of the two misses
	QString both;
	EXPECT_FALSE(f.window()->lighting()->lightmapsAvailable(&both));
	EXPECT_TRUE(both.startsWith("Lightmaps has nothing to light in this scene. Shapes: A model file carries no lightmap scene")) << both.toStdString();
	EXPECT_TRUE(both.endsWith(" Landscape: The scene has no landscape zones.")) << both.toStdString();
	f.window()->showLightingPanel();
	QApplication::processEvents();
	CLightingPanel *panel = f.window()->lightingPanel();
	EXPECT_FALSE(panel->lightmapsCheck()->isEnabled());
	EXPECT_TRUE(panel->lightmapsCheck()->toolTip().contains("carries no lightmap scene"));
	EXPECT_TRUE(panel->lightmapsCheck()->toolTip().contains("Landscape: The scene has no landscape zones.")) << panel->lightmapsCheck()->toolTip().toStdString();
	EXPECT_FALSE(f.window()->lightmapsAction()->isEnabled());
	EXPECT_EQ(f.window()->lightmapsAction()->toolTip(), both);
	f.window()->lighting()->setLightmaps(true);
	QApplication::processEvents();
	QApplication::processEvents();
	EXPECT_EQ(preview->status().State, LightmapUnavailable);
	EXPECT_TRUE(preview->status().Text.contains("carries no lightmap scene"));
	f.window()->leftTabs()->setCurrentIndex(0);
}

/// A glTF of the .max converter gives the lightmap scene it stores: the same receivers as the .max file,
/// found by the names of its nodes.
TEST(CUTMtledLightmaps, aConverterGltfGivesItsScene)
{
	const QString samples = qEnvironmentVariable("NEL_GLTF_SAMPLE_DIR");
	const QString folder = samples + "/stuff/matis/decors/constructions/ma_mairie_annexe.max";
	if (samples.isEmpty() || !QFileInfo(folder + "/ma_mairie_annexe.gltf").exists())
		GTEST_SKIP() << "NEL_GLTF_SAMPLE_DIR with the glTF of ma_mairie_annexe.max is needed";
	CEditorFixture f;
	QDir().mkpath(f.Project.file("converted"));
	ASSERT_TRUE(QFile::copy(folder + "/ma_mairie_annexe.gltf", f.Project.file("converted/ma_mairie_annexe.gltf")));
	ASSERT_TRUE(QFile::copy(folder + "/ma_mairie_annexe.bin", f.Project.file("converted/ma_mairie_annexe.bin")));
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open("converted/ma_mairie_annexe.gltf", error)) << error.toStdString();
	f.settle();
	CLightmapPreview *preview = previewOf(f);
	QString reason;
	ASSERT_TRUE(preview->available(&reason)) << reason.toStdString();
	const QImage standIn = f.frame();
	f.window()->lighting()->setLightmaps(true);
	ASSERT_TRUE(waitForLightmaps(f)) << preview->status().Text.toStdString();
	std::cout << "converter glTF: " << preview->status().Text.toStdString() << std::endl;
	EXPECT_EQ(preview->status().State, LightmapDone) << preview->status().Text.toStdString();
	uint shown = 0;
	for (const SLightmapReceiverState &receiver : preview->receivers())
	{
		shown += receiver.Shown ? 1 : 0;
		if (!receiver.Reason.isEmpty())
			std::cout << "  " << receiver.Node.toStdString() << ": " << receiver.Reason.toStdString() << std::endl;
	}
	EXPECT_EQ(shown, (uint)preview->receivers().size());
	f.settle(100);
	const QImage lit = f.frame();
	lit.save(lightmapReviewDir() + "/converter_gltf_ma_mairie_annexe_lightmaps.png");
	standIn.save(lightmapReviewDir() + "/converter_gltf_ma_mairie_annexe_standin.png");
	// the receivers are inside the building, which the view shows from outside: the picture changes little
	EXPECT_GT(differingPixels(standIn, lit), 0);
	// each lightmapped shape is where its stand-in is: the same box in the space of the node
	CSceneBinding *binding = f.controller()->scene();
	CViewportCore &core = f.window()->viewport()->core();
	uint compared = 0;
	for (const SPreviewNode &node : f.active()->previewNodes())
	{
		if (!binding->isLightmapped(node.Id))
			continue;
		NLMISC::CAABBox standInBox, lightmappedBox;
		node.Shape->getAABBox(standInBox);
		NL3D::IShape *lightmapped = core.shape(binding->instanceOfNode(node.Id));
		ASSERT_NE(lightmapped, nullptr);
		lightmapped->getAABBox(lightmappedBox);
		EXPECT_LT((standInBox.getMin() - lightmappedBox.getMin()).norm(), 0.01f) << node.Name.toStdString();
		EXPECT_LT((standInBox.getMax() - lightmappedBox.getMax()).norm(), 0.01f) << node.Name.toStdString();
		++compared;
	}
	EXPECT_EQ(compared, shown);
	f.window()->lighting()->setLightmaps(false);
	f.settle(100);
	EXPECT_EQ(differingPixels(standIn, f.frame(), 0), 0);
}

/// The review pictures: per file the stand-ins, the lightmaps, a group off, the Scene sun baked and the
/// Lighting panel.
TEST(CUTMtledLightmaps, reviewPictures)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	const char *files[] = { s_Interior, s_Atelier, s_MultiGroup };
	for (const char *file : files)
	{
		SCOPED_TRACE(file);
		CEditorFixture f;
		QString error;
		ASSERT_TRUE(openCorpus(f, file, error)) << error.toStdString();
		const QString stem = QFileInfo(file).completeBaseName();
		f.window()->viewport()->frameAll();
		f.settle(100);
		f.frame().save(lightmapReviewDir() + QString("/%1_1_standin.png").arg(stem));
		CLightmapPreview *preview = previewOf(f);
		f.window()->lighting()->setLightmaps(true);
		ASSERT_TRUE(waitForLightmaps(f));
		f.settle(100);
		f.frame().save(lightmapReviewDir() + QString("/%1_2_lightmaps.png").arg(stem));
		const std::vector<SLightmapLayerState> layers = preview->layers();
		ASSERT_FALSE(layers.empty());
		const bool off = false, on = true;
		QString refused;
		preview->setLayer(layers.back().Id, &off, nullptr, refused);
		f.frame().save(lightmapReviewDir() + QString("/%1_3_%2_off.png").arg(stem, QString::fromStdString(layers.back().Id)));
		preview->setLayer(layers.back().Id, &on, nullptr, refused);
		SLight sun = *f.window()->lighting()->lighting().find("scene.sun");
		sun.Enabled = true;
		int finished = 0;
		const QMetaObject::Connection counting = QObject::connect(preview, &CLightmapPreview::finished, preview, [&finished](const QString &) { ++finished; });
		f.window()->lighting()->updateLight(sun);
		const bool calculated = waitUntil([&finished]() { return finished > 0; }, 600000);
		QObject::disconnect(counting);
		ASSERT_TRUE(calculated) << preview->status().Text.toStdString();
		ASSERT_TRUE(waitForLightmaps(f));
		f.settle(100);
		f.frame().save(lightmapReviewDir() + QString("/%1_4_scene_sun.png").arg(stem));
		f.window()->showLightingPanel();
		f.settle(400);
		CLightingPanel *panel = f.window()->lightingPanel();
		panel->refresh();
		QApplication::processEvents();
		panel->rolloutStack()->widget()->grab().save(lightmapReviewDir() + QString("/%1_5_panel.png").arg(stem));
		f.window()->leftTabs()->setCurrentIndex(0);
	}
}

/// The time to the first receiver and to the end on the largest scenes with lightmaps (only with
/// NL_MTLED_LIGHTMAP_TIMING set: a run of minutes).
TEST(CUTMtledLightmaps, timingOfLargeScenes)
{
	if (corpusGraphics().isEmpty() || qEnvironmentVariableIsEmpty("NL_MTLED_LIGHTMAP_TIMING"))
		GTEST_SKIP() << "NEL_GRAPHICS_DIR and NL_MTLED_LIGHTMAP_TIMING are needed";
	const char *files[] = { "stuff/fyros/city/newpositionville/fy_city.max", "landscape/ligo/desert/max/zonematerial-converted-1_mz_city.max",
		"stuff/fyros/decors/constructions/fy_cn_forge_clusterized.max", s_StainedGlass, s_Interior };
	for (const char *file : files)
	{
		CEditorFixture f;
		QString error;
		if (!openCorpus(f, file, error))
		{
			std::cout << "TIMING " << file << ": not opened: " << error.toStdString() << std::endl;
			continue;
		}
		CLightmapPreview *preview = previewOf(f);
		QElapsedTimer clock;
		clock.start();
		f.window()->lighting()->setLightmaps(true);
		double collected = -1.0;
		waitUntil(
		    [preview, &clock, &collected]() {
			    if (collected < 0.0 && preview->status().State >= LightmapPreparing && preview->status().State != LightmapWaiting)
				    collected = clock.elapsed() / 1000.0;
			    const TLightmapState state = preview->status().State;
			    return !preview->runningWorks() && (state == LightmapDone || state == LightmapFailed);
		    },
		    3600000);
		const SLightmapStatus &s = preview->status();
		std::cout << "TIMING " << file << ": " << s.Total << " receivers, threads " << preview->threadCount() << ", collected after " << collected
		          << " s, first receiver shown after " << s.FirstSeconds << " s, done after " << s.DoneSeconds << " s (" << s.Text.toStdString() << ")"
		          << std::endl;
	}
}

/// The time of the two settings of the lightmaps on files of projects with soft shadows or oversampling, opened where they are in the
/// project of the graphics checkout (its build workspace gives their settings; only with NL_MTLED_LIGHTMAP_TIMING set: a run of
/// minutes): fast from the switch on (the scene read and prepared), then as the project builds them and fast again (the receivers
/// calculated again, the scene as it was).
TEST(CUTMtledLightmaps, timingOfTheTwoSettings)
{
	if (corpusGraphics().isEmpty() || qEnvironmentVariableIsEmpty("NL_MTLED_LIGHTMAP_TIMING"))
		GTEST_SKIP() << "NEL_GRAPHICS_DIR and NL_MTLED_LIGHTMAP_TIMING are needed";
	const char *files[] = { s_StainedGlass, s_MultiGroup, "landscape/ligo/jungle/max/zonematerial-foret-21_village_d.max",
		"landscape/ligo/lacustre/max/zonematerial-bassin-village_nb_01.max", "landscape/ligo/desert/max/zonematerial-converted-1_mz_city.max" };
	for (const char *file : files)
	{
		CEditorFixture f;
		QString error;
		if (!f.start(error, false) || !f.openFile(corpusGraphics() + "/" + file, error))
		{
			std::cout << "TIMING " << file << ": not opened: " << error.toStdString() << std::endl;
			continue;
		}
		f.settle();
		CLightmapPreview *preview = previewOf(f);
		const TLightmapSettings order[] = { LightmapSettingsFast, LightmapSettingsProject, LightmapSettingsFast };
		for (size_t i = 0; i < 3; ++i)
		{
			int finished = 0;
			const QMetaObject::Connection counting = QObject::connect(preview, &CLightmapPreview::finished, preview, [&finished](const QString &) { ++finished; });
			f.window()->lighting()->setLightmapSettings(order[i]);
			if (i == 0)
				f.window()->lighting()->setLightmaps(true);
			waitUntil([preview, &finished]() { return finished > 0 && !preview->runningWorks(); }, 3600000);
			QObject::disconnect(counting);
			const SLightmapStatus &s = preview->status();
			std::cout << "TIMING " << file << " " << lightmapSettingsName(order[i]) << (i == 0 ? " from the switch on" : " again") << ": " << s.Total
			          << " receivers, threads " << preview->threadCount() << ", done after " << s.DoneSeconds << " s (" << s.Text.toStdString() << ")" << std::endl;
		}
	}
}
