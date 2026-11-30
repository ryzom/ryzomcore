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

#include <cstring>
#include <new>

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
	scene->release();
	EXPECT_FALSE(scene->isRendering());
	delete scene;
}
