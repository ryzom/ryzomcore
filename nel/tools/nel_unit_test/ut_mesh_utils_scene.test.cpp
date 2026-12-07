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
#include <nel/3d/register_3d.h>
#include <nel/3d/scene.h>
#include <nel/3d/shape.h>
#include <nel/3d/skeleton_shape.h>
#include <nel/pipeline/project_config.h>

#include <algorithm>
#include <map>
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
	// A file of the converter whose names would put files into other folders, beside names that are fine
	const std::string blob = "\"data\":\"4e454c00\"";
	const std::string json = "{\"asset\":{\"version\":\"2.0\",\"extras\":{\"nel_source\":\"a.max\",\"nel_igs\":[{\"name\":\"..\\\\..\\\\escape_ig\","
	    + blob + "},{\"name\":\"Tour d'\xC3\xA9t\xC3\xA9.v2\"," + blob + "}],\"nel_anim\":{\"name\":\"nul\"," + blob
	    + "},\"nel_vegets\":[{\"name\":\"a/escape_veget\"," + blob + "}],\"nel_swt\":{\"name\":\"c:escape\"," + blob
	    + "},\"nel_zones\":[{\"name\":\"zones/../../escape.zone\"," + blob + "},{\"name\":\"other/escape.zone\"," + blob
	    + "},{\"name\":\"zones/fine.zone\"," + blob + "}]}},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],"
	    + "\"nodes\":[{\"name\":\"Box\",\"extras\":{\"nel_shape\":true,\"nel_shape_name\":\"../../escape_shape\"}}]}";
	m_Scratch.write("conv/a.gltf", json);
	CMeshUtilsSettings settings;
	settings.SourceFilePath = m_Scratch.dir() + "conv/a.gltf";
	settings.DestinationDirectoryPath = m_Scratch.mkdir("out/x/shape");
	testing::internal::CaptureStderr();
	const int ret = exportNelGltfScene(settings);
	const std::string err = testing::internal::GetCapturedStderr();
	EXPECT_EQ(EXIT_FAILURE, ret) << err;
	const char *expected[] = { "ERROR: node 'Box': its shape name '../../escape_shape' cannot name its shape file, as it holds '/'",
		"ERROR: instance group '..\\..\\escape_ig': its name cannot name its file, as it holds '\\'",
		"ERROR: animation 'nul': its name cannot name its file, as it is the name of a device on Windows",
		"ERROR: nel_vegets 'a/escape_veget': its name cannot name its file, as it holds '/'",
		"ERROR: nel_swt 'c:escape': its name cannot name its file, as it holds ':'",
		"ERROR: zone 'zones/../../escape.zone': its name cannot name its file, as it holds '/'",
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

/* end of file */
