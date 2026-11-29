/**
 * \file ut_mesh_utils_scene.test.cpp
 * \brief The import / build / export steps of mesh_utils on small models written by the test (OBJ,
 * glTF, STL): material binding and its report, the NeL sidecar of a model (its name, its materials
 * and node properties, its errors), unnamed and duplicate names, node transforms, the written files,
 * and the extension list of the importer.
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
#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/mem_stream.h>
#include <nel/misc/path.h>

#include <nel/3d/material.h>
#include <nel/3d/mesh.h>
#include <nel/3d/register_3d.h>
#include <nel/3d/scene.h>
#include <nel/3d/shape.h>
#include <nel/3d/skeleton_shape.h>
#include <nel/pipeline/project_config.h>

#include <algorithm>
#include <string>
#include <vector>

#ifdef NL_OS_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "../3d/mesh_utils/mesh_utils.h"
#include "../3d/nel_gltf/gltf_material.h"
#include "../3d/nel_gltf/json_value.h"
#include "../3d/nel_gltf/nel_sidecar_name.h"
#include "ut_pipeline_scratch.h"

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
		NL3D::CScene::registerBasics();
		NL3D::registerSerial3d();
	}
};
testing::Environment *const s_Register3d = testing::AddGlobalTestEnvironment(new CRegister3d);

// One triangle: positions, normals, indices (uint16, padded)
const char *const s_TriangleBuffer = "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAAAAAAAAAAAAAAAIA/AAAAAAAAAAAAAIA/AAAAAAAAAAAAAIA/AAABAAIAAAA=";

// A glTF with the triangle buffer, nodes and materials given as JSON, and one mesh per entry of meshMaterials
// (a material index, or -1 for none)
std::string gltf(const std::string &nodes, const std::string &materials, const std::vector<int> &meshMaterials, const std::string &sceneNodes)
{
	std::string meshes;
	for (size_t i = 0; i < meshMaterials.size(); ++i)
	{
		if (i)
			meshes += ",";
		meshes += "{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"NORMAL\":1},\"indices\":2";
		if (meshMaterials[i] >= 0)
			meshes += ",\"material\":" + NLMISC::toString(meshMaterials[i]);
		meshes += "}]}";
	}
	return std::string("{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[") + sceneNodes + "]}],"
	    + "\"nodes\":[" + nodes + "],\"meshes\":[" + meshes + "],\"materials\":[" + materials + "],"
	    + "\"buffers\":[{\"byteLength\":80,\"uri\":\"data:application/octet-stream;base64," + s_TriangleBuffer + "\"}],"
	    + "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":36},{\"buffer\":0,\"byteOffset\":36,\"byteLength\":36},"
	    + "{\"buffer\":0,\"byteOffset\":72,\"byteLength\":6}],"
	    + "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\",\"min\":[0,0,0],\"max\":[1,1,0]},"
	    + "{\"bufferView\":1,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"},"
	    + "{\"bufferView\":2,\"componentType\":5123,\"count\":3,\"type\":\"SCALAR\"}]}";
}

const char *const s_StlTriangle = " facet normal 0 0 1\n  outer loop\n   vertex 0 0 0\n   vertex 1 0 0\n   vertex 0 1 0\n  endloop\n endfacet\n";

std::vector<uint8> shapeBytes(NL3D::IShape *shape)
{
	NLMISC::CMemStream s(false);
	NL3D::CShapeStream ss(shape);
	ss.serial(s);
	return std::vector<uint8>(s.buffer(), s.buffer() + s.length());
}

std::vector<uint8> materialBytes(const NL3D::CMaterial &material)
{
	NL3D::CMaterial copy = material;
	NLMISC::CMemStream s(false);
	copy.serial(s);
	return std::vector<uint8>(s.buffer(), s.buffer() + s.length());
}

std::vector<uint8> fileBytes(const std::string &path)
{
	std::vector<uint8> res;
	FILE *f = NLMISC::nlfopen(path, "rb");
	if (!f)
		return res;
	uint8 buffer[4096];
	size_t n;
	while ((n = fread(buffer, 1, sizeof(buffer), f)) > 0)
		res.insert(res.end(), buffer, buffer + n);
	fclose(f);
	return res;
}

/// A sidecar material entry: the name and the built nel_* keys of a material
std::string materialEntry(const std::string &name, const NL3D::CMaterial &material)
{
	NLGLTF::CJsonValue extras(NLGLTF::CJsonValue::Object);
	std::string err;
	if (!NLGLTF::materialToExtras(material, extras, &err))
		return std::string();
	std::string text;
	extras.write(text);
	return "{\"name\":\"" + name + "\",\"extras\":" + text + "}";
}

NL3D::CMaterial litMaterial(uint8 r, uint8 g, uint8 b)
{
	NL3D::CMaterial m;
	m.initLighted();
	m.setDiffuse(NLMISC::CRGBA(r, g, b));
	return m;
}

NL3D::CMaterial unlitMaterial()
{
	NL3D::CMaterial m;
	m.initUnlit();
	return m;
}

std::string fileText(const std::string &path)
{
	std::vector<uint8> bytes = fileBytes(path);
	return std::string(bytes.begin(), bytes.end());
}

bool hasMessage(const CMeshUtilsScene &scene, const std::string &part)
{
	for (size_t i = 0; i < scene.messages().size(); ++i)
		if (scene.messages()[i].find(part) != std::string::npos)
			return true;
	return false;
}

const NL3D::CBoneBase *findBone(const std::vector<NL3D::CBoneBase> &bones, const std::string &name)
{
	for (size_t i = 0; i < bones.size(); ++i)
		if (bones[i].Name == name)
			return &bones[i];
	return nullptr;
}

const CMeshUtilsShape *findShape(const CMeshUtilsScene &scene, const std::string &name)
{
	for (size_t i = 0; i < scene.shapes().size(); ++i)
		if (scene.shapes()[i].Name == name)
			return &scene.shapes()[i];
	return nullptr;
}

const CMeshUtilsMaterial *findMaterial(const CMeshUtilsScene &scene, const std::string &name)
{
	for (size_t i = 0; i < scene.materials().size(); ++i)
		if (scene.materials()[i].HasName && scene.materials()[i].Name == name)
			return &scene.materials()[i];
	return nullptr;
}

class CUTMeshUtilsScene : public testing::Test
{
protected:
	CUTMeshUtilsScene()
	    : m_Scratch("mesh_utils_scene")
	{
	}

	void SetUp() override
	{
		m_Scratch.write("model.obj",
		    "mtllib model.mtl\no Box\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 0 0 1\nvn 0 0 1\n"
		    "usemtl Wood\nf 1//1 2//1 3//1\nusemtl Stone\nf 1//1 3//1 4//1\n"
		    "o Plane\nv 2 0 0\nv 3 0 0\nv 2 1 0\nusemtl wood\nf 5//1 6//1 7//1\n");
		m_Scratch.write("model.mtl",
		    "newmtl Wood\nKd 0.8 0.6 0.4\n\nnewmtl wood\nKd 0.1 0.1 0.1\n\nnewmtl Stone\nKd 0.5 0.5 0.5\n");
	}

	/// Settings that write nothing
	CMeshUtilsSettings settingsFor(const std::string &file) const
	{
		CMeshUtilsSettings s;
		s.SourceFilePath = m_Scratch.dir() + file;
		return s;
	}

	bool importAndBuild(CMeshUtilsScene &scene, const CMeshUtilsSettings &settings) const
	{
		if (!importScene(scene, settings))
			return false;
		return buildScene(scene);
	}

	CScratchDir m_Scratch;
};

} // namespace

TEST(CUTMeshUtilsExtensions, FromTheImporter)
{
	std::vector<std::string> ext;
	getImportExtensions(ext);
	ASSERT_FALSE(ext.empty());
	const char *expected[] = { "obj", "gltf", "glb", "dae", "stl", "fbx", "3ds", "blend" };
	for (size_t i = 0; i < sizeof(expected) / sizeof(expected[0]); ++i)
		EXPECT_TRUE(std::find(ext.begin(), ext.end(), expected[i]) != ext.end()) << expected[i];
	EXPECT_TRUE(std::is_sorted(ext.begin(), ext.end()));
	EXPECT_TRUE(std::adjacent_find(ext.begin(), ext.end()) == ext.end());
	for (size_t i = 0; i < ext.size(); ++i)
	{
		EXPECT_EQ(std::string::npos, ext[i].find('.')) << ext[i];
		EXPECT_EQ(NLMISC::toLowerAscii(ext[i]), ext[i]);
	}
}

TEST_F(CUTMeshUtilsScene, ImportKeepsTheSceneAndWritesNothing)
{
	CMeshUtilsScene scene;
	EXPECT_FALSE(scene.imported());
	EXPECT_FALSE(buildScene(scene));
	EXPECT_FALSE(scene.error().empty());
	ASSERT_TRUE(importScene(scene, settingsFor("model.obj"))) << scene.error();
	EXPECT_TRUE(scene.imported());
	EXPECT_FALSE(scene.built());
	EXPECT_EQ(m_Scratch.dir() + "model.obj", scene.settings().SourceFilePath);
	ASSERT_TRUE(buildScene(scene)) << scene.error();
	EXPECT_TRUE(scene.built());
	// A second import into the same object is refused
	EXPECT_FALSE(importScene(scene, settingsFor("model.obj")));
	// Nothing was written beside the model
	std::vector<std::string> files;
	NLMISC::CPath::getPathContent(m_Scratch.dir(), true, false, true, files, nullptr, true);
	EXPECT_EQ(2u, files.size());
}

TEST_F(CUTMeshUtilsScene, ImportFailureIsReported)
{
	m_Scratch.write("broken.obj", "this is not a model\n");
	CMeshUtilsScene scene;
	EXPECT_FALSE(importScene(scene, settingsFor("broken.obj")) && buildScene(scene) && !scene.shapes().empty());
	CMeshUtilsScene missing;
	EXPECT_FALSE(importScene(missing, settingsFor("missing.obj")));
	EXPECT_NE(std::string::npos, missing.error().find("missing.obj")) << missing.error();
}

TEST_F(CUTMeshUtilsScene, AConfigurationItCannotUseIsToldAndTheImportGoesOn)
{
	// a project whose nel.cfg has no Identifier: its texture folders are used, the missing identifier is told
	m_Scratch.mkdir("project/.nel");
	m_Scratch.write("project/graphics/nel.cfg", "DatabaseTextureSearchPaths = { \"maps\" };\n");
	m_Scratch.write("project/graphics/maps/ut_mu_cfg.tga", "t");
	m_Scratch.write("project/graphics/model.obj", "o Tri\nv 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");
	{
		CMeshUtilsScene scene;
		ASSERT_TRUE(importAndBuild(scene, settingsFor("project/graphics/model.obj"))) << scene.error();
		EXPECT_EQ(1u, scene.shapes().size());
		ASSERT_EQ(1u, scene.messages().size());
		EXPECT_NE(std::string::npos, scene.messages()[0].find("project/graphics/nel.cfg' has no Identifier")) << scene.messages()[0];
		EXPECT_FALSE(NLMISC::CPath::lookup("ut_mu_cfg.tga", false, false, false).empty()) << "the texture folders of the file are used";
		NLPIPELINE::CProjectConfig::release();
	}
	// one its reader refuses: the import goes on without it
	m_Scratch.write("project/graphics/nel.cfg", "Identifier = \"NL_UT_MU\"\nDatabaseTextureSearchPaths = { \"maps\" ;\n");
	CMeshUtilsScene scene;
	ASSERT_TRUE(importAndBuild(scene, settingsFor("project/graphics/model.obj"))) << scene.error();
	EXPECT_EQ(1u, scene.shapes().size());
	ASSERT_EQ(1u, scene.messages().size());
	EXPECT_EQ(0u, scene.messages()[0].find("The project configuration cannot be read (")) << scene.messages()[0];
	EXPECT_TRUE(NLMISC::CPath::lookup("ut_mu_cfg.tga", false, false, false).empty());
	NLPIPELINE::CProjectConfig::release();
}

TEST_F(CUTMeshUtilsScene, ObjSlotsAndMaterials)
{
	CMeshUtilsScene scene;
	ASSERT_TRUE(importAndBuild(scene, settingsFor("model.obj"))) << scene.error();
	ASSERT_EQ(2u, scene.shapes().size());
	const CMeshUtilsShape *box = findShape(scene, "Box");
	const CMeshUtilsShape *plane = findShape(scene, "Plane");
	ASSERT_TRUE(box && plane);
	ASSERT_TRUE(box->Shape);
	// One slot per mesh of the node, in node order, with the assimp material index and name
	ASSERT_EQ(2u, box->Slots.size());
	EXPECT_EQ("Wood", box->Slots[0].MaterialName);
	EXPECT_EQ("Stone", box->Slots[1].MaterialName);
	EXPECT_EQ(MeshUtilsMaterialFallback, box->Slots[0].Binding);
	EXPECT_EQ(MeshUtilsMaterialFallback, box->Slots[1].Binding);
	ASSERT_EQ(1u, plane->Slots.size());
	EXPECT_EQ("wood", plane->Slots[0].MaterialName);
	// "wood" differs from "Wood" only in case: a duplicate, it shares the first one's material
	EXPECT_EQ(MeshUtilsMaterialDuplicate, plane->Slots[0].Binding);
	const CMeshUtilsMaterial *wood = findMaterial(scene, "Wood");
	const CMeshUtilsMaterial *dup = findMaterial(scene, "wood");
	ASSERT_TRUE(wood && dup);
	EXPECT_EQ((sint)wood->Index, dup->DuplicateOf);
	EXPECT_EQ(-1, wood->DuplicateOf);
	EXPECT_TRUE(wood->Used);
	EXPECT_TRUE(dup->Used);
	EXPECT_EQ(box->Slots[0].MaterialIndex, wood->Index);
	EXPECT_EQ(plane->Slots[0].MaterialIndex, dup->Index);
	// The shape's material of the duplicate's slot is the first one's
	NL3D::CMeshBase *boxMesh = dynamic_cast<NL3D::CMeshBase *>(box->Shape.getPtr());
	NL3D::CMeshBase *planeMesh = dynamic_cast<NL3D::CMeshBase *>(plane->Shape.getPtr());
	ASSERT_TRUE(boxMesh && planeMesh);
	ASSERT_EQ(2u, boxMesh->getNbMaterial());
	EXPECT_EQ(materialBytes(boxMesh->getMaterial(0)), materialBytes(planeMesh->getMaterial(0)));
	// Indices are scene order and every material is listed once
	for (size_t i = 0; i < scene.materials().size(); ++i)
		EXPECT_EQ(i, scene.materials()[i].Index);
}

TEST_F(CUTMeshUtilsScene, SidecarBinding)
{
	// Stone from a material library: an unlit material, so it differs from the fallback conversion
	m_Scratch.write("library.gltf",
	    "{\"asset\":{\"version\":\"2.0\"},\"materials\":[{\"name\":\"Stone\",\"extras\":{\"nel_mtl\":1,\"nel_flags\":4,\"nel_lighted\":false}}]}");
	CMeshUtilsSettings settings = settingsFor("model.obj");
	settings.MaterialSidecarPaths.push_back(m_Scratch.dir() + "library.gltf");
	CMeshUtilsScene scene;
	ASSERT_TRUE(importAndBuild(scene, settings)) << scene.error();
	const CMeshUtilsShape *box = findShape(scene, "Box");
	ASSERT_TRUE(box);
	ASSERT_EQ(2u, box->Slots.size());
	EXPECT_EQ(MeshUtilsMaterialFallback, box->Slots[0].Binding);
	EXPECT_EQ(MeshUtilsMaterialSidecar, box->Slots[1].Binding);
	EXPECT_EQ(MeshUtilsMaterialSidecar, findMaterial(scene, "Stone")->Binding);
	NL3D::CMeshBase *boxMesh = dynamic_cast<NL3D::CMeshBase *>(box->Shape.getPtr());
	ASSERT_TRUE(boxMesh);
	EXPECT_FALSE(boxMesh->getMaterial(1).isLighted());
	EXPECT_TRUE(boxMesh->getMaterial(0).isLighted());

	// A broken sidecar fails the import, with the reason
	m_Scratch.write("bad_library.gltf", "{ not json");
	CMeshUtilsSettings bad = settingsFor("model.obj");
	bad.MaterialSidecarPaths.push_back(m_Scratch.dir() + "bad_library.gltf");
	CMeshUtilsScene failed;
	EXPECT_FALSE(importScene(failed, bad));
	EXPECT_FALSE(failed.error().empty());
}

TEST_F(CUTMeshUtilsScene, UnnamedAndDuplicateMaterials)
{
	// Material 0 has no name, 1 and 2 differ only in case
	std::vector<int> meshMaterials;
	meshMaterials.push_back(0);
	meshMaterials.push_back(1);
	meshMaterials.push_back(2);
	meshMaterials.push_back(3);
	m_Scratch.write("materials.gltf",
	    gltf("{\"name\":\"A\",\"mesh\":0},{\"name\":\"B\",\"mesh\":1},{\"name\":\"C\",\"mesh\":2},{\"name\":\"D\",\"mesh\":3}",
	        "{},{\"name\":\"Dup\"},{\"name\":\"dup\"},{\"name\":\"Plain\"}", meshMaterials, "0,1,2,3"));
	CMeshUtilsScene scene;
	ASSERT_TRUE(importAndBuild(scene, settingsFor("materials.gltf"))) << scene.error();
	ASSERT_EQ(4u, scene.shapes().size());
	EXPECT_EQ(MeshUtilsMaterialUnnamed, findShape(scene, "A")->Slots[0].Binding);
	EXPECT_EQ(MeshUtilsMaterialFallback, findShape(scene, "B")->Slots[0].Binding);
	EXPECT_EQ(MeshUtilsMaterialDuplicate, findShape(scene, "C")->Slots[0].Binding);
	EXPECT_EQ(MeshUtilsMaterialFallback, findShape(scene, "D")->Slots[0].Binding);
	EXPECT_EQ("dup", findShape(scene, "C")->Slots[0].MaterialName);
	const CMeshUtilsMaterial &unnamed = scene.materials()[findShape(scene, "A")->Slots[0].MaterialIndex];
	EXPECT_FALSE(unnamed.HasName);
	EXPECT_TRUE(unnamed.Name.empty());
	EXPECT_TRUE(unnamed.Used);
	EXPECT_EQ((sint)findMaterial(scene, "Dup")->Index, findMaterial(scene, "dup")->DuplicateOf);
}

TEST_F(CUTMeshUtilsScene, UnnamedNodeWithMeshes)
{
	// An ASCII STL solid without a name gives a node without a name that holds the mesh. This took
	// mesh_export down with an access violation before.
	m_Scratch.write("unnamed_solid.stl", std::string("solid\n") + s_StlTriangle + "endsolid\n");
	CMeshUtilsScene scene;
	ASSERT_TRUE(importAndBuild(scene, settingsFor("unnamed_solid.stl"))) << scene.error();
	EXPECT_TRUE(scene.shapes().empty());
	ASSERT_EQ(1u, scene.nodeIssues().size());
	EXPECT_EQ(CMeshUtilsNodeIssue::Unnamed, scene.nodeIssues()[0].Kind);
	EXPECT_EQ(1u, scene.nodeIssues()[0].NumMeshes);
	EXPECT_FALSE(scene.nodeIssues()[0].Message.empty());

	// exportScene goes through and logs it
	CMeshUtilsSettings settings = settingsFor("unnamed_solid.stl");
	settings.DestinationDirectoryPath = m_Scratch.dir() + "out/";
	settings.ToolErrorLog = settings.DestinationDirectoryPath + "error.log";
	EXPECT_EQ(EXIT_SUCCESS, exportScene(settings));
	std::vector<uint8> log = fileBytes(settings.ToolErrorLog);
	std::string text(log.begin(), log.end());
	EXPECT_NE(std::string::npos, text.find("without a name")) << text;
}

TEST_F(CUTMeshUtilsScene, DuplicateNodeNames)
{
	// Both nodes named Same have meshes: only the first is built (before, its mesh was built twice and the
	// second one's was lost without a word)
	std::vector<int> meshMaterials;
	meshMaterials.push_back(0);
	meshMaterials.push_back(1);
	m_Scratch.write("dup_nodes.gltf",
	    gltf("{\"name\":\"Same\",\"mesh\":0},{\"name\":\"Same\",\"mesh\":1},{\"name\":\"Other\",\"mesh\":0}",
	        "{\"name\":\"M0\"},{\"name\":\"M1\"}", meshMaterials, "0,1,2"));
	CMeshUtilsScene scene;
	ASSERT_TRUE(importAndBuild(scene, settingsFor("dup_nodes.gltf"))) << scene.error();
	ASSERT_EQ(2u, scene.shapes().size());
	const CMeshUtilsShape *same = findShape(scene, "Same");
	ASSERT_TRUE(same);
	ASSERT_EQ(1u, same->Slots.size());
	EXPECT_EQ("M0", same->Slots[0].MaterialName);
	ASSERT_EQ(1u, scene.nodeIssues().size());
	EXPECT_EQ(CMeshUtilsNodeIssue::DuplicateName, scene.nodeIssues()[0].Kind);
	EXPECT_EQ("Same", scene.nodeIssues()[0].Name);
	EXPECT_EQ(1u, scene.nodeIssues()[0].NumMeshes);
	EXPECT_FALSE(findMaterial(scene, "M1")->Used);
}

TEST_F(CUTMeshUtilsScene, DuplicateNodeNameFirstWithoutMeshes)
{
	// The first node of the name has no mesh. This aborted mesh_export on an assertion before.
	std::vector<int> meshMaterials;
	meshMaterials.push_back(0);
	m_Scratch.write("dup_first_empty.gltf",
	    gltf("{\"name\":\"Same\"},{\"name\":\"Same\",\"mesh\":0}", "{\"name\":\"M0\"}", meshMaterials, "0,1"));
	CMeshUtilsScene scene;
	ASSERT_TRUE(importAndBuild(scene, settingsFor("dup_first_empty.gltf"))) << scene.error();
	EXPECT_TRUE(scene.shapes().empty());
	ASSERT_EQ(1u, scene.nodeIssues().size());
	EXPECT_EQ(CMeshUtilsNodeIssue::DuplicateName, scene.nodeIssues()[0].Kind);
	// Two STL solids of the same name
	m_Scratch.write("two_solids.stl", std::string("solid same\n") + s_StlTriangle + "endsolid same\nsolid same\n" + s_StlTriangle + "endsolid same\n");
	CMeshUtilsScene stl;
	ASSERT_TRUE(importAndBuild(stl, settingsFor("two_solids.stl"))) << stl.error();
	EXPECT_EQ(1u, stl.shapes().size());
	ASSERT_EQ(1u, stl.nodeIssues().size());
	EXPECT_EQ(CMeshUtilsNodeIssue::DuplicateName, stl.nodeIssues()[0].Kind);
}

TEST_F(CUTMeshUtilsScene, NodeMatrices)
{
	// Parent at x 10 without a mesh, child at y 5 with the mesh
	std::vector<int> meshMaterials;
	meshMaterials.push_back(0);
	m_Scratch.write("nested.gltf",
	    gltf("{\"name\":\"Parent\",\"translation\":[10,0,0],\"children\":[1]},{\"name\":\"Child\",\"translation\":[0,5,0],\"mesh\":0}",
	        "{\"name\":\"M0\"}", meshMaterials, "0"));
	CMeshUtilsScene scene;
	ASSERT_TRUE(importAndBuild(scene, settingsFor("nested.gltf"))) << scene.error();
	const CMeshUtilsShape *child = findShape(scene, "Child");
	ASSERT_TRUE(child);
	EXPECT_NEAR(0.f, child->LocalMatrix.getPos().x, 1e-6f);
	EXPECT_NEAR(5.f, child->LocalMatrix.getPos().y, 1e-6f);
	EXPECT_NEAR(10.f, child->WorldMatrix.getPos().x, 1e-6f);
	EXPECT_NEAR(5.f, child->WorldMatrix.getPos().y, 1e-6f);
	EXPECT_NEAR(0.f, child->WorldMatrix.getPos().z, 1e-6f);
	EXPECT_NEAR(1.f, child->WorldMatrix.getI().x, 1e-6f);
}

TEST_F(CUTMeshUtilsScene, ExportWritesWhatExportSceneWrites)
{
	CMeshUtilsSettings a = settingsFor("model.obj");
	a.DestinationDirectoryPath = m_Scratch.dir() + "out_a/";
	CMeshUtilsSettings b = settingsFor("model.obj");
	b.DestinationDirectoryPath = m_Scratch.dir() + "out_b/";
	ASSERT_EQ(EXIT_SUCCESS, exportScene(a));
	CMeshUtilsScene scene;
	ASSERT_TRUE(importAndBuild(scene, b)) << scene.error();
	ASSERT_TRUE(exportSceneFiles(scene));
	const char *names[] = { "Box.shape", "Plane.shape" };
	for (size_t i = 0; i < 2; ++i)
	{
		std::vector<uint8> fa = fileBytes(a.DestinationDirectoryPath + names[i]);
		std::vector<uint8> fb = fileBytes(b.DestinationDirectoryPath + names[i]);
		ASSERT_FALSE(fa.empty()) << names[i];
		EXPECT_EQ(fa, fb) << names[i];
		// And the built shape in memory is the one written
		EXPECT_EQ(fa, shapeBytes(findShape(scene, std::string(names[i]).substr(0, std::string(names[i]).size() - 6))->Shape));
	}
	// Without a skeleton root there is no skeleton
	EXPECT_FALSE(scene.skeleton());
	EXPECT_TRUE(scene.skeletonFileName().empty());
}

TEST_F(CUTMeshUtilsScene, Skeleton)
{
	// A Bip01 node makes a skeleton, built in memory and written as <stem>.skel
	std::vector<int> meshMaterials;
	meshMaterials.push_back(0);
	m_Scratch.write("rig.gltf",
	    gltf("{\"name\":\"Bip01\",\"children\":[1]},{\"name\":\"Bip01 Spine\",\"translation\":[0,0,1]},{\"name\":\"Body\",\"mesh\":0}",
	        "{\"name\":\"M0\"}", meshMaterials, "0,2"));
	CMeshUtilsSettings settings = settingsFor("rig.gltf");
	settings.DestinationDirectoryPath = m_Scratch.dir() + "out_rig/";
	CMeshUtilsScene scene;
	ASSERT_TRUE(importAndBuild(scene, settings)) << scene.error();
	ASSERT_TRUE(scene.skeleton());
	EXPECT_EQ("rig.skel", scene.skeletonFileName());
	EXPECT_FALSE(NLMISC::CFile::fileExists(settings.DestinationDirectoryPath + "rig.skel"));
	ASSERT_TRUE(exportSceneFiles(scene));
	std::vector<uint8> written = fileBytes(settings.DestinationDirectoryPath + "rig.skel");
	EXPECT_EQ(written, shapeBytes(scene.skeleton()));
}

TEST(CUTMeshUtilsSidecar, NameOfTheSidecar)
{
	// the model's full name and .nel.gltf; a glTF model drops its .gltf (any case)
	EXPECT_EQ("C:/a/tree.obj.nel.gltf", NLGLTF::nelSidecarPathOf("C:/a/tree.obj"));
	EXPECT_EQ("C:/a/tree.glb.nel.gltf", NLGLTF::nelSidecarPathOf("C:/a/tree.glb"));
	EXPECT_EQ("C:/a/tree.nel.gltf", NLGLTF::nelSidecarPathOf("C:/a/tree.gltf"));
	EXPECT_EQ("C:/a/Tree.nel.gltf", NLGLTF::nelSidecarPathOf("C:/a/Tree.GLTF"));
	EXPECT_EQ("tree.Gltf.obj.nel.gltf", NLGLTF::nelSidecarPathOf("tree.Gltf.obj"));
	// a sidecar is never a model
	EXPECT_TRUE(NLGLTF::isNelSidecarFileName("C:/a/tree.nel.gltf"));
	EXPECT_TRUE(NLGLTF::isNelSidecarFileName("C:/a/TREE.OBJ.NEL.GLTF"));
	EXPECT_FALSE(NLGLTF::isNelSidecarFileName("C:/a/tree.gltf"));
	EXPECT_FALSE(NLGLTF::isNelSidecarFileName(".nel.gltf"));
}

TEST_F(CUTMeshUtilsScene, OwnSidecarMaterialsWinOverTheLibraries)
{
	// Stone of the library is unlit; Stone of the model's own sidecar is lit, with its diffuse colour
	m_Scratch.write("library.gltf", "{\"asset\":{\"version\":\"2.0\"},\"materials\":[" + materialEntry("Stone", unlitMaterial()) + "]}");
	m_Scratch.write("model.obj.nel.gltf", "{\"asset\":{\"version\":\"2.0\"},\"materials\":[" + materialEntry("Stone", litMaterial(10, 20, 30)) + "]}");
	CMeshUtilsSettings settings = settingsFor("model.obj");
	settings.MaterialSidecarPaths.push_back(m_Scratch.dir() + "library.gltf");
	settings.ToolDependLog = m_Scratch.dir() + "depend.log";
	{
		CMeshUtilsScene scene;
		ASSERT_TRUE(importAndBuild(scene, settings)) << scene.error();
		const CMeshUtilsShape *box = findShape(scene, "Box");
		ASSERT_TRUE(box);
		EXPECT_EQ(MeshUtilsMaterialSidecar, box->Slots[1].Binding);
		NL3D::CMeshBase *mesh = dynamic_cast<NL3D::CMeshBase *>(box->Shape.getPtr());
		ASSERT_TRUE(mesh);
		EXPECT_TRUE(mesh->getMaterial(1).isLighted());
		EXPECT_EQ(NLMISC::CRGBA(10, 20, 30), mesh->getMaterial(1).getDiffuse());
		EXPECT_TRUE(scene.messages().empty());
	}
	// the pipeline learns from the depend log that the model depends on its sidecar
	EXPECT_NE(std::string::npos, fileText(settings.ToolDependLog).find("model.obj.nel.gltf")) << fileText(settings.ToolDependLog);

	// a caller that leaves the sidecar out gets the library's
	settings.ModelSidecar = false;
	settings.ToolDependLog.clear();
	CMeshUtilsScene without;
	ASSERT_TRUE(importAndBuild(without, settings)) << without.error();
	NL3D::CMeshBase *mesh = dynamic_cast<NL3D::CMeshBase *>(findShape(without, "Box")->Shape.getPtr());
	ASSERT_TRUE(mesh);
	EXPECT_FALSE(mesh->getMaterial(1).isLighted());
}

TEST_F(CUTMeshUtilsScene, SidecarWithNodesOnly)
{
	// nel_shape false and an instance name keep a node from building a shape; a node without an
	// entry builds as before; an entry the model has not is told
	m_Scratch.write("model.obj.nel.gltf",
	    "{\"asset\":{\"version\":\"2.0\"},\"nodes\":[{\"name\":\"Plane\",\"extras\":{\"nel_shape\":false}},"
	    "{\"name\":\"Gone\",\"extras\":{\"nel_shape\":false}}]}");
	{
		CMeshUtilsScene scene;
		ASSERT_TRUE(importAndBuild(scene, settingsFor("model.obj"))) << scene.error();
		EXPECT_TRUE(findShape(scene, "Box"));
		EXPECT_FALSE(findShape(scene, "Plane"));
		EXPECT_EQ(1u, scene.shapes().size());
		ASSERT_EQ(1u, scene.messages().size());
		EXPECT_TRUE(hasMessage(scene, "has the node 'Gone', which the model has not")) << scene.messages()[0];
	}
	m_Scratch.write("model.obj.nel.gltf",
	    "{\"asset\":{\"version\":\"2.0\"},\"nodes\":[{\"name\":\"Box\",\"extras\":{\"nel_instance_name\":\"box_01\"}},"
	    "{\"name\":\"Plane\",\"extras\":{\"nel_shape\":true}}]}");
	{
		CMeshUtilsScene scene;
		ASSERT_TRUE(importAndBuild(scene, settingsFor("model.obj"))) << scene.error();
		EXPECT_FALSE(findShape(scene, "Box"));
		EXPECT_TRUE(findShape(scene, "Plane"));
		EXPECT_TRUE(scene.messages().empty());
	}
	// exact names: "box" is not "Box"
	m_Scratch.write("model.obj.nel.gltf", "{\"nodes\":[{\"name\":\"box\",\"extras\":{\"nel_shape\":false}}]}");
	CMeshUtilsScene scene;
	ASSERT_TRUE(importAndBuild(scene, settingsFor("model.obj"))) << scene.error();
	EXPECT_EQ(2u, scene.shapes().size());
	EXPECT_TRUE(hasMessage(scene, "has the node 'box'"));
}

TEST_F(CUTMeshUtilsScene, SidecarWithMaterialsAndNodes)
{
	m_Scratch.write("model.obj.nel.gltf",
	    "{\"asset\":{\"version\":\"2.0\"},\"materials\":[" + materialEntry("Wood", unlitMaterial()) + "],"
	        + "\"nodes\":[{\"name\":\"Box\",\"extras\":{\"nel_shape\":false}}]}");
	CMeshUtilsScene scene;
	ASSERT_TRUE(importAndBuild(scene, settingsFor("model.obj"))) << scene.error();
	ASSERT_EQ(1u, scene.shapes().size());
	const CMeshUtilsShape *plane = findShape(scene, "Plane");
	ASSERT_TRUE(plane);
	// Plane's "wood" is a case duplicate of "Wood": it takes Wood's material, the sidecar's
	EXPECT_EQ(MeshUtilsMaterialSidecar, findMaterial(scene, "Wood")->Binding);
	NL3D::CMeshBase *mesh = dynamic_cast<NL3D::CMeshBase *>(plane->Shape.getPtr());
	ASSERT_TRUE(mesh);
	EXPECT_FALSE(mesh->getMaterial(0).isLighted());
}

TEST_F(CUTMeshUtilsScene, SidecarSkeletonRootAndBoneKeys)
{
	// No Bip01: the sidecar names the skeleton root; the bone keys of the sidecar win over those of the
	// node's own extras
	std::vector<int> meshMaterials;
	meshMaterials.push_back(0);
	m_Scratch.write("rig.gltf",
	    gltf("{\"name\":\"Hips\",\"children\":[1]},{\"name\":\"Spine\",\"translation\":[0,0,1],\"children\":[2],"
	         "\"extras\":{\"nel_unheritScale\":true,\"nel_lodDisableDistance\":5}},{\"name\":\"Head\",\"translation\":[0,0,1]},"
	         "{\"name\":\"Body\",\"mesh\":0}",
	        "{\"name\":\"M0\"}", meshMaterials, "0,3"));
	{
		CMeshUtilsScene scene;
		ASSERT_TRUE(importAndBuild(scene, settingsFor("rig.gltf"))) << scene.error();
		EXPECT_FALSE(scene.skeleton()) << "without the sidecar there is no skeleton root";
	}
	m_Scratch.write("rig.nel.gltf",
	    "{\"nodes\":[{\"name\":\"Hips\",\"extras\":{\"nel_skeleton_root\":true}},"
	    "{\"name\":\"Spine\",\"extras\":{\"nel_lodDisableDistance\":12.5}},{\"name\":\"Head\",\"extras\":{\"nel_unheritScale\":true}}]}");
	CMeshUtilsScene scene;
	ASSERT_TRUE(importAndBuild(scene, settingsFor("rig.gltf"))) << scene.error();
	ASSERT_TRUE(scene.skeleton());
	EXPECT_EQ("rig.skel", scene.skeletonFileName());
	NL3D::CSkeletonShape *skel = dynamic_cast<NL3D::CSkeletonShape *>(scene.skeleton().getPtr());
	ASSERT_TRUE(skel);
	std::vector<NL3D::CBoneBase> bones;
	skel->retrieve(bones);
	EXPECT_EQ(3u, bones.size());
	const NL3D::CBoneBase *spine = findBone(bones, "Spine");
	const NL3D::CBoneBase *head = findBone(bones, "Head");
	ASSERT_TRUE(spine && head && findBone(bones, "Hips"));
	EXPECT_TRUE(spine->UnheritScale) << "the node's own extras, the sidecar has no value";
	EXPECT_FLOAT_EQ(12.5f, spine->LodDisableDistance) << "the sidecar over the node's own extras";
	EXPECT_TRUE(head->UnheritScale);
	EXPECT_TRUE(findShape(scene, "Body"));
}

TEST_F(CUTMeshUtilsScene, SidecarErrorsStopTheImportWithTheirReason)
{
	struct SCase
	{
		const char *Text;
		const char *Reason;
	};
	const SCase cases[] = {
		{ "{ not json", "is not a glTF JSON object" },
		{ "[1,2]", "is not a glTF JSON object" },
		{ "{\"nodes\":{}}", "\"nodes\" member that is not an array" },
		{ "{\"nodes\":[5]}", "node 0, is not an object" },
		{ "{\"nodes\":[{\"name\":\"Box\"},{\"name\":\"Box\"}]}", "two nodes named 'Box'" },
		{ "{\"nodes\":[{\"name\":\"Box\",\"extras\":{\"nel_shape\":1}}]}", "nel_shape is not true or false" },
		{ "{\"nodes\":[{\"name\":\"Box\",\"extras\":{\"nel_lodDisableDistance\":\"far\"}}]}", "nel_lodDisableDistance is not a number" },
		{ "{\"nodes\":[{\"name\":\"Box\",\"extras\":{\"nel_skeleton_root\":true}},{\"name\":\"Plane\",\"extras\":{\"nel_skeleton_root\":true}}]}",
		    "both 'Box' and 'Plane' the skeleton root" },
		{ "{\"materials\":[{\"name\":\"Stone\"},{\"name\":\"Stone\"}]}", "duplicate material name 'Stone'" },
	};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
	{
		m_Scratch.write("model.obj.nel.gltf", cases[i].Text);
		CMeshUtilsScene scene;
		EXPECT_FALSE(importScene(scene, settingsFor("model.obj"))) << cases[i].Text;
		EXPECT_NE(std::string::npos, scene.error().find(cases[i].Reason)) << cases[i].Text << ": " << scene.error();
		EXPECT_NE(std::string::npos, scene.error().find("The NeL sidecar of")) << scene.error();
	}
	// warned, not refused: a node without a name, nel_* keys the assimp route does not read
	m_Scratch.write("model.obj.nel.gltf",
	    "{\"asset\":{\"extras\":{\"nel_skeleton_mode\":\"full\"}},\"nodes\":[{\"extras\":{\"nel_shape\":false}},"
	    "{\"name\":\"Box\",\"extras\":{\"nel_shape_name\":\"crate\",\"nel_cast_shadows\":true,\"other\":1}}]}");
	CMeshUtilsScene scene;
	ASSERT_TRUE(importAndBuild(scene, settingsFor("model.obj"))) << scene.error();
	EXPECT_EQ(2u, scene.shapes().size());
	EXPECT_TRUE(hasMessage(scene, "node 0, has no name"));
	EXPECT_TRUE(hasMessage(scene, "node keys the assimp route does not read: nel_cast_shadows, nel_shape_name"));
	EXPECT_TRUE(hasMessage(scene, "scene keys the assimp route does not read: nel_skeleton_mode"));
}

TEST_F(CUTMeshUtilsScene, AFolderWithAGltfAndAnObjModelOfOneName)
{
	// tree.gltf has tree.nel.gltf, tree.obj has tree.obj.nel.gltf: each import reads its own
	std::vector<int> meshMaterials;
	meshMaterials.push_back(0);
	m_Scratch.write("tree.gltf", gltf("{\"name\":\"Trunk\",\"mesh\":0},{\"name\":\"Leaves\",\"mesh\":0}", "{\"name\":\"Bark\"}", meshMaterials, "0,1"));
	m_Scratch.write("tree.obj", "o Trunk\nv 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\no Leaves\nv 0 0 1\nv 1 0 1\nv 0 1 1\nf 4 5 6\n");
	m_Scratch.write("tree.nel.gltf", "{\"nodes\":[{\"name\":\"Leaves\",\"extras\":{\"nel_shape\":false}}]}");
	m_Scratch.write("tree.obj.nel.gltf", "{\"nodes\":[{\"name\":\"Trunk\",\"extras\":{\"nel_shape\":false}}]}");

	CMeshUtilsSettings gltfSettings = settingsFor("tree.gltf");
	gltfSettings.ToolDependLog = m_Scratch.dir() + "gltf_depend.log";
	{
		CMeshUtilsScene scene;
		ASSERT_TRUE(importAndBuild(scene, gltfSettings)) << scene.error();
		ASSERT_EQ(1u, scene.shapes().size());
		EXPECT_TRUE(findShape(scene, "Trunk"));
	}
	const std::string gltfDepend = fileText(gltfSettings.ToolDependLog);
	EXPECT_NE(std::string::npos, gltfDepend.find("/tree.nel.gltf")) << gltfDepend;
	EXPECT_EQ(std::string::npos, gltfDepend.find("tree.obj.nel.gltf")) << gltfDepend;

	CMeshUtilsScene scene;
	ASSERT_TRUE(importAndBuild(scene, settingsFor("tree.obj"))) << scene.error();
	ASSERT_EQ(1u, scene.shapes().size());
	EXPECT_TRUE(findShape(scene, "Leaves"));
}

/* end of file */
