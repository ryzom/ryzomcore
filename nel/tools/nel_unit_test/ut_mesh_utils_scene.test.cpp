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
#include <nel/misc/base64.h>
#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/mem_stream.h>
#include <nel/misc/path.h>

#include <nel/3d/material.h>
#include <nel/3d/mesh.h>
#include <nel/3d/mesh_mrm.h>
#include <nel/3d/register_3d.h>
#include <nel/3d/scene.h>
#include <nel/3d/scene_group.h>
#include <nel/3d/shape.h>
#include <nel/3d/skeleton_shape.h>
#include <nel/3d/zone.h>
#include <nel/pipeline/project_config.h>

#include <algorithm>
#include <map>
#include <memory>
#include <string>
#include <vector>

#ifdef NL_OS_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "../3d/mesh_utils/gltf_nel_scene.h"
#include "../3d/mesh_utils/mesh_utils.h"
#include "../3d/mesh_utils/scene_context.h"
#include "../3d/nel_gltf/gltf_material.h"
#include "../3d/nel_gltf/gltf_node_props.h"
#include "../3d/nel_gltf/hex_blob.h"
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
	// "wood" differs from "Wood" only in case: names bind exactly as written, so it is a material of its own
	EXPECT_EQ(MeshUtilsMaterialFallback, plane->Slots[0].Binding);
	const CMeshUtilsMaterial *wood = findMaterial(scene, "Wood");
	const CMeshUtilsMaterial *other = findMaterial(scene, "wood");
	ASSERT_TRUE(wood && other);
	EXPECT_NE(wood->Index, other->Index);
	EXPECT_EQ(-1, other->DuplicateOf);
	EXPECT_EQ(-1, wood->DuplicateOf);
	EXPECT_TRUE(wood->Used);
	EXPECT_TRUE(other->Used);
	EXPECT_EQ(box->Slots[0].MaterialIndex, wood->Index);
	EXPECT_EQ(plane->Slots[0].MaterialIndex, other->Index);
	// Each is converted from its own source material (Kd 0.8 0.6 0.4 and 0.1 0.1 0.1)
	NL3D::CMeshBase *boxMesh = dynamic_cast<NL3D::CMeshBase *>(box->Shape.getPtr());
	NL3D::CMeshBase *planeMesh = dynamic_cast<NL3D::CMeshBase *>(plane->Shape.getPtr());
	ASSERT_TRUE(boxMesh && planeMesh);
	ASSERT_EQ(2u, boxMesh->getNbMaterial());
	EXPECT_NE(materialBytes(boxMesh->getMaterial(0)), materialBytes(planeMesh->getMaterial(0)));
	EXPECT_TRUE(scene.messages().empty());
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
	// Material 0 has no name, 1 and 2 have one name, 3 and 4 names that differ only in case
	std::vector<int> meshMaterials;
	for (int i = 0; i < 5; ++i)
		meshMaterials.push_back(i);
	m_Scratch.write("materials.gltf",
	    gltf("{\"name\":\"A\",\"mesh\":0},{\"name\":\"B\",\"mesh\":1},{\"name\":\"C\",\"mesh\":2},{\"name\":\"D\",\"mesh\":3},{\"name\":\"E\",\"mesh\":4}",
	        "{},{\"name\":\"Dup\"},{\"name\":\"Dup\"},{\"name\":\"Plain\"},{\"name\":\"plain\"}", meshMaterials, "0,1,2,3,4"));
	CMeshUtilsScene scene;
	ASSERT_TRUE(importAndBuild(scene, settingsFor("materials.gltf"))) << scene.error();
	ASSERT_EQ(5u, scene.shapes().size());
	EXPECT_EQ(MeshUtilsMaterialUnnamed, findShape(scene, "A")->Slots[0].Binding);
	EXPECT_EQ(MeshUtilsMaterialFallback, findShape(scene, "B")->Slots[0].Binding);
	EXPECT_EQ(MeshUtilsMaterialDuplicate, findShape(scene, "C")->Slots[0].Binding);
	EXPECT_EQ(MeshUtilsMaterialFallback, findShape(scene, "D")->Slots[0].Binding);
	// names bind exactly as written: "plain" is not a duplicate of "Plain"
	EXPECT_EQ(MeshUtilsMaterialFallback, findShape(scene, "E")->Slots[0].Binding);
	EXPECT_EQ("plain", findShape(scene, "E")->Slots[0].MaterialName);
	const CMeshUtilsMaterial &unnamed = scene.materials()[findShape(scene, "A")->Slots[0].MaterialIndex];
	EXPECT_FALSE(unnamed.HasName);
	EXPECT_TRUE(unnamed.Name.empty());
	EXPECT_TRUE(unnamed.Used);
	const CMeshUtilsMaterial &second = scene.materials()[findShape(scene, "C")->Slots[0].MaterialIndex];
	EXPECT_EQ("Dup", second.Name);
	EXPECT_EQ((sint)findShape(scene, "B")->Slots[0].MaterialIndex, second.DuplicateOf);
	EXPECT_EQ(-1, findMaterial(scene, "plain")->DuplicateOf);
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

	// exportScene fails, logs it, and writes no shape
	CMeshUtilsSettings settings = settingsFor("unnamed_solid.stl");
	settings.DestinationDirectoryPath = m_Scratch.dir() + "out/";
	settings.ToolErrorLog = settings.DestinationDirectoryPath + "error.log";
	EXPECT_EQ(EXIT_FAILURE, exportScene(settings));
	std::vector<uint8> log = fileBytes(settings.ToolErrorLog);
	std::string text(log.begin(), log.end());
	EXPECT_NE(std::string::npos, text.find("without a name")) << text;
	EXPECT_NE(std::string::npos, text.find("is not exported, nothing of it is written")) << text;
	std::vector<std::string> files;
	NLMISC::CPath::getPathContent(settings.DestinationDirectoryPath, false, false, true, files);
	for (size_t i = 0; i < files.size(); ++i)
		EXPECT_NE("shape", NLMISC::CFile::getExtension(files[i])) << files[i];
}

namespace {

/// The files of a folder whose name is one of a temporary file of COFile ('<name>.tmp<n>')
std::vector<std::string> temporaryFilesIn(const std::string &dir)
{
	std::vector<std::string> files, res;
	NLMISC::CPath::getPathContent(dir, true, false, true, files);
	for (size_t i = 0; i < files.size(); ++i)
		if (NLMISC::CFile::isTemporaryOutputFilename(files[i]))
			res.push_back(files[i]);
	return res;
}

} // namespace

TEST_F(CUTMeshUtilsScene, ANodeThatGivesNoShapeFailsTheExport)
{
	// a mesh of points without normals, and names that cannot name a file: node issues with the reason; the
	// build goes on, the export writes nothing and fails
	std::vector<int> meshMaterials(2, 0);
	std::string json = gltf("{\"name\":\"Dots\",\"mesh\":0},{\"name\":\"Good\",\"mesh\":1},{\"name\":\"a:b\",\"mesh\":1},{\"name\":\"Con\",\"mesh\":1}",
	    "{\"name\":\"M\"}", meshMaterials, "0,1,2,3");
	const std::string primitive = "{\"attributes\":{\"POSITION\":0,\"NORMAL\":1},\"indices\":2";
	json.replace(json.find(primitive), primitive.size(), "{\"attributes\":{\"POSITION\":0},\"indices\":2,\"mode\":0");
	m_Scratch.write("no_shape.gltf", json);
	CMeshUtilsSettings settings = settingsFor("no_shape.gltf");
	settings.DestinationDirectoryPath = m_Scratch.dir() + "out_no_shape/";
	settings.ToolErrorLog = m_Scratch.dir() + "no_shape_error.log";
	{
		CMeshUtilsScene scene;
		ASSERT_TRUE(importAndBuild(scene, settings)) << scene.error();
		ASSERT_EQ(1u, scene.shapes().size());
		EXPECT_EQ("Good", scene.shapes()[0].Name);
		ASSERT_EQ(3u, scene.nodeIssues().size());
		std::map<std::string, const CMeshUtilsNodeIssue *> issues;
		for (size_t i = 0; i < scene.nodeIssues().size(); ++i)
			issues[scene.nodeIssues()[i].Name] = &scene.nodeIssues()[i];
		ASSERT_TRUE(issues["Dots"] && issues["a:b"] && issues["Con"]);
		EXPECT_EQ(CMeshUtilsNodeIssue::NotBuilt, issues["Dots"]->Kind);
		EXPECT_NE(std::string::npos, issues["Dots"]->Message.find("The node 'Dots' gives no shape: its mesh 0 has no normals")) << issues["Dots"]->Message;
		EXPECT_EQ(CMeshUtilsNodeIssue::UnusableName, issues["a:b"]->Kind);
		EXPECT_NE(std::string::npos, issues["a:b"]->Message.find("it holds ':'")) << issues["a:b"]->Message;
		EXPECT_EQ(CMeshUtilsNodeIssue::UnusableName, issues["Con"]->Kind);
		EXPECT_NE(std::string::npos, issues["Con"]->Message.find("the name of a device on Windows")) << issues["Con"]->Message;
		EXPECT_FALSE(exportSceneFiles(scene));
		EXPECT_NE(std::string::npos, scene.error().find("is not exported, nothing of it is written: 3 of its nodes with meshes give no shape")) << scene.error();
		EXPECT_FALSE(NLMISC::CFile::fileExists(settings.DestinationDirectoryPath + "Good.shape"));
	}
	EXPECT_EQ(EXIT_FAILURE, exportScene(settings));
	EXPECT_NE(std::string::npos, fileText(settings.ToolErrorLog).find("its mesh 0 has no normals")) << fileText(settings.ToolErrorLog);

	// the names of the file system's own checks
	std::string why;
	EXPECT_TRUE(usableFileName("Box01 .shape", why));
	EXPECT_TRUE(usableFileName("console.shape", why));
	EXPECT_TRUE(usableFileName("com10.shape", why));
	// dots, spaces and letters of any language are names like any other (the rule every tool uses)
	const char *good[] = { "Tour d'\xC3\xA9t\xC3\xA9.v2.shape", "a..b.shape", "..shape", "\xE5\xA1\x94.ig", "fy_acc_planche_a_1.shape" };
	for (size_t i = 0; i < sizeof(good) / sizeof(good[0]); ++i)
		EXPECT_TRUE(NLMISC::CFile::isUsableFileName(good[i])) << good[i];
	const char *bad[] = { "a/b.shape", "a\\b.shape", "a|b.shape", "a\x01.shape", "nul.shape", "LPT3.shape", "com0.shape", "aux .shape", "\xC3.shape", "",
		"..\\..\\esc_p1.shape", "c:esc.shape", "com\xC2\xB9.shape", "\xC0\xAF.shape", "\xED\xA0\x80.shape" };
	for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i)
	{
		EXPECT_FALSE(usableFileName(bad[i], why)) << bad[i];
		EXPECT_FALSE(NLMISC::CFile::isUsableFileName(bad[i])) << bad[i];
	}
	EXPECT_EQ("a\\x01b", printableName(std::string("a\x01") + "b"));
	EXPECT_EQ("\\xC3x", printableName("\xC3x"));
}

TEST_F(CUTMeshUtilsScene, AFileThatCannotBeWrittenFailsTheExport)
{
	// Box.shape cannot be replaced (a folder has its name): the error says which file and why, Plane.shape is
	// written, and no temporary file stays
	CMeshUtilsSettings settings = settingsFor("model.obj");
	settings.DestinationDirectoryPath = m_Scratch.dir() + "out_locked/";
	settings.ToolErrorLog = m_Scratch.dir() + "locked_error.log";
	m_Scratch.mkdir("out_locked/Box.shape");
	{
		CMeshUtilsScene scene;
		ASSERT_TRUE(importAndBuild(scene, settings)) << scene.error();
		EXPECT_FALSE(exportSceneFiles(scene));
		EXPECT_NE(std::string::npos, scene.error().find("The shape 'Box' of '" + settings.SourceFilePath + "' is not written: the written file cannot take the place of '"))
		    << scene.error();
		EXPECT_TRUE(NLMISC::CFile::fileExists(settings.DestinationDirectoryPath + "Plane.shape"));
		EXPECT_TRUE(temporaryFilesIn(settings.DestinationDirectoryPath).empty());
	}
	EXPECT_EQ(EXIT_FAILURE, exportScene(settings));
	EXPECT_NE(std::string::npos, fileText(settings.ToolErrorLog).find("The shape 'Box'")) << fileText(settings.ToolErrorLog);
	EXPECT_TRUE(temporaryFilesIn(settings.DestinationDirectoryPath).empty());

	// a folder that cannot be made: the file cannot be opened, and that is said with the path
	m_Scratch.write("a_file", "x");
	CMeshUtilsSettings under = settingsFor("model.obj");
	under.DestinationDirectoryPath = m_Scratch.dir() + "a_file/out/";
	CMeshUtilsScene scene;
	ASSERT_TRUE(importAndBuild(scene, under)) << scene.error();
	EXPECT_FALSE(exportSceneFiles(scene));
	EXPECT_NE(std::string::npos, scene.error().find("cannot be opened for writing")) << scene.error();
	EXPECT_NE(std::string::npos, scene.error().find("a_file/out/Box.shape")) << scene.error();
	EXPECT_NE(std::string::npos, scene.error().find("a_file/out/Plane.shape")) << scene.error();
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

/// The node issues of names are for the nodes that write a shape file: an instance of another shape and a node the
/// model switches off (nel_shape false) write none, so two instances of one name raise none, nor a node switched off
/// (here one without a name in the file, which the glTF reader names after its place), and the export goes on; the
/// same nodes writing shapes still fail it. (A node without a name comes from formats that carry no NeL data, such
/// as an STL solid: UnnamedNodeWithMeshes.)
TEST_F(CUTMeshUtilsScene, NodesThatWriteNoShapeNeedNoNameOfTheirOwn)
{
	std::vector<int> meshMaterials;
	meshMaterials.push_back(0);
	m_Scratch.write("instances.gltf",
	    gltf("{\"name\":\"Lamp\",\"mesh\":0,\"extras\":{\"nel_instance_name\":\"lamp_a\"}},"
	         "{\"name\":\"Lamp\",\"mesh\":0,\"extras\":{\"nel_instance_name\":\"lamp_b\"}},"
	         "{\"mesh\":0,\"extras\":{\"nel_shape\":false}},{\"name\":\"Base\",\"mesh\":0}",
	        "{\"name\":\"M0\"}", meshMaterials, "0,1,2,3"));
	CMeshUtilsScene scene;
	ASSERT_TRUE(importAndBuild(scene, settingsFor("instances.gltf"))) << scene.error();
	for (size_t i = 0; i < scene.nodeIssues().size(); ++i)
		ADD_FAILURE() << scene.nodeIssues()[i].Message;
	ASSERT_EQ(1u, scene.shapes().size());
	EXPECT_TRUE(findShape(scene, "Base"));
	CMeshUtilsSettings settings = settingsFor("instances.gltf");
	settings.DestinationDirectoryPath = m_Scratch.dir() + "instances_out/";
	EXPECT_EQ(EXIT_SUCCESS, exportScene(settings));
	EXPECT_TRUE(NLMISC::CFile::fileExists(settings.DestinationDirectoryPath + "Base.shape"));

	// alone at the top of its scene, which makes it the root: a node switched off is no shape
	m_Scratch.write("alone.gltf", gltf("{\"mesh\":0,\"extras\":{\"nel_shape\":false}}", "{\"name\":\"M0\"}", meshMaterials, "0"));
	CMeshUtilsScene alone;
	ASSERT_TRUE(importAndBuild(alone, settingsFor("alone.gltf"))) << alone.error();
	EXPECT_TRUE(alone.shapes().empty());
	EXPECT_TRUE(alone.nodeIssues().empty());
	for (size_t i = 0; i < alone.messages().size(); ++i)
		EXPECT_EQ(std::string::npos, alone.messages()[i].find("has no name")) << alone.messages()[i];

	// the same nodes writing shapes: the second node of the name is an issue, the export fails
	m_Scratch.write("named.gltf",
	    gltf("{\"name\":\"Lamp\",\"mesh\":0},{\"name\":\"Lamp\",\"mesh\":0},{\"mesh\":0},{\"name\":\"Base\",\"mesh\":0}", "{\"name\":\"M0\"}",
	        meshMaterials, "0,1,2,3"));
	CMeshUtilsScene named;
	ASSERT_TRUE(importAndBuild(named, settingsFor("named.gltf"))) << named.error();
	ASSERT_EQ(1u, named.nodeIssues().size());
	EXPECT_EQ(CMeshUtilsNodeIssue::DuplicateName, named.nodeIssues()[0].Kind);
	EXPECT_EQ("Lamp", named.nodeIssues()[0].Name);
	CMeshUtilsSettings failing = settingsFor("named.gltf");
	failing.DestinationDirectoryPath = m_Scratch.dir() + "named_out/";
	EXPECT_EQ(EXIT_FAILURE, exportScene(failing));
	EXPECT_FALSE(NLMISC::CFile::fileExists(failing.DestinationDirectoryPath + "Base.shape"));

	// a node that writes its shape under the name of an earlier instance: the name is the earlier node's, an issue
	m_Scratch.write("after_instance.gltf",
	    gltf("{\"name\":\"Lamp\",\"mesh\":0,\"extras\":{\"nel_instance_name\":\"lamp_a\"}},{\"name\":\"Lamp\",\"mesh\":0}", "{\"name\":\"M0\"}",
	        meshMaterials, "0,1"));
	CMeshUtilsScene after;
	ASSERT_TRUE(importAndBuild(after, settingsFor("after_instance.gltf"))) << after.error();
	ASSERT_EQ(1u, after.nodeIssues().size());
	EXPECT_EQ(CMeshUtilsNodeIssue::DuplicateName, after.nodeIssues()[0].Kind);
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

// The properties of a node as nel_props in its sidecar entry do what the older keys do, and a caller that holds the rows
// of the nodes itself (the hook of the import) decides in place of the files
TEST_F(CUTMeshUtilsScene, NodePropertiesByTheTableAndTheHookOfACaller)
{
	m_Scratch.write("model.obj.nel.gltf",
	    "{\"asset\":{\"version\":\"2.0\"},\"nodes\":[{\"name\":\"Plane\",\"extras\":{\"nel_props\":{\"instance.dont_export\":true,\"later.row\":1}}},"
	    "{\"name\":\"Box\",\"extras\":{\"nel_props\":{\"instance.name\":\"box_01\",\"lod.dist_max\":80.0}}}]}");
	{
		CMeshUtilsScene scene;
		ASSERT_TRUE(importAndBuild(scene, settingsFor("model.obj"))) << scene.error();
		EXPECT_FALSE(findShape(scene, "Plane"));
		EXPECT_FALSE(findShape(scene, "Box")) << "an instance name in the member keeps the node from giving a shape of its own";
		// the members the import does not read are told once for the file, by their keys, as the other keys of a node are
		ASSERT_EQ(1u, scene.messages().size());
		EXPECT_TRUE(hasMessage(scene, "node keys the assimp route does not read: nel_props.later.row, nel_props.lod.dist_max")) << scene.messages()[0];
	}
	// a member of a row the import reads whose value is of another type stops the import, as its older key does
	m_Scratch.write("model.obj.nel.gltf", "{\"asset\":{\"version\":\"2.0\"},\"nodes\":[{\"name\":\"Box\",\"extras\":{\"nel_props\":{\"instance.name\":3}}}]}");
	{
		CMeshUtilsScene scene;
		EXPECT_FALSE(importScene(scene, settingsFor("model.obj")));
		EXPECT_NE(std::string::npos, scene.error().find("node 'Box': nel_props.instance.name is not a string: repair it")) << scene.error();
	}
	m_Scratch.write("model.obj.nel.gltf",
	    "{\"asset\":{\"version\":\"2.0\"},\"nodes\":[{\"name\":\"Plane\",\"extras\":{\"nel_props\":{\"instance.dont_export\":true}}},"
	    "{\"name\":\"Box\",\"extras\":{\"nel_props\":{\"instance.name\":\"box_01\"}}}]}");
	// the hook: Plane as its rows say (nothing stored: a shape), Box as the files say
	class CHook : public IMeshUtilsNodePropsHook
	{
	public:
		class CNothing : public NLSCENEPROPS::INodePropSource
		{
		public:
			virtual bool stored(NLSCENEPROPS::TNodeProp, NLSCENEPROPS::CPropValue &) const { return false; }
		};
		virtual const NLSCENEPROPS::INodePropSource *nodeProps(sint fileNode, const std::string &name)
		{
			Asked.push_back(name);
			EXPECT_EQ(-1, fileNode) << "a model that is no glTF has no node of a file";
			return name == "Plane" ? &Nothing : NULL;
		}
		CNothing Nothing;
		std::vector<std::string> Asked;
	} hook;
	CMeshUtilsSettings settings = settingsFor("model.obj");
	settings.NodePropsHook = &hook;
	CMeshUtilsScene scene;
	ASSERT_TRUE(importAndBuild(scene, settings)) << scene.error();
	EXPECT_TRUE(findShape(scene, "Plane"));
	EXPECT_FALSE(findShape(scene, "Box"));
	EXPECT_TRUE(std::find(hook.Asked.begin(), hook.Asked.end(), "Plane") != hook.Asked.end());
	EXPECT_TRUE(std::find(hook.Asked.begin(), hook.Asked.end(), "Box") != hook.Asked.end());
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
	EXPECT_EQ(MeshUtilsMaterialSidecar, findMaterial(scene, "Wood")->Binding);
	// Plane's "wood" differs from the sidecar's "Wood" only by letter case: names bind exactly as written, so
	// it is converted, and that is told
	EXPECT_EQ(MeshUtilsMaterialFallback, findMaterial(scene, "wood")->Binding);
	NL3D::CMeshBase *mesh = dynamic_cast<NL3D::CMeshBase *>(plane->Shape.getPtr());
	ASSERT_TRUE(mesh);
	EXPECT_TRUE(mesh->getMaterial(0).isLighted());
	EXPECT_TRUE(hasMessage(scene, "'wood' is not found in the materials sidecars, which have 'Wood': names bind exactly as written"));
}

TEST_F(CUTMeshUtilsScene, NamesThatDifferOnlyByLetterCase)
{
	// in one sidecar, nodes and materials alike, they are ambiguous: refused, with the place
	const std::string sidecars[] = {
		"{\"nodes\":[{\"name\":\"Box\"},{\"name\":\"box\"}]}",
		"{\"materials\":[" + materialEntry("Stone", unlitMaterial()) + "," + materialEntry("STONE", unlitMaterial()) + "]}",
	};
	const char *reasons[] = {
		"has the nodes 'Box' and 'box', whose names differ only by letter case",
		"has the material 'STONE', whose name differs only by letter case from the entry 'Stone'",
	};
	for (size_t i = 0; i < 2; ++i)
	{
		m_Scratch.write("model.obj.nel.gltf", sidecars[i]);
		CMeshUtilsScene scene;
		EXPECT_FALSE(importScene(scene, settingsFor("model.obj"))) << sidecars[i];
		EXPECT_NE(std::string::npos, scene.error().find(reasons[i])) << scene.error();
		EXPECT_NE(std::string::npos, scene.error().find("model.obj.nel.gltf")) << scene.error();
	}
	NLMISC::CFile::deleteFile(m_Scratch.dir() + "model.obj.nel.gltf");

	// and across the materials libraries, which stack
	m_Scratch.write("shared.gltf", "{\"materials\":[" + materialEntry("Stone", unlitMaterial()) + "]}");
	m_Scratch.write("asset.gltf", "{\"materials\":[" + materialEntry("stone", litMaterial(1, 2, 3)) + "]}");
	CMeshUtilsSettings settings = settingsFor("model.obj");
	settings.MaterialSidecarPaths.push_back(m_Scratch.dir() + "shared.gltf");
	settings.MaterialSidecarPaths.push_back(m_Scratch.dir() + "asset.gltf");
	settings.ToolErrorLog = m_Scratch.dir() + "case_error.log";
	{
		CMeshUtilsScene scene;
		EXPECT_FALSE(importScene(scene, settings));
	}
	EXPECT_NE(std::string::npos, fileText(settings.ToolErrorLog).find("from the entry 'Stone' of an earlier sidecar")) << fileText(settings.ToolErrorLog);

	// the same name in two libraries is the later one's, as before
	m_Scratch.write("asset.gltf", "{\"materials\":[" + materialEntry("Stone", litMaterial(1, 2, 3)) + "]}");
	settings.ToolErrorLog.clear();
	CMeshUtilsScene scene;
	ASSERT_TRUE(importAndBuild(scene, settings)) << scene.error();
	NL3D::CMeshBase *box = dynamic_cast<NL3D::CMeshBase *>(findShape(scene, "Box")->Shape.getPtr());
	ASSERT_TRUE(box);
	EXPECT_EQ(NLMISC::CRGBA(1, 2, 3), box->getMaterial(1).getDiffuse());

	// a sidecar node whose name differs only by letter case from the model's is not bound, and that is told
	m_Scratch.write("model.obj.nel.gltf", "{\"nodes\":[{\"name\":\"plane\",\"extras\":{\"nel_shape\":false}}]}");
	CMeshUtilsScene nodes;
	ASSERT_TRUE(importAndBuild(nodes, settingsFor("model.obj"))) << nodes.error();
	EXPECT_TRUE(findShape(nodes, "Plane"));
	EXPECT_TRUE(hasMessage(nodes, "has the node 'plane', which the model has not; the model has 'Plane': names bind exactly as written"));

	// two nodes of the model: the shape files would be one file where file names ignore case
	std::vector<int> meshMaterials(2, 0);
	m_Scratch.write("case_nodes.gltf", gltf("{\"name\":\"Crate\",\"mesh\":0},{\"name\":\"crate\",\"mesh\":1}", "{\"name\":\"M0\"}", meshMaterials, "0,1"));
	CMeshUtilsScene model;
	ASSERT_TRUE(importAndBuild(model, settingsFor("case_nodes.gltf"))) << model.error();
	EXPECT_EQ(1u, model.shapes().size());
	ASSERT_EQ(1u, model.nodeIssues().size());
	EXPECT_EQ(CMeshUtilsNodeIssue::DuplicateName, model.nodeIssues()[0].Kind);
	EXPECT_NE(std::string::npos, model.nodeIssues()[0].Message.find("'crate' has a name that differs only by letter case from the earlier node 'Crate'"))
	    << model.nodeIssues()[0].Message;
}

TEST_F(CUTMeshUtilsScene, AKeyTwiceInAnObjectIsRefused)
{
	// before, the node keys took the last of two and the JSON lookups the first
	m_Scratch.write("model.obj.nel.gltf", "{\"nodes\":[{\"name\":\"Box\",\"extras\":{\"nel_shape\":false,\"nel_shape\":true}}]}");
	CMeshUtilsScene scene;
	EXPECT_FALSE(importScene(scene, settingsFor("model.obj")));
	EXPECT_NE(std::string::npos, scene.error().find("the key \"nel_shape\" stands twice in one object at line 1, column 53")) << scene.error();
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

namespace {

/// The extras of a material: its built nel_* keys
std::string extrasOf(const NL3D::CMaterial &material)
{
	NLGLTF::CJsonValue extras(NLGLTF::CJsonValue::Object);
	std::string err;
	if (!NLGLTF::materialToExtras(material, extras, &err))
		return std::string();
	std::string text;
	extras.write(text);
	return text;
}

std::string namedMaterial(const std::string &name, const std::string &extras)
{
	std::string out = "{\"name\":\"" + name + "\"";
	if (!extras.empty())
		out += ",\"extras\":" + extras;
	return out + "}";
}

std::vector<int> oneMeshPerMaterial(int count)
{
	std::vector<int> meshes;
	for (int i = 0; i < count; ++i)
		meshes.push_back(i);
	return meshes;
}

/// Nodes N0..N<count-1>, node i with mesh i, and a node without a mesh, all at the top of the scene: a scene
/// of one root node makes that node assimp's scene root instead (AModelOfOneObject)
std::string nodesWithMeshes(int count, const std::vector<std::string> &extras = std::vector<std::string>())
{
	std::string out;
	for (int i = 0; i < count; ++i)
	{
		out += NLMISC::toString("{\"name\":\"N%d\",\"mesh\":%d", i, i);
		if (i < (int)extras.size() && !extras[i].empty())
			out += ",\"extras\":" + extras[i];
		out += "},";
	}
	return out + "{\"name\":\"Empty\"}";
}

/// The roots of the scene of nodesWithMeshes(count)
std::string sceneNodes(int count)
{
	std::string out;
	for (int i = 0; i <= count; ++i)
		out += (i ? "," : "") + NLMISC::toString("%d", i);
	return out;
}

NL3D::CMaterial shapeMaterial(const CMeshUtilsScene &scene, const std::string &node)
{
	const CMeshUtilsShape *shape = findShape(scene, node);
	NL3D::CMeshBase *mesh = shape ? dynamic_cast<NL3D::CMeshBase *>(shape->Shape.getPtr()) : nullptr;
	return mesh && mesh->getNbMaterial() ? mesh->getMaterial(0) : NL3D::CMaterial();
}

std::string glbOf(const std::string &json)
{
	// the buffer goes into the binary chunk
	std::string text = json;
	const std::string uri = std::string(",\"uri\":\"data:application/octet-stream;base64,") + s_TriangleBuffer + "\"";
	text.replace(text.find(uri), uri.size(), "");
	while (text.size() % 4)
		text += ' ';
	std::string bin = NLMISC::base64::decode(s_TriangleBuffer);
	while (bin.size() % 4)
		bin += '\0';
	// the header (magic, version, total length), the JSON chunk and the binary chunk (length, type, data)
	std::string out = "glTF";
	const uint32 values[] = { 2, (uint32)(12 + 8 + text.size() + 8 + bin.size()), (uint32)text.size(), 0x4E4F534A };
	for (size_t v = 0; v < 4; ++v)
		for (int b = 0; b < 4; ++b)
			out += (char)((values[v] >> (8 * b)) & 0xff);
	out += text;
	const uint32 chunk[] = { (uint32)bin.size(), 0x004E4942 };
	for (size_t v = 0; v < 2; ++v)
		for (int b = 0; b < 4; ++b)
			out += (char)((chunk[v] >> (8 * b)) & 0xff);
	return out + bin;
}

} // namespace

TEST(CUTMeshUtilsSource, TheOrderOfThePlaces)
{
	// the model's sidecar, then the model file, then a library, then the conversion: every combination
	for (int mask = 0; mask < 8; ++mask)
	{
		const bool sidecar = (mask & 1) != 0, file = (mask & 2) != 0, library = (mask & 4) != 0;
		const TMeshUtilsMaterialSource expected = sidecar ? MeshUtilsSourceModelSidecar
		    : file                                        ? MeshUtilsSourceModelFile
		    : library                                     ? MeshUtilsSourceLibrary
		                                                  : MeshUtilsSourceConversion;
		EXPECT_EQ(expected, meshUtilsMaterialSource(sidecar, file, library)) << mask;
	}
}

TEST_F(CUTMeshUtilsScene, ModelFileMaterialsAreBoundByTheirPlace)
{
	// A has its own data, material 1 has no name but data, Dup has none, the second Dup repeats the name with
	// data of its own, Plain has none
	const std::string materials = namedMaterial("A", extrasOf(litMaterial(10, 20, 30))) + ",{\"extras\":" + extrasOf(unlitMaterial()) + "},"
	    + namedMaterial("Dup", "") + "," + namedMaterial("Dup", extrasOf(litMaterial(1, 2, 3))) + "," + namedMaterial("Plain", "{\"blender\":1}");
	m_Scratch.write("own.gltf", gltf(nodesWithMeshes(5), materials, oneMeshPerMaterial(5), sceneNodes(5)));
	CMeshUtilsScene scene;
	ASSERT_TRUE(importAndBuild(scene, settingsFor("own.gltf"))) << scene.error();
	EXPECT_TRUE(scene.messages().empty()) << scene.messages()[0];
	const std::vector<CMeshUtilsMaterial> &m = scene.materials();
	ASSERT_GE(m.size(), 5u);
	EXPECT_EQ(MeshUtilsMaterialModelFile, m[0].Binding);
	EXPECT_EQ(MeshUtilsSourceModelFile, m[0].Source);
	EXPECT_TRUE(m[0].InModelFile);
	EXPECT_EQ(MeshUtilsMaterialUnnamed, m[1].Binding);
	EXPECT_EQ(MeshUtilsSourceModelFile, m[1].Source);
	EXPECT_EQ(MeshUtilsMaterialFallback, m[2].Binding);
	EXPECT_EQ(MeshUtilsSourceConversion, m[2].Source);
	EXPECT_EQ(MeshUtilsMaterialDuplicate, m[3].Binding);
	EXPECT_EQ(MeshUtilsSourceModelFile, m[3].Source);
	EXPECT_EQ(MeshUtilsMaterialFallback, m[4].Binding);
	EXPECT_FALSE(m[4].InModelFile) << "extras without nel_* keys are no NeL data";
	EXPECT_EQ(materialBytes(litMaterial(10, 20, 30)), materialBytes(shapeMaterial(scene, "N0")));
	EXPECT_EQ(materialBytes(unlitMaterial()), materialBytes(shapeMaterial(scene, "N1")));
	EXPECT_TRUE(shapeMaterial(scene, "N2").isLighted());
	// the duplicate has its own material, not Dup's
	EXPECT_EQ(materialBytes(litMaterial(1, 2, 3)), materialBytes(shapeMaterial(scene, "N3")));

	// exportScene writes the same shapes
	CMeshUtilsSettings settings = settingsFor("own.gltf");
	settings.DestinationDirectoryPath = m_Scratch.dir() + "own_out/";
	ASSERT_EQ(EXIT_SUCCESS, exportScene(settings));
	for (int i = 0; i < 5; ++i)
	{
		const std::string name = NLMISC::toString("N%d", i);
		EXPECT_EQ(fileBytes(settings.DestinationDirectoryPath + name + ".shape"), shapeBytes(findShape(scene, name)->Shape)) << name;
	}

	// --no-nel-extras and a caller that reads the data itself leave it out
	for (int pass = 0; pass < 2; ++pass)
	{
		CMeshUtilsSettings off = settingsFor("own.gltf");
		if (pass)
			off.ModelExtras = false;
		else
			off.IgnoreNelExtras = true;
		CMeshUtilsScene without;
		ASSERT_TRUE(importAndBuild(without, off)) << without.error();
		EXPECT_EQ(MeshUtilsMaterialFallback, without.materials()[0].Binding);
		EXPECT_FALSE(without.materials()[0].InModelFile);
		EXPECT_TRUE(shapeMaterial(without, "N1").isLighted()) << "converted";
	}
}

TEST_F(CUTMeshUtilsScene, ModelFileMaterialsAssimpReordersOrLeavesOut)
{
	// assimp makes scene materials only of the materials the primitives use, in the order it meets them:
	// Unused is none, B (used by the first mesh) is scene material 0, C scene material 1
	std::vector<int> meshMaterials;
	meshMaterials.push_back(2);
	meshMaterials.push_back(1);
	const std::string materials = namedMaterial("Unused", extrasOf(litMaterial(9, 9, 9))) + "," + namedMaterial("C", extrasOf(unlitMaterial())) + ","
	    + namedMaterial("B", extrasOf(litMaterial(4, 5, 6)));
	m_Scratch.write("order.gltf", gltf(nodesWithMeshes(2), materials, meshMaterials, sceneNodes(2)));
	CMeshUtilsScene scene;
	ASSERT_TRUE(importAndBuild(scene, settingsFor("order.gltf"))) << scene.error();
	EXPECT_TRUE(scene.modelFileUnpaired().empty()) << scene.modelFileUnpaired();
	const CMeshUtilsMaterial *b = findMaterial(scene, "B");
	const CMeshUtilsMaterial *c = findMaterial(scene, "C");
	ASSERT_TRUE(b && c);
	EXPECT_EQ(2, b->FileIndex);
	EXPECT_EQ(1, c->FileIndex);
	EXPECT_FALSE(findMaterial(scene, "Unused"));
	EXPECT_EQ(materialBytes(litMaterial(4, 5, 6)), materialBytes(shapeMaterial(scene, "N0")));
	EXPECT_EQ(materialBytes(unlitMaterial()), materialBytes(shapeMaterial(scene, "N1")));
	// a file without NeL data pairs too: a writer knows where each material goes
	m_Scratch.write("plain_order.gltf", gltf(nodesWithMeshes(2), "{\"name\":\"X\"},{\"name\":\"Y\"},{\"name\":\"Z\"}", meshMaterials, sceneNodes(2)));
	CMeshUtilsScene plain;
	ASSERT_TRUE(importAndBuild(plain, settingsFor("plain_order.gltf"))) << plain.error();
	EXPECT_EQ(2, findMaterial(plain, "Z")->FileIndex);
	EXPECT_EQ(1, findMaterial(plain, "Y")->FileIndex);
}

TEST_F(CUTMeshUtilsScene, ModelFileMaterialsInEveryPairOfPlaces)
{
	// Stone: the library unlit, the model file lit 1 2 3, the sidecar lit 4 5 6, each pair and all three
	struct SCase
	{
		bool Library, File, Sidecar;
		TMeshUtilsMaterialSource Expected;
	};
	const SCase cases[] = {
		{ true, true, false, MeshUtilsSourceModelFile },
		{ true, false, true, MeshUtilsSourceModelSidecar },
		{ false, true, true, MeshUtilsSourceModelSidecar },
		{ true, true, true, MeshUtilsSourceModelSidecar },
		{ true, false, false, MeshUtilsSourceLibrary },
		{ false, true, false, MeshUtilsSourceModelFile },
		{ false, false, true, MeshUtilsSourceModelSidecar },
	};
	m_Scratch.write("library.gltf", "{\"asset\":{\"version\":\"2.0\"},\"materials\":[" + materialEntry("Stone", unlitMaterial()) + "]}");
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
	{
		const SCase &c = cases[i];
		m_Scratch.write("pair.gltf",
		    gltf(nodesWithMeshes(1), namedMaterial("Stone", c.File ? extrasOf(litMaterial(1, 2, 3)) : std::string()), oneMeshPerMaterial(1), sceneNodes(1)));
		const std::string sidecar = m_Scratch.dir() + "pair.nel.gltf";
		if (c.Sidecar)
			m_Scratch.write("pair.nel.gltf", "{\"materials\":[" + materialEntry("Stone", litMaterial(4, 5, 6)) + "]}");
		else
			NLMISC::CFile::deleteFile(sidecar);
		CMeshUtilsSettings settings = settingsFor("pair.gltf");
		if (c.Library)
			settings.MaterialSidecarPaths.push_back(m_Scratch.dir() + "library.gltf");
		CMeshUtilsScene scene;
		ASSERT_TRUE(importAndBuild(scene, settings)) << i << ": " << scene.error();
		EXPECT_EQ(c.Expected, scene.materials()[0].Source) << i;
		const NL3D::CMaterial expected = c.Expected == MeshUtilsSourceModelSidecar ? litMaterial(4, 5, 6)
		    : c.Expected == MeshUtilsSourceModelFile                               ? litMaterial(1, 2, 3)
		                                                                           : unlitMaterial();
		EXPECT_EQ(materialBytes(expected), materialBytes(shapeMaterial(scene, "N0"))) << i;
		// both in the sidecar and in the file: told once, not an error
		uint told = 0;
		for (size_t k = 0; k < scene.messages().size(); ++k)
			if (scene.messages()[k].find("both in the model's sidecar and in the model file") != std::string::npos)
				++told;
		EXPECT_EQ(c.File && c.Sidecar ? 1u : 0u, told) << i;
	}
	NLMISC::CFile::deleteFile(m_Scratch.dir() + "pair.nel.gltf");
}

TEST_F(CUTMeshUtilsScene, ModelFileMaterialsThatCannotBeUsed)
{
	struct SCase
	{
		std::string Extras;
		const char *Reason;
	};
	NL3D::CMaterial lit = litMaterial(1, 2, 3);
	std::string badFlags = extrasOf(lit);
	const size_t flags = badFlags.find("\"nel_flags\":") + 12;
	badFlags.replace(flags, badFlags.find(',', flags) - flags, "1.5");
	std::string badVersion = extrasOf(lit);
	badVersion.replace(badVersion.find("\"nel_mtl\":1"), 11, "\"nel_mtl\":2");
	const SCase cases[] = {
		{ badFlags, "nel_flags is not an integer" },
		{ badVersion, "the built nel_* keys do not reconstruct" },
	};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
	{
		m_Scratch.write("damaged.gltf", gltf(nodesWithMeshes(1), namedMaterial("M", cases[i].Extras), oneMeshPerMaterial(1), sceneNodes(1)));
		CMeshUtilsScene scene;
		EXPECT_FALSE(importScene(scene, settingsFor("damaged.gltf"))) << i;
		EXPECT_NE(std::string::npos, scene.error().find(cases[i].Reason)) << i << ": " << scene.error();
		EXPECT_NE(std::string::npos, scene.error().find("material 0 'M'")) << scene.error();
	}
	// only an authoring record: told, the material is converted; extras that are no object: data of another tool
	m_Scratch.write("record.gltf",
	    gltf(nodesWithMeshes(2), namedMaterial("M", "{\"nel_material_script\":{\"version\":15}}") + "," + namedMaterial("O", "[1,2]"),
	        oneMeshPerMaterial(2), sceneNodes(2)));
	CMeshUtilsScene scene;
	ASSERT_TRUE(importAndBuild(scene, settingsFor("record.gltf"))) << scene.error();
	EXPECT_EQ(MeshUtilsSourceConversion, scene.materials()[0].Source);
	EXPECT_EQ(MeshUtilsSourceConversion, scene.materials()[1].Source);
	EXPECT_TRUE(hasMessage(scene, "material 0 'M' has nel_* extras without built keys (nel_flags)"));
	EXPECT_EQ(1u, scene.messages().size());
}

TEST_F(CUTMeshUtilsScene, ModelFileNodes)
{
	// N0 is no shape, N1 an instance, N2 a shape the sidecar turns off; N3's own nel_shape false is turned on
	// again by the sidecar; keys the route does not read are told, the transform keys of the skeleton
	// exporter are not
	std::vector<std::string> extras;
	extras.push_back("{\"nel_shape\":false}");
	extras.push_back("{\"nel_instance_name\":\"inst\",\"nel_tx\":1.0}");
	extras.push_back("{\"nel_cast_shadows\":true}");
	extras.push_back("{\"nel_shape\":false}");
	std::string json = gltf(nodesWithMeshes(5, extras), "{\"name\":\"M\"}", std::vector<int>(5, 0), sceneNodes(5));
	json.replace(json.find("{\"version\":\"2.0\"}"), 17, "{\"version\":\"2.0\",\"extras\":{\"nel_skeleton_mode\":\"full\"}}");
	m_Scratch.write("nodes.gltf", json);
	{
		CMeshUtilsScene scene;
		ASSERT_TRUE(importAndBuild(scene, settingsFor("nodes.gltf"))) << scene.error();
		EXPECT_FALSE(findShape(scene, "N0"));
		EXPECT_FALSE(findShape(scene, "N1"));
		EXPECT_TRUE(findShape(scene, "N2"));
		EXPECT_FALSE(findShape(scene, "N3"));
		EXPECT_TRUE(findShape(scene, "N4"));
		EXPECT_TRUE(hasMessage(scene, "has node keys the assimp route does not read: nel_cast_shadows"));
		EXPECT_FALSE(hasMessage(scene, "nel_tx"));
		EXPECT_TRUE(hasMessage(scene, "has scene keys the assimp route does not read: nel_skeleton_mode"));
	}
	m_Scratch.write("nodes.nel.gltf", "{\"nodes\":[{\"name\":\"N2\",\"extras\":{\"nel_shape\":false}},{\"name\":\"N3\",\"extras\":{\"nel_shape\":true}}]}");
	{
		CMeshUtilsScene scene;
		ASSERT_TRUE(importAndBuild(scene, settingsFor("nodes.gltf"))) << scene.error();
		EXPECT_FALSE(findShape(scene, "N2"));
		EXPECT_TRUE(findShape(scene, "N3"));
		EXPECT_FALSE(findShape(scene, "N1")) << "the sidecar gives no instance name: the file's stays";
	}
	NLMISC::CFile::deleteFile(m_Scratch.dir() + "nodes.nel.gltf");
	// without reading the model's data, every node with a mesh is a shape
	CMeshUtilsSettings off = settingsFor("nodes.gltf");
	off.IgnoreNelExtras = true;
	CMeshUtilsScene all;
	ASSERT_TRUE(importAndBuild(all, off)) << all.error();
	EXPECT_EQ(5u, all.shapes().size());
}

TEST_F(CUTMeshUtilsScene, ModelFileSkeletonRootAndErrors)
{
	// The root and a bone key in the model file; the sidecar's bone key wins
	m_Scratch.write("rig.gltf",
	    gltf("{\"name\":\"Hips\",\"children\":[1],\"extras\":{\"nel_skeleton_root\":true}},{\"name\":\"Spine\",\"translation\":[0,0,1],"
	         "\"extras\":{\"nel_lodDisableDistance\":5,\"nel_unheritScale\":true}},{\"name\":\"Body\",\"mesh\":0}",
	        "{\"name\":\"M0\"}", oneMeshPerMaterial(1), "0,2"));
	{
		CMeshUtilsScene scene;
		ASSERT_TRUE(importAndBuild(scene, settingsFor("rig.gltf"))) << scene.error();
		ASSERT_TRUE(scene.skeleton());
		std::vector<NL3D::CBoneBase> bones;
		dynamic_cast<NL3D::CSkeletonShape *>(scene.skeleton().getPtr())->retrieve(bones);
		ASSERT_EQ(2u, bones.size());
		EXPECT_FLOAT_EQ(5.f, findBone(bones, "Spine")->LodDisableDistance);
		EXPECT_TRUE(findBone(bones, "Spine")->UnheritScale);
	}
	m_Scratch.write("rig.nel.gltf", "{\"nodes\":[{\"name\":\"Spine\",\"extras\":{\"nel_lodDisableDistance\":7.5}}]}");
	{
		CMeshUtilsScene scene;
		ASSERT_TRUE(importAndBuild(scene, settingsFor("rig.gltf"))) << scene.error();
		std::vector<NL3D::CBoneBase> bones;
		dynamic_cast<NL3D::CSkeletonShape *>(scene.skeleton().getPtr())->retrieve(bones);
		EXPECT_FLOAT_EQ(7.5f, findBone(bones, "Spine")->LodDisableDistance);
		EXPECT_TRUE(findBone(bones, "Spine")->UnheritScale) << "the file's key, the sidecar has none";
	}
	// a second root in the sidecar: refused, with both places
	m_Scratch.write("rig.nel.gltf", "{\"nodes\":[{\"name\":\"Body\",\"extras\":{\"nel_skeleton_root\":true}}]}");
	{
		CMeshUtilsScene scene;
		EXPECT_FALSE(importScene(scene, settingsFor("rig.gltf")));
		EXPECT_NE(std::string::npos, scene.error().find("are both the skeleton root")) << scene.error();
		EXPECT_NE(std::string::npos, scene.error().find("(by the model file)")) << scene.error();
		EXPECT_NE(std::string::npos, scene.error().find("(by the sidecar)")) << scene.error();
	}
	// the sidecar takes the root back: fine
	m_Scratch.write("rig.nel.gltf", "{\"nodes\":[{\"name\":\"Hips\",\"extras\":{\"nel_skeleton_root\":false}},{\"name\":\"Body\",\"extras\":{\"nel_skeleton_root\":true}}]}");
	{
		CMeshUtilsScene scene;
		ASSERT_TRUE(importAndBuild(scene, settingsFor("rig.gltf"))) << scene.error();
		std::vector<NL3D::CBoneBase> bones;
		dynamic_cast<NL3D::CSkeletonShape *>(scene.skeleton().getPtr())->retrieve(bones);
		ASSERT_EQ(1u, bones.size());
		EXPECT_EQ("Body", bones[0].Name);
	}
	NLMISC::CFile::deleteFile(m_Scratch.dir() + "rig.nel.gltf");
	// a key of the wrong type, two roots in the file
	struct SCase
	{
		const char *Nodes;
		const char *Reason;
	};
	const SCase cases[] = {
		{ "{\"name\":\"N0\",\"mesh\":0,\"extras\":{\"nel_shape\":\"no\"}}", "node 0 'N0': nel_shape is not true or false" },
		{ "{\"name\":\"N0\",\"mesh\":0,\"extras\":{\"nel_skeleton_root\":true}},{\"extras\":{\"nel_skeleton_root\":true}}",
		    "makes both node 0 and node 1 the skeleton root" },
	};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
	{
		m_Scratch.write("bad_nodes.gltf", gltf(cases[i].Nodes, "{\"name\":\"M\"}", oneMeshPerMaterial(1), i ? "0,1" : "0"));
		CMeshUtilsScene scene;
		EXPECT_FALSE(importScene(scene, settingsFor("bad_nodes.gltf"))) << i;
		EXPECT_NE(std::string::npos, scene.error().find(cases[i].Reason)) << i << ": " << scene.error();
	}
}

TEST_F(CUTMeshUtilsScene, BinaryGltfCarriesItsData)
{
	// the JSON chunk of a .glb is read the same way
	std::vector<std::string> extras(1, "{\"nel_shape\":false}");
	const std::string json = gltf(nodesWithMeshes(2, extras), namedMaterial("A", extrasOf(unlitMaterial())) + "," + namedMaterial("B", ""),
	    oneMeshPerMaterial(2), sceneNodes(2));
	m_Scratch.write("model.glb", glbOf(json));
	CMeshUtilsScene scene;
	ASSERT_TRUE(importAndBuild(scene, settingsFor("model.glb"))) << scene.error();
	EXPECT_FALSE(findShape(scene, "N0"));
	ASSERT_TRUE(findShape(scene, "N1"));
	EXPECT_EQ(MeshUtilsSourceModelFile, scene.materials()[0].Source);
	EXPECT_EQ(MeshUtilsSourceConversion, scene.materials()[1].Source);
	// a .glb whose sidecar is 'model.glb.nel.gltf' wins over the file
	m_Scratch.write("model.glb.nel.gltf", "{\"materials\":[" + materialEntry("A", litMaterial(9, 9, 9)) + "]}");
	CMeshUtilsScene withSidecar;
	ASSERT_TRUE(importAndBuild(withSidecar, settingsFor("model.glb"))) << withSidecar.error();
	EXPECT_EQ(MeshUtilsSourceModelSidecar, withSidecar.materials()[0].Source);
	NLMISC::CFile::deleteFile(m_Scratch.dir() + "model.glb.nel.gltf");
}

TEST_F(CUTMeshUtilsScene, FileOfTheMaxConverterThroughTheAssimpImport)
{
	// asset.extras.nel_source: the exact route reads the other keys, the assimp import tells nothing of them
	std::vector<std::string> extras(1, "{\"nel_shape\":true,\"nel_cast_shadows\":true,\"nel_lod_dist_max\":300.0}");
	std::string json = gltf(nodesWithMeshes(1, extras), namedMaterial("A", extrasOf(unlitMaterial())), oneMeshPerMaterial(1), sceneNodes(1));
	const std::string plain = json;
	json.replace(json.find("{\"version\":\"2.0\"}"), 17,
	    "{\"version\":\"2.0\",\"extras\":{\"nel_source\":\"a.max\",\"nel_layout\":" + NLMISC::toString(NLGLTF::NelDataLayout) + ",\"nel_igs\":[]}}");
	m_Scratch.write("converted.gltf", json);
	CMeshUtilsScene scene;
	ASSERT_TRUE(importAndBuild(scene, settingsFor("converted.gltf"))) << scene.error();
	EXPECT_TRUE(scene.messages().empty()) << scene.messages()[0];
	EXPECT_EQ(MeshUtilsSourceModelFile, scene.materials()[0].Source);
	EXPECT_EQ(materialBytes(unlitMaterial()), materialBytes(shapeMaterial(scene, "N0")));

	// A file of the converter from before the layout 4 has its texture coordinates without the placement of the
	// maps, and does not keep the placement of a material that does not export its texture matrix: said for every
	// such file, with its layout (1 for a file without the member), and the file is built as it is
	const char *const older[2][2] = { { ",\"nel_layout\":3", "has the layout 3 of the NeL data" }, { "", "has the layout 1 of the NeL data" } };
	for (size_t i = 0; i < 2; ++i)
	{
		std::string before = plain;
		before.replace(before.find("{\"version\":\"2.0\"}"), 17,
		    std::string("{\"version\":\"2.0\",\"extras\":{\"nel_source\":\"a.max\"") + older[i][0] + ",\"nel_igs\":[]}}");
		m_Scratch.write("converted_before.gltf", before);
		CMeshUtilsScene told;
		ASSERT_TRUE(importAndBuild(told, settingsFor("converted_before.gltf"))) << told.error();
		ASSERT_EQ(1u, told.messages().size());
		EXPECT_TRUE(hasMessage(told, std::string("converted_before.gltf' ") + older[i][1] + ", from before the placement of a map")) << told.messages()[0];
		EXPECT_TRUE(hasMessage(told, "the file does not say whether it has such a map. Convert the .max file to glTF again")) << told.messages()[0];
		EXPECT_EQ(materialBytes(unlitMaterial()), materialBytes(shapeMaterial(told, "N0")));
	}
	EXPECT_EQ("", NLGLTF::unplacedTexCoordsNote(NLGLTF::NelDataLayout));
	EXPECT_EQ("", NLGLTF::unplacedTexCoordsNote(4));
}

// A glTF of the .max converter that a tool saved without the mark of such a file (asset.extras.nel_source) is refused,
// with the mark of the converter it still has and the remedy: its nodes would be read with the meaning another model
// gives their properties (an instance name keeps a node of another model from giving a shape)
TEST_F(CUTMeshUtilsScene, AGltfOfTheConverterThatLostItsMarkIsRefused)
{
	struct SCase
	{
		const char *NodeExtras;
		const char *AssetExtras;
		const char *Reason;
	};
	const SCase cases[] = {
		{ "{\"nel_class\":\"mesh\",\"nel_props\":{\"instance.name\":\"crate_01\"}}", "", "node 0 'N0' has nel_class," },
		{ "{\"nel_props\":{\"instance.name\":\"crate_01\"},\"nel_props_converted\":{}}", "", "node 0 'N0' has nel_props_converted," },
		{ "{\"nel_props\":{\"instance.name\":\"crate_01\"}}", ",\"extras\":{\"nel_layout\":3}", "has nel_layout in asset.extras" },
	};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
	{
		std::string json = gltf(nodesWithMeshes(1, std::vector<std::string>(1, cases[i].NodeExtras)), namedMaterial("A", ""), oneMeshPerMaterial(1), sceneNodes(1));
		json.replace(json.find("{\"version\":\"2.0\"}"), 17, std::string("{\"version\":\"2.0\"") + cases[i].AssetExtras + "}");
		m_Scratch.write("lost_mark.gltf", json);
		CMeshUtilsScene scene;
		EXPECT_FALSE(importScene(scene, settingsFor("lost_mark.gltf"))) << i;
		EXPECT_NE(std::string::npos, scene.error().find(cases[i].Reason)) << i << ": " << scene.error();
		EXPECT_NE(std::string::npos, scene.error().find("Convert the .max file to glTF again, or put nel_source back into asset.extras")) << scene.error();
	}
	// without a mark of the converter the file is a model of another tool, whose instance name places the node
	m_Scratch.write("lost_mark.gltf", gltf(nodesWithMeshes(1, std::vector<std::string>(1, cases[2].NodeExtras)), namedMaterial("A", ""), oneMeshPerMaterial(1), sceneNodes(1)));
	CMeshUtilsScene scene;
	ASSERT_TRUE(importAndBuild(scene, settingsFor("lost_mark.gltf"))) << scene.error();
	EXPECT_FALSE(findShape(scene, "N0"));
}

// What the export of a glTF of the converter leaves out once a property of a node changed: the outputs the file holds that
// the property may change, but the zones of a ligo brick for Don't export; and the multi-LOD shapes a node is a level of
TEST(CUTMeshUtilsGltfOfTheConverter, TheOutputsAChangeReachesAndTheShapesOfTheLevels)
{
	using namespace NLSCENEPROPS;
	NLGLTF::CJsonValue zone, brick;
	ASSERT_TRUE(zone.parse("{\"asset\":{\"extras\":{\"nel_source\":\"a.max\",\"nel_zones\":[{\"name\":\"zones/a\"}],\"nel_igs\":[]}}}"));
	ASSERT_TRUE(brick.parse("{\"asset\":{\"extras\":{\"nel_source\":\"a.max\",\"nel_zones\":[{\"name\":\"zoneligos/a\"}],\"nel_igs\":[]}}}"));
	EXPECT_EQ((uint32)KeptZones, nelGltfKeptOutputsChangedBy(zone, DontExport));
	EXPECT_EQ(0u, nelGltfKeptOutputsChangedBy(brick, DontExport));
	EXPECT_EQ((uint32)KeptInstanceGroups, nelGltfKeptOutputsChangedBy(brick, Collision));
	EXPECT_EQ(0u, nelGltfKeptOutputsChangedBy(brick, BoneUnheritScale));
	// the levels by the name of the scene, the case aside; a list that names a name two nodes have names none; a shape the
	// file holds whole has no levels
	NLGLTF::CJsonValue root;
	ASSERT_TRUE(root.parse("{\"nodes\":["
	                       "{\"name\":\"Master\",\"extras\":{\"nel_shape_name\":\"master\",\"nel_lod_count\":2,\"nel_lod_name_0\":\"lod1\",\"nel_lod_name_1\":\"LOD2\"}},"
	                       "{\"name\":\"Lod1\"},{\"name\":\"renamed\",\"extras\":{\"nel_name\":\"Lod2\"}},"
	                       "{\"name\":\"Other\",\"extras\":{\"nel_shape_name\":\"other\",\"nel_lod_count\":2,\"nel_lod_name_0\":\"Lod1\",\"nel_lod_name_1\":\"Twin\"}},"
	                       "{\"name\":\"Twin\"},{\"name\":\"twin\"},"
	                       "{\"name\":\"Whole\",\"extras\":{\"nel_shape_name\":\"whole\",\"nel_shape_class\":\"water\",\"nel_lod_count\":1,\"nel_lod_name_0\":\"Lod1\"}}]}"));
	std::vector<std::vector<uint>> masters;
	nelGltfLodMasters(root, masters);
	ASSERT_EQ(7u, masters.size());
	EXPECT_EQ(std::vector<uint>(1, 0), masters[1]);
	EXPECT_EQ(std::vector<uint>(1, 0), masters[2]);
	EXPECT_TRUE(masters[0].empty());
	EXPECT_TRUE(masters[4].empty() && masters[5].empty());
}

TEST_F(CUTMeshUtilsScene, TheExactRouteRefusesNamesThatCannotNameAFile)
{
	// A file of the converter whose names would put files into other folders, beside names that are fine (whose bytes are an
	// instance group and a zone, as the export writes only bytes that read as their class)
	const std::string blob = "\"data\":\"4e454c00\"";
	std::string igBlob, zoneBlob;
	{
		NL3D::CInstanceGroup ig;
		ig.build(NLMISC::CVector::Null, NL3D::CInstanceGroup::TInstanceArray(), std::vector<NL3D::CCluster>(), std::vector<NL3D::CPortal>());
		NLMISC::CMemStream stream(false);
		ig.serial(stream);
		igBlob = "\"data\":\"" + NLGLTF::bytesToHex(std::vector<uint8>(stream.buffer(), stream.buffer() + stream.length())) + "\"";
		NL3D::CZone zone;
		zone.build(1, std::vector<NL3D::CPatchInfo>(), std::vector<NL3D::CBorderVertex>());
		NLMISC::CMemStream zoneStream(false);
		zone.serial(zoneStream);
		zoneBlob = "\"data\":\"" + NLGLTF::bytesToHex(std::vector<uint8>(zoneStream.buffer(), zoneStream.buffer() + zoneStream.length())) + "\"";
	}
	const std::string json = "{\"asset\":{\"version\":\"2.0\",\"extras\":{\"nel_source\":\"a.max\",\"nel_igs\":[{\"name\":\"..\\\\..\\\\escape_ig\","
	    + blob + "},{\"name\":\"Tour d'\xC3\xA9t\xC3\xA9.v2\"," + igBlob + "}],\"nel_anim\":{\"name\":\"nul\"," + blob
	    + "},\"nel_vegets\":[{\"name\":\"a/escape_veget\"," + blob + "}],\"nel_swt\":{\"name\":\"c:escape\"," + blob
	    + "},\"nel_zones\":[{\"name\":\"zones/../../escape.zone\"," + blob + "},{\"name\":\"other/escape.zone\"," + blob
	    + "},{\"name\":\"zones/fine.zone\"," + zoneBlob + "}]}},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],"
	    + "\"nodes\":[{\"name\":\"Box\",\"extras\":{\"nel_shape\":true,\"nel_shape_name\":\"../../escape_shape\"}}]}";
	m_Scratch.write("conv/a.gltf", json);
	CMeshUtilsSettings settings;
	settings.SourceFilePath = m_Scratch.dir() + "conv/a.gltf";
	settings.DestinationDirectoryPath = m_Scratch.mkdir("out/x/shape");
	testing::internal::CaptureStderr();
	const int ret = exportNelGltfScene(settings);
	const std::string err = testing::internal::GetCapturedStderr();
	EXPECT_EQ(EXIT_FAILURE, ret) << err;
	const std::string source = "ERROR: " + settings.SourceFilePath + ": ";
	const std::string expected[] = { source + "node 'Box': its shape name '../../escape_shape' cannot name its shape file, as it holds '/'",
		source + "instance group '..\\..\\escape_ig': its name cannot name its file, as it holds '\\'",
		source + "animation 'nul': its name cannot name its file, as it is the name of a device on Windows",
		source + "nel_vegets 'a/escape_veget': its name cannot name its file, as it holds '/'",
		source + "nel_swt 'c:escape': its name cannot name its file, as it holds ':'",
		source + "zone 'zones/../../escape.zone': its name cannot name its file, as it holds '/'",
		"ERROR: zone 'other/escape.zone': it is neither zones/<name>.zone nor zoneligos/<name>.ligozone" };
	for (size_t i = 0; i < sizeof(expected) / sizeof(expected[0]); ++i)
		EXPECT_NE(std::string::npos, err.find(expected[i])) << expected[i] << "\n"
		                                                    << err;

	// the names that are fine are written, nothing of the others anywhere
	EXPECT_TRUE(NLMISC::CFile::fileExists(settings.DestinationDirectoryPath + "Tour d'\xC3\xA9t\xC3\xA9.v2.ig"));
	EXPECT_TRUE(NLMISC::CFile::fileExists(settings.DestinationDirectoryPath + "zones/fine.zone"));
	std::vector<std::string> files;
	NLMISC::CPath::getPathContent(m_Scratch.dir(), true, false, true, files, nullptr, true);
	for (size_t i = 0; i < files.size(); ++i)
	{
		EXPECT_EQ(std::string::npos, NLMISC::CFile::getFilename(files[i]).find("escape")) << files[i];
		EXPECT_NE("nul.anim", NLMISC::CFile::getFilename(files[i])) << files[i];
	}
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

TEST_F(CUTMeshUtilsScene, AModelOfOneObject)
{
	// one node at the top of the scene: assimp makes it the root of its scene, which is built too, under
	// its name; the file is exported as it is built
	const std::string one = gltf("{\"name\":\"Cube\",\"mesh\":0,\"translation\":[1,2,3]}", "{\"name\":\"M\"}", oneMeshPerMaterial(1), "0");
	m_Scratch.write("cube.gltf", one);
	m_Scratch.write("cube.glb", glbOf(one));
	m_Scratch.write("cube.obj", "o Cube\nv 0 0 0\nv 1 0 0\nv 0 1 0\nvn 0 0 1\nf 1//1 2//1 3//1\n");
	m_Scratch.write("plain.obj", "v 0 0 0\nv 1 0 0\nv 0 1 0\nvn 0 0 1\nf 1//1 2//1 3//1\n");
	const char *files[] = { "cube.gltf", "cube.glb", "cube.obj", "plain.obj" };
	for (size_t f = 0; f < sizeof(files) / sizeof(files[0]); ++f)
	{
		SCOPED_TRACE(files[f]);
		CMeshUtilsSettings settings = settingsFor(files[f]);
		settings.DestinationDirectoryPath = m_Scratch.dir() + "out_" + NLMISC::CFile::getFilenameWithoutExtension(files[f]) + "_"
		    + NLMISC::CFile::getExtension(files[f]) + "/";
		CMeshUtilsScene scene;
		ASSERT_TRUE(importAndBuild(scene, settings)) << scene.error();
		ASSERT_EQ(1u, scene.shapes().size());
		const CMeshUtilsShape &shape = scene.shapes()[0];
		ASSERT_TRUE(shape.Shape);
		ASSERT_EQ(1u, shape.Slots.size());
		EXPECT_TRUE(scene.materials()[shape.Slots[0].MaterialIndex].Used);
		EXPECT_TRUE(scene.nodeIssues().empty());
		if (NLMISC::CFile::getExtension(files[f]) != "obj")
		{
			EXPECT_EQ("Cube", shape.Name);
			EXPECT_EQ("M", shape.Slots[0].MaterialName);
			EXPECT_LT((shape.WorldMatrix.getPos() - NLMISC::CVector(1.f, 2.f, 3.f)).norm(), 1e-5f);
		}
		ASSERT_TRUE(exportSceneFiles(scene));
		EXPECT_TRUE(NLMISC::CFile::fileExists(settings.DestinationDirectoryPath + shape.Name + ".shape")) << shape.Name;
	}
}

TEST_F(CUTMeshUtilsScene, TheRootNodeOfTheScene)
{
	// a glTF node without a name is named by assimp ('nodes[0]')
	m_Scratch.write("unnamed_node.gltf", gltf("{\"mesh\":0}", "{\"name\":\"M\"}", oneMeshPerMaterial(1), "0"));
	{
		CMeshUtilsScene scene;
		ASSERT_TRUE(importAndBuild(scene, settingsFor("unnamed_node.gltf"))) << scene.error();
		ASSERT_EQ(1u, scene.shapes().size());
		EXPECT_FALSE(scene.shapes()[0].Name.empty());
	}
	// a root node without a name (a PLY file is one mesh on the root): the shape is named after the model
	// file, and a message says so
	m_Scratch.write("unnamed_root.ply", "ply\nformat ascii 1.0\nelement vertex 3\nproperty float x\nproperty float y\nproperty float z\n"
	                                    "element face 1\nproperty list uchar int vertex_indices\nend_header\n0 0 0\n1 0 0\n0 1 0\n3 0 1 2\n");
	{
		CMeshUtilsScene scene;
		ASSERT_TRUE(importAndBuild(scene, settingsFor("unnamed_root.ply"))) << scene.error();
		ASSERT_EQ(1u, scene.shapes().size());
		EXPECT_EQ("unnamed_root", scene.shapes()[0].Name);
		EXPECT_TRUE(hasMessage(scene, "named after the model file, 'unnamed_root'")) << (scene.messages().empty() ? std::string() : scene.messages()[0]);
		CMeshUtilsSettings settings = settingsFor("unnamed_root.ply");
		settings.DestinationDirectoryPath = m_Scratch.dir() + "out_unnamed_root/";
		EXPECT_EQ(EXIT_SUCCESS, exportScene(settings));
		EXPECT_TRUE(NLMISC::CFile::fileExists(settings.DestinationDirectoryPath + "unnamed_root.shape"));
	}
	// the node properties of the sidecar reach it by its name
	m_Scratch.write("hidden.gltf", gltf("{\"name\":\"Hidden\",\"mesh\":0}", "{\"name\":\"M\"}", oneMeshPerMaterial(1), "0"));
	m_Scratch.write("hidden.nel.gltf", "{\"nodes\":[{\"name\":\"Hidden\",\"extras\":{\"nel_shape\":false}}]}");
	{
		CMeshUtilsScene scene;
		ASSERT_TRUE(importAndBuild(scene, settingsFor("hidden.gltf"))) << scene.error();
		EXPECT_TRUE(scene.shapes().empty());
	}
	// a root of the name of a node below it: that node keeps the shape of the name, the root's meshes are
	// told and not built
	m_Scratch.write("twice.gltf", gltf("{\"name\":\"A\",\"mesh\":0,\"children\":[1]},{\"name\":\"A\",\"mesh\":1}", "{\"name\":\"M\"},{\"name\":\"N\"}", oneMeshPerMaterial(2), "0"));
	CMeshUtilsScene scene;
	ASSERT_TRUE(importAndBuild(scene, settingsFor("twice.gltf"))) << scene.error();
	ASSERT_EQ(1u, scene.shapes().size());
	EXPECT_EQ("A", scene.shapes()[0].Name);
	EXPECT_EQ("N", scene.shapes()[0].Slots[0].MaterialName);
	ASSERT_EQ(1u, scene.nodeIssues().size());
	EXPECT_EQ(CMeshUtilsNodeIssue::DuplicateName, scene.nodeIssues()[0].Kind);
	EXPECT_NE(std::string::npos, scene.nodeIssues()[0].Message.find("root node")) << scene.nodeIssues()[0].Message;
}

TEST_F(CUTMeshUtilsScene, TheRootNodeIsANodeForTheRulesOfNodes)
{
	// the one node at the top of the file, which assimp makes the root of its scene: the skeleton root by its
	// own extras in the model file (before, only the nodes below the root were asked)
	const std::string withKey = gltf("{\"name\":\"Hips\",\"children\":[1,2],\"extras\":{\"nel_skeleton_root\":true}},{\"name\":\"Spine\",\"translation\":[0,0,1]},"
	                                 "{\"name\":\"Body\",\"mesh\":0}",
	    "{\"name\":\"M0\"}", oneMeshPerMaterial(1), "0");
	const std::string without = gltf("{\"name\":\"Hips\",\"children\":[1,2]},{\"name\":\"Spine\",\"translation\":[0,0,1]},{\"name\":\"Body\",\"mesh\":0}",
	    "{\"name\":\"M0\"}", oneMeshPerMaterial(1), "0");
	m_Scratch.write("root_rig.gltf", withKey);
	{
		CMeshUtilsScene scene;
		ASSERT_TRUE(importAndBuild(scene, settingsFor("root_rig.gltf"))) << scene.error();
		ASSERT_TRUE(scene.skeleton());
		std::vector<NL3D::CBoneBase> bones;
		dynamic_cast<NL3D::CSkeletonShape *>(scene.skeleton().getPtr())->retrieve(bones);
		ASSERT_EQ(3u, bones.size());
		EXPECT_EQ("Hips", bones[0].Name);
		EXPECT_EQ(-1, bones[0].FatherId);
		EXPECT_TRUE(findShape(scene, "Body"));
	}
	// and by the sidecar, which also gives its bone keys; the entry is the model's, not one it has not
	m_Scratch.write("root_rig.gltf", without);
	{
		CMeshUtilsScene scene;
		ASSERT_TRUE(importAndBuild(scene, settingsFor("root_rig.gltf"))) << scene.error();
		EXPECT_FALSE(scene.skeleton()) << "no root without the key";
	}
	m_Scratch.write("root_rig.nel.gltf", "{\"nodes\":[{\"name\":\"Hips\",\"extras\":{\"nel_skeleton_root\":true,\"nel_unheritScale\":true}}]}");
	{
		CMeshUtilsScene scene;
		ASSERT_TRUE(importAndBuild(scene, settingsFor("root_rig.gltf"))) << scene.error();
		ASSERT_TRUE(scene.skeleton());
		std::vector<NL3D::CBoneBase> bones;
		dynamic_cast<NL3D::CSkeletonShape *>(scene.skeleton().getPtr())->retrieve(bones);
		ASSERT_EQ(3u, bones.size());
		ASSERT_TRUE(findBone(bones, "Hips"));
		EXPECT_TRUE(findBone(bones, "Hips")->UnheritScale);
		EXPECT_TRUE(scene.messages().empty()) << scene.messages()[0];
	}
	// one root: the root's own key and a sidecar's on another node are two
	m_Scratch.write("root_rig.gltf", withKey);
	m_Scratch.write("root_rig.nel.gltf", "{\"nodes\":[{\"name\":\"Spine\",\"extras\":{\"nel_skeleton_root\":true}}]}");
	{
		CMeshUtilsScene scene;
		EXPECT_FALSE(importScene(scene, settingsFor("root_rig.gltf")));
		EXPECT_NE(std::string::npos, scene.error().find("'Hips' (by the model file) and 'Spine' (by the sidecar) are both the skeleton root")) << scene.error();
	}
	NLMISC::CFile::deleteFile(m_Scratch.dir() + "root_rig.nel.gltf");

	// a root without a name that holds meshes goes by the model's stem, as its shape: the sidecar entry of
	// that name is its own
	m_Scratch.write("stem_root.ply", "ply\nformat ascii 1.0\nelement vertex 3\nproperty float x\nproperty float y\nproperty float z\n"
	                                 "element face 1\nproperty list uchar int vertex_indices\nend_header\n0 0 0\n1 0 0\n0 1 0\n3 0 1 2\n");
	m_Scratch.write("stem_root.ply.nel.gltf", "{\"nodes\":[{\"name\":\"stem_root\",\"extras\":{\"nel_shape\":false}}]}");
	CMeshUtilsScene scene;
	ASSERT_TRUE(importAndBuild(scene, settingsFor("stem_root.ply"))) << scene.error();
	EXPECT_TRUE(scene.shapes().empty());
	EXPECT_FALSE(hasMessage(scene, "which the model has not"));
}

TEST_F(CUTMeshUtilsScene, AGltfNestedDeepIsNotHandedToTheImporter)
{
	// the root, "nodes" and the node are three levels; the extras hold the others
	const std::vector<int> meshMaterials(1, 0);
	for (int depth = MeshUtilsMaxGltfNesting; depth <= MeshUtilsMaxGltfNesting + 1; ++depth)
	{
		SCOPED_TRACE(depth);
		std::string extras = "1";
		for (int i = 0; i < depth - 3; ++i)
			extras = "{\"k\":" + extras + "}";
		m_Scratch.write("deep.gltf", gltf("{\"name\":\"N\",\"mesh\":0,\"extras\":" + extras + "}", "{\"name\":\"M\"}", meshMaterials, "0"));
		CMeshUtilsScene scene;
		std::vector<CMeshUtilsLight> lights;
		std::string error;
		if (depth <= MeshUtilsMaxGltfNesting)
		{
			EXPECT_TRUE(importAndBuild(scene, settingsFor("deep.gltf"))) << scene.error();
			EXPECT_TRUE(readSceneLights(m_Scratch.dir() + "deep.gltf", lights, error)) << error;
			continue;
		}
		EXPECT_FALSE(importScene(scene, settingsFor("deep.gltf")));
		EXPECT_NE(std::string::npos, scene.error().find(NLMISC::toString("nests %d arrays and objects deep (at line 1, column", depth))) << scene.error();
		EXPECT_FALSE(readSceneLights(m_Scratch.dir() + "deep.gltf", lights, error));
		EXPECT_NE(std::string::npos, error.find("flatten the extras")) << error;
	}
	// a JSON text that cannot be found cannot be counted
	m_Scratch.write("bom.gltf", "\xEF\xBB\xBF" + gltf("{\"name\":\"N\",\"mesh\":0}", "{\"name\":\"M\"}", meshMaterials, "0"));
	CMeshUtilsScene scene;
	EXPECT_FALSE(importScene(scene, settingsFor("bom.gltf")));
	EXPECT_NE(std::string::npos, scene.error().find("its nesting cannot be counted")) << scene.error();
}

TEST_F(CUTMeshUtilsScene, TheWrapModesOfATextureAreTheSamplers)
{
	// a converted material takes the U mode from wrapS and the V mode from wrapT of the glTF sampler
	const int modes[][2] = { { 10497, 33071 }, { 33071, 10497 }, { 33071, 33071 }, { 10497, 10497 } };
	for (size_t i = 0; i < sizeof(modes) / sizeof(modes[0]); ++i)
	{
		SCOPED_TRACE(i);
		std::string json = gltf(nodesWithMeshes(1), "{\"name\":\"M\",\"pbrMetallicRoughness\":{\"baseColorTexture\":{\"index\":0}}}", oneMeshPerMaterial(1),
		    sceneNodes(1));
		json.insert(json.size() - 1, NLMISC::toString(",\"textures\":[{\"sampler\":0,\"source\":0}],\"images\":[{\"uri\":\"wrap.png\"}],"
		                                              "\"samplers\":[{\"wrapS\":%d,\"wrapT\":%d}]",
		                                 modes[i][0], modes[i][1]));
		m_Scratch.write("wrap.gltf", json);
		CMeshUtilsScene scene;
		ASSERT_TRUE(importAndBuild(scene, settingsFor("wrap.gltf"))) << scene.error();
		const NL3D::CMaterial material = shapeMaterial(scene, "N0");
		const NL3D::ITexture *texture = const_cast<NL3D::CMaterial &>(material).getTexture(0);
		ASSERT_TRUE(texture);
		EXPECT_EQ(modes[i][0] == 33071 ? NL3D::ITexture::Clamp : NL3D::ITexture::Repeat, texture->getWrapS());
		EXPECT_EQ(modes[i][1] == 33071 ? NL3D::ITexture::Clamp : NL3D::ITexture::Repeat, texture->getWrapT());
	}
}

namespace {

// One triangle with two sets of texture coordinates, as a glTF stores them (V down from the top of the picture)
const float s_UvTrianglePositions[3][3] = { { 0.f, 0.f, 0.f }, { 1.f, 0.f, 0.f }, { 0.f, 1.f, 0.f } };
const float s_UvTriangleUv0[3][2] = { { 0.f, 0.f }, { 1.f, 0.25f }, { 0.5f, 1.f } };
const float s_UvTriangleUv1[3][2] = { { 0.25f, 0.75f }, { -0.5f, 2.f }, { 0.75f, 0.5f } };

/// The triangle with TEXCOORD_0 and TEXCOORD_1, its node alone at the top of the file; assetExtras goes into "asset"
std::string uvTriangleGltf(const std::string &assetExtras)
{
	// positions, normals, TEXCOORD_0, TEXCOORD_1, indices (uint16, padded)
	const float normals[3][3] = { { 0.f, 0.f, 1.f }, { 0.f, 0.f, 1.f }, { 0.f, 0.f, 1.f } };
	const uint16 indices[4] = { 0, 1, 2, 0 };
	std::string bin;
	bin.append((const char *)s_UvTrianglePositions, sizeof(s_UvTrianglePositions));
	bin.append((const char *)normals, sizeof(normals));
	bin.append((const char *)s_UvTriangleUv0, sizeof(s_UvTriangleUv0));
	bin.append((const char *)s_UvTriangleUv1, sizeof(s_UvTriangleUv1));
	bin.append((const char *)indices, sizeof(indices));
	return "{\"asset\":{\"version\":\"2.0\"" + assetExtras + "},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],\"nodes\":[{\"name\":\"Tri\",\"mesh\":0}],"
	    + "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"NORMAL\":1,\"TEXCOORD_0\":2,\"TEXCOORD_1\":3},\"indices\":4,\"material\":0}]}],"
	    + "\"materials\":[{\"name\":\"M\"}],\"buffers\":[{\"byteLength\":" + NLMISC::toString((uint)bin.size())
	    + ",\"uri\":\"data:application/octet-stream;base64," + NLMISC::base64::encode(bin) + "\"}],"
	    + "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":36},{\"buffer\":0,\"byteOffset\":36,\"byteLength\":36},"
	    + "{\"buffer\":0,\"byteOffset\":72,\"byteLength\":24},{\"buffer\":0,\"byteOffset\":96,\"byteLength\":24},"
	    + "{\"buffer\":0,\"byteOffset\":120,\"byteLength\":6}],"
	    + "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\",\"min\":[0,0,0],\"max\":[1,1,0]},"
	    + "{\"bufferView\":1,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"},{\"bufferView\":2,\"componentType\":5126,\"count\":3,\"type\":\"VEC2\"},"
	    + "{\"bufferView\":3,\"componentType\":5126,\"count\":3,\"type\":\"VEC2\"},{\"bufferView\":4,\"componentType\":5123,\"count\":3,\"type\":\"SCALAR\"}]}";
}

/// The texture coordinates of a stage at the vertex of the built mesh at a position
bool uvAt(const NL3D::IShape *shape, const NLMISC::CVector &position, uint8 stage, NLMISC::CUV &uv)
{
	const NL3D::CMesh *mesh = dynamic_cast<const NL3D::CMesh *>(shape);
	if (!mesh)
		return false;
	const NL3D::CVertexBuffer &vb = mesh->getVertexBuffer();
	if (!(vb.getVertexFormat() & (NL3D::CVertexBuffer::TexCoord0Flag << stage)))
		return false;
	NL3D::CVertexBufferRead vba;
	vb.lock(vba);
	for (uint i = 0; i < vb.getNumVertices(); ++i)
	{
		if ((*vba.getVertexCoordPointer(i) - position).norm() < 1e-6f)
		{
			uv = *vba.getTexCoordPointer(i, stage);
			return true;
		}
	}
	return false;
}

} // namespace

TEST_F(CUTMeshUtilsScene, TextureCoordinatesComeInTheVOfNel)
{
	// NeL's V goes down from the top of the picture, as a glTF's does; assimp gives V up from the bottom (it turns a
	// glTF's over as it reads it, and keeps an OBJ's, which goes up already): the build takes it back with 1 - v.
	// With -v, every coordinate was one unit off: the same texel while the texture repeats, but with the texture
	// clamped in V the top row of the picture all over the faces
	m_Scratch.write("uv.gltf", uvTriangleGltf(""));
	// a glTF of the .max converter, which writes NeL's coordinates as they are, through this route (the view of the
	// material editor)
	m_Scratch.write("uv_converter.gltf", uvTriangleGltf(",\"extras\":{\"nel_source\":\"a.max\",\"nel_igs\":[]}"));
	const char *gltfFiles[] = { "uv.gltf", "uv_converter.gltf" };
	for (size_t f = 0; f < sizeof(gltfFiles) / sizeof(gltfFiles[0]); ++f)
	{
		SCOPED_TRACE(gltfFiles[f]);
		CMeshUtilsScene scene;
		ASSERT_TRUE(importAndBuild(scene, settingsFor(gltfFiles[f]))) << scene.error();
		ASSERT_EQ(1u, scene.shapes().size());
		for (uint v = 0; v < 3; ++v)
		{
			SCOPED_TRACE(v);
			const NLMISC::CVector position(s_UvTrianglePositions[v][0], s_UvTrianglePositions[v][1], s_UvTrianglePositions[v][2]);
			NLMISC::CUV uv;
			ASSERT_TRUE(uvAt(scene.shapes()[0].Shape, position, 0, uv));
			EXPECT_EQ(s_UvTriangleUv0[v][0], uv.U);
			EXPECT_EQ(s_UvTriangleUv0[v][1], uv.V);
			// the second set (a lightmap's) the same way
			ASSERT_TRUE(uvAt(scene.shapes()[0].Shape, position, 1, uv));
			EXPECT_EQ(s_UvTriangleUv1[v][0], uv.U);
			EXPECT_EQ(s_UvTriangleUv1[v][1], uv.V);
		}
	}

	// an OBJ's V goes up: NeL's is 1 - v
	m_Scratch.write("uv.obj", "o Tri\nv 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nvt 1 0.25\nvt -0.5 2\nvn 0 0 1\nf 1/1/1 2/2/1 3/3/1\n");
	const float objNel[3][2] = { { 0.f, 1.f }, { 1.f, 0.75f }, { -0.5f, -1.f } };
	CMeshUtilsScene scene;
	ASSERT_TRUE(importAndBuild(scene, settingsFor("uv.obj"))) << scene.error();
	ASSERT_EQ(1u, scene.shapes().size());
	for (uint v = 0; v < 3; ++v)
	{
		SCOPED_TRACE(v);
		NLMISC::CUV uv;
		ASSERT_TRUE(uvAt(scene.shapes()[0].Shape, NLMISC::CVector(s_UvTrianglePositions[v][0], s_UvTrianglePositions[v][1], s_UvTrianglePositions[v][2]), 0, uv));
		EXPECT_EQ(objNel[v][0], uv.U);
		EXPECT_EQ(objNel[v][1], uv.V);
	}
}

// ---------------------------------------------------------------------------------------------
// The values the export of a glTF of the converter reads from the file are checked before they are used: a minimal file
// of the converter is made here, each case changes one value of it, and the export refuses the file with its place, the
// value and its limit, and writes nothing of it.

namespace {

void putFloats(std::string &bin, std::initializer_list<float> values)
{
	for (float v : values)
		bin.append((const char *)&v, 4);
}

void putU32s(std::string &bin, std::initializer_list<uint32> values)
{
	for (uint32 v : values)
		bin.append((const char *)&v, 4);
}

/// The values of the binary data of the minimal file that a case changes
struct SConverterBin
{
	uint32 Index2 = 2; // the third index of the triangle
	uint32 Joint8 = 0; // the bone of the first weight of the third vertex
	float Weight4 = 1.f; // the first weight of the second vertex
};

/// The buffer of the minimal file (380 bytes): the accessors 0 to 13 of converterGltf, a view each
std::string converterBin(const SConverterBin &b = SConverterBin())
{
	std::string bin;
	putFloats(bin, { 0, 0, 0, 1, 0, 0, 0, 1, 0 }); // 0 nel_vertices
	putFloats(bin, { 0, 0, 0, 1, 0, 0, 0, 1, 0 }); // 36 POSITION
	putFloats(bin, { 0, 0, 1, 0, 0, 1, 0, 0, 1 }); // 72 NORMAL
	putU32s(bin, { 0, 1, b.Index2 }); // 108 indices
	putU32s(bin, { 0, 1, 2 }); // 120 nel_vertex_ids
	putU32s(bin, { 0 }); // 132 nel_faces
	putU32s(bin, { 1 }); // 136 nel_smgroups
	putFloats(bin, { 0, 0, 1, 0, 0, 1 }); // 140 TEXCOORD
	putFloats(bin, { 1, 0, 0, 0, b.Weight4, 0, 0, 0, 1, 0, 0, 0 }); // 164 nel_skin_weights
	putU32s(bin, { 0, 0, 0, 0, 0, 0, 0, 0, b.Joint8, 0, 0, 0 }); // 212 nel_skin_joints
	putFloats(bin, { 0, 0, 0, 1, 0, 0 }); // 260 nel_iface_pos
	putFloats(bin, { 0, 0, 1, 0, 0, 1 }); // 284 nel_iface_norm
	putFloats(bin, { 0, 0, 0, 1, 0, 0, 0, 1, 0 }); // 308 nel_bs_0_vertices
	putFloats(bin, { 0, 0, 1, 0, 0, 1, 0, 0, 1 }); // 344 nel_bs_0_normals
	return bin;
}

/// One primitive of the triangle of the minimal file
const char *const s_TrianglePrimitive = "{\"attributes\":{\"POSITION\":1,\"NORMAL\":2},\"indices\":3,\"material\":0,"
                                        "\"extras\":{\"nel_material_id\":0,\"nel_vertex_ids\":4,\"nel_faces\":5,\"nel_smgroups\":6}}";

/// The bytes of the instance group of the minimal glTF of the converter in hexadecimal: an empty one, as NeL writes the file
/// (the export writes only bytes that read as their class)
const std::string &boxIgHex()
{
	static std::string s_Hex;
	if (s_Hex.empty())
	{
		NL3D::CInstanceGroup ig;
		ig.build(NLMISC::CVector::Null, NL3D::CInstanceGroup::TInstanceArray(), std::vector<NL3D::CCluster>(), std::vector<NL3D::CPortal>());
		NLMISC::CMemStream stream(false);
		ig.serial(stream);
		s_Hex = NLGLTF::bytesToHex(std::vector<uint8>(stream.buffer(), stream.buffer() + stream.length()));
	}
	return s_Hex;
}

/// A minimal glTF of the converter (its buffer converterBin, box.bin): the triangle node Box, a flare, a remanence, and
/// a node Lod1 of the same mesh that gives no shape of its own; an instance group in the asset
std::string converterGltf()
{
	std::string material;
	NLGLTF::CJsonValue extras(NLGLTF::CJsonValue::Object);
	NL3D::CMaterial unlit;
	unlit.initUnlit();
	std::string err;
	EXPECT_TRUE(NLGLTF::materialToExtras(unlit, extras, &err)) << err;
	extras.write(material);
	// (the material of the triangle without its shader and its color, which have their defaults: a case gives them)
	std::string triangleMaterial = "{";
	for (const std::pair<std::string, NLGLTF::CJsonValue *> &member : extras.members())
	{
		if (member.first == "nel_shader" || member.first == "nel_color")
			continue;
		std::string value;
		member.second->write(value);
		triangleMaterial += (triangleMaterial.size() > 1 ? ",\"" : "\"") + member.first + "\":" + value;
	}
	triangleMaterial += "}";
	const std::string views[14][2] = { { "0", "36" }, { "36", "36" }, { "72", "36" }, { "108", "12" }, { "120", "12" }, { "132", "4" }, { "136", "4" },
		{ "140", "24" }, { "164", "48" }, { "212", "48" }, { "260", "24" }, { "284", "24" }, { "308", "36" }, { "344", "36" } };
	const char *const types[14][3] = { { "5126", "3", "VEC3" }, { "5126", "3", "VEC3" }, { "5126", "3", "VEC3" }, { "5125", "3", "SCALAR" },
		{ "5125", "3", "SCALAR" }, { "5125", "1", "SCALAR" }, { "5125", "1", "SCALAR" }, { "5126", "3", "VEC2" }, { "5126", "3", "VEC4" },
		{ "5125", "12", "SCALAR" }, { "5126", "2", "VEC3" }, { "5126", "2", "VEC3" }, { "5126", "3", "VEC3" }, { "5126", "3", "VEC3" } };
	std::string bufferViews, accessors;
	for (int i = 0; i < 14; ++i)
	{
		bufferViews += std::string(i ? "," : "") + "{\"buffer\":0,\"byteOffset\":" + views[i][0] + ",\"byteLength\":" + views[i][1] + "}";
		accessors += std::string(i ? "," : "") + "{\"bufferView\":" + NLMISC::toString(i) + ",\"componentType\":" + types[i][0] + ",\"count\":" + types[i][1]
		    + ",\"type\":\"" + types[i][2] + "\"}";
	}
	// (accessor 14: two normals, for a count that differs)
	accessors += ",{\"bufferView\":2,\"componentType\":5126,\"count\":2,\"type\":\"VEC3\"}";
	const std::string flare = "\"nel_flare_sizes\":[1.0,1.0,1.0,1.0,1.0,1.0,1.0,1.0,1.0,1.0],\"nel_flare_rel_pos\":[0.0,0.1,0.2,0.3,0.4,0.5,0.6,0.7,0.8,0.9],"
	                          "\"nel_flare_textures\":[\"flare.tga\",\"\",\"\",\"\",\"\",\"\",\"\",\"\",\"\",\"\"]";
	const std::string remanence = "\"nel_rem_num_slices\":2,\"nel_rem_corners\":[0.0,0.0,0.0,0.0,0.0,1.0],\"nel_rem_material\":" + material;
	return "{\"asset\":{\"version\":\"2.0\",\"extras\":{\"nel_source\":\"box.max\",\"nel_layout\":5,\"nel_igs\":[{\"name\":\"box_ig\",\"data\":\"" + boxIgHex()
	    + "\"}]}},"
	      "\"scene\":0,\"scenes\":[{\"nodes\":[0,1,2,3]}],\"nodes\":["
	      "{\"name\":\"Box\",\"mesh\":0,\"extras\":{\"nel_class\":\"mesh\",\"nel_shape_name\":\"box\",\"nel_cast_shadows\":true}},"
	      "{\"name\":\"Flare\",\"extras\":{\"nel_class\":\"flare\",\"nel_shape_name\":\"flare\",\"nel_shape_class\":\"flare\","
	    + flare
	    + "}},"
	      "{\"name\":\"Trail\",\"extras\":{\"nel_class\":\"helper\",\"nel_shape_name\":\"trail\",\"nel_shape_class\":\"remanence\","
	    + remanence
	    + "}},"
	      "{\"name\":\"Lod1\",\"mesh\":0,\"extras\":{\"nel_class\":\"mesh\"}}],"
	      "\"meshes\":[{\"primitives\":["
	    + s_TrianglePrimitive
	    + "],\"extras\":{\"nel_vertices\":0,\"nel_vertex_flags\":3,\"nel_uv_routing\":[0,1,2,3,4,5,6,7],\"nel_uv_stages\":[],\"nel_materials\":[0]}}],"
	      "\"materials\":[{\"name\":\"Mat\",\"extras\":"
	    + triangleMaterial + "}],\"buffers\":[{\"byteLength\":380,\"uri\":\"box.bin\"}],\"bufferViews\":[" + bufferViews + "],\"accessors\":[" + accessors + "]}";
}

/// text with the one occurrence of from replaced by to
std::string replacedOnce(const std::string &text, const std::string &from, const std::string &to)
{
	const std::string::size_type at = text.find(from);
	EXPECT_NE(std::string::npos, at) << from;
	EXPECT_EQ(std::string::npos, text.find(from, at + 1)) << from << " stands twice";
	return at == std::string::npos ? text : text.substr(0, at) + to + text.substr(at + from.size());
}

/// A change of the minimal file: each pair of the list replaced (in order), the binary data as given, and the problem
/// the export says of the file. What the case makes in the output folder (<case>_out/) before the export: files with
/// their bytes, folders, and files whose bytes the system refuses a write to (Windows: a lock of the bytes).
struct SCheckCase
{
	std::vector<std::pair<std::string, std::string>> Changes;
	SConverterBin Bin;
	std::string Problem;
	std::vector<std::pair<std::string, std::string>> Files;
	std::vector<std::string> Folders;
	std::vector<std::string> Locked;
	std::string IgFolder = "ig/";
	/// The end of the line after the problem: a value of the file that fails a check, or (the reading of the buffers)
	/// the remedy of a file whose buffers cannot be read
	std::string Remedy = ". Nothing of the file is written: write the file again with the converter";
};

/// A case that changes one text of the minimal file, and the problem the export says of the file
SCheckCase changed(const std::string &from, const std::string &to, const std::string &problem)
{
	SCheckCase c;
	c.Changes.push_back(std::make_pair(from, to));
	c.Problem = problem;
	return c;
}

/// A case whose buffers cannot be read: the problem ("<dir>/" stands for the folder of the file), with the remedy of
/// the reading of the buffers
SCheckCase bufferRefused(const std::string &from, const std::string &to, const std::string &problem)
{
	SCheckCase c = changed(from, to, problem);
	c.Remedy = ". Write the file again with the converter";
	return c;
}

#ifdef NL_OS_WINDOWS
/// A file of 4096 bytes whose bytes a lock keeps any other handle from writing, as a volume that fails does: a small
/// write to it is buffered by the stream, and the close that writes it fails
class CLockedFile
{
public:
	explicit CLockedFile(const std::string &path)
	    : m_Handle(INVALID_HANDLE_VALUE)
	{
		NLMISC::CFile::createDirectoryTree(NLMISC::CFile::getPath(path));
		m_Handle = CreateFileW(NLMISC::utf8ToWide(path).c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
		    CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
		std::vector<char> bytes(4096, 'x');
		DWORD written = 0;
		if (m_Handle != INVALID_HANDLE_VALUE && WriteFile(m_Handle, &bytes[0], 4096, &written, NULL) && written == 4096)
			m_Locked = LockFile(m_Handle, 0, 0, 4096, 0) != 0;
		else
			m_Locked = false;
	}
	~CLockedFile()
	{
		if (m_Handle != INVALID_HANDLE_VALUE)
			CloseHandle(m_Handle);
	}
	bool locked() const { return m_Locked; }

private:
	HANDLE m_Handle;
	bool m_Locked;
};
#endif

/// The output files under a folder
std::vector<std::string> filesUnderFolder(const std::string &dir)
{
	std::vector<std::string> files;
	if (NLMISC::CFile::isDirectory(dir))
		NLMISC::CPath::getPathContent(dir, true, false, true, files, nullptr, true);
	return files;
}

/// The names of the files of a list of paths, in order
std::vector<std::string> namesOf(const std::vector<std::string> &paths)
{
	std::vector<std::string> names;
	for (const std::string &f : paths)
		names.push_back(NLMISC::CFile::getFilename(f));
	std::sort(names.begin(), names.end());
	return names;
}

class CUTMeshUtilsReaderChecks : public testing::Test
{
protected:
	CUTMeshUtilsReaderChecks()
	    : m_Scratch("mesh_utils_reader_checks")
	{
	}

	/// Exports the minimal file with the changes of a case: its exit code, its error output, its output files
	int exportCase(const std::string &name, const SCheckCase &c, std::string &err, std::vector<std::string> &outputs, std::string &path)
	{
		std::string json = converterGltf();
		for (const std::pair<std::string, std::string> &change : c.Changes)
			json = replacedOnce(json, change.first, change.second);
		m_Scratch.write(name + "/box.gltf", json);
		m_Scratch.write(name + "/box.bin", converterBin(c.Bin));
		path = m_Scratch.dir() + name + "/box.gltf";
		const std::string out = m_Scratch.dir() + name + "_out/";
		for (size_t i = 0; i < c.Folders.size(); ++i)
			NLMISC::CFile::createDirectoryTree(out + c.Folders[i]);
		for (size_t i = 0; i < c.Files.size(); ++i)
			m_Scratch.write(name + "_out/" + c.Files[i].first, c.Files[i].second);
#ifdef NL_OS_WINDOWS
		std::vector<std::unique_ptr<CLockedFile>> locked;
		for (size_t i = 0; i < c.Locked.size(); ++i)
		{
			locked.push_back(std::unique_ptr<CLockedFile>(new CLockedFile(out + c.Locked[i])));
			EXPECT_TRUE(locked.back()->locked()) << c.Locked[i];
		}
#endif
		CMeshUtilsSettings settings;
		settings.SourceFilePath = path;
		settings.DestinationDirectoryPath = out + "shape/";
		settings.IGDirectoryPath = out + c.IgFolder;
		testing::internal::CaptureStderr();
		const int ret = exportNelGltfScene(settings);
		err = testing::internal::GetCapturedStderr();
#ifdef NL_OS_WINDOWS
		locked.clear();
#endif
		outputs = filesUnderFolder(out);
		return ret;
	}

	/// Each case refuses the file with its problem, in one line with the path and the remedy, and writes nothing
	void expectRefused(const char *group, const std::vector<SCheckCase> &cases)
	{
		for (size_t i = 0; i < cases.size(); ++i)
		{
			SCOPED_TRACE(cases[i].Problem);
			std::string err, path;
			std::vector<std::string> outputs;
			const int ret = exportCase(NLMISC::toString("%s_%u", group, (uint)i), cases[i], err, outputs, path);
			EXPECT_EQ(EXIT_FAILURE, ret);
			std::string problem = cases[i].Problem;
			const std::string dirMark = "<dir>/";
			for (size_t at = problem.find(dirMark); at != std::string::npos; at = problem.find(dirMark))
				problem.replace(at, dirMark.size(), NLMISC::CFile::getPath(path));
			EXPECT_EQ("ERROR: " + path + ": " + problem + cases[i].Remedy + "\n", err);
			EXPECT_TRUE(outputs.empty()) << outputs.size() << " files written, the first " << (outputs.empty() ? std::string() : outputs[0]);
		}
	}

	CScratchDir m_Scratch;
};

/// The skin of the triangle: the palette skin flags, the weights and bones of accessors 8 and 9, one bone
const std::pair<std::string, std::string> s_Skinned(
    "\"nel_vertex_flags\":3", "\"nel_vertex_flags\":12291,\"nel_skin_weights\":8,\"nel_skin_joints\":9,\"nel_bones_names\":[\"Bip01\"]");

/// The file without its instance group (a property of an MRM changed since the conversion makes the instance groups the
/// file holds stale, an error of their own)
std::pair<std::string, std::string> noKeptOutput()
{
	return std::make_pair("\"nel_layout\":5,\"nel_igs\":[{\"name\":\"box_ig\",\"data\":\"" + boxIgHex() + "\"}]", std::string("\"nel_layout\":5"));
}

} // namespace

TEST_F(CUTMeshUtilsReaderChecks, TheMinimalFileOfTheConverterIsExported)
{
	// (the file the cases below change, as it is, and with its skin)
	for (int skinned = 0; skinned < 2; ++skinned)
	{
		SCOPED_TRACE(skinned);
		SCheckCase c;
		if (skinned)
			c.Changes.push_back(s_Skinned);
		std::string err, path;
		std::vector<std::string> outputs;
		EXPECT_EQ(EXIT_SUCCESS, exportCase(skinned ? "valid_skinned" : "valid", c, err, outputs, path)) << err;
		EXPECT_EQ("", err);
		std::vector<std::string> names;
		for (const std::string &f : outputs)
			names.push_back(NLMISC::CFile::getFilename(f));
		std::sort(names.begin(), names.end());
		// (and no temporary file of an output is left beside them)
		const std::vector<std::string> expected = { "box.shape", "box_ig.ig", "flare.shape", "trail.shape" };
		EXPECT_EQ(expected, names);
	}
}

// A member the converter always writes where it writes its object is there: one that is not is refused, not taken as
// a default
TEST_F(CUTMeshUtilsReaderChecks, AMemberTheConverterAlwaysWritesIsThere)
{
	expectRefused("absent",
	    { { { { "\"name\":\"Mat\",\"extras\":{", "\"name\":\"Mat\",\"extras\":{\"nel_tex0_class\":\"cube\"," } }, {},
	          "the node 'Box': materials[0].extras: nel_tex0_cube_class is not there, and a glTF of the converter has it" },
	        { { { "\"extras\":{\"nel_material_id\":0,", "\"extras\":{" } }, {},
	            "the node 'Box': meshes[0].primitives[0].extras.nel_material_id is not there, and a glTF of the converter has it" },
	        { { { "{\"name\":\"box_ig\",\"data\":\"" + boxIgHex() + "\"}", "{\"name\":\"box_ig\"}" } }, {},
	            "asset.extras.nel_igs[0].data is not there, and a glTF of the converter has it" } });
}

TEST_F(CUTMeshUtilsReaderChecks, AnArrayOrObjectOfAnotherTypeIsRefused)
{
	expectRefused("type",
	    { { { { "\"nel_uv_stages\":[]", "\"nel_uv_stages\":{\"a\":1}" } }, {},
	          "the node 'Box': meshes[0].extras.nel_uv_stages is an object, and it is an array in a glTF of the converter" },
	        { { { "\"nel_igs\":[{\"name\":\"box_ig\",\"data\":\"" + boxIgHex() + "\"}]", "\"nel_igs\":{\"a\":{\"name\":\"box_ig\",\"data\":\"" + boxIgHex() + "\"}}" } }, {},
	            "asset.extras.nel_igs is an object, and it is an array in a glTF of the converter" },
	        { { { "\"nel_flare_sizes\":[1.0,1.0,1.0,1.0,1.0,1.0,1.0,1.0,1.0,1.0]",
	              "\"nel_flare_sizes\":{\"a\":1,\"b\":1,\"c\":1,\"d\":1,\"e\":1,\"f\":1,\"g\":1,\"h\":1,\"i\":1,\"j\":1}" } },
	            {}, "the node 'Flare': nodes[1].extras: nel_flare_sizes is an object, and it is an array in a glTF of the converter" },
	        { { { "\"meshes\":[{\"primitives\":[", "\"meshes\":[{\"primitives\":[7," } }, {},
	            "the node 'Box': meshes[0].primitives[0] is 7, and each element is an object in a glTF of the converter" } });
}

TEST_F(CUTMeshUtilsReaderChecks, AMemberOfAnotherTypeIsNotTakenAsItsDefault)
{
	expectRefused("default",
	    { { { { "\"nel_cast_shadows\":true", "\"nel_cast_shadows\":1" } }, {},
	          "nodes[0].extras.nel_cast_shadows is 1, and it is true or false in a glTF of the converter" },
	        { { { "\"nel_cast_shadows\":true", "\"nel_cast_shadows\":true,\"nel_props\":{\"lod.dist_max\":\"far\"}" } }, {},
	            "nodes[0].extras.nel_props.lod.dist_max is 'far', and the property takes a number, or 'inf', '-inf' or 'nan'" },
	        { { { "\"name\":\"Mat\",\"extras\":{", "\"name\":\"Mat\",\"extras\":{\"nel_color\":\"fff\"," } }, {},
	            "the node 'Box': materials[0].extras: nel_color is 'fff', and a color is 8 hexadecimal digits (red, green, blue, alpha)" },
	        { { { "\"nel_layout\":5", "\"nel_layout\":\"5\"" } }, {}, "asset.extras.nel_layout is '5', and the layout of the NeL data is a whole number from 1" },
	        { { { "\"name\":\"Box\",\"mesh\":0", "\"name\":\"Box\",\"mesh\":0.5" } }, {},
	            "nodes[0].mesh is 0.5, and the meshes of the file are 1: it is a whole number from 0 to 0" } });
}

TEST_F(CUTMeshUtilsReaderChecks, AnIndexOutsideWhatItNamesIsRefused)
{
	SCheckCase joint;
	joint.Changes.push_back(s_Skinned);
	joint.Bin.Joint8 = 1;
	joint.Problem = "the node 'Box': meshes[0].extras.nel_skin_joints (accessors[9]) element 8 is 1, and the mesh has 1 bones (meshes[0].extras.nel_bones_names)";
	SCheckCase index;
	index.Bin.Index2 = 7;
	index.Problem = "the node 'Box': meshes[0].primitives[0].indices (accessors[3]) element 2 is 7, and the primitive has 3 vertices";
	expectRefused("index",
	    { { { { "\"nel_uv_stages\":[]", "\"nel_uv_stages\":[9]" } }, {},
	          "the node 'Box': meshes[0].extras.nel_uv_stages[0] is 9, and a vertex buffer has 8 stages, from 0 to 7" },
	        { { { "\"nel_material_id\":0", "\"nel_material_id\":1" } }, {},
	            "the node 'Box': meshes[0].primitives[0].extras.nel_material_id is 1, and the materials of the mesh (meshes[0].extras.nel_materials) are 1: it is "
	            "a whole number from 0 to 0" },
	        { { { "\"nel_materials\":[0]", "\"nel_materials\":[5]" } }, {},
	            "the node 'Box': meshes[0].extras.nel_materials[0] is 5, and the materials of the file are 1: it is a whole number from 0 to 0" },
	        { { { "\"POSITION\":1", "\"POSITION\":99" } }, {},
	            "the node 'Box': meshes[0].primitives[0].attributes.POSITION is 99, and the accessors of the file are 15: it is a whole number from 0 to 14" },
	        { { { "\"name\":\"Box\",\"mesh\":0", "\"name\":\"Box\",\"children\":[9],\"mesh\":0" } }, {},
	            "nodes[0].children[0] is 9, and the nodes of the file are 4: it is a whole number from 0 to 3" },
	        { { { "\"nel_materials\":[0]", "\"nel_materials\":[0],\"nel_iface_counts\":[2],\"nel_iface_pos\":10,\"nel_iface_norm\":11,\"nel_iface_links\":[1,0,-1,0,-1,0]" } },
	            {},
	            "the node 'Box': meshes[0].extras.nel_iface_links[0] is 1, and it is -1 (no interface) or one of the 1 interfaces of "
	            "meshes[0].extras.nel_iface_counts, from 0" },
	        { { { "\"nel_materials\":[0]", "\"nel_materials\":[0],\"nel_iface_counts\":[2],\"nel_iface_pos\":10,\"nel_iface_norm\":11,\"nel_iface_links\":[0,5,-1,0,-1,0]" } },
	            {}, "the node 'Box': meshes[0].extras.nel_iface_links[1] is 5, and the interface 0 has 2 vertices" },
	        joint, index });
}

TEST_F(CUTMeshUtilsReaderChecks, ACountBeyondWhatTheFileHoldsIsRefused)
{
	// (96 primitives of the one face: more faces than the 380 bytes of the buffer have room for the numbers of)
	std::string primitives = s_TrianglePrimitive;
	for (int i = 1; i < 96; ++i)
		primitives += std::string(",") + s_TrianglePrimitive;
	expectRefused("count",
	    { { { { "\"NORMAL\":2", "\"NORMAL\":14" } }, {},
	          "the node 'Box': meshes[0].primitives[0].attributes.NORMAL (accessors[14]) has 2 elements, and meshes[0].primitives[0].attributes.POSITION "
	          "(accessors[1]) 3: the attributes of a primitive have one count" },
	        { { { std::string("[") + s_TrianglePrimitive + "]", "[" + primitives + "]" } }, {},
	            "the node 'Box': the nel_faces of meshes[0].primitives name 96 faces, and the buffers of the file hold 380 bytes: room for the numbers of 95 faces" },
	        { { { "\"nel_materials\":[0]", "\"nel_materials\":[0],\"nel_iface_counts\":[3],\"nel_iface_pos\":10,\"nel_iface_norm\":11" } }, {},
	            "the node 'Box': meshes[0].extras.nel_iface_counts[0] is 3, and meshes[0].extras.nel_iface_pos (accessors[10]) holds 2 positions, 2 of them after "
	            "the interfaces before it" },
	        { { { "\"nel_cast_shadows\":true", "\"nel_cast_shadows\":true,\"nel_lod_mrm\":true" },
	              { "\"nel_materials\":[0]", "\"nel_materials\":[0],\"nel_bs_geoms\":1,\"nel_bs_0_vertices\":12,\"nel_bs_0_normals\":13" } },
	            {}, "the node 'Box': meshes[0].extras.nel_bs_geoms is 1, and the node has 0 morph channels (its nel_bs_names): a target per channel at most" },
	        // (10 targets of vertices alone: their 36 bytes each fit the 380 of the buffer 10 times, their copies of the face
	        // with them only 9 times)
	        { { { "\"nel_cast_shadows\":true",
	                "\"nel_cast_shadows\":true,\"nel_lod_mrm\":true,\"nel_bs_names\":[\"a\",\"b\",\"c\",\"d\",\"e\",\"f\",\"g\",\"h\",\"i\",\"j\"]" },
	              { "\"nel_vertex_flags\":3", "\"nel_vertex_flags\":1" }, { "\"nel_materials\":[0]", "\"nel_materials\":[0],\"nel_bs_geoms\":10" } },
	            {},
	            "the node 'Box': meshes[0].extras.nel_bs_geoms is 10, and each target holds 40 bytes of the buffers with a copy of the 1 faces of the mesh (4 "
	            "bytes a face), and the buffers hold 380" },
	        { { { "\"nel_cast_shadows\":true", "\"nel_cast_shadows\":true,\"nel_bs_names\":[\"a\"],\"nel_bs_factors\":[1.0,2.0]" } }, {},
	            "nodes[0].extras.nel_bs_factors is an array of 2, and each morph channel of nel_bs_names has a factor, and they are 1" },
	        { { { "\"nel_cast_shadows\":true", "\"nel_cast_shadows\":true,\"nel_lod_mrm\":true,\"nel_mrm_nlods\":1001" } }, {},
	            "nodes[0].extras.nel_mrm_nlods is 1001, and an MRM has at most 1000 steps in a file the export reads (a bound on what a file asks of the MRM builder)" },
	        { { { "\"nel_cast_shadows\":true",
	              "\"nel_cast_shadows\":true,\"nel_lod_mrm\":true,\"nel_props\":{\"mrm.steps\":1001},\"nel_props_converted\":{\"mrm.steps\":11}" } },
	            {},
	            "nodes[0].extras.nel_props.mrm.steps is 1001, and an MRM has at most 1000 steps in a file the export reads (a bound on what a file asks of the MRM "
	            "builder)" } });
}

TEST_F(CUTMeshUtilsReaderChecks, AValueOutsideItsEnumerationIsRefused)
{
	expectRefused("enum",
	    { { { { "\"name\":\"Mat\",\"extras\":{", "\"name\":\"Mat\",\"extras\":{\"nel_shader\":12," } }, {},
	          "the node 'Box': materials[0].extras: nel_shader is 12, and it is one of the 10 shaders of a material, from 0 to 9" },
	        { { { "\"nel_cast_shadows\":true", "\"nel_cast_shadows\":true,\"nel_collision_mesh_gen\":5" } }, {},
	            "nodes[0].extras.nel_collision_mesh_gen is 5, and the camera collision of a mesh is 0 (automatic), 1 (none) or 2 (forced)" },
	        { { { "\"nel_cast_shadows\":true", "\"nel_cast_shadows\":true,\"nel_mrm_skin_reduction\":3" } }, {},
	            "nodes[0].extras.nel_mrm_skin_reduction is 3, and the skin reduction of an MRM is 0 (minimum), 1 (maximum) or 2 (best)" },
	        { { { "\"name\":\"Mat\",\"extras\":{", "\"name\":\"Mat\",\"extras\":{\"nel_tex0_class\":\"file\",\"nel_tex0_file\":\"a.tga\",\"nel_tex0_wrap_s\":2," } },
	            {}, "the node 'Box': materials[0].extras: nel_tex0_wrap_s is 2, and it is one of the 2 wrap modes of a texture, from 0 to 1" },
	        { { { "\"name\":\"Mat\",\"extras\":{", "\"name\":\"Mat\",\"extras\":{\"nel_tex0_env\":10,\"nel_tex0_env_color\":\"ffffffff\"," } }, {},
	            "the node 'Box': materials[0].extras: nel_tex0_env is 10, and its operators of the color (bits 0 to 3) and of the alpha (bits 16 to 19) are 10 "
	            "and 0: a stage has 10 operators, from 0 to 9" } });
}

TEST_F(CUTMeshUtilsReaderChecks, BytesThatAreNotWhatTheyNameAreRefused)
{
	expectRefused("bytes",
	    { { { { "\"name\":\"Mat\",\"extras\":{", "\"name\":\"Mat\",\"extras\":{\"nel_tex0_usermat_blob\":\"00\"," } }, {},
	          "the node 'Box': materials[0].extras: nel_tex0_usermat_blob holds 1 bytes, which are not one matrix as NeL writes it" },
	        { { { "\"data\":\"" + boxIgHex() + "\"", "\"data\":\"4e454c0\"" } }, {},
	            "asset.extras.nel_igs[0].data is '4e454c0', and it is the bytes of the file in hexadecimal digits, two a byte" } });
}

TEST_F(CUTMeshUtilsReaderChecks, AValueTheBuildsTakeWithoutACheckIsRefused)
{
	SCheckCase weight;
	weight.Changes.push_back(s_Skinned);
	weight.Bin.Weight4 = 0.f;
	weight.Problem = "the node 'Box': meshes[0].extras.nel_skin_weights (accessors[8]) element 1 has the weight 0.0 for its bone 0, and a weight is a finite "
	                 "number of 0 or more, the first above 0";
	expectRefused("engine",
	    { { { { "\"name\":\"Mat\",\"extras\":{", "\"name\":\"Mat\",\"extras\":{\"nel_shader\":3,\"nel_tex1_class\":\"file\",\"nel_tex1_file\":\"a.tga\"," } }, {},
	          "the node 'Box': materials[0].extras: nel_tex1_class is 'file', and a material of the shader LightMap has a texture in stage 0 alone" },
	        { { { "\"materials\":[{\"name\":\"Mat\",", "\"materials\":[{" },
	              { "\"nel_cast_shadows\":true",
	                  "\"nel_cast_shadows\":true,\"nel_props\":{\"animation.materials\":true},\"nel_props_converted\":{\"animation.materials\":true}" } },
	            {},
	            "the node 'Box': its material 0 has no name, and the node animates its materials (nel_animated_materials, or the property animation.materials): "
	            "each of its materials has a name" },
	        { { { "\"nel_rem_num_slices\":2", "\"nel_rem_num_slices\":1" } }, {},
	            "the node 'Trail': nodes[2].extras: nel_rem_num_slices is 1, and a remanence has 2 slices or more, a whole number of 32 bits" },
	        { { { "\"nel_cast_shadows\":true", "\"nel_cast_shadows\":true,\"nel_lod_count\":1,\"nel_lod_name_0\":\"Lod1\"" },
	              { "\"nel_class\":\"mesh\"}}]", "\"nel_class\":\"mesh\",\"nel_lod_coarse_mesh\":true,\"nel_lod_mrm\":true}}]" } },
	            {}, "the node 'Box': nodes[3].extras.nel_lod_coarse_mesh is true, and nodes[3].extras.nel_lod_mrm too: a coarse mesh of a multi-LOD shape is no MRM" },
	        weight });
}

// The buffers of the file, the views of them and the accessors that name them are held to what they say: a buffer is a
// file of the length its byteLength says, a view is a view of a buffer of the file inside its bytes, an accessor is
// read as the type it says and its view holds its elements. The cases change one member of the first accessor of the minimal
// file (accessors[0], the vertices of the mesh, which the node Box reads first, of bufferViews[0]) or of the buffer.
TEST_F(CUTMeshUtilsReaderChecks, TheBufferOfTheFileIsTheFileItNames)
{
	const std::string buffer = "[{\"byteLength\":380,\"uri\":\"box.bin\"}]";
	SCheckCase missing = bufferRefused("\"uri\":\"box.bin\"", "\"uri\":\"none.bin\"",
	    "buffer 0 is the file '<dir>/none.bin', which is not there: put the .bin the converter wrote beside the file");
	missing.Remedy.clear();
	SCheckCase shorter = bufferRefused("\"byteLength\":380", "\"byteLength\":381",
	    "buffer 0 is the file '<dir>/box.bin', which has 380 bytes, and the buffer 381: put the .bin the converter wrote with the file beside it");
	shorter.Remedy.clear();
	expectRefused("buffer",
	    { bufferRefused(buffer, "{\"a\":1}", "its \"buffers\" member is not an array"), bufferRefused(buffer, "[7]", "buffer 0 is not an object"),
	        bufferRefused("\"uri\":\"box.bin\"", "\"uri\":5", "the \"uri\" of buffer 0 is not a text"),
	        bufferRefused("\"uri\":\"box.bin\"", "\"uri\":\"\"", "buffer 0 names '<dir>/', which is a folder, not a file"),
	        bufferRefused(",\"uri\":\"box.bin\"", "",
	            "buffer 0 has 380 bytes and no \"uri\": a buffer of a .gltf is a file or a data URI (a buffer without one is the binary chunk of a .glb)"),
	        missing,
	        bufferRefused("\"byteLength\":380", "\"byteLength\":\"380\"", "buffers[0].byteLength is '380', and it is a whole number from 0 to 4294967295"),
	        bufferRefused("\"byteLength\":380", "\"byteLength\":-1", "buffers[0].byteLength is -1, and it is a whole number from 0 to 4294967295"),
	        bufferRefused("\"byteLength\":380", "\"byteLength\":1099511627776",
	            "buffers[0].byteLength is 1099511627776, and it is a whole number from 0 to 4294967295"),
	        bufferRefused("\"byteLength\":380,", "", "buffers[0].byteLength is not there, and a glTF of the converter has it"), shorter });
}

TEST_F(CUTMeshUtilsReaderChecks, AViewIsAViewOfTheBufferInsideItsBytes)
{
	const std::string view0 = "{\"buffer\":0,\"byteOffset\":0,\"byteLength\":36}";
	const std::string where = "the node 'Box': meshes[0].extras.nel_vertices (accessors[0]): bufferViews[0].";
	const std::string offsetLimit = "a view lies inside its buffer, which has 380 bytes: it is a whole number from 0 to 380";
	SCheckCase viewsObject = changed("\"bufferViews\":[", "\"bufferViews\":{\"a\":[", "bufferViews is an object, and it is an array in a glTF of the converter");
	viewsObject.Changes.push_back(std::make_pair(std::string("],\"accessors\":["), std::string("]},\"accessors\":[")));
	expectRefused("view",
	    { viewsObject,
	        changed("{\"buffer\":0,\"byteOffset\":108,\"byteLength\":12}", "7", "bufferViews[3] is 7, and each element is an object in a glTF of the converter"),
	        changed(view0, "{\"buffer\":\"0\",\"byteOffset\":0,\"byteLength\":36}",
	            where + "buffer is '0', and the buffers of the file are 1: it is a whole number from 0 to 0"),
	        changed(view0, "{\"buffer\":1,\"byteOffset\":0,\"byteLength\":36}", where + "buffer is 1, and the buffers of the file are 1: it is a whole number from 0 to 0"),
	        changed(view0, "{\"byteOffset\":0,\"byteLength\":36}", where + "buffer is not there, and a glTF of the converter has it"),
	        changed(view0, "{\"buffer\":0,\"byteOffset\":0,\"byteLength\":36,\"byteStride\":12}",
	            where + "byteStride is 12, and a glTF of the converter has views of tightly packed elements"),
	        changed(view0, "{\"buffer\":0,\"byteOffset\":\"0\",\"byteLength\":36}", where + "byteOffset is '0', and " + offsetLimit),
	        changed(view0, "{\"buffer\":0,\"byteOffset\":-16,\"byteLength\":36}", where + "byteOffset is -16, and " + offsetLimit),
	        changed(view0, "{\"buffer\":0,\"byteOffset\":381,\"byteLength\":0}", where + "byteOffset is 381, and " + offsetLimit),
	        changed(view0, "{\"buffer\":0,\"byteOffset\":9223372036854775807,\"byteLength\":36}", where + "byteOffset is 9223372036854775807, and " + offsetLimit),
	        changed(view0, "{\"buffer\":0,\"byteLength\":36}", where + "byteOffset is not there, and a glTF of the converter has it"),
	        changed(view0, "{\"buffer\":0,\"byteOffset\":0,\"byteLength\":\"36\"}",
	            where + "byteLength is '36', and a view lies inside its buffer, which has 380 bytes, and this one starts at 0: it is a whole number from 0 to 380"),
	        changed(view0, "{\"buffer\":0,\"byteOffset\":0,\"byteLength\":-36}",
	            where + "byteLength is -36, and a view lies inside its buffer, which has 380 bytes, and this one starts at 0: it is a whole number from 0 to 380"),
	        changed(view0, "{\"buffer\":0,\"byteOffset\":360,\"byteLength\":36}",
	            where + "byteLength is 36, and a view lies inside its buffer, which has 380 bytes, and this one starts at 360: it is a whole number from 0 to 20"),
	        changed(view0, "{\"buffer\":0,\"byteOffset\":4,\"byteLength\":9223372036854775807}",
	            where + "byteLength is 9223372036854775807, and a view lies inside its buffer, which has 380 bytes, and this one starts at 4: it is a whole number "
	                    "from 0 to 376"),
	        changed(view0, "{\"buffer\":0,\"byteOffset\":0}", where + "byteLength is not there, and a glTF of the converter has it") });
}

TEST_F(CUTMeshUtilsReaderChecks, AnAccessorIsReadAsItSaysAndItsViewHoldsItsElements)
{
	const std::string accessor0 = "{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}";
	const std::string where = "the node 'Box': meshes[0].extras.nel_vertices (accessors[0]): accessors[0].";
	const std::string countLimit = "it is a whole number from 0 to 4294967295";
	const std::string viewsLimit = "the bufferViews of the file are 14: it is a whole number from 0 to 13";
	SCheckCase accessorsObject = changed("\"accessors\":[", "\"accessors\":{\"a\":[", "accessors is an object, and it is an array in a glTF of the converter");
	accessorsObject.Changes.push_back(std::make_pair(std::string("\"type\":\"VEC3\"}]}"), std::string("\"type\":\"VEC3\"}]}}")));
	expectRefused("accessor",
	    { accessorsObject,
	        changed("{\"bufferView\":2,\"componentType\":5126,\"count\":2,\"type\":\"VEC3\"}", "7", "accessors[14] is 7, and each element is an object in a glTF of the converter"),
	        changed(accessor0, "{\"bufferView\":0,\"componentType\":\"5126\",\"count\":3,\"type\":\"VEC3\"}",
	            where + "componentType is '5126', and it is a whole number from 0 to 2147483647"),
	        changed(accessor0, "{\"bufferView\":0,\"componentType\":5125,\"count\":3,\"type\":\"VEC3\"}",
	            where + "componentType is 5125, and it is read as the component type 5126 here"),
	        changed(accessor0, "{\"bufferView\":0,\"count\":3,\"type\":\"VEC3\"}", where + "componentType is not there, and a glTF of the converter has it"),
	        changed(accessor0, "{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":5}", where + "type is 5, and it is a text in a glTF of the converter"),
	        changed(accessor0, "{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC2\"}", where + "type is 'VEC2', and it is read as VEC3 here"),
	        changed(accessor0, "{\"bufferView\":0,\"componentType\":5126,\"count\":3}", where + "type is not there, and a glTF of the converter has it"),
	        changed(accessor0, "{\"bufferView\":0,\"byteOffset\":4,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}",
	            where + "byteOffset is 4, and a glTF of the converter has accessors that start at the first byte of their view"),
	        changed(accessor0, "{\"bufferView\":0,\"byteOffset\":\"0\",\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}",
	            where + "byteOffset is '0', and a glTF of the converter has accessors that start at the first byte of their view"),
	        changed(accessor0, "{\"bufferView\":0,\"componentType\":5126,\"count\":\"3\",\"type\":\"VEC3\"}", where + "count is '3', and " + countLimit),
	        changed(accessor0, "{\"bufferView\":0,\"componentType\":5126,\"count\":2.5,\"type\":\"VEC3\"}", where + "count is 2.5, and " + countLimit),
	        changed(accessor0, "{\"bufferView\":0,\"componentType\":5126,\"count\":-1,\"type\":\"VEC3\"}", where + "count is -1, and " + countLimit),
	        changed(accessor0, "{\"bufferView\":0,\"componentType\":5126,\"count\":4611686018427387906,\"type\":\"VEC3\"}",
	            where + "count is 4611686018427387906, and " + countLimit),
	        changed(accessor0, "{\"bufferView\":0,\"componentType\":5126,\"type\":\"VEC3\"}", where + "count is not there, and a glTF of the converter has it"),
	        changed(accessor0, "{\"bufferView\":0,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\"}",
	            where + "count is 4, and the 36 bytes of bufferViews[0] hold 3 elements of 12 bytes at most (VEC3)"),
	        changed(accessor0, "{\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}", where + "bufferView is not there, and a glTF of the converter has it"),
	        changed(accessor0, "{\"bufferView\":\"0\",\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}", where + "bufferView is '0', and " + viewsLimit),
	        changed(accessor0, "{\"bufferView\":99,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}", where + "bufferView is 99, and " + viewsLimit),
	        changed(accessor0, "{\"bufferView\":-1,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}", where + "bufferView is -1, and " + viewsLimit) });
}

namespace {

/// A glTF of the converter of one node Box whose mesh is a strip of the given number of faces, an MRM of the given steps
std::pair<std::string, std::string> stripGltf(uint faces, uint steps)
{
	const uint columns = (faces + 1) / 2 + 1, vertices = columns * 2;
	std::string positions, normals, indices, ids, faceIds, groups;
	for (uint c = 0; c < columns; ++c)
	{
		putFloats(positions, { (float)c, 0, 0, (float)c, 1, 0 });
		putFloats(normals, { 0, 0, 1, 0, 0, 1 });
	}
	for (uint f = 0; f < faces; ++f)
	{
		const uint c = f / 2;
		if (f % 2 == 0)
			putU32s(indices, { 2 * c, 2 * c + 2, 2 * c + 1 });
		else
			putU32s(indices, { 2 * c + 1, 2 * c + 2, 2 * c + 3 });
		putU32s(faceIds, { f });
		putU32s(groups, { 1 });
	}
	for (uint v = 0; v < vertices; ++v)
		putU32s(ids, { v });
	const std::string parts[7] = { positions, positions, normals, indices, ids, faceIds, groups };
	const char *const types[7][2] = { { "5126", "VEC3" }, { "5126", "VEC3" }, { "5126", "VEC3" }, { "5125", "SCALAR" }, { "5125", "SCALAR" }, { "5125", "SCALAR" },
		{ "5125", "SCALAR" } };
	const uint counts[7] = { vertices, vertices, vertices, faces * 3, vertices, faces, faces };
	std::string bin, views, accessors;
	for (int i = 0; i < 7; ++i)
	{
		views += NLMISC::toString("%s{\"buffer\":0,\"byteOffset\":%u,\"byteLength\":%u}", i ? "," : "", (uint)bin.size(), (uint)parts[i].size());
		accessors += NLMISC::toString("%s{\"bufferView\":%d,\"componentType\":%s,\"count\":%u,\"type\":\"%s\"}", i ? "," : "", i, types[i][0], counts[i], types[i][1]);
		bin += parts[i];
	}
	const std::string json = "{\"asset\":{\"version\":\"2.0\",\"extras\":{\"nel_source\":\"box.max\",\"nel_layout\":5}},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],"
	                         "\"nodes\":[{\"name\":\"Box\",\"mesh\":0,\"extras\":{\"nel_class\":\"mesh\",\"nel_shape_name\":\"box\",\"nel_lod_mrm\":true,\"nel_mrm_nlods\":"
	    + NLMISC::toString(steps)
	    + "}}],\"meshes\":[{\"primitives\":[" + s_TrianglePrimitive
	    + "],\"extras\":{\"nel_vertices\":0,\"nel_vertex_flags\":3,\"nel_uv_routing\":[0,1,2,3,4,5,6,7],\"nel_uv_stages\":[],\"nel_materials\":[0]}}],"
	      "\"materials\":[{\"name\":\"Mat\",\"extras\":{\"nel_mtl\":1}}],\"buffers\":[{\"byteLength\":"
	    + NLMISC::toString((uint)bin.size()) + ",\"uri\":\"box.bin\"}],\"bufferViews\":[" + views + "],\"accessors\":[" + accessors + "]}";
	return std::make_pair(json, bin);
}

} // namespace

// An MRM is built and saved whatever its steps make of its mesh: of more steps than its mesh has faces (its levels
// repeat), and of a mesh its builder reduces nothing of (the coarsest step keeps every face), whose shape reads back with
// its 11 levels
TEST_F(CUTMeshUtilsReaderChecks, AnMrmIsBuiltWhateverItsStepsMakeOfItsMesh)
{
	for (uint faces : { 5u, 4u, 2u })
	{
		SCOPED_TRACE(faces);
		const std::pair<std::string, std::string> file = stripGltf(faces, 11);
		const std::string name = NLMISC::toString("strip_%u", faces);
		m_Scratch.write(name + "/box.gltf", file.first);
		m_Scratch.write(name + "/box.bin", file.second);
		CMeshUtilsSettings settings;
		settings.SourceFilePath = m_Scratch.dir() + name + "/box.gltf";
		settings.DestinationDirectoryPath = m_Scratch.dir() + name + "_out/";
		testing::internal::CaptureStderr();
		const int ret = exportNelGltfScene(settings);
		const std::string err = testing::internal::GetCapturedStderr();
		EXPECT_EQ(EXIT_SUCCESS, ret) << err;
		EXPECT_EQ("", err);
		NLMISC::CIFile in;
		ASSERT_TRUE(in.open(settings.DestinationDirectoryPath + "box.shape"));
		NL3D::CShapeStream stream;
		stream.serial(in);
		NL3D::CMeshMRM *mrm = dynamic_cast<NL3D::CMeshMRM *>(stream.getShapePointer());
		ASSERT_TRUE(mrm != NULL);
		EXPECT_EQ(11u, mrm->getNbLod());
		delete mrm;
	}
}

// The numbers of an MRM that no build takes (a distance that is not finite, a divisor of 0) are an error of the node,
// with the file and where the build read them (the members of the node's NeL data, or a property changed since the
// conversion), for the node and for a LOD of a multi-LOD shape: the other outputs of the file are written
TEST_F(CUTMeshUtilsReaderChecks, TheNumbersOfAnMrmThatNoBuildTakesAreAnErrorOfTheNode)
{
	const std::string lodList = "\"nel_cast_shadows\":true,\"nel_lod_count\":1,\"nel_lod_name_0\":\"Lod1\"";
	const struct
	{
		std::vector<std::pair<std::string, std::string>> Changes;
		const char *Problem;
		size_t Outputs;
	} cases[] = {
		{ { { "\"nel_cast_shadows\":true", "\"nel_cast_shadows\":true,\"nel_lod_mrm\":true,\"nel_mrm_nlods\":1,\"nel_mrm_dist_coarsest\":1e39" } },
		    "a distance of its MRM is not finite (finest 5, middle 30, coarsest inf): the distances are numbers within the range of a float (read from "
		    "nodes[0].extras.nel_mrm_dist_finest, nodes[0].extras.nel_mrm_dist_middle, nodes[0].extras.nel_mrm_dist_coarsest)",
		    3 },
		{ { { "\"nel_cast_shadows\":true", "\"nel_cast_shadows\":true,\"nel_lod_mrm\":true,\"nel_mrm_divisor\":0" } },
		    "the steps count (11) and the divisor (0) of its MRM are 1 or more (read from nodes[0].extras.nel_mrm_nlods, nodes[0].extras.nel_mrm_divisor)", 3 },
		{ { { "\"nel_cast_shadows\":true",
		        "\"nel_cast_shadows\":true,\"nel_lod_mrm\":true,\"nel_props\":{\"mrm.divisor\":0},\"nel_props_converted\":{\"mrm.divisor\":20}" },
		      noKeptOutput() },
		    "the steps count (11) and the divisor (0) of its MRM are 1 or more (read from nodes[0].extras.nel_mrm_nlods, nodes[0].extras.nel_props.mrm.divisor)",
		    2 },
		{ { { "\"nel_cast_shadows\":true", lodList }, { "\"nel_class\":\"mesh\"}}]", "\"nel_class\":\"mesh\",\"nel_lod_mrm\":true,\"nel_mrm_divisor\":0}}]" } },
		    "its LOD 'Lod1': the steps count (11) and the divisor (0) of its MRM are 1 or more (read from nodes[3].extras.nel_mrm_nlods, "
		    "nodes[3].extras.nel_mrm_divisor)",
		    3 },
	};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
	{
		SCOPED_TRACE(cases[i].Problem);
		SCheckCase c;
		c.Changes = cases[i].Changes;
		std::string err, path;
		std::vector<std::string> outputs;
		EXPECT_EQ(EXIT_FAILURE, exportCase(NLMISC::toString("mrm_%u", (uint)i), c, err, outputs, path));
		EXPECT_EQ("ERROR: " + path + ": node 'Box': its shape is not built: " + cases[i].Problem + "\n", err);
		EXPECT_EQ(cases[i].Outputs, outputs.size());
	}
}

// What the direct route exports from the .max file is not refused: the steps of an MRM a node does not build, and a LOD
// list of more than 10 names (both builds take its first 10)
TEST_F(CUTMeshUtilsReaderChecks, WhatTheDirectRouteExportsIsNotRefused)
{
	const std::vector<std::vector<std::pair<std::string, std::string>>> changes = {
		{ { "\"nel_cast_shadows\":true", "\"nel_cast_shadows\":true,\"nel_mrm_nlods\":2000" } },
		{ { "\"nel_cast_shadows\":true", "\"nel_cast_shadows\":true,\"nel_props\":{\"mrm.steps\":2000},\"nel_props_converted\":{\"mrm.steps\":11}" },
		    noKeptOutput() },
		{ { "\"nel_cast_shadows\":true", "\"nel_cast_shadows\":true,\"nel_lod_count\":12,\"nel_lod_name_0\":\"Lod1\"" } },
	};
	for (size_t i = 0; i < changes.size(); ++i)
	{
		SCOPED_TRACE(changes[i][0].second);
		SCheckCase c;
		c.Changes = changes[i];
		std::string err, path;
		std::vector<std::string> outputs;
		EXPECT_EQ(EXIT_SUCCESS, exportCase(NLMISC::toString("direct_%u", (uint)i), c, err, outputs, path)) << err;
		EXPECT_EQ("", err);
		EXPECT_EQ(changes[i].size() > 1 ? 3u : 4u, outputs.size());
	}
}

// A remanence whose trail is longer than its render draws (the corners times the slices plus one above 65536) is an error
// of its node, said as the build of the .max file says it: the other outputs of the file are written. Of 2 corners,
// 32767 slices are the most it takes (65536 points).
TEST_F(CUTMeshUtilsReaderChecks, ARemanenceLongerThanItsRenderDrawsIsAnErrorOfTheNode)
{
	const struct
	{
		uint Slices;
		uint Points;
	} cases[] = { { 32767, 65536 }, { 32768, 65538 }, { 40000, 80002 } };
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
	{
		SCOPED_TRACE(cases[i].Slices);
		SCheckCase c;
		c.Changes.push_back(std::make_pair(std::string("\"nel_rem_num_slices\":2"), std::string(NLMISC::toString("\"nel_rem_num_slices\":%u", cases[i].Slices))));
		std::string err, path;
		std::vector<std::string> outputs;
		const int ret = exportCase(NLMISC::toString("remanence_trail_%u", cases[i].Slices), c, err, outputs, path);
		std::vector<std::string> names = namesOf(outputs);
		if (cases[i].Points <= 65536)
		{
			EXPECT_EQ(EXIT_SUCCESS, ret) << err;
			EXPECT_EQ("", err);
			EXPECT_EQ(4u, outputs.size());
			EXPECT_NE(names.end(), std::find(names.begin(), names.end(), std::string("trail.shape")));
			continue;
		}
		EXPECT_EQ(EXIT_FAILURE, ret);
		EXPECT_EQ("ERROR: " + path + ": node 'Trail': its shape is not built: "
		        + NLMISC::toString("its remanence of 2 corners and %u slices has a trail of %u points (the corners times the slices plus one), and a remanence is "
		                           "drawn with 16-bit indices, which address 65536 points: give it fewer slices or corners (read from nodes[2].extras.nel_rem_corners "
		                           "and nodes[2].extras.nel_rem_num_slices)\n",
		            cases[i].Slices, cases[i].Points),
		    err);
		EXPECT_EQ(3u, outputs.size());
		EXPECT_EQ(names.end(), std::find(names.begin(), names.end(), std::string("trail.shape")));
	}
}

// A file refused at its third node, after the outputs of the instance group and of the two nodes before it were made,
// leaves no file: neither the outputs nor the temporary files they were written to
TEST_F(CUTMeshUtilsReaderChecks, AFileRefusedAfterOutputsWereMadeLeavesNoFile)
{
	SCheckCase c;
	c.Changes.push_back(std::make_pair(std::string("\"nel_rem_num_slices\":2"), std::string("\"nel_rem_num_slices\":1")));
	std::string err, path;
	std::vector<std::string> outputs;
	EXPECT_EQ(EXIT_FAILURE, exportCase("refused_late", c, err, outputs, path));
	EXPECT_NE(std::string::npos, err.find(". Nothing of the file is written: write the file again with the converter\n")) << err;
	EXPECT_TRUE(outputs.empty()) << outputs.size() << " files left, the first " << (outputs.empty() ? std::string() : outputs[0]);
}
// A node whose LOD list names a name two nodes have gives no shape, and says so with the path of the file: the other
// outputs of the file are written
TEST_F(CUTMeshUtilsReaderChecks, ALodListThatNamesTwoNodesIsAnErrorOfTheNodeWithTheFile)
{
	SCheckCase c;
	c.Changes.push_back(std::make_pair(std::string("\"nel_cast_shadows\":true"), std::string("\"nel_cast_shadows\":true,\"nel_lod_count\":1,\"nel_lod_name_0\":\"Lod1\"")));
	c.Changes.push_back(std::make_pair(std::string("\"name\":\"Flare\""), std::string("\"name\":\"Lod1\"")));
	std::string err, path;
	std::vector<std::string> outputs;
	EXPECT_EQ(EXIT_FAILURE, exportCase("lod_twice", c, err, outputs, path));
	EXPECT_EQ("ERROR: " + path + ": node 'Box': its shape is not built: its LOD list names 'Lod1', and 2 nodes of the scene have that name (the ASSET ERROR of "
	                             "this node says which)\n",
	    err.substr(0, err.find('\n') + 1));
	EXPECT_EQ(3u, outputs.size());
}

// A shape name that cannot name its shape file is an error of its node, with the path of the file
TEST_F(CUTMeshUtilsReaderChecks, AShapeNameThatCannotNameItsFileIsAnErrorOfTheNodeWithTheFile)
{
	SCheckCase c;
	c.Changes.push_back(std::make_pair(std::string("\"nel_shape_name\":\"box\""), std::string("\"nel_shape_name\":\"a/b\"")));
	std::string err, path;
	std::vector<std::string> outputs;
	EXPECT_EQ(EXIT_FAILURE, exportCase("shape_name", c, err, outputs, path));
	const std::string head = "ERROR: " + path + ": node 'Box': its shape name 'a/b' cannot name its shape file, as it holds '/'";
	EXPECT_EQ(0u, err.find(head)) << err;
	EXPECT_EQ(err.size() - 1, err.find('\n')) << err;
	EXPECT_EQ(3u, outputs.size());
}

// An output that cannot be opened (its folder is a file) is an error of its own with the system's reason and what to
// check; the other outputs are written
TEST_F(CUTMeshUtilsReaderChecks, AnOutputThatCannotBeOpenedIsAnErrorWithTheReason)
{
	SCheckCase c;
	c.Files.push_back(std::make_pair(std::string("ig"), std::string("x")));
	std::string err, path;
	std::vector<std::string> outputs;
	EXPECT_EQ(EXIT_FAILURE, exportCase("open_fails", c, err, outputs, path));
	const std::string igFile = m_Scratch.dir() + "open_fails_out/ig/box_ig.ig";
	const std::string head = "ERROR: " + igFile + ": '" + igFile + "' cannot be opened for writing (";
	const std::string tail = "): check that its folder exists and can be written to\n";
	ASSERT_EQ(0u, err.find(head)) << err;
	ASSERT_EQ(err.size() - tail.size(), err.find(tail)) << err;
	// (a reason is given: the system's words for it)
	EXPECT_LT(head.size(), err.size() - tail.size()) << err;
	EXPECT_EQ(std::string::npos, err.find("no reason given")) << err;
	const std::vector<std::string> expected = { "ig", "box.shape", "flare.shape", "trail.shape" };
	std::vector<std::string> expectedSorted = expected;
	std::sort(expectedSorted.begin(), expectedSorted.end());
	EXPECT_EQ(expectedSorted, namesOf(outputs));
}

#ifdef NL_OS_WINDOWS
// A path past the 259 characters Windows takes cannot be opened: the error says so, with the remedy (a system that
// takes longer paths opens it, and the case has nothing to say)
TEST_F(CUTMeshUtilsReaderChecks, AnOutputOfAPathPastWhatWindowsTakesSaysWhatToDo)
{
	SCheckCase c;
	c.IgFolder = std::string(250, 'a') + "/";
	std::string err, path;
	std::vector<std::string> outputs;
	exportCase("open_long", c, err, outputs, path);
	if (err.empty())
		GTEST_SKIP() << "this system opens a path of more than 259 characters";
	EXPECT_NE(std::string::npos, err.find("cannot be opened for writing")) << err;
	EXPECT_NE(std::string::npos, err.find("; its path and that of the temporary file written beside it are longer than the 259 characters Windows takes, which is "
	                                      "not supported: write to a shorter path\n"))
	    << err;
}
#endif

// A close of the output that fails (a volume that fails, a disk that is full: the small output was in the buffer of
// the stream until then) is an error of its own, the output is not taken as written, and its file is as it was
TEST_F(CUTMeshUtilsReaderChecks, AnOutputThatIsNotWrittenCompletelyIsAnErrorAndItsFileIsAsItWas)
{
#ifdef NL_OS_WINDOWS
	SCheckCase c;
	c.Files.push_back(std::make_pair(std::string("ig/box_ig.ig"), std::string("the file as it was")));
	c.Locked.push_back("ig/box_ig.ig.tmp0");
	std::string err, path;
	std::vector<std::string> outputs;
	EXPECT_EQ(EXIT_FAILURE, exportCase("close_fails", c, err, outputs, path));
	const std::string igFile = m_Scratch.dir() + "close_fails_out/ig/box_ig.ig";
	EXPECT_NE(std::string::npos,
	    err.find("ERROR: " + igFile + ": '" + igFile + "' is not written completely (check that its folder has room and can be written to): it is as it was\n"))
	    << err;
	EXPECT_EQ("the file as it was", fileText(igFile));
	// (no temporary file is left, and the other outputs are written)
	const std::vector<std::string> expected = { "box.shape", "box_ig.ig", "flare.shape", "trail.shape" };
	EXPECT_EQ(expected, namesOf(outputs));
#else
	GTEST_SKIP() << "the failing close is made with a lock of the bytes of the temporary file, which Windows has";
#endif
}

// An output that cannot take its place (a folder has its name) is an error of its own and its temporary file is
// deleted; the outputs before and after it are written
TEST_F(CUTMeshUtilsReaderChecks, AnOutputThatCannotTakeItsPlaceIsAnErrorAndTheOthersAreWritten)
{
	SCheckCase c;
	c.Folders.push_back("shape/flare.shape");
	std::string err, path;
	std::vector<std::string> outputs;
	EXPECT_EQ(EXIT_FAILURE, exportCase("rename_fails", c, err, outputs, path));
	const std::string flare = m_Scratch.dir() + "rename_fails_out/shape/flare.shape";
	EXPECT_NE(std::string::npos, err.find("ERROR: " + flare + ": the written file cannot take the place of '" + flare + "' (is it open in another program?): it is as it was\n"))
	    << err;
	// (the folder is no file: the others are there, and no temporary file)
	const std::vector<std::string> expected = { "box.shape", "box_ig.ig", "trail.shape" };
	EXPECT_EQ(expected, namesOf(outputs));
}

// The values of a property changed since the conversion are text of the file too, in an error that is not a refusal
TEST_F(CUTMeshUtilsReaderChecks, APropertyValueInAMessageStaysOnOneLine)
{
	SCheckCase c;
	c.Changes.push_back(std::make_pair(std::string("\"nel_cast_shadows\":true"),
	    std::string("\"nel_cast_shadows\":true,\"nel_props\":{\"instance.group\":\"a\\nb\\u2028\"},\"nel_props_converted\":{\"instance.group\":\"old\"}")));
	std::string err, path;
	std::vector<std::string> outputs;
	EXPECT_EQ(EXIT_FAILURE, exportCase("prop_line", c, err, outputs, path));
	EXPECT_NE(std::string::npos, err.find("the NeL property 'instance.group' of the node 'Box' was \"old\" when the file was converted and is \"a\\x0Ab\\u2028\" now"))
	    << err;
	EXPECT_EQ(err.size() - 1, err.find('\n')) << err;
}

TEST_F(CUTMeshUtilsReaderChecks, TextOfTheFileInAMessageStaysOnOneLine)
{
	expectRefused("line",
	    { { { { "\"name\":\"Box\"", "\"name\":\"Bo\\nx\\u2028\"" }, { "\"nel_uv_stages\":[]", "\"nel_uv_stages\":[9]" } }, {},
	          "the node 'Bo\\x0Ax\\u2028': meshes[0].extras.nel_uv_stages[0] is 9, and a vertex buffer has 8 stages, from 0 to 7" },
	        { { { "\"nel_layout\":5", "\"nel_layout\":\"5\\r\"" } }, {}, "asset.extras.nel_layout is '5\\x0D', and the layout of the NeL data is a whole number from 1" } });
}

/* end of file */
