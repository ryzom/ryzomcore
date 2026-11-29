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

#include <QImage>
#include <QString>

#include "test_tree.h"
#include "viewport/sample_renderer.h"
#include "viewport/test_sphere.h"
#include "viewport/viewport_core.h"

#include <nel/misc/bitmap.h>

#include <nel/3d/material.h>
#include <nel/3d/mesh.h>
#include <nel/3d/texture_mem.h>

#include <cstdlib>

#include <gtest/gtest.h>

#ifdef NL_OS_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {

#ifdef NL_OS_WINDOWS

/// A top level window that is never shown, with a child window the driver draws into: the shape of
/// the native widget of the view inside the editor's window. The class is the plain kind Qt gives a
/// native widget (no CS_OWNDC).
class CHiddenWindow
{
public:
	CHiddenWindow(int width, int height)
	{
		WNDCLASSEXW windowClass = {};
		windowClass.cbSize = sizeof(windowClass);
		windowClass.style = CS_DBLCLKS;
		windowClass.lpfnWndProc = DefWindowProcW;
		windowClass.hInstance = GetModuleHandleW(nullptr);
		windowClass.lpszClassName = L"nl_material_editor_test_window";
		RegisterClassExW(&windowClass);
		// no WS_VISIBLE on the top level window, and nothing ever shows it
		m_TopLevel = CreateWindowExW(WS_EX_NOACTIVATE, windowClass.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, width + 64, height + 64,
		    nullptr, nullptr, windowClass.hInstance, nullptr);
		if (m_TopLevel)
			m_Child = CreateWindowExW(0, windowClass.lpszClassName, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0, 0, width,
			    height, m_TopLevel, nullptr, windowClass.hInstance, nullptr);
	}
	~CHiddenWindow()
	{
		if (m_TopLevel)
			DestroyWindow(m_TopLevel);
	}
	bool isValid() const { return m_Child != nullptr && !IsWindowVisible(m_TopLevel); }
	nlWindow child() const { return m_Child; }

private:
	HWND m_TopLevel = nullptr;
	HWND m_Child = nullptr;
};

#endif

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

} // namespace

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
	core.setAnimationTime(2.5);
	EXPECT_DOUBLE_EQ(core.animationTime(), 2.5);
}

TEST(CUTMtledViewport, keyLightFollowsTheCamera)
{
	NLMISC::CMatrix camera;
	camera.identity();
	SViewportOptions options;
	options.LightAzimuth = 0.f;
	options.LightElevation = 0.f;
	// from the camera: the light travels along the view
	EXPECT_LT((CViewportCore::keyLightDirection(camera, options) - camera.getJ()).norm(), 1e-5f);
	options.LightElevation = 90.f;
	EXPECT_LT((CViewportCore::keyLightDirection(camera, options) - NLMISC::CVector(0.f, 0.f, -1.f)).norm(), 1e-5f);
	// from the upper left: to the right, forward and down
	options.LightAzimuth = 40.f;
	options.LightElevation = 35.f;
	const NLMISC::CVector direction = CViewportCore::keyLightDirection(camera, options);
	EXPECT_GT(direction.x, 0.f);
	EXPECT_GT(direction.y, 0.f);
	EXPECT_LT(direction.z, 0.f);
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
