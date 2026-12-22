/**
 * \file ut_max_shape_build.test.cpp
 * \brief MAXSHAPE::buildSceneShapes: the shapes of a .max scene built in memory, their material
 * mapping back to the scene, equality with what the shape exporter writes, and the reset of the
 * cached referenced scenes. The in-repository sample always runs; the corpus files need
 * NEL_GRAPHICS_DIR. With NEL_SHAPE_PROBE_FILE set, the probe test prints a machine-readable
 * summary of one file for pipeline_max_corpus_test/shape_build_survey.py.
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
#include <nel/misc/class_registry.h>
#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/mem_stream.h>
#include <nel/misc/path.h>
#include <nel/misc/ucstring.h>

#include <nel/3d/animation.h>
#include <nel/3d/material.h>
#include <nel/3d/mesh.h>
#include <nel/3d/mesh_base.h>
#include <nel/3d/mesh_mrm.h>
#include <nel/3d/mesh_mrm_skinned.h>
#include <nel/3d/mesh_multi_lod.h>
#include <nel/3d/register_3d.h>
#include <nel/3d/seg_remanence_shape.h>
#include <nel/3d/lightmap_scene.h>
#include <nel/3d/mesh_lightmapper.h>
#include <nel/3d/texture_cube.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/texture_multi_file.h>
#include <nel/3d/water_shape.h>

#include <nel/pipeline/asset_paths.h>
#include <nel/pipeline/project_config.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <typeinfo>
#include <vector>

#ifdef NL_OS_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#include <sys/wait.h>
#endif

#include "../3d/pipeline_max_export_shape/max_shape_build.h"
#include "../3d/nel_gltf/mesh_shape_build.h"
#include "../3d/pipeline_max_export_shape/lm_scene_build.h"
#include "../3d/pipeline_max_export_shape/material_scene.h"
#include "../3d/pipeline_max_export_shape/material_build.h"
#include "../3d/pipeline_max_export_shape/mesh_build.h"
#include "../3d/pipeline_max_export_shape/mesh_eval.h"
#include "../3d/pipeline_max_export_shape/scene_lib.h"
#include "../3d/pipeline_max_export_common/max_load.h"
#include "../3d/pipeline_max_export_common/max_scene.h"
#include "../3d/pipeline_max_export_common/db_path.h"
#include "../3d/pipeline_max_export_common/export_ids.h"
#include "../3d/pipeline_max_export_common/biped_rig.h"
#include "../3d/pipeline_max_export_common/map_extender_mod.h"
#include "../3d/pipeline_max_export_common/physique_skin.h"
#include "../3d/pipeline_max_export_common/xref_resolve.h"
#include "../3d/nel_gltf/shape_export_bytes.h"
#include "../3d/nel_gltf/mesh_shape_build.h"
#include "../3d/nel_gltf/gltf_node_props.h"
#include "../3d/nel_gltf/hex_blob.h"
#include "../3d/pipeline_max_export_common/node_props.h"
#include "../3d/pipeline_max/scene.h"
#include "../3d/pipeline_max/max_document.h"
#include "../3d/pipeline_max/builtin/i_node.h"
#include "../3d/pipeline_max/builtin/node_impl.h"
#include "../3d/pipeline_max/builtin/scene_impl.h"
#include "../3d/pipeline_max/builtin/reference_maker.h"
#include "../3d/pipeline_max/builtin/geom_object.h"
#include "../3d/pipeline_max/builtin/nel_mtl.h"
#include "../3d/pipeline_max/builtin/nel_objects.h"
#include "../3d/pipeline_max/builtin/param_block_2.h"
#include "../3d/pipeline_max/builtin/storage/geom_buffers.h"
#include "../3d/pipeline_max/storage_ole.h"

#include "ut_pipeline_scratch.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;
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
	void SetUp() override { NL3D::registerSerial3d(); }
};
testing::Environment *const s_Register3d = testing::AddGlobalTestEnvironment(new CRegister3d);

std::string envString(const char *name)
{
	const char *v = getenv(name);
	return v ? std::string(v) : std::string();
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
	uint8 buffer[65536];
	size_t n;
	while ((n = fread(buffer, 1, sizeof(buffer), f)) > 0)
		res.insert(res.end(), buffer, buffer + n);
	fclose(f);
	return res;
}

bool isMeshClass(MAXSHAPE::TShapeClass c)
{
	return c == MAXSHAPE::ShapeMesh || c == MAXSHAPE::ShapeMeshMRM || c == MAXSHAPE::ShapeMeshMRMSkinned
	    || c == MAXSHAPE::ShapeMultiLod;
}

/// The material mapping of one built shape, checked against the scene and the shape. Returns the problems.
std::vector<std::string> checkShape(const MAXSHAPE::SBuiltShape &s)
{
	std::vector<std::string> problems;
	const std::string where = "node '" + s.NodeName + "': ";
	if (!s.Shape)
	{
		problems.push_back(where + "no shape");
		return problems;
	}
	if (MAXSHAPE::classOfShape(s.Shape) != s.Class)
		problems.push_back(where + "class does not match the shape");

	// Scene side: the node material, or the compacted sub-materials of its Multi/Sub-Object. The materials of a
	// multi-LOD shape come in runs: those of the node, then those of each LOD node that gave a slot (LodNode), each run
	// against the material of its own node.
	size_t first = 0;
	while (first < s.Materials.size() || first == 0)
	{
		INode *owner = first < s.Materials.size() && s.Materials[first].LodNode ? s.Materials[first].LodNode : s.Node;
		size_t count = 0;
		while (first + count < s.Materials.size() && (s.Materials[first + count].LodNode ? s.Materials[first + count].LodNode : s.Node) == owner)
			++count;
		if (first == 0 && owner != s.Node)
			problems.push_back(where + "the materials of the node do not come first");
		if (first > 0 && s.Class != MAXSHAPE::ShapeMultiLod)
			problems.push_back(where + "materials of a LOD node in a shape that is no multi-LOD shape");
		CSceneClass *nodeMaterial = SCENELIB::materialOf(*owner);
		std::vector<CSceneClass *> subs;
		std::vector<sint> slots;
		if (MATSCENE::isMultiMaterial(nodeMaterial))
			MATSCENE::compactSubMaterials(nodeMaterial, subs, &slots);
		if (s.Class != MAXSHAPE::ShapeFlare)
		{
			size_t expected = !nodeMaterial ? 1 : (subs.empty() ? 1 : subs.size());
			if (count != expected)
				problems.push_back(where + NLMISC::toString("%u built materials from %u on, the scene gives %u", (uint)count, (uint)first, (uint)expected));
		}
		for (size_t k = 0; k < count; ++k)
		{
			const MAXSHAPE::SBuiltMaterial &m = s.Materials[first + k];
			std::string mk = where + NLMISC::toString("material %u: ", (uint)(first + k));
			if (!nodeMaterial)
			{
				if (m.SceneMaterial || m.MultiMaterial || m.SubMaterialSlot != -1 || m.Name != "Default")
					problems.push_back(mk + "a node without a material maps to the default material only");
			}
			else if (!subs.empty())
			{
				if (m.MultiMaterial != nodeMaterial)
					problems.push_back(mk + "not mapped to the node's Multi/Sub-Object");
				else if (k >= subs.size() || m.SceneMaterial != subs[k] || m.SubMaterialSlot != slots[k])
					problems.push_back(mk + "not the compacted sub-material of its build index");
				else if (dynamic_cast<CReferenceMaker *>(nodeMaterial)->getReference(m.SubMaterialSlot + 1) != dynamic_cast<CReferenceMaker *>(m.SceneMaterial))
					problems.push_back(mk + "the slot does not hold the scene material");
			}
			else if (m.SceneMaterial != nodeMaterial || m.MultiMaterial || m.SubMaterialSlot != -1)
			{
				problems.push_back(mk + "not mapped to the node material");
			}
			if (m.SceneMaterial && m.SceneMaterial->classDesc()->superClassId() != 0xc00)
				problems.push_back(mk + "the scene object is not a material");
		}
		if (count == 0)
			break;
		first += count;
	}

	// Shape side: applying the mapping gives the shape's material list
	if (isMeshClass(s.Class))
	{
		NL3D::CMeshBase *mb = dynamic_cast<NL3D::CMeshBase *>(s.Shape.getPtr());
		uint nb = mb->getNbMaterial();
		std::vector<uint> hits(nb, 0);
		for (size_t k = 0; k < s.Materials.size(); ++k)
		{
			sint sm = s.Materials[k].ShapeMaterial;
			if (sm < -1 || sm >= (sint)nb)
			{
				problems.push_back(where + NLMISC::toString("material %u maps to %d, the shape has %u", (uint)k, sm, nb));
				continue;
			}
			if (sm < 0)
				continue;
			++hits[sm];
			if (materialBytes(mb->getMaterial(sm)) != materialBytes(s.Materials[k].Material))
				problems.push_back(where + NLMISC::toString("material %u differs from shape material %d", (uint)k, sm));
		}
		for (uint i = 0; i < nb; ++i)
			if (hits[i] != 1)
				problems.push_back(where + NLMISC::toString("shape material %u comes from %u built materials", i, hits[i]));
	}
	else if (s.Class == MAXSHAPE::ShapeRemanence)
	{
		NL3D::CSegRemanenceShape *srs = dynamic_cast<NL3D::CSegRemanenceShape *>(s.Shape.getPtr());
		if (s.Materials.size() != 1 || s.Materials[0].ShapeMaterial != 0
		    || materialBytes(srs->getMaterial()) != materialBytes(s.Materials[0].Material))
			problems.push_back(where + "remanence material mapping");
	}
	else if (s.Class == MAXSHAPE::ShapeWater)
	{
		if (s.Materials.size() != 1 || s.Materials[0].ShapeMaterial != -1 || !s.Materials[0].SceneMaterial)
			problems.push_back(where + "water material mapping");
	}
	else if (s.Class == MAXSHAPE::ShapeFlare)
	{
		if (!s.Materials.empty())
			problems.push_back(where + "a flare has no material");
	}
	return problems;
}

/// Loads a .max file, or fails the test
bool load(const std::string &path, PMAXLOAD::SLoadedMax &lm)
{
	return PMAXLOAD::loadMaxFile(path, lm);
}

void freeScene(PMAXLOAD::SLoadedMax &lm)
{
	delete lm.Scene;
	delete lm.Cd;
	delete lm.Dll;
	lm = PMAXLOAD::SLoadedMax();
}

/// Runs the shape exporter on a file into a folder; returns its exit code, and its output in output
int runExporter(const std::string &maxPath, const std::string &outDir, const std::string &db, std::string &output)
{
	std::string args;
	if (!db.empty())
		args += "--db \"" + db + "\" ";
	args += "\"" + maxPath + "\" \"" + outDir + "\"";
	return NLUTPIPELINE::runProgram(PMB_SHAPE_EXPORTER, args, output);
}

/// Compares the in-memory shapes of a file with the files the exporter writes for it: the exporter ends with the exit
/// code given (1 when a node it takes is not built, with the error line of the node among those it says), and writes
/// the shape of every node that is built
void expectSameAsExporter(const std::string &maxPath, const std::string &db, const CScratchDir &scratch, const std::string &sub,
    int exitCode = 0, const std::string &errorLine = std::string())
{
	std::string outDir = scratch.mkdir(sub);
	std::string output;
	ASSERT_EQ(exitCode, runExporter(maxPath, outDir, db, output)) << maxPath << ": " << output;
	if (!errorLine.empty())
		EXPECT_NE(std::string::npos, output.find(errorLine)) << output;
	MAXSHAPE::setDatabaseRoot(db);
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(maxPath, lm)) << maxPath;
	MAXSHAPE::SSceneShapes shapes;
	MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), shapes);
	std::vector<std::string> written;
	NLMISC::CPath::getPathContent(outDir, false, false, true, written, nullptr, true);
	EXPECT_EQ(written.size(), shapes.Shapes.size()) << maxPath;
	for (size_t i = 0; i < shapes.Shapes.size(); ++i)
	{
		const MAXSHAPE::SBuiltShape &s = shapes.Shapes[i];
		EXPECT_TRUE(s.ExportedByShapeProcess);
		std::vector<uint8> bytes;
		std::string err;
		ASSERT_TRUE(NLGLTF::shapeToExportFileBytes(s.Shape, bytes, &err)) << err;
		std::vector<uint8> file = fileBytes(outDir + NLMISC::toLowerAscii(s.NodeName) + ".shape");
		EXPECT_FALSE(file.empty()) << maxPath << ": " << s.NodeName;
		EXPECT_TRUE(bytes == file) << maxPath << ": " << s.NodeName << " differs from the exported file";
	}
	freeScene(lm);
}

const std::string s_Street = std::string(NEL_REPO_SOURCE) + "nel/samples/3d/cluster_viewer/max/street.max";

} // namespace

// ---------------------------------------------------------------------------------------------
// The skinned MRM refused

// A skinned mesh of 1700 faces in a strip, whose corners each have texture coordinates of their own: 1702 positions,
// under the vertex count the class of skinned MRMs takes, but 5100 wedges at its finest level, more than the buffer of
// the skin manager holds (NL3D_MESH_SKIN_MANAGER_MAXVERTICES): the shape build refuses it as an MRM, whatever the
// builder does with the coarser levels
TEST(CUTMaxShapeBuild, ASkinnedMrmOfMoreWedgesThanTheSkinManagerHoldsIsRefused)
{
	NL3D::CMesh::CMeshBuild mb;
	mb.VertexFlags = NL3D::CVertexBuffer::PositionFlag | NL3D::CVertexBuffer::NormalFlag | NL3D::CVertexBuffer::TexCoord0Flag | NL3D::CVertexBuffer::PaletteSkinFlag;
	mb.NumCoords[0] = 2;
	const uint faces = 1700;
	const uint columns = (faces + 1) / 2 + 1;
	for (uint i = 0; i < columns; ++i)
	{
		mb.Vertices.push_back(NLMISC::CVector(0.1f * (float)i, 0.f, 0.f));
		mb.Vertices.push_back(NLMISC::CVector(0.1f * (float)i, 1.f, 0.f));
	}
	mb.SkinWeights.resize(mb.Vertices.size());
	for (size_t v = 0; v < mb.Vertices.size(); ++v)
	{
		mb.SkinWeights[v].MatrixId[0] = 0;
		mb.SkinWeights[v].Weights[0] = 1.f;
	}
	mb.BonesNames.push_back("Bip01");
	for (uint f = 0; f < faces; ++f)
	{
		const uint c = f / 2;
		const sint32 corners[3] = { (sint32)(f % 2 ? 2 * c + 1 : 2 * c), (sint32)(2 * c + 2), (sint32)(f % 2 ? 2 * c + 3 : 2 * c + 1) };
		NL3D::CMesh::CFace face;
		face.MaterialId = 0;
		face.SmoothGroup = 1;
		for (uint k = 0; k < 3; ++k)
		{
			face.Corner[k].Vertex = corners[k];
			face.Corner[k].Normal = NLMISC::CVector(0.f, 0.f, 1.f);
			face.Corner[k].Uvws[0] = NLMISC::CUVW((float)(f * 3 + k) / 8192.f, (float)k / 4.f, 0.f);
		}
		mb.Faces.push_back(face);
	}
	ASSERT_TRUE(NL3D::CMeshMRMSkinned::isCompatible(mb)) << "the precondition: the class of skinned MRMs takes its vertex count";
	NL3D::CMeshBase::CMeshBaseBuild base;
	base.Materials.resize(1);
	base.Materials[0].initLighted();
	std::vector<NL3D::CMesh::CMeshBuild *> noMorphTargets;
	std::vector<sint> materialRemap;
	std::string reason;
	NL3D::CMeshBase *built = NLGLTF::buildMeshShape(base, mb, noMorphTargets, true, NL3D::CMRMParameters(), materialRemap, &reason);
	EXPECT_TRUE(built == NULL);
	EXPECT_EQ("skinned-maxverts", reason);
	delete built;
}

// ---------------------------------------------------------------------------------------------
// The in-repository sample

TEST(CUTMaxShapeBuild, StreetSampleBuildsWithAConsistentMapping)
{
	MAXSHAPE::setDatabaseRoot("");
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(s_Street, lm));
	MAXSHAPE::SSceneShapes shapes;
	MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), shapes);
	ASSERT_FALSE(shapes.Shapes.empty());
	uint materials = 0;
	for (size_t i = 0; i < shapes.Shapes.size(); ++i)
	{
		const MAXSHAPE::SBuiltShape &s = shapes.Shapes[i];
		std::vector<std::string> problems = checkShape(s);
		for (size_t p = 0; p < problems.size(); ++p)
			ADD_FAILURE() << problems[p];
		EXPECT_FALSE(s.NodeName.empty());
		EXPECT_EQ(SCENELIB::nodeName(*s.Node), s.NodeName);
		materials += (uint)s.Materials.size();
		// The world matrix is the node's at tick 0
		SCENELIB::SNodeTMCache cache;
		cache.SceneRoot = nullptr;
		NLMISC::CMatrix m;
		MAXSCENE::convertMatrix(m, SCENELIB::getNodeTM(s.Node, cache));
		EXPECT_EQ(m.getPos(), s.WorldMatrix.getPos());
	}
	EXPECT_GT(materials, 0u);
	freeScene(lm);
}

TEST(CUTMaxShapeBuild, StreetSampleIsWhatTheExporterWrites)
{
	// Box02 of the sample is a Boolean object, which the shape export does not read as a mesh (the reference plugin
	// builds it): the node is not built, so the run fails with its error line, and the shapes of the other nodes are
	// written, the ones the build gives
	CScratchDir scratch("max_shape_build_street");
	expectSameAsExporter(s_Street, "", scratch, "out", 1, "ERROR: node 'Box02': its shape is not built: its object is not read as a mesh");
}

// A Boolean compound object, whose mesh the file does not store, gives no mesh: the evaluation says it once per file as
// an asset error that names the node, the object, what the file stores and the remedy, and the run of the exporter ends
// with the node's error. Box02 of the sample is a Boolean of Booleans
TEST(CUTMaxShapeBuild, ABooleanObjectIsAnAssetErrorWithItsRemedy)
{
	const std::string what = "node 'Box02' in " + s_Street
	    + ": its object is a Boolean compound object (0x51db4f2f, 0x1c596b1a): the file stores its operands and its operation, not the mesh "
	      "they give, and the export does not make that mesh. Collapse the object to an Editable Mesh\n";
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(s_Street, lm));
	INode *node = nullptr;
	CSceneClassContainer *container = lm.Scene->container();
	for (CStorageContainer::TStorageObjectConstIt it = container->chunks().begin(); it != container->chunks().end(); ++it)
	{
		CNodeImpl *n = dynamic_cast<CNodeImpl *>(it->second);
		if (n && ucstring(n->userName()).toUtf8() == "Box02")
			node = n;
	}
	ASSERT_TRUE(node);
	MATBUILD::setMessageSource(s_Street);
	for (uint pass = 0; pass < 2; ++pass)
	{
		SCOPED_TRACE(pass);
		MESHEVAL::SEvalMesh mesh;
		std::vector<std::string> warnings;
		testing::internal::CaptureStderr();
		const bool evaluated = MESHEVAL::evalNodeMesh(*node, mesh, &warnings);
		const std::string said = testing::internal::GetCapturedStderr();
		EXPECT_FALSE(evaluated);
		EXPECT_EQ(std::vector<std::string>(1, "object:(0x51db4f2f, 0x1c596b1a)"), warnings);
		EXPECT_EQ(pass ? std::string() : "ASSET ERROR: " + what, said);
	}
	MATBUILD::setMessageSource(std::string());
	freeScene(lm);

	CScratchDir scratch("max_shape_build_boolean");
	std::string output;
	EXPECT_EQ(1, runExporter(s_Street, scratch.mkdir("out"), "", output));
	const size_t at = output.find("ASSET ERROR: node 'Box02' in ");
	ASSERT_NE(std::string::npos, at) << output;
	EXPECT_EQ(std::string::npos, output.find("ASSET ERROR: ", at + 1)) << output;
}

TEST(CUTMaxShapeBuild, ACircleSplineIsNotBuiltAndItsWarningSaysWhy)
{
	// The Circles of the test scene: Circle01 (radius 0.5, 6 interpolation steps) and spline_edit (the same under an
	// Edit Spline modifier). The reference exporter plugin writes each capped, but chooses the triangles of the cap among
	// equal ones by the last bits of the modelling program's arithmetic, which the export does not reproduce: the node is
	// not built, its warning says so with the parameters read, and the run fails with the node's error line
	CScratchDir scratch("max_shape_build_circle");
	const std::string outDir = scratch.mkdir("out");
	std::string output;
	EXPECT_EQ(1, runExporter(PIPELINE_MAX_TEST_SCENE, outDir, "", output));
	for (const char *node : { "Circle01", "spline_edit" })
	{
		SCOPED_TRACE(node);
		const std::string warning = std::string("WARNING: shape-class '") + node
		    + "' \xe2\x80\x94 a Circle (radius 0.5, 6 interpolation steps) is not built: the modelling program chooses the triangles of its cap among equal ones";
		EXPECT_NE(std::string::npos, output.find(warning)) << output;
		EXPECT_NE(std::string::npos, output.find(std::string("ERROR: node '") + node + "': its shape is not built: its object is not read as a mesh")) << output;
		EXPECT_FALSE(NLMISC::CFile::fileExists(outDir + NLMISC::toLowerAscii(std::string(node)) + ".shape"));
	}
	// the other closed spline of the scene is capped as before
	EXPECT_TRUE(NLMISC::CFile::fileExists(outDir + "line06.shape")) << output;
}

TEST(CUTMaxShapeBuild, TheExporterRefusesANodeNameThatCannotNameItsFile)
{
	// A copy of the sample with a node renamed (the name is stored once, as UTF-16, of the same length) so that its
	// shape would be written two folders up
	CScratchDir scratch("max_shape_build_unusable_name");
	std::vector<uint8> bytes = fileBytes(s_Street);
	ASSERT_FALSE(bytes.empty());
	const char *from = "Sphere01", *to = "..\\..\\e1";
	std::vector<uint8> a, b;
	for (size_t i = 0; from[i]; ++i)
	{
		a.push_back((uint8)from[i]);
		a.push_back(0);
		b.push_back((uint8)to[i]);
		b.push_back(0);
	}
	std::vector<uint8>::iterator at = std::search(bytes.begin(), bytes.end(), a.begin(), a.end());
	ASSERT_TRUE(at != bytes.end());
	ASSERT_TRUE(std::search(at + 1, bytes.end(), a.begin(), a.end()) == bytes.end());
	std::copy(b.begin(), b.end(), at);
	const std::string maxPath = scratch.dir() + "renamed.max";
	{
		FILE *f = NLMISC::nlfopen(maxPath, "wb");
		ASSERT_TRUE(f != nullptr);
		fwrite(&bytes[0], 1, bytes.size(), f);
		fclose(f);
	}
	const std::string outDir = scratch.mkdir("x/y/out");
	std::string output;
	// the node's file is not written, the others are, and the run fails (an error, as in the other export tools)
	EXPECT_EQ(1, NLUTPIPELINE::runProgram(PMB_SHAPE_EXPORTER, "\"" + maxPath + "\" \"" + outDir + "\"", output));
	EXPECT_NE(std::string::npos, output.find("ERROR: node '..\\..\\e1': its name cannot name its shape file (it holds '\\', which a file name cannot hold on "
	                                         "every system): rename the node"))
	    << output;
	EXPECT_NE(std::string::npos, output.find("SKIPCLASS unusable-name 1")) << output;
	// the other nodes are exported, nothing of the renamed one anywhere
	EXPECT_TRUE(NLMISC::CFile::fileExists(outDir + "sphere02.shape")) << output;
	std::vector<std::string> files;
	NLMISC::CPath::getPathContent(scratch.dir(), true, false, true, files, nullptr, true);
	for (size_t i = 0; i < files.size(); ++i)
		EXPECT_NE("e1.shape", NLMISC::CFile::getFilename(files[i])) << files[i];
}

TEST(CUTMaxShapeBuild, OnlyNodes)
{
	MAXSHAPE::setDatabaseRoot("");
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(s_Street, lm));
	MAXSHAPE::SSceneShapes all;
	MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), all);
	ASSERT_GE(all.Shapes.size(), 2u);
	MAXSHAPE::SSceneBuildOptions options;
	options.OnlyNodes.push_back(all.Shapes[1].Node);
	MAXSHAPE::SSceneShapes one;
	MAXSHAPE::buildSceneShapes(lm, options, one);
	ASSERT_EQ(1u, one.Shapes.size());
	EXPECT_EQ(all.Shapes[1].NodeName, one.Shapes[0].NodeName);
	std::vector<uint8> a, b;
	std::string err;
	ASSERT_TRUE(NLGLTF::shapeToExportFileBytes(all.Shapes[1].Shape, a, &err));
	ASSERT_TRUE(NLGLTF::shapeToExportFileBytes(one.Shapes[0].Shape, b, &err));
	EXPECT_TRUE(a == b);
	freeScene(lm);
}

TEST(CUTMaxShapeBuild, SceneCaches)
{
	// The cache of referenced scenes: a load is kept until the file changes or the caller drops it
	CScratchDir scratch("max_shape_build_cache");
	std::string a = scratch.dir() + "a.max";
	ASSERT_TRUE(NLMISC::CFile::copyFile(a, s_Street));
	MAXSHAPE::resetSceneCaches();
	PMAXLOAD::SLoadedMax *first = PMAXLOAD::loadMaxFileCached(a);
	ASSERT_TRUE(first != nullptr);
	EXPECT_TRUE(PMAXLOAD::isCachedFile(a));
	EXPECT_EQ(first, PMAXLOAD::loadMaxFileCached(a));
	EXPECT_EQ(0u, MAXSHAPE::dropChangedSceneCaches());
	// A changed modification time drops it
	uint32 mtime = NLMISC::CFile::getFileModificationDate(a);
	ASSERT_TRUE(NLMISC::CFile::setFileModificationDate(a, mtime + 10));
	EXPECT_EQ(1u, MAXSHAPE::dropChangedSceneCaches());
	EXPECT_FALSE(PMAXLOAD::isCachedFile(a));
	ASSERT_TRUE(PMAXLOAD::loadMaxFileCached(a) != nullptr);
	// A cached failure is dropped when the file appears
	std::string missing = scratch.dir() + "missing.max";
	EXPECT_TRUE(PMAXLOAD::loadMaxFileCached(missing) == nullptr);
	EXPECT_TRUE(PMAXLOAD::isCachedFile(missing));
	ASSERT_TRUE(NLMISC::CFile::copyFile(missing, s_Street));
	EXPECT_EQ(1u, MAXSHAPE::dropChangedSceneCaches());
	EXPECT_TRUE(PMAXLOAD::loadMaxFileCached(missing) != nullptr);
	// One file by name, in another spelling of its path
	std::string other = a;
	for (size_t i = 0; i < other.size(); ++i)
		if (other[i] == '/')
			other[i] = '\\';
#ifdef NL_OS_WINDOWS
	other = NLMISC::toUpperAscii(other);
#endif
	EXPECT_EQ(1u, MAXSHAPE::dropCachedScene(other));
	EXPECT_FALSE(PMAXLOAD::isCachedFile(a));
	EXPECT_TRUE(PMAXLOAD::isCachedFile(missing));
	// Everything
	MAXSHAPE::resetSceneCaches();
	std::vector<std::string> cached;
	PMAXLOAD::cachedFiles(cached);
	EXPECT_TRUE(cached.empty());
}

TEST(CUTMaxShapeBuild, DatabaseRootIsReset)
{
	// Two roots with a file each, and an alias into a third folder
	CScratchDir scratch("max_shape_build_dbroot");
	scratch.write("first/stuff/in_first.max", "x");
	scratch.write("second/stuff/in_second.max", "x");
	scratch.write("aliased/in_alias.max", "x");
	std::string out;
	MAXSHAPE::setDatabaseRoot(scratch.dir() + "first");
	DBPATH::addAlias("Q:\\somewhere", scratch.dir() + "aliased");
	EXPECT_TRUE(DBPATH::resolve("R:\\graphics\\stuff\\in_first.max", out));
	EXPECT_TRUE(DBPATH::resolve("Q:\\somewhere\\in_alias.max", out));
	// The historical database drive and network share resolve like R:\graphics
	EXPECT_TRUE(DBPATH::resolve("W:\\database\\stuff\\in_first.max", out));
	EXPECT_TRUE(DBPATH::resolve("\\\\Amiga\\3D\\Database\\stuff\\in_first.max", out));
	// Another root: the first root and the alias are gone
	MAXSHAPE::setDatabaseRoot(scratch.dir() + "second");
	EXPECT_EQ(scratch.dir() + "second", DBPATH::defaultRoot());
	EXPECT_FALSE(DBPATH::resolve("R:\\graphics\\stuff\\in_first.max", out));
	EXPECT_FALSE(DBPATH::resolve("Q:\\somewhere\\in_alias.max", out));
	EXPECT_TRUE(DBPATH::resolve("R:\\graphics\\stuff\\in_second.max", out));
	MAXSHAPE::setDatabaseRoot("");
	EXPECT_TRUE(DBPATH::defaultRoot().empty());
}

// The line that says why an input gives no database root: the input, the rule and the remedy
static std::string noDatabaseRoot(const std::string &input)
{
	return input + ": the graphics folder is not found: it is the folder 'graphics' of the project of the input, the nearest folder above it that "
	               "holds a '.nel' folder, and no folder above it holds one; give the graphics folder with --db <graphics folder>";
}

// The database root of an input, one rule for every tool (DBPATH::deduceRoot): the graphics folder of the project the input
// is in (CAssetPaths, the nearest folder above it that holds '.nel'), whatever the folders of its path are named; a root
// given with --db is kept whatever the project
TEST(CUTMaxShapeBuild, TheDatabaseRootOfAnInputIsTheGraphicsFolderOfItsProject)
{
	CScratchDir scratch("max_shape_build_dbroot_rule");
	// a project, and another below folders of the names a graphics folder has inside
	scratch.mkdir("project/.nel");
	scratch.mkdir("stuff/landscape/project/.nel");
	const std::string outer = scratch.dir() + "project/graphics", inner = scratch.dir() + "stuff/landscape/project/graphics";
	const std::string inputs[] = { "/sfx/meshes/b.max", "/interfaces/b.max", "/sky_v2/max/b.max", "/stuff/a/landscape/b.max", "/landscape/ligo/b.max", "/b.max" };
	std::string root, why;
	for (size_t i = 0; i < sizeof(inputs) / sizeof(inputs[0]); ++i)
	{
		SCOPED_TRACE(inputs[i]);
		scratch.write("project/graphics" + inputs[i], "x");
		scratch.write("stuff/landscape/project/graphics" + inputs[i], "x");
		root.clear();
		EXPECT_TRUE(DBPATH::deduceRoot(outer + inputs[i], root, why)) << why;
		EXPECT_EQ(outer, root);
		root.clear();
		EXPECT_TRUE(DBPATH::deduceRoot(inner + inputs[i], root, why)) << why;
		EXPECT_EQ(inner, root);
	}
	// the input in another folder of the project, and by a path that goes up and down again
	EXPECT_TRUE(DBPATH::deduceRoot(scratch.write("project/work/stuff/b.max", "x"), root, why)) << why;
	EXPECT_EQ(outer, root);
	EXPECT_TRUE(DBPATH::deduceRoot(scratch.dir() + "project/work/../graphics/sfx/meshes/b.max", root, why)) << why;
	EXPECT_EQ(outer, root);
	// the tools: the files are looked up there
	DBPATH::reset();
	EXPECT_TRUE(DBPATH::setRootFromInput(outer + "/sfx/meshes/b.max"));
	std::string out;
	EXPECT_TRUE(DBPATH::resolve("R:\\graphics\\stuff\\a\\landscape\\b.max", out));
	EXPECT_EQ(outer + "/stuff/a/landscape/b.max", out);
	EXPECT_FALSE(DBPATH::missingRootNeeded());
	// --db wins
	DBPATH::reset();
	DBPATH::setDefaultRoot(inner);
	EXPECT_TRUE(DBPATH::setRootFromInput(outer + "/stuff/a/landscape/b.max"));
	EXPECT_EQ(inner, DBPATH::defaultRoot());
	DBPATH::reset();
}

// An input that gives no database root, outside every project or in one without a graphics folder: the tool goes on, and the
// first lookup that needs the root says why, once, after which the tool fails its run (missingRootNeeded)
TEST(CUTMaxShapeBuild, AnInputWithoutADatabaseRootIsSaidAtTheFirstLookupThatNeedsIt)
{
	CScratchDir scratch("max_shape_build_dbroot_none");
	scratch.mkdir("project/.nel");
	std::string root, why;
	const std::string bare = scratch.write("project/stuff/b.max", "x");
	EXPECT_FALSE(DBPATH::deduceRoot(bare, root, why));
	EXPECT_EQ(0u, why.find(bare + ": the graphics folder is not found. The project root '" + scratch.dir() + "project/' has no 'graphics' folder.")) << why;
	EXPECT_NE(std::string::npos, why.find(" Or give the graphics folder with --db <graphics folder>")) << why;

	const std::string enclosing = NLUTPIPELINE::enclosingProject(scratch.dir());
	if (!enclosing.empty())
		GTEST_SKIP() << "the scratch folder lies in the project " << enclosing << ", so a file outside every project cannot be tried";
	// the names of the folders give no root, and neither does a project the path only passes through
	const std::string none = scratch.write("outside/graphics/stuff/b.max", "x");
	EXPECT_FALSE(DBPATH::deduceRoot(none, root, why));
	EXPECT_EQ(noDatabaseRoot(none), why);
	const std::string through = scratch.dir() + "project/stuff/../../outside/graphics/stuff/b.max";
	EXPECT_FALSE(DBPATH::deduceRoot(through, root, why));
	EXPECT_EQ(noDatabaseRoot(through), why);

	DBPATH::reset();
	EXPECT_FALSE(DBPATH::setRootFromInput(none));
	EXPECT_FALSE(DBPATH::missingRootNeeded());
	std::string out;
	testing::internal::CaptureStderr();
	EXPECT_FALSE(DBPATH::resolve("R:\\graphics\\stuff\\b.max", out));
	EXPECT_FALSE(DBPATH::resolve("R:\\graphics\\stuff\\c.max", out));
	EXPECT_EQ("ERROR: " + noDatabaseRoot(none) + "\n", testing::internal::GetCapturedStderr());
	EXPECT_TRUE(DBPATH::missingRootNeeded());
	// a root given with --db is all the lookup needs
	DBPATH::reset();
	DBPATH::setDefaultRoot(scratch.dir() + "outside/graphics");
	EXPECT_TRUE(DBPATH::setRootFromInput(none));
	EXPECT_TRUE(DBPATH::resolve("R:\\graphics\\stuff\\b.max", out));
	EXPECT_FALSE(DBPATH::missingRootNeeded());
	DBPATH::reset();
}

// A database root or an alias root given with a trailing slash (or with backslashes, on Windows) gives each file the spelling
// it has under the root given without: a second spelling, with "//", would be a second entry in the caches keyed by path
TEST(CUTMaxShapeBuild, ARootWithATrailingSlashGivesEachFileOneSpelling)
{
	CScratchDir scratch("max_shape_build_dbroot_slash");
	scratch.write("db/stuff/in_db.max", "x");
	scratch.write("aliased/in_alias.max", "x");
	const std::string db = scratch.dir() + "db";
	const std::string aliased = scratch.dir() + "aliased";
	std::vector<std::pair<std::string, std::string> > roots;
	roots.push_back(std::make_pair(db, aliased));
	roots.push_back(std::make_pair(db + "/", aliased + "/"));
	roots.push_back(std::make_pair(db + "//", aliased + "//"));
#ifdef NL_OS_WINDOWS
	std::string dbBack = db + "\\";
	std::string aliasedBack = aliased + "\\";
	std::replace(dbBack.begin(), dbBack.end(), '/', '\\');
	std::replace(aliasedBack.begin(), aliasedBack.end(), '/', '\\');
	roots.push_back(std::make_pair(dbBack, aliasedBack));
#endif
	for (size_t i = 0; i < roots.size(); ++i)
	{
		SCOPED_TRACE(roots[i].first);
		MAXSHAPE::setDatabaseRoot(roots[i].first);
		DBPATH::addAlias("Q:\\somewhere\\", roots[i].second);
		EXPECT_EQ(db, DBPATH::defaultRoot());
		std::string out;
		EXPECT_TRUE(DBPATH::resolve("R:\\graphics\\stuff\\in_db.max", out));
		EXPECT_EQ(db + "/stuff/in_db.max", out);
		EXPECT_TRUE(DBPATH::resolve("Q:\\somewhere\\in_alias.max", out));
		EXPECT_EQ(aliased + "/in_alias.max", out);
	}
	MAXSHAPE::setDatabaseRoot("");
}

TEST(CUTMaxShapeBuild, BuildsANodeSubsetAgainAndRefusesATruncatedFile)
{
	// One scene built whole and then without its first node; the file truncated on disk does not
	// load, and once restored it builds the same shapes as the first time (two different files and
	// the caches: AnotherFileThenTheFirstAgainAfterItChanged)
	CScratchDir scratch("max_shape_build_reopen");
	std::string a = scratch.dir() + "a.max";
	ASSERT_TRUE(NLMISC::CFile::copyFile(a, s_Street));
	MAXSHAPE::setDatabaseRoot(scratch.dir());
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(a, lm));
	MAXSHAPE::SSceneShapes shapesA;
	MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), shapesA);
	ASSERT_FALSE(shapesA.Shapes.empty());
	std::vector<uint8> firstA;
	std::string err;
	ASSERT_TRUE(NLGLTF::shapeToExportFileBytes(shapesA.Shapes[0].Shape, firstA, &err));
	// The same scene without its first node
	MAXSHAPE::SSceneBuildOptions bOptions;
	for (size_t i = 1; i < shapesA.Shapes.size(); ++i)
		bOptions.OnlyNodes.push_back(shapesA.Shapes[i].Node);
	MAXSHAPE::SSceneShapes shapesB;
	MAXSHAPE::buildSceneShapes(lm, bOptions, shapesB);
	EXPECT_EQ(shapesA.Shapes.size() - 1, shapesB.Shapes.size());
	freeScene(lm);
	// A changes on disk (here: a corrupt copy), the caches are checked, A is loaded again
	{
		std::vector<uint8> bytes = fileBytes(s_Street);
		FILE *f = NLMISC::nlfopen(a, "wb");
		ASSERT_TRUE(f != NULL);
		fwrite(&bytes[0], 1, bytes.size() / 2, f);
		fclose(f);
		uint32 mtime = NLMISC::CFile::getFileModificationDate(a);
		NLMISC::CFile::setFileModificationDate(a, mtime + 10);
	}
	MAXSHAPE::dropChangedSceneCaches();
	PMAXLOAD::SLoadedMax lm2;
	EXPECT_FALSE(load(a, lm2)) << "a truncated file must not load";
	// Restored: the same shapes as the first time
	ASSERT_TRUE(NLMISC::CFile::copyFile(a, s_Street));
	MAXSHAPE::dropChangedSceneCaches();
	ASSERT_TRUE(load(a, lm2));
	MAXSHAPE::SSceneShapes again;
	MAXSHAPE::buildSceneShapes(lm2, MAXSHAPE::SSceneBuildOptions(), again);
	ASSERT_EQ(shapesA.Shapes.size(), again.Shapes.size());
	std::vector<uint8> secondA;
	ASSERT_TRUE(NLGLTF::shapeToExportFileBytes(again.Shapes[0].Shape, secondA, &err));
	EXPECT_TRUE(firstA == secondA);
	freeScene(lm2);
	MAXSHAPE::setDatabaseRoot("");
}

// ---------------------------------------------------------------------------------------------
// Corpus files (NEL_GRAPHICS_DIR)

namespace {

// Representative files of the public graphics repository, relative to the graphics folder
#define CORPUS_STATIC_MESH "landscape/water/datasreusable/chute/chutea.max"
#define CORPUS_MULTI_SUB "stuff/fyros/decors/constructions/ambassadekalab/fy_cn_ambassykalab_a_nocluster.max"
#define CORPUS_SKINNED "stuff/fyros/agents/actors/male/fy_hom_armor01.max"
#define CORPUS_MULTI_LOD "stuff/fyros/decors/vegetations/fy_s1_baobab_a.max"
#define CORPUS_WATER "landscape/water/meshes/desert/waterfyrosoasis.max"
#define CORPUS_WATERFALL "landscape/ligo/jungle/max/zonematerial-jungle-2_waterfall.max"
#define CORPUS_XREF "stuff/fyros/decors/constructions/fy_cn_hall_conseil/fy_hall_conseil.max"
// The one file of the folder with Editable Poly objects (untextured, each with a map channel 1)
#define CORPUS_EDITABLE_POLY "stuff/generique/agents/accessories/mesh_wip/newweapons_max8.max"
// A work file with two nodes named Bip01 at the top of its scene (the objects 1966 and 2872)
#define CORPUS_TWO_BIP01 "stuff/generique/agents/actors/male/wip/ge_hom_armor03_poor01.max"

struct SCorpusFile
{
	const char *Path; ///< relative to the graphics folder
	const char *Why;
	MAXSHAPE::TShapeClass Class; ///< a shape of this class is expected
};

// clang-format off
const SCorpusFile s_CorpusFiles[] = {
	{ CORPUS_STATIC_MESH, "static mesh", MAXSHAPE::ShapeMesh },
	{ CORPUS_MULTI_SUB, "Multi/Sub-Object materials", MAXSHAPE::ShapeMesh },
	{ CORPUS_SKINNED, "skinned character part", MAXSHAPE::ShapeMeshMRMSkinned },
	{ CORPUS_MULTI_LOD, "multi-LOD", MAXSHAPE::ShapeMultiLod },
	{ CORPUS_WATER, "water", MAXSHAPE::ShapeWater },
	{ CORPUS_WATERFALL, "waterfall with texture matrix animation", MAXSHAPE::ShapeMesh },
	{ CORPUS_XREF, "XRef objects", MAXSHAPE::ShapeMesh },
};
// clang-format on

class CUTMaxShapeCorpus : public testing::Test
{
protected:
	void SetUp() override
	{
		m_Graphics = envString("NEL_GRAPHICS_DIR");
		if (m_Graphics.empty())
			GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
		m_Graphics = NLMISC::CPath::standardizePath(m_Graphics, true);
	}
	void TearDown() override { MAXSHAPE::setDatabaseRoot(""); }
	std::string m_Graphics;
};

} // namespace

// A remanence whose trail is longer than its render draws (the corners times the slices plus one above 65536) is an error
// of its node, in the words the reader of a glTF of the converter uses for it, and gives no shape; with the slices of the
// file it is built, and with as many as its corners allow (65536 points), and not with one more
TEST_F(CUTMaxShapeCorpus, ARemanenceLongerThanItsRenderDrawsIsAnErrorOfTheNode)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	// the corners of the remanence of the file, from its first build; the slices of a pass: 0 the file's own, then the
	// most the corners allow, one more, and 40000
	uint corners = 0;
	for (int pass = 0; pass < 4; ++pass)
	{
		SCOPED_TRACE(pass);
		if (pass)
			ASSERT_GT(corners, 0u);
		const uint slices = pass == 0 ? 0 : (pass == 1 ? 65536 / corners - 1 : (pass == 2 ? 65536 / corners : 40000));
		const bool longer = slices > 0 && (uint64)corners * (slices + 1) > 65536;
		PMAXLOAD::SLoadedMax lm;
		ASSERT_TRUE(load(m_Graphics + "sfx/meshtoparticle/fy_wea_epee1m_trail.max", lm));
		CNodeImpl *trail = nullptr;
		for (CStorageContainer::TStorageObjectConstIt it = lm.Scene->container()->chunks().begin(); it != lm.Scene->container()->chunks().end(); ++it)
		{
			CNodeImpl *node = dynamic_cast<CNodeImpl *>(it->second);
			if (node && ucstring(node->userName()).toUtf8() == "Fy_Wea_Epee1M_trail_00")
				trail = node;
		}
		ASSERT_TRUE(trail != nullptr);
		if (slices)
		{
			NODEPROPS::CMaxNodeProps props(trail);
			std::string why;
			ASSERT_TRUE(props.set(NLSCENEPROPS::findNodeProp("remanence.slice_number"), NLSCENEPROPS::CPropValue::fromInt(slices), why)) << why;
		}
		MAXSHAPE::SSceneShapes shapes;
		testing::internal::CaptureStderr();
		MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), shapes);
		const std::string err = testing::internal::GetCapturedStderr();
		bool built = false, skipped = false;
		for (size_t i = 0; i < shapes.Shapes.size(); ++i)
		{
			if (shapes.Shapes[i].NodeName != "Fy_Wea_Epee1M_trail_00" || shapes.Shapes[i].Class != MAXSHAPE::ShapeRemanence)
				continue;
			built = true;
			const NL3D::CSegRemanenceShape *remanence = dynamic_cast<const NL3D::CSegRemanenceShape *>(shapes.Shapes[i].Shape.getPtr());
			ASSERT_TRUE(remanence != nullptr);
			if (!pass)
				corners = remanence->getNumCorners();
			else
				EXPECT_EQ(slices, remanence->getNumSlices());
		}
		for (size_t i = 0; i < shapes.Skipped.size(); ++i)
			skipped |= shapes.Skipped[i].NodeName == "Fy_Wea_Epee1M_trail_00" && shapes.Skipped[i].Reason == "remanence-trail";
		EXPECT_EQ(!longer, built);
		EXPECT_EQ(!!longer, skipped);
		const std::string head = "ERROR: node 'Fy_Wea_Epee1M_trail_00': its shape is not built: its remanence of ";
		const std::string::size_type at = err.find(head);
		EXPECT_EQ(!!longer, at != std::string::npos) << err;
		if (longer && at != std::string::npos)
		{
			// (the corners are the knots of the spline of the file)
			EXPECT_NE(std::string::npos,
			    err.find(NLMISC::toString("its remanence of %u corners and %u slices has a trail of %u points (the corners times the slices plus one), and a "
			                              "remanence is drawn with 16-bit indices, which address 65536 points: give it fewer slices or corners\n",
			        corners, slices, corners * (slices + 1))))
			    << err;
		}
		freeScene(lm);
	}
}

TEST_F(CUTMaxShapeCorpus, RepresentativeFiles)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	for (size_t f = 0; f < sizeof(s_CorpusFiles) / sizeof(s_CorpusFiles[0]); ++f)
	{
		const SCorpusFile &cf = s_CorpusFiles[f];
		SCOPED_TRACE(std::string(cf.Path) + " (" + cf.Why + ")");
		PMAXLOAD::SLoadedMax lm;
		ASSERT_TRUE(load(m_Graphics + cf.Path, lm));
		MAXSHAPE::SSceneShapes shapes;
		MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), shapes);
		EXPECT_FALSE(shapes.Shapes.empty());
		bool haveClass = false;
		for (size_t i = 0; i < shapes.Shapes.size(); ++i)
		{
			haveClass |= shapes.Shapes[i].Class == cf.Class;
			std::vector<std::string> problems = checkShape(shapes.Shapes[i]);
			for (size_t p = 0; p < problems.size(); ++p)
				ADD_FAILURE() << problems[p];
		}
		EXPECT_TRUE(haveClass) << "no shape of class " << MAXSHAPE::shapeClassName(cf.Class);
		freeScene(lm);
	}
}

TEST_F(CUTMaxShapeCorpus, RepresentativeFilesAreWhatTheExporterWrites)
{
	CScratchDir scratch("max_shape_build_corpus");
	for (size_t f = 0; f < sizeof(s_CorpusFiles) / sizeof(s_CorpusFiles[0]); ++f)
	{
		SCOPED_TRACE(s_CorpusFiles[f].Path);
		expectSameAsExporter(m_Graphics + s_CorpusFiles[f].Path, m_Graphics, scratch, NLMISC::toString("out%u", (uint)f));
	}
}

TEST_F(CUTMaxShapeCorpus, MultiSubSlotsAndNames)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(m_Graphics + CORPUS_MULTI_SUB, lm));
	MAXSHAPE::SSceneShapes shapes;
	MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), shapes);
	uint subMaterials = 0;
	for (size_t i = 0; i < shapes.Shapes.size(); ++i)
		for (size_t k = 0; k < shapes.Shapes[i].Materials.size(); ++k)
		{
			const MAXSHAPE::SBuiltMaterial &m = shapes.Shapes[i].Materials[k];
			if (!m.MultiMaterial)
				continue;
			++subMaterials;
			EXPECT_GE(m.SubMaterialSlot, 0);
			// The build names a NeL or Standard sub-material by its own name
			EXPECT_EQ(MATBUILD::materialName(m.SceneMaterial), m.Name);
		}
	EXPECT_GT(subMaterials, 1u);
	freeScene(lm);
}

TEST_F(CUTMaxShapeCorpus, SkinnedRigid)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(m_Graphics + CORPUS_SKINNED, lm));
	MAXSHAPE::SSceneShapes skinned, rigid;
	MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), skinned);
	MAXSHAPE::SSceneBuildOptions options;
	options.SkinnedRigid = true;
	MAXSHAPE::buildSceneShapes(lm, options, rigid);
	ASSERT_EQ(skinned.Shapes.size(), rigid.Shapes.size());
	uint skins = 0;
	for (size_t i = 0; i < skinned.Shapes.size(); ++i)
	{
		if (!skinned.Shapes[i].Skinned)
			continue;
		++skins;
		EXPECT_FALSE(rigid.Shapes[i].Skinned);
		EXPECT_NE(MAXSHAPE::ShapeMeshMRMSkinned, rigid.Shapes[i].Class);
		std::vector<std::string> problems = checkShape(rigid.Shapes[i]);
		for (size_t p = 0; p < problems.size(); ++p)
			ADD_FAILURE() << problems[p];
		// The same materials either way
		ASSERT_EQ(skinned.Shapes[i].Materials.size(), rigid.Shapes[i].Materials.size());
		for (size_t k = 0; k < skinned.Shapes[i].Materials.size(); ++k)
			EXPECT_EQ(skinned.Shapes[i].Materials[k].SceneMaterial, rigid.Shapes[i].Materials[k].SceneMaterial);
	}
	EXPECT_GT(skins, 0u);
	freeScene(lm);
}

TEST_F(CUTMaxShapeCorpus, WaterfallAnimation)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(m_Graphics + CORPUS_WATERFALL, lm));
	MAXSHAPE::SSceneShapes shapes;
	MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), shapes);
	uint animated = 0;
	for (size_t i = 0; i < shapes.Shapes.size(); ++i)
	{
		if (!shapes.Shapes[i].HasDefaultAnimation)
			continue;
		NL3D::CAnimation anim;
		MAXSHAPE::buildNodeAnimation(*shapes.Shapes[i].Node, anim);
		std::set<std::string> names;
		anim.getTrackNames(names);
		// Texture matrix tracks of an animated material: "<material>.UTrans<i>" and the like
		for (std::set<std::string>::const_iterator it = names.begin(); it != names.end(); ++it)
			if (it->find("Trans") != std::string::npos || it->find("Scale") != std::string::npos || it->find("Rot") != std::string::npos)
				if (it->find('.') != std::string::npos)
					++animated;
	}
	EXPECT_GT(animated, 0u);
	freeScene(lm);
}

// The color map of a water shape comes with the matrix that takes the plane of the water, in the space of its node, to
// the coordinates of the map (the reference exporter plugin's buildWaterShape), from three of its vertices and the
// coordinates of their corners in the map channel 1, through the placement and the crop of the map. Of the three waters of
// the oasis of a ligo brick, two are mapped flat, with map vertices numbered otherwise than their vertices: each vertex
// lands on its coordinates (the reference export of 2019-2021 has a matrix of the map vertices of the numbers of the three
// vertices, the lookup of the plugin of then). The third is not mapped flat: it has the matrix of that export, to float
// noise.
TEST_F(CUTMaxShapeCorpus, TheColorMapOfAWaterTakesEachCornerToItsCoordinates)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(m_Graphics + "landscape/ligo/desert/max/zonematerial-converted-154_dz.max", lm));
	MAXSHAPE::SSceneShapes shapes;
	MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), shapes);
	SCENELIB::SNodeTMCache cache;
	cache.SceneRoot = nullptr;
	const char *const waters[3] = { "fy_oasis_w", "fy_oasis_w1", "fy_oasis_w2" };
	for (uint w = 0; w < 3; ++w)
	{
		SCOPED_TRACE(waters[w]);
		const MAXSHAPE::SBuiltShape *built = nullptr;
		for (size_t i = 0; i < shapes.Shapes.size(); ++i)
			if (NLMISC::toLowerAscii(shapes.Shapes[i].NodeName) == waters[w])
				built = &shapes.Shapes[i];
		ASSERT_TRUE(built != nullptr) << "no shape";
		NL3D::CWaterShape *water = dynamic_cast<NL3D::CWaterShape *>((NL3D::IShape *)built->Shape);
		ASSERT_TRUE(water != nullptr);
		ASSERT_TRUE(water->getColorMap() != nullptr);
		NLMISC::CVector2f mat[3];
		water->getColorMapMat(mat[0], mat[1], mat[2]);

		// the corners of the mesh in the space of the node, and their coordinates through the placement and the crop of
		// the map of the slot 7
		MESHEVAL::SEvalMesh mesh;
		ASSERT_TRUE(MESHEVAL::evalNodeMesh(*built->Node, mesh, nullptr));
		ASSERT_TRUE(mesh.mapSupport(1));
		const MESHEVAL::SMapChannel &map = mesh.Maps.find(1)->second;
		MAXMATH::Point3M opos;
		MAXMATH::QuatM orot;
		MAXMATH::ScaleValueM oscale;
		MAXSCENE::readObjectOffset(dynamic_cast<CNodeImpl *>(built->Node), opos, orot, oscale);
		const MAXMATH::Matrix3M nodeTM = MAXSCENE::getNodeTM(built->Node, cache);
		const MAXMATH::Matrix3M objectToLocal = MAXMATH::composePRS(opos, orot, oscale) * nodeTM * MAXMATH::inverseM3(nodeTM);
		NLMTL::CMaterialParams params;
		ASSERT_TRUE(MATBUILD::nelMaterialParamsAtFileTime(SCENELIB::materialOf(*built->Node), params));
		const NLMTL::CTextureSlot &slot = params.Slots[6];
		const NLMTL::CUVMatrix pm = NLMTL::placementMatrix(slot);
		// (the coordinates of the corners of each vertex: a vertex on a seam of the mapping has several)
		std::vector<std::vector<NLMISC::CVector2f>> ofVertex(mesh.Verts.size());
		uint numbered = 0;
		for (size_t f = 0; f < mesh.Faces.size(); ++f)
		{
			for (uint c = 0; c < 3; ++c)
			{
				const MAXMATH::Point3M &t = map.Verts[map.Faces[f].T[c]];
				const float pu = t.x * pm.m[0][0] + t.y * pm.m[1][0] + t.z * pm.m[2][0] + pm.m[3][0];
				const float pv = t.x * pm.m[0][1] + t.y * pm.m[1][1] + t.z * pm.m[2][1] + pm.m[3][1];
				const float u = slot.CropApply ? pu * slot.CropW + slot.CropU : pu;
				const float v = slot.CropApply ? (1.f - pv) * slot.CropH + slot.CropV : 1.f - pv;
				ofVertex[mesh.Faces[f].V[c]].push_back(NLMISC::CVector2f(u, v));
				numbered += map.Faces[f].T[c] != mesh.Faces[f].V[c] ? 1 : 0;
			}
		}
		float worst = 0.f;
		uint checked = 0, seams = 0;
		for (size_t i = 0; i < mesh.Verts.size(); ++i)
		{
			if (ofVertex[i].empty())
				continue;
			bool one = true;
			for (size_t k = 1; k < ofVertex[i].size(); ++k)
				one = one && fabsf(ofVertex[i][k].x - ofVertex[i][0].x) < 1e-6f && fabsf(ofVertex[i][k].y - ofVertex[i][0].y) < 1e-6f;
			if (!one)
			{
				++seams;
				continue;
			}
			const MAXMATH::Point3M p = MAXMATH::transformPoint(mesh.Verts[i], objectToLocal);
			const float mu = mat[0].x * p.x + mat[1].x * p.y + mat[2].x;
			const float mv = mat[0].y * p.x + mat[1].y * p.y + mat[2].y;
			worst = std::max(worst, std::max(fabsf(mu - ofVertex[i][0].x), fabsf(mv - ofVertex[i][0].y)));
			++checked;
		}
		std::cout << "  " << waters[w] << ": " << checked << " vertices of one coordinate within " << worst << ", " << seams << " on a seam" << std::endl;
		if (w < 2)
		{
			EXPECT_GT(checked, 3u);
			EXPECT_LT(worst, 1e-4f) << "a vertex of the mesh is not at its texture coordinates through the matrix of the color map";
			EXPECT_GT(numbered, 0u) << "the map vertices are numbered as the vertices";
			continue;
		}
		// (the matrix of the reference export, as its compare prints it)
		const float reference[3][2] = { { 0.00378848f, 1.4582e-05f }, { -0.000127294f, -0.00388166f }, { 0.486868f, 0.394253f } };
		for (uint r = 0; r < 3; ++r)
		{
			// (six digits of the larger of the two)
			const float tolerance = 1e-5f * std::max(fabsf(reference[r][0]), fabsf(reference[r][1]));
			EXPECT_NEAR(reference[r][0], mat[r].x, tolerance) << r;
			EXPECT_NEAR(reference[r][1], mat[r].y, tolerance) << r;
		}
	}
	freeScene(lm);
}

// The matrix of the color map of a water is C * inverse(A) in the arithmetic of the export plugin (the inverse of A by its
// cofactors, each entry of the product the sum of its products in double, rounded once, and the crop of each coordinate one
// expression): the third water of the oasis of a ligo brick, which is not mapped flat, has the matrix of the reference
// shape to the bit, where NeL's own float arithmetic puts five of its six values 2 to 587 float steps off (its small term
// 1.45820e-5 at 1.45815e-5)
TEST_F(CUTMaxShapeCorpus, TheColorMapMatrixOfAWaterIsMadeAsThePluginMakesIt)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(m_Graphics + "landscape/ligo/desert/max/zonematerial-converted-154_dz.max", lm));
	MAXSHAPE::SSceneShapes shapes;
	MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), shapes);
	NL3D::CWaterShape *water = nullptr;
	for (size_t i = 0; i < shapes.Shapes.size(); ++i)
		if (NLMISC::toLowerAscii(shapes.Shapes[i].NodeName) == "fy_oasis_w2")
			water = dynamic_cast<NL3D::CWaterShape *>((NL3D::IShape *)shapes.Shapes[i].Shape);
	ASSERT_TRUE(water != nullptr) << "no water shape";
	ASSERT_TRUE(water->getColorMap() != nullptr);
	NLMISC::CVector2f mat[3];
	water->getColorMapMat(mat[0], mat[1], mat[2]);
	// (the reference shape's six floats, as their bits)
	const uint32 reference[6] = { 0x3b784814u, 0x3774a549u, 0xb9057a19u, 0xbb7e6388u, 0x3ef946b6u, 0x3ec9db81u };
	for (uint r = 0; r < 3; ++r)
	{
		uint32 u, v;
		memcpy(&u, &mat[r].x, 4);
		memcpy(&v, &mat[r].y, 4);
		EXPECT_EQ(reference[r * 2], u) << "row " << r;
		EXPECT_EQ(reference[r * 2 + 1], v) << "row " << r;
	}
	freeScene(lm);
}

// The normals a mesh interface gives the corners that weld to it from the faces of the scene are computed as the export
// plugin's 32-bit build computes them: the matrices of the weld, the polygons of the interface, the distances and the
// area-weighted sum of the normals of the faces in its arithmetic, the candidate faces in the order its quad grid selects
// them. Two welded corners of fyros leg armour have the normals of the reference shape to the bit, which NeL's own float
// arithmetic and the faces in the order of the scene put a few float steps off.
TEST_F(CUTMaxShapeCorpus, TheNormalsOfCornersWeldedFromTheSceneAreThoseOfThePlugin)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(m_Graphics + "stuff/fyros/agents/actors/male/fy_hom_armor01.max", lm));
	MAXSHAPE::SSceneShapes shapes;
	MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), shapes);
	NL3D::CMeshMRMSkinned *mesh = nullptr;
	for (size_t i = 0; i < shapes.Shapes.size(); ++i)
		if (NLMISC::toLowerAscii(shapes.Shapes[i].NodeName) == "fy_hom_armor01_pantabottes")
			mesh = dynamic_cast<NL3D::CMeshMRMSkinned *>((NL3D::IShape *)shapes.Shapes[i].Shape);
	ASSERT_TRUE(mesh != nullptr) << "no skinned MRM shape";
	NL3D::CVertexBuffer vb;
	mesh->getMeshGeom().getVertexBuffer(vb);
	ASSERT_TRUE((vb.getVertexFormat() & NL3D::CVertexBuffer::NormalFlag) && (vb.getVertexFormat() & NL3D::CVertexBuffer::TexCoord0Flag));
	// position, texture coordinates and the reference's normal of each corner, as their bits
	const uint32 corners[2][8] = {
		{ 0x3d818103u, 0xbda30146u, 0x3f86b90du, 0x3f24b000u, 0x3d840000u, 0x3e65e1ccu, 0xbf319563u, 0x3f2f355eu },
		{ 0xbdce819du, 0x3d87810fu, 0x3f892112u, 0x3f4ca800u, 0x3d85c000u, 0xbf05730bu, 0x3e9a4935u, 0x3f4c6399u },
	};
	NL3D::CVertexBufferRead vba;
	vb.lock(vba);
	for (uint c = 0; c < 2; ++c)
	{
		SCOPED_TRACE(c);
		uint found = 0, same = 0;
		for (uint32 i = 0; i < vb.getNumVertices(); ++i)
		{
			uint32 p[3], uv[2], n[3];
			memcpy(p, vba.getVertexCoordPointer(i), 12);
			memcpy(uv, vba.getTexCoordPointer(i, 0), 8);
			if (memcmp(p, corners[c], 12) != 0 || memcmp(uv, corners[c] + 3, 8) != 0)
				continue;
			++found;
			memcpy(n, vba.getNormalCoordPointer(i), 12);
			if (memcmp(n, corners[c] + 5, 12) == 0)
				++same;
		}
		EXPECT_GT(found, 0u) << "no vertex at the corner";
		EXPECT_GT(same, 0u) << "no vertex at the corner has the normal of the reference";
	}
	freeScene(lm);
}

// The switches of the material of a water that the plugin reads by name: whether the water takes the environment map
// of the scene above it and under it (bWaterUseSceneEnvMapAbove, bWaterUseSceneEnvMapUnder) and its splash
// (bEnableWaterSplash), as the reference shapes have them: the water of the tryker island takes the map of the scene
// above it, the water of the matis greenhouse has no splash
TEST_F(CUTMaxShapeCorpus, TheSceneEnvironmentMapsAndTheSplashOfAWaterAreThoseOfItsMaterial)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	struct SCase
	{
		const char *File;
		const char *Node;
		bool Above, Under, Splash;
	};
	const SCase cases[] = {
		{ "landscape/water/meshes/lacustre/tryker_island/watertryker_island.max", "water_tryker_island", true, false, true },
		{ "stuff/matis/decors/constructions/ma_serre.max", "ma_serre_eau", false, false, false },
	};
	for (const SCase &c : cases)
	{
		SCOPED_TRACE(c.Node);
		PMAXLOAD::SLoadedMax lm;
		ASSERT_TRUE(load(m_Graphics + c.File, lm));
		MAXSHAPE::SSceneShapes shapes;
		MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), shapes);
		NL3D::CWaterShape *water = nullptr;
		for (size_t i = 0; i < shapes.Shapes.size(); ++i)
			if (NLMISC::toLowerAscii(shapes.Shapes[i].NodeName) == c.Node)
				water = dynamic_cast<NL3D::CWaterShape *>((NL3D::IShape *)shapes.Shapes[i].Shape);
		ASSERT_TRUE(water != nullptr) << "no water shape";
		EXPECT_EQ(c.Above, water->getUseSceneWaterEnvMap(0));
		EXPECT_EQ(c.Under, water->getUseSceneWaterEnvMap(1));
		EXPECT_EQ(c.Splash, water->isSplashEnabled());
		freeScene(lm);
	}
}

namespace {

/// Gives a build the parameters of the NeL Materials as the file has them, with the switch and the kind of map of the
/// texture slot 7 given for those whose slot 7 holds a map
class CColorMapSlotHeld : public MATBUILD::IMaterialParamsSource
{
public:
	bool Enabled = false;
	NLMTL::TTexMapKind Kind = NLMTL::TexMapBitmap;
	const NLMTL::CMaterialParams *materialParams(CSceneClass *mtl) const override
	{
		std::map<CSceneClass *, NLMTL::CMaterialParams>::iterator it = m_Held.find(mtl);
		if (it == m_Held.end())
		{
			NLMTL::CMaterialParams params;
			std::vector<std::string> said;
			if (!MATBUILD::extractNelMaterial(mtl, params, said))
				return nullptr;
			if (params.Slots[6].Kind != NLMTL::TexMapNone)
			{
				params.Slots[6].Enabled = Enabled;
				params.Slots[6].Kind = Kind;
			}
			it = m_Held.insert(std::make_pair(mtl, params)).first;
		}
		return &it->second;
	}

private:
	mutable std::map<CSceneClass *, NLMTL::CMaterialParams> m_Held;
};

} // namespace

// The color map of a water comes from the map its texture slot 7 holds, whether the switch of the slot is on or off, as the
// reference exporter plugin builds it; the switch only makes it check that the map is a bitmap (a NeL multi bitmap is
// one): a map of another kind in a slot switched on gives no shape, and in a slot switched off no color map. The three
// waters of the oasis of a ligo brick: with the slot switched off, in their materials in the scene as loaded or in the
// parameters a caller holds, they have the color map and the matrix they have with it on; with a map that is not a bitmap
// they have no shape (switched on, with a SKIP line) or no color map (switched off)
TEST_F(CUTMaxShapeCorpus, TheColorMapOfAWaterIsBuiltWithTheSwitchOfItsSlotOff)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	const char *const waters[3] = { "fy_oasis_w", "fy_oasis_w1", "fy_oasis_w2" };
	// pass 0: as in the file, 1: switched off in the scene, 2: switched off in held parameters, 3 and 4: held, a map that is
	// not a bitmap switched on, then off
	std::map<std::string, std::string> files[5];
	std::map<std::string, std::vector<float>> matrices[5];
	for (uint pass = 0; pass < 5; ++pass)
	{
		SCOPED_TRACE(pass);
		PMAXLOAD::SLoadedMax lm;
		ASSERT_TRUE(load(m_Graphics + "landscape/ligo/desert/max/zonematerial-converted-154_dz.max", lm));
		CColorMapSlotHeld held;
		held.Enabled = pass == 3;
		held.Kind = pass >= 3 ? NLMTL::TexMapUnsupported : NLMTL::TexMapBitmap;
		MAXSHAPE::SSceneBuildOptions options;
		if (pass >= 2)
			options.MaterialParams = &held;
		if (pass == 1)
		{
			uint switched = 0;
			for (CStorageContainer::TStorageObjectConstIt it = lm.Scene->container()->chunks().begin(); it != lm.Scene->container()->chunks().end(); ++it)
			{
				CNodeImpl *node = dynamic_cast<CNodeImpl *>(it->second);
				if (!node || std::find(waters, waters + 3, NLMISC::toLowerAscii(SCENELIB::nodeName(*node))) == waters + 3)
					continue;
				CNelMaterial *material = dynamic_cast<CNelMaterial *>(SCENELIB::materialOf(*node));
				ASSERT_TRUE(material != nullptr);
				CParamBlock2 *textures = material->positionalBlock((uint)NLMTL::BlockTextures);
				ASSERT_TRUE(textures != nullptr);
				ASSERT_TRUE(textures->setBool(MATBUILD::nelParamIdFor(material, NLMTL::enableSlotParam(6)), false));
				NLMTL::CMaterialParams params;
				ASSERT_TRUE(MATBUILD::nelMaterialParamsAtFileTime(material, params));
				EXPECT_FALSE(params.Slots[6].Enabled);
				EXPECT_EQ(NLMTL::TexMapBitmap, params.Slots[6].Kind);
				++switched;
			}
			ASSERT_EQ(3u, switched);
		}
		MAXSHAPE::SSceneShapes shapes;
		testing::internal::CaptureStderr();
		MAXSHAPE::buildSceneShapes(lm, options, shapes);
		const std::string err = testing::internal::GetCapturedStderr();
		for (size_t i = 0; i < shapes.Shapes.size(); ++i)
		{
			const std::string name = NLMISC::toLowerAscii(shapes.Shapes[i].NodeName);
			if (std::find(waters, waters + 3, name) == waters + 3)
				continue;
			NL3D::CWaterShape *water = dynamic_cast<NL3D::CWaterShape *>((NL3D::IShape *)shapes.Shapes[i].Shape);
			ASSERT_TRUE(water != nullptr) << name;
			if (pass == 4)
			{
				EXPECT_TRUE(water->getColorMap() == nullptr) << name;
				files[pass][name] = "";
				continue;
			}
			NL3D::CTextureFile *map = dynamic_cast<NL3D::CTextureFile *>(water->getColorMap());
			ASSERT_TRUE(map != nullptr) << name << ": no color map";
			files[pass][name] = map->getFileName();
			NLMISC::CVector2f mat[3];
			water->getColorMapMat(mat[0], mat[1], mat[2]);
			matrices[pass][name] = { mat[0].x, mat[0].y, mat[1].x, mat[1].y, mat[2].x, mat[2].y };
		}
		if (pass == 3)
		{
			for (const char *water : waters)
				EXPECT_NE(std::string::npos, NLMISC::toLowerAscii(err).find(std::string("skip water '") + water + "'")) << err;
			EXPECT_NE(std::string::npos, err.find(": its color map (texture slot 7) is switched on and is not a bitmap, and the reference export writes no shape "
			                                      "then. Put a bitmap in the slot, or switch the slot off\n"))
			    << err;
		}
		freeScene(lm);
	}
	EXPECT_EQ(3u, files[0].size());
	for (uint pass = 1; pass < 3; ++pass)
	{
		EXPECT_EQ(files[0], files[pass]) << pass;
		EXPECT_EQ(matrices[0], matrices[pass]) << pass;
	}
	EXPECT_TRUE(files[3].empty());
	EXPECT_EQ(3u, files[4].size());
}

TEST_F(CUTMaxShapeCorpus, AllGeometryNodes)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(m_Graphics + CORPUS_MULTI_LOD, lm));
	MAXSHAPE::SSceneShapes exported, all;
	MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), exported);
	MAXSHAPE::SSceneBuildOptions options;
	options.AllGeometryNodes = true;
	MAXSHAPE::buildSceneShapes(lm, options, all);
	// The LOD slaves come as shapes of their own
	EXPECT_GT(all.Shapes.size(), exported.Shapes.size());
	uint notExported = 0;
	for (size_t i = 0; i < all.Shapes.size(); ++i)
		if (!all.Shapes[i].ExportedByShapeProcess)
			++notExported;
	EXPECT_EQ(all.Shapes.size() - exported.Shapes.size(), notExported);
	freeScene(lm);
}

namespace {

/// The node of a loaded scene that has a name (the first in the file), or none
INode *nodeOfName(PMAXLOAD::SLoadedMax &lm, const std::string &name)
{
	CSceneClassContainer *container = lm.Scene->container();
	for (CStorageContainer::TStorageObjectConstIt it = container->chunks().begin(); it != container->chunks().end(); ++it)
		if (CNodeImpl *node = dynamic_cast<CNodeImpl *>(it->second))
			if (SCENELIB::nodeName(*node) == name)
				return node;
	return nullptr;
}

/// The nodes of a loaded scene that have a name, in the order the file stores them
std::vector<INode *> nodesOfName(PMAXLOAD::SLoadedMax &lm, const std::string &name)
{
	std::vector<INode *> found;
	CSceneClassContainer *container = lm.Scene->container();
	for (CStorageContainer::TStorageObjectConstIt it = container->chunks().begin(); it != container->chunks().end(); ++it)
		if (CNodeImpl *node = dynamic_cast<CNodeImpl *>(it->second))
			if (SCENELIB::nodeName(*node) == name)
				found.push_back(node);
	return found;
}

/// The mesh build of a node as the exporters make it: its base, then the mesh of its evaluated object
bool buildNodeMesh(INode &node, SCENELIB::SNodeTMCache &tmCache, NL3D::CMesh::CMeshBuild &mesh)
{
	MATBUILD::SMaxMeshBaseBuild maxBase;
	NL3D::CMeshBase::CMeshBaseBuild base;
	MESHBUILD::buildBaseMeshInterface(base, maxBase, node, tmCache, MESHBUILD::getLocalMatrix(node, tmCache), true);
	MESHEVAL::SEvalMesh evaluated;
	std::vector<std::string> warnings;
	if (!MESHEVAL::evalNodeMesh(node, evaluated, &warnings))
		return false;
	MESHBUILD::buildMeshInterface(evaluated, mesh, base, maxBase, node, tmCache);
	return true;
}

/// Each corner of the faces whose one radial smoothing group (29 to 32) is \a group has as normal the direction from
/// \a from to its vertex, in the space of the mesh build (the node's own, where the object offset is a rotation and a
/// translation). Returns the number of corners.
uint expectNormalsAwayFrom(const NL3D::CMesh::CMeshBuild &mesh, uint group, const NLMISC::CVector &from)
{
	const uint32 bit = 1u << (group - 1);
	uint corners = 0;
	for (size_t f = 0; f < mesh.Faces.size(); ++f)
	{
		if ((mesh.Faces[f].SmoothGroup & 0xf0000000u) != bit)
			continue;
		for (uint c = 0; c < 3; ++c)
		{
			const NL3D::CMesh::CCorner &corner = mesh.Faces[f].Corner[c];
			NLMISC::CVector expected = mesh.Vertices[corner.Vertex] - from;
			expected.normalize();
			EXPECT_NEAR(expected.x, corner.Normal.x, 1e-4f) << "face " << f << ", corner " << c;
			EXPECT_NEAR(expected.y, corner.Normal.y, 1e-4f) << "face " << f << ", corner " << c;
			EXPECT_NEAR(expected.z, corner.Normal.z, 1e-4f) << "face " << f << ", corner " << c;
			++corners;
		}
	}
	return corners;
}

} // namespace

// A node names a pivot node for a smoothing group 29 to 32: the faces of the group take at each corner the direction from
// the pivot to the vertex as normal, as the reference exporter plugin builds radial normals (export_radial_normal.cpp)
TEST_F(CUTMaxShapeCorpus, TheNormalsOfARadialGroupPointAwayFromItsPivot)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(m_Graphics + "landscape/microveget/desert/fy_braisea.max", lm));
	INode *node = nodeOfName(lm, "Fy_BraiseA");
	INode *pivot = nodeOfName(lm, "Dummy01");
	ASSERT_TRUE(node && pivot);
	ASSERT_EQ("Dummy01", NODEPROPS::nodePropString(node, NLSCENEPROPS::RadialNormal29));
	SCENELIB::SNodeTMCache tmCache;
	NL3D::CMesh::CMeshBuild mesh;
	ASSERT_TRUE(buildNodeMesh(*node, tmCache, mesh));
	// the pivot in the space of the node
	NLMISC::CMatrix worldToNode;
	MAXSCENE::convertMatrix(worldToNode, SCENELIB::getNodeTM(node, tmCache));
	worldToNode.invert();
	const MAXMATH::Matrix3M pivotTM = SCENELIB::getNodeTM(pivot, tmCache);
	const NLMISC::CVector from = worldToNode * NLMISC::CVector(pivotTM.m[3][0], pivotTM.m[3][1], pivotTM.m[3][2]);
	const uint corners = expectNormalsAwayFrom(mesh, 30, from);
	EXPECT_EQ(mesh.Faces.size() * 3, corners) << "every face of the vegetable is in the radial group";
	EXPECT_GT(corners, 0u);
	freeScene(lm);
}

// A Boolean object under an Edit Mesh: the asset error gives the counts the Edit Mesh recorded of the object. Of the same
// node flagged not to export, which no export takes, it is a warning, and an asset error again as a collision mesh, which
// the collision export takes whatever that flag says
TEST_F(CUTMaxShapeCorpus, ABooleanObjectOfANodeNoExportTakesIsAWarning)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	PMAXLOAD::SLoadedMax lm;
	const std::string file = m_Graphics + "interfaces/r2_wk/road_flag.max";
	ASSERT_TRUE(load(file, lm));
	MATBUILD::setMessageSource(file);
	INode *node = nodeOfName(lm, "Box01");
	ASSERT_TRUE(node);
	const std::string what = ": node 'Box01' in " + file
	    + ": its object is a Boolean compound object (0x51db4f2f, 0x1c596b1a): the file stores its operands and its operation, not the mesh they "
	      "give, and the export does not make that mesh. Collapse the object to an Editable Mesh; the Edit Mesh modifier on it was made when the "
	      "object had 24 vertices and 44 faces, and its edits land on other vertices and faces when the object has other counts: check the mesh "
	      "before collapsing it\n";
	const char *levels[] = { "ASSET ERROR", "WARNING", "ASSET ERROR" };
	const char *keys[] = { "", "instance.dont_export", "collision.mesh" };
	for (uint i = 0; i < 3; ++i)
	{
		SCOPED_TRACE(keys[i]);
		if (*keys[i])
		{
			NODEPROPS::CMaxNodeProps props(node);
			std::string why;
			ASSERT_TRUE(props.set(NLSCENEPROPS::findNodeProp(keys[i]), NLSCENEPROPS::CPropValue::fromBool(true), why)) << why;
		}
		// (each as a tool that starts on the file says it)
		MATBUILD::setMessageSource(std::string());
		MATBUILD::setMessageSource(file);
		MESHEVAL::SEvalMesh mesh;
		testing::internal::CaptureStderr();
		const bool evaluated = MESHEVAL::evalNodeMesh(*node, mesh, nullptr);
		const std::string said = testing::internal::GetCapturedStderr();
		EXPECT_FALSE(evaluated);
		EXPECT_EQ(levels[i] + what, said);
	}
	MATBUILD::setMessageSource(std::string());
	freeScene(lm);
}

// A node whose stack holds more than one skin modifier switched on is an asset error said once per file, naming the node,
// the modifiers bottom up, the rule, what the export does and the remedy; a node with one skin modifier says nothing, and
// the mesh is evaluated either way
TEST_F(CUTMaxShapeCorpus, ANodeWithTwoSkinModifiersIsAnAssetError)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	PMAXLOAD::SLoadedMax lm;
	const std::string file = m_Graphics + "stuff/generique/agents/actors/female/ge_hof_armor03.max";
	ASSERT_TRUE(load(file, lm));
	MATBUILD::setMessageSource(file);
	const char *twice[] = { "GE_HOF_Armor03_bottes", "GE_HOF_Armor03_pantabottes" };
	for (uint n = 0; n < 2; ++n)
	{
		SCOPED_TRACE(twice[n]);
		INode *node = nodeOfName(lm, twice[n]);
		ASSERT_TRUE(node);
		MESHEVAL::SEvalMesh mesh;
		testing::internal::CaptureStderr();
		const bool evaluated = MESHEVAL::evalNodeMesh(*node, mesh, nullptr);
		const std::string said = testing::internal::GetCapturedStderr();
		// (the same node evaluated again, as the next pass of a tool does)
		testing::internal::CaptureStderr();
		MESHEVAL::SEvalMesh again;
		const bool evaluatedAgain = MESHEVAL::evalNodeMesh(*node, again, nullptr);
		const std::string saidAgain = testing::internal::GetCapturedStderr();
		ASSERT_TRUE(evaluated);
		ASSERT_TRUE(evaluatedAgain);
		const std::string head = NLMISC::toString("ASSET ERROR: node '%s' in %s: its modifier stack holds 2 skin modifiers (bottom up: ", twice[n], file.c_str());
		const size_t at = said.find(head);
		ASSERT_NE(std::string::npos, at) << said;
		const std::string line = said.substr(at, said.find('\n', at) - at);
		EXPECT_NE(std::string::npos, line.find("). A node carries one skin modifier: the export plugin turns off only the top one, so the one below "
		                                       "deforms the exported mesh by the pose of the scene")) << line;
		EXPECT_NE(std::string::npos, line.find("The export takes the mesh without any of them. Remove the lower skin modifier")) << line;
		EXPECT_EQ(std::string::npos, saidAgain.find("ASSET ERROR")) << saidAgain;
	}
	INode *one = nodeOfName(lm, "GE_HOF_Armor03_gilet");
	ASSERT_TRUE(one);
	MESHEVAL::SEvalMesh mesh;
	testing::internal::CaptureStderr();
	const bool evaluated = MESHEVAL::evalNodeMesh(*one, mesh, nullptr);
	const std::string said = testing::internal::GetCapturedStderr();
	MATBUILD::setMessageSource(std::string());
	ASSERT_TRUE(evaluated);
	EXPECT_EQ(std::string::npos, said.find("ASSET ERROR")) << said;
}

// The weights of a vertex blended between several Physique links are divided by their sum as the program's Physique
// interface gives them, then the highest four by theirs as the export does: at the shoulders of GE_HOM_armor04_gilet,
// a vertex stores 1, 0.45 and 0.25, whose weights lie on half steps of the packing of a skinned shape (67.5 and 37.5 of
// 255). Divided twice they are those the reference export packs as 149, 68 and 38; divided once they pack as 151, 67, 37
TEST_F(CUTMaxShapeCorpus, TheWeightsOfABlendedPhysiqueVertexAreDividedByTheirSumTwice)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(m_Graphics + "stuff/generique/agents/actors/male/ge_hom_armor04.max", lm));
	INode *node = nodeOfName(lm, "GE_HOM_armor04_gilet");
	ASSERT_TRUE(node);
	SCENELIB::SNodeTMCache tmCache;
	NL3D::CMesh::CMeshBuild mesh;
	ASSERT_TRUE(buildNodeMesh(*node, tmCache, mesh));
	std::vector<CSceneClass *> mods;
	std::vector<CStorageContainer *> modApps;
	SCENELIB::baseObjectOf(*node, &mods, &modApps);
	std::string err;
	ASSERT_TRUE(PHYSIQUESKIN::applyPhysiqueSkinning(mesh, *node, mods, modApps, lm.Scene->container(), &err)) << err;
	// the vertex of each shoulder
	const uint vertices[2] = { 25, 237 };
	const char *bones[2][3] = { { "Bip01 Spine2", "Bip01 L Clavicle", "Bip01 L UpperArm" }, { "Bip01 Spine2", "Bip01 R Clavicle", "Bip01 R UpperArm" } };
	const float expected[3] = { 0.588235319f, 0.264705896f, 0.14705883f };
	ASSERT_EQ(mesh.Vertices.size(), mesh.SkinWeights.size());
	for (uint s = 0; s < 2; ++s)
	{
		SCOPED_TRACE(vertices[s]);
		ASSERT_LT(vertices[s], (uint)mesh.SkinWeights.size());
		const NL3D::CMesh::CSkinWeight &weight = mesh.SkinWeights[vertices[s]];
		for (uint i = 0; i < 3; ++i)
		{
			ASSERT_LT(weight.MatrixId[i], (uint)mesh.BonesNames.size());
			EXPECT_EQ(bones[s][i], mesh.BonesNames[weight.MatrixId[i]]);
			EXPECT_EQ(expected[i], weight.Weights[i]) << i;
		}
		EXPECT_EQ(0.f, weight.Weights[3]);
	}
	freeScene(lm);
}

// A Physique link whose end slot holds no node deforms by the end of its parent link in the modifier's link tree: the
// kitikil's table starts [NULL, NULL, 'Bip01 Neck', ...], its link 1 hangs below link 0, a copy of link 25, which ends at
// the Pelvis ('Bip01 Spine' is the end of link 22, of which link 1 is a copy). Vertex 6 stores links 23, 1 and 0 at 0.1, 0.3 and 1: the
// reference export gives it Pelvis, Spine and Kitkil_colonne; with the root taken as the parent of the first node of
// the table, link 0 deformed by the Spine
TEST_F(CUTMaxShapeCorpus, APhysiqueLinkWithoutAnEndNodeDeformsByTheEndOfItsParentLink)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(m_Graphics + "stuff/goo/agents/monsters/kitin_volant/go_mo_kitikil.max", lm));
	INode *node = nodeOfName(lm, "GO_MO_Kitikil");
	ASSERT_TRUE(node);
	SCENELIB::SNodeTMCache tmCache;
	NL3D::CMesh::CMeshBuild mesh;
	ASSERT_TRUE(buildNodeMesh(*node, tmCache, mesh));
	std::vector<CSceneClass *> mods;
	std::vector<CStorageContainer *> modApps;
	SCENELIB::baseObjectOf(*node, &mods, &modApps);
	std::string err;
	ASSERT_TRUE(PHYSIQUESKIN::applyPhysiqueSkinning(mesh, *node, mods, modApps, lm.Scene->container(), &err)) << err;
	ASSERT_EQ(mesh.Vertices.size(), mesh.SkinWeights.size());
	ASSERT_LT(6u, (uint)mesh.SkinWeights.size());
	const NL3D::CMesh::CSkinWeight &weight = mesh.SkinWeights[6];
	const char *bones[3] = { "Bip01 Pelvis", "Bip01 Spine", "Kitkil_colonne" };
	const float expected[3] = { 0.714285731f, 0.214285731f, 0.0714285746f };
	for (uint i = 0; i < 3; ++i)
	{
		ASSERT_LT(weight.MatrixId[i], (uint)mesh.BonesNames.size());
		EXPECT_EQ(bones[i], mesh.BonesNames[weight.MatrixId[i]]) << i;
		EXPECT_EQ(expected[i], weight.Weights[i]) << i;
	}
	EXPECT_EQ(0.f, weight.Weights[3]);
	freeScene(lm);
}

namespace {

// A node of a skeleton of no file, named and linked at its making
class CSkeletonNode : public CNodeImpl
{
public:
	CSkeletonNode(const char *name, INode *parent)
	    : CNodeImpl(nullptr)
	    , m_Name(name)
	{
		setParent(parent);
	}
	~CSkeletonNode() override { setParent(nullptr); }
	const ucstring &userName() const override { return m_Name; }

private:
	ucstring m_Name;
};

// A Physique modifier of no file: its reference slots, its link tree and the vertex records of one node
class CLinkTreeModifier : public CSceneClassUnknown<CReferenceMaker>
{
public:
	CLinkTreeModifier()
	    : CSceneClassUnknown<CReferenceMaker>(nullptr, PHYSIQUESKIN::CLASSID_PHYSIQUE, PHYSIQUESKIN::SCLASS_OSMODIFIER, ucstring("Physique"),
	          "Physique", ucstring("physique.dlm"), ucstring("Physique"))
	    , m_Links(container(*container(*this, 0x2703), 0x2704))
	    , m_Vertices(container(*container(App, 0x2512), 0x2504))
	    , m_Count(0)
	{
	}

	// Adds a link below parent (-1: a top link) that ends at a node, or a copy of one of its siblings (NULL: the slot of a
	// copy is empty)
	void link(sint32 parent, INode *end, sint32 marks = 8)
	{
		std::vector<uint8> raw(28, 0);
		const sint16 second = end ? 1 : -1;
		const sint32 none = -1;
		memcpy(&raw[2], &second, 2);
		memcpy(&raw[4], &parent, 4);
		memcpy(&raw[8], &none, 4); // (the children and siblings follow from the parents; the decode does not read them)
		memcpy(&raw[12], &none, 4);
		memcpy(&raw[16], &none, 4);
		memcpy(&raw[24], &marks, 4);
		leaf(*container(*container(*m_Links, 0x3204), 0x3206), 0x2500, raw);
		m_Slots.resize(++m_Count, nullptr);
		m_Slots[m_Count - 1] = end;
	}
	// Adds a vertex on some links, each by the number a record holds, negative for a rigid link and positive for a
	// deformable one, and its weight
	void vertex(const std::vector<std::pair<sint32, float>> &links)
	{
		std::vector<uint8> raw(4 + 20 * links.size(), 0);
		const uint32 count = (uint32)links.size();
		memcpy(&raw[0], &count, 4);
		for (size_t i = 0; i < links.size(); ++i)
		{
			memcpy(&raw[4 + 20 * i], &links[i].first, 4);
			memcpy(&raw[20 + 20 * i], &links[i].second, 4);
		}
		leaf(*container(*m_Vertices, 0x2506), 0x0989, raw);
	}
	// Adds a vertex on one link
	void vertex(sint32 link) { vertex(std::vector<std::pair<sint32, float>>(1, std::make_pair(link, 1.f))); }

	uint nbReferences() const override { return m_Count; }
	CReferenceMaker *getReference(uint index) const override { return m_Slots[index]; }

	CStorageContainer App;

private:
	static CStorageContainer *container(CStorageContainer &in, uint16 id)
	{
		CStorageContainer *made = new CStorageContainer();
		in.chunksMut().push_back(CStorageContainer::TStorageObjectWithId(id, made));
		return made;
	}
	static void leaf(CStorageContainer &in, uint16 id, const std::vector<uint8> &value)
	{
		CStorageRaw *made = new CStorageRaw();
		made->Value = value;
		in.chunksMut().push_back(CStorageContainer::TStorageObjectWithId(id, made));
	}

	CStorageContainer *m_Links;
	CStorageContainer *m_Vertices;
	std::vector<INode *> m_Slots;
	uint m_Count;
};

// The name of a bone, "none" for none
std::string boneName(INode *bone)
{
	return bone ? ucstring(bone->userName()).toUtf8() : "none";
}

// The name of the one bone of a vertex, "none" for a vertex without a bone
std::string boneOf(const std::vector<PHYSIQUESKIN::SBoneWeight> &weights)
{
	if (weights.size() != 1)
		return weights.empty() ? "none" : "several";
	return boneName(weights[0].Bone);
}

} // namespace

// A Physique link deforms by the joint its parent link ends at in the modifier's link tree, not by the parent node of the
// node it ends at. The link into a joint of several children is stored once per child and one of these copies refers to
// the node: below a copy with an empty slot the joint is the node of its sibling. Here the thigh hangs below a copy of
// the spine link, and the head below the neck link, where the nodes hang below the pelvis and the spine
TEST(CUTMaxShapeBuild, APhysiqueLinkDeformsByTheJointItsParentLinkEndsAt)
{
	CSkeletonNode root("Bip01", nullptr), pelvis("Pelvis", &root), spine("Spine", &pelvis), neck("Neck", &spine);
	CSkeletonNode thigh("Thigh", &pelvis), calf("Calf", &thigh), head("Head", &spine);
	CLinkTreeModifier physique;
	physique.link(-1, &pelvis); // 0
	physique.link(0, &spine); // 1
	physique.link(1, &neck); // 2
	physique.link(2, &head); // 3
	physique.link(0, nullptr); // 4: a copy of 1
	physique.link(4, &thigh); // 5
	physique.link(5, &calf); // 6
	const struct
	{
		sint32 Link;
		const char *Bone;
	} expected[] = {
		{ 0, "Pelvis" }, // a top link: the joint it ends at
		{ -1, "Pelvis" },
		{ -2, "Spine" },
		{ -3, "Neck" }, // the node hangs below the spine
		{ 3, "Neck" },
		{ -4, "Pelvis" }, // a copy starts where its sibling starts
		{ -5, "Spine" }, // the node hangs below the pelvis
		{ 5, "Spine" },
		{ -6, "Thigh" },
		{ -7, "none" }, // no link of the tree
	};
	const uint count = sizeof(expected) / sizeof(expected[0]);
	for (uint i = 0; i < count; ++i)
		physique.vertex(expected[i].Link);
	std::vector<std::vector<PHYSIQUESKIN::SBoneWeight>> weights;
	std::string err;
	ASSERT_TRUE(PHYSIQUESKIN::decodePhysiqueWeights(&physique, &physique.App, weights, &err)) << err;
	ASSERT_EQ(count, (uint)weights.size());
	for (uint i = 0; i < count; ++i)
		EXPECT_EQ(expected[i].Bone, boneOf(weights[i])) << "link " << expected[i].Link;
}

// A joint none of whose copies refers to a node (the root of a second biped attached to the spine, here): a link that starts
// there has no bone, unless the copy it hangs below has the mark, bit 0 of the marks, and then deforms by the next joint up.
// The weight of a link without a bone counts in the sum the weights of its vertex are divided by
TEST(CUTMaxShapeBuild, APhysiqueLinkThatStartsAtAJointWithoutANodeHasNoBoneWithoutTheMark)
{
	CSkeletonNode root("Bip01", nullptr), pelvis("Pelvis", &root), spine("Spine", &pelvis);
	CSkeletonNode second("Bip02", &spine), footsteps("Footsteps", &second), secondPelvis("Pelvis2", &second);
	CLinkTreeModifier physique;
	physique.link(-1, &pelvis); // 0
	physique.link(0, &spine); // 1
	physique.link(1, nullptr, 8); // 2
	physique.link(2, &footsteps); // 3
	physique.link(1, nullptr, 9); // 4
	physique.link(4, &secondPelvis); // 5
	physique.vertex(-3);
	physique.vertex(-5);
	physique.vertex(5);
	physique.vertex(-1);
	physique.vertex({ { -1, 1.f }, { -3, 1.f }, { -5, 2.f } });
	physique.vertex({ { -1, 1.f }, { -3, 0.f } }); // not weighted on it
	std::vector<std::vector<PHYSIQUESKIN::SBoneWeight>> weights;
	std::vector<PHYSIQUESKIN::SPhysiqueBonelessLink> boneless;
	std::string err;
	ASSERT_TRUE(PHYSIQUESKIN::decodePhysiqueWeights(&physique, &physique.App, weights, &err, nullptr, &boneless)) << err;
	ASSERT_EQ(6u, weights.size());
	const char *bones[4] = { "none", "Spine", "Spine", "Pelvis" };
	for (uint i = 0; i < 4; ++i)
		EXPECT_EQ(bones[i], boneOf(weights[i])) << i;
	const struct
	{
		const char *Bone;
		float Weight;
	} blended[3] = { { "Pelvis", 0.25f }, { "none", 0.25f }, { "Spine", 0.5f } };
	ASSERT_EQ(3u, weights[4].size());
	for (uint i = 0; i < 3; ++i)
	{
		EXPECT_EQ(blended[i].Bone, boneName(weights[4][i].Bone)) << i;
		EXPECT_EQ(blended[i].Weight, weights[4][i].Weight) << i;
	}
	EXPECT_EQ("Pelvis", boneOf(weights[5]));
	ASSERT_EQ(1u, boneless.size());
	EXPECT_EQ(3u, boneless[0].Link);
	EXPECT_EQ(&footsteps, boneless[0].End);
	EXPECT_EQ(2u, boneless[0].Vertices);
}

// The export leaves a Physique link without a bone out: a vertex is deformed by its other links, the highest four of them
// divided by their sum, with a warning that names the link. A vertex that has no other link has no bone: an asset error, and
// the root of the skeleton
TEST(CUTMaxShapeBuild, AVertexIsDeformedByItsPhysiqueLinksThatHaveABone)
{
	CSkeletonNode top("Scene Root", nullptr), root("Bip01", &top), pelvis("Pelvis", &root), spine("Spine", &pelvis);
	CSkeletonNode second("Bip02", &spine), footsteps("Footsteps", &second), node("skinned", &top);
	CLinkTreeModifier physique;
	physique.link(-1, &pelvis); // 0
	physique.link(0, &spine); // 1
	physique.link(1, nullptr); // 2
	physique.link(2, &footsteps); // 3
	physique.vertex({ { -1, 1.f }, { -3, 2.f }, { -2, 1.f } });
	physique.vertex(-1);
	physique.vertex(-3);
	physique.vertex({ { -3, 1.f }, { 3, 1.f } }); // one vertex on the link, which it names twice
	CSceneClassContainer scene(nullptr, nullptr, nullptr, nullptr);
	CSkeletonNode *nodes[] = { &top, &root, &pelvis, &spine, &second, &footsteps, &node };
	for (uint i = 0; i < sizeof(nodes) / sizeof(nodes[0]); ++i)
		scene.chunksMut().push_back(CStorageContainer::TStorageObjectWithId((uint16)i, nodes[i]));
	NL3D::CMesh::CMeshBuild mesh;
	mesh.Vertices.resize(4);
	std::string err;
	testing::internal::CaptureStderr();
	const bool skinned = PHYSIQUESKIN::applyPhysiqueSkinning(mesh, node, std::vector<CSceneClass *>(1, &physique),
	    std::vector<CStorageContainer *>(1, &physique.App), &scene, &err);
	const std::string said = testing::internal::GetCapturedStderr();
	scene.chunksMut().clear(); // (the nodes are not the scene's to delete)
	ASSERT_TRUE(skinned) << err;
	ASSERT_EQ(4u, mesh.SkinWeights.size());
	const struct
	{
		uint Vertex;
		const char *Bones[2];
		float Weights[2];
	} expected[] = {
		{ 0, { "Spine", "Pelvis" }, { 0.5f, 0.5f } }, // (of equal weights the last link is the first)
		{ 1, { "Pelvis", nullptr }, { 1.f, 0.f } },
		{ 2, { "Bip01", nullptr }, { 1.f, 0.f } },
		{ 3, { "Bip01", nullptr }, { 1.f, 0.f } },
	};
	for (uint i = 0; i < sizeof(expected) / sizeof(expected[0]); ++i)
	{
		SCOPED_TRACE(expected[i].Vertex);
		const NL3D::CMesh::CSkinWeight &weight = mesh.SkinWeights[expected[i].Vertex];
		for (uint j = 0; j < 2; ++j)
		{
			EXPECT_EQ(expected[i].Weights[j], weight.Weights[j]) << j;
			if (!expected[i].Bones[j])
				continue;
			ASSERT_LT(weight.MatrixId[j], (uint)mesh.BonesNames.size());
			EXPECT_EQ(expected[i].Bones[j], mesh.BonesNames[weight.MatrixId[j]]) << j;
		}
		EXPECT_EQ(0.f, weight.Weights[2]);
	}
	EXPECT_NE(std::string::npos,
	    said.find("WARNING: the Physique of 'skinned' weights 3 vertices on link 3, which ends at 'Footsteps' and starts at a joint the file "
	              "stores no node for: the link has no bone, and those vertices are deformed by their other links only"))
	    << said;
	EXPECT_NE(std::string::npos, said.find("ASSET ERROR: the Physique of 'skinned' has 2 vertices without a bone (the first is vertex 2)")) << said;
}

// The bones the export plugin gives three monsters whose link trees differ from their node trees (read from its exports
// with the MRM off, which keep the weights as floats): the thighs and the tail of the Capryni by the Spine, those of the
// Vampignon boss by the Pelvis, the pelvis of the second biped of the Kitin queen by 'Bip01 Spine2'. The link to the
// footsteps of that biped (link 23), one of the six links of vertex 440 and of the four of vertex 442, has no bone: the
// weights are those of the other links, and a warning says so
TEST_F(CUTMaxShapeCorpus, TheBonesOfAPhysiqueAreThoseOfItsLinkTree)
{
	struct SVertex
	{
		uint Vertex;
		uint32 Weights[4]; // the bits of the floats
		const char *Bones[4];
	};
	const struct
	{
		const char *File;
		const char *Node;
		SVertex Vertices[3];
		const char *Warning;
	} cases[] = {
		{ "stuff/tryker/agents/monsters/coureur/capryni/tr_mo_capriny.max", "TR_MO_Capryni",
		    { { 137, { 0x3f44ec4f, 0x3d9d89d9, 0x3d9d89d9, 0x3d9d89d9 }, { "Bip01 R Thigh", "Bip01 Spine", "Bip01 Spine", "Bip01 Spine" } },
		        { 21, { 0x3e800000, 0x3e800000, 0x3e800000, 0x3e800000 }, { "Bip01 Spine", "Bip01 Spine", "Bip01 Spine", "Bip01 Pelvis" } },
		        { 435, { 0x3f000000, 0x3f000000, 0, 0 }, { "Bip01 Spine", "Bip01 Spine", nullptr, nullptr } } },
		    nullptr },
		{ "stuff/tryker/agents/monsters/pachyderme/vampignon/tr_mo_vampignon_boss.max", "TR_MO_vampignon_Boss",
		    { { 235, { 0x3f000000, 0x3f000000, 0, 0 }, { "Bip01 Pelvis", "Bip01 R Thigh", nullptr, nullptr } },
		        { 745, { 0x3f000000, 0x3f000000, 0, 0 }, { "Bip01 L Thigh", "Bip01 Pelvis", nullptr, nullptr } },
		        { 18, { 0x3f06bca2, 0x3e86bca2, 0x3e579435, 0 }, { "Bip01 Pelvis", "Bip01 Spine", "Bip01 Spine1", nullptr } } },
		    nullptr },
		{ "stuff/tryker/agents/monsters/kitin/kitin_queen/tr_mo_kitin_queen.max", "TR_MO_Kitin_queen",
		    { { 353, { 0x3f09827e, 0x3ee70f91, 0x3c3d6e85, 0 }, { "Bip01 R Clavicle", "Bip01 Spine2", "Bip01 R UpperArm", nullptr } },
		        { 440, { 0x3f0510f2, 0x3ef2eceb, 0x3bbc4b6d, 0x33fcb465 }, { "Bip01 Spine2", "Bip02 Spine", "Bip02 Spine", "Bip02 Pelvis" } },
		        { 442, { 0x3f41a473, 0x3df971c3, 0x3df96aa4, 0 }, { "Bip01 Spine2", "Bip02 Spine", "Bip02 Spine", nullptr } } },
		    "WARNING: the Physique of 'TR_MO_Kitin_queen' weights 11 vertices on link 23, which ends at 'Bip02 Footsteps' and starts at "
		    "a joint the file stores no node for: the link has no bone, and those vertices are deformed by their other links only, as by "
		    "the export plugin. Assign them to another link in the Physique modifier\n" },
	};
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	for (uint c = 0; c < sizeof(cases) / sizeof(cases[0]); ++c)
	{
		SCOPED_TRACE(cases[c].Node);
		PMAXLOAD::SLoadedMax lm;
		ASSERT_TRUE(load(m_Graphics + cases[c].File, lm));
		INode *node = nodeOfName(lm, cases[c].Node);
		ASSERT_TRUE(node);
		SCENELIB::SNodeTMCache tmCache;
		NL3D::CMesh::CMeshBuild mesh;
		ASSERT_TRUE(buildNodeMesh(*node, tmCache, mesh));
		std::vector<CSceneClass *> mods;
		std::vector<CStorageContainer *> modApps;
		SCENELIB::baseObjectOf(*node, &mods, &modApps);
		std::string err;
		testing::internal::CaptureStderr();
		const bool skinned = PHYSIQUESKIN::applyPhysiqueSkinning(mesh, *node, mods, modApps, lm.Scene->container(), &err);
		const std::string said = testing::internal::GetCapturedStderr();
		ASSERT_TRUE(skinned) << err;
		if (cases[c].Warning)
			EXPECT_NE(std::string::npos, said.find(cases[c].Warning)) << said;
		else
			EXPECT_EQ(std::string::npos, said.find("WARNING: the Physique")) << said;
		EXPECT_EQ(std::string::npos, said.find("ASSET ERROR")) << said;
		for (uint v = 0; v < 3; ++v)
		{
			const SVertex &expected = cases[c].Vertices[v];
			SCOPED_TRACE(expected.Vertex);
			ASSERT_LT(expected.Vertex, (uint)mesh.SkinWeights.size());
			const NL3D::CMesh::CSkinWeight &weight = mesh.SkinWeights[expected.Vertex];
			for (uint i = 0; i < 4; ++i)
			{
				uint32 bits;
				memcpy(&bits, &weight.Weights[i], 4);
				EXPECT_EQ(expected.Weights[i], bits) << i;
				if (!expected.Bones[i])
					continue;
				ASSERT_LT(weight.MatrixId[i], (uint)mesh.BonesNames.size());
				EXPECT_EQ(expected.Bones[i], mesh.BonesNames[weight.MatrixId[i]]) << i;
			}
		}
		freeScene(lm);
	}
}

// A Physique vertex blended between links that all weigh 0 is an asset error: the export plugin divides the weights by
// their sum, 0, and writes not-a-number weights (the reference export of TR_HOM_underwear_hand_FP holds them on vertex
// 836); the export binds it to the root of the skeleton and says so
TEST_F(CUTMaxShapeCorpus, APhysiqueVertexWhoseLinksAllWeighZeroIsAnAssetError)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(m_Graphics + "stuff/tryker/agents/actors/male/tr_hom_underwear_hand_fp.max", lm));
	INode *node = nodeOfName(lm, "TR_HOM_underwear_hand_FP");
	ASSERT_TRUE(node);
	SCENELIB::SNodeTMCache tmCache;
	NL3D::CMesh::CMeshBuild mesh;
	ASSERT_TRUE(buildNodeMesh(*node, tmCache, mesh));
	std::vector<CSceneClass *> mods;
	std::vector<CStorageContainer *> modApps;
	SCENELIB::baseObjectOf(*node, &mods, &modApps);
	std::string err;
	testing::internal::CaptureStderr();
	const bool skinned = PHYSIQUESKIN::applyPhysiqueSkinning(mesh, *node, mods, modApps, lm.Scene->container(), &err);
	const std::string said = testing::internal::GetCapturedStderr();
	ASSERT_TRUE(skinned) << err;
	EXPECT_NE(std::string::npos,
	    said.find("ASSET ERROR: the Physique of 'TR_HOM_underwear_hand_FP' has 1 vertices blended between links that all weigh 0 "
	              "(the first is vertex 836)"))
	    << said;
	ASSERT_LT(836u, (uint)mesh.SkinWeights.size());
	EXPECT_EQ("Bip01", mesh.BonesNames[mesh.SkinWeights[836].MatrixId[0]]);
	EXPECT_EQ(1.f, mesh.SkinWeights[836].Weights[0]);
	freeScene(lm);
}

// Every map vertex goes through the UV transform of its material, the identity too, as the plugin computes it: face 302
// of PR_Ruine_fyros_A01_fyros_a maps its corners to (0, 0, NaN), (0, 0, NaN) and (0, NaN, NaN), which the product with
// the identity makes (NaN, NaN) at all three corners (the reference export holds them so); the coordinates left as stored
// gave (0, 1), (0, 1) and (0, NaN)
TEST_F(CUTMaxShapeCorpus, AMapVertexThatIsNotANumberSpreadsThroughTheIdentityUVTransform)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(m_Graphics + "landscape/ligo/primes_racines/max/zonematerial-solprimer-ruine_fyros_a.max", lm));
	INode *node = nodeOfName(lm, "PR_Ruine_fyros_A01_fyros_a");
	ASSERT_TRUE(node);
	SCENELIB::SNodeTMCache tmCache;
	NL3D::CMesh::CMeshBuild mesh;
	ASSERT_TRUE(buildNodeMesh(*node, tmCache, mesh));
	uint nanU = 0, nanV = 0;
	for (uint f = 0; f < mesh.Faces.size(); ++f)
	{
		for (uint c = 0; c < 3; ++c)
		{
			const float u = mesh.Faces[f].Corner[c].Uvws[0].U, v = mesh.Faces[f].Corner[c].Uvws[0].V;
			nanU += u != u;
			nanV += v != v;
		}
	}
	EXPECT_EQ(3u, nanU);
	EXPECT_EQ(3u, nanV);
	ASSERT_LT(302u, (uint)mesh.Faces.size());
	for (uint c = 0; c < 3; ++c)
	{
		const float u = mesh.Faces[302].Corner[c].Uvws[0].U, v = mesh.Faces[302].Corner[c].Uvws[0].V;
		EXPECT_TRUE(u != u && v != v) << c << ": " << u << " " << v;
	}
	freeScene(lm);
}

// A Box whose "generate mapping coordinates" is off has no map channel: the coarse mesh PR_S1_rotaflore_A_X, a Box (its
// parameter 6 at 0) of which an Edit Mesh keeps one triangle, has the UVs (0, 0) at its three corners in the reference
// export; the map the primitive makes when the parameter is on gave (1, 0), (0, 0) and (0, 1)
TEST_F(CUTMaxShapeCorpus, APrimitiveWithoutGeneratedMappingHasNoMapChannel)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(m_Graphics + "stuff/primes_racines/decors/vegetations/pr_s1_rotaflore_a.max", lm));
	INode *node = nodeOfName(lm, "PR_S1_rotaflore_A_X");
	ASSERT_TRUE(node);
	MESHEVAL::SEvalMesh eval;
	ASSERT_TRUE(MESHEVAL::evalNodeMesh(*node, eval, nullptr));
	EXPECT_FALSE(eval.mapSupport(1));
	SCENELIB::SNodeTMCache tmCache;
	NL3D::CMesh::CMeshBuild mesh;
	ASSERT_TRUE(buildNodeMesh(*node, tmCache, mesh));
	ASSERT_EQ(1u, (uint)mesh.Faces.size());
	for (uint c = 0; c < 3; ++c)
	{
		EXPECT_EQ(0.f, mesh.Faces[0].Corner[c].Uvws[0].U) << c;
		EXPECT_EQ(0.f, mesh.Faces[0].Corner[c].Uvws[0].V) << c;
	}
	freeScene(lm);
}

// An Unwrap UVW of the older layout (its data stored on the modifier) that the stacks of several nodes hold gives its data
// to none of them: FungusA01, the first of the five nodes of fungusa.max that hold one, keeps its incoming map, as in the
// reference export (its first vertex at 0.517035067, 0.48463434; the modifier's data put it at 65/127, 62/127), and so does
// SplashCouroneA01, the first of four, whose top ring keeps V 0.0005 (the data has 0.0222 there)
TEST_F(CUTMaxShapeCorpus, AnInstancedUnwrapUvwGivesItsDataToNoNode)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	{
		PMAXLOAD::SLoadedMax lm;
		ASSERT_TRUE(load(m_Graphics + "sfx/meshtoparticle/fungusa.max", lm));
		INode *node = nodeOfName(lm, "FungusA01");
		ASSERT_TRUE(node);
		SCENELIB::SNodeTMCache tmCache;
		NL3D::CMesh::CMeshBuild mesh;
		ASSERT_TRUE(buildNodeMesh(*node, tmCache, mesh));
		const NLMISC::CVector at(0.00286268722f, -0.00122530758f, 0.117823333f);
		uint corners = 0;
		for (size_t f = 0; f < mesh.Faces.size(); ++f)
		{
			for (uint c = 0; c < 3; ++c)
			{
				const NL3D::CMesh::CCorner &corner = mesh.Faces[f].Corner[c];
				if ((mesh.Vertices[corner.Vertex] - at).norm() > 1e-6f)
					continue;
				++corners;
				EXPECT_EQ(0.517035067f, corner.Uvws[0].U) << "face " << f;
				EXPECT_EQ(0.48463434f, corner.Uvws[0].V) << "face " << f;
			}
		}
		EXPECT_GT(corners, 0u);
		freeScene(lm);
	}
	{
		PMAXLOAD::SLoadedMax lm;
		ASSERT_TRUE(load(m_Graphics + "sfx/meshtoparticle/splahcourone.max", lm));
		INode *node = nodeOfName(lm, "SplashCouroneA01");
		ASSERT_TRUE(node);
		SCENELIB::SNodeTMCache tmCache;
		NL3D::CMesh::CMeshBuild mesh;
		ASSERT_TRUE(buildNodeMesh(*node, tmCache, mesh));
		uint top = 0;
		for (size_t f = 0; f < mesh.Faces.size(); ++f)
		{
			for (uint c = 0; c < 3; ++c)
			{
				const NL3D::CMesh::CCorner &corner = mesh.Faces[f].Corner[c];
				if (mesh.Vertices[corner.Vertex].z < 0.87f)
					continue;
				++top;
				EXPECT_NEAR(0.000499486923f, corner.Uvws[0].V, 1e-6f) << "face " << f;
			}
		}
		EXPECT_GT(top, 0u);
		freeScene(lm);
	}
}

// An XForm moves the vertices of the selection it sees, and a selection the mesh does not store selects nothing: the
// Editable Mesh of FY_S2_savantree_D is at face level and stores no face selection, so its XForm (0.44 down along z)
// moves no vertex, and the mesh spans z 3.4995 to 11.2369 as the reference export's bounding box has it (moved, 3.0604
// to 10.7978)
TEST_F(CUTMaxShapeCorpus, AnXFormMovesTheVerticesOfTheSelectionItSees)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(m_Graphics + "stuff/fyros/decors/vegetations/fy_s2_savantree_d.max", lm));
	INode *node = nodeOfName(lm, "FY_S2_savantree_D");
	ASSERT_TRUE(node);
	SCENELIB::SNodeTMCache tmCache;
	NL3D::CMesh::CMeshBuild mesh;
	testing::internal::CaptureStderr();
	ASSERT_TRUE(buildNodeMesh(*node, tmCache, mesh));
	const std::string said = testing::internal::GetCapturedStderr();
	EXPECT_EQ(std::string::npos, said.find("XForm")) << said;
	ASSERT_EQ(314u, (uint)mesh.Vertices.size());
	float minZ = mesh.Vertices[0].z, maxZ = mesh.Vertices[0].z;
	for (size_t i = 1; i < mesh.Vertices.size(); ++i)
	{
		minZ = std::min(minZ, mesh.Vertices[i].z);
		maxZ = std::max(maxZ, mesh.Vertices[i].z);
	}
	EXPECT_NEAR(3.49950409f, minZ, 1e-5f);
	EXPECT_NEAR(11.2369118f, maxZ, 1e-5f);
	freeScene(lm);
}

// A shape file that several nodes of a file write is an asset authoring fault the export says: the file of the worm
// effects has two nodes named pr_fx_lombriqueA and two named pr_fx_lombriqueB (the later ones with an FFD modifier); the
// reference export holds the shapes of the first ones (its export process does not write over a newer file), this export
// wrote both and kept the later ones. A file whose nodes have names of their own has none
TEST_F(CUTMaxShapeCorpus, AShapeFileThatSeveralNodesWriteIsAnAssetFault)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	{
		PMAXLOAD::SLoadedMax lm;
		ASSERT_TRUE(load(m_Graphics + "sfx/meshtoparticle/pr_fx_lombrique.max", lm));
		MAXSHAPE::SSceneNodes nodes;
		MAXSHAPE::collectSceneNodes(lm.Scene->container(), nodes);
		std::vector<MAXSHAPE::SShapeFileWriters> several;
		MAXSHAPE::shapeFilesOfSeveralNodes(nodes, several);
		ASSERT_EQ(2u, (uint)several.size());
		EXPECT_EQ("pr_fx_lombriquea.shape", several[0].File);
		EXPECT_EQ("pr_fx_lombriqueb.shape", several[1].File);
		for (size_t i = 0; i < several.size(); ++i)
		{
			EXPECT_FALSE(several[i].Coarse);
			ASSERT_EQ(2u, (uint)several[i].Nodes.size());
			EXPECT_EQ(several[i].Nodes[0], several[i].Nodes[1]);
		}
		freeScene(lm);
	}
	{
		PMAXLOAD::SLoadedMax lm;
		ASSERT_TRUE(load(m_Graphics + "sfx/meshtoparticle/nrgcircle.max", lm));
		MAXSHAPE::SSceneNodes nodes;
		MAXSHAPE::collectSceneNodes(lm.Scene->container(), nodes);
		std::vector<MAXSHAPE::SShapeFileWriters> several;
		MAXSHAPE::shapeFilesOfSeveralNodes(nodes, several);
		EXPECT_TRUE(several.empty());
		freeScene(lm);
	}
}

// The sides of a Cylinder with generated mapping run u from 0 to 1 around it, the seam towards +Y: the 18-sided cylinder
// NrgCircle01 (its caps taken off by an Edit Mesh, its map turned half round by its material) has in the reference export
// U = 0.25 - k/18 at its ring vertex k, wrapped into 0..1, and 0.25 - 4/18 + 1 at vertex 4 on the side between the
// vertices 4 and 5, the side across the seam; before, u ran on from 0.75 to 1.75 with the seam at vertex 0
TEST_F(CUTMaxShapeCorpus, TheSidesOfACylinderHaveTheSeamOfItsMapTowardsY)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(m_Graphics + "sfx/meshtoparticle/nrgcircle.max", lm));
	INode *node = nodeOfName(lm, "NrgCircle01");
	ASSERT_TRUE(node);
	SCENELIB::SNodeTMCache tmCache;
	NL3D::CMesh::CMeshBuild mesh;
	ASSERT_TRUE(buildNodeMesh(*node, tmCache, mesh));
	ASSERT_EQ(36u, (uint)mesh.Faces.size());
	uint seamCorners = 0;
	for (uint f = 0; f < mesh.Faces.size(); ++f)
	{
		uint k[3];
		bool hasFive = false;
		for (uint c = 0; c < 3; ++c)
		{
			const NLMISC::CVector &p = mesh.Vertices[mesh.Faces[f].Corner[c].Vertex];
			double degrees = atan2((double)p.y, (double)p.x) * 180.0 / NLMISC::Pi;
			if (degrees < 0.0)
				degrees += 360.0;
			k[c] = (uint)floor(degrees / 20.0 + 0.5) % 18;
			hasFive |= k[c] == 5;
		}
		for (uint c = 0; c < 3; ++c)
		{
			double expected = 0.25 - k[c] / 18.0;
			if (expected < 0.0)
				expected += 1.0;
			if (k[c] == 4 && hasFive)
			{
				expected += 1.0;
				++seamCorners;
			}
			EXPECT_NEAR(expected, mesh.Faces[f].Corner[c].Uvws[0].U, 1e-5) << "face " << f << ", corner " << c << ", ring vertex " << k[c];
		}
	}
	EXPECT_EQ(3u, seamCorners);
	freeScene(lm);
}

// The maps of a Standard material are those its Texmaps object holds, the sub-texmaps the reference exporter gets from the
// material: in these files the maps element of a slot holds no texmap where the Texmaps object holds one. In the reference
// export the materials 2 and 6 of the rifle have the Diffuse maps g_amphore.png and g_centretronc.png, and the material 5
// of the ship, whose Opacity map only its Texmaps object holds, is alpha tested
TEST_F(CUTMaxShapeCorpus, TheMapsOfAStandardMaterialAreThoseItsTexmapsObjectHolds)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	struct SCase
	{
		const char *Path;
		uint Material;
		const char *Texture;
		bool AlphaTest;
	};
	const SCase cases[] = {
		{ "stuff/generique/agents/accessories/ge_wea_fusil.max", 2, "g_amphore.png", false },
		{ "stuff/generique/agents/accessories/ge_wea_fusil.max", 6, "g_centretronc.png", false },
		{ "stuff/caravan/agents/actors/ship/ca_ship.max", 5, "ca_ship_suspension.png", true },
	};
	for (size_t c = 0; c < sizeof(cases) / sizeof(cases[0]); ++c)
	{
		SCOPED_TRACE(std::string(cases[c].Path) + NLMISC::toString(" material %u", cases[c].Material));
		PMAXLOAD::SLoadedMax lm;
		ASSERT_TRUE(load(m_Graphics + cases[c].Path, lm));
		MAXSHAPE::SSceneShapes shapes;
		testing::internal::CaptureStderr();
		MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), shapes);
		testing::internal::GetCapturedStderr();
		ASSERT_EQ(1u, (uint)shapes.Shapes.size());
		const NL3D::CMeshBase *mesh = dynamic_cast<const NL3D::CMeshBase *>((NL3D::IShape *)shapes.Shapes[0].Shape);
		ASSERT_TRUE(mesh);
		ASSERT_LT(cases[c].Material, mesh->getNbMaterial());
		const NL3D::CMaterial &material = mesh->getMaterial(cases[c].Material);
		const NL3D::CTextureFile *texture = dynamic_cast<const NL3D::CTextureFile *>(material.getTexture(0));
		ASSERT_TRUE(texture);
		EXPECT_EQ(cases[c].Texture, NLMISC::toLowerAscii(texture->getFileName()));
		EXPECT_EQ(cases[c].AlphaTest, material.getAlphaTest());
		freeScene(lm);
	}
}

// The Reflect/Refract texmap in texture slot 2 of the snowman's specular NeL Material (the one of the graphics folder that
// a node exports, its source From File) is the cube of its six bitmaps, as in the reference export: the names of its tab,
// in the order up, down, left, right, front, back, on the faces +z, -z, -x, +x, -y, +y, each a file texture of the file
// name, the cube clamped and filtered without mipmaps. Before, the slot had no texture, with a warning
TEST_F(CUTMaxShapeCorpus, AReflectRefractTexmapIsTheCubeOfItsSixBitmaps)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	const std::string file = m_Graphics + "stuff/generique/agents/accessories/ge_mission_snowman.max";
	MATBUILD::setMessageSource(file);
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(file, lm));
	MAXSHAPE::SSceneShapes shapes;
	testing::internal::CaptureStderr();
	MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), shapes);
	const std::string said = testing::internal::GetCapturedStderr();
	EXPECT_EQ(std::string::npos, said.find("Material #25")) << said;
	const NL3D::CMeshBase *mesh = nullptr;
	for (size_t s = 0; s < shapes.Shapes.size(); ++s)
		if (NLMISC::toLowerAscii(shapes.Shapes[s].NodeName) == "ge_mission_snowman01")
			mesh = dynamic_cast<const NL3D::CMeshBase *>((NL3D::IShape *)shapes.Shapes[s].Shape);
	ASSERT_TRUE(mesh);
	ASSERT_LT(0u, mesh->getNbMaterial());
	const NL3D::CMaterial &material = mesh->getMaterial(0);
	EXPECT_EQ(NL3D::CMaterial::Specular, material.getShader());
	NL3D::CTextureCube *cube = dynamic_cast<NL3D::CTextureCube *>(material.getTexture(1));
	ASSERT_TRUE(cube) << "texture slot 2 has no cube texture";
	EXPECT_EQ(NL3D::ITexture::Clamp, cube->getWrapS());
	EXPECT_EQ(NL3D::ITexture::Clamp, cube->getWrapT());
	EXPECT_EQ(NL3D::ITexture::Linear, cube->getMagFilter());
	EXPECT_EQ(NL3D::ITexture::LinearMipMapOff, cube->getMinFilter());
	const char *faces[6] = { "spec_box_right.png", "spec_box_left.png", "spec_box_back.png", "spec_box_front.png", "spec_box_top.png", "spec_box_bottom.png" };
	for (uint f = 0; f < 6; ++f)
	{
		const NL3D::CTextureFile *face = dynamic_cast<const NL3D::CTextureFile *>(cube->getTexture((NL3D::CTextureCube::TFace)f));
		ASSERT_TRUE(face) << "face " << f;
		EXPECT_EQ(faces[f], face->getFileName()) << "face " << f;
	}
	freeScene(lm);
	MATBUILD::setMessageSource(std::string());
}

// The Reflect/Refract texmap of the test scene's nel_reflect (texture slot 2, made with its default source, Automatic, and
// six null bitmap names) is the cube texture the reference exporter plugin builds of six empty names: six file textures
// without a file name, the cube clamped and filtered without mipmaps. (Of null names that plugin makes no shape.) The build
// says that the cube the modelling program renders from the scene is not exported, and that the cube has no file names.
// Before, the slot had no texture
TEST(CUTMaxShapeBuild, AReflectRefractOnAutomaticIsTheCubeOfItsBitmapNamesAndAWarning)
{
	MAXSHAPE::setDatabaseRoot("");
	MATBUILD::setMessageSource(PIPELINE_MAX_TEST_SCENE);
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(PIPELINE_MAX_TEST_SCENE, lm));
	INode *node = nodeOfName(lm, "nel_reflect_node");
	ASSERT_TRUE(node);
	MAXSHAPE::SSceneBuildOptions options;
	options.OnlyNodes.push_back(node);
	MAXSHAPE::SSceneShapes shapes;
	testing::internal::CaptureStderr();
	MAXSHAPE::buildSceneShapes(lm, options, shapes);
	const std::string said = testing::internal::GetCapturedStderr();
	ASSERT_EQ(1u, (uint)shapes.Shapes.size());
	const NL3D::CMeshBase *mesh = dynamic_cast<const NL3D::CMeshBase *>((NL3D::IShape *)shapes.Shapes[0].Shape);
	ASSERT_TRUE(mesh);
	ASSERT_EQ(1u, mesh->getNbMaterial());
	NL3D::CTextureCube *cube = dynamic_cast<NL3D::CTextureCube *>(mesh->getMaterial(0).getTexture(1));
	ASSERT_TRUE(cube) << "texture slot 2 has no cube texture";
	EXPECT_EQ(NL3D::ITexture::Clamp, cube->getWrapS());
	EXPECT_EQ(NL3D::ITexture::LinearMipMapOff, cube->getMinFilter());
	for (uint f = 0; f < 6; ++f)
	{
		const NL3D::CTextureFile *face = dynamic_cast<const NL3D::CTextureFile *>(cube->getTexture((NL3D::CTextureCube::TFace)f));
		ASSERT_TRUE(face) << "face " << f;
		EXPECT_EQ("", face->getFileName()) << "face " << f;
	}
	const std::string where = std::string("WARNING: material 'nel_reflect' in ") + PIPELINE_MAX_TEST_SCENE + ": ";
	EXPECT_NE(std::string::npos, said.find(where + "the Reflect/Refract of a texture slot takes its cube from the scene (source Automatic), which is not exported")) << said;
	EXPECT_NE(std::string::npos, said.find(where + "cube texture without file names")) << said;
	EXPECT_EQ(std::string::npos, said.find("not supported")) << said;
	freeScene(lm);
	MATBUILD::setMessageSource(std::string());
}

// A radial group whose pivot name no node has stays radial around the origin of the object, as the reference exports of
// these palm trees have it (the plugin leaves that pivot unset); the build says so once per file, in a warning that names
// the file, however many passes of a tool build the node
TEST_F(CUTMaxShapeCorpus, ARadialGroupThatNamesNoNodePointsAwayFromTheOriginOfTheObject)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	PMAXLOAD::SLoadedMax lm;
	const std::string file = m_Graphics + "stuff/fyros/decors/constructions/fy_cn_appart_joueur/fy_appart_joueur.max";
	ASSERT_TRUE(load(file, lm));
	INode *node = nodeOfName(lm, "FY_TR_palmtree_A_04");
	ASSERT_TRUE(node);
	ASSERT_EQ("30", NODEPROPS::nodePropString(node, NLSCENEPROPS::RadialNormal29));
	ASSERT_FALSE(nodeOfName(lm, "30"));
	SCENELIB::SNodeTMCache tmCache;
	NL3D::CMesh::CMeshBuild mesh;
	MATBUILD::setMessageSource(file);
	testing::internal::CaptureStderr();
	const bool built = buildNodeMesh(*node, tmCache, mesh);
	const std::string said = testing::internal::GetCapturedStderr();
	// (the same node built again, as the next pass of a tool builds it)
	testing::internal::CaptureStderr();
	NL3D::CMesh::CMeshBuild again;
	const bool builtAgain = buildNodeMesh(*node, tmCache, again);
	const std::string saidAgain = testing::internal::GetCapturedStderr();
	MATBUILD::setMessageSource(std::string());
	ASSERT_TRUE(built);
	ASSERT_TRUE(builtAgain);
	const std::string expected = NLMISC::toString("WARNING: node 'FY_TR_palmtree_A_04' in %s: its radial normals of smoothing group 30 (%s) name the pivot "
	                                              "'30', and no node of the scene has that name: the normals of that group point away from the origin of the "
	                                              "object. Name an existing node as the pivot, or take the faces out of that smoothing group\n",
	    file.c_str(), NLSCENEPROPS::nodePropDesc(NLSCENEPROPS::RadialNormal29).Key);
	EXPECT_NE(std::string::npos, said.find(expected)) << "expected: " << expected << "\nsaid: " << said;
	EXPECT_EQ(std::string::npos, saidAgain.find("name the pivot '30'")) << saidAgain;
	// the origin of the object in the space of the node: the position of its object offset
	MAXMATH::Point3M position;
	MAXMATH::QuatM rotation;
	MAXMATH::ScaleValueM scale;
	SCENELIB::readObjectOffset(node, position, rotation, scale);
	EXPECT_GT(expectNormalsAwayFrom(mesh, 30, NLMISC::CVector(position.x, position.y, position.z)), 0u);
	freeScene(lm);
}

// Two trees of a ligo brick name the pivots of their radial normals by names two helpers have each: the build takes the
// nearest of the helpers of the name (by the translation of the transforms, world to world) and says so, as a warning that
// names the file, the node, the smoothing group, the name, the count, the helper taken with its distance, and the remedy;
// the shapes of both trees are built. The nearest helper of a name is the first the file stores for the first tree and a
// later one for the second, so that the test tells the nearest from the first. A tree of the same file whose pivot has a
// name of its own says nothing of it
TEST_F(CUTMaxShapeCorpus, ARadialPivotNameSeveralNodesHaveTakesTheNearestOfThem)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	const std::string file = m_Graphics + "landscape/ligo/jungle/max/zonematerial-jungle-18_village_b.max";
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(file, lm));
	INode *named = nodeOfName(lm, "ZO_bar_arbre_zo_bar_village_b");
	ASSERT_TRUE(named);
	SCENELIB::SNodeTMCache tmCache;
	uint nearestIsFirst = 0, nearestIsLater = 0;
	const char *const treeNames[] = { "ZO_imm_arbre_zo_imm_1_village_b", "ZO_imm_arbre_zo_imm_2_village_b" };
	for (size_t t = 0; t < sizeof(treeNames) / sizeof(treeNames[0]); ++t)
	{
		const std::string treeName = treeNames[t];
		SCOPED_TRACE(treeName);
		INode *tree = nodeOfName(lm, treeName);
		ASSERT_TRUE(tree);
		NL3D::CMesh::CMeshBuild mesh;
		MATBUILD::setMessageSource(file);
		testing::internal::CaptureStderr();
		const bool built = buildNodeMesh(*tree, tmCache, mesh);
		const std::string said = testing::internal::GetCapturedStderr();
		MATBUILD::setMessageSource(std::string());
		ASSERT_TRUE(built);
		// the pivot of each group is the nearest of the helpers of its name: the normals of the faces of that group alone point
		// away from it (in the space of the mesh build)
		NLMISC::CMatrix worldToNode;
		const MAXMATH::Matrix3M treeTM = SCENELIB::getNodeTM(tree, tmCache);
		MAXSCENE::convertMatrix(worldToNode, treeTM);
		worldToNode.invert();
		uint groups = 0, corners = 0;
		for (uint k = 0; k < 4; ++k)
		{
			const NLSCENEPROPS::TNodeProp row = (NLSCENEPROPS::TNodeProp)(NLSCENEPROPS::RadialNormal28 + k);
			const std::string pivotName = NODEPROPS::nodePropString(tree, row);
			if (pivotName.empty())
				continue;
			std::vector<INode *> helpers = nodesOfName(lm, pivotName);
			ASSERT_GT(helpers.size(), 1u) << "the tree names '" << pivotName << "' by a name two helpers have";
			size_t nearest = 0;
			double nearestSquared = 0.0;
			std::vector<double> squared;
			for (size_t i = 0; i < helpers.size(); ++i)
			{
				const MAXMATH::Matrix3M tm = SCENELIB::getNodeTM(helpers[i], tmCache);
				double sum = 0.0;
				for (uint c = 0; c < 3; ++c)
					sum += ((double)tm.m[3][c] - (double)treeTM.m[3][c]) * ((double)tm.m[3][c] - (double)treeTM.m[3][c]);
				squared.push_back(sum);
				if (i == 0 || sum < nearestSquared)
				{
					nearest = i;
					nearestSquared = sum;
				}
			}
			for (size_t i = 0; i < squared.size(); ++i)
				if (i != nearest)
					EXPECT_NE(nearestSquared, squared[i]) << "the helpers are at the same distance: the test tells nothing of the nearest";
			if (nearest == 0)
				++nearestIsFirst;
			else
				++nearestIsLater;
			const MAXMATH::Matrix3M pivotTM = SCENELIB::getNodeTM(helpers[nearest], tmCache);
			const NLMISC::CVector from = worldToNode * NLMISC::CVector(pivotTM.m[3][0], pivotTM.m[3][1], pivotTM.m[3][2]);
			corners += expectNormalsAwayFrom(mesh, 29 + k, from);
			++groups;
			const std::string expected = NLMISC::toString("WARNING: node '%s' in %s: its radial normals of smoothing group %u (%s) "
			                                              "name the pivot '%s', and %u nodes of the scene have that name: the nearest of them is taken, '%s' %s, at "
			                                              "a distance of %.3f units from the node. Give each of those nodes a name of its own",
			    treeName.c_str(), file.c_str(), 29 + k, NLSCENEPROPS::nodePropDesc(row).Key, pivotName.c_str(), (uint)helpers.size(), pivotName.c_str(),
			    NODEPROPS::CMaxNodeProps(helpers[nearest]).whereInScene().c_str(), sqrt(nearestSquared));
			EXPECT_NE(std::string::npos, said.find(expected)) << "expected: " << expected << "\nsaid: " << said;
		}
		EXPECT_GT(groups, 0u);
		EXPECT_GT(corners, 0u);
	}
	// the trees are made so that the nearest of the helpers of a name is the first of them for one tree and a later one for
	// the other: a build that takes the first of the helpers does not pass
	EXPECT_GT(nearestIsFirst, 0u);
	EXPECT_GT(nearestIsLater, 0u);
	// the shapes of the trees are built, the one whose pivot has a name of its own as before
	MAXSHAPE::SSceneShapes shapes;
	MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), shapes);
	std::set<std::string> builtNames;
	for (size_t i = 0; i < shapes.Shapes.size(); ++i)
		builtNames.insert(shapes.Shapes[i].NodeName);
	EXPECT_EQ(1u, builtNames.count("ZO_imm_arbre_zo_imm_1_village_b"));
	EXPECT_EQ(1u, builtNames.count("ZO_imm_arbre_zo_imm_2_village_b"));
	EXPECT_EQ(1u, builtNames.count("ZO_bar_arbre_zo_bar_village_b"));
	testing::internal::CaptureStderr();
	NL3D::CMesh::CMeshBuild namedMesh;
	ASSERT_TRUE(buildNodeMesh(*named, tmCache, namedMesh));
	EXPECT_EQ(std::string::npos, testing::internal::GetCapturedStderr().find("nodes of the scene have that name"));
	freeScene(lm);
}

// The faces of a vertex smooth together when their smoothing groups are linked by shared bits, through another face:
// a face of groups 1 and 2 after a face of group 1 and one of group 2 brings all three into one normal, whatever the
// order of the faces
TEST(CUTMaxShapeBuild, FacesWhoseSmoothingGroupsAreLinkedThroughAnotherShareTheNormalOfTheVertex)
{
	// three faces around the corner at the origin, at right angles: their normals are +Z, +X and +Y
	MESHEVAL::SEvalMesh mesh;
	mesh.Verts.push_back(MAXMATH::Point3M { 0.f, 0.f, 0.f });
	mesh.Verts.push_back(MAXMATH::Point3M { 1.f, 0.f, 0.f });
	mesh.Verts.push_back(MAXMATH::Point3M { 0.f, 1.f, 0.f });
	mesh.Verts.push_back(MAXMATH::Point3M { 0.f, 0.f, 1.f });
	const uint32 corners[3][3] = { { 0, 1, 2 }, { 0, 2, 3 }, { 0, 3, 1 } };
	const uint32 orders[2][3] = { { 1, 2, 3 }, { 3, 1, 2 } };
	for (uint o = 0; o < 2; ++o)
	{
		SCOPED_TRACE(o);
		mesh.Faces.clear();
		for (uint f = 0; f < 3; ++f)
		{
			MESHEVAL::SEvalFace face;
			for (uint c = 0; c < 3; ++c)
				face.V[c] = corners[f][c];
			face.SmGroup = orders[o][f];
			face.Flags = 0;
			mesh.Faces.push_back(face);
		}
		std::vector<float> normals;
		MESHBUILD::localCornerNormals(mesh, normals);
		ASSERT_EQ(27u, normals.size());
		const float third = 1.f / sqrtf(3.f);
		for (uint f = 0; f < 3; ++f)
		{
			// the corner at the origin: the three faces (equal angles of 90 degrees), normalized
			const float *n = &normals[f * 9];
			EXPECT_NEAR(third, n[0], 1e-6f) << "face " << f;
			EXPECT_NEAR(third, n[1], 1e-6f) << "face " << f;
			EXPECT_NEAR(third, n[2], 1e-6f) << "face " << f;
		}
	}
}

// The normal of a face is rounded as the modelling program rounds it: the two triangles of a flat quad of a mission
// post have normals one ulp apart in the reference export, so each of the two corners they share is two vertices of the
// shape, where a normal computed with more precision gives both triangles the same normal and the shape two vertices
// fewer
TEST(CUTMaxShapeBuild, TheFaceNormalIsRoundedAsTheModellingProgramRoundsIt)
{
	MESHEVAL::SEvalMesh mesh;
	mesh.Verts.push_back(MAXMATH::Point3M { -0.150000006f, -0.149999991f, -0.157179281f });
	mesh.Verts.push_back(MAXMATH::Point3M { 0.150000006f, -0.149999991f, -0.157179281f });
	mesh.Verts.push_back(MAXMATH::Point3M { 0.0986842141f, -0.0986842066f, 0.592820704f });
	mesh.Verts.push_back(MAXMATH::Point3M { -0.0986842141f, -0.0986842066f, 0.592820704f });
	const uint32 corners[2][3] = { { 0, 1, 2 }, { 2, 3, 0 } };
	for (uint f = 0; f < 2; ++f)
	{
		MESHEVAL::SEvalFace face;
		for (uint c = 0; c < 3; ++c)
			face.V[c] = corners[f][c];
		face.SmGroup = 0;
		face.Flags = 0;
		mesh.Faces.push_back(face);
	}
	std::vector<float> normals;
	MESHBUILD::localCornerNormals(mesh, normals);
	ASSERT_EQ(18u, normals.size());
	// the normals of the two faces in the reference export, exactly
	const float expected[2][3] = { { 0.f, -0.997667551f, 0.0682614595f }, { 0.f, -0.997667491f, 0.068261452f } };
	for (uint f = 0; f < 2; ++f)
	{
		for (uint c = 0; c < 3; ++c)
		{
			const float *n = &normals[(f * 3 + c) * 3];
			EXPECT_EQ(expected[f][0], n[0]) << "face " << f << " corner " << c;
			EXPECT_EQ(expected[f][1], n[1]) << "face " << f << " corner " << c;
			EXPECT_EQ(expected[f][2], n[2]) << "face " << f << " corner " << c;
		}
	}
}

// The angle that weighs a face in the normal of a vertex is rounded as the modelling program rounds it: at the tip of a
// spear of the corpus, four faces with corners of about 4 degrees meet, and their normals nearly cancel (their weighted
// sum is a 28th of its weights). An angle in more precision turns the normal there by 2e-4 from the reference export's
TEST(CUTMaxShapeBuild, TheCornerAngleIsRoundedAsTheModellingProgramRoundsIt)
{
	MESHEVAL::SEvalMesh mesh;
	mesh.Verts.push_back(MAXMATH::Point3M { 0.f, 0.f, 1.74998999f });
	mesh.Verts.push_back(MAXMATH::Point3M { -0.0184751004f, 0.0467857122f, 1.53903997f });
	mesh.Verts.push_back(MAXMATH::Point3M { -0.0304751005f, 0.0374414921f, 1.53225994f });
	mesh.Verts.push_back(MAXMATH::Point3M { -0.0424751006f, 0.0467857122f, 1.53903997f });
	mesh.Verts.push_back(MAXMATH::Point3M { -0.0304751005f, 0.0561298132f, 1.54583001f });
	const uint32 corners[4][3] = { { 1, 4, 0 }, { 2, 1, 0 }, { 3, 2, 0 }, { 4, 3, 0 } };
	for (uint f = 0; f < 4; ++f)
	{
		MESHEVAL::SEvalFace face;
		for (uint c = 0; c < 3; ++c)
			face.V[c] = corners[f][c];
		face.SmGroup = 0x80000000u;
		face.Flags = 0;
		mesh.Faces.push_back(face);
	}
	std::vector<float> normals;
	MESHBUILD::localCornerNormals(mesh, normals);
	ASSERT_EQ(36u, normals.size());
	// the normal of the tip in the reference export, exactly
	const float expected[3] = { 0.139224172f, -0.215102956f, 0.966616452f };
	for (uint f = 0; f < 4; ++f)
	{
		const float *n = &normals[(f * 3 + 2) * 3];
		EXPECT_EQ(expected[0], n[0]) << "face " << f;
		EXPECT_EQ(expected[1], n[1]) << "face " << f;
		EXPECT_EQ(expected[2], n[2]) << "face " << f;
	}
}

// Of the nodes that have the name of a pivot, the nearest is the one taken; of several at the same distance, the first
TEST(CUTMaxShapeBuild, TheNearestOfTheNodesOfAPivotNameIsTheFirstAtTheLeastDistance)
{
	uint tied = 9;
	EXPECT_EQ(0u, MESHBUILD::nearestOfSquaredDistances(std::vector<double>(1, 5.0), tied));
	EXPECT_EQ(0u, tied);
	std::vector<double> squared;
	squared.push_back(25.0);
	squared.push_back(4.0);
	squared.push_back(9.0);
	EXPECT_EQ(1u, MESHBUILD::nearestOfSquaredDistances(squared, tied));
	EXPECT_EQ(0u, tied);
	// two at the least distance: the first of them, and the count of the others says so
	squared.push_back(4.0);
	EXPECT_EQ(1u, MESHBUILD::nearestOfSquaredDistances(squared, tied));
	EXPECT_EQ(1u, tied);
	// a nearer one after a tie: no tie
	squared.push_back(1.0);
	EXPECT_EQ(4u, MESHBUILD::nearestOfSquaredDistances(squared, tied));
	EXPECT_EQ(0u, tied);
	// the first two as near as each other, and the third too
	const double same[] = { 2.0, 2.0, 2.0, 7.0 };
	EXPECT_EQ(0u, MESHBUILD::nearestOfSquaredDistances(std::vector<double>(same, same + 4), tied));
	EXPECT_EQ(2u, tied);
}

// The render passes of a slot are those of the materials of its own node: the range of the base its node gave
TEST(CUTMaxShapeBuild, TheOpacityFlagsOfASlotAreThoseOfItsOwnMaterials)
{
	typedef NL3D::CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot TSlot;
	std::vector<NL3D::CMaterial> materials(4);
	for (size_t i = 0; i < materials.size(); ++i)
		materials[i].initUnlit();
	// two blended materials of the node with the LOD list, then an opaque one of a LOD node, then a blended one
	materials[0].setBlend(true);
	materials[1].setBlend(true);
	materials[3].setBlend(true);
	EXPECT_EQ((uint8)TSlot::IsTransparent, NLGLTF::lodSlotOpacityFlags(materials, 0, 2));
	EXPECT_EQ((uint8)TSlot::IsOpaque, NLGLTF::lodSlotOpacityFlags(materials, 2, 1));
	EXPECT_EQ((uint8)(TSlot::IsOpaque | TSlot::IsTransparent), NLGLTF::lodSlotOpacityFlags(materials, 2, 2));
	EXPECT_EQ((uint8)(TSlot::IsOpaque | TSlot::IsTransparent), NLGLTF::lodSlotOpacityFlags(materials, 0, 4));
	// a range past the end takes what there is, an empty one nothing
	EXPECT_EQ((uint8)TSlot::IsTransparent, NLGLTF::lodSlotOpacityFlags(materials, 3, 5));
	EXPECT_EQ((uint8)0, NLGLTF::lodSlotOpacityFlags(materials, 4, 1));
	EXPECT_EQ((uint8)0, NLGLTF::lodSlotOpacityFlags(materials, 1, 0));
}

// Each LOD node of a multi-LOD shape gives the shape its own materials, after those of the node with the LOD list,
// and the faces of its slot use them. The coarse LOD of this plant has a material of its own, an opaque one with a
// texture of its own, where those of the plant are blended: the shape has the materials of the plant and that one
// after them, as the shape of the reference exporter has.
TEST_F(CUTMaxShapeCorpus, TheSlotsOfAMultiLodShapeHaveTheMaterialsOfTheirNodes)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(m_Graphics + "stuff/fyros/decors/vegetations/fy_s2_papaleaf_a.max", lm));
	MAXSHAPE::SSceneShapes shapes;
	MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), shapes);
	const MAXSHAPE::SBuiltShape *built = NULL;
	for (size_t i = 0; i < shapes.Shapes.size(); ++i)
		if (shapes.Shapes[i].Class == MAXSHAPE::ShapeMultiLod)
			built = &shapes.Shapes[i];
	ASSERT_TRUE(built) << "the file gives no multi-LOD shape";
	NL3D::CMeshMultiLod *ml = dynamic_cast<NL3D::CMeshMultiLod *>((NL3D::IShape *)built->Shape);
	ASSERT_TRUE(ml);
	ASSERT_EQ(2u, ml->getNumSlotMesh());
	// the materials of the node, then the one of its LOD node, each at its place in the shape
	uint own = 0, ofLod = 0;
	CSceneClass *lodMaterial = NULL;
	for (size_t k = 0; k < built->Materials.size(); ++k)
	{
		const MAXSHAPE::SBuiltMaterial &m = built->Materials[k];
		EXPECT_EQ((sint)k, m.ShapeMaterial);
		if (m.LodNode)
		{
			++ofLod;
			EXPECT_NE(built->Node, m.LodNode);
			lodMaterial = m.SceneMaterial;
		}
		else
		{
			++own;
			EXPECT_EQ(0u, ofLod) << "the materials of the node come first";
		}
	}
	EXPECT_EQ(2u, own);
	ASSERT_EQ(1u, ofLod);
	ASSERT_EQ(own + ofLod, ml->getNbMaterial());
	const uint ofTheLod = own;
	ASSERT_TRUE(lodMaterial);
	for (size_t k = 0; k < own; ++k)
		EXPECT_NE(lodMaterial, built->Materials[k].SceneMaterial) << "the LOD node has a material of its own";
	EXPECT_FALSE(ml->getMaterial(ofTheLod).getBlend());
	NL3D::CTextureFile *texture = dynamic_cast<NL3D::CTextureFile *>(ml->getMaterial(ofTheLod).getTexture(0));
	ASSERT_TRUE(texture);
	EXPECT_EQ("fy_nothing.png", NLMISC::toLowerAscii(texture->getFileName()));
	// the faces of the coarse slot use the material of its node, those of the first slot the materials of the node
	// with the LOD list
	bool coarse = false;
	NL3D::CMeshGeom *first = dynamic_cast<NL3D::CMeshGeom *>(ml->getSlotMesh(0, coarse));
	ASSERT_TRUE(first);
	EXPECT_FALSE(coarse);
	uint passes = 0;
	for (uint b = 0; b < first->getNbMatrixBlock(); ++b)
		for (uint p = 0; p < first->getNbRdrPass(b); ++p, ++passes)
		{
			EXPECT_LT(first->getRdrPassMaterial(b, p), ofTheLod);
			EXPECT_TRUE(ml->getMaterial(first->getRdrPassMaterial(b, p)).getBlend());
		}
	EXPECT_GT(passes, 0u);
	NL3D::CMeshGeom *second = dynamic_cast<NL3D::CMeshGeom *>(ml->getSlotMesh(1, coarse));
	ASSERT_TRUE(second);
	EXPECT_TRUE(coarse);
	passes = 0;
	for (uint b = 0; b < second->getNbMatrixBlock(); ++b)
		for (uint p = 0; p < second->getNbRdrPass(b); ++p, ++passes)
			EXPECT_EQ(ofTheLod, second->getRdrPassMaterial(b, p));
	EXPECT_GT(passes, 0u);
	freeScene(lm);
}

// shape2obj writes each level of a multi-LOD shape, the first as <file>.obj and the level N after it as
// <file>.lod<N>.obj, each with the faces of its mesh; a coarse mesh, which has no normals, is written too and the tool
// says what it writes in their place. (A level may be an MRM mesh, written with its most detailed step; no multi-LOD
// shape of the corpus nor of the shipped shapes has one.)
TEST_F(CUTMaxShapeCorpus, Shape2ObjWritesTheLevelsOfAMultiLodShape)
{
#ifndef PMB_SHAPE2OBJ
	GTEST_SKIP() << "shape2obj is not built with these tests";
#else
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	CScratchDir scratch("max_shape_build_shape2obj");
	// (the faces shape2obj writes of a level: the render passes of the first matrix block of a plain mesh, those of
	// the last step of an MRM mesh)
	const auto facesOf = [](NL3D::IMeshGeom *geom) {
		uint faces = 0;
		if (NL3D::CMeshMRMGeom *mrm = dynamic_cast<NL3D::CMeshMRMGeom *>(geom))
		{
			const uint lod = mrm->getNbLod() - 1;
			for (uint p = 0; p < mrm->getNbRdrPass(lod); ++p)
				faces += mrm->getRdrPassPrimitiveBlock(lod, p).getNumIndexes() / 3;
		}
		else if (NL3D::CMeshGeom *plain = dynamic_cast<NL3D::CMeshGeom *>(geom))
		{
			for (uint p = 0; p < plain->getNbRdrPass(0); ++p)
				faces += plain->getRdrPassPrimitiveBlock(0, p).getNumIndexes() / 3;
		}
		return faces;
	};
	uint levels = 0, coarseLevels = 0;
	const char *files[] = { CORPUS_MULTI_LOD, "stuff/fyros/decors/vegetations/fy_s2_papaleaf_a.max" };
	for (size_t f = 0; f < sizeof(files) / sizeof(files[0]); ++f)
	{
		SCOPED_TRACE(files[f]);
		PMAXLOAD::SLoadedMax lm;
		ASSERT_TRUE(load(m_Graphics + files[f], lm));
		MAXSHAPE::SSceneShapes shapes;
		MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), shapes);
		for (size_t i = 0; i < shapes.Shapes.size(); ++i)
		{
			NL3D::CMeshMultiLod *ml = dynamic_cast<NL3D::CMeshMultiLod *>((NL3D::IShape *)shapes.Shapes[i].Shape);
			if (!ml)
				continue;
			const std::string path = scratch.dir() + NLMISC::toString("file%u_shape%u.shape", (uint)f, (uint)i);
			std::string err, output;
			ASSERT_TRUE(NLGLTF::writeShapeExportFile(ml, path, &err)) << err;
			EXPECT_EQ(0, NLUTPIPELINE::runProgram(PMB_SHAPE2OBJ, "\"" + path + "\"", output)) << output;
			for (uint slot = 0; slot < ml->getNumSlotMesh(); ++slot)
			{
				bool coarse = false;
				NL3D::IMeshGeom *geom = ml->getSlotMesh(slot, coarse);
				const std::string obj = slot == 0 ? path + ".obj" : path + NLMISC::toString(".lod%u.obj", slot);
				ASSERT_TRUE(NLMISC::CFile::fileExists(obj)) << obj << " is not written: " << output;
				NLMISC::CIFile in;
				ASSERT_TRUE(in.open(obj, true));
				uint faces = 0;
				char line[1024];
				while (!in.eof())
				{
					in.getline(line, sizeof(line));
					faces += line[0] == 'f' && line[1] == ' ' ? 1 : 0;
				}
				EXPECT_GT(faces, 0u) << obj;
				EXPECT_EQ(facesOf(geom), faces) << obj;
				// (a coarse mesh has no normals: the tool says what it writes in their place)
				if (coarse)
					EXPECT_NE(std::string::npos, output.find(obj + ": the mesh has no normals, written as 0 0 0")) << output;
				++levels;
				coarseLevels += coarse ? 1 : 0;
			}
		}
		freeScene(lm);
	}
	EXPECT_GT(levels, 2u);
	EXPECT_GT(coarseLevels, 0u) << "no level is a coarse mesh: the test lost a part of its point";
#endif
}

// An MRM mesh built from a mesh without faces has no level: shape2obj writes no object for it and says which
TEST(CUTMaxShapeBuild, Shape2ObjWritesNoObjectForAnMrmMeshWithoutLevels)
{
#ifndef PMB_SHAPE2OBJ
	GTEST_SKIP() << "shape2obj is not built with these tests";
#else
	CScratchDir scratch("max_shape_build_shape2obj_no_levels");
	NL3D::CMesh::CMeshBuild noFaces;
	noFaces.VertexFlags = NL3D::CVertexBuffer::PositionFlag | NL3D::CVertexBuffer::NormalFlag | NL3D::CVertexBuffer::TexCoord0Flag;
	noFaces.Vertices.push_back(NLMISC::CVector(0.f, 0.f, 0.f));
	noFaces.Vertices.push_back(NLMISC::CVector(1.f, 0.f, 0.f));
	noFaces.Vertices.push_back(NLMISC::CVector(0.f, 1.f, 0.f));
	NL3D::CMeshBase::CMeshBaseBuild base;
	base.Materials.resize(1);
	base.Materials[0].initUnlit();
	std::vector<NL3D::CMesh::CMeshBuild *> blendShapes;

	NL3D::CMeshMRM mrm;
	mrm.build(base, noFaces, blendShapes);
	ASSERT_EQ(0u, mrm.getNbLod()) << "the precondition: a mesh without faces has no level";
	NL3D::CMesh::CMeshBuild skinnedNoFaces = noFaces;
	skinnedNoFaces.VertexFlags |= NL3D::CVertexBuffer::PaletteSkinFlag;
	NL3D::CMeshMRMSkinned skinned;
	skinned.build(base, skinnedNoFaces);
	ASSERT_EQ(0u, skinned.getNbLod()) << "the precondition: a mesh without faces has no level";

	NL3D::IShape *shapes[] = { &mrm, &skinned };
	const char *names[] = { "mrm", "skinned" };
	for (size_t i = 0; i < 2; ++i)
	{
		SCOPED_TRACE(names[i]);
		const std::string path = scratch.dir() + names[i] + ".shape";
		std::string err, output;
		ASSERT_TRUE(NLGLTF::writeShapeExportFile(shapes[i], path, &err)) << err;
		EXPECT_EQ(1, NLUTPIPELINE::runProgram(PMB_SHAPE2OBJ, "\"" + path + "\"", output)) << output;
		EXPECT_FALSE(NLMISC::CFile::fileExists(path + ".obj")) << output;
		EXPECT_NE(std::string::npos, output.find(path + ".obj: the MRM mesh has no levels")) << output;
	}
#endif
}

namespace {

// The path of the temporary file the shape serializer of the export tools writes through
std::string shapeBytesTemporaryPath()
{
#ifdef NL_OS_WINDOWS
	const int process = (int)GetCurrentProcessId();
#else
	const int process = (int)getpid();
#endif
	return NLMISC::CPath::getTemporaryDirectory() + NLMISC::toString("nel_gltf_shape_bytes.%d.tmp", process);
}

// A shape whose stream fails once its writing has begun
class CShapeThatCannotBeWritten : public NL3D::IShape
{
public:
	NLMISC_DECLARE_CLASS(CShapeThatCannotBeWritten);
	static bool s_TemporaryFileExisted;
	void serial(NLMISC::IStream &) override
	{
		s_TemporaryFileExisted = NLMISC::CFile::fileExists(shapeBytesTemporaryPath());
		throw NLMISC::Exception("the shape cannot be written");
	}
	void render(NL3D::IDriver *, NL3D::CTransformShape *, bool) override { }
	void flushTextures(NL3D::IDriver &, uint) override { }
	float getNumTriangles(float) override { return 0.f; }
};
bool CShapeThatCannotBeWritten::s_TemporaryFileExisted = false;

} // namespace

// A shape that fails while it is written leaves no temporary file behind, and the reason is given
TEST(CUTMaxShapeBuild, AShapeThatFailsWhileItIsWrittenLeavesNoTemporaryFile)
{
	static bool registered = false;
	if (!registered)
	{
		NLMISC_REGISTER_CLASS(CShapeThatCannotBeWritten);
		registered = true;
	}
	const std::string temporary = shapeBytesTemporaryPath();
	NLMISC::CFile::deleteFile(temporary);
	CShapeThatCannotBeWritten shape;
	std::vector<uint8> bytes;
	std::string err;
	EXPECT_FALSE(NLGLTF::shapeToExportFileBytes(&shape, bytes, &err));
	EXPECT_EQ("the shape cannot be written", err);
	EXPECT_TRUE(CShapeThatCannotBeWritten::s_TemporaryFileExisted) << "the precondition: the temporary file was written through";
	const bool left = NLMISC::CFile::fileExists(temporary);
	if (left)
		NLMISC::CFile::deleteFile(temporary);
	EXPECT_FALSE(left) << temporary << " is kept";
}

namespace {

// An environment variable of this process for the programs it starts, as it was again at the end
class CTestEnvironmentVariable
{
public:
	CTestEnvironmentVariable(const char *name, const std::string &value)
	    : m_Name(name)
	{
		const char *old = getenv(name);
		m_HadValue = old != nullptr;
		if (old)
			m_Value = old;
		set(&value);
	}
	~CTestEnvironmentVariable() { set(m_HadValue ? &m_Value : nullptr); }

private:
	void set(const std::string *value)
	{
#ifdef NL_OS_WINDOWS
		SetEnvironmentVariableW(NLMISC::utf8ToWide(m_Name).c_str(), value ? NLMISC::utf8ToWide(*value).c_str() : nullptr);
#else
		if (value)
			setenv(m_Name.c_str(), value->c_str(), 1);
		else
			unsetenv(m_Name.c_str());
#endif
	}
	std::string m_Name;
	std::string m_Value;
	bool m_HadValue;
};

// Starts a program, calls atStart with its process number as soon as it runs, waits for its end and gives its exit code (-1:
// it could not be started or did not exit); what it wrote is in logPath
int runProgramAndPlant(const std::string &program, const std::vector<std::string> &arguments, const std::string &logPath,
    const std::function<void(uint)> &atStart)
{
#ifdef NL_OS_WINDOWS
	std::string command = "\"" + program + "\"";
	for (size_t i = 0; i < arguments.size(); ++i)
		command += " \"" + arguments[i] + "\"";
	const std::wstring wide = NLMISC::utf8ToWide(command);
	std::vector<wchar_t> line(wide.begin(), wide.end());
	line.push_back(0);
	SECURITY_ATTRIBUTES inherit;
	ZeroMemory(&inherit, sizeof(inherit));
	inherit.nLength = sizeof(inherit);
	inherit.bInheritHandle = TRUE;
	HANDLE log = CreateFileW(NLMISC::utf8ToWide(logPath).c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inherit, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (log == INVALID_HANDLE_VALUE)
		return -1;
	STARTUPINFOW startup;
	ZeroMemory(&startup, sizeof(startup));
	startup.cb = sizeof(startup);
	startup.dwFlags = STARTF_USESTDHANDLES;
	startup.hStdInput = INVALID_HANDLE_VALUE;
	startup.hStdOutput = log;
	startup.hStdError = log;
	PROCESS_INFORMATION process;
	ZeroMemory(&process, sizeof(process));
	const BOOL started = CreateProcessW(nullptr, &line[0], nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process);
	CloseHandle(log);
	if (!started)
		return -1;
	atStart((uint)process.dwProcessId);
	WaitForSingleObject(process.hProcess, INFINITE);
	DWORD code = (DWORD)-1;
	GetExitCodeProcess(process.hProcess, &code);
	CloseHandle(process.hProcess);
	CloseHandle(process.hThread);
	return (int)code;
#else
	const pid_t child = fork();
	if (child < 0)
		return -1;
	if (child == 0)
	{
		const int log = open(logPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
		if (log >= 0)
		{
			dup2(log, 1);
			dup2(log, 2);
		}
		std::vector<char *> argv;
		argv.push_back(const_cast<char *>(program.c_str()));
		for (size_t i = 0; i < arguments.size(); ++i)
			argv.push_back(const_cast<char *>(arguments[i].c_str()));
		argv.push_back(nullptr);
		execv(program.c_str(), &argv[0]);
		_exit(127);
	}
	atStart((uint)child);
	int status = 0;
	if (waitpid(child, &status, 0) < 0)
		return -1;
	return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}

} // namespace

// The ligo flow of the converter embeds the files it wrote in the run, and no others: a folder of the temporary folder that
// an earlier process of the same process number left, with files in it, is neither read nor changed, and nothing of the run
// stays in the temporary folder
TEST_F(CUTMaxShapeCorpus, TheZoneFlowOfTheConverterEmbedsOnlyTheFilesItWrote)
{
	const std::string brick = "landscape/ligo/jungle/max/zonematerial-jungle-2_waterfall.max";
	CScratchDir scratch("max_shape_build_zone_temp");
	const std::string tempDir = scratch.mkdir("temp");
	const std::string outDir = scratch.mkdir("out");
	const std::string logPath = scratch.dir() + "converter.log";
	std::string left;
	int exitCode = -1;
	{
		CTestEnvironmentVariable temp("TEMP", tempDir);
		CTestEnvironmentVariable tmp("TMP", tempDir);
		const std::vector<std::string> arguments = { "--db", m_Graphics, m_Graphics + brick, outDir };
		exitCode = runProgramAndPlant(PMB_GLTF_CONVERTER, arguments, logPath, [&](uint processId) {
			// the folder the converter used to make for itself, with the files an earlier process left in it
			left = NLMISC::toString("pipeline_max_export_gltf_zone.%u", processId);
			scratch.write("temp/" + left + "/zones/stray_left.zone", "left by an earlier process");
			scratch.write("temp/" + left + "/zoneligos/stray_left.ligozone", "left by an earlier process");
		});
	}
	const std::vector<uint8> logBytes = fileBytes(logPath);
	const std::string log(logBytes.begin(), logBytes.end());
	ASSERT_EQ(0, exitCode) << log;
	ASSERT_FALSE(left.empty());

	const std::vector<uint8> bytes = fileBytes(outDir + "zonematerial-jungle-2_waterfall.gltf");
	ASSERT_FALSE(bytes.empty()) << log;
	NLGLTF::CJsonValue doc;
	std::string error;
	ASSERT_TRUE(doc.parse(std::string((const char *)&bytes[0], bytes.size()), &error)) << error;
	const NLGLTF::CJsonValue *asset = doc.get("asset");
	const NLGLTF::CJsonValue *extras = asset ? asset->get("extras") : nullptr;
	const NLGLTF::CJsonValue *zones = extras ? extras->get("nel_zones") : nullptr;
	ASSERT_TRUE(zones && zones->isArray());
	std::vector<std::string> names;
	for (size_t i = 0; i < zones->size(); ++i)
		names.push_back(zones->at(i)->getString("name", ""));
	const std::vector<std::string> expected = { "zones/jungle-2_waterfall.zone", "zoneligos/jungle-2_waterfall.ligozone" };
	EXPECT_EQ(expected, names);

	// the temporary folder holds what was planted, as it was, and nothing of the run
	std::vector<std::string> files, folders;
	NLMISC::CPath::getPathContent(tempDir, true, false, true, files, nullptr, true);
	NLMISC::CPath::getPathContent(tempDir, true, true, false, folders, nullptr, true);
	const std::string root = NLMISC::CPath::standardizePath(tempDir, true);
	std::vector<std::string> *lists[2] = { &files, &folders };
	for (size_t l = 0; l < 2; ++l)
	{
		for (size_t i = 0; i < lists[l]->size(); ++i)
		{
			std::string &path = (*lists[l])[i];
			path = NLMISC::CPath::standardizePath(path, false);
			path = path.substr(root.size());
			if (!path.empty() && path[path.size() - 1] == '/')
				path.erase(path.size() - 1);
		}
	}
	std::sort(files.begin(), files.end());
	std::sort(folders.begin(), folders.end());
	const std::vector<std::string> expectedFiles = { left + "/zoneligos/stray_left.ligozone", left + "/zones/stray_left.zone" };
	const std::vector<std::string> expectedFolders = { left, left + "/zoneligos", left + "/zones" };
	EXPECT_EQ(expectedFiles, files);
	EXPECT_EQ(expectedFolders, folders);
}

// The glTF the converter writes of a .max file: every node of the scene is a node of the glTF, in the order of the
// file, and carries in its nel_props what the node stores: for every node and every row of the property table the
// glTF reader gives what the .max reader gives, stored or not, and so the same value in effect
TEST_F(CUTMaxShapeCorpus, TheConverterWritesThePropertiesTheNodesStore)
{
	using namespace NLSCENEPROPS;
	CScratchDir scratch("max_shape_build_gltf_props");
	// (the ligo brick has entries no row of the table has)
	const char *files[] = { CORPUS_MULTI_LOD, CORPUS_MULTI_SUB, "stuff/fyros/decors/constructions/fy_cn_smokehouse.max",
		"landscape/ligo/jungle/max/zonematerial-jungle-2_waterfall.max" };
	uint storingInAll = 0, rawInAll = 0;
	std::set<std::string> kinds;
	// (the objects of other files resolve under the root the converter is given)
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	for (size_t f = 0; f < sizeof(files) / sizeof(files[0]); ++f)
	{
		SCOPED_TRACE(files[f]);
		const std::string outDir = scratch.mkdir(NLMISC::toString("out%u", (uint)f));
		ASSERT_EQ(0, NLMISC::launchProgramAndWaitForResult(PMB_GLTF_CONVERTER, "--db \"" + m_Graphics + "\" \"" + m_Graphics + files[f] + "\" \"" + outDir + "\"", false));
		const std::string gltfPath = outDir + NLMISC::CFile::getFilenameWithoutExtension(files[f]) + ".gltf";
		const std::vector<uint8> bytes = fileBytes(gltfPath);
		ASSERT_FALSE(bytes.empty()) << gltfPath;
		NLGLTF::CJsonValue doc;
		std::string error;
		ASSERT_TRUE(doc.parse(std::string((const char *)&bytes[0], bytes.size()), &error)) << error;
		const NLGLTF::CJsonValue *gltfNodes = doc.get("nodes");
		ASSERT_TRUE(gltfNodes && gltfNodes->isArray());
		PMAXLOAD::SLoadedMax lm;
		ASSERT_TRUE(load(m_Graphics + files[f], lm));
		CSceneClassContainer *container = lm.Scene->container();
		size_t index = 0;
		uint storing = 0, values = 0;
		for (CStorageContainer::TStorageObjectConstIt it = container->chunks().begin(); it != container->chunks().end(); ++it)
		{
			CNodeImpl *node = dynamic_cast<CNodeImpl *>(it->second);
			if (!node)
				continue;
			ASSERT_LT(index, gltfNodes->size()) << "the glTF has fewer nodes than the scene";
			const NLGLTF::CJsonValue *gltfNode = gltfNodes->at(index++);
			const std::string name = ucstring(node->userName()).toUtf8();
			const std::string gltfName = gltfNode->getString("name", "");
			// (the second node of a name is written with a suffix)
			EXPECT_TRUE(gltfName == name || gltfName == name + "_Second") << gltfName << " for " << name;
			// every node says what its object is, with or without a mesh
			{
				const NLGLTF::CJsonValue *nodeExtras = gltfNode->get("extras");
				const std::string kind = nodeExtras ? nodeExtras->getString("nel_class", "") : std::string();
				EXPECT_FALSE(kind.empty()) << "node '" << name << "' does not say what its object is";
				EXPECT_EQ(std::string(SCENELIB::nodeObjectKind(SCENELIB::baseObjectOf(*node))), kind) << "node '" << name << "'";
				EXPECT_EQ(node->showsXRefObject(), nodeExtras && nodeExtras->getBool("nel_xref", false)) << "node '" << name << "'";
				kinds.insert(kind);
			}
			const NODEPROPS::CMaxNodeProps fromMax(node);
			const NLGLTF::CGltfNodeProps fromGltf(gltfNode->get("extras"));
			uint stored = 0;
			for (uint p = 0; p < (uint)NodePropCount; ++p)
			{
				const TNodeProp prop = (TNodeProp)p;
				CPropValue a, b;
				const bool inMax = fromMax.stored(prop, a);
				const bool inGltf = fromGltf.stored(prop, b);
				if (inMax != inGltf || (inMax && !(a == b)) || !(nodePropValue(fromMax, prop) == nodePropValue(fromGltf, prop)))
					ADD_FAILURE() << "node '" << name << "': " << nodePropDesc(prop).Key << ": " << (inMax ? a.toString() : "not stored") << " in the .max file, "
					              << (inGltf ? b.toString() : "not stored") << " in the glTF the converter wrote";
				if (inMax)
					++stored;
			}
			if (stored)
				++storing;
			values += stored;
			// what the node holds that is no value of a row of the table is in the glTF as it is stored: every
			// entry of the node is a property of nel_props or an entry of nel_props_raw
			std::vector<NODEPROPS::CMaxNodeProps::SUnreadEntry> unread;
			fromMax.unreadEntries(unread);
			const NLGLTF::CJsonValue *gltfExtras = gltfNode->get("extras");
			const NLGLTF::CJsonValue *raw = gltfExtras ? gltfExtras->get(NLGLTF::NodePropsRawMember) : NULL;
			EXPECT_EQ(unread.size(), raw ? raw->size() : (size_t)0) << "node '" << name << "'";
			for (size_t u = 0; u < unread.size(); ++u)
			{
				const std::string key = NLMISC::toString(unread[u].SubId);
				EXPECT_EQ(NLGLTF::bytesToHex(unread[u].Bytes), raw ? raw->getString(key.c_str(), "(no such entry)") : std::string("(no member)"))
				    << "node '" << name << "', entry " << key;
				++rawInAll;
			}
		}
		storingInAll += storing;
		std::cout << index << " nodes, " << storing << " of them store properties, " << values << " stored values" << std::endl;
		freeScene(lm);
	}
	EXPECT_GT(storingInAll, 0u) << "no node of the files stores a property: the test compares nothing";
	std::cout << rawInAll << " entries that are no value of a row, carried as stored" << std::endl;
	MAXSHAPE::setDatabaseRoot("");
	// the files have more kinds of node than meshes: each is told
	EXPECT_TRUE(kinds.count("mesh"));
	EXPECT_GT(kinds.size(), 2u);
	std::string all;
	for (std::set<std::string>::const_iterator it = kinds.begin(); it != kinds.end(); ++it)
		all += *it + " ";
	std::cout << "kinds of node: " << all << std::endl;
}

// The storage alone, on the nodes of .max files (the converter's own output is the test above): what a node
// stores, written by writeNodeProps into the NeL data of a glTF node and read back through the text of the file,
// is for every row of the property table what the .max reader gives, stored or not
TEST_F(CUTMaxShapeCorpus, TheStoredPropertiesOfMaxNodesGoThroughTheGltfStorage)
{
	using namespace NLSCENEPROPS;
	const char *files[] = { CORPUS_MULTI_LOD, CORPUS_MULTI_SUB, CORPUS_SKINNED, CORPUS_XREF, "stuff/fyros/decors/constructions/fy_cn_smokehouse.max" };
	uint nodes = 0, storing = 0, values = 0;
	std::set<uint> rowsSeen;
	for (size_t f = 0; f < sizeof(files) / sizeof(files[0]); ++f)
	{
		SCOPED_TRACE(files[f]);
		PMAXLOAD::SLoadedMax lm;
		ASSERT_TRUE(load(m_Graphics + files[f], lm));
		CSceneClassContainer *container = lm.Scene->container();
		for (CStorageContainer::TStorageObjectConstIt it = container->chunks().begin(); it != container->chunks().end(); ++it)
		{
			CNodeImpl *node = dynamic_cast<CNodeImpl *>(it->second);
			if (!node)
				continue;
			++nodes;
			const NODEPROPS::CMaxNodeProps fromMax(node);
			NLGLTF::CJsonValue root;
			NLGLTF::CJsonValue *extras = root.setObject("extras");
			const uint written = NLGLTF::writeNodeProps(fromMax, *extras);
			if (written)
				++storing;
			std::string text;
			root.write(text);
			NLGLTF::CJsonValue read;
			std::string error;
			ASSERT_TRUE(read.parse(text, &error)) << error;
			const NLGLTF::CGltfNodeProps fromGltf(read.get("extras"));
			uint stored = 0;
			for (uint p = 0; p < (uint)NodePropCount; ++p)
			{
				const TNodeProp prop = (TNodeProp)p;
				CPropValue a, b;
				const bool inMax = fromMax.stored(prop, a);
				const bool inGltf = fromGltf.stored(prop, b);
				if (inMax != inGltf || (inMax && !(a == b)) || !(nodePropValue(fromMax, prop) == nodePropValue(fromGltf, prop)))
					ADD_FAILURE() << "a node: " << nodePropDesc(prop).Key << ": " << (inMax ? a.toString() : "not stored") << " in the .max file, "
					              << (inGltf ? b.toString() : "not stored") << " in the glTF";
				if (inMax)
				{
					++stored;
					rowsSeen.insert(p);
				}
			}
			EXPECT_EQ(written, stored);
			values += stored;
		}
		freeScene(lm);
	}
	EXPECT_GT(storing, 0u);
	std::cout << nodes << " nodes, " << storing << " of them store properties, " << values << " stored values of " << rowsSeen.size() << " of the "
	          << (uint)NodePropCount << " rows" << std::endl;
}

TEST_F(CUTMaxShapeCorpus, EditablePolyMapChannels)
{
	// An Editable Poly stores its map channels per corner of its faces: every channel it stores reaches the evaluated
	// mesh, parallel to the triangles, and each corner of a triangle takes the map vertex that its corner of the poly
	// face has in the file (without them a textured poly maps every corner to (0, 0) and shows one texel of its texture)
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(m_Graphics + CORPUS_EDITABLE_POLY, lm));
	MAXSHAPE::SSceneShapes shapes;
	MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), shapes);
	uint checked = 0;
	for (size_t i = 0; i < shapes.Shapes.size(); ++i)
	{
		const MAXSHAPE::SBuiltShape &s = shapes.Shapes[i];
		std::vector<CSceneClass *> mods;
		CSceneClass *base = SCENELIB::baseObjectOf(*s.Node, &mods);
		if (!base || base->classDesc()->classId() != SCENELIB::CLASSID_EDITABLE_POLY || !mods.empty())
			continue;
		SCOPED_TRACE(s.NodeName);
		EXPECT_TRUE(s.EvalWarnings.empty());
		const STORAGE::CGeomBuffers *gb = dynamic_cast<CGeomObject *>(base)->geomBuffers();
		const std::vector<STORAGE::CGeomPolyFaceInfo> *faces = gb->polyFaces();
		ASSERT_TRUE(faces);
		std::vector<STORAGE::CGeomBuffers::CPolyMapChannelView> stored;
		gb->polyMapChannels(stored);
		MESHEVAL::SEvalMesh mesh;
		ASSERT_TRUE(MESHEVAL::evalNodeMesh(*s.Node, mesh));
		ASSERT_EQ(mesh.Maps.size(), stored.size());
		for (size_t c = 0; c < stored.size(); ++c)
		{
			SCOPED_TRACE(stored[c].Channel);
			ASSERT_TRUE(stored[c].HasIndex && stored[c].Channel >= 0 && stored[c].Problem.empty()) << stored[c].Problem;
			std::map<int, MESHEVAL::SMapChannel>::const_iterator ch = mesh.Maps.find(stored[c].Channel);
			ASSERT_TRUE(ch != mesh.Maps.end());
			ASSERT_EQ(ch->second.Faces.size(), mesh.Faces.size());
			ASSERT_TRUE(stored[c].Verts && stored[c].Faces);
			ASSERT_EQ(ch->second.Verts.size(), stored[c].Verts->size());
			for (size_t v = 0; v < ch->second.Verts.size(); ++v)
				EXPECT_TRUE(ch->second.Verts[v].x == (*stored[c].Verts)[v].x && ch->second.Verts[v].y == (*stored[c].Verts)[v].y
				    && ch->second.Verts[v].z == (*stored[c].Verts)[v].z);
			// the (vertex, map vertex) pairs of the corners of the poly faces
			ASSERT_EQ(stored[c].Faces->size(), faces->size());
			std::set<std::pair<uint32, uint32>> corners;
			for (size_t f = 0; f < faces->size(); ++f)
				for (size_t k = 0; k < (*faces)[f].Vertices.size(); ++k)
					corners.insert(std::make_pair((*faces)[f].Vertices[k], (*stored[c].Faces)[f][k]));
			for (size_t t = 0; t < mesh.Faces.size(); ++t)
				for (uint k = 0; k < 3; ++k)
					EXPECT_TRUE(corners.count(std::make_pair(mesh.Faces[t].V[k], ch->second.Faces[t].T[k])))
					    << "triangle " << t << " corner " << k << ": vertex " << mesh.Faces[t].V[k] << " with map vertex " << ch->second.Faces[t].T[k];
			++checked;
		}
	}
	EXPECT_GT(checked, 0u) << "no map channel of an Editable Poly in the file: the test lost its point";
	freeScene(lm);
}

TEST_F(CUTMaxShapeCorpus, XRefCacheFollowsTheReferencedFile)
{
	// A copy of the XRef file and the files it references under a scratch graphics folder: the referenced
	// scenes are cached by the build, dropped when they change on disk, and a removed one is noticed
	CScratchDir scratch("max_shape_build_xref");
	std::string root = scratch.mkdir("graphics");
	std::string target = root + CORPUS_XREF;
	NLMISC::CFile::createDirectoryTree(NLMISC::CFile::getPath(target));
	ASSERT_TRUE(NLMISC::CFile::copyFile(target, m_Graphics + CORPUS_XREF));
	// First a build against the real folder, to learn which files it references
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(target, lm));
	MAXSHAPE::SSceneShapes reference;
	MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), reference);
	std::vector<std::string> referenced;
	PMAXLOAD::cachedFiles(referenced);
	ASSERT_FALSE(referenced.empty()) << "the build loads no referenced file";
	// Copy them under the scratch root, at the same relative paths
	for (size_t i = 0; i < referenced.size(); ++i)
	{
		ASSERT_EQ(0u, NLMISC::toLowerAscii(referenced[i]).find(NLMISC::toLowerAscii(m_Graphics))) << referenced[i];
		std::string copy = root + referenced[i].substr(m_Graphics.size());
		NLMISC::CFile::createDirectoryTree(NLMISC::CFile::getPath(copy));
		ASSERT_TRUE(NLMISC::CFile::copyFile(copy, referenced[i]));
	}
	// Against the scratch root: the same shapes, from the copies
	MAXSHAPE::setDatabaseRoot(root);
	MAXSHAPE::SSceneShapes fromCopies;
	MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), fromCopies);
	EXPECT_EQ(reference.Shapes.size(), fromCopies.Shapes.size());
	std::vector<std::string> cached;
	PMAXLOAD::cachedFiles(cached);
	ASSERT_EQ(referenced.size(), cached.size());
	for (size_t i = 0; i < cached.size(); ++i)
		EXPECT_EQ(0u, cached[i].find(root)) << cached[i];
	// Unchanged files stay cached
	EXPECT_EQ(0u, MAXSHAPE::dropChangedSceneCaches());
	// A referenced file is removed: the cache notices, and the rebuild does not use the scene it had (the
	// authored path no longer resolves, so the file is not asked for)
	std::string removed = cached[0];
	std::vector<uint8> saved = fileBytes(removed);
	ASSERT_TRUE(NLMISC::CFile::deleteFile(removed));
	EXPECT_EQ(1u, MAXSHAPE::dropChangedSceneCaches());
	EXPECT_FALSE(PMAXLOAD::isCachedFile(removed));
	MAXSHAPE::SSceneShapes without;
	MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), without);
	EXPECT_FALSE(PMAXLOAD::isCachedFile(removed));
	// Put back: loaded again by the next build, the same shapes as before
	{
		FILE *f = NLMISC::nlfopen(removed, "wb");
		ASSERT_TRUE(f != NULL);
		fwrite(&saved[0], 1, saved.size(), f);
		fclose(f);
	}
	EXPECT_EQ(0u, MAXSHAPE::dropChangedSceneCaches());
	MAXSHAPE::SSceneShapes back;
	MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), back);
	EXPECT_TRUE(PMAXLOAD::isCachedFile(removed));
	EXPECT_TRUE(PMAXLOAD::loadMaxFileCached(removed) != nullptr);
	ASSERT_EQ(fromCopies.Shapes.size(), back.Shapes.size());
	for (size_t i = 0; i < back.Shapes.size(); ++i)
	{
		std::vector<uint8> a, b;
		std::string err;
		ASSERT_TRUE(NLGLTF::shapeToExportFileBytes(fromCopies.Shapes[i].Shape, a, &err));
		ASSERT_TRUE(NLGLTF::shapeToExportFileBytes(back.Shapes[i].Shape, b, &err));
		EXPECT_TRUE(a == b) << back.Shapes[i].NodeName;
	}
	freeScene(lm);
}

namespace {

/// The bytes of every shape of a build, by node name.
std::map<std::string, std::vector<uint8>> shapeBytesByNode(const MAXSHAPE::SSceneShapes &shapes)
{
	std::map<std::string, std::vector<uint8>> bytes;
	for (size_t i = 0; i < shapes.Shapes.size(); ++i)
	{
		std::string err;
		EXPECT_TRUE(NLGLTF::shapeToExportFileBytes(shapes.Shapes[i].Shape, bytes[shapes.Shapes[i].NodeName], &err)) << err;
	}
	return bytes;
}

/// Loads a file, builds it whole and frees the scene; the shapes by node name.
bool buildFile(const std::string &path, std::map<std::string, std::vector<uint8>> &bytes)
{
	PMAXLOAD::SLoadedMax lm;
	if (!load(path, lm))
		return false;
	MAXSHAPE::SSceneShapes shapes;
	MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), shapes);
	bytes = shapeBytesByNode(shapes);
	freeScene(lm);
	return true;
}

/// Writes bytes over a file and moves its modification time on, as a save does.
void rewrite(const std::string &path, const std::vector<uint8> &bytes)
{
	const uint32 mtime = NLMISC::CFile::getFileModificationDate(path);
	FILE *f = NLMISC::nlfopen(path, "wb");
	ASSERT_TRUE(f != NULL);
	fwrite(&bytes[0], 1, bytes.size(), f);
	fclose(f);
	NLMISC::CFile::setFileModificationDate(path, mtime + 10);
}

} // namespace

// (the placement of a map: its holder, its animated coordinates, the settings that are not read)
#include "../3d/pipeline_max/builtin/nel_mtl.h"
#include "../3d/pipeline_max/builtin/std_uv_gen.h"
#include "../3d/pipeline_max/builtin/control_keyframer.h"
#include "../3d/nel_material/material_build.h"

namespace {

#define CORPUS_OWN_MAP "stuff/tryker/decors/constructions/tr_barge.max"
#define CORPUS_MULTI_BITMAP_PLACED "stuff/goo/agents/monsters/coureur/go_mo_filin.max"
#define CORPUS_UNREAD_PLACEMENT "stuff/fyros/agents/actors/female/fy_hof_armor01.max"
#define CORPUS_MIRROR_UNDER "stuff/matis/sky/canope_matis.max"

/// The parameters of every NeL Material of a loaded file, by name (the first of a name)
std::map<std::string, NLMTL::CMaterialParams> nelMaterialsOf(PMAXLOAD::SLoadedMax &lm)
{
	std::map<std::string, NLMTL::CMaterialParams> out;
	CSceneClassContainer *ssc = lm.Scene->container();
	for (uint32 i = 0; i < ssc->storageObjectCount(); ++i)
	{
		CSceneClass *object = dynamic_cast<CSceneClass *>(ssc->getByStorageIndex(i));
		if (!dynamic_cast<CNelMaterial *>(object))
			continue;
		NLMTL::CMaterialParams params;
		std::vector<std::string> said;
		if (MATBUILD::extractNelMaterial(object, params, said) && !out.count(params.Name))
			out[params.Name] = params;
	}
	return out;
}

/// Gives a build the parameters of the NeL Materials as the file has them, with the placement of the texture slots
/// taken off for one material (by name) or for all
class CPlacementTakenOff : public MATBUILD::IMaterialParamsSource
{
public:
	std::string Name;
	bool All = false;
	const NLMTL::CMaterialParams *materialParams(CSceneClass *mtl) const override
	{
		if (!dynamic_cast<CNelMaterial *>(mtl))
			return nullptr;
		std::map<CSceneClass *, NLMTL::CMaterialParams>::iterator it = m_Held.find(mtl);
		if (it == m_Held.end())
		{
			NLMTL::CMaterialParams params;
			std::vector<std::string> said;
			if (!MATBUILD::extractNelMaterial(mtl, params, said))
				return nullptr;
			if (All || params.Name == Name)
			{
				const NLMTL::CTextureSlot unplaced;
				for (uint s = 0; s < NLMTL::NumTextureSlots; ++s)
				{
					NLMTL::CTextureSlot &slot = params.Slots[s];
					slot.UOffset = unplaced.UOffset;
					slot.VOffset = unplaced.VOffset;
					slot.UTiling = unplaced.UTiling;
					slot.VTiling = unplaced.VTiling;
					slot.UAngle = unplaced.UAngle;
					slot.VAngle = unplaced.VAngle;
					slot.WAngle = unplaced.WAngle;
				}
			}
			it = m_Held.insert(std::make_pair(mtl, params)).first;
		}
		return &it->second;
	}

private:
	mutable std::map<CSceneClass *, NLMTL::CMaterialParams> m_Held;
};

} // namespace

TEST_F(CUTMaxShapeCorpus, WhoHoldsThePlacedMapOfASlotIsRead)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	{
		// 'Material #47' holds its turned map in texture slot 1 alone (the Standard material under it holds another
		// Bitmap); 'Material #28' holds a map that is also the Diffuse map of the Standard material under it
		PMAXLOAD::SLoadedMax lm;
		ASSERT_TRUE(load(m_Graphics + CORPUS_OWN_MAP, lm));
		std::map<std::string, NLMTL::CMaterialParams> materials = nelMaterialsOf(lm);
		ASSERT_TRUE(materials.count("Material #47") && materials.count("Material #28"));
		EXPECT_EQ(materials["Material #47"].Slots[0].Facts.MapHolder, NLMTL::MapHolderSlotAlone);
		EXPECT_FLOAT_EQ(materials["Material #47"].Slots[0].WAngle, (float)NLMISC::Pi);
		EXPECT_EQ(materials["Material #28"].Slots[0].Facts.MapHolder, NLMTL::MapHolderStandardToo);
		EXPECT_EQ(materials["Material #28"].Slots[0].VTiling, 3.f);
		EXPECT_FALSE(materials["Material #28"].Slots[0].Facts.StandardMapOff);
		// an empty slot has no holder
		EXPECT_EQ(materials["Material #47"].Slots[1].Facts.MapHolder, NLMTL::MapHolderNotKnown);
		freeScene(lm);
	}
	{
		// a NeL Multi Bitmap takes its placement from the Bitmap it extends; here that Bitmap is not the Diffuse map
		// of the Standard material, but the two Bitmaps share one placement object
		PMAXLOAD::SLoadedMax lm;
		ASSERT_TRUE(load(m_Graphics + CORPUS_MULTI_BITMAP_PLACED, lm));
		std::map<std::string, NLMTL::CMaterialParams> materials = nelMaterialsOf(lm);
		ASSERT_TRUE(materials.count("Material #25"));
		EXPECT_EQ(materials["Material #25"].Slots[0].Kind, NLMTL::TexMapMultiBitmap);
		EXPECT_EQ(materials["Material #25"].Slots[0].VTiling, 0.9f);
		EXPECT_EQ(materials["Material #25"].Slots[0].Facts.MapHolder, NLMTL::MapHolderStandardToo);
		freeScene(lm);
	}
	{
		// the settings of a placement beside its coordinates are named: an Environ map on the WU axes, which the
		// reference exporter plugin exports as a map of its map channel, as this export does
		PMAXLOAD::SLoadedMax lm;
		ASSERT_TRUE(load(m_Graphics + CORPUS_UNREAD_PLACEMENT, lm));
		std::map<std::string, NLMTL::CMaterialParams> materials = nelMaterialsOf(lm);
		ASSERT_TRUE(materials.count("Material #27"));
		EXPECT_EQ(materials["Material #27"].Slots[0].Facts.UnreadPlacement, "UVW axes WU, Environ mapping (screen)");
		EXPECT_TRUE(materials["Material #27"].Slots[0].Facts.UnreadUnlikeReference.empty());
		EXPECT_TRUE(materials["Material #27"].Slots[0].Facts.UnreadNotKnown.empty());
		EXPECT_TRUE(materials["Material #27"].Slots[1].Facts.UnreadPlacement.empty());
		freeScene(lm);
	}
	{
		// the mirror bit of this file is on the map of the Standard material under 'Material #27', whose own slot
		// holds another Bitmap without it: the slot, which is what the export reads, has nothing to say
		PMAXLOAD::SLoadedMax lm;
		ASSERT_TRUE(load(m_Graphics + CORPUS_MIRROR_UNDER, lm));
		std::map<std::string, NLMTL::CMaterialParams> materials = nelMaterialsOf(lm);
		ASSERT_TRUE(materials.count("Material #27"));
		EXPECT_TRUE(materials["Material #27"].Slots[0].Facts.UnreadPlacement.empty());
		EXPECT_EQ(materials["Material #27"].Slots[0].Facts.MapHolder, NLMTL::MapHolderSlotAlone);
		uint mirrored = 0;
		CSceneClassContainer *ssc = lm.Scene->container();
		for (uint32 i = 0; i < ssc->storageObjectCount(); ++i)
			if (const CStdUVGen *placement = dynamic_cast<const CStdUVGen *>(ssc->getByStorageIndex(i)))
				mirrored += placement->mirrorU() ? 1 : 0;
		EXPECT_EQ(mirrored, 1u);
		freeScene(lm);
	}
}

TEST_F(CUTMaxShapeCorpus, AnAnimatedCoordinateOfAPlacementIsReadAtFrameZero)
{
	// The waterfall materials animate an offset with a Linear Float controller that starts at 0, the default. Its
	// first key is given another value here: the placement the export takes then has that value (what is baked into
	// the UVs of a material that does not export its texture matrix, and the static matrix of one that does)
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(m_Graphics + CORPUS_WATERFALL, lm));
	std::map<std::string, NLMTL::CMaterialParams> before = nelMaterialsOf(lm);
	uint changed = 0;
	CSceneClassContainer *ssc = lm.Scene->container();
	for (uint32 i = 0; i < ssc->storageObjectCount(); ++i)
	{
		CStdUVGen *placement = dynamic_cast<CStdUVGen *>(ssc->getByStorageIndex(i));
		CControlFloatLinear *linear = placement ? dynamic_cast<CControlFloatLinear *>(placement->controller(CStdUVGen::VOffset)) : nullptr;
		if (!linear || linear->keyCount() < 2 || linear->keys()[0].Time != 0)
			continue;
		std::vector<sint32> times;
		std::vector<float> values;
		for (uint k = 0; k < linear->keyCount(); ++k)
		{
			times.push_back(linear->keys()[k].Time);
			values.push_back(k == 0 ? 0.25f : linear->keys()[k].Val);
		}
		std::string err;
		ASSERT_TRUE(placement->setKeys(CStdUVGen::VOffset, times, values, err)) << err;
		++changed;
	}
	ASSERT_GT(changed, 0u) << "no V offset on a Linear Float controller in the file: the test lost its point";
	std::map<std::string, NLMTL::CMaterialParams> after = nelMaterialsOf(lm);
	uint read = 0;
	for (std::map<std::string, NLMTL::CMaterialParams>::const_iterator it = after.begin(); it != after.end(); ++it)
	{
		const NLMTL::CTextureSlot &slot = it->second.Slots[0];
		if (slot.Tracks[NLMTL::TexMatVOffset].Keys.empty())
			continue;
		SCOPED_TRACE(it->first);
		EXPECT_EQ(before[it->first].Slots[0].VOffset, 0.f);
		// the slot keeps what it stores, the keys are its track, and the placement the export takes is at frame 0
		EXPECT_EQ(slot.VOffset, 0.f);
		EXPECT_EQ(slot.Tracks[NLMTL::TexMatVOffset].Keys[0].Value, 0.25f);
		EXPECT_EQ(NLMTL::placementAtFileTime(slot).VOffset, 0.25f);
		EXPECT_EQ(NLMTL::animatedPlacementText(slot), "V offset (Linear Float, 0.25 at frame 0)");
		EXPECT_TRUE(slot.Facts.AnimatedRead.empty());
		EXPECT_TRUE(slot.Facts.AnimatedNotRead.empty());
		// the matrix of the stage carries it
		NL3D::CMaterial material;
		NLMTL::SMaterialInfo info;
		NLMTL::CBuildOptions options;
		options.CheckValues = false;
		ASSERT_TRUE(NLMTL::buildMaterial(it->second, NLMTL::CBaseNameResolver(), options, material, info));
		ASSERT_FALSE(info.RemapChannel.empty());
		EXPECT_EQ(info.RemapChannel[0].UVMatrix.m[3][1], -0.25f) << "the offset is taken off: v' = v - 0.25";
		++read;
	}
	EXPECT_GT(read, 0u);
	freeScene(lm);
}

TEST_F(CUTMaxShapeCorpus, ACoordinateOnAControllerWithoutKeysIsNotAnimated)
{
	// The sky domes drive the U offset of their maps with a Bezier Float controller that has no key: it holds one
	// value, which is read, and nothing of the placement is animated
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(m_Graphics + "sky_v2/max/de_sky_dome.max", lm));
	uint keyless = 0;
	CSceneClassContainer *ssc = lm.Scene->container();
	for (uint32 i = 0; i < ssc->storageObjectCount(); ++i)
	{
		CStdUVGen *placement = dynamic_cast<CStdUVGen *>(ssc->getByStorageIndex(i));
		CControlFloatBezier *bezier = placement ? dynamic_cast<CControlFloatBezier *>(placement->controller(CStdUVGen::UOffset)) : nullptr;
		keyless += bezier && bezier->keyCount() == 0 ? 1 : 0;
	}
	ASSERT_GT(keyless, 0u) << "no U offset on a Bezier Float controller without keys in the file: the test lost its point";
	std::map<std::string, NLMTL::CMaterialParams> materials = nelMaterialsOf(lm);
	ASSERT_TRUE(materials.count("Material #27"));
	const NLMTL::CTextureSlot &slot = materials["Material #27"].Slots[0];
	EXPECT_TRUE(slot.Facts.AnimatedRead.empty()) << slot.Facts.AnimatedRead;
	EXPECT_TRUE(slot.Facts.AnimatedNotRead.empty()) << slot.Facts.AnimatedNotRead;
	EXPECT_EQ(NLMTL::animatedPlacementText(slot), "");
	freeScene(lm);
}

TEST_F(CUTMaxShapeCorpus, ThePlacementOfAMapTheSlotAloneHoldsIsBaked)
{
	// tr_barge.max, the node 'tr_barge': 'Material #47' (48 faces) holds its turned map in texture slot 1 alone,
	// 'Material #27', '#28' and '#29' hold placed maps that the Standard material under each holds too. The shapes
	// of the original exports are without the half turn of 'Material #47'; this build has it, as it has the others:
	// the shape is held against builds with a placement taken off by hand
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(m_Graphics + CORPUS_OWN_MAP, lm));
	MAXSHAPE::SSceneShapes all;
	MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), all);
	INode *node = nullptr;
	for (size_t i = 0; i < all.Shapes.size(); ++i)
		if (NLMISC::toLowerAscii(all.Shapes[i].NodeName) == "tr_barge")
			node = all.Shapes[i].Node;
	ASSERT_TRUE(node);
	const auto build = [&](const std::string &takenOff, bool allTakenOff) {
		CPlacementTakenOff source;
		source.Name = takenOff;
		source.All = allTakenOff;
		MAXSHAPE::SSceneBuildOptions options;
		options.OnlyNodes.push_back(node);
		options.MaterialParams = &source;
		MAXSHAPE::SSceneShapes one;
		MAXSHAPE::buildSceneShapes(lm, options, one);
		std::map<std::string, std::vector<uint8>> bytes = shapeBytesByNode(one);
		return bytes.size() == 1 ? bytes.begin()->second : std::vector<uint8>();
	};
	const std::vector<uint8> asTheFileHasIt = build("", false);
	const std::vector<uint8> material47Unplaced = build("Material #47", false);
	const std::vector<uint8> material28Unplaced = build("Material #28", false);
	const std::vector<uint8> nothingPlaced = build("", true);
	ASSERT_FALSE(asTheFileHasIt.empty());
	// the shape carries the half turn of the map the slot alone holds ...
	EXPECT_TRUE(asTheFileHasIt != material47Unplaced);
	// ... and the placement of a map the Standard material holds too
	EXPECT_TRUE(asTheFileHasIt != material28Unplaced);
	EXPECT_TRUE(material47Unplaced != nothingPlaced);
	EXPECT_TRUE(material28Unplaced != nothingPlaced);
	// (taking nothing off is the build of the file itself)
	EXPECT_TRUE(build("No such material", false) == asTheFileHasIt);
	freeScene(lm);
}

TEST_F(CUTMaxShapeCorpus, AnotherFileThenTheFirstAgainAfterItChanged)
{
	// A, a scene with XRef objects (their scenes go into the cache), is built and freed; B, another
	// file, is built and holds nothing of A; then A is rewritten in place (with B's content) and
	// opened again: it builds what the file now holds, and once restored what it held at first,
	// while the scenes A references stay cached
	CScratchDir scratch("max_shape_build_two_files");
	const std::string a = scratch.mkdir("graphics") + CORPUS_XREF;
	NLMISC::CFile::createDirectoryTree(NLMISC::CFile::getPath(a));
	ASSERT_TRUE(NLMISC::CFile::copyFile(a, m_Graphics + CORPUS_XREF));
	const std::string b = m_Graphics + CORPUS_STATIC_MESH;
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	MAXSHAPE::resetSceneCaches();

	std::map<std::string, std::vector<uint8>> firstA, fromB, aAsB, aAgain, bAlone;
	ASSERT_TRUE(buildFile(a, firstA));
	ASSERT_FALSE(firstA.empty());
	std::vector<std::string> referenced;
	PMAXLOAD::cachedFiles(referenced);
	ASSERT_FALSE(referenced.empty()) << "A references no other scene";

	ASSERT_TRUE(buildFile(b, fromB));
	ASSERT_FALSE(fromB.empty());
	for (std::map<std::string, std::vector<uint8>>::const_iterator it = fromB.begin(); it != fromB.end(); ++it)
		EXPECT_TRUE(firstA.find(it->first) == firstA.end()) << it->first << ": a node of A in the build of B";
	// B built with nothing cached gives the same shapes
	MAXSHAPE::resetSceneCaches();
	ASSERT_TRUE(buildFile(b, bAlone));
	EXPECT_TRUE(bAlone == fromB) << "the build of B depends on what was built before";
	ASSERT_TRUE(buildFile(a, firstA));

	// A holds B's content now; the scenes A referenced did not change and stay
	const std::vector<uint8> original = fileBytes(a);
	rewrite(a, fileBytes(b));
	EXPECT_EQ(0u, MAXSHAPE::dropChangedSceneCaches());
	for (size_t i = 0; i < referenced.size(); ++i)
		EXPECT_TRUE(PMAXLOAD::isCachedFile(referenced[i])) << referenced[i];
	ASSERT_TRUE(buildFile(a, aAsB));
	EXPECT_TRUE(aAsB == fromB) << "A opened again builds what the file holds now";

	// restored: what A held at first
	rewrite(a, original);
	ASSERT_TRUE(buildFile(a, aAgain));
	EXPECT_TRUE(aAgain == firstA);
}

// ---------------------------------------------------------------------------------------------
// The PACS primitive export: what it reads of a primitive and what it stops on (MAXSCENE::pacsPrimitive), which the
// export tool and the Material Editor both ask

namespace {

// A file with three PACS primitives
#define CORPUS_PACS "stuff/tryker/decors/vegetations/tr_s2_mangrove_b.max"

/// What MAXSCENE::pacsPrimitive says of each node the PACS primitive export takes of a file, in the order of the export
struct SPacsRead
{
	std::string Name;
	bool Read;
	MAXSCENE::SPacsPrimitive::TStop Stop;
	std::string Why;
};

bool readPacs(const std::string &path, std::vector<SPacsRead> &out)
{
	out.clear();
	PMAXLOAD::SLoadedMax lm;
	if (!load(path, lm))
		return false;
	std::vector<INode *> nodes;
	MAXSCENE::pacsPrimitiveNodes(lm.Scene->container(), nodes);
	MAXSCENE::SNodeTMCache cache;
	for (size_t i = 0; i < nodes.size(); ++i)
	{
		SPacsRead read;
		MAXSCENE::SPacsPrimitive primitive;
		read.Name = ucstring(nodes[i]->userName()).toUtf8();
		read.Read = MAXSCENE::pacsPrimitive(*nodes[i], cache, primitive, read.Why);
		read.Stop = primitive.Stop;
		out.push_back(read);
	}
	freeScene(lm);
	return true;
}

} // namespace

TEST_F(CUTMaxShapeCorpus, ThePacsExportStopsOnAPrimitiveWhoseParametersItCannotRead)
{
	CScratchDir scratch("max_shape_build_pacs");
	const std::string source = m_Graphics + CORPUS_PACS;

	// The file as it is: every primitive reads, and the export writes them
	std::vector<SPacsRead> asItIs;
	ASSERT_TRUE(readPacs(source, asItIs));
	ASSERT_EQ(3u, asItIs.size());
	for (size_t i = 0; i < asItIs.size(); ++i)
	{
		EXPECT_TRUE(asItIs[i].Read) << asItIs[i].Name << ": " << asItIs[i].Why;
		EXPECT_EQ(MAXSCENE::SPacsPrimitive::StopNone, asItIs[i].Stop) << asItIs[i].Name;
	}
	{
		std::string output;
		const std::string written = scratch.dir() + "as_it_is.pacs_prim";
		EXPECT_EQ(0, NLUTPIPELINE::runProgram(PMB_PACS_EXPORTER, "\"" + source + "\" \"" + written + "\"", output)) << output;
		EXPECT_TRUE(NLMISC::CFile::fileExists(written)) << output;
	}

	// A copy in which the collision mask of the second primitive is no stored value, as a parameter a controller drives
	// is none: written with the library, the mark of its record that says a value follows taken out
	const std::string copy = scratch.dir() + "unread.max";
	{
		CMaxDocument file;
		std::string err;
		ASSERT_TRUE(file.load(source, err)) << err;
		std::vector<INode *> nodes;
		MAXSCENE::pacsPrimitiveNodes(file.scene()->container(), nodes);
		ASSERT_EQ(3u, nodes.size());
		CNelPacsPrimitive *primitive = dynamic_cast<CNelPacsPrimitive *>(nodes[1]->getReference(1));
		ASSERT_TRUE(primitive != nullptr);
		CParamBlock2 *block = primitive->paramBlock();
		ASSERT_TRUE(block != nullptr);
		const CParamBlock2::SParam *mask = block->findParam((uint16)CNelPacsPrimitive::ParamCollisionMask);
		ASSERT_TRUE(mask && mask->HasConstant && mask->Chunk && mask->PayloadOff > 0);
		mask->Chunk->Value[mask->PayloadOff - 1] &= (uint8)~0x40;
		ASSERT_TRUE(file.saveCopy(copy, err)) << err;
	}

	// The first primitive reads; the second does not, for its parameters (read before its placement), with the reason of
	// the library; the third reads, though the export does not get to it
	std::vector<SPacsRead> unread;
	ASSERT_TRUE(readPacs(copy, unread));
	ASSERT_EQ(3u, unread.size());
	EXPECT_TRUE(unread[0].Read) << unread[0].Why;
	EXPECT_FALSE(unread[1].Read);
	EXPECT_EQ(MAXSCENE::SPacsPrimitive::StopParameters, unread[1].Stop);
	EXPECT_EQ("one of the twelve parameters of the PACS primitive is missing from its parameter block, or is not stored as a value (a controller drives it)",
	    unread[1].Why);
	EXPECT_TRUE(unread[2].Read) << unread[2].Why;
	EXPECT_EQ(asItIs[1].Name, unread[1].Name);

	// The export stops on that node, with the reason the function gives, and writes no primitive of the file
	std::string output;
	const std::string written = scratch.dir() + "unread.pacs_prim";
	EXPECT_EQ(1, NLUTPIPELINE::runProgram(PMB_PACS_EXPORTER, "\"" + copy + "\" \"" + written + "\"", output)) << output;
	EXPECT_NE(std::string::npos, output.find("ERROR: \"" + unread[1].Name + "\": " + unread[1].Why)) << output;
	EXPECT_FALSE(NLMISC::CFile::fileExists(written)) << output;

	// The converter carries no PACS primitive of the file either: it says the reason of the flow and the file, writes the
	// glTF without them, and fails its run as the export does
	const std::string gltfDir = scratch.mkdir("gltf");
	output.clear();
	EXPECT_EQ(1, NLUTPIPELINE::runProgram(PMB_GLTF_CONVERTER, "--db \"" + m_Graphics + "\" \"" + copy + "\" \"" + gltfDir + "\"", output)) << output;
	EXPECT_NE(std::string::npos, output.find("ERROR: \"" + unread[1].Name + "\": " + unread[1].Why)) << output;
	EXPECT_NE(std::string::npos, output.find("ERROR: " + copy + ": the PACS primitives of the file are not in the glTF (the line above says why)\n")) << output;
	const std::vector<uint8> gltf = fileBytes(gltfDir + "unread.gltf");
	ASSERT_FALSE(gltf.empty()) << output;
	EXPECT_EQ(std::string::npos, std::string(gltf.begin(), gltf.end()).find("\"nel_pacs_prim\""));
}

// ---------------------------------------------------------------------------------------------
// The lightmap scene in memory, the light decodes, and the lightmap calculation on it

namespace {

// clang-format off
const char *const s_LightmapFiles[] = {
	"stuff/matis/decors/constructions/ma_acc_ascenseur.max",			// lights through XRef objects
	"stuff/zorai/decors/constructions/zo_cn_mairie.max",				// light exclusion lists
	"stuff/generique/decors/constructions/gen_bt_atelier.max",			// a sun, groups 0 to 2
	"stuff/fyros/decors/constructions/fy_cn_hall_reunion_vitrine/fy_hall_reunion.max", // animated lights
};
// clang-format on

/// The .lmscene the exporter writes for a file (empty when it writes none)
std::vector<uint8> exportedLightmapScene(const std::string &maxPath, const std::string &db, const CScratchDir &scratch,
    const std::string &sub)
{
	const std::string outDir = scratch.mkdir(sub + "/shapes");
	const std::string sceneDir = scratch.mkdir(sub + "/scenes");
	std::string args = "--db \"" + db + "\" --lm-scene \"" + sceneDir + "\" \"" + maxPath + "\" \"" + outDir + "\"";
	EXPECT_EQ(0, NLMISC::launchProgramAndWaitForResult(PMB_SHAPE_EXPORTER, args, false)) << maxPath;
	return fileBytes(sceneDir + NLMISC::toLowerAscii(NLMISC::CFile::getFilenameWithoutExtension(maxPath)) + ".lmscene");
}

/// The scene collected in memory for a file
bool collectedLightmapScene(const std::string &maxPath, NL3D::CLightmapScene &out)
{
	PMAXLOAD::SLoadedMax lm;
	if (!load(maxPath, lm))
		return false;
	bool res = MAXSHAPE::collectLightmapScene(lm, NLMISC::CFile::getFilenameWithoutExtension(maxPath),
	    MAXSHAPE::SLightmapSceneOptions(), out);
	freeScene(lm);
	return res;
}

/// Everything a lightmap result gives, as bytes
std::vector<uint8> lightmapResultBytes(const NL3D::CMeshLightmapper::CReceiverResult &r)
{
	NLMISC::CMemStream s(false);
	uint32 status = (uint32)r.Status;
	std::string name = r.NodeName;
	s.serial(status);
	s.serial(name);
	NL3D::CMesh::CMeshBuild mb = r.MeshBuild;
	mb.serial(s);
	for (size_t i = 0; i < r.Layers.size(); ++i)
	{
		NL3D::CMeshLightmapper::CLayer l = r.Layers[i];
		s.serial(l.Stage);
		s.serial(l.LightGroup);
		s.serial(l.AnimatedLight);
		s.serial(l.TextureName);
		uint32 w = l.Bitmap.getWidth(), h = l.Bitmap.getHeight();
		s.serial(w);
		s.serial(h);
		if (w && h)
			s.serialBuffer(&l.Bitmap.getPixels()[0], w * h * 4);
	}
	return std::vector<uint8>(s.buffer(), s.buffer() + s.length());
}

class CKeepLightmapResults : public NL3D::CMeshLightmapper::IResultSink
{
public:
	std::map<uint32, std::vector<uint8>> Bytes;
	std::map<uint32, NL3D::CMeshLightmapper::TStatus> Status;
	void receiverDone(NL3D::CMeshLightmapper::CReceiverResult &result) override
	{
		Bytes[result.Receiver] = lightmapResultBytes(result);
		Status[result.Receiver] = result.Status;
	}
};

/// The bytes of an object's serial (on a copy: serial is not const)
template <class T>
std::vector<uint8> serialBytes(const T &object)
{
	T copy = object;
	NLMISC::CMemStream s(false);
	copy.serial(s);
	return std::vector<uint8>(s.buffer(), s.buffer() + s.length());
}

void diffTexture(const NL3D::ITexture *a, const NL3D::ITexture *b, const std::string &where, std::vector<std::string> &out)
{
	if (!a || !b)
	{
		if (a != b)
			out.push_back(where + ": one has no texture");
		return;
	}
	if (typeid(*a) != typeid(*b))
	{
		out.push_back(where + ": texture class");
		return;
	}
	if (a->getShareName() != b->getShareName())
		out.push_back(where + ": share name");
	if (a->getUploadFormat() != b->getUploadFormat() || a->getWrapS() != b->getWrapS() || a->getWrapT() != b->getWrapT()
	    || a->getMinFilter() != b->getMinFilter() || a->getMagFilter() != b->getMagFilter())
		out.push_back(where + ": format, wrap or filter");
	if (a->allowDegradation() != b->allowDegradation() || a->supportSharing() != b->supportSharing())
		out.push_back(where + ": degradation or sharing");
	const NL3D::CTextureFile *fa = dynamic_cast<const NL3D::CTextureFile *>(a);
	const NL3D::CTextureFile *fb = dynamic_cast<const NL3D::CTextureFile *>(b);
	if (fa && fb)
	{
		if (fa->getFileName() != fb->getFileName())
			out.push_back(where + ": file name");
		if (fa->getMipMapSkipAtLoad() != fb->getMipMapSkipAtLoad())
			out.push_back(where + ": mipmap skip at load");
		if (fa->getEnlargeCanvasNonPOW2Tex() != fb->getEnlargeCanvasNonPOW2Tex())
			out.push_back(where + ": enlarge canvas");
		if (fa->getUntrustedMaxSize() != fb->getUntrustedMaxSize())
			out.push_back(where + ": untrusted max size");
		if (fa->isInAsyncShareGroup() != fb->isInAsyncShareGroup())
			out.push_back(where + ": async share group");
	}
	const NL3D::CTextureMultiFile *ma = dynamic_cast<const NL3D::CTextureMultiFile *>(a);
	const NL3D::CTextureMultiFile *mb = dynamic_cast<const NL3D::CTextureMultiFile *>(b);
	if (ma && mb)
	{
		if (ma->getNumFileName() != mb->getNumFileName())
			out.push_back(where + ": multi file count");
		else
			for (uint i = 0; i < ma->getNumFileName(); ++i)
				if (ma->getFileName(i) != mb->getFileName(i))
					out.push_back(where + ": multi file name");
	}
}

bool sameMatrix(const NLMISC::CMatrix &a, const NLMISC::CMatrix &b)
{
	float ma[16], mb[16];
	a.get(ma);
	b.get(mb);
	return memcmp(ma, mb, sizeof(ma)) == 0;
}

bool samePixels(const NLMISC::CObjectVector<uint8> &a, const NLMISC::CObjectVector<uint8> &b)
{
	return a.size() == b.size() && (a.size() == 0 || memcmp(a.getPtr(), b.getPtr(), a.size()) == 0);
}

void diffMaterial(const NL3D::CMaterial &a, const NL3D::CMaterial &b, const std::string &where, std::vector<std::string> &out)
{
	if (a.getShader() != b.getShader())
		out.push_back(where + ": shader");
	if (a.getFlags() != b.getFlags())
		out.push_back(where + ": flags");
	if (a.getSrcBlend() != b.getSrcBlend() || a.getDstBlend() != b.getDstBlend() || a.getZFunc() != b.getZFunc() || a.getZBias() != b.getZBias())
		out.push_back(where + ": blend or z");
	if (a.getColor() != b.getColor() || a.getEmissive() != b.getEmissive() || a.getAmbient() != b.getAmbient() || a.getDiffuse() != b.getDiffuse()
	    || a.getSpecular() != b.getSpecular() || a.getShininess() != b.getShininess())
		out.push_back(where + ": colors");
	if (a.getAlphaTestThreshold() != b.getAlphaTestThreshold())
		out.push_back(where + ": alpha test threshold");
	if (a.getStainedGlassWindow() != b.getStainedGlassWindow())
		out.push_back(where + ": stained glass window");
	for (uint i = 0; i < NL3D::IDRV_MAT_MAXTEXTURES; ++i)
	{
		const std::string stage = where + NLMISC::toString(" stage %u", i);
		diffTexture(a.getTexture((uint8)i), b.getTexture((uint8)i), stage, out);
		if (a._TexEnvs[i].EnvPacked != b._TexEnvs[i].EnvPacked || a._TexEnvs[i].ConstantColor != b._TexEnvs[i].ConstantColor)
			out.push_back(stage + ": texture environment");
		// The addressing modes mean something (and are initialized and serialized) only with the flag
		if ((a.getFlags() & NL3D::IDRV_MAT_TEX_ADDR) && a._TexAddrMode[i] != b._TexAddrMode[i])
			out.push_back(stage + ": texture addressing");
		if (a.getTexCoordGenMode(i) != b.getTexCoordGenMode(i))
			out.push_back(stage + ": texture coordinate generation");
		if (a.isUserTexMatEnabled(i) != b.isUserTexMatEnabled(i)
		    || (a.isUserTexMatEnabled(i) && !sameMatrix(a.getUserTexMat(i), b.getUserTexMat(i))))
			out.push_back(stage + ": user texture matrix");
	}
	if (a._LightMaps.size() != b._LightMaps.size() || a._LightMapsMulx2 != b._LightMapsMulx2)
		out.push_back(where + ": lightmaps");
	else
		for (size_t i = 0; i < a._LightMaps.size(); ++i)
		{
			if (a._LightMaps[i].Factor != b._LightMaps[i].Factor || a._LightMaps[i].LMCAmbient != b._LightMaps[i].LMCAmbient
			    || a._LightMaps[i].LMCDiffuse != b._LightMaps[i].LMCDiffuse)
				out.push_back(where + ": lightmap colors");
			diffTexture(a._LightMaps[i].Texture, b._LightMaps[i].Texture, where + " lightmap", out);
		}
}

void diffBaseBuild(const NL3D::CMeshBase::CMeshBaseBuild &a, const NL3D::CMeshBase::CMeshBaseBuild &b, const std::string &where,
    std::vector<std::string> &out)
{
	// Every member but the materials is serialized unconditionally: their bytes tell
	if (serialBytes(a) != serialBytes(b))
		out.push_back(where + ": base build bytes");
	if (a.Materials.size() != b.Materials.size())
	{
		out.push_back(where + ": material count");
		return;
	}
	for (size_t m = 0; m < a.Materials.size(); ++m)
		diffMaterial(a.Materials[m], b.Materials[m], where + NLMISC::toString(" material %u", (uint)m), out);
}

void diffMeshBuild(const NL3D::CMesh::CMeshBuild &a, const NL3D::CMesh::CMeshBuild &b, const std::string &where,
    std::vector<std::string> &out)
{
	// Every member is serialized unconditionally (the vertex program polymorphically)
	if (serialBytes(a) != serialBytes(b))
		out.push_back(where + ": mesh build bytes");
	if ((a.MeshVertexProgram == nullptr) != (b.MeshVertexProgram == nullptr)
	    || (a.MeshVertexProgram && typeid(*a.MeshVertexProgram) != typeid(*b.MeshVertexProgram)))
		out.push_back(where + ": mesh vertex program");
}

/** What a lightmap scene loses through its file: the differences, field by field, between a
 *	scene and the same scene saved and loaded again. Members a serial writes unconditionally
 *	compare by their bytes; the materials, textures and light projectors (whose serials leave
 *	state out or write it on conditions) compare by their fields.
 */
void diffLightmapScenes(const NL3D::CLightmapScene &a, const NL3D::CLightmapScene &b, std::vector<std::string> &out)
{
	if (a.ProjectName != b.ProjectName)
		out.push_back("project name");
	if (a.Lights.size() != b.Lights.size() || a.Occluders.size() != b.Occluders.size() || a.Receivers.size() != b.Receivers.size())
	{
		out.push_back("counts");
		return;
	}
	for (size_t i = 0; i < a.Lights.size(); ++i)
	{
		const NL3D::CLightmapLight &la = a.Lights[i];
		const NL3D::CLightmapLight &lb = b.Lights[i];
		const std::string where = "light " + la.Name;
		if (serialBytes(la) != serialBytes(lb))
			out.push_back(where + ": bytes");
		if (la.ProjBitmap.getWidth() != lb.ProjBitmap.getWidth() || la.ProjBitmap.getHeight() != lb.ProjBitmap.getHeight()
		    || (la.ProjBitmap.getWidth() && (la.ProjBitmap.PixelFormat != lb.ProjBitmap.PixelFormat || !samePixels(la.ProjBitmap.getPixels(0), lb.ProjBitmap.getPixels(0)))))
			out.push_back(where + ": projector");
	}
	for (size_t i = 0; i < a.Occluders.size(); ++i)
	{
		const std::string where = "occluder " + a.Occluders[i].NodeName;
		if (a.Occluders[i].NodeName != b.Occluders[i].NodeName)
			out.push_back(where + ": name");
		diffMeshBuild(a.Occluders[i].MeshBuild, b.Occluders[i].MeshBuild, where, out);
		diffBaseBuild(a.Occluders[i].BaseBuild, b.Occluders[i].BaseBuild, where, out);
	}
	for (size_t i = 0; i < a.Receivers.size(); ++i)
	{
		const NL3D::CLightmapReceiver &ra = a.Receivers[i];
		const NL3D::CLightmapReceiver &rb = b.Receivers[i];
		const std::string where = "receiver " + ra.NodeName;
		if (serialBytes(ra) != serialBytes(rb))
			out.push_back(where + ": bytes");
		diffBaseBuild(ra.BaseBuild, rb.BaseBuild, where, out);
		if (ra.Geoms.size() != rb.Geoms.size())
		{
			out.push_back(where + ": geom count");
			continue;
		}
		for (size_t g = 0; g < ra.Geoms.size(); ++g)
			diffMeshBuild(ra.Geoms[g].MeshBuild, rb.Geoms[g].MeshBuild, where + NLMISC::toString(" geom %u", (uint)g), out);
	}
}

/// The scene as its file gives it back
void saveAndLoad(const NL3D::CLightmapScene &scene, const std::string &path, NL3D::CLightmapScene &out)
{
	NL3D::CLightmapScene copy = scene;
	copy.save(path);
	out = NL3D::CLightmapScene();
	out.load(path);
}

} // namespace

TEST_F(CUTMaxShapeCorpus, LightmapSceneIsWhatTheExporterWrites)
{
	CScratchDir scratch("max_shape_build_lmscene");
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	for (size_t f = 0; f < sizeof(s_LightmapFiles) / sizeof(s_LightmapFiles[0]); ++f)
	{
		SCOPED_TRACE(s_LightmapFiles[f]);
		const std::string maxPath = m_Graphics + s_LightmapFiles[f];
		std::vector<uint8> exported = exportedLightmapScene(maxPath, m_Graphics, scratch, NLMISC::toString("f%u", (uint)f));
		ASSERT_FALSE(exported.empty());
		NL3D::CLightmapScene scene;
		ASSERT_TRUE(collectedLightmapScene(maxPath, scene));
		EXPECT_FALSE(scene.Receivers.empty());
		const std::string saved = scratch.dir() + NLMISC::toString("collected%u.lmscene", (uint)f);
		scene.save(saved);
		EXPECT_TRUE(fileBytes(saved) == exported) << "the collected scene differs from the exported file";
	}

	// A scene without lightmapped receivers gives none (and no file)
	NL3D::CLightmapScene none;
	EXPECT_FALSE(collectedLightmapScene(m_Graphics + CORPUS_STATIC_MESH, none));
	EXPECT_TRUE(none.Receivers.empty() && none.Lights.empty() && none.Occluders.empty());
}

TEST_F(CUTMaxShapeCorpus, SceneLightsDecodeBothWays)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	for (size_t f = 0; f < sizeof(s_LightmapFiles) / sizeof(s_LightmapFiles[0]); ++f)
	{
		SCOPED_TRACE(s_LightmapFiles[f]);
		const std::string maxPath = m_Graphics + s_LightmapFiles[f];
		NL3D::CLightmapScene scene;
		ASSERT_TRUE(collectedLightmapScene(maxPath, scene));
		PMAXLOAD::SLoadedMax lm;
		ASSERT_TRUE(load(maxPath, lm));
		std::vector<MAXSHAPE::SSceneLight> lights;
		MAXSHAPE::listSceneLights(lm, lights);
		// The lightmap decodes are the lightmap scene's lights, in its order
		std::vector<const MAXSHAPE::SSceneLight *> lightmapped;
		uint realtime = 0;
		for (size_t i = 0; i < lights.size(); ++i)
		{
			EXPECT_FALSE(lights[i].Name.empty());
			EXPECT_EQ(SCENELIB::nodeName(*lights[i].Node), lights[i].Name);
			if (lights[i].Lightmap)
				lightmapped.push_back(&lights[i]);
			if (lights[i].Realtime)
			{
				++realtime;
				// Both decodes read the light's position from the same node matrix
				if (lights[i].Lightmap)
					EXPECT_TRUE(lights[i].RealtimeLight.getPosition() == lights[i].LightmapLight.Position) << lights[i].Name;
				EXPECT_EQ(lights[i].LightmapLight.LightGroup, lights[i].RealtimeLight.LightGroup) << lights[i].Name;
				EXPECT_EQ(lights[i].LightmapLight.AnimatedLight, lights[i].RealtimeLight.AnimatedLight) << lights[i].Name;
			}
			if (lights[i].Sun)
				EXPECT_EQ(NL3D::CLightmapLight::LightDir, lights[i].LightmapLight.Type) << lights[i].Name;
		}
		ASSERT_EQ(scene.Lights.size(), lightmapped.size());
		for (size_t i = 0; i < lightmapped.size(); ++i)
		{
			const NL3D::CLightmapLight &a = scene.Lights[i], &b = lightmapped[i]->LightmapLight;
			EXPECT_EQ(a.Name, b.Name);
			EXPECT_EQ(a.LightGroup, b.LightGroup);
			EXPECT_EQ(a.AnimatedLight, b.AnimatedLight);
			EXPECT_EQ((int)a.Type, (int)b.Type);
			EXPECT_TRUE(a.Position == b.Position) << a.Name;
		}
		EXPECT_GT(realtime, 0u);
		freeScene(lm);
	}
}

namespace {

/// The lightmap decode of the light node of a name, with the nodes of the scene by their handles as the export maps them
/// (plus the extra entries given)
bool decodeSceneLight(PMAXLOAD::SLoadedMax &lm, const std::string &lightName, const std::map<uint32, std::string> &extra,
    NL3D::CLightmapLight &light, LMSCENE::SLightExclusionNotes &notes)
{
	MAXSHAPE::SSceneNodes nodes;
	MAXSHAPE::collectSceneNodes(lm.Scene->container(), nodes);
	std::map<uint32, std::string> nodeByHandle = extra;
	PIPELINE::MAX::BUILTIN::INode *found = nullptr;
	for (size_t i = 0; i < nodes.AllNodes.size(); ++i)
	{
		PIPELINE::MAX::BUILTIN::CNodeImpl *n = dynamic_cast<PIPELINE::MAX::BUILTIN::CNodeImpl *>(nodes.AllNodes[i]);
		uint32 h;
		if (n && LMSCENE::nodeHandle(n, h))
			nodeByHandle[h] = SCENELIB::nodeName(*n);
		if (SCENELIB::nodeName(*nodes.AllNodes[i]) == lightName)
			found = nodes.AllNodes[i];
	}
	if (!found)
		return false;
	SCENELIB::SNodeTMCache tmCache;
	tmCache.SceneRoot = nullptr;
	return LMSCENE::convertLightmapLight(light, *found, tmCache, nodeByHandle, &notes);
}

} // namespace

// The exclusion list of the light of an XRef object was saved with the light in the XRef's file and names nodes of that
// file by their handles there: it is not read against the handles of the exported scene, it excludes nothing, and the
// export says what it names in a note. A list of a light of the file itself names nodes of the scene.
TEST_F(CUTMaxShapeCorpus, TheExclusionListOfTheLightOfAnXRefNamesNodesOfItsOwnFile)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	const std::string village = m_Graphics + "landscape/ligo/desert/max/zonematerial-desert-nb01.max";
	const std::string light = "Omni_applique_murale_module_nb01";
	{
		PMAXLOAD::SLoadedMax lm;
		ASSERT_TRUE(load(village, lm));
		// the light of fy_cn_module.max excludes FY_CN_module there, its node of handle 24; no node of the village has that
		// handle, so one is given here: the list would name it if it were read against the handles of the village
		std::map<uint32, std::string> extra;
		extra[24] = "a node of the village";
		NL3D::CLightmapLight decoded;
		LMSCENE::SLightExclusionNotes notes;
		ASSERT_TRUE(decodeSceneLight(lm, light, extra, decoded, notes));
		EXPECT_TRUE(decoded.setExclusion.empty()) << *decoded.setExclusion.begin();
		EXPECT_TRUE(notes.FromXRef);
		EXPECT_EQ("Omni_applique_murale", notes.XRefObject);
		EXPECT_EQ("fy_cn_module.max", NLMISC::toLowerAscii(NLMISC::CFile::getFilename(NLMISC::CPath::standardizePath(notes.XRefFile, false))));
		ASSERT_EQ(1u, notes.XRefNames.size());
		EXPECT_EQ("FY_CN_module", notes.XRefNames[0]);
		EXPECT_TRUE(notes.Unresolved.empty());
		freeScene(lm);
	}
	{
		// a list of a light of the file: the names of the nodes of the scene
		PMAXLOAD::SLoadedMax lm;
		ASSERT_TRUE(load(m_Graphics + "stuff/zorai/decors/constructions/zo_cn_mairie.max", lm));
		NL3D::CLightmapLight decoded;
		LMSCENE::SLightExclusionNotes notes;
		ASSERT_TRUE(decodeSceneLight(lm, "zo_mairie_omniamb", std::map<uint32, std::string>(), decoded, notes));
		EXPECT_FALSE(decoded.setExclusion.empty());
		EXPECT_FALSE(notes.FromXRef);
		EXPECT_TRUE(notes.Unresolved.empty());
		freeScene(lm);
	}
	// the export: a note on the light, no warning
	CScratchDir scratch("max_shape_build_xref_light_exclusions");
	const std::string outDir = scratch.mkdir("shapes");
	const std::string sceneDir = scratch.mkdir("scenes");
	std::string output;
	ASSERT_EQ(0, NLUTPIPELINE::runProgram(PMB_SHAPE_EXPORTER, "--db \"" + m_Graphics + "\" --lm-scene \"" + sceneDir + "\" \"" + village + "\" \"" + outDir + "\"", output))
	    << output;
	EXPECT_NE(std::string::npos, output.find("NOTE: light '" + light + "' in " + village + " is the light 'Omni_applique_murale' of ")) << output;
	EXPECT_NE(std::string::npos, output.find("its exclusion list holds the handles of nodes of that file (FY_CN_module), not of nodes of this scene")) << output;
	EXPECT_EQ(std::string::npos, output.find("exclusion handle")) << output;
	EXPECT_EQ(std::string::npos, output.find("WARNING: light")) << output;
}

TEST_F(CUTMaxShapeCorpus, LightmapsDoNotDependOnReceiverOrderOrThreads)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	const std::string maxPath = m_Graphics + "stuff/zorai/decors/constructions/zo_cn_mairie.max";
	NL3D::CLightmapScene collected;
	ASSERT_TRUE(collectedLightmapScene(maxPath, collected));
	const uint32 n = (uint32)collected.Receivers.size();
	ASSERT_GT(n, 2u);
	NL3D::CMeshLightmapper::COptions options;
	options.bShadow = true;

	std::map<uint32, std::vector<uint8>> runs[3];
	for (uint run = 0; run < 3; ++run)
	{
		NL3D::CLightmapScene scene = collected;
		NL3D::CLightmapContext context;
		context.swapScene(scene);
		context.setOptions(options);
		context.setThreadCount(run == 1 ? 3 : 1);
		ASSERT_TRUE(context.prepare());
		std::vector<uint32> order;
		for (uint32 i = 0; i < n; ++i)
			order.push_back(run == 2 ? n - 1 - i : i);
		CKeepLightmapResults keep;
		ASSERT_TRUE(context.calculate(order, keep));
		uint lit = 0;
		for (std::map<uint32, NL3D::CMeshLightmapper::TStatus>::const_iterator it = keep.Status.begin(); it != keep.Status.end(); ++it)
			lit += it->second == NL3D::CMeshLightmapper::StatusLit ? 1 : 0;
		EXPECT_GT(lit, 0u);
		runs[run].swap(keep.Bytes);
	}
	EXPECT_TRUE(runs[0] == runs[1]) << "one thread and three differ";
	EXPECT_TRUE(runs[0] == runs[2]) << "the receiver order changes the results";
}

namespace {

/// A file with a lightmapped multi-LOD shape: ZO_exterieur_immeuble_nb_05, whose two levels have LightMap materials
const char *const s_LightmapMultiLodFile = "landscape/ligo/jungle/max/zonematerial-jungle-village_nb_05.max";
const char *const s_LightmapMultiLodNode = "ZO_exterieur_immeuble_nb_05";

}

// The lightmap scene of a multi-LOD shape has a geometry for each slot of the shape the export builds, in its order, each of
// the node of the slot and with the shadow flags of that node (the export plugin lightmapped each slot so)
TEST_F(CUTMaxShapeCorpus, TheLightmapSceneHasEachLevelOfAMultiLodShape)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	const std::string maxPath = m_Graphics + s_LightmapMultiLodFile;
	NL3D::CLightmapScene scene;
	ASSERT_TRUE(collectedLightmapScene(maxPath, scene));
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(maxPath, lm));
	MAXSHAPE::SSceneShapes shapes;
	MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), shapes);
	const uint32 castShadow = 0x00000200, rcvShadow = 0x00000400; // the rendering-control flags of a node
	uint multi = 0;
	for (size_t r = 0; r < scene.Receivers.size(); ++r)
	{
		const NL3D::CLightmapReceiver &recv = scene.Receivers[r];
		if (!recv.MultiLod)
			continue;
		++multi;
		SCOPED_TRACE(recv.NodeName);
		EXPECT_EQ(std::string(s_LightmapMultiLodNode), recv.NodeName);
		const MAXSHAPE::SBuiltShape *built = nullptr;
		for (size_t s = 0; s < shapes.Shapes.size(); ++s)
		{
			if (shapes.Shapes[s].Node && SCENELIB::nodeName(*shapes.Shapes[s].Node) == recv.NodeName)
				built = &shapes.Shapes[s];
		}
		ASSERT_TRUE(built);
		ASSERT_EQ(MAXSHAPE::ShapeMultiLod, built->Class);
		ASSERT_EQ(built->LodSlots.size(), recv.Geoms.size());
		for (size_t g = 0; g < recv.Geoms.size(); ++g)
		{
			EXPECT_EQ(SCENELIB::nodeName(*built->LodSlots[g]), recv.Geoms[g].NodeName) << g;
			uint32 flags = 0;
			CNodeImpl *node = dynamic_cast<CNodeImpl *>(built->LodSlots[g]);
			if (!node || !node->renderFlags(flags))
				flags = castShadow | rcvShadow;
			EXPECT_EQ((flags & castShadow) != 0, recv.Geoms[g].CastShadows) << g;
			EXPECT_EQ((flags & rcvShadow) != 0, recv.Geoms[g].RcvShadows) << g;
		}
	}
	EXPECT_EQ(1u, multi);
	freeScene(lm);
}

// Each level of that shape is lightmapped on its own, its lightmaps named after the node of its slot, as the export plugin
// lightmapped them (its export has two lightmaps of each level: z_zo_exterieur_immeuble_nb_05_0 and _1,
// z_zo_exterieur_immeuble_lod_nb_05_0 and _1)
TEST_F(CUTMaxShapeCorpus, EachLevelOfALightmappedMultiLodShapeIsLit)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	NL3D::CLightmapScene scene;
	ASSERT_TRUE(collectedLightmapScene(m_Graphics + s_LightmapMultiLodFile, scene));
	uint32 receiver = 0;
	while (receiver < scene.Receivers.size() && scene.Receivers[receiver].NodeName != s_LightmapMultiLodNode)
		++receiver;
	ASSERT_LT(receiver, (uint32)scene.Receivers.size());
	NL3D::CLightmapContext context;
	context.swapScene(scene);
	NL3D::CMeshLightmapper::COptions options;
	options.bShadow = true;
	context.setOptions(options);
	ASSERT_TRUE(context.prepare());
	NL3D::CMeshLightmapper::CReceiverResult result;
	context.calculate(receiver, result);
	ASSERT_EQ(NL3D::CMeshLightmapper::StatusLit, result.Status) << result.Error;
	ASSERT_EQ(2u, result.Levels.size());
	const NL3D::CLightmapReceiver &recv = context.scene().Receivers[receiver];
	for (uint32 l = 0; l < 2; ++l)
	{
		SCOPED_TRACE(l);
		const NL3D::CMeshLightmapper::CLevelResult &level = result.Levels[l];
		EXPECT_EQ(recv.Geoms[l].NodeName, level.NodeName);
		EXPECT_EQ(NL3D::CMeshLightmapper::StatusLit, level.Status);
		ASSERT_EQ(2u, level.Layers.size());
		for (uint32 k = 0; k < level.Layers.size(); ++k)
			EXPECT_EQ(NLMISC::toString("z_%s_%u.tga", NLMISC::toLowerAscii(level.NodeName).c_str(), k), level.Layers[k].TextureName);
	}
	EXPECT_EQ(std::string("ZO_exterieur_immeuble_lod_nb_05"), result.Levels[1].NodeName);
}

TEST_F(CUTMaxShapeCorpus, LightmapSceneLoadsBackAsCollected)
{
	CScratchDir scratch("max_shape_build_lmscene_back");
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	std::vector<std::string> files(s_LightmapFiles, s_LightmapFiles + sizeof(s_LightmapFiles) / sizeof(s_LightmapFiles[0]));
	files.push_back("stuff/tryker/decors/constructions/villagec/villagec.max"); // stained glass windows
	const char *list = getenv("NEL_LM_SCENE_LIST"); // the files of a corpus survey instead, one per line
	if (list)
	{
		files.clear();
		FILE *f = fopen(list, "r");
		ASSERT_TRUE(f != nullptr);
		char buffer[1024];
		while (fgets(buffer, sizeof(buffer), f))
		{
			std::string line(buffer);
			while (!line.empty() && (line.back() == '\n' || line.back() == '\r' || line.back() == ' '))
				line.pop_back();
			if (!line.empty())
				files.push_back(line);
		}
		fclose(f);
	}
	uint stained = 0;
	for (size_t f = 0; f < files.size(); ++f)
	{
		SCOPED_TRACE(files[f]);
		NL3D::CLightmapScene collected;
		ASSERT_TRUE(collectedLightmapScene(m_Graphics + files[f], collected));
		NL3D::CLightmapScene loaded;
		saveAndLoad(collected, scratch.dir() + "back.lmscene", loaded);
		std::vector<std::string> diffs;
		diffLightmapScenes(collected, loaded, diffs);
		// Every difference by its kind (the text after the object), with the first object
		std::map<std::string, std::pair<uint, std::string>> kinds;
		for (size_t i = 0; i < diffs.size(); ++i)
		{
			const std::string::size_type colon = diffs[i].rfind(": ");
			std::pair<uint, std::string> &k = kinds[colon == std::string::npos ? diffs[i] : diffs[i].substr(colon + 2)];
			if (k.first++ == 0)
				k.second = diffs[i];
		}
		std::string text;
		for (std::map<std::string, std::pair<uint, std::string>>::const_iterator it = kinds.begin(); it != kinds.end(); ++it)
			text += NLMISC::toString("%u x %s (first: %s)\n", it->second.first, it->first.c_str(), it->second.second.c_str());
		EXPECT_TRUE(diffs.empty()) << diffs.size() << " differences:\n"
		                           << text;
		for (size_t i = 0; i < collected.Occluders.size(); ++i)
			for (size_t m = 0; m < collected.Occluders[i].BaseBuild.Materials.size(); ++m)
				stained += collected.Occluders[i].BaseBuild.Materials[m].getStainedGlassWindow() ? 1 : 0;
	}
	if (!list)
		EXPECT_GT(stained, 0u) << "no stained glass window in the files: the test lost its point";
}

// ---------------------------------------------------------------------------------------------
// Probe of one file for the corpus survey (NEL_SHAPE_PROBE_FILE; skipped otherwise)

namespace {

void out(const std::string &line)
{
	fputs(line.c_str(), stdout);
	fputs("\n", stdout);
	fflush(stdout);
}

std::string utf16Raw(CStorageRaw *raw)
{
	ucstring us;
	us.resize(raw->Value.size() / 2);
	if (!us.empty())
		memcpy(&us[0], nlVectorData(raw->Value), us.size() * 2);
	std::string s = us.toUtf8();
	while (!s.empty() && s[s.size() - 1] == '\0')
		s.resize(s.size() - 1);
	return s;
}

// The file path of a BitmapTex: the PBBitmap value's trailing 0x0003 container, child 1 (as the material build reads it)
bool bitmapTexPath(CSceneClass *bmtex, std::string &path)
{
	CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(bmtex);
	for (uint i = 0; rm && i < rm->nbReferences(); ++i)
	{
		CSceneClass *r = dynamic_cast<CSceneClass *>(rm->getReference(i));
		if (!r || r->classDesc()->superClassId() != SCENELIB::SCLASS_PBLOCK2)
			continue;
		const CStorageContainer::TStorageObjectContainer &orphans = r->orphanedChunks();
		for (CStorageContainer::TStorageObjectConstIt it = orphans.begin(); it != orphans.end(); ++it)
		{
			if (it->first != 0x0003)
				continue;
			CStorageContainer *c = dynamic_cast<CStorageContainer *>(it->second);
			if (!c)
				continue;
			uint idx = 0;
			for (CStorageContainer::TStorageObjectConstIt jt = c->chunks().begin(); jt != c->chunks().end(); ++jt, ++idx)
			{
				if (idx != 1)
					continue;
				CStorageRaw *raw = dynamic_cast<CStorageRaw *>(jt->second);
				if (!raw)
					return false;
				path = utf16Raw(raw);
				return !path.empty();
			}
		}
	}
	return false;
}

// The texture strings of a NeL material: every BitmapTex path and NeL Multi Bitmap string it reaches
void textureStrings(CSceneClass *obj, std::set<CSceneClass *> &visited, std::vector<std::string> &strings, uint depth)
{
	if (!obj || depth > 12 || !visited.insert(obj).second)
		return;
	if (dynamic_cast<INode *>(obj))
		return;
	const NLMISC::CClassId cid = obj->classDesc()->classId();
	if (cid == SCENELIB::CLASSID_NEL_BMTEX)
	{
		// Its own string parameters bitmap1FileName..bitmap8FileName; the delegate BitmapTex is not exported
		std::vector<SCENELIB::SPB2Block> blocks;
		SCENELIB::readObjectPB2Blocks(obj, blocks);
		for (uint b = 0; b < blocks.size(); ++b)
		{
			const SCENELIB::SPB2Param *p0 = SCENELIB::findPB2Param(blocks, b, 0);
			if (!p0 || (p0->Type & 0x07ff) != SCENELIB::PB2_STRING)
				continue;
			for (uint k = 0; k < 8; ++k)
			{
				const SCENELIB::SPB2Param *p = SCENELIB::findPB2Param(blocks, b, (uint16)k);
				if (p && p->HasConstant && !std::string(p->S.c_str()).empty())
					strings.push_back(p->S.c_str());
			}
			break;
		}
		return;
	}
	if (cid == SCENELIB::CLASSID_BMTEX)
	{
		std::string path;
		if (bitmapTexPath(obj, path))
			strings.push_back(path);
		else
			strings.push_back(std::string());
		return;
	}
	CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(obj);
	for (uint i = 0; rm && i < rm->nbReferences(); ++i)
		textureStrings(dynamic_cast<CSceneClass *>(rm->getReference(i)), visited, strings, depth + 1);
}

std::string tabSafe(const std::string &s)
{
	std::string r = s;
	for (size_t i = 0; i < r.size(); ++i)
		if (r[i] == '\t' || r[i] == '\n' || r[i] == '\r')
			r[i] = ' ';
	return r;
}

void printShapes(const char *mode, const MAXSHAPE::SSceneShapes &shapes)
{
	for (size_t i = 0; i < shapes.Shapes.size(); ++i)
	{
		const MAXSHAPE::SBuiltShape &s = shapes.Shapes[i];
		uint multi = 0, dropped = 0, nomat = 0;
		for (size_t k = 0; k < s.Materials.size(); ++k)
		{
			if (s.Materials[k].MultiMaterial)
				++multi;
			if (s.Materials[k].ShapeMaterial < 0)
				++dropped;
			if (!s.Materials[k].SceneMaterial)
				++nomat;
		}
		std::vector<std::string> problems = checkShape(s);
		out(NLMISC::toString("SHAPE\t%s\t%s\t%s\t%d\t%u\t%u\t%u\t%u\t%d\t%u", mode, tabSafe(s.NodeName).c_str(),
		    MAXSHAPE::shapeClassName(s.Class), s.Skinned ? 1 : 0, (uint)s.Materials.size(), multi, dropped, nomat,
		    s.HasDefaultAnimation ? 1 : 0, (uint)problems.size()));
		for (size_t p = 0; p < problems.size(); ++p)
			out(NLMISC::toString("PROBLEM\t%s\t%s", mode, tabSafe(problems[p]).c_str()));
	}
	for (size_t i = 0; i < shapes.Skipped.size(); ++i)
		out(NLMISC::toString("SKIP\t%s\t%s\t%s", mode, tabSafe(shapes.Skipped[i].NodeName).c_str(), shapes.Skipped[i].Reason.c_str()));
}

} // namespace

TEST(CUTMaxShapeProbe, File)
{
	std::string file = envString("NEL_SHAPE_PROBE_FILE");
	if (file.empty())
		GTEST_SKIP() << "probe mode: run by pipeline_max_corpus_test/shape_build_survey.py with NEL_SHAPE_PROBE_FILE";
	std::string graphics = envString("NEL_GRAPHICS_DIR");
	ASSERT_FALSE(graphics.empty()) << "the probe needs NEL_GRAPHICS_DIR";
	graphics = NLMISC::CPath::standardizePath(graphics, true);
	MAXSHAPE::setDatabaseRoot(graphics);

	PMAXLOAD::SLoadedMax lm;
	if (!load(file, lm))
	{
		out("LOAD\tfail");
		return;
	}
	out("LOAD\tok");

	// Texture strings of the NeL materials, through the path rules of the project
	{
		NLPIPELINE::CAssetPaths paths;
		std::string error;
		std::string root = NLPIPELINE::CAssetPaths::findProjectRoot(graphics);
		bool ok = root.empty() ? paths.initFromGraphicsFolder(graphics, error) : paths.initFromRoot(root, error);
		ASSERT_TRUE(ok) << error;
		std::vector<std::string> folders;
		if (NLPIPELINE::CProjectConfig::init(graphics + "nel.cfg", (NLPIPELINE::CProjectConfig::Flags)0, true))
			NLPIPELINE::CProjectConfig::getDatabaseTextureSearchPaths(folders);
		NLPIPELINE::CProjectConfig::release();
		paths.setTextureFolders(folders);
		CSceneClassContainer *ssc = lm.Scene->container();
		std::set<std::string> seen;
		for (CStorageContainer::TStorageObjectConstIt it = ssc->chunks().begin(); it != ssc->chunks().end(); ++it)
		{
			CSceneClass *sc = dynamic_cast<CSceneClass *>(it->second);
			if (!sc || sc->classDesc()->classId() != SCENELIB::CLASSID_NEL_MTL)
				continue;
			std::set<CSceneClass *> visited;
			std::vector<std::string> strings;
			textureStrings(sc, visited, strings, 0);
			for (size_t i = 0; i < strings.size(); ++i)
			{
				if (!seen.insert(strings[i]).second)
					continue;
				NLPIPELINE::CAssetPathResult r = paths.resolveTexture(strings[i]);
				out(NLMISC::toString("TEX\t%s\t%s\t%s\t%s\t%s", NLPIPELINE::CAssetPathResult::ruleName(r.Rule),
				    NLPIPELINE::CAssetPathResult::failureName(r.Failure), NLPIPELINE::CAssetPathResult::failureName(r.PathFailure),
				    NLPIPELINE::CAssetPathResult::ruleName(r.PathRule), tabSafe(strings[i]).c_str()));
			}
		}
		uint xrefs = 0;
		for (CStorageContainer::TStorageObjectConstIt it = ssc->chunks().begin(); it != ssc->chunks().end(); ++it)
		{
			CSceneClass *sc = dynamic_cast<CSceneClass *>(it->second);
			if (sc && sc->classDesc()->classId().a() == 0x92aab38c)
				++xrefs;
		}
		out(NLMISC::toString("XREFOBJ\t%u", xrefs));
	}
	if (!envString("NEL_SHAPE_PROBE_TEXTURES_ONLY").empty())
	{
		freeScene(lm);
		out("PROBE\tdone");
		return;
	}

	// The exporter's selection, then every geometry node rigid without lightmaps (the editor's view)
	out("BUILD\texport\tstart");
	MAXSHAPE::SSceneShapes shapes;
	MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), shapes);
	printShapes("export", shapes);
	{
		std::vector<std::string> cached;
		PMAXLOAD::cachedFiles(cached);
		out(NLMISC::toString("CACHED\t%u", (uint)cached.size()));
	}
	out("BUILD\texport\tdone");
	out("BUILD\tviewer\tstart");
	MAXSHAPE::SSceneBuildOptions viewer;
	viewer.AllGeometryNodes = true;
	viewer.SkinnedRigid = true;
	viewer.ExportLighting = false;
	MAXSHAPE::SSceneShapes all;
	MAXSHAPE::buildSceneShapes(lm, viewer, all);
	printShapes("viewer", all);
	out("BUILD\tviewer\tdone");
	freeScene(lm);
	out("PROBE\tdone");
}

// ---------------------------------------------------------------------------------------------
// The children of a node and a name several of them have

namespace {

// A node of no file, named at its making: the node classes of a file link themselves to their parent when they read
// their parent chunk; this one is linked by the test
class CNamedNode : public PIPELINE::MAX::BUILTIN::INode
{
public:
	explicit CNamedNode(const char *name)
	    : INode(nullptr)
	    , m_Name(name)
	{
	}
	const ucstring &userName() const override { return m_Name; }

private:
	ucstring m_Name;
};

// The children of a node as the node gives them
std::vector<PIPELINE::MAX::BUILTIN::INode *> childrenOf(const PIPELINE::MAX::BUILTIN::INode &node)
{
	return std::vector<PIPELINE::MAX::BUILTIN::INode *>(node.children().begin(), node.children().end());
}

} // namespace

// The children of a node are in the order they were linked in, the order of the file, whatever the addresses the
// allocator gave the nodes: the same two children made at a lower and at a higher address, in both arrangements, give
// the same children and the same nodes for their name
TEST(CUTMaxShapeBuild, TheChildrenOfANodeAreInTheOrderTheyWereLinkedWhateverTheirAddresses)
{
	using PIPELINE::MAX::BUILTIN::INode;
	for (int arrangement = 0; arrangement < 2; ++arrangement)
	{
		SCOPED_TRACE(arrangement ? "the first child at the higher address" : "the first child at the lower address");
		alignas(CNamedNode) unsigned char storage[2 * sizeof(CNamedNode)];
		unsigned char *firstAt = storage + (arrangement ? sizeof(CNamedNode) : 0);
		unsigned char *secondAt = storage + (arrangement ? 0 : sizeof(CNamedNode));
		CNamedNode parent("Scene Root");
		CNamedNode *first = new (firstAt) CNamedNode("Bip01");
		CNamedNode *second = new (secondAt) CNamedNode("BIP01");
		ASSERT_EQ(arrangement == 1, (void *)second < (void *)first);
		parent.addChild(first);
		parent.addChild(second);

		std::vector<INode *> children = childrenOf(parent);
		ASSERT_EQ(2u, children.size());
		EXPECT_EQ(first, children[0]);
		EXPECT_EQ(second, children[1]);
		// a name two children have, the case of the letters aside: both, in that order
		std::vector<INode *> found;
		parent.findChildren(ucstring("bip01"), found);
		ASSERT_EQ(2u, found.size());
		EXPECT_EQ(first, found[0]);
		EXPECT_EQ(second, found[1]);
		parent.findChildren(ucstring("Bip02"), found);
		EXPECT_TRUE(found.empty());
		// a node linked again is a child once, in its place; one unlinked leaves the others in their order
		parent.addChild(first);
		children = childrenOf(parent);
		ASSERT_EQ(2u, children.size());
		EXPECT_EQ(first, children[0]);
		parent.removeChild(first);
		children = childrenOf(parent);
		ASSERT_EQ(1u, children.size());
		EXPECT_EQ(second, children[0]);

		parent.removeChild(second);
		second->~CNamedNode();
		first->~CNamedNode();
	}
}

// The root of a skeleton is the one node named Bip01 at any depth of the scene (an animated skeleton can be attached
// under a mount); two nodes of the name, at different depths, are refused
TEST(CUTMaxShapeBuild, TheRootOfASkeletonIsTheOneNodeNamedBip01AtAnyDepth)
{
	using PIPELINE::MAX::BUILTIN::INode;
	CNamedNode scene("Scene Root"), mount("Mount"), saddle("Saddle"), bip01("Bip01"), pelvis("Bip01 Pelvis"), second("BIP01");
	std::vector<INode *> found;
	EXPECT_EQ(PMAX_RIG::SkeletonRootNone, PMAX_RIG::findSkeletonRoot(&scene, found));
	EXPECT_TRUE(found.empty());

	// a skeleton under a saddle under a mount
	scene.addChild(&mount);
	mount.addChild(&saddle);
	saddle.addChild(&bip01);
	bip01.addChild(&pelvis);
	EXPECT_EQ(PMAX_RIG::SkeletonRootFound, PMAX_RIG::findSkeletonRoot(&scene, found));
	ASSERT_EQ(1u, found.size());
	EXPECT_EQ(&bip01, found[0]);

	// a second node of the name, the case of the letters aside, at the top of the scene: both, and no root
	scene.addChild(&second);
	EXPECT_EQ(PMAX_RIG::SkeletonRootSeveral, PMAX_RIG::findSkeletonRoot(&scene, found));
	ASSERT_EQ(2u, found.size());
	EXPECT_EQ(&bip01, found[0]);
	EXPECT_EQ(&second, found[1]);

	scene.removeChild(&second);
	bip01.removeChild(&pelvis);
	saddle.removeChild(&bip01);
	mount.removeChild(&saddle);
	scene.removeChild(&mount);
}

// A work file of the graphics folder with two skeletons whose roots are both named Bip01, at the top of the scene: the
// two are found in the order of the file, and they are no root of a skeleton or of an animation, the reason naming them
TEST_F(CUTMaxShapeCorpus, TwoNodesNamedBip01AreNoRootOfASkeleton)
{
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(m_Graphics + CORPUS_TWO_BIP01, lm));
	PIPELINE::MAX::CSceneClassContainer *ssc = lm.Scene->container();
	std::vector<PIPELINE::MAX::BUILTIN::INode *> top;
	ssc->scene()->rootNode()->findChildren(ucstring("Bip01"), top);
	ASSERT_EQ(2u, top.size());
	uint32 a = 0, b = 0;
	ASSERT_TRUE(ssc->findStorageIndex(top[0], a));
	ASSERT_TRUE(ssc->findStorageIndex(top[1], b));
	EXPECT_EQ(1966u, a);
	EXPECT_EQ(2872u, b);

	PIPELINE::MAX::BUILTIN::INode *root = nullptr;
	std::string why;
	EXPECT_EQ(PMAX_RIG::SkeletonRootSeveral, PMAX_RIG::findSkeletonRoot(ssc, root, why));
	EXPECT_TRUE(root == nullptr);
	EXPECT_NE(std::string::npos, why.find("2 nodes are named Bip01 (the objects 1966 and 2872 of the file)")) << why;
	freeScene(lm);
}

// A file with one Bip01, at the top of the scene: it is the root
TEST_F(CUTMaxShapeCorpus, OneNodeNamedBip01IsTheRootOfTheSkeleton)
{
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(m_Graphics + CORPUS_SKINNED, lm));
	PIPELINE::MAX::CSceneClassContainer *ssc = lm.Scene->container();
	PIPELINE::MAX::BUILTIN::INode *root = nullptr;
	std::string why;
	ASSERT_EQ(PMAX_RIG::SkeletonRootFound, PMAX_RIG::findSkeletonRoot(ssc, root, why)) << why;
	ASSERT_TRUE(root != nullptr);
	EXPECT_TRUE(root->parent() == ssc->scene()->rootNode());
	EXPECT_TRUE(why.empty());
	freeScene(lm);
}

namespace {

// The largest difference between the entries of two matrices (the columns I, J, K and the position)
float matrixDistance(const NLMISC::CMatrix &a, const NLMISC::CMatrix &b)
{
	const NLMISC::CVector d[4] = { a.getI() - b.getI(), a.getJ() - b.getJ(), a.getK() - b.getK(), a.getPos() - b.getPos() };
	float worst = 0.f;
	for (int i = 0; i < 4; ++i)
		worst = std::max(worst, std::max(std::fabs(d[i].x), std::max(std::fabs(d[i].y), std::fabs(d[i].z))));
	return worst;
}

// The world matrix of a node, the node's matrix the reference takes from the modelling program
NLMISC::CMatrix nodeWorld(PIPELINE::MAX::BUILTIN::INode *node, MAXSCENE::SNodeTMCache &cache)
{
	NLMISC::CMatrix m;
	MAXSCENE::convertMatrix(m, MAXSCENE::getNodeTM(node, cache));
	return m;
}

// The skeleton the skeleton export writes from a root: the walk of a biped file or of another, from the matrix of the
// root's parent
std::vector<PMAX_RIG::Bone> walkedSkeleton(PIPELINE::MAX::BUILTIN::INode *root, PIPELINE::MAX::CSceneClassContainer *ssc, bool biped)
{
	const NLMISC::CMatrix parentWorld = PMAX_RIG::skeletonParentWorld(root, ssc, biped);
	PMAX_RIG::clearRigState();
	std::vector<PMAX_RIG::Bone> bones;
	std::set<std::string> nameSet;
	if (biped)
	{
		PMAX_RIG::walkNode(root, -1, parentWorld, ssc, bones, nameSet);
		PMAX_RIG::patchFootstepsGround(bones);
	}
	else
	{
		PMAX_RIG::walkNodeMax(root, -1, parentWorld, ssc, bones, nameSet);
	}
	PMAX_RIG::clearRigState();
	return bones;
}

// The first node at the top of the scene, in the order of the file, beside the given one, whose world matrix is turned
// and moved
PIPELINE::MAX::BUILTIN::CNodeImpl *movedTopNode(PIPELINE::MAX::CSceneClassContainer *ssc, PIPELINE::MAX::BUILTIN::INode *beside, MAXSCENE::SNodeTMCache &cache)
{
	const std::vector<NLMISC::CRefPtr<PIPELINE::MAX::BUILTIN::INode>> &top = ssc->scene()->rootNode()->children();
	for (size_t i = 0; i < top.size(); ++i)
	{
		PIPELINE::MAX::BUILTIN::CNodeImpl *node = dynamic_cast<PIPELINE::MAX::BUILTIN::CNodeImpl *>((PIPELINE::MAX::BUILTIN::INode *)top[i]);
		if (!node || node == beside)
			continue;
		const NLMISC::CMatrix world = nodeWorld(node, cache);
		if (world.getPos().norm() > 0.05f && std::fabs(world.getRot().w) < 0.999f)
			return node;
	}
	return nullptr;
}

} // namespace

// A skeleton under a node that is turned and moved: the file of the level of detail of a character without a biped,
// whose Bip01 is under Box19, against the same skeleton made by linking Bip01 at the top of the scene. The reference
// binds every bone at its world matrix, the root's included (CExportNel::buildSkeleton,
// plugin_max/nel_mesh_lib/export_skinning.cpp: the inverse of the node's matrix), and the root keeps a zero position and no
// rotation whatever its parent: so every bone has the same fields in both, and its world matrix under Box19 is the
// world matrix of Box19 times the one it has at the top of the scene, the world matrix the modelling program gives it.
TEST_F(CUTMaxShapeCorpus, TheBonesOfASkeletonUnderAnotherNodeAreBoundAtTheirWorldMatrices)
{
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(m_Graphics + "stuff/lod_actors/lod_fauna/tr_mo_electroalg_lod.max", lm));
	PIPELINE::MAX::CSceneClassContainer *ssc = lm.Scene->container();
	ASSERT_FALSE(PMAX_RIG::looksLikeBipedFile(*lm.Cd));
	PIPELINE::MAX::BUILTIN::INode *bip01 = nullptr;
	std::string why;
	ASSERT_EQ(PMAX_RIG::SkeletonRootFound, PMAX_RIG::findSkeletonRoot(ssc, bip01, why)) << why;
	PIPELINE::MAX::BUILTIN::CNodeImpl *root = dynamic_cast<PIPELINE::MAX::BUILTIN::CNodeImpl *>(bip01);
	ASSERT_TRUE(root != nullptr);
	PIPELINE::MAX::BUILTIN::INode *box19 = root->parent();
	ASSERT_EQ("Box19", ucstring(box19->userName()).toUtf8());
	ASSERT_TRUE(box19->parent() == ssc->scene()->rootNode());

	MAXSCENE::SNodeTMCache cache;
	const NLMISC::CMatrix box19World = nodeWorld(box19, cache);
	ASSERT_GT(box19World.getPos().norm(), 0.05f) << "Box19 is moved";
	ASSERT_LT(std::fabs(box19World.getRot().w), 0.999f) << "Box19 is turned";
	const NLMISC::CMatrix parentWorld = PMAX_RIG::skeletonParentWorld(root, ssc, false);
	EXPECT_LT(matrixDistance(box19World, parentWorld), 1e-5f);
	const std::vector<PMAX_RIG::Bone> nested = walkedSkeleton(root, ssc, false);
	std::vector<NLMISC::CMatrix> nodeWorlds;
	for (size_t i = 0; i < nested.size(); ++i)
		nodeWorlds.push_back(nodeWorld(nested[i].Node, cache));

	// at the top of the scene the walk starts from the identity
	root->setParent(ssc->scene()->rootNode());
	EXPECT_EQ(0.f, matrixDistance(NLMISC::CMatrix::Identity, PMAX_RIG::skeletonParentWorld(root, ssc, false)));
	const std::vector<PMAX_RIG::Bone> top = walkedSkeleton(root, ssc, false);
	root->setParent(box19);

	ASSERT_EQ(34u, nested.size());
	ASSERT_EQ(nested.size(), top.size());
	for (size_t i = 0; i < top.size(); ++i)
	{
		SCOPED_TRACE(top[i].Name);
		EXPECT_EQ(top[i].Name, nested[i].Name);
		EXPECT_EQ(top[i].FatherId, nested[i].FatherId);
		EXPECT_EQ(top[i].UnheritScale, nested[i].UnheritScale);
		EXPECT_EQ(top[i].DefaultScale, nested[i].DefaultScale);
		EXPECT_EQ(top[i].DefaultRotQuat, nested[i].DefaultRotQuat);
		EXPECT_LT((top[i].DefaultPos - nested[i].DefaultPos).norm(), 1e-5f);
		const NLMISC::CMatrix bound = nested[i].InvBindPos.inverted();
		EXPECT_LT(matrixDistance(parentWorld * top[i].WorldTM, bound), 1e-5f);
		EXPECT_LT(matrixDistance(nodeWorlds[i], bound), 1e-4f);
	}
	EXPECT_EQ(NLMISC::CVector::Null, nested[0].DefaultPos);
	EXPECT_EQ(NLMISC::CQuat::Identity, nested[0].DefaultRotQuat);
	// the root heads the glTF of the skeleton with its world transform
	EXPECT_LT((nested[0].OrigPos - nested[0].WorldTM.getPos()).norm(), 1e-5f);
	freeScene(lm);
}

// The same with a biped: its Bip01 linked under a node that is turned and moved. The walk takes the world matrix of the
// root of a biped, the node of its centre of mass, from the figure the biped stores, as it does for the second biped of
// a file that is linked under a bone of the first: under a parent, every bone keeps its fields and its world matrix
TEST_F(CUTMaxShapeCorpus, TheBonesOfABipedUnderAnotherNodeAreBoundAtTheirFigure)
{
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(m_Graphics + CORPUS_SKINNED, lm));
	PIPELINE::MAX::CSceneClassContainer *ssc = lm.Scene->container();
	ASSERT_TRUE(PMAX_RIG::looksLikeBipedFile(*lm.Cd));
	PIPELINE::MAX::BUILTIN::INode *bip01 = nullptr;
	std::string why;
	ASSERT_EQ(PMAX_RIG::SkeletonRootFound, PMAX_RIG::findSkeletonRoot(ssc, bip01, why)) << why;
	PIPELINE::MAX::BUILTIN::CNodeImpl *root = dynamic_cast<PIPELINE::MAX::BUILTIN::CNodeImpl *>(bip01);
	ASSERT_TRUE(root && PMAX_RIG::isBipedComNode(root));
	const std::vector<PMAX_RIG::Bone> top = walkedSkeleton(root, ssc, true);
	ASSERT_GT(top.size(), 2u);

	MAXSCENE::SNodeTMCache cache;
	PIPELINE::MAX::BUILTIN::CNodeImpl *mount = movedTopNode(ssc, root, cache);
	ASSERT_TRUE(mount != nullptr) << "the file has a node at the top of the scene that is turned and moved";
	root->setParent(mount);
	const NLMISC::CMatrix parentWorld = PMAX_RIG::skeletonParentWorld(root, ssc, true);
	EXPECT_GT(matrixDistance(NLMISC::CMatrix::Identity, parentWorld), 0.05f);
	const std::vector<PMAX_RIG::Bone> nested = walkedSkeleton(root, ssc, true);

	ASSERT_EQ(top.size(), nested.size());
	for (size_t i = 0; i < top.size(); ++i)
	{
		SCOPED_TRACE(top[i].Name);
		EXPECT_EQ(top[i].Name, nested[i].Name);
		EXPECT_EQ(top[i].FatherId, nested[i].FatherId);
		EXPECT_EQ(top[i].UnheritScale, nested[i].UnheritScale);
		EXPECT_EQ(top[i].DefaultScale, nested[i].DefaultScale);
		EXPECT_LT((top[i].DefaultPos - nested[i].DefaultPos).norm(), 1e-5f);
		EXPECT_LT(matrixDistance(top[i].InvBindPos.inverted(), nested[i].InvBindPos.inverted()), 1e-5f);
	}
	EXPECT_EQ(NLMISC::CVector::Null, nested[0].DefaultPos);
	EXPECT_EQ(NLMISC::CQuat::Identity, nested[0].DefaultRotQuat);

	root->setParent(ssc->scene()->rootNode());
	freeScene(lm);
}

// The walk of the animation (PMAX_RIG::SWalkScope) places the parts of the biped where the walk of the skeleton places them,
// and no node that holds none: the clothes and the props of the character are not read
TEST_F(CUTMaxShapeCorpus, TheWalkOfTheAnimationPlacesThePartsOfTheBipedOnly)
{
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(m_Graphics + CORPUS_SKINNED, lm));
	PIPELINE::MAX::CSceneClassContainer *ssc = lm.Scene->container();
	PIPELINE::MAX::BUILTIN::INode *bip01 = nullptr;
	std::string why;
	ASSERT_EQ(PMAX_RIG::SkeletonRootFound, PMAX_RIG::findSkeletonRoot(ssc, bip01, why)) << why;
	const std::vector<PMAX_RIG::Bone> all = walkedSkeleton(bip01, ssc, true);

	PMAX_RIG::SWalkScope scope;
	PMAX_RIG::bipedWalkScope(bip01, ssc, scope);
	PMAX_RIG::clearRigState();
	std::vector<PMAX_RIG::Bone> parts;
	std::set<std::string> nameSet;
	PMAX_RIG::walkNode(bip01, -1, PMAX_RIG::bipedParentWorld(bip01, ssc), ssc, parts, nameSet, &scope);
	PMAX_RIG::clearRigState();

	size_t at = 0;
	for (size_t i = 0; i < all.size(); ++i)
	{
		const bool part = PMAX_RIG::isBipedComNode(all[i].Node) || PMAX_RIG::isBipedBoneNode(all[i].Node);
		if (!part)
			continue;
		SCOPED_TRACE(all[i].Name);
		ASSERT_LT(at, parts.size());
		EXPECT_TRUE(all[i].Node == parts[at].Node) << parts[at].Name;
		EXPECT_EQ(0.f, matrixDistance(all[i].WorldTM, parts[at].WorldTM));
		++at;
	}
	EXPECT_EQ(at, parts.size());
	EXPECT_LT(parts.size(), all.size()) << "the file has a node under the biped that is no part of it";

	// from another node at the top of the scene: no part of the biped is under it, and the walk places nothing
	const std::vector<NLMISC::CRefPtr<PIPELINE::MAX::BUILTIN::INode>> &top = ssc->scene()->rootNode()->children();
	size_t others = 0;
	for (size_t i = 0; i < top.size(); ++i)
	{
		PIPELINE::MAX::BUILTIN::INode *other = top[i];
		if (!other || other == bip01)
			continue;
		PMAX_RIG::SWalkScope none;
		PMAX_RIG::bipedWalkScope(other, ssc, none);
		EXPECT_TRUE(none.Nodes.empty()) << ucstring(other->userName()).toUtf8();
		++others;
	}
	EXPECT_LT(0u, others);
	freeScene(lm);
}

// The skeleton of a file of the level of detail of a character, whose Bip01 is under another node: bound at the world
// matrices of the same bones in the skeleton file of that character, where the bone the file names Bip01 is Box18
TEST_F(CUTMaxShapeCorpus, ASkeletonUnderAnotherNodeIsBoundAsInItsSkeletonFile)
{
	std::vector<PMAX_RIG::Bone> lod, skel;
	{
		PMAXLOAD::SLoadedMax lm;
		ASSERT_TRUE(load(m_Graphics + "stuff/lod_actors/lod_fauna/tr_mo_electroalg_lod.max", lm));
		PIPELINE::MAX::BUILTIN::INode *bip01 = nullptr;
		std::string why;
		ASSERT_EQ(PMAX_RIG::SkeletonRootFound, PMAX_RIG::findSkeletonRoot(lm.Scene->container(), bip01, why)) << why;
		ASSERT_TRUE(bip01->parent() != lm.Scene->container()->scene()->rootNode());
		lod = walkedSkeleton(bip01, lm.Scene->container(), PMAX_RIG::looksLikeBipedFile(*lm.Cd));
		freeScene(lm);
	}
	{
		PMAXLOAD::SLoadedMax lm;
		ASSERT_TRUE(load(m_Graphics + "stuff/tryker/agents/monsters/plante_carnivore/electroalg/animation/skeletons/tr_mo_electroalg.max", lm));
		PIPELINE::MAX::BUILTIN::INode *bip01 = nullptr;
		std::string why;
		ASSERT_EQ(PMAX_RIG::SkeletonRootFound, PMAX_RIG::findSkeletonRoot(lm.Scene->container(), bip01, why)) << why;
		skel = walkedSkeleton(bip01, lm.Scene->container(), PMAX_RIG::looksLikeBipedFile(*lm.Cd));
		freeScene(lm);
	}
	std::map<std::string, size_t> skelBone;
	for (size_t i = 0; i < skel.size(); ++i)
		skelBone[skel[i].Name] = i;
	ASSERT_EQ(34u, lod.size());
	for (size_t i = 0; i < lod.size(); ++i)
	{
		const std::string name = i == 0 ? std::string("Box18") : lod[i].Name;
		SCOPED_TRACE(name);
		ASSERT_EQ(1u, skelBone.count(name));
		EXPECT_LT(matrixDistance(skel[skelBone[name]].InvBindPos.inverted(), lod[i].InvBindPos.inverted()), 1e-4f);
	}
}

// The converter on that file: the glTF is written without a skeleton and an animation, two error lines say why (the one
// of the animation as the animation tool says it, with the file), and the run fails
TEST_F(CUTMaxShapeCorpus, TheConverterRefusesTheSkeletonAndAnimationOfTwoNodesNamedBip01)
{
	CScratchDir scratch("max_shape_build_two_bip01");
	const std::string outDir = scratch.mkdir("out");
	std::string output;
	EXPECT_EQ(1, NLUTPIPELINE::runProgram(PMB_GLTF_CONVERTER, "--db \"" + m_Graphics + "\" \"" + m_Graphics + CORPUS_TWO_BIP01 + "\" \"" + outDir + "\"", output));
	const std::string reason = "2 nodes are named Bip01 (the objects 1966 and 2872 of the file)";
	EXPECT_NE(std::string::npos, output.find("ERROR: the skeleton is not written: " + reason)) << output;
	EXPECT_NE(std::string::npos, output.find("ERROR: " + m_Graphics + CORPUS_TWO_BIP01 + ": the animation is not written: " + reason)) << output;
	const std::string gltf = outDir + "ge_hom_armor03_poor01.gltf";
	ASSERT_TRUE(NLMISC::CFile::fileExists(gltf)) << output;
	std::vector<uint8> text = fileBytes(gltf);
	const std::string json(text.begin(), text.end());
	EXPECT_EQ(std::string::npos, json.find("\"nel_skel\""));
	EXPECT_EQ(std::string::npos, json.find("\"nel_anim\""));
	EXPECT_EQ(std::string::npos, json.find("\"animations\""));
}

// The jump the animation tool authors into a skeleton file (--author-jump) starts from the node named Bip01 as the exports
// do: a file with two nodes of the name is refused with the same reason, and nothing is written
TEST_F(CUTMaxShapeCorpus, TheAuthoredJumpRefusesTwoNodesNamedBip01)
{
#ifndef PMB_ANIM_EXPORTER
	GTEST_SKIP() << "the animation tool is not built beside the test";
#else
	// an idle of a rig with every track the jump takes its first keys from (read before the skeleton file)
	const std::string idle = m_Graphics + "stuff/fyros/agents/actors/female/animation/anims/fy_hof_co_a1md_attente2.max";
	CScratchDir scratch("max_shape_build_author_jump");
	const std::string out = scratch.mkdir("out") + "two.max";
	std::string output;
	EXPECT_EQ(1, NLUTPIPELINE::runProgram(PMB_ANIM_EXPORTER, "--author-jump \"" + m_Graphics + CORPUS_TWO_BIP01 + "\" \"" + idle + "\" \"" + out + "\"", output));
	EXPECT_NE(std::string::npos, output.find(": the jump is not authored: 2 nodes are named Bip01 (the objects 1966 and 2872 of the file)")) << output;
	EXPECT_FALSE(NLMISC::CFile::fileExists(out));
#endif
}

namespace {

// What the converter writes of the animation of a file: the animation of its nel_anim, the nodes of the glTF, and the
// first value of each sampled channel by node and path
struct SConvertedAnimation
{
	NL3D::CAnimation Animation;
	std::vector<std::string> Nodes;
	std::map<sint, std::string> ParentOf;
	/// the translation and the rotation of each node against its parent, where the converter places it
	std::map<sint, std::vector<float>> Translation, Rotation;
	std::map<std::pair<sint, std::string>, std::vector<float>> FirstValue;
};

// The floats of the first element of an accessor of a glTF, from its .bin
bool firstOfAccessor(const NLGLTF::CJsonValue &doc, const std::vector<uint8> &bin, sint accessor, uint count, std::vector<float> &values)
{
	const NLGLTF::CJsonValue *acc = doc.get("accessors") ? doc.get("accessors")->at((size_t)accessor) : nullptr;
	const NLGLTF::CJsonValue *view = acc && doc.get("bufferViews") ? doc.get("bufferViews")->at((size_t)acc->getInt("bufferView", -1)) : nullptr;
	if (!view)
		return false;
	const size_t offset = (size_t)(view->getInt("byteOffset", 0) + acc->getInt("byteOffset", 0));
	if (offset + count * sizeof(float) > bin.size())
		return false;
	values.resize(count);
	memcpy(&values[0], &bin[offset], count * sizeof(float));
	return true;
}

void convertAnimation(const std::string &graphics, const std::string &source, const CScratchDir &scratch, SConvertedAnimation &out)
{
	const std::string outDir = scratch.mkdir(NLMISC::CFile::getFilenameWithoutExtension(source));
	std::string output;
	ASSERT_EQ(0, NLUTPIPELINE::runProgram(PMB_GLTF_CONVERTER, "--db \"" + graphics + "\" \"" + source + "\" \"" + outDir + "\"", output)) << output;
	const std::string stem = outDir + NLMISC::CFile::getFilenameWithoutExtension(source);
	const std::vector<uint8> text = fileBytes(stem + ".gltf"), bin = fileBytes(stem + ".bin");
	ASSERT_FALSE(text.empty());
	NLGLTF::CJsonValue doc;
	std::string error;
	ASSERT_TRUE(doc.parse(std::string(text.begin(), text.end()), &error)) << error;
	const NLGLTF::CJsonValue *asset = doc.get("asset");
	const NLGLTF::CJsonValue *blob = asset && asset->get("extras") ? asset->get("extras")->get("nel_anim") : nullptr;
	ASSERT_TRUE(blob != nullptr) << "no nel_anim";
	std::vector<uint8> bytes;
	ASSERT_TRUE(NLGLTF::hexToBytes(blob->getString("data", ""), bytes) && !bytes.empty());
	NLMISC::CMemStream stream(true);
	stream.fill(&bytes[0], (uint32)bytes.size());
	out.Animation.serial(stream);
	const NLGLTF::CJsonValue *nodes = doc.get("nodes");
	ASSERT_TRUE(nodes && nodes->isArray());
	for (size_t i = 0; i < nodes->size(); ++i)
	{
		out.Nodes.push_back(nodes->at(i)->getString("name", ""));
		const NLGLTF::CJsonValue *translation = nodes->at(i)->get("translation");
		const NLGLTF::CJsonValue *rotation = nodes->at(i)->get("rotation");
		for (size_t c = 0; translation && c < translation->size(); ++c)
			out.Translation[(sint)i].push_back(translation->at(c)->asFloat());
		for (size_t c = 0; rotation && c < rotation->size(); ++c)
			out.Rotation[(sint)i].push_back(rotation->at(c)->asFloat());
		const NLGLTF::CJsonValue *children = nodes->at(i)->get("children");
		for (size_t c = 0; children && c < children->size(); ++c)
			out.ParentOf[(sint)children->at(c)->asInt()] = nodes->at(i)->getString("name", "");
	}
	const NLGLTF::CJsonValue *animations = doc.get("animations");
	ASSERT_TRUE(animations && animations->size() == 1u);
	const NLGLTF::CJsonValue *channels = animations->at(0)->get("channels");
	const NLGLTF::CJsonValue *samplers = animations->at(0)->get("samplers");
	ASSERT_TRUE(channels && samplers);
	for (size_t c = 0; c < channels->size(); ++c)
	{
		const NLGLTF::CJsonValue *target = channels->at(c)->get("target");
		const NLGLTF::CJsonValue *sampler = samplers->at((size_t)channels->at(c)->getInt("sampler", -1));
		ASSERT_TRUE(target && sampler);
		const std::string path = target->getString("path", "");
		std::vector<float> values;
		ASSERT_TRUE(firstOfAccessor(doc, bin, (sint)sampler->getInt("output", -1), path == "rotation" ? 4 : 3, values)) << path;
		out.FirstValue[std::make_pair((sint)target->getInt("node", -1), path)] = values;
	}
}

// The values of a track of an animation over its range, at its two ends and between them, each against the expected one
void expectTrack(NL3D::CAnimation &animation, const char *name, const NLMISC::CVector *pos, const NLMISC::CQuat *rot, float tolerance)
{
	SCOPED_TRACE(name);
	NL3D::UTrack *track = animation.getTrackByName(name);
	ASSERT_TRUE(track != nullptr);
	const float begin = track->getBeginTime(), end = track->getEndTime();
	ASSERT_LT(begin, end);
	for (int i = 0; i <= 4; ++i)
	{
		const float t = begin + (end - begin) * i / 4.f;
		if (pos)
		{
			NLMISC::CVector v;
			ASSERT_TRUE(track->interpolate(t, v));
			EXPECT_LT((v - *pos).norm(), tolerance) << "at " << t << ": " << v.x << ", " << v.y << ", " << v.z;
		}
		else
		{
			NLMISC::CQuat q;
			ASSERT_TRUE(track->interpolate(t, q));
			const float same = std::fabs(q.x * rot->x + q.y * rot->y + q.z * rot->z + q.w * rot->w);
			EXPECT_GT(same, 1.f - tolerance) << "at " << t << ": " << q.x << ", " << q.y << ", " << q.z << ", " << q.w;
		}
	}
}

} // namespace

// The root of the animation of a file whose Bip01 is under another node (a rider attached under its mount), as the
// reference writes it: the track of a biped node is its matrix against its parent (getLocalMatrix in
// plugin_max/nel_mesh_lib/export_misc.cpp: the node's matrix times the inverse of its parent's, for each sample of
// overSampleBipedAnimation, export_anim.cpp), whether or not the parent is in the animation. The centre of mass of a biped
// linked under a node rides it rigidly, so that matrix is the pair the biped system object stores, in the order of
// biped_rig.cpp: L = 0x0112 (the inverse of the parent's matrix at the link) * [0x0104 rotation | 0x0104 translation +
// 0x0260[0..2]], the same at every sample. From the stored values of the mount (Bip01 under stick_1): 0x0104 translation
// (0.00836753659, 0.406278759, 0.05155316) (its axes Y up), 0x0260 (-3.84049918e-06, -0.00107614428, 0.00520797726),
// 0x0112 translation (-0.000760340481, -0.0238944758, -0.40881598): L = position (0.000111647540, 7.32475031e-06,
// -0.000271072999), rotation (0.00244077578, 0.00191752361, -0.705816847, 0.708387635). The parent gives no scale to
// divide the position by (getNELBoneLocalTM: stick_1 is no biped node). The tracks are named after the node, Bip01 being
// no node at the top of the scene, and the sampled channels of the glTF on the node Bip01 under its parent start with the
// same values (the converter places the node itself at its figure, where the rider stands; it sits in its animation). A
// Bip01 at the top of the scene has the scene root as parent, whose matrix is the identity: its track is its world matrix,
// as before (the first keys of the export before this rule).
TEST_F(CUTMaxShapeCorpus, TheAnimationOfABipedUnderAnotherNodeIsItsMatrixAgainstItsParent)
{
	CScratchDir scratch("max_shape_build_anim_root");
	const float tolerance = 2e-6f;
	{
		const NLMISC::CVector pos(0.000111647540f, 7.32475031e-06f, -0.000271072999f);
		const NLMISC::CQuat rot(0.00244077578f, 0.00191752361f, -0.705816847f, 0.708387635f);
		SConvertedAnimation converted;
		convertAnimation(m_Graphics, m_Graphics + "stuff/fyros/agents/actors/female/animation/anims/fy_hof_monture_aquatique_demitour_gauche_attack.max",
		    scratch, converted);
		if (HasFatalFailure())
			return;
		expectTrack(converted.Animation, "Bip01.pos", &pos, nullptr, tolerance);
		expectTrack(converted.Animation, "Bip01.rotquat", nullptr, &rot, tolerance);
		EXPECT_TRUE(converted.Animation.getTrackByName("pos") == nullptr);
		const std::vector<std::string>::const_iterator node = std::find(converted.Nodes.begin(), converted.Nodes.end(), std::string("Bip01"));
		ASSERT_TRUE(node != converted.Nodes.end());
		const sint index = (sint)(node - converted.Nodes.begin());
		EXPECT_EQ("stick_1", converted.ParentOf[index]);
		const std::vector<float> &t = converted.FirstValue[std::make_pair(index, std::string("translation"))];
		const std::vector<float> &r = converted.FirstValue[std::make_pair(index, std::string("rotation"))];
		ASSERT_EQ(3u, t.size());
		ASSERT_EQ(4u, r.size());
		EXPECT_LT((NLMISC::CVector(t[0], t[1], t[2]) - pos).norm(), tolerance);
		EXPECT_GT(std::fabs(r[0] * rot.x + r[1] * rot.y + r[2] * rot.z + r[3] * rot.w), 1.f - tolerance);
	}

	// at the top of the scene
	SConvertedAnimation top;
	convertAnimation(m_Graphics, m_Graphics + "stuff/fyros/agents/actors/female/animation/anims/fy_hof_co_a1md_attente2.max", scratch, top);
	if (HasFatalFailure())
		return;
	NL3D::UTrack *pos = top.Animation.getTrackByName("pos");
	NL3D::UTrack *rot = top.Animation.getTrackByName("rotquat");
	ASSERT_TRUE(pos && rot);
	NLMISC::CVector p;
	NLMISC::CQuat q;
	ASSERT_TRUE(pos->interpolate(pos->getBeginTime(), p));
	ASSERT_TRUE(rot->interpolate(rot->getBeginTime(), q));
	EXPECT_LT((p - NLMISC::CVector(1.39698386e-09f, 1.16415322e-10f, 0.893862903f)).norm(), 1e-7f);
	EXPECT_LT((NLMISC::CVector(q.x, q.y, q.z) - NLMISC::CVector(-0.0989803299f, 0.0401589684f, -0.986058831f)).norm(), 1e-7f);
	EXPECT_LT(std::fabs(q.w - 0.127585754f), 1e-7f);
}

// The same without the pair the biped stores for the link: a copy of the mount whose biped system object (the rig of Bip01,
// under stick_1) holds its chunk 0x0112 under another id, which no reader takes (the test changes the id in the bytes of
// the Scene stream and writes the streams into a container of their own). The reference's track of Bip01 is its matrix
// against its parent's; without the pair, the matrices are those of the figure the biped stores: the walked world matrix of
// Bip01 against that of stick_1. That is where the converter places the node Bip01 under stick_1 in the glTF, from the
// figure as well, (-0.0172311403, 0.186815694, 0.932626486), where the rider stands: the track is that placement within
// 1e-5, and not L of the pair (above), where it sits.
TEST_F(CUTMaxShapeCorpus, TheAnimationOfABipedUnderAnotherNodeWithoutItsLinkPairIsItsFigureAgainstItsParent)
{
	CScratchDir scratch("max_shape_build_anim_root_no_pair");
	const std::string source = m_Graphics + "stuff/fyros/agents/actors/female/animation/anims/fy_hof_monture_aquatique_demitour_gauche_attack.max";
	PIPELINE::MAX::CStorageOleIn in;
	ASSERT_TRUE(in.open(source));
	ASSERT_TRUE(in.otherEntries().empty());
	std::vector<uint8> scene;
	ASSERT_TRUE(in.readStream("Scene", scene));
	// the chunk 0x0112 of 12 floats of the link of Bip01's rig, by its values (the inverse of the matrix of stick_1 at the
	// link: its rows start (0.999827445, 0.00424813898, 0.0180892479), (-0.000614569872, 0.980543673, ...), its translation
	// ends with -0.40881598)
	// (the header of a chunk: its id, then its size in 4 bytes, or 0 there and the size in the 8 bytes after)
	std::vector<size_t> links;
	uint values = 0;
	for (size_t i = 14; i + 48 <= scene.size(); ++i)
	{
		float f[12];
		memcpy(f, &scene[i], sizeof(f));
		if (!(std::fabs(f[0] - 0.999827445f) < 1e-6f && std::fabs(f[4] - 0.980543673f) < 1e-6f && std::fabs(f[11] + 0.40881598f) < 1e-6f))
			continue;
		++values;
		for (size_t at = i - 14; at <= i - 6; at += 8)
			if (scene[at] == 0x12 && scene[at + 1] == 0x01)
				links.push_back(at);
	}
	ASSERT_EQ(1u, links.size()) << values << " runs of the values";
	scene[links[0] + 1] = 0x7f;
	PIPELINE::MAX::CStorageOleOut out;
	uint8 classId[16];
	if (in.getClassId(classId))
		out.setClassId(classId);
	for (const std::string &name : in.streamNames())
	{
		std::vector<uint8> bytes;
		ASSERT_TRUE(in.readStream(name, bytes)) << name;
		out.addStream(name, name == "Scene" ? scene : bytes);
	}
	const std::string copy = scratch.mkdir("files") + "fy_hof_monture_aquatique_demitour_gauche_attack.max";
	ASSERT_TRUE(out.write(copy));

	SConvertedAnimation converted;
	convertAnimation(m_Graphics, copy, scratch, converted);
	if (HasFatalFailure())
		return;
	const std::vector<std::string>::const_iterator node = std::find(converted.Nodes.begin(), converted.Nodes.end(), std::string("Bip01"));
	ASSERT_TRUE(node != converted.Nodes.end());
	const sint index = (sint)(node - converted.Nodes.begin());
	ASSERT_EQ("stick_1", converted.ParentOf[index]);
	const std::vector<float> &restT = converted.Translation[index], &restR = converted.Rotation[index];
	ASSERT_EQ(3u, restT.size());
	ASSERT_EQ(4u, restR.size());
	const NLMISC::CVector placed(restT[0], restT[1], restT[2]);
	const NLMISC::CQuat placedRot(restR[0], restR[1], restR[2], restR[3]);
	EXPECT_LT((placed - NLMISC::CVector(-0.0172311403f, 0.186815694f, 0.932626486f)).norm(), 1e-6f);
	expectTrack(converted.Animation, "Bip01.pos", &placed, nullptr, 1e-5f);
	expectTrack(converted.Animation, "Bip01.rotquat", nullptr, &placedRot, 1e-5f);
	// and not L of the pair, which is 0.95 from it
	NL3D::UTrack *pos = converted.Animation.getTrackByName("Bip01.pos");
	ASSERT_TRUE(pos != nullptr);
	NLMISC::CVector p;
	ASSERT_TRUE(pos->interpolate(pos->getBeginTime(), p));
	EXPECT_GT((p - NLMISC::CVector(0.000111647540f, 7.32475031e-06f, -0.000271072999f)).norm(), 0.5f);
}

// ---------------------------------------------------------------------------------------------
// XRef objects: the object of a node of another file, evaluated there through its own modifiers

namespace {

// A village brick whose node ma_imm_ext-NB_01 shows MA_immeuble_exterieur of ma_immeuble_exterieur.max, an Editable Mesh
// under a Map Extender and an Edit Mesh in that file
#define CORPUS_XREF_VILLAGE "landscape/ligo/jungle/max/zonematerial-foret-village_nb_01.max"
#define CORPUS_XREF_SOURCE "stuff/matis/decors/constructions/immeuble_exterieur/ma_immeuble_exterieur.max"
// A village whose two nodes ZO_bar_omni07_zo_bar_village_b both name ZO_bar_omni07 of zo_bt_bar.max, which has two
// nodes of that name, and whose records hold no handle
#define CORPUS_XREF_TWO_NAMED "landscape/ligo/jungle/max/zonematerial-jungle-18_village_b.max"
// A brick whose node FY_acc_ascenseur_nb01 shows FY_acc_ascenseur of fy_cn_module.max, itself an XRef object of
// fy_acc_ascenseur.max
#define CORPUS_XREF_NESTED "landscape/ligo/desert/max/zonematerial-desert-nb01.max"

CNodeImpl *nodeNamed(PMAXLOAD::SLoadedMax &lm, const std::string &name, uint nth = 0)
{
	for (CStorageContainer::TStorageObjectConstIt it = lm.Scene->container()->chunks().begin(); it != lm.Scene->container()->chunks().end(); ++it)
	{
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(it->second);
		if (node && ucstring(node->userName()).toUtf8() == name && nth-- == 0)
			return node;
	}
	return nullptr;
}

} // namespace

TEST_F(CUTMaxShapeCorpus, TheObjectOfAnXRefIsTheObjectOfItsSourceNodeThroughItsOwnModifiers)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(m_Graphics + CORPUS_XREF_VILLAGE, lm));
	CNodeImpl *node = nodeNamed(lm, "ma_imm_ext-NB_01");
	ASSERT_TRUE(node != nullptr);

	// the record: the file and the node it names, no handle; the file holds no copy of the object
	const CXRefObject *xref = dynamic_cast<const CXRefObject *>(SCENELIB::objectRefOf(*node));
	ASSERT_TRUE(xref != nullptr);
	ASSERT_TRUE(xref->valid()) << xref->layoutError();
	EXPECT_EQ("R:\\graphics\\stuff\\matis\\decors\\constructions\\immeuble_exterieur\\ma_immeuble_exterieur.max", xref->fileName());
	EXPECT_EQ("MA_immeuble_exterieur", xref->objectName());
	EXPECT_EQ(0u, xref->sourceHandle());
	EXPECT_TRUE(xref->storedObject() == nullptr);

	// the source: that node of that file in the graphics folder, loaded once for the run
	XREFRESOLVE::SSource source;
	std::string error;
	ASSERT_TRUE(XREFRESOLVE::findSource(SCENELIB::objectRefOf(*node), source, error)) << error;
	{
		// (the folder as given, with its final slash, then the rest)
		std::string found = NLMISC::toLowerAscii(NLMISC::CPath::standardizePath(source.Path, false));
		for (std::string::size_type p; (p = found.find("//", 1)) != std::string::npos;)
			found.erase(p, 1);
		EXPECT_EQ(NLMISC::toLowerAscii(m_Graphics + CORPUS_XREF_SOURCE), found);
	}
	ASSERT_TRUE(source.Node != nullptr);
	EXPECT_EQ("MA_immeuble_exterieur", ucstring(source.Node->userName()).toUtf8());
	EXPECT_TRUE(source.Warning.empty()) << source.Warning;
	EXPECT_TRUE(PMAXLOAD::loadMaxFileCached(source.Path) == PMAXLOAD::loadMaxFileCached(source.Path));

	// the chain goes on into the source's stack: its two modifiers, held by the source node
	std::vector<CSceneClass *> mods;
	std::vector<CStorageContainer *> modApps;
	std::vector<INode *> modNodes;
	CSceneClass *base = SCENELIB::baseObjectOf(*node, &mods, &modApps, &modNodes);
	ASSERT_TRUE(base != nullptr);
	EXPECT_EQ(SCENELIB::CLASSID_EDITABLE_MESH, base->classDesc()->classId());
	ASSERT_EQ(2u, mods.size());
	ASSERT_EQ(2u, modNodes.size());
	EXPECT_EQ(NLMISC::CClassId(0x00000050, 0x00000000), mods[0]->classDesc()->classId()); // Edit Mesh, on top
	EXPECT_TRUE(MAPEXT::isMapExtenderModifier(mods[1]));
	EXPECT_TRUE(modNodes[0] == source.Node && modNodes[1] == source.Node);

	// evaluated, the node gives the mesh its source node gives in its own file: the same vertices, faces and map channels
	MESHEVAL::SEvalMesh shown, own;
	std::vector<std::string> shownWarnings, ownWarnings;
	ASSERT_TRUE(MESHEVAL::evalNodeMesh(*node, shown, &shownWarnings));
	ASSERT_TRUE(MESHEVAL::evalNodeMesh(*source.Node, own, &ownWarnings));
	EXPECT_TRUE(shownWarnings.empty() && ownWarnings.empty());
	ASSERT_EQ(own.Verts.size(), shown.Verts.size());
	ASSERT_EQ(own.Faces.size(), shown.Faces.size());
	EXPECT_EQ(0, memcmp(&own.Verts[0], &shown.Verts[0], own.Verts.size() * sizeof(own.Verts[0])));
	for (size_t f = 0; f < own.Faces.size(); ++f)
		ASSERT_TRUE(own.Faces[f].V[0] == shown.Faces[f].V[0] && own.Faces[f].V[1] == shown.Faces[f].V[1] && own.Faces[f].V[2] == shown.Faces[f].V[2]
		    && own.Faces[f].Flags == shown.Faces[f].Flags && own.Faces[f].SmGroup == shown.Faces[f].SmGroup)
		    << "face " << f;
	ASSERT_EQ(own.Maps.size(), shown.Maps.size());
	ASSERT_TRUE(own.mapSupport(1));
	for (std::map<int, MESHEVAL::SMapChannel>::const_iterator it = own.Maps.begin(); it != own.Maps.end(); ++it)
	{
		ASSERT_TRUE(shown.mapSupport(it->first)) << it->first;
		const MESHEVAL::SMapChannel &a = it->second, &b = shown.Maps[it->first];
		ASSERT_EQ(a.Verts.size(), b.Verts.size()) << it->first;
		ASSERT_EQ(a.Faces.size(), b.Faces.size()) << it->first;
		if (!a.Verts.empty())
			EXPECT_EQ(0, memcmp(&a.Verts[0], &b.Verts[0], a.Verts.size() * sizeof(a.Verts[0]))) << it->first;
		if (!a.Faces.empty())
			EXPECT_EQ(0, memcmp(&a.Faces[0], &b.Faces[0], a.Faces.size() * sizeof(a.Faces[0]))) << it->first;
	}
	freeScene(lm);
}

// A brick with XRef objects, exported without --db. In a project, the files its objects show are looked up in the graphics
// folder of the project. Outside every project the export says that the graphics folder is not found, with the input, the
// rule and --db, at the XRef it resolves first, and fails its run
TEST_F(CUTMaxShapeCorpus, AnExportWithoutADatabaseRootTakesThatOfTheProjectOrSaysWhyAndFails)
{
	CScratchDir scratch("max_shape_build_xref_noroot");
	const std::string outDir = scratch.mkdir("out");
	std::string output;
	// (the graphics folder of the project holds the brick alone: the lookup names the folder)
	scratch.mkdir("project/.nel");
	const std::string graphics = scratch.dir() + "project/graphics";
	const std::string inside = scratch.mkdir("project/graphics/sfx") + "zonematerial-foret-village_nb_01.max";
	ASSERT_TRUE(NLMISC::CFile::copyFile(inside, m_Graphics + CORPUS_XREF_VILLAGE));
	EXPECT_EQ(1, runExporter(inside, outDir, std::string(), output));
	EXPECT_NE(std::string::npos, output.find("is looked up without case in the graphics folder '" + graphics + "'")) << output;
	EXPECT_EQ(std::string::npos, output.find("the graphics folder is not found")) << output;

	const std::string enclosing = NLUTPIPELINE::enclosingProject(scratch.dir());
	if (!enclosing.empty())
		GTEST_SKIP() << "the scratch folder lies in the project " << enclosing << ", so a file outside every project cannot be tried";
	const std::string copy = scratch.dir() + "zonematerial-foret-village_nb_01.max";
	ASSERT_TRUE(NLMISC::CFile::copyFile(copy, m_Graphics + CORPUS_XREF_VILLAGE));
	EXPECT_EQ(1, runExporter(copy, outDir, std::string(), output));
	const std::string said = "ERROR: " + noDatabaseRoot(copy) + "\n";
	EXPECT_NE(std::string::npos, output.find(said)) << output;
	EXPECT_EQ(output.find(said), output.rfind(said)) << "said once: " << output;
}

TEST_F(CUTMaxShapeCorpus, AnXRefWhoseSourceIsNotFoundIsAnErrorAndGivesNoShape)
{
	// the brick alone in a graphics folder of its own: none of the files its XRef objects show is there
	CScratchDir scratch("max_shape_build_xref_missing");
	const std::string root = scratch.mkdir("graphics");
	const std::string copy = root + CORPUS_XREF_VILLAGE;
	NLMISC::CFile::createDirectoryTree(NLMISC::CFile::getPath(copy));
	ASSERT_TRUE(NLMISC::CFile::copyFile(copy, m_Graphics + CORPUS_XREF_VILLAGE));

	// the error names the node, the stored path and the rule; the exporter writes no shape of the node and fails
	const std::string outDir = scratch.mkdir("out");
	std::string output;
	EXPECT_EQ(1, runExporter(copy, outDir, root, output));
	EXPECT_NE(std::string::npos,
	    output.find("ERROR: node 'ma_imm_ext-NB_01': the XRef object shows the node 'MA_immeuble_exterieur' of "
	                "'R:\\graphics\\stuff\\matis\\decors\\constructions\\immeuble_exterieur\\ma_immeuble_exterieur.max', and that file is not found: "
	                "the drive and the first folder 'graphics' (or 'database') of the stored path are dropped and the rest is looked up without "
	                "case in the graphics folder"))
	    << output;
	EXPECT_FALSE(NLMISC::CFile::fileExists(outDir + "ma_imm_ext-nb_01.shape"));

	// the shared build gives the node no shape, for that reason, and does not read the object of another file
	MAXSHAPE::setDatabaseRoot(root);
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(copy, lm));
	MAXSHAPE::SSceneShapes shapes;
	testing::internal::CaptureStderr();
	MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), shapes);
	testing::internal::GetCapturedStderr();
	bool skipped = false;
	for (size_t i = 0; i < shapes.Skipped.size(); ++i)
		skipped |= shapes.Skipped[i].NodeName == "ma_imm_ext-NB_01" && shapes.Skipped[i].Reason == "xref-source";
	EXPECT_TRUE(skipped);
	for (size_t i = 0; i < shapes.Shapes.size(); ++i)
		EXPECT_NE("ma_imm_ext-NB_01", shapes.Shapes[i].NodeName);
	std::vector<std::string> cached;
	PMAXLOAD::cachedFiles(cached);
	EXPECT_TRUE(cached.empty());
	freeScene(lm);
}

TEST_F(CUTMaxShapeCorpus, ANameSeveralNodesOfTheSourceHaveIsTheFirstOfThemInTheFileWithAWarning)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(m_Graphics + CORPUS_XREF_TWO_NAMED, lm));
	for (uint nth = 0; nth < 2; ++nth)
	{
		SCOPED_TRACE(nth);
		CNodeImpl *node = nodeNamed(lm, "ZO_bar_omni07_zo_bar_village_b", nth);
		ASSERT_TRUE(node != nullptr);
		XREFRESOLVE::SSource source;
		std::string error;
		ASSERT_TRUE(XREFRESOLVE::findSource(SCENELIB::objectRefOf(*node), source, error)) << error;
		EXPECT_EQ(0u, source.Handle);
		// the first of the two nodes of that name in the file, which the reference export's lights have at both places
		PMAXLOAD::SLoadedMax *file = PMAXLOAD::loadMaxFileCached(source.Path);
		ASSERT_TRUE(file != nullptr);
		PMAXLOAD::SLoadedMax view = *file;
		EXPECT_TRUE(source.Node == nodeNamed(view, "ZO_bar_omni07", 0));
		EXPECT_TRUE(nodeNamed(view, "ZO_bar_omni07", 1) != nullptr);
		EXPECT_NE(std::string::npos, source.Warning.find("has 2 nodes of that name")) << source.Warning;
		std::vector<std::string> warnings;
		ASSERT_TRUE(XREFRESOLVE::checkXRefsOf(*node, error, warnings)) << error;
		ASSERT_EQ(1u, warnings.size());
		EXPECT_EQ(0u, warnings[0].find("node 'ZO_bar_omni07_zo_bar_village_b': ")) << warnings[0];
	}
	freeScene(lm);
}

TEST_F(CUTMaxShapeCorpus, AnXRefOfAnXRefIsFollowedIntoTheFileOfTheSecond)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(m_Graphics + CORPUS_XREF_NESTED, lm));
	CNodeImpl *node = nodeNamed(lm, "FY_acc_ascenseur_nb01");
	ASSERT_TRUE(node != nullptr);
	std::vector<XREFRESOLVE::SSource> sources;
	std::string error;
	ASSERT_TRUE(XREFRESOLVE::xrefSourcesOf(*node, sources, error)) << error;
	ASSERT_EQ(2u, sources.size());
	EXPECT_EQ("fy_cn_module.max", NLMISC::toLowerAscii(NLMISC::CFile::getFilename(sources[0].Path)));
	EXPECT_EQ("FY_acc_ascenseur", sources[0].ObjectName);
	EXPECT_TRUE(XREFRESOLVE::isXRefObject(sources[0].Object));
	EXPECT_EQ("fy_acc_ascenseur.max", NLMISC::toLowerAscii(NLMISC::CFile::getFilename(sources[1].Path)));
	// the object at the bottom is that of the second file's node
	CSceneClass *base = SCENELIB::baseObjectOf(*node);
	EXPECT_TRUE(base != nullptr && !XREFRESOLVE::isXRefObject(base));
	EXPECT_TRUE(base == SCENELIB::baseObjectOf(*sources[1].Node));
	freeScene(lm);
}

// An object shown from another file, the other file saved at another time: without a frame given it is refused (the
// program shows it at the time of the file showing it, the tools would read the other at its own); with a frame given
// both files are read at that frame, and at frame 0 the shapes are those of the files as saved at frame 0. The files
// the XRef file references are copied with the time they store set to frame 10
TEST_F(CUTMaxShapeCorpus, AFrameGivenReadsTheFilesOfXRefObjectsAtThatFrame)
{
	CScratchDir scratch("max_shape_build_xref_frame");
	std::string root = scratch.mkdir("graphics");
	std::string target = root + CORPUS_XREF;
	NLMISC::CFile::createDirectoryTree(NLMISC::CFile::getPath(target));
	ASSERT_TRUE(NLMISC::CFile::copyFile(target, m_Graphics + CORPUS_XREF));
	PMAXLOAD::clearCache();
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(load(target, lm));
	MAXSHAPE::SSceneShapes reference;
	MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), reference);
	std::vector<std::string> referenced;
	PMAXLOAD::cachedFiles(referenced);
	ASSERT_FALSE(referenced.empty()) << "the build loads no referenced file";
	for (size_t i = 0; i < referenced.size(); ++i)
	{
		ASSERT_EQ(0u, NLMISC::toLowerAscii(referenced[i]).find(NLMISC::toLowerAscii(m_Graphics))) << referenced[i];
		std::string copy = root + referenced[i].substr(m_Graphics.size());
		NLMISC::CFile::createDirectoryTree(NLMISC::CFile::getPath(copy));
		// the time leaf of the Config stream (0x0070, 10 bytes), tick 0 as saved, set to frame 10 (1600 ticks)
		PIPELINE::MAX::CMaxDocument doc;
		std::string err;
		ASSERT_TRUE(doc.load(referenced[i], err, false)) << err;
		ASSERT_TRUE(doc.stream("Config")) << referenced[i];
		std::vector<uint8> config = *doc.stream("Config");
		static const uint8 leaf[] = { 0x70, 0x00, 0x0a, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };
		size_t found = std::string::npos, count = 0;
		for (size_t b = 0; b + sizeof(leaf) <= config.size(); ++b)
			if (memcmp(&config[b], leaf, sizeof(leaf)) == 0)
			{
				found = b;
				++count;
			}
		ASSERT_EQ(1u, count) << referenced[i];
		config[found + 6] = 0x40;
		config[found + 7] = 0x06;
		PIPELINE::MAX::CMaxDocument::SSaveOptions options;
		options.ReplaceStreams.push_back(PIPELINE::MAX::CMaxDocument::TStream("Config", config));
		ASSERT_TRUE(doc.saveCopy(copy, err, options)) << err;
	}
	MAXSHAPE::setDatabaseRoot(root);
	PMAXLOAD::clearCache();
	// without a frame given: the objects of the files saved at frame 10 are refused
	MAXSHAPE::SSceneShapes refused;
	MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), refused);
	uint xrefSkips = 0;
	for (size_t i = 0; i < refused.Skipped.size(); ++i)
		if (refused.Skipped[i].Reason == "xref-source")
		{
			++xrefSkips;
			std::string error;
			ASSERT_TRUE(XREFRESOLVE::unresolvedXRefOf(*refused.Skipped[i].Node, error));
			EXPECT_NE(std::string::npos, error.find("which was saved at frame 10, while this file was saved at frame 0")) << error;
		}
	uint referenceSkips = 0;
	for (size_t i = 0; i < reference.Skipped.size(); ++i)
		referenceSkips += reference.Skipped[i].Reason == "xref-source" ? 1 : 0;
	EXPECT_GT(xrefSkips, referenceSkips);
	// at frame 0 given: both files read there, the shapes of the reference byte for byte
	std::string why;
	ASSERT_TRUE(lm.Scene->setGivenFrame(0, why)) << why;
	MAXSHAPE::SSceneShapes atFrame0;
	MAXSHAPE::buildSceneShapes(lm, MAXSHAPE::SSceneBuildOptions(), atFrame0);
	uint frame0Skips = 0;
	for (size_t i = 0; i < atFrame0.Skipped.size(); ++i)
		frame0Skips += atFrame0.Skipped[i].Reason == "xref-source" ? 1 : 0;
	EXPECT_EQ(referenceSkips, frame0Skips);
	ASSERT_EQ(reference.Shapes.size(), atFrame0.Shapes.size());
	for (size_t i = 0; i < atFrame0.Shapes.size(); ++i)
	{
		std::vector<uint8> a, b;
		std::string err;
		ASSERT_TRUE(NLGLTF::shapeToExportFileBytes(reference.Shapes[i].Shape, a, &err));
		ASSERT_TRUE(NLGLTF::shapeToExportFileBytes(atFrame0.Shapes[i].Shape, b, &err));
		EXPECT_TRUE(a == b) << atFrame0.Shapes[i].NodeName;
	}
	std::vector<std::string> cached;
	PMAXLOAD::cachedFiles(cached);
	ASSERT_FALSE(cached.empty());
	uint32 frame = 99;
	EXPECT_TRUE(PMAXLOAD::loadMaxFileCached(cached[0])->Scene->givenFrame(frame));
	EXPECT_EQ(0u, frame);
	PMAXLOAD::clearCache();
	freeScene(lm);
}

// A brick whose collision mesh col_exterieur, a cylinder of negative height under an Edit Mesh at the top of the scene,
// stands between the light TR_magasin_light_appart_01_magasin_01_village_c and the receiver TR_ponton_08_village_c
#define CORPUS_COLLISION_OCCLUDER "landscape/ligo/lacustre/max/zonematerial-bassin-new_village_c.max"

// A node whose collision flag is checked casts no shadow in the lightmap scene: the world of the export plugin takes the
// nodes CExportNel::isMesh accepts, which by default refuses such a node
TEST_F(CUTMaxShapeCorpus, ACollisionMeshCastsNoShadowInTheLightmapScene)
{
	MAXSHAPE::setDatabaseRoot(m_Graphics);
	const std::string path = m_Graphics + CORPUS_COLLISION_OCCLUDER;
	if (!NLMISC::CFile::fileExists(path))
		GTEST_SKIP() << path << " is not in the graphics folder";
	// the root nodes of the file with the collision flag checked
	std::set<std::string> collision;
	{
		PMAXLOAD::SLoadedMax lm;
		ASSERT_TRUE(load(path, lm));
		for (CStorageContainer::TStorageObjectConstIt it = lm.Scene->container()->chunks().begin(); it != lm.Scene->container()->chunks().end(); ++it)
		{
			CNodeImpl *node = dynamic_cast<CNodeImpl *>(it->second);
			if (node && !dynamic_cast<CNodeImpl *>(node->parent()) && APPDATA::getScriptAppDataInt(node, NEL3D_APPDATA_COLLISION, 0) == 1)
				collision.insert(ucstring(node->userName()).toUtf8());
		}
		freeScene(lm);
	}
	ASSERT_EQ(1u, collision.count("col_exterieur")) << "the brick has no root collision mesh col_exterieur: the test lost its point";
	NL3D::CLightmapScene scene;
	ASSERT_TRUE(collectedLightmapScene(path, scene));
	ASSERT_FALSE(scene.Occluders.empty());
	for (size_t i = 0; i < scene.Occluders.size(); ++i)
		EXPECT_EQ(0u, collision.count(scene.Occluders[i].NodeName)) << scene.Occluders[i].NodeName;
}

/* end of file */
