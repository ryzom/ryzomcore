/**
 * \file ut_3d_mesh_lightmapper.test.cpp
 * \brief NL3D::CLightmapContext on a scene built in code (a room of quads, a pillar, a stained
 * glass pane, lights in two groups and an animated light): the same results for any receiver
 * order, thread count and order of the results, a prompt cancel that leaves the context usable,
 * a progress that never goes back, contexts one after another, the tool's files written from the
 * in-memory results, the tint of the stained glass, the layer of the animated light, receivers
 * sharing a vertex program on many threads, the lights a receiver's result depends on, and the
 * levels of a multi-LOD receiver, each lit on its own and built into the tool's shape.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 */

/*
 * Copyright (C) 2026  by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE.  If not, see
 * <http://www.gnu.org/licenses/>.
 */

#include <gtest/gtest.h>

#include <nel/misc/types_nl.h>
#include <nel/misc/app_context.h>
#include <nel/misc/bitmap.h>
#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/mem_stream.h>
#include <nel/misc/path.h>

#include <nel/3d/coarse_mesh_manager.h>
#include <nel/3d/index_buffer.h>
#include <nel/3d/lightmap_scene.h>
#include <nel/3d/material.h>
#include <nel/3d/mesh.h>
#include <nel/3d/mesh_lightmapper.h>
#include <nel/3d/mesh_multi_lod.h>
#include <nel/3d/meshvp_wind_tree.h>
#include <nel/3d/register_3d.h>
#include <nel/3d/shape.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/vertex_buffer.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <list>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#ifdef NL_OS_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "../3d/nel_gltf/export_stream_versions.h"
#include "../3d/shape_lightmapper/lightmap_writer.h"
#include "ut_pipeline_scratch.h"

using namespace NLMISC;
using namespace NL3D;
using NLUTPIPELINE::CScratchDir;

namespace {

// A crash of the code under test ends this process without the system's crash dialog
struct CNoCrashDialog
{
	CNoCrashDialog()
	{
#ifdef NL_OS_WINDOWS
		SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
		_set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
	}
};
CNoCrashDialog s_NoCrashDialog;

NLMISC::CApplicationContext s_Context;

class CRegister3d : public testing::Environment
{
public:
	void SetUp() override
	{
		NL3D::registerSerial3d();
		// the stream versions the tool writes (nel_gltf/export_stream_versions.h)
		NLGLTF::useExportStreamVersions();
	}
};
testing::Environment *const s_Register3d = testing::AddGlobalTestEnvironment(new CRegister3d);

// ---------------------------------------------------------------------------------------------
// The scene

/// A quad of two faces with its own four vertices; the lightmap UVs (channel 1) fill uvMin..uvMax
void addQuad(CMesh::CMeshBuild &mb, const CVector &p0, const CVector &p1, const CVector &p2, const CVector &p3,
    const CUV &uvMin, const CUV &uvMax, sint32 material)
{
	const uint32 base = (uint32)mb.Vertices.size();
	mb.Vertices.push_back(p0);
	mb.Vertices.push_back(p1);
	mb.Vertices.push_back(p2);
	mb.Vertices.push_back(p3);
	CVector normal = (p1 - p0) ^ (p2 - p0);
	normal.normalize();
	const CUV uv[4] = { CUV(uvMin.U, uvMin.V), CUV(uvMax.U, uvMin.V), CUV(uvMax.U, uvMax.V), CUV(uvMin.U, uvMax.V) };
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
			corner.Uvws[0] = CUVW(uv[idx[f][c]].U, uv[idx[f][c]].V, 0.f);
			corner.Uvws[1] = CUVW(uv[idx[f][c]].U, uv[idx[f][c]].V, 0.f);
			corner.Color = CRGBA::White;
			corner.Specular = CRGBA::Black;
		}
		mb.Faces.push_back(face);
	}
}

void initMeshBuild(CMesh::CMeshBuild &mb)
{
	mb.VertexFlags = CVertexBuffer::PositionFlag | CVertexBuffer::NormalFlag | CVertexBuffer::TexCoord0Flag
	    | CVertexBuffer::PrimaryColorFlag;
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

CMaterial opaqueMaterial()
{
	CMaterial m;
	m.initLighted();
	m.setShader(CMaterial::Normal);
	return m;
}

/// A quad in a receiver of its own (lightmapped), and the same quad as an occluder (the export
/// collects the root-level geometry as occluders too)
void addRoomPart(CLightmapScene &scene, const std::string &name, const CVector &p0, const CVector &p1, const CVector &p2,
    const CVector &p3)
{
	CLightmapReceiver recv;
	recv.NodeName = name;
	recv.BaseBuild.Materials.push_back(lightmapMaterial());
	recv.BaseBuild.bCastShadows = true;
	recv.BaseBuild.bRcvShadows = true;
	CLightmapReceiverGeom geom;
	geom.NodeName = name;
	initMeshBuild(geom.MeshBuild);
	addQuad(geom.MeshBuild, p0, p1, p2, p3, CUV(0.f, 0.f), CUV(1.f, 1.f), 0);
	geom.LumelSizeMul = 1.f;
	geom.FirstMaterial = 0;
	recv.Geoms.push_back(geom);
	scene.Receivers.push_back(recv);

	CLightmapSceneMesh occ;
	occ.NodeName = name;
	occ.BaseBuild = recv.BaseBuild;
	occ.MeshBuild = geom.MeshBuild;
	scene.Occluders.push_back(occ);
}

CLightmapLight pointLight(const std::string &name, const CVector &pos, uint32 group, const std::string &animated,
    float radius, CRGBA color)
{
	CLightmapLight l;
	l.Name = name;
	l.Type = CLightmapLight::LightPoint;
	l.Position = pos;
	l.rRadiusMin = 1.f;
	l.rRadiusMax = radius;
	l.Diffuse = color;
	l.Specular = color;
	l.Ambient = CRGBA(0, 0, 0);
	l.bCastShadow = true;
	l.LightGroup = group;
	l.AnimatedLight = animated;
	return l;
}

void addTable(CLightmapScene &scene);

/// The test room: a floor and two walls (one receiver each), a pillar and a pane of red stained
/// glass above the floor, a lamp in group 0, a lamp and the sun in group 1 above the glass, an
/// animated light in group 0. stainedGlass false makes the pane plain transparent; table adds the
/// multi-LOD receiver of addTable after the others.
CLightmapScene makeRoom(bool stainedGlass = true, bool table = false)
{
	CLightmapScene scene;
	scene.ProjectName = "room";
	addRoomPart(scene, "floor", CVector(0, 0, 0), CVector(4, 0, 0), CVector(4, 4, 0), CVector(0, 4, 0));
	addRoomPart(scene, "wall_x", CVector(0, 0, 0), CVector(0, 4, 0), CVector(0, 4, 3), CVector(0, 0, 3));
	addRoomPart(scene, "wall_y", CVector(0, 4, 0), CVector(4, 4, 0), CVector(4, 4, 3), CVector(0, 4, 3));

	// A pillar: a cube of 1 m
	{
		CLightmapSceneMesh occ;
		occ.NodeName = "pillar";
		occ.BaseBuild.Materials.push_back(opaqueMaterial());
		occ.BaseBuild.bCastShadows = true;
		initMeshBuild(occ.MeshBuild);
		const float x0 = 1.5f, x1 = 2.5f, y0 = 1.5f, y1 = 2.5f, z0 = 0.5f, z1 = 1.5f;
		CUV a(0, 0), b(1, 1);
		addQuad(occ.MeshBuild, CVector(x0, y0, z1), CVector(x1, y0, z1), CVector(x1, y1, z1), CVector(x0, y1, z1), a, b, 0);
		addQuad(occ.MeshBuild, CVector(x0, y0, z0), CVector(x0, y1, z0), CVector(x1, y1, z0), CVector(x1, y0, z0), a, b, 0);
		addQuad(occ.MeshBuild, CVector(x0, y0, z0), CVector(x1, y0, z0), CVector(x1, y0, z1), CVector(x0, y0, z1), a, b, 0);
		addQuad(occ.MeshBuild, CVector(x1, y0, z0), CVector(x1, y1, z0), CVector(x1, y1, z1), CVector(x1, y0, z1), a, b, 0);
		addQuad(occ.MeshBuild, CVector(x1, y1, z0), CVector(x0, y1, z0), CVector(x0, y1, z1), CVector(x1, y1, z1), a, b, 0);
		addQuad(occ.MeshBuild, CVector(x0, y1, z0), CVector(x0, y0, z0), CVector(x0, y0, z1), CVector(x0, y1, z1), a, b, 0);
		scene.Occluders.push_back(occ);
	}

	// A pane of glass, blending, its texture red and half transparent
	{
		CLightmapSceneMesh occ;
		occ.NodeName = "glass";
		CMaterial m;
		m.initLighted();
		m.setShader(CMaterial::Normal);
		m.setBlend(true);
		// The light through the pane takes the texel colour times the diffuse, with the texel alpha times the opacity
		m.setDiffuse(CRGBA(255, 255, 255, 255));
		m.setStainedGlassWindow(stainedGlass);
		m.setTexture(0, new CTextureFile("ut_stained.tga"));
		occ.BaseBuild.Materials.push_back(m);
		occ.BaseBuild.bCastShadows = true;
		initMeshBuild(occ.MeshBuild);
		addQuad(occ.MeshBuild, CVector(2.6f, 0.4f, 2.f), CVector(3.6f, 0.4f, 2.f), CVector(3.6f, 1.6f, 2.f),
		    CVector(2.6f, 1.6f, 2.f), CUV(0, 0), CUV(1, 1), 0);
		scene.Occluders.push_back(occ);
	}

	scene.Lights.push_back(pointLight("lamp", CVector(2.f, 2.f, 2.8f), 0, "", 8.f, CRGBA(255, 240, 200)));
	scene.Lights.push_back(pointLight("lamp_glass", CVector(3.1f, 1.f, 2.9f), 1, "", 6.f, CRGBA(255, 255, 255)));
	{
		CLightmapLight sun;
		sun.Name = "sun";
		sun.Type = CLightmapLight::LightDir;
		sun.Direction = CVector(-0.3f, 0.2f, -1.f).normed();
		sun.Diffuse = CRGBA(120, 120, 100);
		sun.Specular = sun.Diffuse;
		sun.Ambient = CRGBA(0, 0, 0);
		sun.bCastShadow = true;
		sun.LightGroup = 1;
		scene.Lights.push_back(sun);
	}
	scene.Lights.push_back(pointLight("flame", CVector(0.5f, 3.5f, 1.f), 0, "flicker", 5.f, CRGBA(255, 160, 60)));
	if (table)
		addTable(scene);
	return scene;
}

/// The levels of the multi-LOD receiver "table" (addTable)
const char *const s_TableLevels[3] = { "table", "table_lod1", "table_lod2" };

/** A multi-LOD receiver over the floor around the pillar, as the export writes one: level 1 "table" (two quads, its
 *	node's material), level 2 "table_lod1" (one quad a centimetre under the first level: it is lit only when the first
 *	level is out of its raytrace world, as the export's LOD exclusions say), level 3 "table_lod2" (a coarse mesh in the
 *	coarse mesh vertex format, with a material that takes no lightmaps). Each level's material follows those of the
 *	level before it in the base. Each level is an occluder of the scene too.
 */
void addTable(CLightmapScene &scene)
{
	CLightmapReceiver recv;
	recv.NodeName = s_TableLevels[0];
	recv.MultiLod = true;
	recv.StaticLod = true;
	recv.BaseBuild.Materials.push_back(lightmapMaterial());
	recv.BaseBuild.Materials.push_back(lightmapMaterial());
	recv.BaseBuild.Materials.push_back(opaqueMaterial());
	recv.BaseBuild.bCastShadows = true;
	recv.BaseBuild.bRcvShadows = true;
	recv.MaterialNames = { "table_top", "table_top_far", "table_coarse" };
	for (uint32 l = 0; l < 3; ++l)
	{
		CLightmapReceiverGeom geom;
		geom.NodeName = s_TableLevels[l];
		initMeshBuild(geom.MeshBuild);
		const float z = l == 1 ? 0.04f : 0.05f;
		if (l == 0)
		{
			addQuad(geom.MeshBuild, CVector(1, 1, z), CVector(2, 1, z), CVector(2, 3, z), CVector(1, 3, z), CUV(0.f, 0.f), CUV(0.5f, 1.f), 0);
			addQuad(geom.MeshBuild, CVector(2, 1, z), CVector(3, 1, z), CVector(3, 3, z), CVector(2, 3, z), CUV(0.5f, 0.f), CUV(1.f, 1.f), 0);
		}
		else
		{
			addQuad(geom.MeshBuild, CVector(1, 1, z), CVector(3, 1, z), CVector(3, 3, z), CVector(1, 3, z), CUV(0.f, 0.f), CUV(1.f, 1.f), (sint32)l);
		}
		geom.DistMax = l == 0 ? 10.f : (l == 1 ? 30.f : 100.f);
		geom.BlendLength = 2.f;
		geom.SlotFlags = CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot::IsOpaque;
		if (l == 2)
		{
			geom.SlotFlags |= CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot::CoarseMesh;
			geom.MeshBuild.VertexFlags = NL3D_COARSEMESH_VERTEX_FORMAT_EXPORT;
		}
		else
		{
			geom.SlotFlags |= CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot::BlendIn | CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot::BlendOut;
		}
		geom.LumelSizeMul = 1.f;
		geom.FirstMaterial = l;
		geom.NumMaterials = 1;
		geom.CastShadows = true;
		geom.RcvShadows = true;
		// the other levels: LOD nodes of the scene, or the node this one is a LOD of
		for (uint32 o = 0; o < 3; ++o)
		{
			if (o != l)
				geom.ExcludeOccluders.insert(s_TableLevels[o]);
		}
		recv.Geoms.push_back(geom);

		CLightmapSceneMesh occ;
		occ.NodeName = s_TableLevels[l];
		occ.BaseBuild = recv.BaseBuild;
		occ.MeshBuild = geom.MeshBuild;
		scene.Occluders.push_back(occ);
	}
	scene.Receivers.push_back(recv);
}

/// The stained glass texture the scene's pane samples (the tool and the in-memory calculation
/// find it through the search paths)
void writeStainedTexture(const std::string &dir)
{
	CBitmap b;
	b.resize(2, 2, CBitmap::RGBA);
	CObjectVector<uint8> &px = b.getPixels();
	for (uint i = 0; i < 4; ++i)
	{
		px[i * 4 + 0] = 255;
		px[i * 4 + 1] = 40;
		px[i * 4 + 2] = 40;
		px[i * 4 + 3] = 128;
	}
	COFile f(dir + "ut_stained.tga");
	b.writeTGA(f, 32);
}

// ---------------------------------------------------------------------------------------------
// Results

/// The layers of a result or of a level, as bytes
void serialLayers(CMemStream &s, const std::vector<CMeshLightmapper::CLayer> &layers)
{
	uint32 n = (uint32)layers.size();
	s.serial(n);
	for (uint32 i = 0; i < n; ++i)
	{
		CMeshLightmapper::CLayer l = layers[i];
		s.serial(l.Layer);
		s.serial(l.Stage);
		s.serial(l.HasLights);
		s.serial(l.LightGroup);
		s.serial(l.AnimatedLight);
		s.serial(l.TextureName);
		s.serial(l.Compressed);
		s.serial(l.LmcAmbient);
		s.serial(l.LmcDiffuse);
		uint32 w = l.Bitmap.getWidth(), h = l.Bitmap.getHeight();
		s.serial(w);
		s.serial(h);
		if (w && h)
			s.serialBuffer(&l.Bitmap.getPixels()[0], w * h * 4);
		uint32 nl = (uint32)l.Lights.size();
		s.serial(nl);
		for (uint32 k = 0; k < nl; ++k)
		{
			s.serial(l.Lights[k].Name);
			s.serial(l.Lights[k].LightGroup);
			s.serial(l.Lights[k].AnimatedLight);
		}
	}
}

/// Everything a result gives, as bytes (equal results give equal bytes)
std::vector<uint8> resultBytes(const CMeshLightmapper::CReceiverResult &r)
{
	CMemStream s(false);
	uint32 receiver = r.Receiver;
	std::string name = r.NodeName;
	uint32 status = (uint32)r.Status;
	uint32 first = r.FirstMaterial;
	s.serial(receiver);
	s.serial(name);
	s.serial(status);
	s.serial(first);
	CMesh::CMeshBuild mb = r.MeshBuild;
	mb.serial(s);
	serialLayers(s, r.Layers);
	uint32 levels = (uint32)r.Levels.size();
	s.serial(levels);
	for (uint32 i = 0; i < levels; ++i)
	{
		const CMeshLightmapper::CLevelResult &level = r.Levels[i];
		uint32 geom = level.Geom, levelStatus = (uint32)level.Status, levelFirst = level.FirstMaterial, levelCount = level.NumMaterials;
		std::string levelName = level.NodeName;
		s.serial(geom, levelStatus, levelFirst, levelCount);
		s.serial(levelName);
		CMesh::CMeshBuild levelBuild = level.MeshBuild;
		levelBuild.serial(s);
		serialLayers(s, level.Layers);
	}
	return std::vector<uint8>(s.buffer(), s.buffer() + s.length());
}

/// Keeps the results of a calculate call, by receiver
class CCollect : public CMeshLightmapper::IResultSink
{
public:
	std::vector<std::vector<uint8>> Bytes;
	std::vector<CMeshLightmapper::TStatus> Status;
	std::vector<CMeshLightmapper::CReceiverResult> Results;
	std::vector<uint32> Order;
	bool Keep;

	explicit CCollect(size_t receivers, bool keep = false)
	    : Bytes(receivers)
	    , Status(receivers, CMeshLightmapper::StatusFailed)
	    , Results(keep ? receivers : 0)
	    , Keep(keep)
	{
	}
	void receiverDone(CMeshLightmapper::CReceiverResult &result) override
	{
		Order.push_back(result.Receiver);
		Bytes[result.Receiver] = resultBytes(result);
		Status[result.Receiver] = result.Status;
		if (Keep)
			std::swap(Results[result.Receiver], result);
	}
};

/// The results of every receiver in order, on one thread
CCollect calculateAll(const CLightmapScene &scene, const CMeshLightmapper::COptions &options, uint32 threads = 1,
    bool keep = false)
{
	CLightmapScene copy = scene;
	CLightmapContext context;
	context.swapScene(copy);
	context.setOptions(options);
	context.setThreadCount(threads);
	EXPECT_TRUE(context.prepare());
	CCollect collect(scene.Receivers.size(), keep);
	EXPECT_TRUE(context.calculateAll(collect));
	return collect;
}

CMeshLightmapper::COptions defaultOptions()
{
	CMeshLightmapper::COptions o;
	o.bShadow = true;
	return o;
}

class CUTLightmapper : public testing::Test
{
protected:
	void SetUp() override
	{
		m_Scratch.reset(new CScratchDir("lightmapper"));
		m_TextureDir = m_Scratch->mkdir("textures");
		writeStainedTexture(m_TextureDir);
		CPath::addSearchPath(m_TextureDir, false, false);
	}
	void TearDown() override
	{
		CPath::removeAllAlternativeSearchPath();
		CPath::clearMap();
		m_Scratch.reset();
	}
	std::unique_ptr<CScratchDir> m_Scratch;
	std::string m_TextureDir;
};

} // namespace

// ---------------------------------------------------------------------------------------------

TEST_F(CUTLightmapper, EveryReceiverIsLit)
{
	CLightmapScene scene = makeRoom();
	CCollect r = calculateAll(scene, defaultOptions());
	for (size_t i = 0; i < scene.Receivers.size(); ++i)
		EXPECT_EQ(CMeshLightmapper::StatusLit, r.Status[i]) << scene.Receivers[i].NodeName;
}

TEST_F(CUTLightmapper, SameResultsForAnyOrderAndThreadCount)
{
	// (the levels of the multi-LOD receiver too)
	CLightmapScene scene = makeRoom(true, true);
	CMeshLightmapper::COptions variants[2] = { defaultOptions(), defaultOptions() };
	// Oversampling and the soft shadows of the directional lights take their own paths
	variants[1].nOverSampling = 2;
	variants[1].nExportLighting = 1;
	for (uint v = 0; v < 2; ++v)
	{
		SCOPED_TRACE(v);
		CCollect one = calculateAll(scene, variants[v], 1);
		CCollect four = calculateAll(scene, variants[v], 4);
		EXPECT_EQ(one.Bytes, four.Bytes);

		// Reversed, and each receiver alone in a context of its own
		CLightmapScene copy = scene;
		CLightmapContext context;
		context.swapScene(copy);
		context.setOptions(variants[v]);
		ASSERT_TRUE(context.prepare());
		std::vector<uint32> reversed;
		for (uint32 i = (uint32)scene.Receivers.size(); i > 0; --i)
			reversed.push_back(i - 1);
		CCollect back(scene.Receivers.size());
		ASSERT_TRUE(context.calculate(reversed, back));
		EXPECT_EQ(reversed, back.Order);
		EXPECT_EQ(one.Bytes, back.Bytes);
		for (uint32 i = 0; i < scene.Receivers.size(); ++i)
		{
			CMeshLightmapper::CReceiverResult alone;
			context.calculate(i, alone);
			EXPECT_EQ(one.Bytes[i], resultBytes(alone)) << i;
		}
	}
}

namespace {

// Cancels the calculation from another thread once it has started
class CCancelWhenStarted : public CMeshLightmapper::IProgressCallback
{
public:
	std::atomic<bool> Started;
	CCancelWhenStarted()
	    : Started(false)
	{
	}
	void progress(const CMeshLightmapper::CProgress &p) override
	{
		if (p.Phase == CMeshLightmapper::PhaseCalculate && p.Fraction > 0.f)
			Started = true;
	}
};

void checkCancel(CLightmapContext::TResultOrder order)
{
	CLightmapScene scene = makeRoom();
	CMeshLightmapper::COptions heavy = defaultOptions();
	heavy.rLumelSize = 0.01f; // 400 x 400 lumels per receiver
	heavy.nOverSampling = 2;

	CLightmapScene copy = scene;
	CLightmapContext context;
	context.swapScene(copy);
	context.setOptions(heavy);
	context.setThreadCount(2);
	context.setResultOrder(order);
	CCancelWhenStarted callback;
	context.setProgressCallback(&callback);
	ASSERT_TRUE(context.prepare());

	CCollect cancelled(scene.Receivers.size());
	std::atomic<bool> finished(false);
	bool result = true;
	std::thread worker([&]() {
		result = context.calculateAll(cancelled);
		finished = true;
	});
	while (!callback.Started && !finished)
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	std::this_thread::sleep_for(std::chrono::milliseconds(20));
	ASSERT_FALSE(finished) << "the calculation is too short to be cancelled";
	std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
	context.cancel();
	worker.join();
	double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
	EXPECT_LT(seconds, 0.5);
	EXPECT_FALSE(result);
	EXPECT_TRUE(context.isCancelled());
	uint32 nCancelled = 0;
	for (size_t i = 0; i < cancelled.Status.size(); ++i)
		nCancelled += (cancelled.Status[i] == CMeshLightmapper::StatusCancelled) ? 1 : 0;
	EXPECT_GT(nCancelled, 0u);
	// Every receiver came, cancelled or not, each once
	std::vector<uint32> came = cancelled.Order;
	std::sort(came.begin(), came.end());
	EXPECT_EQ(std::vector<uint32>({ 0, 1, 2 }), came);

	// Usable again, with the results of a context that was never cancelled
	context.clearCancel();
	context.setProgressCallback(nullptr);
	CMeshLightmapper::COptions light = defaultOptions();
	context.setOptions(light);
	CCollect again(scene.Receivers.size());
	EXPECT_TRUE(context.calculateAll(again));
	CCollect fresh = calculateAll(scene, light);
	EXPECT_EQ(fresh.Bytes, again.Bytes);
}

} // namespace

TEST_F(CUTLightmapper, CancelReturnsPromptlyAndTheContextStaysUsable)
{
	{
		SCOPED_TRACE("in list order");
		checkCancel(CLightmapContext::ResultsInListOrder);
	}
	{
		SCOPED_TRACE("as finished");
		checkCancel(CLightmapContext::ResultsAsFinished);
	}
}

namespace {

class CRecordProgress : public CMeshLightmapper::IProgressCallback
{
public:
	std::vector<CMeshLightmapper::CProgress> Calls;
	void progress(const CMeshLightmapper::CProgress &p) override { Calls.push_back(p); }
};

}

TEST_F(CUTLightmapper, ProgressNeverGoesBack)
{
	CLightmapScene scene = makeRoom();
	// one thread, three in the order of the list, three as the receivers are finished
	for (uint32 run = 0; run < 3; ++run)
	{
		const uint32 threads = run == 0 ? 1 : 3;
		SCOPED_TRACE(run);
		CLightmapScene copy = scene;
		CLightmapContext context;
		context.swapScene(copy);
		context.setOptions(defaultOptions());
		context.setThreadCount(threads);
		context.setResultOrder(run == 2 ? CLightmapContext::ResultsAsFinished : CLightmapContext::ResultsInListOrder);
		CRecordProgress record;
		context.setProgressCallback(&record);
		ASSERT_TRUE(context.prepare());
		CCollect collect(scene.Receivers.size());
		ASSERT_TRUE(context.calculateAll(collect));
		ASSERT_GE(record.Calls.size(), 3u);
		EXPECT_EQ(CMeshLightmapper::PhasePrepare, record.Calls.front().Phase);
		EXPECT_EQ(CMeshLightmapper::PhaseDone, record.Calls.back().Phase);
		EXPECT_EQ(1.f, record.Calls.back().Fraction);
		EXPECT_EQ((uint32)scene.Receivers.size(), record.Calls.back().ReceiversDone);
		bool sawCalculate = false;
		for (size_t i = 1; i < record.Calls.size(); ++i)
		{
			const CMeshLightmapper::CProgress &a = record.Calls[i - 1], &b = record.Calls[i];
			sawCalculate |= b.Phase == CMeshLightmapper::PhaseCalculate;
			ASSERT_GE((int)b.Phase, (int)a.Phase) << i;
			if (a.Phase == b.Phase)
			{
				EXPECT_GE(b.Fraction, a.Fraction) << i;
				EXPECT_GE(b.ReceiversDone, a.ReceiversDone) << i;
			}
			EXPECT_GE(b.Fraction, 0.f);
			EXPECT_LE(b.Fraction, 1.f);
		}
		EXPECT_TRUE(sawCalculate);
	}
}

TEST_F(CUTLightmapper, TwoContextsInSequence)
{
	CLightmapScene room = makeRoom();
	CLightmapScene other = makeRoom(false);
	other.Lights.pop_back();
	CCollect first = calculateAll(room, defaultOptions());
	CCollect second = calculateAll(other, defaultOptions());
	CCollect third = calculateAll(room, defaultOptions());
	EXPECT_EQ(first.Bytes, third.Bytes);
	EXPECT_NE(first.Bytes, second.Bytes);
}

TEST_F(CUTLightmapper, StainedGlassTints)
{
	// The floor under the pane: the light of the lamp above the glass comes through red with
	// stained glass, white without
	CCollect stained = calculateAll(makeRoom(true), defaultOptions(), 1, true);
	CCollect plain = calculateAll(makeRoom(false), defaultOptions(), 1, true);
	const CMeshLightmapper::CReceiverResult &a = stained.Results[0], &b = plain.Results[0];
	ASSERT_EQ(CMeshLightmapper::StatusLit, a.Status);
	ASSERT_EQ(CMeshLightmapper::StatusLit, b.Status);
	// The layer of group 1 (the lamp above the glass and the sun)
	const CMeshLightmapper::CLayer *la = nullptr, *lb = nullptr;
	for (size_t i = 0; i < a.Layers.size(); ++i)
		if (a.Layers[i].LightGroup == 1)
			la = &a.Layers[i];
	for (size_t i = 0; i < b.Layers.size(); ++i)
		if (b.Layers[i].LightGroup == 1)
			lb = &b.Layers[i];
	ASSERT_TRUE(la && lb);
	double redMinusGreen[2] = { 0, 0 };
	const CMeshLightmapper::CLayer *layers[2] = { la, lb };
	for (uint k = 0; k < 2; ++k)
	{
		const CObjectVector<uint8> &px = layers[k]->Bitmap.getPixels();
		for (uint32 i = 0; i + 3 < px.size(); i += 4)
			redMinusGreen[k] += (double)px[i] - (double)px[i + 1];
	}
	EXPECT_GT(redMinusGreen[0], redMinusGreen[1] + 100.0);

	// The scene file keeps the flag (from version 1 of the lightmap scene): the same results
	// through it
	CLightmapScene room = makeRoom(true);
	room.save(m_Scratch->dir() + "stained.lmscene");
	CLightmapScene loaded;
	loaded.load(m_Scratch->dir() + "stained.lmscene");
	CCollect through = calculateAll(loaded, defaultOptions(), 1);
	EXPECT_EQ(stained.Bytes, through.Bytes);
}

TEST_F(CUTLightmapper, VersionZeroSceneFilesLoadWithoutStainedGlass)
{
	// A version 0 file: the version 1 bytes with the version 0 container byte and without the
	// material state block at the end (its version byte, then per occluder and per receiver a
	// count and one flag per material)
	CLightmapScene room = makeRoom(true);
	NLMISC::CMemStream out(false);
	room.serial(out);
	std::vector<uint8> bytes(out.buffer(), out.buffer() + out.length());
	size_t block = 1;
	for (size_t i = 0; i < room.Occluders.size(); ++i)
		block += 4 + room.Occluders[i].BaseBuild.Materials.size();
	for (size_t i = 0; i < room.Receivers.size(); ++i)
		block += 4 + room.Receivers[i].BaseBuild.Materials.size();
	ASSERT_GT(bytes.size(), block + 5);
	ASSERT_EQ(0, memcmp(&bytes[0], "NLMS", 4));
	ASSERT_EQ(1, bytes[4]);
	bytes[4] = 0;
	bytes.resize(bytes.size() - block);

	NLMISC::CMemStream in(true);
	in.fill(&bytes[0], (uint32)bytes.size());
	CLightmapScene old;
	old.serial(in);
	for (size_t i = 0; i < old.Occluders.size(); ++i)
		for (size_t m = 0; m < old.Occluders[i].BaseBuild.Materials.size(); ++m)
			EXPECT_FALSE(old.Occluders[i].BaseBuild.Materials[m].getStainedGlassWindow());
	// Everything else is in a version 0 file: the results of the room without stained glass
	EXPECT_EQ(calculateAll(makeRoom(false), defaultOptions()).Bytes, calculateAll(old, defaultOptions()).Bytes);
}

namespace {

/// One context on one scene, for a thread of its own
struct CContextRun
{
	const CLightmapScene *Scene;
	CMeshLightmapper::COptions Options;
	bool Ok;
	std::vector<std::vector<uint8>> Bytes;

	void run()
	{
		CLightmapScene copy = *Scene;
		CLightmapContext context;
		context.swapScene(copy);
		context.setOptions(Options);
		context.setThreadCount(2);
		CCollect collect(Scene->Receivers.size());
		Ok = context.prepare() && context.calculateAll(collect);
		Bytes.swap(collect.Bytes);
	}
};

} // namespace

TEST_F(CUTLightmapper, TwoContextsAtTheSameTime)
{
	// Two scenes built apart (a copy of a scene would share its textures, which a context
	// generates), on two threads, each with a context of two threads: the results of each
	// context alone
	CLightmapScene a = makeRoom(true);
	CLightmapScene b = makeRoom(false);
	b.Lights.pop_back();
	CMeshLightmapper::COptions fine = defaultOptions();
	fine.rLumelSize = 0.05f;
	fine.nOverSampling = 2;
	const std::vector<std::vector<uint8>> aloneA = calculateAll(a, fine).Bytes;
	const std::vector<std::vector<uint8>> aloneB = calculateAll(b, fine).Bytes;
	ASSERT_NE(aloneA, aloneB);
	for (uint round = 0; round < 3; ++round)
	{
		CContextRun runA = { &a, fine, false, {} };
		CContextRun runB = { &b, fine, false, {} };
		std::thread threadA(&CContextRun::run, &runA);
		std::thread threadB(&CContextRun::run, &runB);
		threadA.join();
		threadB.join();
		EXPECT_TRUE(runA.Ok);
		EXPECT_TRUE(runB.Ok);
		EXPECT_EQ(aloneA, runA.Bytes) << "round " << round;
		EXPECT_EQ(aloneB, runB.Bytes) << "round " << round;
	}
}

TEST_F(CUTLightmapper, AnimatedLightHasItsOwnLayer)
{
	CCollect r = calculateAll(makeRoom(), defaultOptions(), 1, true);
	// The back wall sees the flame
	const CMeshLightmapper::CReceiverResult &wall = r.Results[2];
	ASSERT_EQ(CMeshLightmapper::StatusLit, wall.Status);
	const CMeshLightmapper::CLayer *flame = nullptr;
	for (size_t i = 0; i < wall.Layers.size(); ++i)
	{
		if (wall.Layers[i].AnimatedLight == "flicker")
		{
			EXPECT_EQ(nullptr, flame) << "two layers of the animated light";
			flame = &wall.Layers[i];
		}
	}
	ASSERT_NE(nullptr, flame);
	ASSERT_EQ(1u, flame->Lights.size());
	EXPECT_EQ("flame", flame->Lights[0].Name);
	EXPECT_EQ(0u, flame->LightGroup);

	// The material setup gives the layer its light info under the animated name
	CMeshBase::CMeshBaseBuild baseBuild = makeRoom().Receivers[2].BaseBuild;
	wall.applyToBaseBuild(baseBuild);
	bool found = false;
	for (size_t i = 0; i < baseBuild.LightInfoMap.size(); ++i)
	{
		if (baseBuild.LightInfoMap[i].AnimatedLight == "flicker")
		{
			found = true;
			ASSERT_EQ(1u, baseBuild.LightInfoMap[i].StageList.size());
			EXPECT_EQ(flame->Stage, (uint32)baseBuild.LightInfoMap[i].StageList.front().StageId);
		}
	}
	EXPECT_TRUE(found);
	EXPECT_EQ(flame->Texture.getPtr(), baseBuild.Materials[0].getLightMap(flame->Stage));
	EXPECT_FALSE(baseBuild.Materials[0].isLighted());
}

namespace {

std::vector<uint8> fileBytes(const std::string &path)
{
	std::vector<uint8> res;
	FILE *f = NLMISC::nlfopen(path, "rb");
	if (!f)
		return res;
	uint8 buffer[65536];
	size_t n;
	while ((n = fread(buffer, 1, sizeof(buffer), f)) > 0)
		res.insert(res.end(), buffer, buffer + n);
	fclose(f);
	return res;
}

std::vector<std::string> filesOf(const std::string &dir)
{
	std::vector<std::string> files;
	CPath::getPathContent(dir, false, false, true, files, nullptr, true);
	for (size_t i = 0; i < files.size(); ++i)
		files[i] = CFile::getFilename(files[i]);
	std::sort(files.begin(), files.end());
	return files;
}

std::string replaceAll(std::string s, const std::string &from, const std::string &to)
{
	for (std::string::size_type p = s.find(from); p != std::string::npos; p = s.find(from, p + to.size()))
		s.replace(p, from.size(), to);
	return s;
}

}

TEST_F(CUTLightmapper, InMemoryResultsWriteTheToolsFiles)
{
	// (with the shape of the multi-LOD receiver and the lightmaps and logs of its levels)
	CLightmapScene scene = makeRoom(true, true);
	const std::string scenePath = m_Scratch->dir() + "room.lmscene";
	scene.save(scenePath);

	// The tool on the scene file
	const std::string toolShapes = m_Scratch->mkdir("tool_shapes");
	const std::string toolLightmaps = m_Scratch->mkdir("tool_lightmaps");
	std::string args = "--lightmap-log --lightmaps \"" + toolLightmaps + "\" --texture-path \"" + m_TextureDir + "\" \""
	    + scenePath + "\" \"" + toolShapes + "\"";
	ASSERT_EQ(0, NLMISC::launchProgramAndWaitForResult(SLM_TOOL, args, false));

	// The same through the in-memory results
	const std::string memShapes = m_Scratch->mkdir("mem_shapes");
	const std::string memLightmaps = m_Scratch->mkdir("mem_lightmaps");
	CCollect r = calculateAll(scene, defaultOptions(), 2, true);
	for (size_t i = 0; i < scene.Receivers.size(); ++i)
	{
		std::string error;
		EXPECT_TRUE(SLMWRITER::writeLightmapFiles(r.Results[i], memLightmaps, scene.ProjectName, true, error)) << error;
		NL3D::IShape *shape = SLMWRITER::buildReceiverShape(scene.Receivers[i], r.Results[i], error);
		ASSERT_NE(nullptr, shape) << error;
		EXPECT_TRUE(SLMWRITER::writeShapeCompat(shape, SLMWRITER::receiverShapePath(scene.Receivers[i], memShapes, memShapes),
		    m_Scratch->dir() + "shape.tmp"));
		delete shape;
	}

	const std::string dirs[2][2] = { { toolShapes, memShapes }, { toolLightmaps, memLightmaps } };
	for (uint d = 0; d < 2; ++d)
	{
		std::vector<std::string> a = filesOf(dirs[d][0]), b = filesOf(dirs[d][1]);
		EXPECT_EQ(a, b);
		EXPECT_FALSE(a.empty());
		for (size_t i = 0; i < a.size() && i < b.size(); ++i)
		{
			std::vector<uint8> fa = fileBytes(dirs[d][0] + a[i]), fb = fileBytes(dirs[d][1] + b[i]);
			if (CFile::getExtension(a[i]) == "txt")
			{
				// The light list log names the lightmaps with their directory
				std::string ta(fa.begin(), fa.end()), tb(fb.begin(), fb.end());
				EXPECT_EQ(replaceAll(ta, CPath::standardizePath(dirs[d][0], true), "<dir>"),
				    replaceAll(tb, CPath::standardizePath(dirs[d][1], true), "<dir>"))
				    << a[i];
			}
			else
			{
				EXPECT_TRUE(fa == fb) << a[i];
			}
		}
	}
}

// The tool writes its shapes of the stream versions the reference export holds, those of the serializer of NeL: each
// shape it writes (a mesh and a multi-LOD shape), read and written again by the serializer with the switches of the
// buffers off, gives its bytes back
TEST_F(CUTLightmapper, TheToolWritesItsShapesAsTheCurrentSerializer)
{
	CLightmapScene scene = makeRoom(true, true);
	const std::string scenePath = m_Scratch->dir() + "room.lmscene";
	scene.save(scenePath);
	const std::string shapes = m_Scratch->mkdir("shapes");
	const std::string lightmaps = m_Scratch->mkdir("lightmaps");
	const std::string args = "--lightmaps \"" + lightmaps + "\" --texture-path \"" + m_TextureDir + "\" \"" + scenePath + "\" \"" + shapes + "\"";
	ASSERT_EQ(0, NLMISC::launchProgramAndWaitForResult(SLM_TOOL, args, false));
	const std::vector<std::string> files = filesOf(shapes);
	ASSERT_FALSE(files.empty());
	NLGLTF::CScopedStreamVersions current(NLGLTF::SStreamVersions(false, false, false, false));
	for (size_t i = 0; i < files.size(); ++i)
	{
		const std::vector<uint8> written = fileBytes(shapes + files[i]);
		const std::string again = m_Scratch->dir() + "again.shape";
		{
			NLMISC::CIFile in;
			ASSERT_TRUE(in.open(shapes + files[i])) << files[i];
			NL3D::CShapeStream stream;
			stream.serial(in);
			NLMISC::COFile out;
			ASSERT_TRUE(out.open(again));
			stream.serial(out);
			delete stream.getShapePointer();
		}
		EXPECT_TRUE(written == fileBytes(again)) << files[i];
	}
}

namespace {

/// The tool's exit code and what it wrote (stdout and stderr).
int runTool(const std::string &arguments, std::string &output)
{
	return NLUTPIPELINE::runProgram(SLM_TOOL, arguments, output);
}

}

TEST_F(CUTLightmapper, TheToolWritesNothingForANameThatCannotNameAFile)
{
	// A receiver whose name would put its shape, its lightmaps and its log into other folders
	CLightmapScene scene = makeRoom();
	ASSERT_EQ(std::string("wall_x"), scene.Receivers[1].NodeName);
	scene.Receivers[1].NodeName = "..\\../wall_x";
	scene.Receivers[1].Geoms[0].NodeName = scene.Receivers[1].NodeName;
	const std::string scenePath = m_Scratch->dir() + "room.lmscene";
	scene.save(scenePath);
	const std::string shapes = m_Scratch->mkdir("a/b/shapes");
	const std::string lightmaps = m_Scratch->mkdir("a/b/lightmaps");
	std::string output;
	const int code = runTool("--lightmap-log --lightmaps \"" + lightmaps + "\" --texture-path \"" + m_TextureDir + "\" \"" + scenePath + "\" \"" + shapes + "\"", output);
	EXPECT_EQ(1, code) << output;
	EXPECT_NE(std::string::npos, output.find("ERROR: receiver '..\\../wall_x': ")) << output;
	EXPECT_NE(std::string::npos, output.find("rename the node")) << output;

	// the others are written, nothing of the refused one anywhere
	EXPECT_TRUE(CFile::fileExists(shapes + "floor.shape"));
	EXPECT_TRUE(CFile::fileExists(shapes + "wall_y.shape"));
	std::vector<std::string> files;
	CPath::getPathContent(m_Scratch->dir(), true, false, true, files, nullptr, true);
	for (size_t i = 0; i < files.size(); ++i)
		EXPECT_EQ(std::string::npos, CFile::getFilename(files[i]).find("wall_x")) << files[i];
}

TEST_F(CUTLightmapper, TheToolRemovesOnlyTheOlderLightmapsOfTheShapesItReplaced)
{
	CLightmapScene scene = makeRoom();
	const std::string scenePath = m_Scratch->dir() + "room.lmscene";
	scene.save(scenePath);
	const std::string shapes = m_Scratch->mkdir("shapes");
	const std::string lightmaps = m_Scratch->mkdir("lightmaps");
	// the floor had more lightmaps in an earlier run; the shape of wall_y cannot be replaced (a folder holds its name)
	const char *older[] = { "r_floor_7.tga", "r_floor_42.tga" };
	const char *kept[] = { "r_wall_y_9.tga", "v_7.tga", "v_42.tga", "r_floor_x_3.tga", "r_floorx_7.tga", "r_floor_7.png", "r_floor_.tga",
		"r_floor_256.tga", "floor_7.tga" };
	for (size_t i = 0; i < sizeof(older) / sizeof(older[0]); ++i)
		m_Scratch->write(std::string("lightmaps/") + older[i], "older");
	for (size_t i = 0; i < sizeof(kept) / sizeof(kept[0]); ++i)
		m_Scratch->write(std::string("lightmaps/") + kept[i], "unrelated");
	m_Scratch->mkdir("shapes/wall_y.shape");
	std::string output;
	const int code = runTool("--lightmaps \"" + lightmaps + "\" --texture-path \"" + m_TextureDir + "\" \"" + scenePath + "\" \"" + shapes + "\"", output);
	EXPECT_EQ(1, code) << output; // the shape of wall_y
	EXPECT_TRUE(CFile::fileExists(shapes + "floor.shape")) << output;
	EXPECT_TRUE(CFile::fileExists(lightmaps + "r_floor_0.tga")) << output;
	for (size_t i = 0; i < sizeof(older) / sizeof(older[0]); ++i)
		EXPECT_FALSE(CFile::fileExists(lightmaps + older[i])) << older[i];
	for (size_t i = 0; i < sizeof(kept) / sizeof(kept[0]); ++i)
		EXPECT_TRUE(CFile::fileExists(lightmaps + kept[i])) << kept[i];
}

namespace {

/// The brightest channel of a layer's pixels (its lightmap parts: alpha not zero)
uint32 brightest(const CMeshLightmapper::CLayer &layer)
{
	const CObjectVector<uint8> &pixels = layer.Bitmap.getPixels();
	uint32 bright = 0;
	for (uint32 i = 0; i + 3 < pixels.size(); i += 4)
	{
		if (pixels[i + 3] != 0)
			bright = std::max(bright, (uint32)std::max(pixels[i], std::max(pixels[i + 1], pixels[i + 2])));
	}
	return bright;
}

/// The layer of the sun of the room and of the lamp over the glass (group 1) among a level's layers
const CMeshLightmapper::CLayer *sunLayer(const std::vector<CMeshLightmapper::CLayer> &layers)
{
	for (size_t i = 0; i < layers.size(); ++i)
	{
		if (layers[i].LightGroup == 1 && layers[i].AnimatedLight.empty())
			return &layers[i];
	}
	return nullptr;
}

}

TEST_F(CUTLightmapper, EachLevelOfAMultiLodReceiverIsLit)
{
	const CLightmapScene scene = makeRoom(true, true);
	const uint32 table = (uint32)scene.Receivers.size() - 1;
	CCollect r = calculateAll(scene, defaultOptions(), 1, true);
	const CMeshLightmapper::CReceiverResult &result = r.Results[table];
	ASSERT_EQ(CMeshLightmapper::StatusLit, result.Status) << result.Error;
	// the levels hold the geometries
	EXPECT_TRUE(result.MeshBuild.Faces.empty());
	EXPECT_TRUE(result.Layers.empty());
	ASSERT_EQ(3u, result.Levels.size());
	const std::vector<CMeshLightmapper::CLevelResult> &levels = result.Levels;
	for (uint32 l = 0; l < 3; ++l)
	{
		EXPECT_EQ(l, levels[l].Geom);
		EXPECT_EQ(std::string(s_TableLevels[l]), levels[l].NodeName);
		EXPECT_EQ(l, levels[l].FirstMaterial);
		EXPECT_EQ(1u, levels[l].NumMaterials);
	}
	// the first two levels lit, each with lightmaps named after its node; the coarse level has no LightMap face
	EXPECT_EQ(CMeshLightmapper::StatusLit, levels[0].Status);
	EXPECT_EQ(CMeshLightmapper::StatusLit, levels[1].Status);
	EXPECT_EQ(CMeshLightmapper::StatusNoLightmapFaces, levels[2].Status);
	EXPECT_TRUE(levels[2].Layers.empty());
	EXPECT_EQ(scene.Receivers[table].Geoms[2].MeshBuild.VertexFlags, levels[2].MeshBuild.VertexFlags);
	for (uint32 l = 0; l < 2; ++l)
	{
		ASSERT_FALSE(levels[l].Layers.empty()) << l;
		for (size_t k = 0; k < levels[l].Layers.size(); ++k)
		{
			EXPECT_EQ(toString("r_%s_%u.tga", s_TableLevels[l], (uint32)k), levels[l].Layers[k].TextureName);
			EXPECT_EQ((uint32)k, levels[l].Layers[k].Stage);
		}
		// lightmapped in place: the lightmap UVs go to the vertex format
		EXPECT_NE(0u, levels[l].MeshBuild.VertexFlags & CVertexBuffer::TexCoord1Flag) << l;
	}
	// the second level lies a centimetre under the first and is lit as brightly by the sun: the first level is not in its
	// raytrace world
	const CMeshLightmapper::CLayer *sun0 = sunLayer(levels[0].Layers), *sun1 = sunLayer(levels[1].Layers);
	ASSERT_NE(nullptr, sun0);
	ASSERT_NE(nullptr, sun1);
	EXPECT_GT(brightest(*sun0), 60u);
	EXPECT_GT(brightest(*sun1) * 4, brightest(*sun0) * 3) << brightest(*sun1) << " " << brightest(*sun0);

	// the materials of each level get its lightmaps, the coarse level's stays as it was
	CMeshBase::CMeshBaseBuild base = scene.Receivers[table].BaseBuild;
	result.applyToBaseBuild(base);
	for (uint32 l = 0; l < 2; ++l)
	{
		for (size_t k = 0; k < levels[l].Layers.size(); ++k)
			EXPECT_EQ(levels[l].Layers[k].Texture.getPtr(), base.Materials[l].getLightMap(levels[l].Layers[k].Stage)) << l << " " << k;
		EXPECT_FALSE(base.Materials[l].isLighted());
	}
	EXPECT_TRUE(base.Materials[2].isLighted());
	EXPECT_TRUE(base.Materials[2]._LightMaps.empty());
	std::set<uint32> withLightInfo;
	for (size_t i = 0; i < base.LightInfoMap.size(); ++i)
	{
		for (std::list<CMeshBase::CLightMapInfoList::CMatStage>::const_iterator it = base.LightInfoMap[i].StageList.begin();
		    it != base.LightInfoMap[i].StageList.end(); ++it)
			withLightInfo.insert(it->MatId);
	}
	EXPECT_EQ(std::set<uint32>({ 0, 1 }), withLightInfo);

	// the lights it depends on: those that reach any level
	CLightmapScene copy = scene;
	CLightmapContext context;
	context.swapScene(copy);
	std::vector<uint32> lights;
	context.receiverLights(table, lights);
	EXPECT_EQ(std::vector<uint32>({ 0, 1, 2, 3 }), lights);
}

TEST_F(CUTLightmapper, TheToolWritesEachLevelOfAMultiLodShape)
{
	const CLightmapScene scene = makeRoom(true, true);
	const std::string scenePath = m_Scratch->dir() + "room.lmscene";
	CLightmapScene(scene).save(scenePath);
	const std::string shapes = m_Scratch->mkdir("shapes");
	const std::string lightmaps = m_Scratch->mkdir("lightmaps");
	std::string output;
	ASSERT_EQ(0, runTool("--lightmap-log --lightmaps \"" + lightmaps + "\" --texture-path \"" + m_TextureDir + "\" \"" + scenePath + "\" \"" + shapes + "\"", output))
	    << output;
	EXPECT_NE(std::string::npos, output.find("LIGHTMAPPED 4 shapes, 0 failed")) << output;

	// the lightmaps and the logs of the lit levels, each named after the node of its level
	EXPECT_TRUE(CFile::fileExists(lightmaps + "r_table_0.tga"));
	EXPECT_TRUE(CFile::fileExists(lightmaps + "r_table_lod1_0.tga"));
	EXPECT_FALSE(CFile::fileExists(lightmaps + "r_table_lod2_0.tga"));
	EXPECT_TRUE(CFile::fileExists(lightmaps + "room_table.txt"));
	EXPECT_TRUE(CFile::fileExists(lightmaps + "room_table_lod1.txt"));
	EXPECT_FALSE(CFile::fileExists(lightmaps + "room_table_lod2.txt"));

	// the shape: a slot per level, as the receiver says, the materials of each level with its lightmaps
	CShapeStream stream;
	{
		CIFile f;
		ASSERT_TRUE(f.open(shapes + "table.shape"));
		stream.serial(f);
	}
	std::unique_ptr<IShape> shape(stream.getShapePointer());
	CMeshMultiLod *multiLod = dynamic_cast<CMeshMultiLod *>(shape.get());
	ASSERT_NE(nullptr, multiLod) << (shape ? shape->getClassName() : std::string("no shape"));
	ASSERT_EQ(3u, multiLod->getNumSlotMesh());
	ASSERT_EQ(3u, multiLod->getNbMaterial());
	for (uint32 l = 0; l < 3; ++l)
	{
		bool coarse = false;
		const CMeshGeom *meshGeom = dynamic_cast<const CMeshGeom *>(multiLod->getSlotMesh(l, coarse));
		ASSERT_NE(nullptr, meshGeom) << l;
		EXPECT_EQ(l == 2, coarse) << l;
		const uint16 format = meshGeom->getVertexBuffer().getVertexFormat();
		if (l < 2)
			EXPECT_NE(0, format & CVertexBuffer::TexCoord1Flag) << l;
		else
			EXPECT_EQ((uint16)NL3D_COARSEMESH_VERTEX_FORMAT_EXPORT, format) << "a coarse mesh keeps the coarse mesh vertex format";
	}
	for (uint32 l = 0; l < 2; ++l)
	{
		const CMaterial &material = multiLod->getMaterial(l);
		ASSERT_EQ(CMaterial::LightMap, material.getShader());
		ASSERT_FALSE(material._LightMaps.empty()) << l;
		for (size_t k = 0; k < material._LightMaps.size(); ++k)
		{
			const CTextureFile *texture = dynamic_cast<const CTextureFile *>((const ITexture *)material._LightMaps[k].Texture);
			ASSERT_NE(nullptr, texture) << l << " " << k;
			EXPECT_EQ(toString("r_%s_%u.tga", s_TableLevels[l], (uint32)k), texture->getFileName());
		}
	}
	EXPECT_TRUE(multiLod->getMaterial(2)._LightMaps.empty());
}

// Geometries whose lightmaps are named alike (a node twice a level, a node of two shapes, names that differ in case or
// spaces only) write the same files: the scene says which, and the tool warns of each with the remedy. A coarse level,
// which has no lightmaps, is no clash.
TEST_F(CUTLightmapper, GeometriesWhoseLightmapsAreNamedAlikeAreSaid)
{
	CLightmapScene scene = makeRoom(true, true);
	const uint32 table = (uint32)scene.Receivers.size() - 1;
	std::vector<CLightmapNameClash> clashes;
	findLightmapNameClashes(scene, clashes);
	EXPECT_TRUE(clashes.empty());

	// the second level's node named as the first's but for its case; the coarse level as the floor; the second wall as
	// the first but for its case and a space
	scene.Receivers[table].Geoms[1].NodeName = "Table";
	ASSERT_EQ(std::string("floor"), scene.Receivers[0].NodeName);
	scene.Receivers[table].Geoms[2].NodeName = "floor";
	ASSERT_EQ(std::string("wall_x"), scene.Receivers[1].Geoms[0].NodeName);
	ASSERT_EQ(std::string("wall_y"), scene.Receivers[2].NodeName);
	scene.Receivers[2].NodeName = "wall X";
	scene.Receivers[2].Geoms[0].NodeName = "wall X";
	findLightmapNameClashes(scene, clashes);
	ASSERT_EQ(2u, clashes.size());
	EXPECT_EQ(std::string("wall_x"), clashes[0].Name);
	ASSERT_EQ(2u, clashes[0].Geoms.size());
	EXPECT_EQ(std::make_pair((uint32)1, (uint32)0), clashes[0].Geoms[0]);
	EXPECT_EQ(std::make_pair((uint32)2, (uint32)0), clashes[0].Geoms[1]);
	EXPECT_EQ(std::string("table"), clashes[1].Name);
	ASSERT_EQ(2u, clashes[1].Geoms.size());
	EXPECT_EQ(std::make_pair(table, (uint32)0), clashes[1].Geoms[0]);
	EXPECT_EQ(std::make_pair(table, (uint32)1), clashes[1].Geoms[1]);
	const std::string text = lightmapNameClashText(scene, clashes[1]);
	EXPECT_NE(std::string::npos, text.find("the lightmaps of 'table' (level 1 of 'table') and 'Table' (level 2 of 'table') are named alike (r_table_<n>.tga)"))
	    << text;
	EXPECT_NE(std::string::npos, text.find("Give each level a node of its own")) << text;
	EXPECT_NE(std::string::npos, lightmapNameClashText(scene, clashes[0]).find("the lightmaps of 'wall_x' and 'wall X' are named alike (r_wall_x_<n>.tga)"))
	    << lightmapNameClashText(scene, clashes[0]);

	// the tool says each
	const std::string scenePath = m_Scratch->dir() + "room.lmscene";
	scene.save(scenePath);
	const std::string shapes = m_Scratch->mkdir("shapes");
	const std::string lightmaps = m_Scratch->mkdir("lightmaps");
	std::string output;
	runTool("--lightmap-log --lightmaps \"" + lightmaps + "\" --texture-path \"" + m_TextureDir + "\" \"" + scenePath + "\" \"" + shapes + "\"", output);
	EXPECT_NE(std::string::npos, output.find("WARNING: " + scenePath + ": " + text + "\n")) << output;
	EXPECT_NE(std::string::npos, output.find("WARNING: " + scenePath + ": the lightmaps of 'wall_x' and 'wall X' are named alike")) << output;
}

TEST_F(CUTLightmapper, TheLevelsKeepTheirVertexProgramsOnManyThreads)
{
	// the levels' mesh builds are copied by the workers too: their vertex programs stay with the calling thread
	CLightmapScene scene = makeRoom(true, true);
	NLMISC::CSmartPtr<IMeshVertexProgram> program = new CMeshVPWindTree();
	CLightmapReceiver &table = scene.Receivers.back();
	table.Geoms[0].MeshBuild.MeshVertexProgram = program;
	table.Geoms[1].MeshBuild.MeshVertexProgram = program;
	ASSERT_EQ(3, program->getRefCount());
	const CCollect reference = calculateAll(scene, defaultOptions(), 1);
	for (uint32 round = 0; round < 10; ++round)
	{
		SCOPED_TRACE(round);
		{
			CLightmapScene copy = scene;
			CLightmapContext context;
			context.swapScene(copy);
			context.setOptions(defaultOptions());
			context.setThreadCount(4);
			context.setResultOrder((round & 1) ? CLightmapContext::ResultsAsFinished : CLightmapContext::ResultsInListOrder);
			ASSERT_TRUE(context.prepare());
			CCollect collect(scene.Receivers.size(), true);
			ASSERT_TRUE(context.calculateAll(collect));
			// ours, the scene's two, the context's scene's two, the results' two
			EXPECT_EQ(7, program->getRefCount());
			const CMeshLightmapper::CReceiverResult &result = collect.Results.back();
			ASSERT_EQ(3u, result.Levels.size());
			EXPECT_EQ(program.getPtr(), result.Levels[0].MeshBuild.MeshVertexProgram.getPtr());
			EXPECT_EQ(program.getPtr(), result.Levels[1].MeshBuild.MeshVertexProgram.getPtr());
			EXPECT_EQ(nullptr, result.Levels[2].MeshBuild.MeshVertexProgram.getPtr());
			EXPECT_EQ(program.getPtr(), context.scene().Receivers.back().Geoms[1].MeshBuild.MeshVertexProgram.getPtr());
			EXPECT_EQ(reference.Bytes, collect.Bytes);
		}
		ASSERT_EQ(3, program->getRefCount());
	}
}

namespace {

/// The sum of the channels of a level's layer of the sun
double sunLight(const CMeshLightmapper::CLevelResult &level)
{
	const CMeshLightmapper::CLayer *layer = sunLayer(level.Layers);
	double sum = 0.0;
	if (layer)
	{
		const CObjectVector<uint8> &pixels = layer->Bitmap.getPixels();
		for (uint32 i = 0; i + 3 < pixels.size(); i += 4)
			sum += (double)pixels[i] + pixels[i + 1] + pixels[i + 2];
	}
	return sum;
}

bool sameLayers(const std::vector<CMeshLightmapper::CLayer> &a, const std::vector<CMeshLightmapper::CLayer> &b)
{
	if (a.size() != b.size())
		return false;
	for (size_t i = 0; i < a.size(); ++i)
	{
		const CObjectVector<uint8> &pa = a[i].Bitmap.getPixels(), &pb = b[i].Bitmap.getPixels();
		if (a[i].TextureName != b[i].TextureName || pa.size() != pb.size() || (pa.size() && memcmp(&pa[0], &pb[0], pa.size()) != 0))
			return false;
	}
	return true;
}

}

TEST_F(CUTLightmapper, ALevelIsCalculatedWithTheShadowFlagsOfItsNode)
{
	// The base of a multi-LOD shape keeps the shadow flags of its last slot; the export plugin calculated each slot with
	// those of its own node
	const CLightmapScene scene = makeRoom(true, true);
	const uint32 table = (uint32)scene.Receivers.size() - 1;
	CLightmapScene baseOff = scene;
	baseOff.Receivers[table].BaseBuild.bCastShadows = false;
	baseOff.Receivers[table].BaseBuild.bRcvShadows = false;
	CLightmapScene firstOff = scene;
	firstOff.Receivers[table].Geoms[0].RcvShadows = false;
	CCollect a = calculateAll(scene, defaultOptions(), 1, true);
	CCollect b = calculateAll(baseOff, defaultOptions(), 1, true);
	CCollect c = calculateAll(firstOff, defaultOptions(), 1, true);
	// the flags of the base change no level
	EXPECT_EQ(a.Bytes[table], b.Bytes[table]);
	// the first level, which no longer receives shadows, takes the sun where the pillar shades it; the second is as it was
	const std::vector<CMeshLightmapper::CLevelResult> &shaded = a.Results[table].Levels, &unshaded = c.Results[table].Levels;
	ASSERT_EQ(3u, shaded.size());
	ASSERT_EQ(3u, unshaded.size());
	EXPECT_GT(sunLight(unshaded[0]), sunLight(shaded[0]) * 1.02);
	EXPECT_TRUE(sameLayers(shaded[1].Layers, unshaded[1].Layers));
}

TEST_F(CUTLightmapper, AReceiverRecordKeepsTheShadowFlagsOfItsGeometries)
{
	// From its version 1; a receiver record of version 0 has none: they are those of its base
	const CLightmapScene scene = makeRoom(true, true);
	CLightmapReceiver recv = scene.Receivers.back();
	recv.BaseBuild.bCastShadows = true;
	recv.BaseBuild.bRcvShadows = false;
	recv.Geoms[2].CastShadows = false;
	NLMISC::CMemStream out(false);
	recv.serial(out);
	std::vector<uint8> bytes(out.buffer(), out.buffer() + out.length());
	{
		// (version 1 keeps them)
		NLMISC::CMemStream in(true);
		in.fill(&bytes[0], (uint32)bytes.size());
		CLightmapReceiver read;
		read.serial(in);
		ASSERT_EQ(3u, read.Geoms.size());
		EXPECT_TRUE(read.Geoms[0].RcvShadows);
		EXPECT_TRUE(read.Geoms[0].CastShadows);
		EXPECT_FALSE(read.Geoms[2].CastShadows);
	}
	ASSERT_EQ(1, bytes[0]);
	bytes[0] = 0;
	bytes.resize(bytes.size() - 2 * recv.Geoms.size());
	NLMISC::CMemStream in(true);
	in.fill(&bytes[0], (uint32)bytes.size());
	CLightmapReceiver old;
	old.serial(in);
	EXPECT_EQ((sint32)bytes.size(), in.getPos());
	ASSERT_EQ(3u, old.Geoms.size());
	for (size_t g = 0; g < old.Geoms.size(); ++g)
	{
		EXPECT_TRUE(old.Geoms[g].CastShadows) << g;
		EXPECT_FALSE(old.Geoms[g].RcvShadows) << g;
	}
}

TEST_F(CUTLightmapper, UnpreparedOrUnknownReceiverFails)
{
	CLightmapScene copy = makeRoom();
	CLightmapContext context;
	context.swapScene(copy);
	CMeshLightmapper::CReceiverResult result;
	context.calculate(0, result);
	EXPECT_EQ(CMeshLightmapper::StatusFailed, result.Status);
	EXPECT_FALSE(result.Error.empty());
	ASSERT_TRUE(context.prepare());
	context.calculate(99, result);
	EXPECT_EQ(CMeshLightmapper::StatusFailed, result.Status);
	EXPECT_FALSE(result.Error.empty());
	context.calculate(0, result);
	EXPECT_EQ(CMeshLightmapper::StatusLit, result.Status);
}

TEST_F(CUTLightmapper, ResultsInListOrderOrAsFinished)
{
	// The floor first in the list and far heavier than the walls (lumels twenty times finer): in the
	// order of the list the walls wait for it, as the receivers are finished they come before it
	CLightmapScene scene = makeRoom();
	scene.Receivers[0].Geoms[0].LumelSizeMul = 0.05f;
	const std::vector<uint32> list = { 0, 1, 2 };
	const CCollect reference = calculateAll(scene, defaultOptions(), 1);
	for (uint32 o = 0; o < 2; ++o)
	{
		const CLightmapContext::TResultOrder order = o == 0 ? CLightmapContext::ResultsInListOrder : CLightmapContext::ResultsAsFinished;
		SCOPED_TRACE(o);
		CLightmapScene copy = scene;
		CLightmapContext context;
		EXPECT_EQ(CLightmapContext::ResultsInListOrder, context.resultOrder());
		context.swapScene(copy);
		context.setOptions(defaultOptions());
		context.setThreadCount(2);
		context.setResultOrder(order);
		EXPECT_EQ(order, context.resultOrder());
		ASSERT_TRUE(context.prepare());
		CRecordProgress record;
		context.setProgressCallback(&record);
		CCollect collect(scene.Receivers.size());
		ASSERT_TRUE(context.calculate(list, collect));
		// the same results, whatever the order they came in
		EXPECT_EQ(reference.Bytes, collect.Bytes);
		if (order == CLightmapContext::ResultsInListOrder)
		{
			EXPECT_EQ(list, collect.Order);
		}
		else
		{
			ASSERT_EQ(3u, collect.Order.size());
			EXPECT_EQ(0u, collect.Order.back()) << "the walls came first";
			std::vector<uint32> came = collect.Order;
			std::sort(came.begin(), came.end());
			EXPECT_EQ(list, came);
		}
		// the receivers done count up one by one as the results come
		uint32 done = 0;
		for (size_t i = 0; i < record.Calls.size(); ++i)
		{
			if (record.Calls[i].Phase != CMeshLightmapper::PhaseCalculate)
				continue;
			EXPECT_GE(record.Calls[i].ReceiversDone, done);
			EXPECT_LE(record.Calls[i].ReceiversDone, done + 1);
			done = record.Calls[i].ReceiversDone;
		}
		EXPECT_EQ(3u, done);
	}
}

TEST_F(CUTLightmapper, ReceiversSharingAVertexProgramOnManyThreads)
{
	// Receivers whose mesh builds share one vertex program, calculated on many threads again and
	// again, in both orders: no worker touches its reference count (a copy of a mesh build would), so
	// it counts exactly the references of the scenes and of the results kept, every result has it,
	// and the results are those of one thread
	CLightmapScene scene;
	scene.ProjectName = "row";
	NLMISC::CSmartPtr<IMeshVertexProgram> program = new CMeshVPWindTree();
	const uint32 tiles = 48;
	for (uint32 i = 0; i < tiles; ++i)
	{
		const float x = (float)i * 0.6f;
		addRoomPart(scene, toString("tile_%u", i), CVector(x, 0, 0), CVector(x + 0.5f, 0, 0), CVector(x + 0.5f, 0.5f, 0), CVector(x, 0.5f, 0));
		scene.Receivers.back().Geoms[0].MeshBuild.MeshVertexProgram = program;
	}
	scene.Lights.push_back(pointLight("lamp", CVector(14.f, 0.25f, 3.f), 0, "", 40.f, CRGBA(255, 255, 255)));
	ASSERT_EQ((sint)(1 + tiles), program->getRefCount());
	const CCollect reference = calculateAll(scene, defaultOptions(), 1);
	ASSERT_EQ((sint)(1 + tiles), program->getRefCount());
	for (uint32 round = 0; round < 40; ++round)
	{
		SCOPED_TRACE(round);
		{
			CLightmapScene copy = scene;
			CLightmapContext context;
			context.swapScene(copy);
			context.setOptions(defaultOptions());
			context.setThreadCount(12);
			context.setResultOrder((round & 1) ? CLightmapContext::ResultsAsFinished : CLightmapContext::ResultsInListOrder);
			ASSERT_TRUE(context.prepare());
			CCollect collect(tiles, true);
			ASSERT_TRUE(context.calculateAll(collect));
			// ours, the scene's, the context's scene's, the results'
			EXPECT_EQ((sint)(1 + 3 * tiles), program->getRefCount());
			for (uint32 i = 0; i < tiles; ++i)
			{
				EXPECT_EQ(program.getPtr(), collect.Results[i].MeshBuild.MeshVertexProgram.getPtr()) << i;
				EXPECT_EQ(program.getPtr(), context.scene().Receivers[i].Geoms[0].MeshBuild.MeshVertexProgram.getPtr()) << i;
			}
			EXPECT_EQ(reference.Bytes, collect.Bytes);
		}
		ASSERT_EQ((sint)(1 + tiles), program->getRefCount());
	}
}

TEST_F(CUTLightmapper, ResultsDependOnTheLightsThatReachTheReceiver)
{
	// A small lamp by the back wall, in the layer of the room's lamp, reaches that wall alone: the
	// scene without it gives the floor and the other wall the same results byte for byte
	CLightmapScene with = makeRoom();
	CLightmapLight byTheWall = pointLight("by_the_wall", CVector(3.5f, 3.9f, 2.5f), 0, "", 0.8f, CRGBA(255, 255, 255));
	byTheWall.rRadiusMin = 0.3f;
	with.Lights.push_back(byTheWall);
	const CLightmapScene without = makeRoom();

	CLightmapScene copy = with;
	CLightmapContext context;
	context.swapScene(copy);
	std::vector<uint32> lights;
	const std::vector<uint32> room = { 0, 1, 2, 3 };
	const std::vector<uint32> roomAndSmall = { 0, 1, 2, 3, 4 };
	context.receiverLights(0, lights);
	EXPECT_EQ(room, lights);
	context.receiverLights(1, lights);
	EXPECT_EQ(room, lights);
	context.receiverLights(2, lights);
	EXPECT_EQ(roomAndSmall, lights);
	context.receiverLights(99, lights);
	EXPECT_TRUE(lights.empty());

	const CCollect a = calculateAll(with, defaultOptions(), 3);
	const CCollect b = calculateAll(without, defaultOptions(), 3);
	EXPECT_EQ(a.Bytes[0], b.Bytes[0]);
	EXPECT_EQ(a.Bytes[1], b.Bytes[1]);
	EXPECT_NE(a.Bytes[2], b.Bytes[2]);

	// Another colour of the small lamp changes the back wall alone too
	CLightmapScene tinted = with;
	tinted.Lights[4].Diffuse = CRGBA(255, 0, 0);
	const CCollect c = calculateAll(tinted, defaultOptions(), 3);
	EXPECT_EQ(a.Bytes[0], c.Bytes[0]);
	EXPECT_EQ(a.Bytes[1], c.Bytes[1]);
	EXPECT_NE(a.Bytes[2], c.Bytes[2]);

	// A light excluded from a receiver by name does not reach it
	CLightmapScene excluded = with;
	excluded.Lights[0].setExclusion.insert("floor");
	CLightmapContext other;
	other.swapScene(excluded);
	other.receiverLights(0, lights);
	EXPECT_EQ(std::vector<uint32>({ 1, 2, 3 }), lights);
	other.receiverLights(1, lights);
	EXPECT_EQ(room, lights);
}

namespace {

/// The scene as its stream writes it (the vertex programs of the receivers included)
std::vector<uint8> sceneBytes(const CLightmapScene &scene)
{
	CLightmapScene copy = scene;
	CMemStream s(false);
	copy.serial(s);
	return std::vector<uint8>(s.buffer(), s.buffer() + s.length());
}

/// The room with a vertex program on each receiver (shared): what a calculate call takes and puts back
CLightmapScene roomWithProgram()
{
	CLightmapScene scene = makeRoom();
	NLMISC::CSmartPtr<IMeshVertexProgram> program = new CMeshVPWindTree();
	for (size_t i = 0; i < scene.Receivers.size(); ++i)
		scene.Receivers[i].Geoms[0].MeshBuild.MeshVertexProgram = program;
	return scene;
}

/// A sink that throws at its n-th result, or calls the context
class CTroubleSink : public CMeshLightmapper::IResultSink
{
public:
	CCollect Collect;
	uint32 ThrowAt;
	CLightmapContext *Context;
	uint32 Calls;
	bool PrepareRefused, SwapRefused;

	CTroubleSink(size_t receivers, uint32 throwAt, CLightmapContext *context)
	    : Collect(receivers)
	    , ThrowAt(throwAt)
	    , Context(context)
	    , Calls(0)
	    , PrepareRefused(true)
	    , SwapRefused(true)
	{
	}
	void receiverDone(CMeshLightmapper::CReceiverResult &result) override
	{
		++Calls;
		if (Calls == ThrowAt)
			throw std::runtime_error("the sink stops");
		if (Context)
		{
			// what would free the raytrace data under the running workers
			PrepareRefused = PrepareRefused && !Context->prepare();
			CLightmapScene other;
			SwapRefused = SwapRefused && !Context->swapScene(other);
			Context->setThreadCount(1);
		}
		Collect.receiverDone(result);
	}
};

/// A progress callback that throws: on a receiver done (on the calling thread), or within the
/// calculation of a receiver (its fraction, before any receiver is done)
class CTroubleProgress : public CMeshLightmapper::IProgressCallback
{
public:
	bool OnReceiverDone;
	explicit CTroubleProgress(bool onReceiverDone)
	    : OnReceiverDone(onReceiverDone)
	{
	}
	void progress(const CMeshLightmapper::CProgress &p) override
	{
		if (p.Phase != CMeshLightmapper::PhaseCalculate)
			return;
		if (OnReceiverDone ? p.ReceiversDone >= 1 : (p.ReceiversDone == 0 && p.Fraction > 0.f))
			throw std::runtime_error("the progress callback stops");
	}
};

/// A context on the room with programs, prepared
void prepareRoom(CLightmapContext &context, uint32 threads)
{
	CLightmapScene scene = roomWithProgram();
	context.swapScene(scene);
	context.setOptions(defaultOptions());
	context.setThreadCount(threads);
	ASSERT_TRUE(context.prepare());
}

/// After a trouble: the scene as it was, the context usable, with the results of an untroubled one
void checkUsable(CLightmapContext &context, const std::vector<uint8> &scene, const CCollect &reference)
{
	EXPECT_TRUE(sceneBytes(context.scene()) == scene);
	context.setProgressCallback(nullptr);
	context.setTestFailure(0, CLightmapContext::TestFailNone);
	CCollect again(context.scene().Receivers.size());
	EXPECT_TRUE(context.calculateAll(again));
	EXPECT_EQ(reference.Bytes, again.Bytes);
}

} // namespace

TEST_F(CUTLightmapper, ASinkThatThrowsLeavesTheContextUsable)
{
	const CCollect reference = calculateAll(roomWithProgram(), defaultOptions());
	const std::vector<uint8> scene = sceneBytes(roomWithProgram());
	for (uint32 threads = 1; threads <= 8; threads += 7)
	{
		for (uint32 o = 0; o < 2; ++o)
		{
			SCOPED_TRACE(threads * 10 + o);
			CLightmapContext context;
			prepareRoom(context, threads);
			context.setResultOrder(o ? CLightmapContext::ResultsAsFinished : CLightmapContext::ResultsInListOrder);
			CTroubleSink sink(3, 2, nullptr);
			bool thrown = false;
			try
			{
				context.calculateAll(sink);
			}
			catch (const std::runtime_error &e)
			{
				thrown = std::string(e.what()) == "the sink stops";
			}
			EXPECT_TRUE(thrown);
			EXPECT_EQ(2u, sink.Calls);
			checkUsable(context, scene, reference);
		}
	}
}

TEST_F(CUTLightmapper, AProgressCallbackThatThrows)
{
	const CCollect reference = calculateAll(roomWithProgram(), defaultOptions());
	const std::vector<uint8> scene = sceneBytes(roomWithProgram());
	for (uint32 threads = 1; threads <= 8; threads += 7)
	{
		SCOPED_TRACE(threads);
		// on a receiver done, on the calling thread: the exception leaves calculate
		{
			CLightmapContext context;
			prepareRoom(context, threads);
			CTroubleProgress callback(true);
			context.setProgressCallback(&callback);
			CCollect collect(3);
			bool thrown = false;
			try
			{
				context.calculateAll(collect);
			}
			catch (const std::runtime_error &e)
			{
				thrown = std::string(e.what()) == "the progress callback stops";
			}
			EXPECT_TRUE(thrown);
			checkUsable(context, scene, reference);
		}
		// within the calculation of a receiver: that receiver fails with the message, the call goes on
		{
			CLightmapContext context;
			prepareRoom(context, threads);
			CTroubleProgress callback(false);
			context.setProgressCallback(&callback);
			CCollect collect(3, true);
			EXPECT_TRUE(context.calculateAll(collect));
			uint32 failed = 0;
			for (uint32 i = 0; i < 3; ++i)
			{
				if (collect.Status[i] != CMeshLightmapper::StatusFailed)
					continue;
				++failed;
				EXPECT_NE(std::string::npos, collect.Results[i].Error.find("the progress callback stops")) << collect.Results[i].Error;
			}
			EXPECT_GE(failed, 1u);
			EXPECT_EQ(3u, (uint32)collect.Order.size());
			checkUsable(context, scene, reference);
		}
	}
}

TEST_F(CUTLightmapper, ASinkThatCallsTheContextIsRefused)
{
	const CCollect reference = calculateAll(roomWithProgram(), defaultOptions());
	const std::vector<uint8> scene = sceneBytes(roomWithProgram());
	for (uint32 threads = 1; threads <= 8; threads += 7)
	{
		SCOPED_TRACE(threads);
		CLightmapContext context;
		prepareRoom(context, threads);
		CTroubleSink sink(3, 0, &context);
		EXPECT_TRUE(context.calculateAll(sink));
		EXPECT_TRUE(sink.PrepareRefused);
		EXPECT_TRUE(sink.SwapRefused);
		EXPECT_EQ(threads, context.threadCount()) << "a setter called from the sink is refused";
		EXPECT_EQ(reference.Bytes, sink.Collect.Bytes);
		EXPECT_TRUE(context.isPrepared());
		checkUsable(context, scene, reference);
	}
}

TEST_F(CUTLightmapper, AReceiverThatThrowsOnItsThreadFails)
{
	const CCollect reference = calculateAll(roomWithProgram(), defaultOptions());
	const std::vector<uint8> scene = sceneBytes(roomWithProgram());
	const CLightmapContext::TTestFailure failures[3] = { CLightmapContext::TestFailException, CLightmapContext::TestFailOutOfMemory,
		CLightmapContext::TestFailOther };
	const char *reasons[3] = { "the test failure of the receiver", "out of memory", "unknown type" };
	for (uint32 threads = 1; threads <= 8; threads += 7)
	{
		for (uint32 f = 0; f < 3; ++f)
		{
			SCOPED_TRACE(threads * 10 + f);
			CLightmapContext context;
			prepareRoom(context, threads);
			context.setTestFailure(1, failures[f]);
			CCollect collect(3, true);
			EXPECT_TRUE(context.calculateAll(collect));
			EXPECT_EQ(CMeshLightmapper::StatusLit, collect.Status[0]);
			EXPECT_EQ(CMeshLightmapper::StatusLit, collect.Status[2]);
			EXPECT_EQ(reference.Bytes[0], collect.Bytes[0]);
			EXPECT_EQ(reference.Bytes[2], collect.Bytes[2]);
			ASSERT_EQ(CMeshLightmapper::StatusFailed, collect.Status[1]);
			const CMeshLightmapper::CReceiverResult &failed = collect.Results[1];
			EXPECT_NE(std::string::npos, failed.Error.find(reasons[f])) << failed.Error;
			EXPECT_EQ("wall_x", failed.NodeName);
			// the geometry as in the scene, as for any failed result, its vertex program with it
			EXPECT_EQ(context.scene().Receivers[1].Geoms[0].MeshBuild.Vertices.size(), failed.MeshBuild.Vertices.size());
			EXPECT_TRUE(failed.MeshBuild.MeshVertexProgram != nullptr);
			// the one-receiver calculation too
			CMeshLightmapper::CReceiverResult alone;
			context.calculate(1, alone);
			EXPECT_EQ(CMeshLightmapper::StatusFailed, alone.Status);
			EXPECT_NE(std::string::npos, alone.Error.find(reasons[f])) << alone.Error;
			checkUsable(context, scene, reference);
		}
	}
}

TEST_F(CUTLightmapper, SceneStreamsRefuseWhatFollowsAndHugeProjectors)
{
	CLightmapScene room = makeRoom(true);
	CMemStream out(false);
	room.serial(out);
	std::vector<uint8> bytes(out.buffer(), out.buffer() + out.length());
	ASSERT_EQ(0, memcmp(&bytes[0], "NLMS", 4));
	ASSERT_EQ(1, bytes[4]);

	// the whole scene reads, from memory and from a file
	{
		CLightmapScene loaded;
		loaded.fromBytes(bytes);
		EXPECT_EQ(room.Receivers.size(), loaded.Receivers.size());
		const std::string path = m_Scratch->dir() + "room.lmscene";
		room.save(path);
		CLightmapScene fromFile;
		fromFile.load(path);
		EXPECT_EQ(room.Receivers.size(), fromFile.Receivers.size());
	}

	// a version 1 scene whose version byte reads 0: its material state follows a version 0 scene
	{
		std::vector<uint8> damaged = bytes;
		damaged[4] = 0;
		CLightmapScene loaded;
		std::string error;
		try
		{
			loaded.fromBytes(damaged);
		}
		catch (const NLMISC::Exception &e)
		{
			error = e.what();
		}
		EXPECT_NE(std::string::npos, error.find("bytes follow the scene")) << error;
		const std::string path = m_Scratch->dir() + "damaged.lmscene";
		{
			COFile f(path);
			f.serialBuffer(&damaged[0], (uint)damaged.size());
		}
		error.clear();
		try
		{
			loaded.load(path);
		}
		catch (const NLMISC::Exception &e)
		{
			error = e.what();
		}
		EXPECT_NE(std::string::npos, error.find("bytes follow the scene")) << error;
		EXPECT_NE(std::string::npos, error.find("damaged.lmscene")) << error;
	}

	// a light whose projector is said to be 70000 x 70000 pixels: refused before anything is made of it
	{
		CLightmapScene one;
		one.ProjectName = "p";
		CLightmapLight light = pointLight("projector", CVector(0, 0, 1), 0, "", 5.f, CRGBA::White);
		light.ProjBitmap.resize(1, 1, CBitmap::RGBA);
		one.Lights.push_back(light);
		CMemStream s(false);
		one.serial(s);
		std::vector<uint8> lb(s.buffer(), s.buffer() + s.length());
		// the projector's width and height follow the light's multiplier: find the 1 x 1 and make it huge
		const uint8 size1[8] = { 1, 0, 0, 0, 1, 0, 0, 0 };
		std::vector<uint8>::iterator at = std::search(lb.begin(), lb.end(), size1, size1 + 8);
		ASSERT_TRUE(at != lb.end());
		const uint32 huge = 70000;
		memcpy(&*at, &huge, 4);
		memcpy(&*at + 4, &huge, 4);
		CLightmapScene loaded;
		std::string error;
		try
		{
			loaded.fromBytes(lb);
		}
		catch (const NLMISC::Exception &e)
		{
			error = e.what();
		}
		EXPECT_NE(std::string::npos, error.find("70000 x 70000")) << error;
		EXPECT_NE(std::string::npos, error.find("'projector'")) << error;
	}
}

/* end of file */
