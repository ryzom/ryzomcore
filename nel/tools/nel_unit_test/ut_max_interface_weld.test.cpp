/**
 * \file ut_max_interface_weld.test.cpp
 * \brief The weld of a mesh to the polygons of an interface file (IFACEBUILD): a vertex welds to the nearest interface
 * vertex within the threshold, of all the polygons of the file, and to the first of equal distances. A vertex on each of
 * two interface vertices closer to each other than the threshold welds to its own, position, normal and MRM link; a
 * vertex within the threshold of two takes the nearer whatever their order. Made-up polygons and meshes; no file is read.
 * And the nodes of the scene a weld takes its normals from (sweepRule, applyUsingSceneNormals), in the test scene, a node of
 * it beside a made-up seam given another object, another place or other properties. Always run.
 * And the place of the nodes linked under a biped (BIPANIM::bipedPoseAt), against the matrices the modelling program lists:
 * the graphics folder (NEL_GRAPHICS_DIR), skipped without it.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 * \author Claude Opus 5.6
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
#include <nel/misc/class_id.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>
#include <nel/misc/ucstring.h>
#include <nel/misc/vector.h>

#include <nel/3d/mesh.h>

#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include "ut_max_edit_copy.h"
#include "ut_pipeline_scratch.h"
#include "../3d/pipeline_max_export_shape/interface_build.h"
#include "../3d/pipeline_max_export_shape/max_shape_build.h"
#include "../3d/pipeline_max_export_shape/mesh_eval.h"
#include "../3d/pipeline_max_export_common/biped_anim.h"
#include "../3d/pipeline_max_export_common/biped_rig.h"
#include "../3d/pipeline_max_export_common/db_path.h"
#include "../3d/pipeline_max_export_common/export_ids.h"
#include "../3d/pipeline_max_export_common/max_load.h"
#include "../3d/pipeline_max_export_common/max_scene.h"
#include "../3d/pipeline_max_export_common/node_props.h"
#include "../3d/pipeline_max/scene_class_registry.h"
#include "../3d/pipeline_max/builtin/derived_object.h"

using NLMISC::CVector;
using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;

namespace {

// The threshold of the parts of the graphics folder: 5 mm
const float Threshold = 0.005f;

IFACEBUILD::SInterfaceVert ringVert(const CVector &pos, const CVector &normal)
{
	IFACEBUILD::SInterfaceVert v;
	v.Pos = pos;
	v.Normal = normal;
	return v;
}

// A ring of six vertices in the plane z = 0 whose vertices 2 and 3 are 4.1 mm apart, closer than the threshold, as the
// vertices 22 and 23 of a head ring of the graphics folder; each vertex has a normal of its own
IFACEBUILD::SMeshInterface nearPairRing()
{
	IFACEBUILD::SMeshInterface ring;
	ring.Verts.push_back(ringVert(CVector(0.05f, 0.f, 0.f), CVector(1.f, 0.f, 0.f)));
	ring.Verts.push_back(ringVert(CVector(0.035f, 0.035f, 0.f), CVector(0.6f, 0.8f, 0.f)));
	ring.Verts.push_back(ringVert(CVector(0.003f, 0.05f, 0.f), CVector(0.28f, 0.96f, 0.f)));
	ring.Verts.push_back(ringVert(CVector(-0.0011f, 0.05f, 0.f), CVector(-0.28f, 0.96f, 0.f)));
	ring.Verts.push_back(ringVert(CVector(-0.05f, 0.f, 0.f), CVector(-1.f, 0.f, 0.f)));
	ring.Verts.push_back(ringVert(CVector(0.f, -0.05f, 0.f), CVector(0.f, -1.f, 0.f)));
	return ring;
}

// A mesh of one triangle with the given vertices, each corner on its vertex, the normals of the corners up
void triangleBuild(NL3D::CMesh::CMeshBuild &mbuild, const CVector &a, const CVector &b, const CVector &c)
{
	mbuild.Vertices.clear();
	mbuild.Vertices.push_back(a);
	mbuild.Vertices.push_back(b);
	mbuild.Vertices.push_back(c);
	mbuild.Faces.resize(1);
	for (uint l = 0; l < 3; ++l)
	{
		mbuild.Faces[0].Corner[l].Vertex = l;
		mbuild.Faces[0].Corner[l].Normal = CVector::K;
	}
	mbuild.Faces[0].SmoothGroup = 1;
	mbuild.InterfaceVertexFlag.resize((uint)mbuild.Vertices.size());
}

// The weld of a mesh without the scene, as IFACEBUILD::applyInterfaceToMeshBuild makes it: the MRM links, then the
// positions and normals of the interface. The identity maps the mesh to world space, as for a skinned part.
void weld(const std::vector<IFACEBUILD::SMeshInterface> &interfaces, NL3D::CMesh::CMeshBuild &mbuild)
{
	const MAXSCENE::SPluginMatrix toWorld;
	IFACEBUILD::applyForMRM(interfaces, mbuild, toWorld, Threshold);
	IFACEBUILD::applyUsingInterfaceNormals(interfaces, mbuild, toWorld, Threshold);
}

} /* anonymous namespace */

// A vertex of a part on each of two vertices of a ring that are closer to each other than the threshold: each welds to
// its own ring vertex (position, normal, MRM link), not both to the first of the ring within the threshold
TEST(CUTMaxInterfaceWeld, AVertexOnEachOfTwoNearRingVerticesWeldsToItsOwn)
{
	std::vector<IFACEBUILD::SMeshInterface> interfaces(1, nearPairRing());
	const IFACEBUILD::SMeshInterface &ring = interfaces[0];
	NL3D::CMesh::CMeshBuild mbuild;
	triangleBuild(mbuild, ring.Verts[2].Pos, ring.Verts[3].Pos, CVector(0.f, 0.08f, 0.f));
	weld(interfaces, mbuild);

	ASSERT_EQ(1u, mbuild.Interfaces.size());
	ASSERT_EQ(ring.Verts.size(), mbuild.Interfaces[0].Vertices.size());
	ASSERT_EQ(3u, mbuild.InterfaceLinks.size());
	EXPECT_EQ(0, mbuild.InterfaceLinks[0].InterfaceId);
	EXPECT_EQ(2u, mbuild.InterfaceLinks[0].InterfaceVertexId);
	EXPECT_EQ(0, mbuild.InterfaceLinks[1].InterfaceId);
	EXPECT_EQ(3u, mbuild.InterfaceLinks[1].InterfaceVertexId);
	EXPECT_EQ(-1, mbuild.InterfaceLinks[2].InterfaceId);
	EXPECT_TRUE(mbuild.InterfaceVertexFlag.get(0));
	EXPECT_TRUE(mbuild.InterfaceVertexFlag.get(1));
	EXPECT_FALSE(mbuild.InterfaceVertexFlag.get(2));

	for (uint l = 0; l < 2; ++l)
	{
		const IFACEBUILD::SInterfaceVert &own = ring.Verts[2 + l];
		EXPECT_EQ(own.Pos, mbuild.Vertices[l]) << "vertex " << l;
		EXPECT_EQ(own.Normal, mbuild.Faces[0].Corner[l].Normal) << "corner " << l;
	}
	EXPECT_EQ(CVector(0.f, 0.08f, 0.f), mbuild.Vertices[2]);
	EXPECT_EQ(CVector::K, mbuild.Faces[0].Corner[2].Normal);
}

// A vertex of a part within the threshold of two ring vertices, 3 mm from one and 1 mm from the other: it welds to the
// nearer, whichever comes first in the ring
TEST(CUTMaxInterfaceWeld, AVertexWithinTheThresholdOfTwoRingVerticesWeldsToTheNearer)
{
	const CVector part(0.f, 0.05f, 0.f);
	const IFACEBUILD::SInterfaceVert farther = ringVert(CVector(0.003f, 0.05f, 0.f), CVector(0.28f, 0.96f, 0.f));
	const IFACEBUILD::SInterfaceVert nearer = ringVert(CVector(-0.001f, 0.05f, 0.f), CVector(-0.28f, 0.96f, 0.f));
	const IFACEBUILD::SInterfaceVert other = ringVert(CVector(0.f, -0.05f, 0.f), CVector(0.f, -1.f, 0.f));
	for (uint order = 0; order < 2; ++order)
	{
		std::vector<IFACEBUILD::SMeshInterface> interfaces(1);
		std::vector<IFACEBUILD::SInterfaceVert> &verts = interfaces[0].Verts;
		verts.push_back(other);
		verts.push_back(order == 0 ? farther : nearer);
		verts.push_back(order == 0 ? nearer : farther);
		const uint nearerId = order == 0 ? 2 : 1;

		uint interfaceId = 99, vertexId = 99;
		ASSERT_TRUE(IFACEBUILD::findWeld(interfaces, part, Threshold, interfaceId, vertexId)) << "order " << order;
		EXPECT_EQ(0u, interfaceId) << "order " << order;
		EXPECT_EQ(nearerId, vertexId) << "order " << order;

		NL3D::CMesh::CMeshBuild mbuild;
		triangleBuild(mbuild, part, CVector(0.02f, 0.08f, 0.f), CVector(-0.02f, 0.08f, 0.f));
		weld(interfaces, mbuild);
		EXPECT_EQ(0, mbuild.InterfaceLinks[0].InterfaceId) << "order " << order;
		EXPECT_EQ(nearerId, mbuild.InterfaceLinks[0].InterfaceVertexId) << "order " << order;
		EXPECT_EQ(nearer.Pos, mbuild.Vertices[0]) << "order " << order;
		EXPECT_EQ(nearer.Normal, mbuild.Faces[0].Corner[0].Normal) << "order " << order;
	}
}

// The nearest vertex of all the polygons of the interface file, not the first polygon with one within the threshold; of
// two vertices at the same distance the first polygon's, and in a polygon the first; a vertex at the threshold exactly
// does not weld
TEST(CUTMaxInterfaceWeld, TheNearestOfAllThePolygonsAndTheFirstOfEqualDistances)
{
	const CVector part(0.f, 0.f, 0.f);
	std::vector<IFACEBUILD::SMeshInterface> interfaces(2);
	interfaces[0].Verts.push_back(ringVert(CVector(0.f, -0.05f, 0.f), CVector(0.f, -1.f, 0.f)));
	interfaces[0].Verts.push_back(ringVert(CVector(0.003f, 0.f, 0.f), CVector(1.f, 0.f, 0.f)));
	interfaces[1].Verts.push_back(ringVert(CVector(0.f, 0.05f, 0.f), CVector(0.f, 1.f, 0.f)));
	interfaces[1].Verts.push_back(ringVert(CVector(0.f, 0.f, 0.001f), CVector(0.f, 0.f, 1.f)));
	uint interfaceId = 99, vertexId = 99;
	ASSERT_TRUE(IFACEBUILD::findWeld(interfaces, part, Threshold, interfaceId, vertexId));
	EXPECT_EQ(1u, interfaceId);
	EXPECT_EQ(1u, vertexId);

	// at the same distance, 2 mm on either side
	std::vector<IFACEBUILD::SMeshInterface> equal(2);
	equal[0].Verts.push_back(ringVert(CVector(0.f, -0.05f, 0.f), CVector(0.f, -1.f, 0.f)));
	equal[0].Verts.push_back(ringVert(CVector(0.002f, 0.f, 0.f), CVector(1.f, 0.f, 0.f)));
	equal[0].Verts.push_back(ringVert(CVector(-0.002f, 0.f, 0.f), CVector(-1.f, 0.f, 0.f)));
	equal[1].Verts.push_back(ringVert(CVector(0.f, 0.002f, 0.f), CVector(0.f, 1.f, 0.f)));
	ASSERT_TRUE(IFACEBUILD::findWeld(equal, part, Threshold, interfaceId, vertexId));
	EXPECT_EQ(0u, interfaceId);
	EXPECT_EQ(1u, vertexId);
	std::swap(equal[0], equal[1]);
	ASSERT_TRUE(IFACEBUILD::findWeld(equal, part, Threshold, interfaceId, vertexId));
	EXPECT_EQ(0u, interfaceId);
	EXPECT_EQ(0u, vertexId);

	// the comparison with the threshold is strict
	std::vector<IFACEBUILD::SMeshInterface> at(1);
	at[0].Verts.push_back(ringVert(CVector(Threshold, 0.f, 0.f), CVector(1.f, 0.f, 0.f)));
	EXPECT_FALSE(IFACEBUILD::findWeld(at, part, Threshold, interfaceId, vertexId));
}

// ---------------------------------------------------------------------------------------------
// The nodes of the scene a weld takes its normals from

namespace {

/// The normal of the corner of the welded mesh before the weld, which no face of the test scene has
const CVector NormalBefore(0.6f, 0.f, 0.8f);

/// The node of a name, null when no node or several have it
CNodeImpl *findNode(CScene &scene, const std::string &name)
{
	CNodeImpl *node = nullptr;
	uint found = 0;
	CSceneClassContainer *ssc = scene.container();
	for (CStorageContainer::TStorageObjectConstIt it = ssc->chunks().begin(); it != ssc->chunks().end(); ++it)
	{
		CNodeImpl *n = dynamic_cast<CNodeImpl *>(it->second);
		if (n && ucstring(n->userName()).toUtf8() == name)
		{
			node = n;
			++found;
		}
	}
	return found == 1 ? node : nullptr;
}

/// Saves the test scene to another file with the rendering-control flags of a node changed: the bits of clear cleared. False
/// with the reason.
bool saveWithoutRenderFlags(const std::string &target, const std::string &nodeName, uint32 clear, std::string &why)
{
	CMaxDocument document;
	if (!document.load(PIPELINE_MAX_TEST_SCENE, why, true))
		return false;
	CNodeImpl *node = findNode(*document.scene(), nodeName);
	why = "no rendering-control flags";
	for (CStorageContainer::TStorageObjectConstIt it = node->orphanedChunks().begin(); it != node->orphanedChunks().end(); ++it)
	{
		CStorageRaw *raw = it->first == 0x099c ? dynamic_cast<CStorageRaw *>(it->second) : nullptr;
		if (!raw || raw->Value.size() != 4)
			continue;
		for (uint i = 0; i < 4; ++i)
			raw->Value[i] &= (uint8) ~(clear >> (i * 8));
		CMaxDocument::SSaveOptions options;
		options.KeepBackup = false;
		return document.saveCopy(target, why, options);
	}
	return false;
}

/// The test scene with a made-up seam at a corner of its box box_plain: the triangle of the mesh of another node, box_hidden,
/// has a vertex on the corner and shares the smoothing group of one side of the box, whose normal the weld gives that vertex
/// when the sweep takes the box
class CSeamInTheTestScene
{
public:
	explicit CSeamInTheTestScene(const std::string &file = PIPELINE_MAX_TEST_SCENE)
	{
		if (!PMAXLOAD::loadMaxFile(file, m_Scene))
			return;
		Welded = findNode(*m_Scene.Scene, "box_hidden");
		Beside = findNode(*m_Scene.Scene, "box_plain");
		if (!Welded || !Beside)
			return;
		SCENELIB::SNodeTMCache tmCache;
		MESHEVAL::SEvalMesh mesh;
		if (!MESHEVAL::evalNodeMesh(*Beside, mesh) || mesh.Faces.empty())
			return;
		MAXMATH::Point3M pos;
		MAXMATH::QuatM rot;
		MAXMATH::ScaleValueM scale;
		MAXSCENE::readObjectOffset(Beside, pos, rot, scale);
		const MAXMATH::Matrix3M toWorld = MAXMATH::objectMatrix(MAXSCENE::getNodeTM(Beside, tmCache), pos, rot, scale);
		const MESHEVAL::SEvalFace &first = mesh.Faces[0];
		m_Group = first.SmGroup;
		CVector p[3];
		for (uint c = 0; c < 3; ++c)
		{
			const MAXMATH::Point3M corner = MAXMATH::transformPoint(mesh.Verts[first.V[c]], toWorld);
			p[c].set(corner.x, corner.y, corner.z);
		}
		m_Corner = p[0];
		SideNormal = ((p[1] - p[0]) ^ (p[2] - p[1])).normed();
		// a side of a box is flat, in a smoothing group of its own
		Ready = m_Group != 0 && (SideNormal - NormalBefore).norm() > 0.1f;
	}

	~CSeamInTheTestScene()
	{
		m_Object.reset();
		PMAXLOAD::freeLoadedMax(m_Scene);
	}

	/// Gives the node beside the seam a new object of a class the library does not type
	void giveObject(TSClassId superClass, const NLMISC::CClassId &cid)
	{
		m_Object.reset(PMAXLOAD::sceneRegistry()->createUnknown(m_Scene.Scene, superClass, cid, ucstring("made"), ucstring("made.dlo"), ucstring("made")));
		Beside->setReference(1, dynamic_cast<CReferenceMaker *>(m_Object.get()));
	}

	/// Welds the vertex at the corner and gives its normal; messages gets what the weld says
	CVector weldedNormal(std::string &messages)
	{
		std::vector<IFACEBUILD::SMeshInterface> interfaces(1);
		interfaces[0].Verts.push_back(ringVert(m_Corner, CVector::I));
		interfaces[0].Verts.push_back(ringVert(m_Corner + CVector(0.1f, 0.f, 0.f), CVector::I));
		interfaces[0].Verts.push_back(ringVert(m_Corner + CVector(0.f, 0.1f, 0.f), CVector::I));
		NL3D::CMesh::CMeshBuild mbuild;
		triangleBuild(mbuild, m_Corner, m_Corner + CVector(0.f, 0.f, 5.f), m_Corner + CVector(0.f, 5.f, 5.f));
		mbuild.Faces[0].SmoothGroup = m_Group;
		mbuild.Faces[0].Corner[0].Normal = NormalBefore;
		SCENELIB::SNodeTMCache tmCache;
		testing::internal::CaptureStderr();
		IFACEBUILD::applyUsingSceneNormals(*Welded, interfaces, mbuild, MAXSCENE::SPluginMatrix(), Threshold, tmCache);
		messages = testing::internal::GetCapturedStderr();
		return mbuild.Faces[0].Corner[0].Normal;
	}

	CNodeImpl *node(const std::string &name) { return findNode(*m_Scene.Scene, name); }
	CScene &scene() { return *m_Scene.Scene; }

	CNodeImpl *Welded = nullptr;
	CNodeImpl *Beside = nullptr;
	/// The normal of the side of the box that shares the smoothing group
	CVector SideNormal;
	/// The scene is loaded and has the two boxes
	bool Ready = false;

private:
	CSeamInTheTestScene(const CSeamInTheTestScene &) = delete;
	CSeamInTheTestScene &operator=(const CSeamInTheTestScene &) = delete;

	PMAXLOAD::SLoadedMax m_Scene;
	std::unique_ptr<CSceneClass> m_Object;
	CVector m_Corner;
	uint32 m_Group = 0;
};

#define EXPECT_NORMAL(expected, normal) EXPECT_LT(((normal) - (expected)).norm(), 1e-5f) << (normal).toString()

} /* anonymous namespace */

// A mesh gives a seam its faces whether it is exported or not: a mesh flagged not to export is kept in a file as the other side
// of a seam
TEST(CUTMaxWeldFromTheScene, AMeshFlaggedNotToExportGivesItsFaces)
{
	CSeamInTheTestScene seam;
	ASSERT_TRUE(seam.Ready);
	std::string messages;
	EXPECT_NORMAL(seam.SideNormal, seam.weldedNormal(messages));

	std::string why;
	NODEPROPS::CMaxNodeProps props(seam.Beside);
	ASSERT_TRUE(props.set(NLSCENEPROPS::DontExport, NLSCENEPROPS::CPropValue::fromBool(true), why)) << why;
	EXPECT_EQ(IFACEBUILD::SweepTaken, IFACEBUILD::sweepRule(*seam.Beside));
	EXPECT_NORMAL(seam.SideNormal, seam.weldedNormal(messages));
	EXPECT_EQ(std::string::npos, messages.find("'box_plain'")) << messages;
}

// A Biped Object beside a seam does not change its normals and is no part of it a warning names, on its own or under a
// modifier; an object of another class the export does not build is named
TEST(CUTMaxWeldFromTheScene, ABipedObjectIsLeftOut)
{
	CSeamInTheTestScene seam;
	ASSERT_TRUE(seam.Ready);
	std::string messages;
	seam.giveObject(PMAX_EXPORT_IDS::SCLASS_GEOMOBJECT, PMAX_EXPORT_IDS::CLASSID_BIPED_OBJECT);
	EXPECT_EQ(IFACEBUILD::SweepBipedObject, IFACEBUILD::sweepRule(*seam.Beside));
	EXPECT_NORMAL(NormalBefore, seam.weldedNormal(messages));
	EXPECT_EQ(std::string::npos, messages.find("'box_plain'")) << messages;

	CNodeImpl *unwrapped = seam.node("unwrap_box");
	ASSERT_TRUE(unwrapped != nullptr);
	CDerivedObject *stack = dynamic_cast<CDerivedObject *>(unwrapped->getReference(1));
	ASSERT_TRUE(stack != nullptr);
	EXPECT_EQ(IFACEBUILD::SweepTaken, IFACEBUILD::sweepRule(*unwrapped));
	bool replaced = false;
	for (uint r = 0; r < stack->nbReferences(); ++r)
	{
		if (stack->getReference(r) && stack->getReference(r) == dynamic_cast<CReferenceMaker *>(stack->baseObject()))
		{
			stack->setReference(r, seam.Beside->getReference(1));
			replaced = true;
			break;
		}
	}
	ASSERT_TRUE(replaced);
	EXPECT_EQ(IFACEBUILD::SweepBipedObject, IFACEBUILD::sweepRule(*unwrapped));

	seam.giveObject(PMAX_EXPORT_IDS::SCLASS_GEOMOBJECT, NLMISC::CClassId(0x00009126, 0x00000000));
	EXPECT_EQ(IFACEBUILD::SweepTaken, IFACEBUILD::sweepRule(*seam.Beside));
	EXPECT_NORMAL(NormalBefore, seam.weldedNormal(messages));
	EXPECT_NE(std::string::npos, messages.find("'box_plain' (its mesh is not evaluated)")) << messages;
}

// A helper that is not renderable is left out and not named; a renderable one may be a mesh of the scene, and is named when the
// export cannot tell. A mesh that is not renderable gives its faces.
TEST(CUTMaxWeldFromTheScene, AHelperThatIsNotRenderableIsLeftOut)
{
	const NLMISC::CClassId helper(0x5e3a1f20, 0x1b7c4d11);
	std::string messages, why;
	{
		CSeamInTheTestScene seam;
		ASSERT_TRUE(seam.Ready);
		EXPECT_TRUE(seam.Beside->isRenderable());
		seam.giveObject(PMAX_EXPORT_IDS::SCLASS_HELPER, helper);
		EXPECT_EQ(IFACEBUILD::SweepTaken, IFACEBUILD::sweepRule(*seam.Beside));
		EXPECT_NORMAL(NormalBefore, seam.weldedNormal(messages));
		EXPECT_NE(std::string::npos, messages.find("'box_plain' (its mesh is not evaluated)")) << messages;
		// the helpers of the program convert to no mesh, renderable or not
		CNodeImpl *dummy = seam.node("Dummy01");
		ASSERT_TRUE(dummy != nullptr);
		EXPECT_EQ(IFACEBUILD::SweepNoMesh, IFACEBUILD::sweepRule(*dummy));
		EXPECT_EQ(std::string::npos, messages.find("'Dummy01'")) << messages;
	}

	NLUTPIPELINE::CScratchDir scratch("weld_renderable");
	const std::string off = scratch.dir() + "off.max", others = scratch.dir() + "others.max";
	ASSERT_TRUE(saveWithoutRenderFlags(off, "box_plain", 0x00008000, why)) << why;
	ASSERT_TRUE(saveWithoutRenderFlags(others, "box_plain", 0x00004600, why)) << why;
	{
		CSeamInTheTestScene seam(off);
		ASSERT_TRUE(seam.Ready);
		EXPECT_FALSE(seam.Beside->isRenderable());
		EXPECT_EQ(IFACEBUILD::SweepTaken, IFACEBUILD::sweepRule(*seam.Beside));
		EXPECT_NORMAL(seam.SideNormal, seam.weldedNormal(messages));
		seam.giveObject(PMAX_EXPORT_IDS::SCLASS_HELPER, helper);
		EXPECT_EQ(IFACEBUILD::SweepHelperNotRenderable, IFACEBUILD::sweepRule(*seam.Beside));
		EXPECT_NORMAL(NormalBefore, seam.weldedNormal(messages));
		EXPECT_EQ(std::string::npos, messages.find("'box_plain'")) << messages;
	}
	{
		// the other flags (the shadows, and the one most nodes that are not renderable have clear with it) do not decide it
		CSeamInTheTestScene seam(others);
		ASSERT_TRUE(seam.Ready);
		EXPECT_TRUE(seam.Beside->isRenderable());
		seam.giveObject(PMAX_EXPORT_IDS::SCLASS_HELPER, helper);
		EXPECT_EQ(IFACEBUILD::SweepTaken, IFACEBUILD::sweepRule(*seam.Beside));
		EXPECT_NORMAL(NormalBefore, seam.weldedNormal(messages));
		EXPECT_NE(std::string::npos, messages.find("'box_plain' (its mesh is not evaluated)")) << messages;
	}
}

// The faces of a mesh linked under a node whose transform is not read are not where they are in the scene: they are left out,
// and the mesh is named with that node. One linked under a node with keys is placed by the value of those keys at the time the
// scene is read at, between two keys too, and is not named.
TEST(CUTMaxWeldFromTheScene, AMeshWhosePlaceIsNotReadIsNamed)
{
	CSeamInTheTestScene seam;
	ASSERT_TRUE(seam.Ready);
	CNodeImpl *linked = seam.node("dummy_link"); // its transform controller is a Link Constraint
	ASSERT_TRUE(linked != nullptr);
	seam.Beside->setParent(linked);
	std::string messages;
	EXPECT_NORMAL(NormalBefore, seam.weldedNormal(messages));
	EXPECT_NE(std::string::npos, messages.find("'box_plain' (its parent 'dummy_link' has a transform that is not read)")) << messages;

	CNodeImpl *keyed = seam.node("anim_box"); // its position has keys: at frame 25, between two of them, it is on their curve
	ASSERT_TRUE(keyed != nullptr);
	seam.Beside->setParent(keyed);
	std::string why;
	ASSERT_TRUE(seam.scene().setGivenFrame(25, why)) << why;
	seam.weldedNormal(messages);
	EXPECT_EQ(std::string::npos, messages.find("'box_plain' (")) << messages; // placed by the keys of its parent, so not named
}

namespace {

/// Builds the shape of a part of the test scene whose interface file is the test scene itself (the borders of its planes are the
/// polygons), with the normals of the scene; messages gets what the export says. interfaceFile is the path the part stores
void buildPartWeldedToTheTestScene(const NLUTPIPELINE::CScratchDir &scratch, std::string &messages, const std::string &interfaceFile = "R:\\graphics\\seam.max")
{
	std::vector<NLUTPIPELINE::SPropEdit> edits;
	edits.push_back(NLUTPIPELINE::SPropEdit("uv_offset", "interface.file", NLSCENEPROPS::CPropValue::fromString(interfaceFile)));
	edits.push_back(NLUTPIPELINE::SPropEdit("uv_offset", "interface.threshold", NLSCENEPROPS::CPropValue::fromFloat(Threshold)));
	edits.push_back(NLUTPIPELINE::SPropEdit("uv_offset", "interface.normals_from_scene", NLSCENEPROPS::CPropValue::fromBool(true)));
	std::string why;
	ASSERT_TRUE(NLUTPIPELINE::editCopy(PIPELINE_MAX_TEST_SCENE, scratch.dir() + "part.max", edits, why)) << why;
	ASSERT_TRUE(NLMISC::CFile::copyFile(scratch.dir() + "seam.max", PIPELINE_MAX_TEST_SCENE));
	MAXSHAPE::setDatabaseRoot(scratch.dir());
	PMAXLOAD::SLoadedMax scene;
	ASSERT_TRUE(PMAXLOAD::loadMaxFile(scratch.dir() + "part.max", scene));
	MAXSHAPE::SSceneBuildOptions options;
	options.OnlyNodes.push_back(findNode(*scene.Scene, "uv_offset"));
	MAXSHAPE::SSceneShapes shapes;
	testing::internal::CaptureStderr();
	MAXSHAPE::buildSceneShapes(scene, options, shapes);
	messages = testing::internal::GetCapturedStderr();
	EXPECT_EQ(1u, shapes.Shapes.size());
	PMAXLOAD::freeLoadedMax(scene);
	IFACEBUILD::clearInterfaceCache();
	PMAXLOAD::dropCachedFile(scratch.dir() + "seam.max");
	DBPATH::reset();
}

/// The line of the messages that has the text, empty when none has
std::string lineWith(const std::string &messages, const std::string &text)
{
	const size_t at = messages.find(text);
	if (at == std::string::npos)
		return std::string();
	const size_t start = messages.rfind('\n', at) == std::string::npos ? 0 : messages.rfind('\n', at) + 1;
	return messages.substr(start, messages.find('\n', at) - start);
}

} /* anonymous namespace */

// The shape export of a mesh that takes the normals of its weld from the scene names the nodes of the scene whose faces it does
// not have (a Circle, which is not built), and none that converts to no mesh (a dummy, a light, a target) or whose faces it has
TEST(CUTMaxWeldFromTheScene, TheShapeExportNamesTheNodesItDoesNotEvaluate)
{
	NLUTPIPELINE::CScratchDir scratch("weld_not_evaluated");
	std::string messages;
	ASSERT_NO_FATAL_FAILURE(buildPartWeldedToTheTestScene(scratch, messages));
	const std::string said = "WARNING: node 'uv_offset': the normals of its interface weld are taken without the faces of nodes of the scene";
	const std::string line = lineWith(messages, said);
	ASSERT_FALSE(line.empty()) << messages;
	EXPECT_NE(std::string::npos, line.find("'Circle01' (its mesh is not evaluated)")) << line;
	EXPECT_EQ(std::string::npos, line.find("'Dummy01'")) << line;
	EXPECT_EQ(std::string::npos, line.find("'light_")) << line;
	EXPECT_EQ(std::string::npos, line.find("'box_plain'")) << line;
	EXPECT_EQ(messages.find(said), messages.rfind(said)) << "said once";
}

// A part whose interface file is not found is said with the path to store: for a path of the network share without the
// backslashes before its name, which some files hold, the path of the same file in the graphics folder; for another one that
// the graphics folder has no such file
TEST(CUTMaxInterfaceWeld, AnInterfaceFileThatIsNotFoundIsSaidWithThePathToStore)
{
	NLUTPIPELINE::CScratchDir scratch("weld_not_found");
	const char *forms[] = { "amiga\\3d\\database\\seam.max", "\\amiga\\3d\\database\\seam.max" };
	for (size_t i = 0; i < 2; ++i)
	{
		std::string messages;
		ASSERT_NO_FATAL_FAILURE(buildPartWeldedToTheTestScene(scratch, messages, forms[i]));
		const std::string line = lineWith(messages, "WARNING: node 'uv_offset' is not welded: its interface file '" + std::string(forms[i]) + "' ");
		EXPECT_NE(std::string::npos, line.find("is a path of the network share of the database without the two backslashes before its name, which opens no file; ")) << messages;
		EXPECT_NE(std::string::npos, line.find(" has the file: store its path there, 'R:\\graphics\\seam.max' (pipeline_max_rewrite_assets share does it)")) << messages;
	}
	std::string messages;
	ASSERT_NO_FATAL_FAILURE(buildPartWeldedToTheTestScene(scratch, messages, "R:\\graphics\\none.max"));
	const std::string line = lineWith(messages, "WARNING: node 'uv_offset' is not welded: its interface file 'R:\\graphics\\none.max' is no file of the graphics folder '");
	EXPECT_NE(std::string::npos, line.find(": store the path of a file that is there, R:\\graphics\\...")) << messages;
	// the share as it was written is found
	ASSERT_NO_FATAL_FAILURE(buildPartWeldedToTheTestScene(scratch, messages, "\\\\Amiga\\3D\\Database\\seam.max"));
	EXPECT_EQ(std::string::npos, messages.find("is not welded")) << messages;
}

// A node of an interface file that gives no polygon is a mistake of the file and is named with the file, once: a closed mesh (a
// box), which has no border, and a shape without a face (an open line). One the export does not evaluate (a Circle) is named
// apart. A plane, which gives a polygon, is not named, nor is a dummy.
TEST(CUTMaxInterfaceWeld, ANodeOfAnInterfaceFileWithoutAPolygonIsNamed)
{
	NLUTPIPELINE::CScratchDir scratch("weld_no_polygon");
	std::string messages;
	ASSERT_NO_FATAL_FAILURE(buildPartWeldedToTheTestScene(scratch, messages));
	const std::string file = scratch.dir() + "seam.max";
	const std::string said = "ASSET ERROR: the interface file '" + file + "' has nodes that give no polygon: ";
	const std::string line = lineWith(messages, said);
	ASSERT_FALSE(line.empty()) << messages;
	EXPECT_NE(std::string::npos, line.find("'box_plain' (its faces are closed, without an open border)")) << line;
	EXPECT_NE(std::string::npos, line.find("'Line01' (it has no faces)")) << line;
	EXPECT_EQ(std::string::npos, line.find("'uv_offset'")) << line;
	EXPECT_EQ(std::string::npos, line.find("'Dummy01'")) << line;
	EXPECT_EQ(messages.find(said), messages.rfind(said)) << "said once";
	const std::string notEvaluated = lineWith(messages, "WARNING: the interface file '" + file + "' has nodes the export does not evaluate: ");
	EXPECT_NE(std::string::npos, notEvaluated.find("'Circle01'")) << messages;
}

// ---------------------------------------------------------------------------------------------
// The nodes linked under the parts of a biped

namespace {

/// The graphics folder with a closing slash, empty when NEL_GRAPHICS_DIR is not set
std::string graphicsFolder()
{
	const char *graphics = getenv("NEL_GRAPHICS_DIR");
	return graphics && *graphics ? NLMISC::CPath::standardizePath(graphics, true) : std::string();
}

} /* anonymous namespace */

// A mesh linked under the hand of an animated biped is where the modelling program has it at the time of the file, tick 0: the
// matrices of the hand and of the mesh box_arme_gauche under it, as the program lists them for two animations. Within half a
// millimeter and a turn of 0.001 (the pose is not the program's to the bit). The rigs of another walk are left as they are.
TEST(CUTMaxBipedPose, ANodeUnderABipedIsWhereTheProgramHasIt)
{
	if (graphicsFolder().empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	struct SCase
	{
		const char *File;
		const char *Node;
		float Rows[4][3];
	};
	const SCase cases[] = {
		{ "fy_hof_train_constitution_end.max", "Bip01 L Hand", { { 0.188088998f, -0.0375812352f, -0.981432796f }, { -0.966951728f, -0.182210177f, -0.178336486f }, { -0.172124952f, 0.982541203f, -0.0706109628f }, { 0.124403216f, 0.0370525904f, 0.929893494f } } },
		{ "fy_hof_train_constitution_end.max", "box_arme_gauche", { { -0.188089117f, 0.0375811867f, 0.981432796f }, { -0.966951668f, -0.182210237f, -0.178336591f }, { 0.172124997f, -0.982541025f, 0.070610933f }, { 0.118160024f, 0.0196213797f, 0.861929357f } } },
		{ "fy_hof_train_constitution_init.max", "Bip01 L Hand", { { 0.0604931302f, -0.150435939f, -0.986767173f }, { -0.994969308f, 0.0699975789f, -0.071667321f }, { 0.0798526853f, 0.986138582f, -0.14544481f }, { 0.21097827f, 0.0327568091f, 0.908096611f } } },
		{ "fy_hof_train_constitution_init.max", "box_arme_gauche", { { -0.0604932532f, 0.150435925f, 0.986767173f }, { -0.994969249f, 0.069997482f, -0.0716674253f }, { -0.0798525959f, -0.986138403f, 0.145444766f }, { 0.192857116f, 0.0131965224f, 0.842897177f } } },
	};
	for (const SCase &c : cases)
	{
		SCOPED_TRACE(std::string(c.File) + ": " + c.Node);
		PMAXLOAD::SLoadedMax lm;
		ASSERT_TRUE(PMAXLOAD::loadMaxFile(graphicsFolder() + "stuff/fyros/agents/actors/female/animation/anims/" + c.File, lm));
		sint32 ticks = -1;
		std::string why;
		ASSERT_TRUE(lm.Scene->readTime(ticks, why)) << why;
		EXPECT_EQ(0, ticks);
		CNodeImpl *node = findNode(*lm.Scene, c.Node);
		ASSERT_TRUE(node != nullptr);

		PMAX_RIG::clearRigState();
		CSceneClass *marker = node;
		PMAX_RIG::SBipedRig *held = &PMAX_RIG::g_bipedRigs[marker];
		PMAX_RIG::g_rig = held;
		SCENELIB::SNodeTMCache tmCache;
		BIPANIM::bipedPoseAt(lm.Scene->container(), ticks, tmCache.TM);
		EXPECT_EQ(1u, PMAX_RIG::g_bipedRigs.size());
		EXPECT_EQ(held, &PMAX_RIG::g_bipedRigs[marker]);
		EXPECT_EQ(held, PMAX_RIG::g_rig);
		PMAX_RIG::clearRigState();

		const MAXMATH::Matrix3M m = MAXSCENE::getNodeTM(node, tmCache);
		EXPECT_TRUE(tmCache.Gaps.empty());
		for (uint r = 0; r < 4; ++r)
			for (uint k = 0; k < 3; ++k)
				EXPECT_NEAR(c.Rows[r][k], m.m[r][k], r < 3 ? 0.001f : 0.0005f) << "row " << r << " column " << k;
		PMAXLOAD::freeLoadedMax(lm);
	}
}

// The parts of a character file that weld from the scene say nothing of the meshes under the hands and the head of its biped:
// they are in the sweep, where the biped has them. Of a biped that is linked under another node, which rides that node and is
// not placed, they are named.
TEST(CUTMaxBipedPose, TheMeshesUnderABipedAreInTheSweep)
{
	if (graphicsFolder().empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	MAXSHAPE::setDatabaseRoot(graphicsFolder());
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(PMAXLOAD::loadMaxFile(graphicsFolder() + "stuff/caravan/agents/actors/male/ca_hom_ingeneer.max", lm));
	CNodeImpl *box = findNode(*lm.Scene, "box_arme"), *com = findNode(*lm.Scene, "Bip01"), *part = findNode(*lm.Scene, "CA_HOM_ingeneer_armpad");
	ASSERT_TRUE(box && com && part);
	EXPECT_EQ(IFACEBUILD::SweepTaken, IFACEBUILD::sweepRule(*box));
	MAXSHAPE::SSceneBuildOptions options;
	options.OnlyNodes.push_back(part);
	const std::string said = "WARNING: node 'CA_HOM_ingeneer_armpad': the normals of its interface weld are taken without the faces of nodes of the scene";
	{
		MAXSHAPE::SSceneShapes shapes;
		testing::internal::CaptureStderr();
		MAXSHAPE::buildSceneShapes(lm, options, shapes);
		const std::string messages = testing::internal::GetCapturedStderr();
		EXPECT_EQ(1u, shapes.Shapes.size());
		EXPECT_EQ("", lineWith(messages, said));
		EXPECT_EQ(std::string::npos, messages.find("BipDriven Control")) << messages;
	}
	com->setParent(part);
	{
		MAXSHAPE::SSceneShapes shapes;
		testing::internal::CaptureStderr();
		MAXSHAPE::buildSceneShapes(lm, options, shapes);
		const std::string line = lineWith(testing::internal::GetCapturedStderr(), said);
		EXPECT_NE(std::string::npos, line.find("'box_arme' (its parent 'Bip01 R Hand' has a transform that is not read)")) << line;
	}
	PMAXLOAD::freeLoadedMax(lm);
	MAXSHAPE::resetSceneCaches();
	DBPATH::reset();
}

/* end of file */
