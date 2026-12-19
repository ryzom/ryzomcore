/**
 * \file ut_mtled_viewport.it.cpp
 * \brief The drivers in a window they did not create, as in the editor, without showing anything: a
 * child of a top level window that is never shown. The view draws the test sphere, the sample
 * renderer draws materials into a render target.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 */

/*
 * Copyright (C) 2026 by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE. If not, see
 * <http://www.gnu.org/licenses/>.
 */

#include <QApplication>
#include <QByteArray>
#include <QElapsedTimer>
#include <QImage>
#include <QPainter>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSplitter>
#include <QStackedWidget>
#include <QString>
#include <QSurfaceFormat>
#include <QVBoxLayout>
#include <QWidget>
#include <QWindow>

#include "viewport/hidden_window.h"
#include "test_tree.h"
#include "viewport/preview_material.h"
#include "viewport/sample_renderer.h"
#include "viewport/test_sphere.h"
#include "viewport/viewport_core.h"
#include "viewport/viewport_widget.h"

#include <nel/misc/bitmap.h>
#include <nel/misc/common.h>
#include <nel/misc/file.h>

#include <nel/3d/material.h>
#include <nel/3d/mesh.h>
#include <nel/3d/mesh_multi_lod.h>
#include <nel/3d/texture_mem.h>
#include <nel/3d/u_driver.h>

#include <cstdlib>
#include <cstring>
#include <functional>
#include <iostream>
#include <vector>

#include <gtest/gtest.h>

#ifdef NL_OS_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {

bool samePixel(const NLMISC::CBitmap &bitmap, uint x, uint y, const NLMISC::CRGBA &colour, int tolerance)
{
	const NLMISC::CRGBA pixel = bitmap.getPixelColor(x, y);
	return std::abs((int)pixel.R - colour.R) <= tolerance && std::abs((int)pixel.G - colour.G) <= tolerance
	    && std::abs((int)pixel.B - colour.B) <= tolerance;
}

/// Not one colour: the sphere is drawn.
bool isUniform(const NLMISC::CBitmap &bitmap)
{
	const NLMISC::CRGBA first = bitmap.getPixelColor(0, 0);
	for (uint y = 0; y < bitmap.getHeight(); y += 3)
	{
		for (uint x = 0; x < bitmap.getWidth(); x += 3)
		{
			if (!samePixel(bitmap, x, y, first, 2))
				return false;
		}
	}
	return true;
}

void savePicture(const NLMISC::CBitmap &bitmap, const QString &name)
{
	CSampleRenderer::toImage(bitmap).save(testOutputDir() + "/" + name);
}

/// The view and the samples with one driver, in a hidden window.
void checkDriver(TViewportDriver driver)
{
#ifdef NL_OS_WINDOWS
	const uint32 size = 256;
	CHiddenWindow window(size, size);
	ASSERT_TRUE(window.isValid());

	CViewportCore core;
	core.setTestObjectVisible(true);
	SViewportOptions options;
	core.setOptions(options);
	std::string error;
	if (!core.init(driver, window.child(), size, size, error))
	{
		// a build without this driver has no library of it beside the test; anything else fails
		if (error.find("cannot be loaded") != std::string::npos)
			GTEST_SKIP() << error;
		FAIL() << error;
	}
	EXPECT_TRUE(core.isReady());

	// the view: the sphere in the middle, the background in the corner
	ASSERT_TRUE(core.render(false));
	NLMISC::CBitmap frame;
	core.readBack(frame);
	ASSERT_EQ(frame.getWidth(), size);
	ASSERT_EQ(frame.getHeight(), size);
	savePicture(frame, QString("view_%1.png").arg(viewportDriverName(driver)));
	EXPECT_TRUE(samePixel(frame, 2, 2, options.Background, 2));
	EXPECT_FALSE(samePixel(frame, size / 2, size / 2, options.Background, 8));
	core.render(true);

	// an opaque sample on the plain background
	CSampleRenderer samples;
	samples.setDriver(core.driver(), driver);
	NLMISC::CBitmap sample;
	ASSERT_TRUE(samples.render(testObjectMaterial(), 128, sample, error)) << error;
	ASSERT_EQ(sample.getWidth(), 128u);
	savePicture(sample, QString("sample_%1_lit.png").arg(viewportDriverName(driver)));
	EXPECT_FALSE(isUniform(sample));
	EXPECT_TRUE(samePixel(sample, 1, 1, CSampleRenderer::Background, 2));
	EXPECT_FALSE(samePixel(sample, 64, 64, CSampleRenderer::Background, 8));
	// lit from the upper left: brighter there than at the lower right
	const NLMISC::CRGBA upperLeft = sample.getPixelColor(48, 44);
	const NLMISC::CRGBA lowerRight = sample.getPixelColor(84, 88);
	EXPECT_GT(upperLeft.R + upperLeft.G + upperLeft.B, lowerRight.R + lowerRight.G + lowerRight.B);

	// unlit, blended: on the checker, which shows through
	NL3D::CMaterial glass;
	glass.initUnlit();
	glass.setColor(NLMISC::CRGBA(40, 120, 220, 128));
	glass.setBlend(true);
	glass.setSrcBlend(NL3D::CMaterial::srcalpha);
	glass.setDstBlend(NL3D::CMaterial::invsrcalpha);
	glass.setZWrite(false);
	ASSERT_TRUE(samples.render(glass, 128, sample, error)) << error;
	savePicture(sample, QString("sample_%1_blended.png").arg(viewportDriverName(driver)));
	// eight checks across, the light one at the top left
	EXPECT_TRUE(samePixel(sample, 1, 1, CSampleRenderer::CheckerLight, 2));
	EXPECT_TRUE(samePixel(sample, 17, 1, CSampleRenderer::CheckerDark, 2));
	EXPECT_TRUE(samePixel(sample, 1, 126, CSampleRenderer::CheckerDark, 2));
	// the sphere mixes its colour with the checks behind it: two shades of blue in the middle
	const NLMISC::CRGBA overDark = sample.getPixelColor(56, 56);
	const NLMISC::CRGBA overLight = sample.getPixelColor(72, 56);
	EXPECT_GT(overDark.B, overDark.R);
	EXPECT_NE(overDark.R, overLight.R);

	// textured, unlit: red and white checks from memory, both on the sphere
	NL3D::CMaterial textured;
	textured.initUnlit();
	const uint checks = 8;
	uint8 *pixels = new uint8[checks * checks * 4];
	for (uint i = 0; i < checks * checks; ++i)
	{
		const bool white = ((i % checks) + (i / checks)) & 1;
		pixels[i * 4 + 0] = white ? 255 : 220;
		pixels[i * 4 + 1] = white ? 255 : 30;
		pixels[i * 4 + 2] = white ? 255 : 30;
		pixels[i * 4 + 3] = 255;
	}
	NL3D::CTextureMem *texture = new NL3D::CTextureMem(pixels, checks * checks * 4, true, false, checks, checks);
	texture->setFilterMode(NL3D::ITexture::Nearest, NL3D::ITexture::NearestMipMapOff);
	textured.setTexture(0, texture);
	ASSERT_TRUE(samples.render(textured, 128, sample, error)) << error;
	savePicture(sample, QString("sample_%1_textured.png").arg(viewportDriverName(driver)));
	int red = 0, white = 0;
	for (uint y = 32; y < 96; ++y)
	{
		for (uint x = 32; x < 96; ++x)
		{
			const NLMISC::CRGBA pixel = sample.getPixelColor(x, y);
			red += (pixel.R > 180 && pixel.G < 80) ? 1 : 0;
			white += (pixel.R > 200 && pixel.G > 200 && pixel.B > 200) ? 1 : 0;
		}
	}
	EXPECT_GT(red, 200);
	EXPECT_GT(white, 200);

	// a grey picture of 8 bits in a slot, as the view loads it: NeL reads it as an alpha texture, without color. The
	// OpenGL driver uploads it as GL_ALPHA8, whose color reads black in the texture stages, as Select Texture shows it
	// (Direct3D uploads D3DFMT_A8 the same way; the OpenGL 3 driver replicates the grey into the color)
	{
		const QString file = testOutputDir() + "/grey_200.tga";
		NLMISC::CBitmap grey;
		grey.resize(8, 8, NLMISC::CBitmap::Alpha);
		memset(&grey.getPixels()[0], 200, 8 * 8);
		NLMISC::COFile out;
		ASSERT_TRUE(out.open(file.toUtf8().constData()));
		ASSERT_TRUE(grey.writeTGA(out, 8));
		out.close();
		NL3D::CMaterial greyMaterial;
		greyMaterial.initUnlit();
		greyMaterial.setColor(NLMISC::CRGBA::White);
		greyMaterial.setTexture(0, new CPreviewTextureFile(file.toUtf8().constData()));
		ASSERT_TRUE(samples.render(greyMaterial, 128, sample, error)) << error;
		savePicture(sample, QString("sample_%1_grey_texture.png").arg(viewportDriverName(driver)));
		const NLMISC::CRGBA centre = sample.getPixelColor(64, 64);
		::testing::Test::RecordProperty("grey_texture_color", NLMISC::toString("%u %u %u", centre.R, centre.G, centre.B));
		std::cout << "the color of a grey texture with the " << viewportDriverName(driver) << " driver: " << (int)centre.R << " " << (int)centre.G << " " << (int)centre.B << std::endl;
		if (driver == ViewportOpenGl)
			EXPECT_LE(centre.R + centre.G + centre.B, 6) << "the color of an alpha texture: " << (int)centre.R << " " << (int)centre.G << " " << (int)centre.B;
	}

	// the frames of the view still come after the samples
	ASSERT_TRUE(core.render(false));
	core.readBack(frame);
	EXPECT_FALSE(samePixel(frame, size / 2, size / 2, options.Background, 8));
	EXPECT_TRUE(samePixel(frame, 2, 2, options.Background, 2));
	core.render(true);

	// a sample larger than the window is refused with the reason
	EXPECT_FALSE(samples.render(testObjectMaterial(), 512, sample, error));
	EXPECT_NE(error.find("smaller than a sample"), std::string::npos);

	core.release();
	EXPECT_FALSE(core.isReady());
#else
	(void)driver;
	GTEST_SKIP() << "the hidden native window of this test is made for Windows only; on X11 and macOS the view is not tested here";
#endif
}

/// A level of a multi LOD mesh: a quad of 10 m centred at (x, 0, 0), facing the camera on the -y axis, of 12 triangles (the
/// same two six times over), or of the number given
NL3D::CMeshGeom *levelGeom(float x, uint triangles = 12)
{
	NL3D::CMesh::CMeshBuild build;
	build.VertexFlags = NL3D::CVertexBuffer::PositionFlag;
	build.Vertices.push_back(NLMISC::CVector(x - 5.f, 0.f, -5.f));
	build.Vertices.push_back(NLMISC::CVector(x + 5.f, 0.f, -5.f));
	build.Vertices.push_back(NLMISC::CVector(x + 5.f, 0.f, 5.f));
	build.Vertices.push_back(NLMISC::CVector(x - 5.f, 0.f, 5.f));
	build.Faces.resize(triangles);
	const sint32 corners[2][3] = { { 0, 1, 2 }, { 0, 2, 3 } };
	for (uint f = 0; f < triangles; ++f)
	{
		build.Faces[f].MaterialId = 0;
		for (uint k = 0; k < 3; ++k)
			build.Faces[f].Corner[k].Vertex = corners[f % 2][k];
	}
	NL3D::CMeshGeom *geom = new NL3D::CMeshGeom();
	geom->build(build, 1);
	return geom;
}

/// A multi LOD mesh of the kind of the test scene's: two levels of 12 triangles, the first to 10 m and the second to 20 m,
/// with a blend length of 5 m, blending in and out. The first level on the left, the second on the right.
NL3D::CMeshMultiLod *equalLevelsShape()
{
	NL3D::CMeshMultiLod::CMeshMultiLodBuild build;
	build.BaseMesh.Materials.resize(1);
	build.BaseMesh.Materials[0].initUnlit();
	build.BaseMesh.Materials[0].setColor(NLMISC::CRGBA(220, 120, 40));
	build.BaseMesh.Materials[0].setDoubleSided(true);
	build.LodMeshes.resize(2);
	const uint8 flags = NL3D::CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot::BlendIn | NL3D::CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot::BlendOut
	    | NL3D::CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot::IsOpaque;
	for (uint l = 0; l < 2; ++l)
	{
		build.LodMeshes[l].MeshGeom = levelGeom(l == 0 ? -6.f : 6.f);
		build.LodMeshes[l].DistMax = l == 0 ? 10.f : 20.f;
		build.LodMeshes[l].BlendLength = 5.f;
		build.LodMeshes[l].Flags = flags;
	}
	NL3D::CMeshMultiLod *mesh = new NL3D::CMeshMultiLod();
	mesh->build(build);
	return mesh;
}

void drawnHalves(const NLMISC::CBitmap &frame, const NLMISC::CRGBA &background, uint &left, uint &right);

/// A multi LOD mesh whose second level is a coarse mesh (a slot flagged so, which the engine draws through its coarse mesh manager
/// and its texture, unless an instance asks for it as a mesh)
NL3D::CMeshMultiLod *coarseSecondLevelShape()
{
	NL3D::CMeshMultiLod::CMeshMultiLodBuild build;
	build.BaseMesh.Materials.resize(1);
	build.BaseMesh.Materials[0].initLighted();
	build.BaseMesh.Materials[0].setEmissive(NLMISC::CRGBA(220, 120, 40));
	build.BaseMesh.Materials[0].setDiffuse(NLMISC::CRGBA(0, 0, 0, 255));
	build.BaseMesh.Materials[0].setAmbient(NLMISC::CRGBA(0, 0, 0, 255));
	build.BaseMesh.Materials[0].setDoubleSided(true);
	build.LodMeshes.resize(2);
	for (uint l = 0; l < 2; ++l)
	{
		build.LodMeshes[l].MeshGeom = levelGeom(l == 0 ? -6.f : 6.f);
		build.LodMeshes[l].DistMax = l == 0 ? 10.f : 20.f;
		build.LodMeshes[l].BlendLength = 5.f;
		build.LodMeshes[l].Flags = NL3D::CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot::IsOpaque
		    | (l == 1 ? NL3D::CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot::CoarseMesh : 0);
	}
	NL3D::CMeshMultiLod *mesh = new NL3D::CMeshMultiLod();
	mesh->build(build);
	return mesh;
}

/// A level that is a coarse mesh is drawn as a mesh with the materials of its node when the view tells its instance that level
void checkCoarseLevelAsAMesh(TViewportDriver driver)
{
#ifdef NL_OS_WINDOWS
	const uint32 size = 256;
	CHiddenWindow window(size, size);
	ASSERT_TRUE(window.isValid());
	CViewportCore core;
	SViewportOptions options;
	options.Grid = false;
	core.setOptions(options);
	core.setTestObjectVisible(false);
	std::string error;
	if (!core.init(driver, window.child(), size, size, error))
	{
		if (error.find("cannot be loaded") != std::string::npos)
			GTEST_SKIP() << error;
		FAIL() << error;
	}
	NLMISC::CMatrix origin;
	origin.identity();
	const uint32 id = core.addInstance(coarseSecondLevelShape(), origin);
	core.setInstanceLod(id, 1);
	NLMISC::CMatrix camera;
	camera.identity();
	camera.setPos(NLMISC::CVector(0.f, -31.f, 0.f));
	core.navigation().setMatrix(camera);
	ASSERT_TRUE(core.render(false, false));
	NLMISC::CBitmap frame;
	core.readBack(frame);
	core.render(true, false);
	uint left = 0, right = 0;
	drawnHalves(frame, options.Background, left, right);
	savePicture(frame, QString("multi_lod_coarse_%1.png").arg(viewportDriverName(driver)));
	EXPECT_EQ(0u, left);
	EXPECT_GT(right, 50u) << "the coarse level told is not drawn as a mesh";
	core.release();
#else
	(void)driver;
	GTEST_SKIP() << "the hidden native window of this test is made for Windows only; on X11 and macOS the view is not tested here";
#endif
}

/// A multi LOD mesh whose count of triangles falls from one level to the next (24, then 12), so that the engine blends the levels
/// between them: the first level out and the second in over the 5 m before the end of the range of the first (10 m)
NL3D::CMeshMultiLod *fallingLevelsShape()
{
	NL3D::CMeshMultiLod::CMeshMultiLodBuild build;
	build.BaseMesh.Materials.resize(1);
	// (a lit material: its opacity is the alpha of its diffuse color, which is what the blend of the levels sets)
	build.BaseMesh.Materials[0].initLighted();
	build.BaseMesh.Materials[0].setEmissive(NLMISC::CRGBA(220, 120, 40));
	build.BaseMesh.Materials[0].setDiffuse(NLMISC::CRGBA(0, 0, 0, 255));
	build.BaseMesh.Materials[0].setAmbient(NLMISC::CRGBA(0, 0, 0, 255));
	build.BaseMesh.Materials[0].setDoubleSided(true);
	build.LodMeshes.resize(2);
	const uint8 flags = NL3D::CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot::BlendIn | NL3D::CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot::BlendOut
	    | NL3D::CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot::IsOpaque;
	for (uint l = 0; l < 2; ++l)
	{
		build.LodMeshes[l].MeshGeom = levelGeom(l == 0 ? -6.f : 6.f, l == 0 ? 24 : 12);
		build.LodMeshes[l].DistMax = l == 0 ? 10.f : 20.f;
		build.LodMeshes[l].BlendLength = 5.f;
		build.LodMeshes[l].Flags = flags;
	}
	NL3D::CMeshMultiLod *mesh = new NL3D::CMeshMultiLod();
	mesh->build(build);
	return mesh;
}

/// The view draws the first level of a multi LOD mesh alone at any distance: beyond the range of every level, and
/// beyond the distance where its last level asks for no triangles (30 m)
void checkMultiLodFirstLevel(TViewportDriver driver)
{
#ifdef NL_OS_WINDOWS
	const uint32 size = 256;
	CHiddenWindow window(size, size);
	ASSERT_TRUE(window.isValid());
	CViewportCore core;
	SViewportOptions options;
	options.Grid = false;
	core.setOptions(options);
	core.setTestObjectVisible(false);
	std::string error;
	if (!core.init(driver, window.child(), size, size, error))
	{
		if (error.find("cannot be loaded") != std::string::npos)
			GTEST_SKIP() << error;
		FAIL() << error;
	}
	NLMISC::CMatrix origin;
	origin.identity();
	core.addInstance(equalLevelsShape(), origin);
	const float distances[] = { 31.f, 150.f };
	for (float distance : distances)
	{
		NLMISC::CMatrix camera;
		camera.identity();
		camera.setPos(NLMISC::CVector(0.f, -distance, 0.f));
		core.navigation().setMatrix(camera);
		ASSERT_TRUE(core.render(false, false));
		NLMISC::CBitmap frame;
		core.readBack(frame);
		core.render(true, false);
		ASSERT_EQ(frame.getWidth(), size);
		uint left = 0, right = 0;
		for (uint y = 0; y < size; ++y)
		{
			for (uint x = 0; x < size; ++x)
			{
				if (!samePixel(frame, x, y, options.Background, 3))
					(x < size / 2 ? left : right) += 1;
			}
		}
		savePicture(frame, QString("multi_lod_%1_%2.png").arg(viewportDriverName(driver)).arg((int)distance));
		std::cout << "the " << viewportDriverName(driver) << " view with the camera at " << distance << " m: first level " << left << " pixels, second level "
		          << right << " pixels" << std::endl;
		EXPECT_GT(left, 50u) << "camera at " << distance << " m: the first level is not drawn";
		EXPECT_EQ(right, 0u) << "camera at " << distance << " m: the second level is drawn";
	}
	core.release();
#else
	(void)driver;
	GTEST_SKIP() << "the hidden native window of this test is made for Windows only; on X11 and macOS the view is not tested here";
#endif
}

/// The pixels of a frame that are not the background, on the left and the right half of it
void drawnHalves(const NLMISC::CBitmap &frame, const NLMISC::CRGBA &background, uint &left, uint &right)
{
	left = right = 0;
	for (uint y = 0; y < frame.getHeight(); ++y)
		for (uint x = 0; x < frame.getWidth(); ++x)
			if (!samePixel(frame, x, y, background, 3))
				(x < frame.getWidth() / 2 ? left : right) += 1;
}

/// The level of detail the view draws: By Distance lets the engine choose the level of the distance of the camera (the first alone
/// near, the two of the blend between them, the second alone, none beyond the last), a level told is that level alone at any
/// distance and the engine's choice comes back with -1; the level shown says which, the box of the instance is that level's
void checkMultiLodSelector(TViewportDriver driver)
{
#ifdef NL_OS_WINDOWS
	const uint32 size = 256;
	CHiddenWindow window(size, size);
	ASSERT_TRUE(window.isValid());
	CViewportCore core;
	SViewportOptions options;
	options.Grid = false;
	core.setOptions(options);
	core.setTestObjectVisible(false);
	std::string error;
	if (!core.init(driver, window.child(), size, size, error))
	{
		if (error.find("cannot be loaded") != std::string::npos)
			GTEST_SKIP() << error;
		FAIL() << error;
	}
	NLMISC::CMatrix origin;
	origin.identity();
	const uint32 id = core.addInstance(fallingLevelsShape(), origin);
	EXPECT_TRUE(core.instanceIsMultiLod(id));
	EXPECT_EQ(0, core.instanceLod(id)) << "an instance starts at its first level";
	const auto draw = [&](float distance, uint &left, uint &right) {
		NLMISC::CMatrix camera;
		camera.identity();
		camera.setPos(NLMISC::CVector(0.f, -distance, 0.f));
		core.navigation().setMatrix(camera);
		ASSERT_TRUE(core.render(false, false));
		NLMISC::CBitmap frame;
		core.readBack(frame);
		core.render(true, false);
		ASSERT_EQ(frame.getWidth(), size);
		drawnHalves(frame, options.Background, left, right);
		savePicture(frame, QString("multi_lod_selector_%1_%2.png").arg(viewportDriverName(driver)).arg((int)(distance * 10)));
	};
	uint left = 0, right = 0;

	// By Distance: the engine chooses (the first level to 10 m with a blend from 5 m, the second to 20 m, blending out from 15 m)
	core.setLodByDistance(true);
	core.setInstanceLod(id, -1);
	struct SCase
	{
		float Distance;
		bool First, Second;
		uint Shown;
	};
	const SCase cases[] = { { 4.f, true, false, 0 }, { 7.5f, true, true, 0 }, { 12.f, false, true, 1 }, { 31.f, false, false, 0 } };
	for (const SCase &c : cases)
	{
		draw(c.Distance, left, right);
		std::cout << "the " << viewportDriverName(driver) << " view by distance at " << c.Distance << " m: first level " << left << " pixels, second level "
		          << right << " pixels" << std::endl;
		EXPECT_EQ(c.First, left > 50u) << "by distance at " << c.Distance << " m: the first level";
		EXPECT_EQ(c.Second, right > 50u) << "by distance at " << c.Distance << " m: the second level";
		if (c.Distance < 20.f)
			EXPECT_EQ(c.Shown, core.instanceLodShown(id)) << "by distance at " << c.Distance << " m: the level shown";
	}
	core.setLodByDistance(false);

	// a level told: that level alone at any distance; a level beyond the last is the last
	core.setInstanceLod(id, 1);
	EXPECT_EQ(1, core.instanceLod(id));
	for (float distance : { 4.f, 31.f, 150.f })
	{
		draw(distance, left, right);
		EXPECT_EQ(0u, left) << "level 2 told at " << distance << " m: the first level is drawn";
		EXPECT_GT(right, 50u) << "level 2 told at " << distance << " m: the second level is not drawn";
		EXPECT_EQ(1u, core.instanceLodShown(id));
	}
	NLMISC::CAABBox box;
	ASSERT_TRUE(core.instanceBounds(std::vector<uint32>(1, id), box));
	EXPECT_GT(box.getMin().x, 0.f) << "the box is that of the second level";
	core.setInstanceLod(id, 7);
	draw(31.f, left, right);
	EXPECT_EQ(1u, core.instanceLodShown(id));
	EXPECT_GT(right, 50u);
	core.setInstanceLod(id, 0);
	draw(150.f, left, right);
	EXPECT_GT(left, 50u);
	EXPECT_EQ(0u, right);
	ASSERT_TRUE(core.instanceBounds(std::vector<uint32>(1, id), box));
	EXPECT_LT(box.getMax().x, 0.f) << "the box is that of the first level";
	core.release();
#else
	(void)driver;
	GTEST_SKIP() << "the hidden native window of this test is made for Windows only; on X11 and macOS the view is not tested here";
#endif
}

} // namespace

TEST(CUTMtledViewport, coarseLevelAsAMeshLegacyOpenGl)
{
	checkCoarseLevelAsAMesh(ViewportOpenGl);
}

TEST(CUTMtledViewport, coarseLevelAsAMeshOpenGl3)
{
	checkCoarseLevelAsAMesh(ViewportOpenGl3);
}

TEST(CUTMtledViewport, coarseLevelAsAMeshDirect3d)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "Direct3D is a Windows driver";
#endif
	checkCoarseLevelAsAMesh(ViewportDirect3d);
}

TEST(CUTMtledViewport, multiLodSelectorLegacyOpenGl)
{
	checkMultiLodSelector(ViewportOpenGl);
}

TEST(CUTMtledViewport, multiLodSelectorOpenGl3)
{
	checkMultiLodSelector(ViewportOpenGl3);
}

TEST(CUTMtledViewport, multiLodSelectorDirect3d)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "Direct3D is a Windows driver";
#endif
	checkMultiLodSelector(ViewportDirect3d);
}

TEST(CUTMtledViewport, legacyOpenGlInAHiddenWindow)
{
	checkDriver(ViewportOpenGl);
}

TEST(CUTMtledViewport, openGl3InAHiddenWindow)
{
	checkDriver(ViewportOpenGl3);
}

TEST(CUTMtledViewport, direct3dInAHiddenWindow)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "Direct3D is a Windows driver";
#endif
	checkDriver(ViewportDirect3d);
}

TEST(CUTMtledViewport, multiLodFirstLevelLegacyOpenGl)
{
	checkMultiLodFirstLevel(ViewportOpenGl);
}

TEST(CUTMtledViewport, multiLodFirstLevelOpenGl3)
{
	checkMultiLodFirstLevel(ViewportOpenGl3);
}

TEST(CUTMtledViewport, multiLodFirstLevelDirect3d)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "Direct3D is a Windows driver";
#endif
	checkMultiLodFirstLevel(ViewportDirect3d);
}

TEST(CUTMtledViewport, sceneApiWithoutADriver)
{
	CViewportCore core;
	EXPECT_FALSE(core.isReady());
	EXPECT_FALSE(core.render());
	NLMISC::CAABBox bounds;
	EXPECT_FALSE(core.sceneBounds(bounds));

	// instances wait for the driver; the bounds and the framing work already
	NLMISC::CMatrix matrix;
	matrix.identity();
	matrix.setPos(NLMISC::CVector(10.f, 0.f, 0.f));
	const uint32 tiny = core.addInstance(buildSphereMesh(0.05f, 12, 6, testObjectMaterial()), matrix);
	EXPECT_TRUE(core.instance(tiny).empty());
	EXPECT_NE(core.shape(tiny), (NL3D::IShape *)nullptr);
	ASSERT_TRUE(core.sceneBounds(bounds));
	EXPECT_NEAR(bounds.getCenter().x, 10.f, 1e-4f);
	core.frameAll();
	// a five centimetre ball framed at twice its radius, not from metres away
	EXPECT_NEAR(core.navigation().targetDistance(), bounds.getRadius() * 2.f, 1e-4f);
	EXPECT_LT(core.navigation().targetDistance(), 0.5f);

	core.setTestObjectVisible(true);
	EXPECT_TRUE(core.testObjectVisible());
	EXPECT_EQ(core.instanceIds().size(), 2u);
	EXPECT_TRUE(core.removeInstance(tiny));
	EXPECT_FALSE(core.removeInstance(tiny));
	core.clear();
	EXPECT_FALSE(core.testObjectVisible());
	EXPECT_TRUE(core.instanceIds().empty());

	core.selectTextureSet(5);
	EXPECT_EQ(core.textureSet(), 5u);
	// a still view moves the flares and the fades of the shadows alone
	EXPECT_EQ(core.animateFlags(), CViewportCore::StillKinds);
	core.setAnimateFlags(CViewportCore::StillKinds | NL3D::UScene::AnimateWater);
	EXPECT_EQ(core.animateFlags(), CViewportCore::StillKinds | NL3D::UScene::AnimateWater);
}

TEST(CUTMtledViewport, sampleRendererWithoutADriver)
{
	CSampleRenderer samples;
	NLMISC::CBitmap image;
	std::string error;
	EXPECT_FALSE(samples.render(testObjectMaterial(), 64, image, error));
	EXPECT_NE(error.find("no driver"), std::string::npos);
	QString message;
	EXPECT_TRUE(samples.renderImage(testObjectMaterial(), 64, message).isNull());
	EXPECT_FALSE(message.isEmpty());
}

/// The window a driver draws into with the visual of the window (X11): asked for on the widget's QWindow before its
/// system window exists, kept when Qt makes the system window. The Qt side of it, which is the same on every platform.
TEST(CUTMtledViewport, theDriverWindowIsAskedForBeforeItExists)
{
	QWidget parent;
	QWidget *view = new QWidget(&parent);
	QString error;
	ASSERT_TRUE(CViewportWidget::requestDriverWindow(view, error)) << error.toStdString();
	QWindow *window = view->windowHandle();
	ASSERT_TRUE(window);
	EXPECT_FALSE(window->handle()) << "no system window yet";
	EXPECT_EQ(window->surfaceType(), QSurface::OpenGLSurface);
	EXPECT_EQ(window->requestedFormat().depthBufferSize(), 24);
	EXPECT_EQ(window->requestedFormat().stencilBufferSize(), 8);
	// the system window is made with them
	parent.resize(200, 100);
	view->winId();
	ASSERT_TRUE(window->handle());
	EXPECT_EQ(view->windowHandle(), window);
	EXPECT_EQ(window->surfaceType(), QSurface::OpenGLSurface);
	EXPECT_EQ(window->requestedFormat().depthBufferSize(), 24);
	EXPECT_EQ(window->requestedFormat().stencilBufferSize(), 8);
	// too late once it exists, with the reason
	EXPECT_FALSE(CViewportWidget::requestDriverWindow(view, error));
	EXPECT_NE(error.indexOf("exists already"), -1) << error.toStdString();
}

namespace {

/// Sets or clears environment variables for a test and puts them back.
class CEnvironment
{
public:
	~CEnvironment()
	{
		for (const SWas &was : m_Was)
		{
			if (was.Set)
				qputenv(was.Name.constData(), was.Value);
			else
				qunsetenv(was.Name.constData());
		}
	}
	void set(const char *name, const QByteArray &value)
	{
		m_Was.push_back(SWas { name, qgetenv(name), qEnvironmentVariableIsSet(name) });
		if (value.isNull())
			qunsetenv(name);
		else
			qputenv(name, value);
	}

private:
	struct SWas
	{
		QByteArray Name;
		QByteArray Value;
		bool Set;
	};
	std::vector<SWas> m_Was;
};

} // namespace

/// In a Wayland session with an X display the editor takes the X11 platform first, unless the user chose one.
TEST(CUTMtledViewport, aWaylandSessionGoesThroughXWayland)
{
	char name[] = "nl_material_editor";
	char platformOption[] = "-platform";
	char platform[] = "wayland";
	char *plain[] = { name, nullptr };
	char *chosen[] = { name, platformOption, platform, nullptr };
	CEnvironment environment;
	environment.set("QT_QPA_PLATFORM", QByteArray());
	environment.set("XDG_SESSION_TYPE", QByteArray());
	environment.set("WAYLAND_DISPLAY", "wayland-0");
	environment.set("DISPLAY", ":0");
	EXPECT_EQ(CViewportWidget::platformForWaylandSession(1, plain), QByteArray("xcb;wayland"));
	EXPECT_TRUE(CViewportWidget::platformForWaylandSession(3, chosen).isEmpty()) << "-platform";
	{
		CEnvironment session;
		session.set("WAYLAND_DISPLAY", QByteArray());
		session.set("XDG_SESSION_TYPE", "wayland");
		EXPECT_EQ(CViewportWidget::platformForWaylandSession(1, plain), QByteArray("xcb;wayland"));
	}
	{
		CEnvironment user;
		user.set("QT_QPA_PLATFORM", "wayland");
		EXPECT_TRUE(CViewportWidget::platformForWaylandSession(1, plain).isEmpty()) << "QT_QPA_PLATFORM";
	}
	{
		CEnvironment noX;
		noX.set("DISPLAY", QByteArray());
		EXPECT_TRUE(CViewportWidget::platformForWaylandSession(1, plain).isEmpty()) << "no X display";
	}
	{
		CEnvironment x11;
		x11.set("WAYLAND_DISPLAY", QByteArray());
		EXPECT_TRUE(CViewportWidget::platformForWaylandSession(1, plain).isEmpty()) << "an X11 session";
	}
}

/// The sizes of the failures in pixels.
void PrintTo(const QSize &size, std::ostream *out)
{
	*out << size.width() << "x" << size.height();
}

namespace {

#ifdef NL_OS_WINDOWS
/// The client area of a native window.
QSize clientSize(WId window)
{
	RECT rect;
	if (!GetClientRect((HWND)window, &rect))
		return QSize();
	return QSize(rect.right - rect.left, rect.bottom - rect.top);
}
#endif

/// Runs the event loop until the condition holds or the time is up.
bool runUntil(const std::function<bool()> &condition, int milliseconds)
{
	QElapsedTimer clock;
	clock.start();
	while (!condition())
	{
		if (clock.elapsed() > milliseconds)
			return false;
		QApplication::processEvents(QEventLoop::AllEvents, 20);
	}
	return true;
}

/// Runs the event loop for a while: the posted layout requests of a splitter and a stack are taken.
void settle()
{
	QElapsedTimer clock;
	clock.start();
	while (clock.elapsed() < 150)
		QApplication::processEvents(QEventLoop::AllEvents, 20);
}

/// Whether the build made the driver of a kind of the view (tests/CMakeLists.txt).
bool driverBuilt(TViewportDriver driver)
{
	switch (driver)
	{
#ifdef MTLED_BUILT_OPENGL
	case ViewportOpenGl:
		return true;
#endif
#ifdef MTLED_BUILT_OPENGL3
	case ViewportOpenGl3:
		return true;
#endif
#ifdef MTLED_BUILT_DIRECT3D
	case ViewportDirect3d:
		return true;
#endif
	default:
		return false;
	}
}

/// The drivers the build made.
int driversBuilt()
{
	int built = 0;
	for (int d = 0; d < ViewportDriverCount; ++d)
		built += driverBuilt((TViewportDriver)d) ? 1 : 0;
	return built;
}

} // namespace

/// Runs in a child process of this program on the windows platform (theDriverFollowsTheViewInNativeWindows): the view in a
/// column of the window's kind (the view or a start page in a stack, above a panel, in a splitter), every window of it inside a
/// native window that is never shown. However the view gets its size, the driver draws at the size of its native window: the first
/// show, the view shown again in place of the start page after the panel below hid meanwhile (the opening of a model whose
/// current material is not a Multi/Sub-Object), the panel shown again, the splitter moved, and the panel of the tabs under the
/// column (in a splitter of its own above the bar of the tabs) opened, moved and closed.
TEST(CUTMtledNativeView, DISABLED_theDriverDrawsAtTheSizeOfItsWindow)
{
#ifdef NL_OS_WINDOWS
	if (QGuiApplication::platformName() != "windows")
		GTEST_SKIP() << "runs in a child process on the windows platform (CUTMtledViewport.theDriverFollowsTheViewInNativeWindows)";
	for (int d = 0; d < ViewportDriverCount; ++d)
	{
		const TViewportDriver driver = (TViewportDriver)d;
		SCOPED_TRACE(viewportDriverName(driver));
		if (!driverBuilt(driver))
		{
			// said, and counted by the parent against the drivers the build has
			std::cout << "[ NOT BUILT ] " << viewportDriverName(driver) << std::endl;
			continue;
		}
		CHiddenWindow host(900, 700);
		ASSERT_TRUE(host.isValid());
		QWidget column;
		column.setAttribute(Qt::WA_ShowWithoutActivating);
		column.setAttribute(Qt::WA_NativeWindow);
		column.setGeometry(0, 0, 640, 560);
		column.winId();
		// a child of the window that is never shown: nothing reaches the desktop
		column.windowHandle()->setParent(QWindow::fromWinId((WId)host.child()));
		QVBoxLayout *layout = new QVBoxLayout(&column);
		layout->setContentsMargins(0, 0, 0, 0);
		layout->setSpacing(0);
		// the window's column: the splitter of the view and the panel below it, above the panel of the tabs, above the bar of
		// the tabs
		QSplitter *tabsSplitter = new QSplitter(Qt::Vertical);
		tabsSplitter->setChildrenCollapsible(false);
		layout->addWidget(tabsSplitter, 1);
		QWidget *tabBar = new QWidget();
		tabBar->setFixedHeight(24);
		layout->addWidget(tabBar);
		QSplitter *splitter = new QSplitter(Qt::Vertical);
		splitter->setChildrenCollapsible(false);
		tabsSplitter->addWidget(splitter);
		QWidget *tabPanel = new QWidget();
		tabPanel->setMinimumHeight(90);
		tabPanel->hide();
		tabsSplitter->addWidget(tabPanel);
		tabsSplitter->setStretchFactor(0, 1);
		tabsSplitter->setStretchFactor(1, 0);
		QStackedWidget *stack = new QStackedWidget();
		CViewportWidget *view = new CViewportWidget();
		view->setDriverChoice(driver);
		QWidget *start = new QWidget();
		stack->addWidget(view);
		stack->addWidget(start);
		QWidget *panel = new QWidget();
		panel->setMinimumHeight(160);
		splitter->addWidget(stack);
		splitter->addWidget(panel);
		splitter->setStretchFactor(0, 1);
		splitter->setStretchFactor(1, 0);
		column.show();
		ASSERT_TRUE(runUntil([view]() { return view->isReady() || !view->problem().isEmpty(); }, 10000)) << "no driver after 10 s";
		// every driver the build has is checked: the parent counts them
		ASSERT_TRUE(view->isReady()) << view->problem().toStdString();
		const SViewportOptions options;
		view->core().setOptions(options);
		const std::function<void(const char *)> check = [view, &options](const char *step) {
			SCOPED_TRACE(step);
			const QSize client = clientSize(view->winId());
			ASSERT_GT(client.width(), 0);
			ASSERT_GT(client.height(), 0);
			// a frame of the view's timer first (Direct3D takes the size of its window at the swap)
			ASSERT_TRUE(view->core().render(true));
			uint32 width = 0, height = 0;
			view->core().driver()->getWindowSize(width, height);
			EXPECT_EQ(QSize((int)width, (int)height), client) << "the size the driver draws at, against its window";
			EXPECT_EQ(QSize((int)view->core().width(), (int)view->core().height()), client) << "the size of the view's projection";
			ASSERT_TRUE(view->core().render(false));
			NLMISC::CBitmap frame;
			view->core().readBack(frame);
			EXPECT_EQ(QSize((int)frame.getWidth(), (int)frame.getHeight()), client) << "the frame read back";
			if (frame.getWidth() == (uint32)client.width() && frame.getHeight() == (uint32)client.height())
			{
				// the background reaches the top row and the bottom row
				EXPECT_TRUE(samePixel(frame, (uint)client.width() / 2, 0, options.Background, 2));
				EXPECT_TRUE(samePixel(frame, (uint)client.width() / 2, (uint)client.height() - 1, options.Background, 2));
			}
			view->core().render(true);
		};
		// the navigation cube and the axes over the frame of this native window, pixel for pixel as their pictures over the
		// background
		const std::function<void()> checkCube = [view, &options]() {
			QPoint place, axesPlace;
			view->navigationCube().beforeFrame(view->palette());
			const QImage picture = view->navigationCube().picture(view->palette(), place);
			ASSERT_FALSE(picture.isNull()) << "the cube in a view of " << clientSize(view->winId()).width() << "x" << clientSize(view->winId()).height();
			const QImage axes = view->navigationCube().axesPicture(view->palette(), axesPlace);
			ASSERT_FALSE(axes.isNull());
			ASSERT_TRUE(view->core().render(false));
			NLMISC::CBitmap frame;
			view->core().readBack(frame);
			const QImage drawn = CSampleRenderer::toImage(frame).convertToFormat(QImage::Format_RGB32);
			QImage expected(drawn.size(), QImage::Format_RGB32);
			expected.fill(QColor(options.Background.R, options.Background.G, options.Background.B));
			QPainter painter(&expected);
			painter.drawImage(place, picture);
			painter.drawImage(axesPlace, axes);
			painter.end();
			int differing = 0;
			for (int y = 0; y < drawn.height(); ++y)
			{
				for (int x = 0; x < drawn.width(); ++x)
				{
					const QRgb a = drawn.pixel(x, y), b = expected.pixel(x, y);
					differing += (std::abs(qRed(a) - qRed(b)) > 3 || std::abs(qGreen(a) - qGreen(b)) > 3 || std::abs(qBlue(a) - qBlue(b)) > 3) ? 1 : 0;
				}
			}
			EXPECT_EQ(differing, 0) << "the cube and the axes drawn by the driver in its native window, against their pictures";
			view->core().render(true);
		};
		settle();
		check("the first show");
		const int shown = clientSize(view->winId()).height();
		// a model opens: the start page in place of the view, the panel below hides meanwhile, then the view again
		stack->setCurrentWidget(start);
		settle();
		panel->hide();
		settle();
		stack->setCurrentWidget(view);
		settle();
		EXPECT_GT(clientSize(view->winId()).height(), shown) << "the view takes the room of the panel";
		check("shown again after the panel below hid");
		checkCube();
		panel->show();
		settle();
		check("the panel shown again");
		splitter->setSizes(QList<int>() << 240 << 300);
		settle();
		check("the splitter moved");
		column.resize(700, 600);
		settle();
		check("the column resized");
		const int beforeTabs = clientSize(view->winId()).height();
		tabPanel->show();
		settle();
		EXPECT_LT(clientSize(view->winId()).height(), beforeTabs) << "the panel of the tabs takes its room from the view";
		check("the panel of the tabs opened");
		tabsSplitter->setSizes(QList<int>() << 350 << 200);
		settle();
		check("the panel of the tabs moved");
		tabPanel->hide();
		settle();
		EXPECT_EQ(clientSize(view->winId()).height(), beforeTabs) << "the view takes the room of the panel of the tabs back";
		check("the panel of the tabs closed");
		if (!HasFailure())
			std::cout << "[ CHECKED  ] " << viewportDriverName(driver) << std::endl;
	}
#else
	GTEST_SKIP() << "the native windows of this test are made for Windows only";
#endif
}

/// The driver draws at the size of the view's native window however the view gets its size: the child process of
/// CUTMtledNativeView, on the windows platform in a native window that is never shown (the offscreen platform has no native
/// child windows, and the view draws into a hidden window of its own there).
TEST(CUTMtledViewport, theDriverFollowsTheViewInNativeWindows)
{
#ifdef NL_OS_WINDOWS
	QProcess child;
	QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
	environment.insert("MTLED_TEST_NATIVE_CHILD", "1");
	child.setProcessEnvironment(environment);
	child.setProcessChannelMode(QProcess::MergedChannels);
	child.start(QCoreApplication::applicationFilePath(),
	    QStringList() << "--gtest_filter=CUTMtledNativeView.*"
	                  << "--gtest_also_run_disabled_tests");
	ASSERT_TRUE(child.waitForStarted(30000)) << child.errorString().toStdString();
	if (!child.waitForFinished(180000))
	{
		child.kill();
		child.waitForFinished(5000);
		FAIL() << "the child did not finish in 3 minutes: " << QString::fromUtf8(child.readAll()).toStdString();
	}
	const QString output = QString::fromUtf8(child.readAll());
	EXPECT_EQ(child.exitStatus(), QProcess::NormalExit) << output.toStdString();
	EXPECT_EQ(child.exitCode(), 0) << output.toStdString();
	EXPECT_TRUE(output.contains("[  PASSED  ] 1 test")) << output.toStdString();
	// every driver of the build (the three in a full one), each through all of its steps
	ASSERT_GT(driversBuilt(), 0) << "the build has no driver of the view";
	EXPECT_EQ(output.count("[ CHECKED  ] "), driversBuilt()) << output.toStdString();
#else
	GTEST_SKIP() << "the native windows of this test are made for Windows only";
#endif
}
