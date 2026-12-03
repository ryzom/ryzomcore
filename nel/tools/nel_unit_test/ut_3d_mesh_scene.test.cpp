/**
 * \file ut_3d_mesh_scene.test.cpp
 * \brief A mesh without geometry and a scene released in the middle of a render.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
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

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cfloat>
#include <cstring>
#include <new>
#include <thread>

#include <nel/misc/mem_stream.h>

#include <nel/3d/flare_shape.h>
#include <nel/3d/mesh.h>
#include <nel/3d/scene.h>
#include <nel/3d/transform.h>

// A mesh built from no vertex and no face (an open spline converts to one) has no matrix block: it must not take the
// mesh block rendering, which draws the first matrix block. The geometry is made in memory that holds a pattern, as
// a heap block can: a flag the empty build leaves unset would have it.
TEST(CUT3DMeshScene, emptyMeshTakesNoMeshBlockRendering)
{
	void *memory = ::operator new(sizeof(NL3D::CMeshGeom));
	memset(memory, 0xff, sizeof(NL3D::CMeshGeom));
	NL3D::CMeshGeom *geom = new (memory) NL3D::CMeshGeom();
	NL3D::CMesh::CMeshBuild build;
	geom->build(build, 0);
	EXPECT_EQ(geom->getNbMatrixBlock(), 0u);
	EXPECT_FALSE(geom->supportMeshBlockRendering()) << "an empty mesh would be drawn by its first matrix block, which it does not have";
	geom->~CMeshGeom();
	::operator delete(memory);
}

// A geometry built again empty after a build of one triangle (whose single matrix block took the mesh block rendering)
// no longer takes it: the empty build resets what the earlier build set
TEST(CUT3DMeshScene, aMeshBuiltAgainEmptyTakesNoMeshBlockRendering)
{
	NL3D::CMeshGeom geom;
	NL3D::CMesh::CMeshBuild triangle;
	triangle.VertexFlags = NL3D::CVertexBuffer::PositionFlag;
	triangle.Vertices.push_back(NLMISC::CVector(0.f, 0.f, 0.f));
	triangle.Vertices.push_back(NLMISC::CVector(1.f, 0.f, 0.f));
	triangle.Vertices.push_back(NLMISC::CVector(0.f, 0.f, 1.f));
	triangle.Faces.resize(1);
	triangle.Faces[0].MaterialId = 0;
	for (uint k = 0; k < 3; ++k)
		triangle.Faces[0].Corner[k].Vertex = (sint32)k;
	geom.build(triangle, 1);
	ASSERT_EQ(geom.getNbMatrixBlock(), 1u);
	ASSERT_TRUE(geom.supportMeshBlockRendering()) << "the precondition: one matrix block with one render pass takes the mesh block rendering";
	NL3D::CMesh::CMeshBuild empty;
	geom.build(empty, 0);
	EXPECT_EQ(geom.getNbMatrixBlock(), 0u);
	EXPECT_FALSE(geom.supportMeshBlockRendering()) << "the empty geometry keeps the flags of the triangle";
}

// A scene released while a render has begun and not ended (an exception left the render) deletes its models and
// returns: the deletions a render defers until its end must not wait for it then
TEST(CUT3DMeshScene, sceneReleasedDuringARenderEnds)
{
	NL3D::CScene::registerBasics();
	NL3D::CScene *scene = new NL3D::CScene(false);
	scene->initDefaultRoots();
	scene->createModel(NL3D::TransformId);
	scene->createModel(NL3D::TransformId);
	scene->beginPartRender();
	ASSERT_TRUE(scene->isRendering());
	// Before the fix the release took the same model again and again, its list growing until the memory ran out: a
	// release that has not returned in a second stops the program here, with the failure
	std::atomic<bool> released(false);
	std::thread release([scene, &released]() {
		scene->release();
		released = true;
	});
	for (uint i = 0; i < 100 && !released; ++i)
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	if (!released)
	{
		fprintf(stderr, "CUT3DMeshScene.sceneReleasedDuringARenderEnds: the release did not return within a second (it defers the deletions to "
		                "an end of render that never comes): the test program stops\n");
		fflush(stderr);
		std::_Exit(1);
	}
	release.join();
	EXPECT_FALSE(scene->isRendering());
	delete scene;
}

// A flare at an infinite distance (a sun) stores no view distance: read back into memory that holds a pattern, it is
// seen from any distance, not from the distance the memory happened to hold
TEST(CUT3DMeshScene, aFlareAtAnInfiniteDistanceHasNoViewDistance)
{
	NL3D::CFlareShape infinite;
	infinite.setFlareAtInfiniteDist(true);
	NLMISC::CMemStream out;
	out.serial(infinite);
	void *memory = ::operator new(sizeof(NL3D::CFlareShape));
	memset(memory, 0, sizeof(NL3D::CFlareShape));
	NL3D::CFlareShape *read = new (memory) NL3D::CFlareShape();
	NLMISC::CMemStream in(true);
	in.fill(out.buffer(), out.length());
	in.serial(*read);
	EXPECT_TRUE(read->getFlareAtInfiniteDist());
	EXPECT_EQ(FLT_MAX, read->getMaxViewDist()) << "the flare would be skipped beyond the distance the memory held";
	read->~CFlareShape();
	::operator delete(memory);
}
