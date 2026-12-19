/**
 * \file ut_max_shape_build_lod.test.cpp
 * \brief The levels of a multi-LOD shape built from a .max scene: the mesh of each LOD node is in the space of the
 * node that holds the LOD list (MESHBUILD::lodNodeBasis), as the reference exporter plugin builds it, so that the
 * game, which places the shape with the default transform of that node, draws each level where the reference puts
 * it. The basis alone on the in-repository sample and on the test scene of the .max tools (always run); on copies of
 * a plant of the graphics folder with its LOD list set, through the build, the exporter and the glTF route, and on
 * files of the graphics folder against the positions of the reference shapes (NEL_GRAPHICS_DIR). The stream version of
 * the mesh base of a multi-LOD shape; the vertex program of each level, the wind tree program of its own node, through
 * the build and the glTF route.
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
#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/matrix.h>
#include <nel/misc/path.h>
#include <nel/misc/plane.h>
#include <nel/misc/ucstring.h>

#include <nel/3d/mesh.h>
#include <nel/3d/mesh_base.h>
#include <nel/3d/mesh_multi_lod.h>
#include <nel/3d/meshvp_wind_tree.h>
#include <nel/3d/vertex_buffer.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "../3d/pipeline_max_export_shape/max_shape_build.h"
#include "../3d/pipeline_max_export_shape/mesh_build.h"
#include "../3d/pipeline_max_export_shape/interface_build.h"
#include "../3d/pipeline_max_export_shape/scene_lib.h"
#include "../3d/pipeline_max_export_shape/shape_compare.h"
#include "../3d/nel_gltf/mesh_shape_build.h"
#include "../3d/pipeline_max_export_common/max_load.h"
#include "../3d/pipeline_max_export_common/max_scene.h"
#include "../3d/pipeline_max_export_common/physique_skin.h"
#include "../3d/pipeline_max_export_common/node_props.h"
#include "../3d/nel_gltf/gltf_node_props.h"
#include "../3d/nel_gltf/json_value.h"
#include "../3d/nel_gltf/shape_export_bytes.h"
#include "../3d/nel_scene_props/scene_props.h"
#include "../3d/pipeline_max/max_document.h"
#include "../3d/pipeline_max/scene.h"
#include "../3d/pipeline_max/builtin/i_node.h"
#include "../3d/pipeline_max/builtin/node_impl.h"

#include "ut_pipeline_scratch.h"
#include "ut_max_edit_copy.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;
using NLUTPIPELINE::CScratchDir;
using NLUTPIPELINE::editCopy;
using NLUTPIPELINE::SPropEdit;

namespace {

const std::string s_StreetSample = std::string(NEL_REPO_SOURCE) + "nel/samples/3d/cluster_viewer/max/street.max";

std::vector<uint8> readBytes(const std::string &path)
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

void freeLoaded(PMAXLOAD::SLoadedMax &lm)
{
	delete lm.Scene;
	delete lm.Cd;
	delete lm.Dll;
	lm = PMAXLOAD::SLoadedMax();
}

INode *findNode(const PMAXLOAD::SLoadedMax &lm, const std::string &name)
{
	CSceneClassContainer *container = lm.Scene->container();
	for (CStorageContainer::TStorageObjectConstIt it = container->chunks().begin(); it != container->chunks().end(); ++it)
	{
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(it->second);
		if (node && SCENELIB::nodeName(*node) == name)
			return node;
	}
	return NULL;
}

const MAXSHAPE::SBuiltShape *findShape(const MAXSHAPE::SSceneShapes &shapes, const std::string &nodeName)
{
	for (size_t i = 0; i < shapes.Shapes.size(); ++i)
		if (NLMISC::toLowerAscii(shapes.Shapes[i].NodeName) == NLMISC::toLowerAscii(nodeName))
			return &shapes.Shapes[i];
	return NULL;
}

// A plant of the graphics folder (the in-repository sample is of a version of the modelling program whose stored
// layouts the library does not edit): the plant 'PR_S3_amoeba_A' is at the scene root, unturned, and lists its coarse
// LOD node 'PR_S3_amoeba_A_X', which is at the scene root as well, turned 29.5 degrees about z and placed elsewhere;
// both are unscaled. The LOD node is no coarse slot in these scenes (the vertex format of a coarse slot has no
// normals to compare), and the second scene has the list the other way, held by the turned node.
#define LOD_SCENE "stuff/primes_racines/decors/vegetations/pr_s3_amoeba_a.max"
#define LOD_SCENE_PLANT "PR_S3_amoeba_A"
#define LOD_SCENE_COARSE "PR_S3_amoeba_A_X"

struct SLodScene
{
	std::string File; ///< the name of the edited copy
	std::string Why;
	std::string Lister;
	std::string Lod;
	std::vector<SPropEdit> Edits;
};

std::vector<SLodScene> lodScenes()
{
	using NLSCENEPROPS::CPropValue;
	std::vector<SLodScene> scenes(2);
	scenes[0].File = "turned_lod.max";
	scenes[0].Why = "a LOD node turned and placed elsewhere";
	scenes[0].Lister = LOD_SCENE_PLANT;
	scenes[0].Lod = LOD_SCENE_COARSE;
	scenes[0].Edits.push_back(SPropEdit(LOD_SCENE_COARSE, "lod.coarse_mesh", CPropValue::fromBool(false)));
	scenes[1].File = "turned_lister.max";
	scenes[1].Why = "a turned node with the list";
	scenes[1].Lister = LOD_SCENE_COARSE;
	scenes[1].Lod = LOD_SCENE_PLANT;
	scenes[1].Edits.push_back(SPropEdit(LOD_SCENE_PLANT, "lod.names", CPropValue::fromStringList(std::vector<std::string>())));
	scenes[1].Edits.push_back(SPropEdit(LOD_SCENE_COARSE, "lod.names", CPropValue::fromStringList(std::vector<std::string>(1, LOD_SCENE_PLANT))));
	scenes[1].Edits.push_back(SPropEdit(LOD_SCENE_COARSE, "lod.coarse_mesh", CPropValue::fromBool(false)));
	scenes[1].Edits.push_back(SPropEdit(LOD_SCENE_COARSE, "instance.dont_export", CPropValue::fromBool(false)));
	// (the first level is the nearest: the distance orders the levels)
	scenes[1].Edits.push_back(SPropEdit(LOD_SCENE_COARSE, "lod.dist_max", CPropValue::fromFloat(10.f)));
	return scenes;
}

class CUTMaxShapeLodCorpus : public testing::Test
{
protected:
	void SetUp() override
	{
		const char *graphics = getenv("NEL_GRAPHICS_DIR");
		if (!graphics || !*graphics)
			GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
		m_Graphics = NLMISC::CPath::standardizePath(graphics, true);
	}
	void TearDown() override { MAXSHAPE::setDatabaseRoot(""); }
	std::string m_Graphics;
};

// The edited copies of the tests are made as pipeline_max_node_props set makes them: a value the tool refuses (a
// distance below 0, a number for a switch) is refused, with the key, and nothing is written
TEST_F(CUTMaxShapeLodCorpus, AnEditedCopyRefusesAValueTheNodePropertyToolRefuses)
{
	using NLSCENEPROPS::CPropValue;
	CScratchDir scratch("max_shape_build_lod_refused");
	const std::string target = scratch.dir() + "refused.max";
	const CPropValue refused[] = { CPropValue::fromFloat(-1.f), CPropValue::fromInt(10) };
	for (size_t i = 0; i < sizeof(refused) / sizeof(refused[0]); ++i)
	{
		std::string why;
		EXPECT_FALSE(editCopy(m_Graphics + LOD_SCENE, target, std::vector<SPropEdit>(1, SPropEdit(LOD_SCENE_COARSE, "lod.dist_max", refused[i])), why));
		EXPECT_NE(std::string::npos, why.find("lod.dist_max")) << why;
		EXPECT_FALSE(NLMISC::CFile::fileExists(target));
	}
	std::string why;
	EXPECT_TRUE(editCopy(m_Graphics + LOD_SCENE, target, std::vector<SPropEdit>(1, SPropEdit(LOD_SCENE_COARSE, "lod.dist_max", CPropValue::fromFloat(10.f))), why)) << why;
}

/// The vertices of a built geometry, in the order of its vertex buffer
struct SVertices
{
	std::vector<NLMISC::CVector> Positions;
	std::vector<NLMISC::CVector> Normals;
};

bool vertices(const NL3D::IMeshGeom *geom, SVertices &out)
{
	const NL3D::CMeshGeom *mg = dynamic_cast<const NL3D::CMeshGeom *>(geom);
	if (!mg)
		return false;
	const NL3D::CVertexBuffer &vb = mg->getVertexBuffer();
	NL3D::CVertexBufferRead vba;
	vb.lock(vba);
	const bool normals = (vb.getVertexFormat() & NL3D::CVertexBuffer::NormalFlag) != 0;
	for (uint32 i = 0; i < vb.getNumVertices(); ++i)
	{
		out.Positions.push_back(*vba.getVertexCoordPointer(i));
		if (normals)
			out.Normals.push_back(*vba.getNormalCoordPointer(i));
	}
	return true;
}

/// The mesh of a node built as a shape of its own: that of a mesh, the first level of a multi-LOD shape (the mesh of
/// the node with the list)
const NL3D::IMeshGeom *ownMeshOf(const MAXSHAPE::SBuiltShape &shape)
{
	if (NL3D::CMesh *mesh = dynamic_cast<NL3D::CMesh *>((NL3D::IShape *)shape.Shape))
		return &mesh->getMeshGeom();
	if (NL3D::CMeshMultiLod *ml = dynamic_cast<NL3D::CMeshMultiLod *>((NL3D::IShape *)shape.Shape))
	{
		bool coarse = false;
		return ml->getNumSlotMesh() ? ml->getSlotMesh(0, coarse) : NULL;
	}
	return NULL;
}

/// The matrix the game places a shape with: its default position, rotation and scale
NLMISC::CMatrix defaultTransform(NL3D::CMeshBase &mb)
{
	NLMISC::CMatrix scaleTM, rotTM, posTM;
	scaleTM.identity();
	scaleTM.scale(mb.getDefaultScale()->getDefaultValue());
	rotTM.identity();
	rotTM.setRot(mb.getDefaultRotQuat()->getDefaultValue());
	posTM.identity();
	posTM.setPos(mb.getDefaultPos()->getDefaultValue());
	return posTM * rotTM * scaleTM;
}

/// The largest difference between the entries of two matrices
float matrixDistance(const NLMISC::CMatrix &a, const NLMISC::CMatrix &b)
{
	float fa[16], fb[16];
	a.get(fa);
	b.get(fb);
	float d = 0.f;
	for (uint i = 0; i < 16; ++i)
		d = std::max(d, (float)fabs(fa[i] - fb[i]));
	return d;
}

/// Whether each position of a has one of b within tolerance, and each of b one of a; the largest such distance
float setDistance(const std::vector<NLMISC::CVector> &a, const std::vector<NLMISC::CVector> &b)
{
	float worst = 0.f;
	for (int pass = 0; pass < 2; ++pass)
	{
		const std::vector<NLMISC::CVector> &from = pass ? b : a;
		const std::vector<NLMISC::CVector> &to = pass ? a : b;
		for (size_t i = 0; i < from.size(); ++i)
		{
			float best = 1e30f;
			for (size_t k = 0; k < to.size(); ++k)
				best = std::min(best, (from[i] - to[k]).norm());
			worst = std::max(worst, best);
		}
	}
	return worst;
}

} // namespace

// ---------------------------------------------------------------------------------------------
// Scenes made from a plant of the graphics folder (NEL_GRAPHICS_DIR)

// Each level of a LOD node is the LOD node's own mesh (the same node built as a mesh of its own, from the unedited
// scene) through inverse(the default transform of the shape) * the LOD node's local matrix, with its normals turned
// alike: placed by the default transform, the level stands where the scene has the LOD node. The first level is the
// mesh of the node with the list as it is.
TEST_F(CUTMaxShapeLodCorpus, TheLevelsOfLodNodesAreInTheSpaceOfTheNodeWithTheList)
{
	CScratchDir scratch("max_shape_build_lod_levels");
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	PMAXLOAD::SLoadedMax plain;
	ASSERT_TRUE(PMAXLOAD::loadMaxFile(m_Graphics + LOD_SCENE, plain));
	MAXSHAPE::SSceneShapes own;
	MAXSHAPE::SSceneBuildOptions allNodes;
	allNodes.AllGeometryNodes = true;
	MAXSHAPE::buildSceneShapes(plain, allNodes, own);
	const std::vector<SLodScene> scenes = lodScenes();
	for (size_t sc = 0; sc < scenes.size(); ++sc)
	{
		const SLodScene &scene = scenes[sc];
		SCOPED_TRACE(scene.Why);
		const std::string edited = scratch.dir() + scene.File;
		std::string why;
		ASSERT_TRUE(editCopy(m_Graphics + LOD_SCENE, edited, scene.Edits, why)) << why;
		PMAXLOAD::SLoadedMax lods;
		ASSERT_TRUE(PMAXLOAD::loadMaxFile(edited, lods));
		MAXSHAPE::SSceneShapes built;
		MAXSHAPE::buildSceneShapes(lods, MAXSHAPE::SSceneBuildOptions(), built);
		SCENELIB::SNodeTMCache cache;
		cache.SceneRoot = nullptr;
		const MAXSHAPE::SBuiltShape *shape = findShape(built, scene.Lister);
		ASSERT_TRUE(shape) << "no shape of the node with the list";
		ASSERT_EQ(MAXSHAPE::ShapeMultiLod, shape->Class);
		NL3D::CMeshMultiLod *ml = dynamic_cast<NL3D::CMeshMultiLod *>((NL3D::IShape *)shape->Shape);
		ASSERT_TRUE(ml);
		ASSERT_EQ(2u, ml->getNumSlotMesh());
		bool coarse = false;

		// the first level: the mesh of the node with the list, untouched
		{
			const MAXSHAPE::SBuiltShape *alone = findShape(own, scene.Lister);
			ASSERT_TRUE(alone);
			SVertices expected, level;
			ASSERT_TRUE(vertices(ownMeshOf(*alone), expected));
			ASSERT_TRUE(vertices(ml->getSlotMesh(0, coarse), level));
			EXPECT_FALSE(coarse);
			EXPECT_TRUE(expected.Positions == level.Positions) << "the first level moved";
			EXPECT_TRUE(expected.Normals == level.Normals) << "the normals of the first level changed";
		}

		// the level of the LOD node
		const MAXSHAPE::SBuiltShape *alone = findShape(own, scene.Lod);
		ASSERT_TRUE(alone) << "the LOD node built as a mesh of its own";
		SVertices ownMesh, level;
		ASSERT_TRUE(vertices(ownMeshOf(*alone), ownMesh));
		ASSERT_TRUE(vertices(ml->getSlotMesh(1, coarse), level));
		EXPECT_FALSE(coarse);
		INode *lodNode = findNode(lods, scene.Lod);
		ASSERT_TRUE(lodNode);
		NLMISC::CMatrix local;
		MAXSCENE::convertMatrix(local, MAXSCENE::getLocalMatrix(*lodNode, cache));
		const NLMISC::CMatrix toLevel = defaultTransform(*ml).inverted() * local;
		const NLMISC::CMatrix normalsToLevel = toLevel.inverted();
		ASSERT_EQ(ownMesh.Positions.size(), level.Positions.size());
		ASSERT_EQ(ownMesh.Normals.size(), level.Normals.size());
		ASSERT_FALSE(level.Positions.empty());
		float moved = 0.f, worst = 0.f, worstNormal = 0.f;
		for (size_t v = 0; v < level.Positions.size(); ++v)
		{
			const NLMISC::CVector expected = toLevel * ownMesh.Positions[v];
			moved = std::max(moved, (expected - ownMesh.Positions[v]).norm());
			worst = std::max(worst, (expected - level.Positions[v]).norm());
			NLMISC::CPlane plane(ownMesh.Normals[v].x, ownMesh.Normals[v].y, ownMesh.Normals[v].z, 0.f);
			plane = plane * normalsToLevel;
			NLMISC::CVector normal = plane.getNormal();
			normal.normalize();
			worstNormal = std::max(worstNormal, (normal - level.Normals[v]).norm());
		}
		// (the scene is so made that the level is far from the LOD node's own mesh)
		EXPECT_GT(moved, 0.1f);
		EXPECT_LT(worst, 1e-4f) << "a position of the level is not the LOD node's mesh in the space of the node with the list";
		EXPECT_LT(worstNormal, 1e-4f) << "a normal of the level is not turned as its positions are";
		freeLoaded(lods);
	}
	freeLoaded(plain);
}

// The exporter writes the shapes of the scenes as the build in memory makes them, and the glTF route (the converter,
// then the build from its glTF) writes the same bytes
TEST_F(CUTMaxShapeLodCorpus, TheExporterAndTheGltfRouteWriteTheLevelsAlike)
{
	CScratchDir scratch("max_shape_build_lod_routes");
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	const std::vector<SLodScene> scenes = lodScenes();
	for (size_t sc = 0; sc < scenes.size(); ++sc)
	{
		const SLodScene &scene = scenes[sc];
		SCOPED_TRACE(scene.Why);
		const std::string edited = scratch.dir() + scene.File;
		std::string why;
		ASSERT_TRUE(editCopy(m_Graphics + LOD_SCENE, edited, scene.Edits, why)) << why;
		const std::string base = NLMISC::CFile::getFilenameWithoutExtension(scene.File);
		const std::string shapeDir = scratch.mkdir(base + "_shape");
		std::string output;
		ASSERT_EQ(0, NLUTPIPELINE::runProgram(PMB_SHAPE_EXPORTER, "--db \"" + m_Graphics + "\" \"" + edited + "\" \"" + shapeDir + "\"", output)) << output;
		PMAXLOAD::SLoadedMax lm;
		ASSERT_TRUE(PMAXLOAD::loadMaxFile(edited, lm));
		MAXSHAPE::SSceneShapes shapes;
		MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), shapes);
		std::vector<std::string> written;
		NLMISC::CPath::getPathContent(shapeDir, false, false, true, written, nullptr, true);
		EXPECT_EQ(written.size(), shapes.Shapes.size());
		uint multiLod = 0;
		for (size_t i = 0; i < shapes.Shapes.size(); ++i)
		{
			const MAXSHAPE::SBuiltShape &s = shapes.Shapes[i];
			if (s.Class == MAXSHAPE::ShapeMultiLod)
				++multiLod;
			std::vector<uint8> bytes;
			ASSERT_TRUE(NLGLTF::shapeToExportFileBytes(s.Shape, bytes, &why)) << why;
			EXPECT_TRUE(bytes == readBytes(shapeDir + NLMISC::toLowerAscii(s.NodeName) + ".shape")) << s.NodeName << ": the exporter wrote another shape";
		}
		EXPECT_EQ(1u, multiLod);
		freeLoaded(lm);

#ifdef PMB_MESH_EXPORT
		const std::string gltfDir = scratch.mkdir(base + "_gltf");
		output.clear();
		ASSERT_EQ(0, NLUTPIPELINE::runProgram(PMB_GLTF_CONVERTER, "--db \"" + m_Graphics + "\" \"" + edited + "\" \"" + gltfDir + "\"", output)) << output;
		const std::string viaDir = scratch.mkdir(base + "_via_gltf");
		output.clear();
		ASSERT_EQ(0, NLUTPIPELINE::runProgram(PMB_MESH_EXPORT, "-d \"" + viaDir + "\" \"" + gltfDir + base + ".gltf\"", output)) << output;
		// (the build from the glTF writes the outputs of the other processes too)
		std::vector<std::string> via;
		NLMISC::CPath::getPathContent(viaDir, false, false, true, via, nullptr, true);
		uint viaShapes = 0;
		for (size_t i = 0; i < via.size(); ++i)
			if (NLMISC::toLowerAscii(NLMISC::CFile::getExtension(via[i])) == "shape")
				++viaShapes;
		EXPECT_EQ(written.size(), viaShapes);
		for (size_t i = 0; i < written.size(); ++i)
		{
			const std::string name = NLMISC::CFile::getFilename(written[i]);
			EXPECT_TRUE(readBytes(written[i]) == readBytes(viaDir + name)) << name << ": the glTF route wrote another shape than the exporter";
		}
#endif
	}
#ifndef PMB_MESH_EXPORT
	GTEST_SKIP() << "the build from a glTF (mesh_export) is not in this build: the glTF route is not compared";
#endif
}

namespace {

/// A glTF of the converter with its buffer, for reading its accessors
struct SGltfFile
{
	NLGLTF::CJsonValue Json;
	std::vector<uint8> Bin;

	bool load(const std::string &path, std::string &why)
	{
		const std::vector<uint8> text = readBytes(path);
		if (text.empty())
		{
			why = path + ": not read";
			return false;
		}
		if (!Json.parse(std::string((const char *)&text[0], text.size()), &why))
			return false;
		const NLGLTF::CJsonValue *buffers = Json.get("buffers");
		if (!buffers || buffers->size() != 1)
		{
			why = path + ": not one buffer";
			return false;
		}
		Bin = readBytes(NLMISC::CFile::getPath(path) + buffers->at(0)->getString("uri", ""));
		return true;
	}

	/// The floats of an accessor of float components, `comps` per element
	bool floats(sint64 accessor, uint comps, std::vector<float> &out) const
	{
		out.clear();
		const NLGLTF::CJsonValue *accessors = Json.get("accessors");
		const NLGLTF::CJsonValue *views = Json.get("bufferViews");
		if (accessor < 0 || !accessors || !views || (size_t)accessor >= accessors->size())
			return false;
		const NLGLTF::CJsonValue *a = accessors->at((size_t)accessor);
		if (a->getInt("componentType", 0) != 5126)
			return false;
		const NLGLTF::CJsonValue *v = views->at((size_t)a->getInt("bufferView", -1));
		if (!v || v->getInt("byteStride", 0) != 0)
			return false;
		const size_t offset = (size_t)(v->getInt("byteOffset", 0) + a->getInt("byteOffset", 0));
		const size_t count = (size_t)a->getInt("count", 0) * comps;
		if (offset + count * 4 > Bin.size())
			return false;
		out.resize(count);
		if (count)
			memcpy(&out[0], &Bin[offset], count * 4);
		return true;
	}
};

std::vector<NLMISC::CVector> vectors(const std::vector<float> &f)
{
	std::vector<NLMISC::CVector> res;
	for (size_t i = 0; i + 2 < f.size(); i += 3)
		res.push_back(NLMISC::CVector(f[i], f[i + 1], f[i + 2]));
	return res;
}

/// The normal n through a matrix, as the build turns normals (through the inverse, as a plane)
NLMISC::CVector turnedNormal(const NLMISC::CMatrix &m, const NLMISC::CVector &n)
{
	NLMISC::CPlane plane(n.x, n.y, n.z, 0.f);
	plane = plane * m.inverted();
	NLMISC::CVector res = plane.getNormal();
	res.normalize();
	return res;
}

} // namespace

// The build from the glTF takes the exact normals of a primitive (nel_normals) with the count of the primitive's
// POSITION, as every attribute of a primitive has one count: a file whose nel_normals has another count, alone or with
// NORMAL, is refused, with the counts and the reason
TEST_F(CUTMaxShapeLodCorpus, TheExactNormalsOfAPrimitiveHaveTheCountOfItsPositions)
{
#ifdef PMB_MESH_EXPORT
	CScratchDir scratch("max_shape_build_lod_normals");
	const SLodScene scene = lodScenes()[0];
	const std::string edited = scratch.dir() + scene.File;
	std::string why;
	ASSERT_TRUE(editCopy(m_Graphics + LOD_SCENE, edited, scene.Edits, why)) << why;
	const std::string gltfDir = scratch.mkdir("gltf");
	std::string output;
	ASSERT_EQ(0, NLUTPIPELINE::runProgram(PMB_GLTF_CONVERTER, "--db \"" + m_Graphics + "\" \"" + edited + "\" \"" + gltfDir + "\"", output)) << output;
	const std::string base = NLMISC::CFile::getFilenameWithoutExtension(scene.File);
	for (uint withNormal = 0; withNormal < 2; ++withNormal)
	{
		SCOPED_TRACE(withNormal ? "nel_normals and NORMAL of another count" : "nel_normals of another count");
		SGltfFile variant;
		ASSERT_TRUE(variant.load(gltfDir + base + ".gltf", why)) << why;
		// the first primitive of the mesh of the LOD node, which has nel_normals, with one element fewer in them
		const NLGLTF::CJsonValue *nodes = variant.Json.get("nodes");
		const NLGLTF::CJsonValue *meshes = variant.Json.get("meshes");
		const NLGLTF::CJsonValue *accessors = variant.Json.get("accessors");
		ASSERT_TRUE(nodes && meshes && accessors);
		const NLGLTF::CJsonValue *primitive = NULL;
		for (size_t i = 0; i < nodes->size() && !primitive; ++i)
			if (nodes->at(i)->getString("name", "") == scene.Lod && nodes->at(i)->getInt("mesh", -1) >= 0)
				primitive = meshes->at((size_t)nodes->at(i)->getInt("mesh", -1))->get("primitives")->at(0);
		ASSERT_TRUE(primitive && primitive->get("extras") && primitive->get("extras")->get("nel_normals") && primitive->get("attributes"));
		const NLGLTF::CJsonValue *attributes = primitive->get("attributes");
		// (the texture coordinates of the primitive have the count of its positions)
		ASSERT_TRUE(attributes->get("TEXCOORD_0"));
		const sint64 positions = accessors->at((size_t)attributes->getInt("POSITION", -1))->getInt("count", 0);
		ASSERT_GT(positions, 1);
		const_cast<NLGLTF::CJsonValue *>(accessors->at((size_t)primitive->get("extras")->getInt("nel_normals", -1)))->setInt("count", positions - 1);
		if (withNormal)
			const_cast<NLGLTF::CJsonValue *>(accessors->at((size_t)attributes->getInt("NORMAL", -1)))->setInt("count", positions - 1);
		std::string text;
		variant.Json.write(text);
		const std::string file = NLMISC::toString("count%u.gltf", withNormal);
		scratch.write("gltf/" + file, text);
		const std::string outDir = scratch.mkdir(NLMISC::toString("out%u", withNormal));
		output.clear();
		EXPECT_NE(0, NLUTPIPELINE::runProgram(PMB_MESH_EXPORT, "-d \"" + outDir + "\" \"" + gltfDir + file + "\"", output)) << output;
		EXPECT_FALSE(NLMISC::CFile::fileExists(outDir + NLMISC::toLowerAscii(scene.Lister) + ".shape")) << "a shape built with normals of another count than the positions";
		// (the reader refuses the file where it takes the counts, before any shape is built)
		EXPECT_NE(std::string::npos, output.find("the node '" + scene.Lister + "': meshes[")) << output;
		EXPECT_NE(std::string::npos, output.find("the attributes of a primitive have one count")) << output;
		EXPECT_NE(std::string::npos, output.find("Nothing of the file is written")) << output;
		if (!withNormal)
		{
			EXPECT_NE(std::string::npos, output.find("nel_normals")) << output;
			EXPECT_NE(std::string::npos, output.find(NLMISC::toString("has %u elements, and ", (uint)(positions - 1)))) << output;
		}
	}
#else
	GTEST_SKIP() << "the build from a glTF (mesh_export) is not in this build";
#endif
}

// A glTF viewer draws a mesh of the converter's glTF through its node's transform. The viewing tier of the mesh of a
// LOD node (POSITION, NORMAL) is in that node's own space, so the viewer draws it where the game draws the level (the
// level of the direct build placed by the default transform of the shape), and the exact build the file carries for
// the build from it (nel_vertices, and the exact normals in nel_normals) is the level itself. The mesh of the node
// with the list has no nel_normals: its viewing tier is its exact build.
TEST_F(CUTMaxShapeLodCorpus, AViewerOfTheGltfDrawsTheLodNodeWhereTheGameDrawsItsLevel)
{
	CScratchDir scratch("max_shape_build_lod_viewer");
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	const std::vector<SLodScene> scenes = lodScenes();
	for (size_t sc = 0; sc < scenes.size(); ++sc)
	{
		const SLodScene &scene = scenes[sc];
		SCOPED_TRACE(scene.Why);
		const std::string edited = scratch.dir() + scene.File;
		std::string why;
		ASSERT_TRUE(editCopy(m_Graphics + LOD_SCENE, edited, scene.Edits, why)) << why;
		const std::string base = NLMISC::CFile::getFilenameWithoutExtension(scene.File);
		const std::string gltfDir = scratch.mkdir(base + "_gltf");
		std::string output;
		ASSERT_EQ(0, NLUTPIPELINE::runProgram(PMB_GLTF_CONVERTER, "--db \"" + m_Graphics + "\" \"" + edited + "\" \"" + gltfDir + "\"", output)) << output;

		// the level as the direct build makes it, and where the game draws it
		PMAXLOAD::SLoadedMax lm;
		ASSERT_TRUE(PMAXLOAD::loadMaxFile(edited, lm));
		MAXSHAPE::SSceneShapes shapes;
		MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), shapes);
		const MAXSHAPE::SBuiltShape *shape = findShape(shapes, scene.Lister);
		ASSERT_TRUE(shape);
		NL3D::CMeshMultiLod *ml = dynamic_cast<NL3D::CMeshMultiLod *>((NL3D::IShape *)shape->Shape);
		ASSERT_TRUE(ml);
		ASSERT_EQ(2u, ml->getNumSlotMesh());
		bool coarse = false;
		SVertices level;
		ASSERT_TRUE(vertices(ml->getSlotMesh(1, coarse), level));
		const NLMISC::CMatrix placed = defaultTransform(*ml);
		std::vector<NLMISC::CVector> drawnLevel;
		for (size_t v = 0; v < level.Positions.size(); ++v)
			drawnLevel.push_back(placed * level.Positions[v]);
		freeLoaded(lm);

		// the glTF
		SGltfFile gltf;
		ASSERT_TRUE(gltf.load(gltfDir + base + ".gltf", why)) << why;
		const NLGLTF::CJsonValue *nodes = gltf.Json.get("nodes");
		const NLGLTF::CJsonValue *meshes = gltf.Json.get("meshes");
		ASSERT_TRUE(nodes && meshes);
		uint checkedMeshes = 0;
		for (size_t i = 0; i < nodes->size(); ++i)
		{
			const NLGLTF::CJsonValue *node = nodes->at(i);
			const std::string name = node->getString("name", "");
			if ((name != scene.Lod && name != scene.Lister) || node->getInt("mesh", -1) < 0)
				continue;
			const bool lod = name == scene.Lod;
			SCOPED_TRACE(name);
			// (both nodes are at the scene root: the node's transform is its translation, rotation and scale)
			for (size_t k = 0; k < nodes->size(); ++k)
			{
				const NLGLTF::CJsonValue *children = nodes->at(k)->get("children");
				for (size_t c = 0; children && c < children->size(); ++c)
					ASSERT_NE((sint64)i, children->at(c)->asInt()) << "the node is not at the scene root";
			}
			NLMISC::CMatrix nodeTransform;
			{
				const NLGLTF::CJsonValue *t = node->get("translation");
				const NLGLTF::CJsonValue *r = node->get("rotation");
				const NLGLTF::CJsonValue *s = node->get("scale");
				NLMISC::CMatrix scaleTM, rotTM, posTM;
				scaleTM.identity();
				if (s)
					scaleTM.scale(NLMISC::CVector(s->at(0)->asFloat(), s->at(1)->asFloat(), s->at(2)->asFloat()));
				rotTM.identity();
				if (r)
					rotTM.setRot(NLMISC::CQuat(r->at(0)->asFloat(), r->at(1)->asFloat(), r->at(2)->asFloat(), r->at(3)->asFloat()));
				posTM.identity();
				if (t)
					posTM.setPos(NLMISC::CVector(t->at(0)->asFloat(), t->at(1)->asFloat(), t->at(2)->asFloat()));
				nodeTransform = posTM * rotTM * scaleTM;
			}
			const NLGLTF::CJsonValue *mesh = meshes->at((size_t)node->getInt("mesh", -1));
			const NLGLTF::CJsonValue *prims = mesh->get("primitives");
			ASSERT_TRUE(prims && prims->size());
			std::vector<NLMISC::CVector> drawn;
			float worstNormal = 0.f;
			for (size_t p = 0; p < prims->size(); ++p)
			{
				const NLGLTF::CJsonValue *attrs = prims->at(p)->get("attributes");
				const NLGLTF::CJsonValue *pex = prims->at(p)->get("extras");
				ASSERT_TRUE(attrs && pex);
				std::vector<float> pos, norm, exact;
				ASSERT_TRUE(gltf.floats(attrs->getInt("POSITION", -1), 3, pos));
				ASSERT_TRUE(gltf.floats(attrs->getInt("NORMAL", -1), 3, norm));
				const std::vector<NLMISC::CVector> positions = vectors(pos), normals = vectors(norm);
				for (size_t v = 0; v < positions.size(); ++v)
					drawn.push_back(nodeTransform * positions[v]);
				EXPECT_EQ(lod, pex->get("nel_normals") != NULL) << "nel_normals on the mesh of the node with the list, or not on that of the LOD node";
				if (!lod)
					continue;
				ASSERT_TRUE(gltf.floats(pex->getInt("nel_normals", -1), 3, exact));
				const std::vector<NLMISC::CVector> exactNormals = vectors(exact);
				ASSERT_EQ(normals.size(), exactNormals.size());
				// each normal a viewer draws is the exact one where the game draws it
				for (size_t v = 0; v < normals.size(); ++v)
					worstNormal = std::max(worstNormal, (turnedNormal(nodeTransform, normals[v]) - turnedNormal(placed, exactNormals[v])).norm());
			}
			++checkedMeshes;
			if (!lod)
				continue;
			EXPECT_LT(setDistance(drawn, drawnLevel), 1e-4f) << "a viewer does not draw the LOD node where the game draws its level";
			EXPECT_LT(worstNormal, 1e-4f) << "a viewer does not draw the normals of the LOD node as the game draws those of its level";
			// the exact build is the level
			std::vector<float> exactPositions;
			ASSERT_TRUE(gltf.floats(mesh->get("extras")->getInt("nel_vertices", -1), 3, exactPositions));
			EXPECT_LT(setDistance(vectors(exactPositions), level.Positions), 1e-6f) << "the exact build of the LOD node is not the level";
			// (the scene is so made that the exact build drawn through the LOD node's transform is elsewhere)
			std::vector<NLMISC::CVector> exactDrawn = vectors(exactPositions);
			for (size_t v = 0; v < exactDrawn.size(); ++v)
				exactDrawn[v] = nodeTransform * exactDrawn[v];
			EXPECT_GT(setDistance(drawn, exactDrawn), 0.1f);
		}
		EXPECT_EQ(2u, checkedMeshes);
	}
}

// A LOD node in the lists of two nodes. The building of this file has nodes at the scene root placed alike to the bit
// ('chaudiere' and 'brasierchauf') and others placed otherwise ('ambre' and 'fy_smokehouse_canape'): where the two
// nodes with the list give the LOD node the same basis, its one mesh serves both, and both routes build both shapes
// alike; where they give it another, the shape exporter builds the level of each in the space of its own node, and
// the converter, which carries the mesh of a node once (in the space of the first node of the file that lists it and
// gives a shape), says that it does not carry the level for the other, marks that node's slot (nel_lod_not_carried),
// and the build from the glTF refuses that node's shape, with the reason and the remedy, instead of building it
// misplaced; so too for a node a switch of its own keeps out, once the switch is turned in the glTF.
TEST_F(CUTMaxShapeLodCorpus, ALodNodeInTheListsOfTwoNodes)
{
	using NLSCENEPROPS::CPropValue;
	CScratchDir scratch("max_shape_build_lod_shared");
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	const char *const file = "stuff/fyros/decors/constructions/fy_cn_smokehouse.max";
	const char *const sameA = "chaudiere";
	const char *const sameB = "brasierchauf";
	const char *const sameLod = "lumfum";
	const char *const otherA = "ambre";
	const char *const otherB = "fy_smokehouse_canape";
	const char *const otherLod = "lumlucarne";
	std::vector<SPropEdit> edits;
	const char *const listers[4] = { sameA, sameB, otherA, otherB };
	for (uint l = 0; l < 4; ++l)
	{
		edits.push_back(SPropEdit(listers[l], "lod.names", CPropValue::fromStringList(std::vector<std::string>(1, l < 2 ? sameLod : otherLod))));
		edits.push_back(SPropEdit(listers[l], "lod.dist_max", CPropValue::fromFloat(10.f)));
	}
	edits.push_back(SPropEdit(sameLod, "lod.dist_max", CPropValue::fromFloat(20.f)));
	edits.push_back(SPropEdit(otherLod, "lod.dist_max", CPropValue::fromFloat(20.f)));
	const std::string edited = scratch.dir() + "shared.max";
	std::string why;
	ASSERT_TRUE(editCopy(m_Graphics + file, edited, edits, why)) << why;

	// the scene is as said: the same basis to the bit for one LOD node, another for the other
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(PMAXLOAD::loadMaxFile(edited, lm));
	{
		SCENELIB::SNodeTMCache cache;
		cache.SceneRoot = nullptr;
		INode *nodes[6] = { findNode(lm, sameA), findNode(lm, sameB), findNode(lm, sameLod), findNode(lm, otherA), findNode(lm, otherB), findNode(lm, otherLod) };
		for (uint k = 0; k < 6; ++k)
			ASSERT_TRUE(nodes[k]);
		EXPECT_EQ(0.f, matrixDistance(MESHBUILD::lodNodeBasis(*nodes[2], *nodes[0], cache, false).toMatrix(), MESHBUILD::lodNodeBasis(*nodes[2], *nodes[1], cache, false).toMatrix()));
		EXPECT_GT(matrixDistance(MESHBUILD::lodNodeBasis(*nodes[5], *nodes[3], cache, false).toMatrix(), MESHBUILD::lodNodeBasis(*nodes[5], *nodes[4], cache, false).toMatrix()), 1.f);
	}

	// the shape exporter: every shape as the build in memory makes it, each level in the space of its own node
	const std::string shapeDir = scratch.mkdir("shape");
	std::string output;
	ASSERT_EQ(0, NLUTPIPELINE::runProgram(PMB_SHAPE_EXPORTER, "--db \"" + m_Graphics + "\" \"" + edited + "\" \"" + shapeDir + "\"", output)) << output;
	MAXSHAPE::SSceneShapes shapes;
	MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), shapes);
	std::vector<std::vector<NLMISC::CVector>> levels(4);
	for (uint l = 0; l < 4; ++l)
	{
		SCOPED_TRACE(listers[l]);
		const MAXSHAPE::SBuiltShape *shape = findShape(shapes, listers[l]);
		ASSERT_TRUE(shape);
		ASSERT_EQ(MAXSHAPE::ShapeMultiLod, shape->Class);
		NL3D::CMeshMultiLod *ml = dynamic_cast<NL3D::CMeshMultiLod *>((NL3D::IShape *)shape->Shape);
		ASSERT_TRUE(ml);
		ASSERT_EQ(2u, ml->getNumSlotMesh());
		bool coarse = false;
		SVertices level;
		ASSERT_TRUE(vertices(ml->getSlotMesh(1, coarse), level));
		levels[l] = level.Positions;
		std::vector<uint8> bytes;
		ASSERT_TRUE(NLGLTF::shapeToExportFileBytes(shape->Shape, bytes, &why)) << why;
		EXPECT_TRUE(bytes == readBytes(shapeDir + NLMISC::toLowerAscii(shape->NodeName) + ".shape")) << "the exporter wrote another shape";
	}
	EXPECT_TRUE(levels[0] == levels[1]) << "the same basis gives the same level";
	EXPECT_GT(setDistance(levels[2], levels[3]), 1.f) << "the level of each node is in the space of its own node";
	freeLoaded(lm);

	// the converter: the level it cannot carry is said and marked, on the later node of the file of the two
	const std::string gltfDir = scratch.mkdir("gltf");
	output.clear();
	EXPECT_EQ(1, NLUTPIPELINE::runProgram(PMB_GLTF_CONVERTER, "--db \"" + m_Graphics + "\" \"" + edited + "\" \"" + gltfDir + "\"", output)) << output;
	EXPECT_NE(std::string::npos, output.find(std::string("ERROR: node '") + otherLod + "': its level in the shape of '")) << output;
	EXPECT_EQ(std::string::npos, output.find(std::string("ERROR: node '") + sameLod + "'")) << output;
	SGltfFile gltf;
	ASSERT_TRUE(gltf.load(gltfDir + "shared.gltf", why)) << why;
	const NLGLTF::CJsonValue *nodes = gltf.Json.get("nodes");
	ASSERT_TRUE(nodes);
	std::string firstOther, laterOther;
	for (size_t i = 0; i < nodes->size(); ++i)
	{
		const std::string name = nodes->at(i)->getString("name", "");
		const NLGLTF::CJsonValue *notCarried = nodes->at(i)->get("extras") ? nodes->at(i)->get("extras")->get("nel_lod_not_carried") : NULL;
		if (name == otherA || name == otherB)
		{
			if (firstOther.empty())
			{
				firstOther = name;
				EXPECT_FALSE(notCarried) << name << ": the first node that lists the LOD node has its level";
			}
			else
			{
				laterOther = name;
				ASSERT_TRUE(notCarried && notCarried->size() == 1) << name;
				EXPECT_EQ(std::string(otherLod), notCarried->at(0)->asString());
			}
		}
		else if (name == sameA || name == sameB)
			EXPECT_FALSE(notCarried) << name << ": the same basis, its level is carried";
	}
	ASSERT_FALSE(laterOther.empty());
	EXPECT_NE(std::string::npos, output.find("in the shape of '" + laterOther + "' is not carried: it is a LOD node of '" + firstOther + "' too")) << output;

#ifdef PMB_MESH_EXPORT
	// the build from the glTF: every shape the exporter wrote, but the refused one
	const std::string viaDir = scratch.mkdir("via_gltf");
	output.clear();
	EXPECT_NE(0, NLUTPIPELINE::runProgram(PMB_MESH_EXPORT, "-d \"" + viaDir + "\" \"" + gltfDir + "shared.gltf\"", output)) << output;
	EXPECT_NE(std::string::npos, output.find("the shape of the node '" + laterOther + "' is not written: its LOD node '" + otherLod + "' is a LOD node of another node too"))
	    << output;
	EXPECT_NE(std::string::npos, output.find("Build the shape from the .max file, or give each of the two a LOD node of its own")) << output;
	std::vector<std::string> written;
	NLMISC::CPath::getPathContent(shapeDir, false, false, true, written, nullptr, true);
	uint compared = 0;
	for (size_t i = 0; i < written.size(); ++i)
	{
		const std::string name = NLMISC::CFile::getFilename(written[i]);
		if (name == NLMISC::toLowerAscii(laterOther) + ".shape")
		{
			EXPECT_FALSE(NLMISC::CFile::fileExists(viaDir + name)) << name << ": built from the glTF with a level of another node's space";
			continue;
		}
		EXPECT_TRUE(readBytes(written[i]) == readBytes(viaDir + name)) << name << ": the glTF route wrote another shape than the exporter";
		++compared;
	}
	EXPECT_EQ(written.size() - 1, compared);

	// One of the two nodes switched off (flagged not to export), the first of the file and then the later one: the glTF
	// carries it with its LOD list, and the mesh of the LOD node in the space of the other, which gives a shape, whose
	// shape the build from the glTF writes as the exporter does. The slot of the switched-off node is marked whatever its
	// switch says, with a warning, so that once the switch is turned in the glTF its shape is refused as well.
	const std::string inFileOrder[2] = { firstOther, laterOther };
	for (uint off = 0; off < 2; ++off)
	{
		const std::string &switchedOff = inFileOrder[off];
		const std::string &givesShape = inFileOrder[1 - off];
		SCOPED_TRACE(switchedOff + " switched off");
		std::vector<SPropEdit> offEdits = edits;
		offEdits.push_back(SPropEdit(switchedOff, "instance.dont_export", CPropValue::fromBool(true)));
		const std::string offBase = NLMISC::toString("shared_off%u", off);
		const std::string offFile = scratch.dir() + offBase + ".max";
		ASSERT_TRUE(editCopy(m_Graphics + file, offFile, offEdits, why)) << why;
		const std::string offGltf = scratch.mkdir(offBase + "_gltf");
		output.clear();
		EXPECT_EQ(0, NLUTPIPELINE::runProgram(PMB_GLTF_CONVERTER, "--db \"" + m_Graphics + "\" \"" + offFile + "\" \"" + offGltf + "\"", output)) << output;
		EXPECT_NE(std::string::npos,
		    output.find("WARNING: node '" + std::string(otherLod) + "': its level in the shape of '" + switchedOff + "' is not carried: it is a LOD node of '"
		        + givesShape + "' too"))
		    << output;
		EXPECT_EQ(std::string::npos, output.find(std::string("ERROR: node '") + otherLod + "'")) << output;
		SGltfFile offDoc;
		ASSERT_TRUE(offDoc.load(offGltf + offBase + ".gltf", why)) << why;
		const NLGLTF::CJsonValue *offNodes = offDoc.Json.get("nodes");
		ASSERT_TRUE(offNodes);
		NLGLTF::CJsonValue *switchedOffProps = NULL;
		for (size_t i = 0; i < offNodes->size(); ++i)
		{
			const NLGLTF::CJsonValue *extras = offNodes->at(i)->get("extras");
			const NLGLTF::CJsonValue *notCarried = extras ? extras->get("nel_lod_not_carried") : NULL;
			const std::string name = offNodes->at(i)->getString("name", "");
			if (name == switchedOff)
			{
				EXPECT_TRUE(notCarried && notCarried->size() == 1 && notCarried->at(0)->asString() == otherLod) << name << ": the slot of a switched-off node is marked";
				switchedOffProps = const_cast<NLGLTF::CJsonValue *>(extras)->getMutable(NLGLTF::NodePropsMember);
			}
			else if (name == givesShape)
				EXPECT_FALSE(notCarried) << name << ": the node that gives a shape has the level";
		}
		ASSERT_TRUE(switchedOffProps);
		const std::string givesShapeFile = NLMISC::toLowerAscii(givesShape) + ".shape";
		const std::string switchedOffFile = NLMISC::toLowerAscii(switchedOff) + ".shape";
		// built from the glTF as converted
		const std::string asConverted = scratch.mkdir(offBase + "_via_gltf");
		output.clear();
		EXPECT_EQ(0, NLUTPIPELINE::runProgram(PMB_MESH_EXPORT, "-d \"" + asConverted + "\" \"" + offGltf + offBase + ".gltf\"", output)) << output;
		EXPECT_TRUE(readBytes(shapeDir + givesShapeFile) == readBytes(asConverted + givesShapeFile)) << givesShapeFile << ": the glTF route wrote another shape";
		EXPECT_FALSE(NLMISC::CFile::fileExists(asConverted + switchedOffFile));
		// the switch turned in the glTF: that node's shape is refused
		switchedOffProps->setBool("instance.dont_export", false);
		std::string text;
		offDoc.Json.write(text);
		scratch.write(offBase + "_gltf/switched_on.gltf", text);
		const std::string switchedOn = scratch.mkdir(offBase + "_switched_on");
		output.clear();
		EXPECT_NE(0, NLUTPIPELINE::runProgram(PMB_MESH_EXPORT, "-d \"" + switchedOn + "\" \"" + offGltf + "switched_on.gltf\"", output)) << output;
		EXPECT_NE(std::string::npos, output.find("the shape of the node '" + switchedOff + "' is not written: its LOD node '" + otherLod + "' is a LOD node of another node too"))
		    << output;
		EXPECT_FALSE(NLMISC::CFile::fileExists(switchedOn + switchedOffFile)) << "built from the glTF with a level of another node's space";
		EXPECT_TRUE(readBytes(shapeDir + givesShapeFile) == readBytes(switchedOn + givesShapeFile)) << givesShapeFile << ": the glTF route wrote another shape";
	}
#else
	GTEST_SKIP() << "the build from a glTF (mesh_export) is not in this build: the glTF route is not compared";
#endif
}

// The converter writes the layout of the NeL data whose meshes of LOD nodes are in the space of the node with the LOD
// list. A file of an earlier layout has them in their own nodes' space and cannot say whether a LOD node is placed
// otherwise: the build from it writes no multi-LOD shape with a level of a LOD node, and says why and what to do; a
// multi-LOD shape whose LOD nodes give no level is built from such a file as from a file of this layout.
TEST_F(CUTMaxShapeLodCorpus, TheBuildRefusesALodLevelOfAFileOfAnEarlierLayout)
{
#ifdef PMB_MESH_EXPORT
	CScratchDir scratch("max_shape_build_lod_layout");
	const SLodScene scene = lodScenes()[0];
	const std::string edited = scratch.dir() + scene.File;
	std::string why;
	ASSERT_TRUE(editCopy(m_Graphics + LOD_SCENE, edited, scene.Edits, why)) << why;
	const std::string gltfDir = scratch.mkdir("gltf");
	std::string output;
	ASSERT_EQ(0, NLUTPIPELINE::runProgram(PMB_GLTF_CONVERTER, "--db \"" + m_Graphics + "\" \"" + edited + "\" \"" + gltfDir + "\"", output)) << output;
	const std::string base = NLMISC::CFile::getFilenameWithoutExtension(scene.File);
	SGltfFile gltf;
	ASSERT_TRUE(gltf.load(gltfDir + base + ".gltf", why)) << why;
	ASSERT_TRUE(gltf.Json.get("asset") && gltf.Json.get("asset")->get("extras"));
	// (a file saved at tick 0: the layout before the one that says a time)
	EXPECT_EQ(NLGLTF::FileTimeLayout - 1, (int)gltf.Json.get("asset")->get("extras")->getInt("nel_layout", 1));
	EXPECT_EQ(5, NLGLTF::LodLevelsPlacedLayout);
	EXPECT_GE(NLGLTF::NelDataLayout, NLGLTF::LodLevelsPlacedLayout);

	// the file with another layout written into it (next to its buffer), and optionally without the mesh of the LOD node
	struct SVariant
	{
		const char *File;
		int Layout;
		bool WithLodMesh;
	};
	const SVariant variants[] = { { "earlier.gltf", NLGLTF::LodLevelsPlacedLayout - 1, true }, { "earlier_no_lod_mesh.gltf", NLGLTF::LodLevelsPlacedLayout - 1, false },
		{ "this_no_lod_mesh.gltf", NLGLTF::NelDataLayout, false } };
	std::vector<std::vector<uint8>> shapeOf(3);
	for (uint v = 0; v < 3; ++v)
	{
		SCOPED_TRACE(variants[v].File);
		SGltfFile variant;
		ASSERT_TRUE(variant.load(gltfDir + base + ".gltf", why)) << why;
		variant.Json.getMutable("asset")->getMutable("extras")->setInt("nel_layout", variants[v].Layout);
		if (!variants[v].WithLodMesh)
		{
			NLGLTF::CJsonValue *nodes = variant.Json.getMutable("nodes");
			ASSERT_TRUE(nodes);
			bool found = false;
			for (size_t i = 0; i < nodes->size(); ++i)
			{
				const NLGLTF::CJsonValue *node = nodes->at(i);
				if (node->getString("name", "") == scene.Lod && node->get("mesh"))
				{
					const_cast<NLGLTF::CJsonValue *>(node)->getMutable("mesh")->setNull();
					found = true;
				}
			}
			ASSERT_TRUE(found);
		}
		std::string text;
		variant.Json.write(text);
		if (!variants[v].WithLodMesh)
		{
			// a node without a mesh has no "mesh" member, as the converter writes it (a member that is there is an index of
			// the meshes of the file)
			const std::string members[2] = { ",\"mesh\":null", "\"mesh\":null," };
			for (const std::string &member : members)
				for (std::string::size_type at = text.find(member); at != std::string::npos; at = text.find(member))
					text.erase(at, member.size());
			ASSERT_EQ(std::string::npos, text.find("\"mesh\":null")) << "the mesh of the LOD node is taken out of the file";
		}
		scratch.write("gltf/" + std::string(variants[v].File), text);
		const std::string outDir = scratch.mkdir(NLMISC::toString("out%u", v));
		output.clear();
		const int code = NLUTPIPELINE::runProgram(PMB_MESH_EXPORT, "-d \"" + outDir + "\" \"" + gltfDir + variants[v].File + "\"", output);
		const std::string shapePath = outDir + NLMISC::toLowerAscii(scene.Lister) + ".shape";
		if (v == 0)
		{
			EXPECT_NE(0, code) << output;
			EXPECT_FALSE(NLMISC::CFile::fileExists(shapePath)) << "a shape with a level of a LOD node from a file of an earlier layout";
			EXPECT_NE(std::string::npos, output.find("the shape of the node '" + scene.Lister + "' cannot be built (layout): it is a multi-LOD shape with a level of the LOD node '" + scene.Lod + "'"))
			    << output;
			EXPECT_NE(std::string::npos, output.find(NLMISC::toString("the file has the layout %d of the NeL data: it was written before LOD levels were placed", variants[v].Layout)))
			    << output;
			EXPECT_NE(std::string::npos, output.find("Convert the .max file again")) << output;
		}
		else
		{
			EXPECT_EQ(0, code) << output;
			shapeOf[v] = readBytes(shapePath);
			EXPECT_FALSE(shapeOf[v].empty()) << "a multi-LOD shape whose LOD nodes give no level is built";
		}
	}
	EXPECT_TRUE(shapeOf[1] == shapeOf[2]) << "a shape whose LOD nodes give no level is built from a file of an earlier layout as from one of this layout";
#else
	GTEST_SKIP() << "the build from a glTF (mesh_export) is not in this build";
#endif
}

// ---------------------------------------------------------------------------------------------
// The in-repository sample

// The basis alone: a node that is its own node with the list has the identity; with a skinned node with the list, the
// basis is the LOD node's local matrix against its node matrix, the identity at the scene root; the weld of a mesh
// built with a basis maps the mesh back through it (export_mesh.cpp:1118-1122)
TEST(CUTMaxShapeLod, TheBasisOfANodeOfItsOwnOfASkinnedListerAndOfTheWeld)
{
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(PMAXLOAD::loadMaxFile(s_StreetSample, lm));
	SCENELIB::SNodeTMCache cache;
	cache.SceneRoot = nullptr;
	INode *sphere = findNode(lm, "Sphere01");
	INode *portal = findNode(lm, "Portal01");
	ASSERT_TRUE(sphere && portal);
	EXPECT_LT(matrixDistance(NLMISC::CMatrix::Identity, MESHBUILD::lodNodeBasis(*sphere, *sphere, cache, false).toMatrix()), 1e-5f);
	EXPECT_LT(matrixDistance(NLMISC::CMatrix::Identity, MESHBUILD::lodNodeBasis(*portal, *portal, cache, false).toMatrix()), 1e-5f);
	EXPECT_LT(matrixDistance(NLMISC::CMatrix::Identity, MESHBUILD::lodNodeBasis(*portal, *sphere, cache, true).toMatrix()), 1e-5f);
	const MAXSCENE::SPluginMatrix basis = MESHBUILD::lodNodeBasis(*portal, *sphere, cache, false);
	EXPECT_GT(matrixDistance(NLMISC::CMatrix::Identity, basis.toMatrix()), 1.f);
	EXPECT_LT(matrixDistance(IFACEBUILD::interfaceToWorldMat(*portal, cache, false).toMatrix() * basis.toMatrix().inverted(),
	              IFACEBUILD::interfaceToWorldMat(*portal, cache, false, &basis).toMatrix()),
	    1e-4f);
	EXPECT_EQ(0.f, matrixDistance(NLMISC::CMatrix::Identity, IFACEBUILD::interfaceToWorldMat(*portal, cache, true, &basis).toMatrix()));
	freeLoaded(lm);
}

// The node of each slot of a multi-LOD shape, in the order of the slots: the node with the LOD list, then each node of its list
// that gave a mesh. The list of lod_missing_lister names lod_none, which no node of the test scene has, before lod_missing_l1:
// the name that names no node is no slot, the shape has two. A shape that is no multi-LOD shape has none.
TEST(CUTMaxShapeLod, TheBuildSaysTheNodeOfEachSlotOfAMultiLodShape)
{
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(PMAXLOAD::loadMaxFile(PIPELINE_MAX_TEST_SCENE, lm)) << PIPELINE_MAX_TEST_SCENE << ": the test scene is not read";
	INode *lister = findNode(lm, "lod_missing_lister");
	INode *level = findNode(lm, "lod_missing_l1");
	INode *plain = findNode(lm, "poly_box");
	ASSERT_TRUE(lister && level && plain) << "the test scene has no lod_missing_lister, lod_missing_l1 or poly_box";
	MAXSHAPE::SSceneBuildOptions options;
	options.OnlyNodes.push_back(lister);
	options.OnlyNodes.push_back(plain);
	MAXSHAPE::SSceneShapes shapes;
	MAXSHAPE::buildSceneShapes(lm, options, shapes);
	const MAXSHAPE::SBuiltShape *multi = findShape(shapes, "lod_missing_lister");
	ASSERT_TRUE(multi) << "no shape of lod_missing_lister";
	NL3D::CMeshMultiLod *ml = dynamic_cast<NL3D::CMeshMultiLod *>((NL3D::IShape *)multi->Shape);
	ASSERT_TRUE(ml);
	EXPECT_EQ(2u, ml->getNumSlotMesh());
	ASSERT_EQ(2u, multi->LodSlots.size());
	EXPECT_EQ(lister, multi->LodSlots[0]);
	EXPECT_EQ(level, multi->LodSlots[1]) << "the name that names no node is no slot; the node after it is the second";
	const MAXSHAPE::SBuiltShape *single = findShape(shapes, "poly_box");
	ASSERT_TRUE(single) << "no shape of poly_box";
	EXPECT_TRUE(single->LodSlots.empty());
	freeLoaded(lm);
}

// The basis on two cases of the test scene of the .max tools (nel/tools/3d/pipeline_max/test_scene) that the scenes of
// the graphics folder cannot give. The matrices of the nodes are read from the file as the export reads them
// (MESHBUILD::lodNodeBasis of the nodes, and whether the node with the list is skinned asked of its modifiers); the
// expected positions are those of the same level in the shape the reference exporter plugin wrote of that scene (the
// reference export the scene's script makes beside the file, read with shape2obj; it is not in the repository). The
// mesh of each LOD node is a box of 1 x 2 x 3 with its pivot at a corner.
TEST(CUTMaxShapeLod, TheBasisOfTheCasesOfTheTestSceneGivesTheLevelsOfTheReference)
{
	using NLMISC::CVector;
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(PMAXLOAD::loadMaxFile(PIPELINE_MAX_TEST_SCENE, lm)) << PIPELINE_MAX_TEST_SCENE << ": the test scene is not read";
	SCENELIB::SNodeTMCache cache;
	cache.SceneRoot = nullptr;
	const CVector box[8] = { CVector(0, 0, 0), CVector(1, 0, 0), CVector(1, 2, 0), CVector(0, 2, 0), CVector(0, 0, 3), CVector(1, 0, 3), CVector(1, 2, 3),
		CVector(0, 2, 3) };
	struct SCase
	{
		const char *Why;
		const char *Lister;
		const char *Lod;
		bool ListerSkinned;
		CVector Reference[8];
	};
	SCase cases[2];
	// lod_skin_lister, skinned, at (39, 70.5, 1), lists lod_skin_l1, a child of lod_skin_l1_parent (at (0, 40, 0), turned
	// -30 degrees about z): the LOD node is unturned in the world, turned +30 degrees against its parent. The basis of a
	// skinned node with the list: inverse(the LOD node's node matrix) * its local matrix
	cases[0].Why = "a skinned node with the list, a LOD node under a turned parent";
	cases[0].Lister = "lod_skin_lister";
	cases[0].Lod = "lod_skin_l1";
	cases[0].ListerSkinned = true;
	const CVector skinLevel[8] = { CVector(0.133975f, -39.5f, 0), CVector(-0.866026f, -37.7679f, 0), CVector(-1.19209e-07f, -37.2679f, 0), CVector(1, -39, 0),
		CVector(0.133975f, -39.5f, 3), CVector(1, -39, 3), CVector(-1.19209e-07f, -37.2679f, 3), CVector(-0.866026f, -37.7679f, 3) };
	// lod_pdiff_lister, a child of lod_pdiff_parent (at (20, 0, 0), turned -90 degrees about z), at (2, 0, 0) and turned
	// +90 degrees against it (in the world at (20, -2, 0), unturned), lists lod_pdiff_l1, at the scene root at (19, 3, 1),
	// turned -30 degrees: the local matrices of the two give the reference's level, their world matrices do not
	cases[1].Why = "a node with the list and its LOD node under different parents";
	cases[1].Lister = "lod_pdiff_lister";
	cases[1].Lod = "lod_pdiff_l1";
	cases[1].ListerSkinned = false;
	const CVector pdiffLevel[8] = { CVector(3, -17, 1), CVector(4.73205f, -18, 1), CVector(4.23205f, -18.866f, 1), CVector(2.5f, -17.866f, 1), CVector(3, -17, 4),
		CVector(2.5f, -17.866f, 4), CVector(4.23205f, -18.866f, 4), CVector(4.73205f, -18, 4) };
	for (uint v = 0; v < 8; ++v)
	{
		cases[0].Reference[v] = skinLevel[v];
		cases[1].Reference[v] = pdiffLevel[v];
	}
	for (uint c = 0; c < 2; ++c)
	{
		SCOPED_TRACE(cases[c].Why);
		INode *lister = findNode(lm, cases[c].Lister);
		INode *lod = findNode(lm, cases[c].Lod);
		ASSERT_TRUE(lister && lod) << cases[c].Lister << ", " << cases[c].Lod << ": not in the test scene";
		std::vector<CSceneClass *> mods;
		SCENELIB::baseObjectOf(*lister, &mods, nullptr);
		const bool skinned = PHYSIQUESKIN::hasSkinModifier(mods);
		EXPECT_EQ(cases[c].ListerSkinned, skinned);
		const MAXSCENE::SPluginMatrix basis = MESHBUILD::lodNodeBasis(*lod, *lister, cache, skinned);
		std::vector<CVector> level, reference(cases[c].Reference, cases[c].Reference + 8);
		for (uint v = 0; v < 8; ++v)
			level.push_back(MAXSCENE::pluginTransformPoint(basis, box[v]));
		EXPECT_LT(setDistance(level, reference), 1e-4f) << "the level is not the reference's";
		if (c != 1)
			continue;
		// (with the world matrix of the node with the list in place of its local one, the second case misses)
		CVector worldScale, worldPos;
		NLMISC::CQuat worldRot;
		MAXSCENE::decompMatrix(worldScale, worldRot, worldPos, MAXSCENE::getNodeTM(lister, cache));
		const MAXSCENE::SPluginMatrix world = MESHBUILD::lodNodeBasis(MAXSCENE::getLocalMatrix(*lod, cache), MAXSCENE::getNodeTM(lod, cache), worldScale,
		    worldRot, worldPos, false);
		std::vector<CVector> worldLevel;
		for (uint v = 0; v < 8; ++v)
			worldLevel.push_back(MAXSCENE::pluginTransformPoint(world, box[v]));
		EXPECT_GT(setDistance(worldLevel, reference), 1.f);
	}
	freeLoaded(lm);
}

// ---------------------------------------------------------------------------------------------
// Files of the graphics folder (NEL_GRAPHICS_DIR): the second level of a multi-LOD shape against the positions of the
// same level of the shape the reference exporter plugin wrote (the shapes of the client), as the vertex buffer of the
// slot holds them

namespace {

struct SReferenceLevel
{
	const char *File; ///< relative to the graphics folder
	const char *Shape; ///< the node with the LOD list
	const char *Why;
	const float *Positions;
	uint Count;
};

// clang-format off
// A LOD node turned 90 degrees about x against the node with the list
const float s_FoS2ArbragrelotLevel1[] = {
	-14.4556f, -1.06525e-06f, 24.0386f, -14.4556f, -1.06525e-06f, 6.14913f, -5.23412f, -1.06525e-06f, 6.02645f,
	-0.00961745f, -13.0415f, 6.06442f, -0.00961781f, -4.21496f, 6.11799f, -0.00961685f, -13.0415f, 24.0386f,
	3.94418f, -1.06525e-06f, 5.90435f, 11.4791f, -1.06525e-06f, 5.8041f, 11.4791f, -1.06525e-06f, 24.0386f,
	-5.61431f, -1.06525e-06f, -3.41741f, 4.8399f, -1.06525e-06f, -3.41741f, -0.00961816f, 5.10651f, 6.17456f,
	-0.00961792f, 14.1899f, 24.0386f, -0.00961804f, -6.06573f, -3.4174f, -0.00961852f, 4.80948f, -3.4174f,
	-0.00961852f, 14.1899f, 6.2297f };
// A LOD node scaled otherwise than the node with the list, which is scaled
const float s_FoS3FougereLevel1[] = {
	-3.10194f, -0.101458f, 3.37622f, -3.10194f, -0.101458f, -0.233544f, 2.31249f, -0.101458f, 3.37622f,
	2.31249f, -0.101458f, -0.233544f, -0.136721f, -2.59619f, 3.37622f, -0.136721f, -2.5962f, -0.233544f,
	-0.136721f, 2.26046f, 3.37622f, -0.136721f, 2.26046f, -0.233544f };
// A LOD node mirrored (the scale -1, -1, -1), with the faces of the reference's winding
const float s_PrS3CokamoolCLevel1[] = {
	0.119542f, -0.0753772f, -0.0306177f, -0.234366f, 0.0334169f, -0.0531114f, 0.119588f, 0.0671384f, -0.0313655f };
// LOD nodes whose rotation and non-uniform scale do not commute
const float s_JuS3BambooLevel1[] = {
	-0.229728f, -2.35812f, -0.780058f, -0.229728f, 1.97268f, -0.780058f, -0.229728f, 1.97268f, 5.97727f,
	-0.229728f, -2.35812f, 5.97727f, -2.43538f, -3.42727e-07f, -0.780058f, 2.06864f, -3.42727e-07f, -0.780058f,
	2.06864f, 5.96046e-08f, 5.97727f, -2.43538f, 5.96046e-08f, 5.97727f };
const float s_FyS2CoconutsBLevel1[] = {
	-0.0196553f, -3.88225f, -0.529706f, -0.0196553f, 5.68328f, -0.529706f, -0.0196553f, 5.68328f, 13.0948f,
	-0.0196553f, -3.88225f, 13.0948f, -5.44564f, -2.26525f, 6.28255f, 6.78545f, -2.26525f, 6.28255f,
	6.78545f, 0.395467f, 13.0948f, -5.44564f, -1.01026f, -0.529706f, -5.44564f, 0.395466f, 13.0948f,
	6.78545f, -1.01026f, -0.529706f };
const float s_PrS2MycotreeALevel1[] = {
	-0.886915f, -1.06815f, -0.0992066f, 0.0703008f, 0.817689f, 0.135481f, 1.75944f, 0.667696f, 0.107607f };
const float s_PrS3CokamoolBLevel1[] = {
	0.396859f, -0.0448535f, -0.056758f, -0.164246f, 0.153105f, -0.0509816f, -0.166945f, -0.0847917f, -0.0509664f };

const SReferenceLevel s_PlacedLevels[] = {
	{ "stuff/jungle/decors/vegetations/fo_s2_arbragrelot.max", "FO_S2_arbragrelot", "rotation", s_FoS2ArbragrelotLevel1, sizeof(s_FoS2ArbragrelotLevel1) / sizeof(float) / 3 },
	{ "stuff/jungle/decors/vegetations/fo_s3_fougere.max", "FO_S3_fougere", "scale", s_FoS3FougereLevel1, sizeof(s_FoS3FougereLevel1) / sizeof(float) / 3 },
	{ "stuff/primes_racines/decors/vegetations/pr_s3_cokamool_c.max", "PR_S3_cokamool_C", "mirror", s_PrS3CokamoolCLevel1, sizeof(s_PrS3CokamoolCLevel1) / sizeof(float) / 3 },
};
const SReferenceLevel s_NonCommutingLevels[] = {
	{ "stuff/jungle/decors/vegetations/ju_s3_bamboo.max", "JU_S3_bamboo", "120 degrees, a scale along x", s_JuS3BambooLevel1, sizeof(s_JuS3BambooLevel1) / sizeof(float) / 3 },
	{ "stuff/fyros/decors/vegetations/fy_s2_coconuts_b.max", "FY_S2_coconuts_B", "120 degrees, a scale along x", s_FyS2CoconutsBLevel1, sizeof(s_FyS2CoconutsBLevel1) / sizeof(float) / 3 },
	{ "stuff/primes_racines/decors/vegetations/pr_s2_mycotree_a.max", "PR_S2_mycotree_A", "a flattened triangle", s_PrS2MycotreeALevel1, sizeof(s_PrS2MycotreeALevel1) / sizeof(float) / 3 },
	{ "stuff/primes_racines/decors/vegetations/pr_s3_cokamool_b.max", "PR_S3_cokamool_B", "90 degrees, three scales", s_PrS3CokamoolBLevel1, sizeof(s_PrS3CokamoolBLevel1) / sizeof(float) / 3 },
};
// clang-format on

void expectAtReference(const std::string &graphics, const SReferenceLevel &ref)
{
	SCOPED_TRACE(std::string(ref.File) + " (" + ref.Why + ")");
	MAXSHAPE::setDatabaseRoot(graphics);
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(PMAXLOAD::loadMaxFile(graphics + ref.File, lm));
	MAXSHAPE::SSceneShapes shapes;
	MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), shapes);
	const MAXSHAPE::SBuiltShape *shape = findShape(shapes, ref.Shape);
	ASSERT_TRUE(shape);
	NL3D::CMeshMultiLod *ml = dynamic_cast<NL3D::CMeshMultiLod *>((NL3D::IShape *)shape->Shape);
	ASSERT_TRUE(ml);
	ASSERT_EQ(2u, ml->getNumSlotMesh());
	bool coarse = false;
	SVertices level;
	ASSERT_TRUE(vertices(ml->getSlotMesh(1, coarse), level));
	std::vector<NLMISC::CVector> reference;
	for (uint i = 0; i < ref.Count; ++i)
		reference.push_back(NLMISC::CVector(ref.Positions[i * 3], ref.Positions[i * 3 + 1], ref.Positions[i * 3 + 2]));
	EXPECT_LT(setDistance(level.Positions, reference), 0.002f) << "the level is not where the reference shape has it";
	freeLoaded(lm);
}

} // namespace

TEST_F(CUTMaxShapeLodCorpus, LevelsOfTurnedScaledAndMirroredLodNodesAreAtTheReference)
{
	for (size_t i = 0; i < sizeof(s_PlacedLevels) / sizeof(s_PlacedLevels[0]); ++i)
		expectAtReference(m_Graphics, s_PlacedLevels[i]);
}

// The level of a LOD node whose rotation and non-uniform scale do not commute: the basis takes the LOD node's local
// matrix, which MAXMATH::composePRS composes as the modelling program does, the scale first (with the rotation first,
// such a level is off by the difference between the two orders).
TEST_F(CUTMaxShapeLodCorpus, LevelsOfLodNodesWhoseRotationAndScaleDoNotCommuteAreAtTheReference)
{
	for (size_t i = 0; i < sizeof(s_NonCommutingLevels) / sizeof(s_NonCommutingLevels[0]); ++i)
		expectAtReference(m_Graphics, s_NonCommutingLevels[i]);
}

namespace {

// clang-format off
// The distinct positions of the second level of the pontoon tr_ponton-flat01_village_d of a lacustre brick, each coordinate
// as its 32 bits, as the reference shape holds them
const uint32 s_PontonFlat01Level1[][3] = {
	{ 0x403d6a8fu, 0x40a6508du, 0xbed434e5u }, { 0x403d6ab5u, 0xc0d34915u, 0xbed434e4u }, { 0x405c2e6eu, 0x40a6508du, 0xbed434e5u },
	{ 0x405c2e94u, 0xc0d34919u, 0xbed434e4u }, { 0x407fffd4u, 0x40c93ffbu, 0xbef7a397u }, { 0x407fffd4u, 0x40c93ffcu, 0xbf489e9cu },
	{ 0x407fffd4u, 0xc0f6c007u, 0xbef7a397u }, { 0x407fffd4u, 0xc0f6c007u, 0xbf489e9cu }, { 0xb7340000u, 0x40c93ffbu, 0xbef7a397u },
	{ 0xb7340000u, 0x40c93ffcu, 0xbf489e9du }, { 0xb7340000u, 0xc0f6c009u, 0xbef7a397u }, { 0xb7340000u, 0xc0f6c009u, 0xbf489e9cu },
	{ 0xc03d6b09u, 0xc0d34915u, 0xbed434e4u }, { 0xc03d6b2fu, 0x40a6508eu, 0xbed434e5u }, { 0xc05c2ee9u, 0xc0d34913u, 0xbed434e4u },
	{ 0xc05c2f0fu, 0x40a65090u, 0xbed434e5u }, { 0xc0800018u, 0x40c93ffbu, 0xbef7a397u }, { 0xc0800018u, 0x40c93ffcu, 0xbf489e9cu },
	{ 0xc0800018u, 0xc0f6c009u, 0xbef7a397u }, { 0xc0800018u, 0xc0f6c009u, 0xbf489e9cu },
};
// clang-format on

// The distinct positions of a level, each coordinate as its 32 bits
std::set<std::vector<uint32>> positionBits(const std::vector<NLMISC::CVector> &positions)
{
	std::set<std::vector<uint32>> bits;
	for (size_t i = 0; i < positions.size(); ++i)
	{
		std::vector<uint32> b(3);
		memcpy(&b[0], &positions[i].x, 4);
		memcpy(&b[1], &positions[i].y, 4);
		memcpy(&b[2], &positions[i].z, 4);
		bits.insert(b);
	}
	return bits;
}

} // namespace

// The basis of a level and the export space of its mesh are made with the products and the inverse of the export
// plugin's 32-bit build (MAXSCENE::SPluginMatrix: each entry of a product the sum of its three products in double,
// rounded once, and the diagonal of the matrix of a quaternion so too), as are its vertices: the second level of a
// pontoon of a lacustre brick, which NeL's own float arithmetic puts up to 4e-6 off, has the positions of the reference
// shape to the bit.
TEST_F(CUTMaxShapeLodCorpus, TheBasisOfALevelIsMadeAsThePluginMakesIt)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(PMAXLOAD::loadMaxFile(m_Graphics + "landscape/ligo/lacustre/max/zonematerial-converted-village_d.max", lm));
	MAXSHAPE::SSceneShapes shapes;
	MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), shapes);
	const MAXSHAPE::SBuiltShape *shape = findShape(shapes, "tr_ponton-flat01_village_d");
	ASSERT_TRUE(shape);
	NL3D::CMeshMultiLod *ml = dynamic_cast<NL3D::CMeshMultiLod *>((NL3D::IShape *)shape->Shape);
	ASSERT_TRUE(ml);
	ASSERT_EQ(2u, ml->getNumSlotMesh());
	bool coarse = false;
	SVertices level;
	ASSERT_TRUE(vertices(ml->getSlotMesh(1, coarse), level));
	std::set<std::vector<uint32>> reference;
	for (size_t i = 0; i < sizeof(s_PontonFlat01Level1) / sizeof(s_PontonFlat01Level1[0]); ++i)
		reference.insert(std::vector<uint32>(s_PontonFlat01Level1[i], s_PontonFlat01Level1[i] + 3));
	EXPECT_TRUE(positionBits(level.Positions) == reference) << "the positions of the level are not those of the reference shape to the bit";
	freeLoaded(lm);
}

namespace {

// clang-format off
// The distinct positions of the first level of the lamp tr_lampiote_arche_saucisse_02_village_d of a lacustre brick, each
// coordinate as its 32 bits, as the reference shape holds them
const uint32 s_LampioteArche02Level0[][3] = {
	{ 0x4150ef3fu, 0x41ba180du, 0x3e0f6ec1u }, { 0x41510236u, 0xc1ba46a2u, 0x3e0f6ec1u }, { 0x41515e98u, 0x41ba0fbbu, 0xbdd485b6u },
	{ 0x41517021u, 0xc1ba3a72u, 0xbdd485b6u }, { 0x4153982cu, 0xc1b74d70u, 0x3e0f6ec1u }, { 0x4153d14du, 0xc1b77df2u, 0xbdd485b6u },
	{ 0x4153edc8u, 0x41b737cdu, 0x3e0f6ec1u }, { 0x41542004u, 0x41b76a2eu, 0xbdd485b6u }, { 0x41557aceu, 0x41bc6813u, 0x3e0f6ec1u },
	{ 0x41558d63u, 0x41bc308eu, 0xbdd485b6u }, { 0x4155dd88u, 0xc1bc6ca0u, 0x3e0f6ec1u }, { 0x4155e852u, 0xc1bc3498u, 0xbdd485b6u },
	{ 0x415663e0u, 0x41b9afb0u, 0x3ea244efu }, { 0x415663e0u, 0x41b9afb0u, 0xbea244deu }, { 0x415664e1u, 0xc1b9add0u, 0x3ea244efu },
	{ 0x415664e1u, 0xc1b9add0u, 0xbea244deu }, { 0x4159c1ffu, 0xc1b7c728u, 0xbdd485b6u }, { 0x415a02c8u, 0x41b7e841u, 0xbdd485b6u },
	{ 0x415a0c98u, 0xc1b79cfeu, 0x3e0f6ec1u }, { 0x415a5316u, 0x41b7c0ccu, 0x3e0f6ec1u }, { 0x415ae498u, 0x41badbb9u, 0xbdd485b6u },
	{ 0x415b0ca5u, 0xc1bab0e8u, 0xbdd485b6u }, { 0x415b4876u, 0x41baf5b7u, 0x3e0f6ec1u }, { 0x415b73e4u, 0xc1bac75au, 0x3e0f6ec1u },
	{ 0x41d3aa3cu, 0xbb4ca000u, 0x3e0f6ec1u }, { 0x41d3e286u, 0xbb3ce000u, 0xbdd485b6u }, { 0x41d58c3cu, 0x3ea75680u, 0x3e0f6ec1u },
	{ 0x41d597f4u, 0xbea86800u, 0x3e0f6ec1u }, { 0x41d59e19u, 0x3e99fdc0u, 0xbdd485b6u }, { 0x41d5a8e2u, 0xbe9afc00u, 0xbdd485b6u },
	{ 0x41d66c46u, 0xb8f00000u, 0x3ea244efu }, { 0x41d66c46u, 0xb8f00000u, 0xbea244deu }, { 0x41d8769au, 0x3e412280u, 0xbdd485b6u },
	{ 0x41d87d45u, 0xbe3cc780u, 0xbdd485b6u }, { 0x41d8a3dau, 0x3e51e080u, 0x3e0f6ec1u }, { 0x41d8ab19u, 0xbe4d2000u, 0x3e0f6ec1u },
	{ 0xc1510464u, 0xc1ba3820u, 0x3e0f6ec1u }, { 0xc1510696u, 0x41ba4691u, 0x3e0f6ec1u }, { 0xc15172b8u, 0xc1ba2ce8u, 0xbdd485b6u },
	{ 0xc1517486u, 0x41ba3a62u, 0xbdd485b6u }, { 0xc1539c8au, 0x41b74d5fu, 0x3e0f6ec1u }, { 0xc153b4ceu, 0xc1b744d4u, 0x3e0f6ec1u },
	{ 0xc153d5aeu, 0x41b77de0u, 0xbdd485b6u }, { 0xc153ec42u, 0xc1b775d2u, 0xbdd485b6u }, { 0xc155cc52u, 0xc1bc68e4u, 0x3e0f6ec1u },
	{ 0xc155d912u, 0xc1bc30f4u, 0xbdd485b6u }, { 0xc155e1e6u, 0x41bc6c8eu, 0x3e0f6ec1u }, { 0xc155ecb2u, 0x41bc3486u, 0xbdd485b6u },
	{ 0xc1566942u, 0x41b9adbfu, 0x3ea244efu }, { 0xc1566942u, 0x41b9adbfu, 0xbea244deu }, { 0xc1566c30u, 0xc1b9ab5cu, 0x3ea244efu },
	{ 0xc1566c30u, 0xc1b9ab5cu, 0xbea244deu }, { 0xc159c65eu, 0x41b7c717u, 0xbdd485b6u }, { 0xc159da24u, 0xc1b7cc4cu, 0xbdd485b6u },
	{ 0xc15a10f8u, 0x41b79cecu, 0x3e0f6ec1u }, { 0xc15a2636u, 0xc1b7a2cau, 0x3e0f6ec1u }, { 0xc15b0abau, 0xc1bab8d0u, 0xbdd485b6u },
	{ 0xc15b1106u, 0x41bab0d6u, 0xbdd485b6u }, { 0xc15b712cu, 0xc1bad028u, 0x3e0f6ec1u }, { 0xc15b7846u, 0x41bac748u, 0x3e0f6ec1u },
	{ 0xc1d3aa34u, 0x3b260000u, 0x3e0f6ec1u }, { 0xc1d3e27eu, 0x3b164000u, 0xbdd485b6u }, { 0xc1d58c34u, 0xbea7a3c0u, 0x3e0f6ec1u },
	{ 0xc1d597eeu, 0x3ea81ac0u, 0x3e0f6ec1u }, { 0xc1d59e12u, 0xbe9a4b40u, 0xbdd485b6u }, { 0xc1d5a8dcu, 0x3e9aae40u, 0xbdd485b6u },
	{ 0xc1d66c40u, 0xb9f90000u, 0x3ea244efu }, { 0xc1d66c40u, 0xb9f90000u, 0xbea244deu }, { 0xc1d87692u, 0xbe41bd00u, 0xbdd485b6u },
	{ 0xc1d87d3cu, 0x3e3c2d00u, 0xbdd485b6u }, { 0xc1d8a3d2u, 0xbe527b80u, 0x3e0f6ec1u }, { 0xc1d8ab10u, 0x3e4c8580u, 0x3e0f6ec1u },
};
// clang-format on

} // namespace

// The first level of a multi-LOD shape, the mesh of the node with the list, is built in the basis the plugin makes of the
// node's own local matrix, inverse(local) * local in its arithmetic (MESHBUILD::listerBasis), which is not the identity:
// the first level of a lamp of a lacustre brick, at (130.8, 235.2, 4.1) in the world, has the positions of the reference
// shape to the bit, where the mesh alone puts 72 of them a float step off in z.
TEST_F(CUTMaxShapeLodCorpus, TheFirstLevelIsInTheBasisThePluginMakesOfItsOwnNode)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(PMAXLOAD::loadMaxFile(m_Graphics + "landscape/ligo/lacustre/max/zonematerial-converted-village_d.max", lm));
	MAXSHAPE::SSceneShapes shapes;
	MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), shapes);
	const MAXSHAPE::SBuiltShape *shape = findShape(shapes, "tr_lampiote_arche_saucisse_02_village_d");
	ASSERT_TRUE(shape);
	NL3D::CMeshMultiLod *ml = dynamic_cast<NL3D::CMeshMultiLod *>((NL3D::IShape *)shape->Shape);
	ASSERT_TRUE(ml);
	bool coarse = false;
	SVertices level;
	ASSERT_TRUE(vertices(ml->getSlotMesh(0, coarse), level));
	std::set<std::vector<uint32>> reference;
	for (size_t i = 0; i < sizeof(s_LampioteArche02Level0) / sizeof(s_LampioteArche02Level0[0]); ++i)
		reference.insert(std::vector<uint32>(s_LampioteArche02Level0[i], s_LampioteArche02Level0[i] + 3));
	EXPECT_TRUE(positionBits(level.Positions) == reference) << "the positions of the first level are not those of the reference shape to the bit";
	freeLoaded(lm);
}

// ---------------------------------------------------------------------------------------------
// The stream versions a multi-LOD shape is written with

// The shape tools write a multi-LOD shape with the stream versions of the reference export, as they write the other
// classes of mesh: its mesh base of version 10 (the export plugin of 2004 wrote 9, which holds the same fields), read back
// from its bytes after the version of the class. The bytes load, and the shape they give is written to the same bytes
// again.
TEST_F(CUTMaxShapeLodCorpus, AMultiLodShapeIsWrittenWithTheMeshBaseOfTheReference)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(PMAXLOAD::loadMaxFile(m_Graphics + LOD_SCENE, lm));
	MAXSHAPE::SSceneShapes shapes;
	MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), shapes);
	const MAXSHAPE::SBuiltShape *shape = findShape(shapes, LOD_SCENE_PLANT);
	ASSERT_TRUE(shape);
	ASSERT_EQ(MAXSHAPE::ShapeMultiLod, shape->Class);
	std::vector<uint8> bytes;
	std::string why;
	ASSERT_TRUE(NLGLTF::shapeToExportFileBytes(shape->Shape, bytes, &why)) << why;
	freeLoaded(lm);
	// "SHAP", the id of the shape (8 bytes), the length and the characters of the name of the class, the version of the
	// class, then that of its mesh base (IStream::serialVersion: one byte for a version below 255)
	const std::string name = "CMeshMultiLod";
	ASSERT_GT(bytes.size(), 16 + name.size() + 2);
	EXPECT_EQ(0, memcmp(&bytes[0], "SHAP", 4));
	uint32 length = 0;
	memcpy(&length, &bytes[12], 4);
	ASSERT_EQ(name.size(), (size_t)length);
	EXPECT_EQ(name, std::string((const char *)&bytes[16], length));
	EXPECT_EQ(0, (int)bytes[16 + length]) << "the version of the class";
	EXPECT_EQ(10, (int)bytes[16 + length + 1]) << "the version of the mesh base";
	CScratchDir scratch("max_shape_build_lod_mesh_base");
	const std::string path = scratch.write("multi_lod.shape", std::string(bytes.begin(), bytes.end()));
	NL3D::IShape *loaded = SHAPECOMPARE::loadShapeFile(path);
	ASSERT_TRUE(dynamic_cast<NL3D::CMeshMultiLod *>(loaded)) << "the bytes do not load";
	std::vector<uint8> again;
	EXPECT_TRUE(NLGLTF::shapeToExportFileBytes(loaded, again, &why)) << why;
	EXPECT_TRUE(again == bytes) << "the shape loaded from the bytes is written to other bytes";
	delete loaded;
}

// ---------------------------------------------------------------------------------------------
// The wind tree vertex program (NLGLTF::nodeVertexProgram): what the reference exporter plugin builds of the vertex
// program and the wind tree properties of a node at the end of buildMeshInterface

namespace {

/// The properties of a node, as a test stores them
class CStoredProps : public NLSCENEPROPS::INodePropSource
{
public:
	void store(NLSCENEPROPS::TNodeProp prop, const NLSCENEPROPS::CPropValue &value) { m_Values[prop] = value; }
	virtual bool stored(NLSCENEPROPS::TNodeProp prop, NLSCENEPROPS::CPropValue &value) const
	{
		std::map<NLSCENEPROPS::TNodeProp, NLSCENEPROPS::CPropValue>::const_iterator it = m_Values.find(prop);
		if (it == m_Values.end())
			return false;
		value = it->second;
		return true;
	}

private:
	std::map<NLSCENEPROPS::TNodeProp, NLSCENEPROPS::CPropValue> m_Values;
};

/// The values of a wind tree program
struct SWindTree
{
	float Frequency[3], FrequencyWindFactor[3], PowerXY[3], PowerZ[3], Bias[3];
	bool Specular;
};

/// The program the plugin builds of the tick counts of the three levels and the two scales: a count over 100 times its
/// scale, a bias over 100 from -2 to 2, in double and rounded to float once
SWindTree windTreeOf(const sint32 frequency[3], const sint32 windFactor[3], const sint32 distXY[3], const sint32 distZ[3], const sint32 bias[3],
    float frequencyScale, float distanceScale, bool specular)
{
	SWindTree w;
	for (uint i = 0; i < 3; ++i)
	{
		w.Frequency[i] = (float)(frequency[i] / 100.0 * frequencyScale);
		w.FrequencyWindFactor[i] = (float)(windFactor[i] / 100.0 * frequencyScale);
		w.PowerXY[i] = (float)(distXY[i] / 100.0 * distanceScale);
		w.PowerZ[i] = (float)(distZ[i] / 100.0 * distanceScale);
		w.Bias[i] = (float)(bias[i] / 100.0 * 4.0 - 2.0);
	}
	w.Specular = specular;
	return w;
}

void expectWindTree(const NL3D::IMeshVertexProgram *program, const SWindTree &expected)
{
	const NL3D::CMeshVPWindTree *windTree = dynamic_cast<const NL3D::CMeshVPWindTree *>(program);
	ASSERT_TRUE(windTree) << "no wind tree program";
	for (uint i = 0; i < 3; ++i)
	{
		SCOPED_TRACE(NLMISC::toString("level %u of the program", i));
		EXPECT_EQ(expected.Frequency[i], windTree->Frequency[i]);
		EXPECT_EQ(expected.FrequencyWindFactor[i], windTree->FrequencyWindFactor[i]);
		EXPECT_EQ(expected.PowerXY[i], windTree->PowerXY[i]);
		EXPECT_EQ(expected.PowerZ[i], windTree->PowerZ[i]);
		EXPECT_EQ(expected.Bias[i], windTree->Bias[i]);
	}
	EXPECT_EQ(expected.Specular, windTree->SpecularLighting);
}

/// The vertex program of a level of a multi-LOD shape that is a plain mesh (NULL: none)
const NL3D::IMeshVertexProgram *levelProgram(NL3D::CMeshMultiLod &ml, uint slot)
{
	bool coarse = false;
	const NL3D::CMeshGeom *geom = dynamic_cast<const NL3D::CMeshGeom *>(ml.getSlotMesh(slot, coarse));
	return geom ? (const NL3D::IMeshVertexProgram *)geom->getMeshVertexProgram() : NULL;
}

/// The plant of LOD_SCENE with the program on its LOD node alone, which is no coarse slot: other scales, some levels set
/// and the others at the defaults (the LOD node stores no wind tree entry), the specular lighting on; the node with the
/// list without a program
std::vector<SPropEdit> windLevelEdits()
{
	using NLSCENEPROPS::CPropValue;
	std::vector<SPropEdit> edits;
	edits.push_back(SPropEdit(LOD_SCENE_PLANT, "vertex_program.type", CPropValue::fromInt(0)));
	edits.push_back(SPropEdit(LOD_SCENE_COARSE, "lod.coarse_mesh", CPropValue::fromBool(false)));
	edits.push_back(SPropEdit(LOD_SCENE_COARSE, "vertex_program.type", CPropValue::fromInt(1)));
	edits.push_back(SPropEdit(LOD_SCENE_COARSE, "wind_tree.frequency_scale", CPropValue::fromFloat(1.5f)));
	edits.push_back(SPropEdit(LOD_SCENE_COARSE, "wind_tree.distance_scale", CPropValue::fromFloat(4.f)));
	edits.push_back(SPropEdit(LOD_SCENE_COARSE, "wind_tree.frequency.0", CPropValue::fromInt(33)));
	edits.push_back(SPropEdit(LOD_SCENE_COARSE, "wind_tree.frequency_wind_factor.2", CPropValue::fromInt(7)));
	edits.push_back(SPropEdit(LOD_SCENE_COARSE, "wind_tree.distance_xy.1", CPropValue::fromInt(9)));
	edits.push_back(SPropEdit(LOD_SCENE_COARSE, "wind_tree.distance_z.0", CPropValue::fromInt(3)));
	edits.push_back(SPropEdit(LOD_SCENE_COARSE, "wind_tree.bias.0", CPropValue::fromInt(37)));
	edits.push_back(SPropEdit(LOD_SCENE_COARSE, "wind_tree.specular", CPropValue::fromBool(true)));
	return edits;
}

/// The program of the LOD node of windLevelEdits, with its bias of the first level
SWindTree windLevelProgram(sint32 bias0)
{
	const sint32 frequency[3] = { 33, 0, 0 }, windFactor[3] = { 0, 0, 7 }, distXY[3] = { 50, 9, 0 }, distZ[3] = { 3, 0, 0 }, bias[3] = { bias0, 50, 50 };
	return windTreeOf(frequency, windFactor, distXY, distZ, bias, 1.5f, 4.f, true);
}

/// The node of a glTF of that name
NLGLTF::CJsonValue *gltfNode(NLGLTF::CJsonValue &json, const std::string &name)
{
	NLGLTF::CJsonValue *nodes = json.getMutable("nodes");
	for (size_t i = 0; nodes && i < nodes->size(); ++i)
		if (nodes->at(i)->getString("name", "") == name)
			return const_cast<NLGLTF::CJsonValue *>(nodes->at(i));
	return NULL;
}

} // namespace

// The program of a node: none for the program 0; the wind tree for 1, with the defaults of the plugin for what the node
// does not store (a frequency of 10 ticks and a distance in XY of 50 on the first level, the biases in the middle); none for
// a node whose material takes the program of its shader; none for another number, which the plugin stops on, and the
// problem says so
TEST(CUTMaxShapeLod, TheVertexProgramOfANodeIsItsWindTreeOrNone)
{
	using NLSCENEPROPS::CPropValue;
	CStoredProps props;
	std::string problem = "before";
	EXPECT_TRUE(NLGLTF::nodeVertexProgram(props, false, &problem) == NULL) << "a node that stores nothing has the program 0";
	EXPECT_TRUE(problem.empty());
	props.store(NLSCENEPROPS::VertexProgram, CPropValue::fromInt(1));
	NLMISC::CSmartPtr<NL3D::IMeshVertexProgram> program = NLGLTF::nodeVertexProgram(props, false, &problem);
	EXPECT_TRUE(problem.empty());
	const sint32 frequency[3] = { 10, 0, 0 }, none[3] = { 0, 0, 0 }, distXY[3] = { 50, 0, 0 }, bias[3] = { 50, 50, 50 };
	expectWindTree(program, windTreeOf(frequency, none, distXY, none, bias, 2.f, 2.f, false));
	EXPECT_TRUE(NLGLTF::nodeVertexProgram(props, true, &problem) == NULL) << "the program of a material's shader takes the place of the node's";
	EXPECT_TRUE(problem.empty());
	props.store(NLSCENEPROPS::VertexProgram, CPropValue::fromInt(2));
	EXPECT_TRUE(NLGLTF::nodeVertexProgram(props, false, &problem) == NULL);
	EXPECT_NE(std::string::npos, problem.find("its vertex program (vertex_program.type) is 2, which is no program")) << problem;
}

// The wind tree node of the test scene of the .max tools (wind_a: the program 1, the scales 3 and 4, every level set, the
// specular lighting on) has the program of its properties on its mesh
TEST(CUTMaxShapeLod, TheWindTreeNodeOfTheTestSceneHasTheProgramOfItsProperties)
{
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(PMAXLOAD::loadMaxFile(PIPELINE_MAX_TEST_SCENE, lm)) << PIPELINE_MAX_TEST_SCENE << ": the test scene is not read";
	INode *wind = findNode(lm, "wind_a");
	ASSERT_TRUE(wind) << "the test scene has no wind_a";
	MAXSHAPE::SSceneBuildOptions options;
	options.OnlyNodes.push_back(wind);
	MAXSHAPE::SSceneShapes shapes;
	MAXSHAPE::buildSceneShapes(lm, options, shapes);
	const MAXSHAPE::SBuiltShape *shape = findShape(shapes, "wind_a");
	ASSERT_TRUE(shape) << "no shape of wind_a";
	NL3D::CMesh *mesh = dynamic_cast<NL3D::CMesh *>((NL3D::IShape *)shape->Shape);
	ASSERT_TRUE(mesh);
	// (the entries the script of the test scene writes on the node)
	const sint32 frequency[3] = { 20, 10, 5 }, windFactor[3] = { 1, 2, 3 }, distXY[3] = { 60, 40, 30 }, distZ[3] = { 10, 20, 30 }, bias[3] = { 40, 45, 55 };
	expectWindTree(mesh->getMeshGeom().getMeshVertexProgram(), windTreeOf(frequency, windFactor, distXY, distZ, bias, 3.f, 4.f, true));
	EXPECT_TRUE((mesh->getMeshGeom().getVertexBuffer().getVertexFormat() & NL3D::CVertexBuffer::PrimaryColorFlag) != 0)
	    << "the mesh of a wind tree has no vertex colors, which weigh the levels of the program";
	freeLoaded(lm);
}

// Each level of a multi-LOD shape has the program of its own node: the plant has the wind tree of its properties on its
// first level and none on the level of its LOD node (whose program is 0); with the program on the LOD node alone, the
// first level has none and the second the LOD node's own
TEST_F(CUTMaxShapeLodCorpus, EachLevelHasTheWindTreeProgramOfItsNode)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	{
		SCOPED_TRACE("the plant as it is");
		PMAXLOAD::SLoadedMax lm;
		ASSERT_TRUE(PMAXLOAD::loadMaxFile(m_Graphics + LOD_SCENE, lm));
		MAXSHAPE::SSceneShapes shapes;
		MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), shapes);
		const MAXSHAPE::SBuiltShape *shape = findShape(shapes, LOD_SCENE_PLANT);
		ASSERT_TRUE(shape);
		NL3D::CMeshMultiLod *ml = dynamic_cast<NL3D::CMeshMultiLod *>((NL3D::IShape *)shape->Shape);
		ASSERT_TRUE(ml);
		ASSERT_EQ(2u, ml->getNumSlotMesh());
		// (the properties the file stores on the plant)
		const sint32 frequency[3] = { 10, 52, 20 }, windFactor[3] = { 10, 5, 20 }, distXY[3] = { 11, 11, 11 }, distZ[3] = { 0, 1, 15 }, bias[3] = { 100, 100, 90 };
		expectWindTree(levelProgram(*ml, 0), windTreeOf(frequency, windFactor, distXY, distZ, bias, 2.f, 2.f, false));
		// the bias of 90 ticks is 1.6 in the reference export of the plant: taken in single precision, 0.9 * 4 - 2 is 1.5999999
		const NL3D::CMeshVPWindTree *windTree = dynamic_cast<const NL3D::CMeshVPWindTree *>(levelProgram(*ml, 0));
		ASSERT_TRUE(windTree);
		EXPECT_EQ(1.6f, windTree->Bias[2]);
		EXPECT_TRUE(levelProgram(*ml, 1) == NULL) << "the level of the LOD node, whose program is 0, has a program";
		freeLoaded(lm);
	}
	{
		SCOPED_TRACE("the program on the LOD node alone");
		CScratchDir scratch("max_shape_build_lod_wind");
		const std::string edited = scratch.dir() + "wind_levels.max";
		std::string why;
		ASSERT_TRUE(editCopy(m_Graphics + LOD_SCENE, edited, windLevelEdits(), why)) << why;
		PMAXLOAD::SLoadedMax lm;
		ASSERT_TRUE(PMAXLOAD::loadMaxFile(edited, lm));
		MAXSHAPE::SSceneShapes shapes;
		MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), shapes);
		const MAXSHAPE::SBuiltShape *shape = findShape(shapes, LOD_SCENE_PLANT);
		ASSERT_TRUE(shape);
		NL3D::CMeshMultiLod *ml = dynamic_cast<NL3D::CMeshMultiLod *>((NL3D::IShape *)shape->Shape);
		ASSERT_TRUE(ml);
		ASSERT_EQ(2u, ml->getNumSlotMesh());
		EXPECT_TRUE(levelProgram(*ml, 0) == NULL) << "the first level has a program, and its node's program is 0";
		expectWindTree(levelProgram(*ml, 1), windLevelProgram(37));
		freeLoaded(lm);
	}
}

// The build from a glTF of the converter gives each level the program of its node as the build of the .max file does,
// from the properties the node stores: the shape is the exporter's, byte for byte; a wind tree property changed in the
// glTF changes the program as the same change in the .max file does; the program itself changed in the glTF is refused (the
// vertex colors of the mesh, which it decides, are in the data of the conversion); and a file of a layout before the
// properties were read (the third) gives no shape of a node with a program, where it gives the others
TEST_F(CUTMaxShapeLodCorpus, TheGltfRouteGivesEachLevelTheProgramOfItsNode)
{
#ifdef PMB_MESH_EXPORT
	CScratchDir scratch("max_shape_build_lod_wind_gltf");
	std::string why, output;
	const std::string edited = scratch.dir() + "wind_levels.max";
	ASSERT_TRUE(editCopy(m_Graphics + LOD_SCENE, edited, windLevelEdits(), why)) << why;
	const std::string shapeName = NLMISC::toLowerAscii(std::string(LOD_SCENE_PLANT)) + ".shape";
	const std::string direct = scratch.mkdir("direct");
	ASSERT_EQ(0, NLUTPIPELINE::runProgram(PMB_SHAPE_EXPORTER, "--db \"" + m_Graphics + "\" \"" + edited + "\" \"" + direct + "\"", output)) << output;
	const std::vector<uint8> directBytes = readBytes(direct + shapeName);
	ASSERT_FALSE(directBytes.empty());
	const std::string gltfDir = scratch.mkdir("gltf");
	output.clear();
	ASSERT_EQ(0, NLUTPIPELINE::runProgram(PMB_GLTF_CONVERTER, "--db \"" + m_Graphics + "\" \"" + edited + "\" \"" + gltfDir + "\"", output)) << output;

	/// The shape the build writes of a variant of the glTF (empty when none), with its output and the path of the shape
	struct SVariant
	{
		static std::vector<uint8> build(CScratchDir &scratch, const std::string &gltfDir, const std::string &file, const std::string &shapeName, int &code,
		    std::string &output, std::string *path = NULL)
		{
			const std::string outDir = scratch.mkdir(NLMISC::CFile::getFilenameWithoutExtension(file) + "_out");
			output.clear();
			code = NLUTPIPELINE::runProgram(PMB_MESH_EXPORT, "-d \"" + outDir + "\" \"" + gltfDir + file + "\"", output);
			if (path)
				*path = outDir + shapeName;
			return readBytes(outDir + shapeName);
		}
	};
	int code = 0;
	EXPECT_TRUE(SVariant::build(scratch, gltfDir, "wind_levels.gltf", shapeName, code, output) == directBytes) << "the glTF route wrote another shape";
	EXPECT_EQ(0, code) << output;

	// a wind tree property of the LOD node changed in the glTF: built, as the .max file with the same change
	{
		SCOPED_TRACE("wind_tree.bias.0 of the LOD node changed in the glTF");
		SGltfFile variant;
		ASSERT_TRUE(variant.load(gltfDir + "wind_levels.gltf", why)) << why;
		NLGLTF::CJsonValue *lod = gltfNode(variant.Json, LOD_SCENE_COARSE);
		ASSERT_TRUE(lod && lod->getMutable("extras") && lod->getMutable("extras")->getMutable(NLGLTF::NodePropsMember));
		lod->getMutable("extras")->getMutable(NLGLTF::NodePropsMember)->setInt("wind_tree.bias.0", 75);
		std::string text;
		variant.Json.write(text);
		scratch.write("gltf/bias_changed.gltf", text);
		const std::vector<uint8> built = SVariant::build(scratch, gltfDir, "bias_changed.gltf", shapeName, code, output);
		EXPECT_EQ(0, code) << output;
		std::vector<SPropEdit> edits = windLevelEdits();
		edits.push_back(SPropEdit(LOD_SCENE_COARSE, "wind_tree.bias.0", NLSCENEPROPS::CPropValue::fromInt(75)));
		const std::string edited75 = scratch.dir() + "wind_levels_75.max";
		ASSERT_TRUE(editCopy(m_Graphics + LOD_SCENE, edited75, edits, why)) << why;
		const std::string direct75 = scratch.mkdir("direct75");
		output.clear();
		ASSERT_EQ(0, NLUTPIPELINE::runProgram(PMB_SHAPE_EXPORTER, "--db \"" + m_Graphics + "\" \"" + edited75 + "\" \"" + direct75 + "\"", output)) << output;
		EXPECT_FALSE(built == directBytes) << "the changed property changed nothing";
		EXPECT_TRUE(built == readBytes(direct75 + shapeName)) << "the build from the changed glTF is not the export of the .max file with the same change";
	}

	// the program of the node with the list changed in the glTF: refused, with the property
	{
		SCOPED_TRACE("vertex_program.type of the node with the list changed in the glTF");
		SGltfFile variant;
		ASSERT_TRUE(variant.load(gltfDir + "wind_levels.gltf", why)) << why;
		NLGLTF::CJsonValue *plant = gltfNode(variant.Json, LOD_SCENE_PLANT);
		ASSERT_TRUE(plant && plant->getMutable("extras") && plant->getMutable("extras")->getMutable(NLGLTF::NodePropsMember));
		plant->getMutable("extras")->getMutable(NLGLTF::NodePropsMember)->setInt("vertex_program.type", 1);
		std::string text;
		variant.Json.write(text);
		scratch.write("gltf/program_changed.gltf", text);
		EXPECT_TRUE(SVariant::build(scratch, gltfDir, "program_changed.gltf", shapeName, code, output).empty()) << "a shape with a changed program";
		EXPECT_NE(0, code) << output;
		EXPECT_NE(std::string::npos, output.find("the NeL property 'vertex_program.type' of the node '" LOD_SCENE_PLANT "' was 0 when the file was converted and is 1 now"))
		    << output;
	}

	// files of the layouts 2 and 4 of the plant as it is (its program on the node with the list), without the mesh of the LOD
	// node (a file of a layout before the fifth gives no level of a LOD node): the layout 4 reads the properties and gives the
	// shape of the .max file, the layout 2 does not and gives none
	{
		const std::string plain = scratch.mkdir("plain_gltf");
		output.clear();
		ASSERT_EQ(0, NLUTPIPELINE::runProgram(PMB_GLTF_CONVERTER, "--db \"" + m_Graphics + "\" \"" + m_Graphics + LOD_SCENE + "\" \"" + plain + "\"", output)) << output;
		const std::string plainName = NLMISC::CFile::getFilenameWithoutExtension(LOD_SCENE) + ".gltf";
		std::vector<uint8> layoutShape[2];
		for (int layout = 2; layout <= 4; layout += 2)
		{
			SCOPED_TRACE(NLMISC::toString("the layout %d", layout));
			SGltfFile variant;
			ASSERT_TRUE(variant.load(plain + plainName, why)) << why;
			variant.Json.getMutable("asset")->getMutable("extras")->setInt("nel_layout", layout);
			NLGLTF::CJsonValue *lod = gltfNode(variant.Json, LOD_SCENE_COARSE);
			ASSERT_TRUE(lod && lod->get("mesh"));
			lod->getMutable("mesh")->setNull();
			std::string text;
			variant.Json.write(text);
			// (a node without a mesh has no "mesh" member, as the converter writes it)
			const std::string members[2] = { ",\"mesh\":null", "\"mesh\":null," };
			for (const std::string &member : members)
				for (std::string::size_type at = text.find(member); at != std::string::npos; at = text.find(member))
					text.erase(at, member.size());
			const std::string file = NLMISC::toString("layout%d.gltf", layout);
			scratch.write("plain_gltf/" + file, text);
			std::string path;
			layoutShape[layout / 2 - 1] = SVariant::build(scratch, plain, file, shapeName, code, output, &path);
			if (layout == 2)
			{
				EXPECT_NE(0, code) << output;
				EXPECT_TRUE(layoutShape[0].empty()) << "a shape without the program of its node from a file of the layout 2";
				EXPECT_NE(std::string::npos, output.find("the shape of the node '" LOD_SCENE_PLANT "' cannot be built (layout): its NeL properties give its mesh a "
				                                         "vertex program (vertex_program.type is 1), and the file has the layout 2 of the NeL data"))
				    << output;
			}
			else
			{
				EXPECT_EQ(0, code) << output;
				ASSERT_FALSE(layoutShape[1].empty());
				NL3D::IShape *loaded = SHAPECOMPARE::loadShapeFile(path);
				NL3D::CMeshMultiLod *ml = dynamic_cast<NL3D::CMeshMultiLod *>(loaded);
				ASSERT_TRUE(ml) << path;
				const sint32 frequency[3] = { 10, 52, 20 }, windFactor[3] = { 10, 5, 20 }, distXY[3] = { 11, 11, 11 }, distZ[3] = { 0, 1, 15 },
				             bias[3] = { 100, 100, 90 };
				expectWindTree(levelProgram(*ml, 0), windTreeOf(frequency, windFactor, distXY, distZ, bias, 2.f, 2.f, false));
				delete loaded;
			}
		}
	}
#else
	GTEST_SKIP() << "the build from a glTF (mesh_export) is not in this build";
#endif
}

/* end of file */
