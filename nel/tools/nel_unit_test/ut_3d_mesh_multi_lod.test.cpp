/**
 * \file ut_3d_mesh_multi_lod.test.cpp
 * \brief The slot an instance of a multi LOD mesh draws, without a driver: the one the load balancing chooses by the
 * distance of the camera, and the one a tool forces.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
 */

// NeL - MMORPG Framework <https://wiki.ryzom.dev/>
// Copyright (C) 2026  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as
// published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.

#include <gtest/gtest.h>

#include <nel/misc/matrix.h>
#include <nel/misc/smart_ptr.h>

#include <nel/3d/load_balancing_trav.h>
#include <nel/3d/material.h>
#include <nel/3d/mesh.h>
#include <nel/3d/mesh_multi_lod.h>
#include <nel/3d/mesh_multi_lod_instance.h>
#include <nel/3d/scene.h>
#include <nel/3d/shape_bank.h>
#include <nel/3d/transform_shape.h>
#include <nel/3d/u_instance.h>

namespace {

/// The slots of the test shape end at these distances
const float s_DistMax[3] = { 10.f, 20.f, 30.f };

/// A mesh of one slot of the test shape: as many triangles as the slot has, so that the slots are told apart
NL3D::CMeshGeom *slotGeom(uint triangles)
{
	NL3D::CMesh::CMeshBuild build;
	build.VertexFlags = NL3D::CVertexBuffer::PositionFlag;
	build.Vertices.push_back(NLMISC::CVector(0.f, 0.f, 0.f));
	build.Vertices.push_back(NLMISC::CVector(1.f, 0.f, 0.f));
	build.Vertices.push_back(NLMISC::CVector(0.f, 0.f, 1.f));
	build.Vertices.push_back(NLMISC::CVector(1.f, 0.f, 1.f));
	build.Faces.resize(triangles);
	for (uint f = 0; f < triangles; ++f)
	{
		build.Faces[f].MaterialId = 0;
		for (uint k = 0; k < 3; ++k)
			build.Faces[f].Corner[k].Vertex = (sint32)((f + k) % 4);
	}
	NL3D::CMeshGeom *geom = new NL3D::CMeshGeom();
	geom->build(build, 1);
	return geom;
}

/// A multi LOD mesh of three slots without blends
NL3D::CMeshMultiLod *threeSlots()
{
	NL3D::CMeshMultiLod::CMeshMultiLodBuild build;
	build.BaseMesh.Materials.resize(1);
	build.BaseMesh.Materials[0].initUnlit();
	build.LodMeshes.resize(3);
	for (uint l = 0; l < 3; ++l)
	{
		build.LodMeshes[l].MeshGeom = slotGeom(4 - l);
		build.LodMeshes[l].DistMax = s_DistMax[l];
		build.LodMeshes[l].BlendLength = 0.f;
		build.LodMeshes[l].Flags = 0;
	}
	NL3D::CMeshMultiLod *mesh = new NL3D::CMeshMultiLod();
	mesh->build(build);
	return mesh;
}

/// A scene without a driver with one instance of the test shape at the origin, and the load balancing of a frame for a
/// camera at a distance from it
class CLodScene
{
public:
	CLodScene()
	{
		NL3D::CScene::registerBasics();
		m_Scene = new NL3D::CScene(false);
		m_Scene->initDefaultRoots();
		m_Scene->setShapeBank(&m_Bank);
		m_Bank.add("ut_three_slots.shape", threeSlots());
		// the polygons each model asks for at its distance, without a budget
		m_Scene->getLoadBalancingTrav().PolygonBalancingMode = NL3D::CLoadBalancingGroup::PolygonBalancingOff;
		Instance = dynamic_cast<NL3D::CMeshMultiLodInstance *>(m_Scene->createInstance("ut_three_slots.shape"));
	}
	~CLodScene()
	{
		if (Instance)
			m_Scene->deleteInstance(Instance);
		delete m_Scene;
	}

	/// The slot the instance draws after the load balancing of a frame with the camera at this distance
	uint slotAt(float distance)
	{
		NL3D::CLoadBalancingTrav &trav = m_Scene->getLoadBalancingTrav();
		NLMISC::CMatrix camera;
		camera.identity();
		camera.setPos(NLMISC::CVector(0.f, -distance, 0.f));
		trav.CamMatrix = camera;
		// (each call is a frame of its own: the count of the first pass is taken once a frame)
		m_Scene->animate(m_Time);
		m_Time += 0.1;
		trav.clearVisibleList();
		trav.addVisibleModel(Instance);
		trav.traverse();
		return Instance->getLod0();
	}

	NL3D::CMeshMultiLodInstance *Instance;

private:
	NL3D::CShapeBank m_Bank;
	NL3D::CScene *m_Scene;
	double m_Time = 1.0;
};

} // namespace

// The load balancing chooses the slot by the distance of the camera; a forced slot is drawn at any distance, a slot
// beyond the last is the last, and the choice of the load balancing comes back when the slot is no longer forced
TEST(CUT3DMeshMultiLod, aForcedSlotIsDrawnAtAnyDistance)
{
	CLodScene scene;
	ASSERT_TRUE(scene.Instance != nullptr);
	EXPECT_EQ(-1, scene.Instance->getForcedLod());

	// as the engine chooses: the slot whose range of distances holds the camera
	EXPECT_EQ(0u, scene.slotAt(1.f));
	EXPECT_EQ(1u, scene.slotAt(15.f));
	EXPECT_EQ(2u, scene.slotAt(25.f));

	// forced: at any distance
	for (sint slot = 0; slot < 3; ++slot)
	{
		scene.Instance->setForcedLod(slot);
		EXPECT_EQ(slot, scene.Instance->getForcedLod());
		EXPECT_EQ((uint)slot, scene.slotAt(1.f)) << "slot " << slot << " near";
		EXPECT_EQ((uint)slot, scene.slotAt(15.f)) << "slot " << slot;
		EXPECT_EQ((uint)slot, scene.slotAt(25.f)) << "slot " << slot << " far";
	}
	// a slot the shape does not have is its last
	scene.Instance->setForcedLod(7);
	EXPECT_EQ(2u, scene.slotAt(1.f));

	// no longer forced: the choice of the engine again (any negative number is none)
	scene.Instance->setForcedLod(-5);
	EXPECT_EQ(-1, scene.Instance->getForcedLod());
	EXPECT_EQ(0u, scene.slotAt(1.f));
	EXPECT_EQ(2u, scene.slotAt(25.f));
}

// The user interface of an instance reaches the same switches, and leaves a model that is no multi LOD mesh alone
TEST(CUT3DMeshMultiLod, theUserInstanceForcesTheSlot)
{
	CLodScene scene;
	ASSERT_TRUE(scene.Instance != nullptr);
	NL3D::UInstance instance(scene.Instance);
	EXPECT_EQ(-1, instance.getForcedLod());
	EXPECT_FALSE(instance.getCoarseMeshAsMesh());
	instance.setForcedLod(1);
	instance.setCoarseMeshAsMesh(true);
	EXPECT_EQ(1, scene.Instance->getForcedLod());
	EXPECT_TRUE(scene.Instance->getCoarseMeshAsMesh());
	EXPECT_EQ(1u, scene.slotAt(25.f));
	instance.setForcedLod(-1);
	EXPECT_EQ(2u, scene.slotAt(25.f));

	NL3D::UInstance none;
	none.setForcedLod(2);
	EXPECT_EQ(-1, none.getForcedLod());
	EXPECT_FALSE(none.getCoarseMeshAsMesh());
}
