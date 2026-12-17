/**
 * \file ut_max_interface_weld.test.cpp
 * \brief The weld of a mesh to the polygons of an interface file (IFACEBUILD): a vertex welds to the nearest interface
 * vertex within the threshold, of all the polygons of the file, and to the first of equal distances. A vertex on each of
 * two interface vertices closer to each other than the threshold welds to its own, position, normal and MRM link; a
 * vertex within the threshold of two takes the nearer whatever their order. Made-up polygons and meshes; no file is read.
 * Always run.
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
#include <nel/misc/vector.h>

#include <nel/3d/mesh.h>

#include <vector>

#include "../3d/pipeline_max_export_shape/interface_build.h"
#include "../3d/pipeline_max_export_common/max_scene.h"

using NLMISC::CVector;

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

/* end of file */
