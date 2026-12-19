/**
 * \file ut_mtled_nav_cube.it.cpp
 * \brief The navigation cube in the view: drawn over the frames with each driver and left out of the pictures of the
 * scene, the clicks, the hover, the drag, the turns, the menu and the setting in the window, and its pictures.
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

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QHash>
#include <QPainter>
#include <QTreeView>
#include <QWheelEvent>

#include "integration_support.h"
#include "review_support.h"
#include "test_events.h"
#include "theme.h"
#include "ui/main_window.h"
#include "ui/session_controller.h"
#include "viewport/hidden_window.h"
#include "viewport/nav_cube.h"
#include "viewport/nav_cube_control.h"
#include "viewport/sample_renderer.h"
#include "viewport/scene_binding.h"
#include "viewport/viewport_core.h"
#include "viewport/viewport_widget.h"

#include <nel/misc/bitmap.h>
#include <nel/misc/common.h>

#include <nel/3d/nav_mouse_listener.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <vector>

#include <gtest/gtest.h>

using NLMISC::CMatrix;
using NLMISC::CVector;
using NLMISC::CVector2f;

namespace {

#define START_OR_FAIL(f)                                                       \
	{                                                                          \
		QString startError;                                                    \
		ASSERT_TRUE((f).start(startError)) << startError.toStdString();        \
		if (!(f).viewReady())                                                  \
			GTEST_SKIP() << (f).window()->viewport()->problem().toStdString(); \
	}

#define OPEN_OR_FAIL(f, file)                                              \
	{                                                                      \
		QString openError;                                                 \
		ASSERT_TRUE((f).open(file, openError)) << openError.toStdString(); \
	}

QString navCubeReviewDir()
{
	const QString dir = reviewDir() + "/nav_cube";
	QDir().mkpath(dir);
	return dir;
}

bool sameColour(const NLMISC::CRGBA &a, const NLMISC::CRGBA &b, int tolerance)
{
	return std::abs((int)a.R - b.R) <= tolerance && std::abs((int)a.G - b.G) <= tolerance && std::abs((int)a.B - b.B) <= tolerance;
}

bool sameRotation(const CMatrix &a, const CMatrix &b, float tolerance = 1e-4f)
{
	return (a.getI() - b.getI()).norm() < tolerance && (a.getJ() - b.getJ()).norm() < tolerance && (a.getK() - b.getK()).norm() < tolerance;
}

bool sameCamera(const CMatrix &a, const CMatrix &b)
{
	return sameRotation(a, b, 1e-5f) && (a.getPos() - b.getPos()).norm() < 1e-5f;
}

/// The view's input as the window takes it: positions in logical pixels from points in device pixels.
QPoint logical(CViewportWidget *view, const CVector2f &device)
{
	const qreal ratio = view->devicePixelRatioF();
	return QPoint(qRound(device.x / ratio), qRound(device.y / ratio));
}

void pressAt(CViewportWidget *view, const CVector2f &at, Qt::MouseButton button = Qt::LeftButton)
{
	sendMouse(view, QEvent::MouseButtonPress, logical(view, at), button, button);
}

void releaseAt(CViewportWidget *view, const CVector2f &at, Qt::MouseButton button = Qt::LeftButton)
{
	sendMouse(view, QEvent::MouseButtonRelease, logical(view, at), button, Qt::NoButton);
	processEvents();
}

void clickAt(CViewportWidget *view, const CVector2f &at)
{
	pressAt(view, at);
	releaseAt(view, at);
}

/// A press, moves of a few pixels each, a release.
void dragAt(CViewportWidget *view, const CVector2f &from, const CVector2f &by, Qt::MouseButton button = Qt::LeftButton)
{
	pressAt(view, from, button);
	for (int step = 1; step <= 4; ++step)
		sendMouse(view, QEvent::MouseMove, logical(view, from + by * (step / 4.f)), Qt::NoButton, button);
	releaseAt(view, from + by, button);
}

void hoverAt(CViewportWidget *view, const CVector2f &at)
{
	sendMouse(view, QEvent::MouseMove, logical(view, at), Qt::NoButton, Qt::NoButton);
	processEvents();
}

/// The cube as the view shows it now (its layout follows the camera and the size of the view).
const CNavCubeLayout &placed(CViewportWidget *view)
{
	QPoint place;
	view->navigationCube().picture(view->palette(), place);
	return view->navigationCube().layout();
}

/// The point of a face of the cube at face coordinates (u, v), -1 to 1, in device pixels of the view.
CVector2f facePoint(CViewportWidget *view, const SCubeView &face, float u = 0.f, float v = 0.f)
{
	const CNavCubeLayout &layout = placed(view);
	for (uint f = 0; f < CNavCubeLayout::faceCount(); ++f)
	{
		if (layout.face(f).Normal == face)
			return layout.face(f).Origin + layout.face(f).AxisU * u + layout.face(f).AxisV * v;
	}
	return CVector2f(-1.f, -1.f);
}

bool faceSeen(CViewportWidget *view, const SCubeView &face)
{
	const CNavCubeLayout &layout = placed(view);
	for (uint f = 0; f < CNavCubeLayout::faceCount(); ++f)
	{
		if (layout.face(f).Normal == face)
			return layout.face(f).Facing > 0.05f;
	}
	return false;
}

NL3D::CNavMouseListener &navigation(CEditorFixture &f)
{
	return f.window()->viewport()->core().navigation();
}

QAction *action(CEditorFixture &f, const char *name)
{
	return f.window()->findChild<QAction *>(name);
}

/// The pixels of two pictures of a view that differ inside a box and outside it.
void differences(const QImage &a, const QImage &b, const QRect &box, int &inside, int &outside)
{
	inside = outside = 0;
	const QImage x = a.convertToFormat(QImage::Format_RGBA8888), y = b.convertToFormat(QImage::Format_RGBA8888);
	for (int row = 0; row < x.height() && row < y.height(); ++row)
	{
		for (int column = 0; column < x.width() && column < y.width(); ++column)
		{
			const QColor p = x.pixelColor(column, row), q = y.pixelColor(column, row);
			const bool differs = std::abs(p.red() - q.red()) > 3 || std::abs(p.green() - q.green()) > 3 || std::abs(p.blue() - q.blue()) > 3;
			if (differs)
				++(box.contains(column, row) ? inside : outside);
		}
	}
}

QRect boxOf(const CNavCubeLayout &layout)
{
	return QRect((int)layout.left(), (int)layout.top(), (int)layout.size(), (int)layout.size());
}

/// The overlay and the cube over a frame with one driver, in a hidden window.
void checkOverlay(TViewportDriver driver)
{
#ifdef NL_OS_WINDOWS
	const uint32 width = 320, height = 240;
	CHiddenWindow window(width, height);
	ASSERT_TRUE(window.isValid());
	CViewportCore core;
	SViewportOptions options;
	options.Background = NLMISC::CRGBA(40, 60, 80);
	core.setOptions(options);
	std::string error;
	if (!core.init(driver, window.child(), width, height, error))
	{
		if (error.find("cannot be loaded") != std::string::npos)
			GTEST_SKIP() << error;
		FAIL() << error;
	}
	const std::string name = viewportDriverName(driver);

	// a picture of 20 x 12 at (290, 10): its top half opaque red, its bottom half white at half its alpha (premultiplied),
	// its first column opaque blue
	const uint32 w = 20, h = 12;
	std::vector<uint8> picture(w * h * 4);
	for (uint32 y = 0; y < h; ++y)
	{
		for (uint32 x = 0; x < w; ++x)
		{
			uint8 *p = &picture[(y * w + x) * 4];
			if (x == 0)
			{
				p[0] = 0, p[1] = 0, p[2] = 255, p[3] = 255;
			}
			else if (y < h / 2)
			{
				p[0] = 255, p[1] = 0, p[2] = 0, p[3] = 255;
			}
			else
			{
				p[0] = 128, p[1] = 128, p[2] = 128, p[3] = 128;
			}
		}
	}
	core.setOverlay(CViewportCore::OverlayCube, &picture[0], w, h, w * 4, 290, 10);
	ASSERT_TRUE(core.hasOverlay());
	ASSERT_TRUE(core.hasOverlay(CViewportCore::OverlayCube));
	ASSERT_FALSE(core.hasOverlay(CViewportCore::OverlayAxes));
	// the other overlay: a picture of 8 x 6 at (4, 230), opaque green, at the bottom left corner
	const uint32 w2 = 8, h2 = 6;
	std::vector<uint8> second(w2 * h2 * 4);
	for (uint32 i = 0; i < w2 * h2; ++i)
	{
		uint8 *p = &second[i * 4];
		p[0] = 0, p[1] = 255, p[2] = 0, p[3] = 255;
	}
	core.setOverlay(CViewportCore::OverlayAxes, &second[0], w2, h2, w2 * 4, 4, 230);
	ASSERT_TRUE(core.hasOverlay(CViewportCore::OverlayAxes));
	NLMISC::CBitmap frame;
	ASSERT_TRUE(core.render(false));
	core.readBack(frame);
	const NLMISC::CRGBA background = options.Background;
	// both, each at its place
	EXPECT_TRUE(sameColour(frame.getPixelColor(4, 230), NLMISC::CRGBA(0, 255, 0), 2)) << name;
	EXPECT_TRUE(sameColour(frame.getPixelColor(11, 235), NLMISC::CRGBA(0, 255, 0), 2)) << name;
	EXPECT_TRUE(sameColour(frame.getPixelColor(3, 232), background, 2)) << name;
	EXPECT_TRUE(sameColour(frame.getPixelColor(12, 232), background, 2)) << name;
	EXPECT_TRUE(sameColour(frame.getPixelColor(8, 229), background, 2)) << name;
	EXPECT_TRUE(sameColour(frame.getPixelColor(8, 236), background, 2)) << name;
	// texel for pixel at its place, its top row at the top
	EXPECT_TRUE(sameColour(frame.getPixelColor(300, 10), NLMISC::CRGBA(255, 0, 0), 2)) << name;
	EXPECT_TRUE(sameColour(frame.getPixelColor(309, 15), NLMISC::CRGBA(255, 0, 0), 2)) << name;
	EXPECT_TRUE(sameColour(frame.getPixelColor(290, 10), NLMISC::CRGBA(0, 0, 255), 2)) << name;
	EXPECT_TRUE(sameColour(frame.getPixelColor(290, 21), NLMISC::CRGBA(0, 0, 255), 2)) << name;
	EXPECT_TRUE(sameColour(frame.getPixelColor(291, 10), NLMISC::CRGBA(255, 0, 0), 2)) << name;
	// blended by its alpha: 128 + the background times 127 / 255
	const NLMISC::CRGBA blended((uint8)(128 + background.R * 127 / 255), (uint8)(128 + background.G * 127 / 255), (uint8)(128 + background.B * 127 / 255));
	EXPECT_TRUE(sameColour(frame.getPixelColor(300, 16), blended, 3)) << name << " " << (int)frame.getPixelColor(300, 16).R;
	EXPECT_TRUE(sameColour(frame.getPixelColor(309, 21), blended, 3)) << name;
	// and nothing around it
	EXPECT_TRUE(sameColour(frame.getPixelColor(289, 15), background, 2)) << name;
	EXPECT_TRUE(sameColour(frame.getPixelColor(310, 15), background, 2)) << name;
	EXPECT_TRUE(sameColour(frame.getPixelColor(300, 9), background, 2)) << name;
	EXPECT_TRUE(sameColour(frame.getPixelColor(300, 22), background, 2)) << name;
	core.render(true);

	// a frame of the scene alone, and with the overlays cleared one after the other
	ASSERT_TRUE(core.render(false, false));
	core.readBack(frame);
	EXPECT_TRUE(sameColour(frame.getPixelColor(300, 10), background, 2)) << name;
	EXPECT_TRUE(sameColour(frame.getPixelColor(4, 230), background, 2)) << name;
	core.clearOverlay(CViewportCore::OverlayCube);
	EXPECT_TRUE(core.hasOverlay());
	ASSERT_TRUE(core.render(false));
	core.readBack(frame);
	EXPECT_TRUE(sameColour(frame.getPixelColor(300, 10), background, 2)) << name;
	EXPECT_TRUE(sameColour(frame.getPixelColor(4, 230), NLMISC::CRGBA(0, 255, 0), 2)) << name << ": the other overlay stays";
	core.clearOverlay(CViewportCore::OverlayAxes);
	EXPECT_FALSE(core.hasOverlay());
	ASSERT_TRUE(core.render(false));
	core.readBack(frame);
	EXPECT_TRUE(sameColour(frame.getPixelColor(4, 230), background, 2)) << name;

	// the cube itself, turned as the camera: the frame holds its picture over the background, pixel for pixel
	CNavCubeControl cube(core);
	core.resetView();
	const QPalette palette = QApplication::palette();
	for (int pass = 0; pass < 2; ++pass)
	{
		if (pass == 1)
			cube.turnTo(SCubeView(1, -1, 1), false);
		cube.beforeFrame(palette);
		ASSERT_TRUE(core.render(false));
		core.readBack(frame);
		const QImage drawn = CSampleRenderer::toImage(frame);
		drawn.save(testOutputDir() + QString("/nav_cube_%1_%2.png").arg(QString::fromLatin1(name.c_str())).arg(pass));
		QPoint place;
		const QImage cubePicture = cube.picture(palette, place);
		ASSERT_FALSE(cubePicture.isNull());
		QImage expected(drawn.size(), QImage::Format_ARGB32_Premultiplied);
		expected.fill(QColor(background.R, background.G, background.B));
		QPainter painter(&expected);
		painter.drawImage(place, cubePicture);
		painter.end();
		int inside = 0, outside = 0;
		const QRect box(place, cubePicture.size());
		differences(drawn, expected, box, inside, outside);
		EXPECT_EQ(inside, 0) << name << " pass " << pass << ": the pixels of the cube differ from its picture";
		EXPECT_EQ(outside, 0) << name << " pass " << pass;
		// the cube covers a good part of its box
		int covered = 0;
		for (int y = 0; y < cubePicture.height(); ++y)
			for (int x = 0; x < cubePicture.width(); ++x)
				covered += qAlpha(cubePicture.pixel(x, y)) > 128 ? 1 : 0;
		EXPECT_GT(covered, cubePicture.width() * cubePicture.height() / 6) << name;
		// and is not in a frame of the scene
		ASSERT_TRUE(core.render(false, false));
		core.readBack(frame);
		int scenePixels = 0;
		for (int y = box.top(); y < box.bottom(); ++y)
			for (int x = box.left(); x < box.right(); ++x)
				scenePixels += sameColour(frame.getPixelColor((uint)x, (uint)y), background, 2) ? 0 : 1;
		EXPECT_EQ(scenePixels, 0) << name;
	}
	core.release();
#else
	(void)driver;
	GTEST_SKIP() << "the hidden native window of this test is made for Windows only";
#endif
}

/// The quads of the view tests, opened in the window.
#define CUBE_WINDOW(f)                              \
	CEditorFixture f;                               \
	f.Project.writeGltfModel("props/quads.gltf");   \
	START_OR_FAIL(f);                               \
	OPEN_OR_FAIL(f, "props/quads.gltf");            \
	f.settle();                                     \
	CViewportWidget *view = f.window()->viewport(); \
	CNavCubeControl &cube = view->navigationCube(); \
	ASSERT_TRUE(cube.shown());                      \
	ASSERT_TRUE(placed(view).shown()) << "the view is too small for the cube"

} // namespace

TEST(CUTMtledNavCube, theOverlayWithLegacyOpenGl)
{
	checkOverlay(ViewportOpenGl);
}

TEST(CUTMtledNavCube, theOverlayWithOpenGl3)
{
	checkOverlay(ViewportOpenGl3);
}

TEST(CUTMtledNavCube, theOverlayWithDirect3d)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "Direct3D is a Windows driver";
#endif
	checkOverlay(ViewportDirect3d);
}

TEST(CUTMtledNavCube, aClickOnAFaceAnEdgeOrACornerTurnsTheViewAndKeepsItsTarget)
{
	CUBE_WINDOW(f);
	// nobody sees the offscreen platform: the turns are at once there
	EXPECT_EQ(cube.turnMilliseconds(), 0);
	NL3D::CNavMouseListener &nav = navigation(f);
	const CMatrix start = nav.getViewMatrix();
	const CVector target = nav.target();
	const float distance = nav.targetDistance();
	// the first view of the scene, from above the front left: the front, the left and the top are seen
	ASSERT_TRUE(faceSeen(view, NavCube::Front));
	ASSERT_TRUE(faceSeen(view, NavCube::Left));
	ASSERT_TRUE(faceSeen(view, NavCube::Top));
	EXPECT_FALSE(faceSeen(view, NavCube::Back));

	// the middle of the front face: the front view, the target and the distance kept, nothing selected
	clickAt(view, facePoint(view, NavCube::Front));
	EXPECT_TRUE(sameRotation(nav.getViewMatrix(), NavCube::viewRotation(NavCube::Front)));
	EXPECT_LT((nav.target() - target).norm(), 1e-5f);
	EXPECT_NEAR(nav.targetDistance(), distance, distance * 1e-4f);
	EXPECT_LT((nav.getViewMatrix().getPos() + nav.getViewMatrix().getJ() * distance - target).norm(), distance * 1e-4f);
	EXPECT_TRUE(f.controller()->activeScene()->selectedNodes().empty());
	EXPECT_FALSE(nav.isNavigating());
	// one step of the view history
	EXPECT_TRUE(nav.viewUndo());
	EXPECT_TRUE(sameCamera(nav.getViewMatrix(), start));
	EXPECT_TRUE(nav.viewRedo());
	// a click on the view it is at turns nothing and makes no step of the history
	clickAt(view, facePoint(view, NavCube::Front));
	EXPECT_TRUE(nav.viewUndo());
	EXPECT_TRUE(sameCamera(nav.getViewMatrix(), start));
	EXPECT_TRUE(nav.viewRedo());

	// from the front: the top right corner of the front face is the top front right corner of the cube
	clickAt(view, facePoint(view, NavCube::Front, 0.8f, 0.8f));
	EXPECT_TRUE(sameRotation(nav.getViewMatrix(), NavCube::viewRotation(SCubeView(1, -1, 1))));
	// from that corner: the band of the top face toward the front is the edge between them
	ASSERT_TRUE(faceSeen(view, NavCube::Top));
	clickAt(view, facePoint(view, NavCube::Top, 0.f, -0.8f));
	EXPECT_TRUE(sameRotation(nav.getViewMatrix(), NavCube::viewRotation(SCubeView(0, -1, 1))));
	// the right face from the top front edge is edge on: the top's band toward the right, the top right edge
	clickAt(view, facePoint(view, NavCube::Top, 0.8f, 0.f));
	EXPECT_TRUE(sameRotation(nav.getViewMatrix(), NavCube::viewRotation(SCubeView(1, 0, 1))));
	// the middle of the top: straight down, +Y up the screen
	clickAt(view, facePoint(view, NavCube::Top));
	EXPECT_TRUE(sameRotation(nav.getViewMatrix(), NavCube::viewRotation(NavCube::Top)));
	EXPECT_LT((nav.getViewMatrix().getK() - CVector(0.f, 1.f, 0.f)).norm(), 1e-4f);
	// through all of it the target and the distance stay
	EXPECT_LT((nav.target() - target).norm(), 1e-4f);
	EXPECT_NEAR(nav.targetDistance(), distance, distance * 1e-4f);

	// the home button: the first view again
	clickAt(view, placed(view).homeCentre());
	EXPECT_TRUE(sameCamera(nav.getViewMatrix(), start));
	EXPECT_LT((nav.target() - target).norm(), 1e-5f);
}

TEST(CUTMtledNavCube, theHoverTheDragAndThePointerElsewhere)
{
	CUBE_WINDOW(f);
	NL3D::CNavMouseListener &nav = navigation(f);
	const CMatrix start = nav.getViewMatrix();
	const CVector target = nav.target();
	const float distance = nav.targetDistance();

	// the pointer over the front face: what a click turns to, in the highlight, with the hand
	QPoint place;
	const QImage plain = cube.picture(view->palette(), place);
	hoverAt(view, facePoint(view, NavCube::Front));
	EXPECT_EQ(cube.hovered().Kind, SCubeHit::View);
	EXPECT_TRUE(cube.hovered().Target == NavCube::Front);
	EXPECT_EQ(view->cursor().shape(), Qt::PointingHandCursor);
	const QImage lit = cube.picture(view->palette(), place);
	int inside = 0, outside = 0;
	differences(plain, lit, QRect(0, 0, plain.width(), plain.height()), inside, outside);
	EXPECT_GT(inside, 200) << "the hovered face is lit";
	hoverAt(view, facePoint(view, NavCube::Front, -0.85f, 0.85f));
	EXPECT_TRUE(cube.hovered().Target == SCubeView(-1, -1, 1)) << NavCube::viewName(cube.hovered().Target);
	EXPECT_NE(CNavCubeControl::toolTip(cube.hovered()).indexOf("top front left"), -1);
	// away from it, nothing, and the pointer of the view
	const CNavCubeLayout &layout = placed(view);
	const CVector2f corner(layout.left() + 3.f, layout.top() + layout.size() - 3.f);
	{
		quint32 node = 0;
		uint index = 0;
		TMaterialId material = 0;
		ASSERT_FALSE(f.controller()->scene()->pickPlace((int)corner.x, (int)corner.y, node, index, material)) << "the corner of the box shows no node";
	}
	hoverAt(view, corner);
	EXPECT_EQ(cube.hovered().Kind, SCubeHit::None);
	EXPECT_EQ(view->cursor().shape(), Qt::ArrowCursor);
	EXPECT_TRUE(sameCamera(nav.getViewMatrix(), start)) << "hovering moves nothing";

	// a drag on the cube orbits about the target: to the right the camera goes round, down it goes up
	const SCubeOrientation before = NavCube::orientationOf(start);
	dragAt(view, facePoint(view, NavCube::Front), CVector2f(40.f, 0.f) * (float)view->devicePixelRatioF());
	SCubeOrientation after = NavCube::orientationOf(nav.getViewMatrix());
	EXPECT_LT(after.Heading, before.Heading - 0.2f) << "the cube follows the pointer to the right";
	EXPECT_NEAR(after.Pitch, before.Pitch, 1e-4f);
	EXPECT_NEAR(after.Roll, 0.f, 1e-4f);
	EXPECT_LT((nav.target() - target).norm(), 1e-4f);
	EXPECT_NEAR(nav.targetDistance(), distance, distance * 1e-4f);
	EXPECT_FALSE(nav.isNavigating());
	EXPECT_FALSE(sameRotation(nav.getViewMatrix(), NavCube::viewRotation(NavCube::Front), 1e-2f)) << "a drag is no click";
	const CMatrix orbited = nav.getViewMatrix();
	dragAt(view, CVector2f(layout.centre()), CVector2f(0.f, 30.f) * (float)view->devicePixelRatioF());
	after = NavCube::orientationOf(nav.getViewMatrix());
	EXPECT_LT(after.Pitch, NavCube::orientationOf(orbited).Pitch - 0.2f) << "down tips the top toward the viewer";
	// as far as straight down, no farther
	dragAt(view, CVector2f(layout.centre()), CVector2f(0.f, 400.f) * (float)view->devicePixelRatioF());
	EXPECT_NEAR(NavCube::orientationOf(nav.getViewMatrix()).Pitch, -(float)NLMISC::Pi * 0.5f, 1e-4f);
	EXPECT_GT(nav.getViewMatrix().getK().z, -1e-4f) << "never over the top";
	// each drag one step of the view history
	EXPECT_TRUE(nav.viewUndo());
	EXPECT_TRUE(nav.viewUndo());
	EXPECT_TRUE(sameCamera(nav.getViewMatrix(), orbited));
	EXPECT_TRUE(nav.viewUndo());
	EXPECT_TRUE(sameCamera(nav.getViewMatrix(), start));

	// the box around the cube is the view's: a left drag from its corner pans
	dragAt(view, corner, CVector2f(-60.f, 20.f));
	EXPECT_GT((nav.target() - target).norm(), 1e-4f) << "the left drag from empty space pans";
	EXPECT_TRUE((nav.getViewMatrix().getJ() - start.getJ()).norm() < 1e-5f);
	EXPECT_TRUE(nav.viewUndo());
	// the middle button on the cube pans as anywhere in the view
	dragAt(view, facePoint(view, NavCube::Front), CVector2f(-50.f, 20.f), Qt::MiddleButton);
	EXPECT_GT((nav.target() - target).norm(), 1e-4f) << "the middle drag over the cube pans";
	EXPECT_TRUE(nav.viewUndo());
	EXPECT_TRUE(sameCamera(nav.getViewMatrix(), start));
	// the wheel over the cube zooms
	QWheelEvent wheel(QPointF(logical(view, facePoint(view, NavCube::Front))), QPointF(view->mapToGlobal(logical(view, facePoint(view, NavCube::Front)))),
	    QPoint(), QPoint(0, 120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
	QApplication::sendEvent(view, &wheel);
	EXPECT_LT(nav.targetDistance(), distance * 0.95f);

	// a press on the cube leaves the keyboard focus where it is
	QTreeView *tree = f.window()->findChild<QTreeView *>();
	ASSERT_NE(tree, nullptr);
	tree->setFocus();
	processEvents();
	QWidget *focused = QApplication::focusWidget();
	clickAt(view, facePoint(view, NavCube::Left));
	EXPECT_TRUE(sameRotation(nav.getViewMatrix(), NavCube::viewRotation(NavCube::Left)));
	EXPECT_EQ(QApplication::focusWidget(), focused);
	// a press elsewhere in the view takes it, as before
	clickAt(view, corner);
	EXPECT_EQ(QApplication::focusWidget(), (QWidget *)view);
}

TEST(CUTMtledNavCube, theMenuTheKeysTheHomeViewAndTheSetting)
{
	CUBE_WINDOW(f);
	NL3D::CNavMouseListener &nav = navigation(f);
	const CMatrix start = nav.getViewMatrix();
	const CVector target = nav.target();
	const float distance = nav.targetDistance();

	// View > Orientation: the six straight views, keys of the view after the numeric keypad
	struct SEntry
	{
		const char *Name;
		SCubeView View;
		QKeySequence Key;
	};
	const SEntry entries[] = { { "viewAction_front", NavCube::Front, QKeySequence(Qt::Key_1) },
		{ "viewAction_back", NavCube::Back, QKeySequence(Qt::CTRL | Qt::Key_1) }, { "viewAction_left", NavCube::Left, QKeySequence(Qt::CTRL | Qt::Key_3) },
		{ "viewAction_right", NavCube::Right, QKeySequence(Qt::Key_3) }, { "viewAction_top", NavCube::Top, QKeySequence(Qt::Key_7) },
		{ "viewAction_bottom", NavCube::Bottom, QKeySequence(Qt::CTRL | Qt::Key_7) } };
	for (const SEntry &entry : entries)
	{
		QAction *a = action(f, entry.Name);
		ASSERT_NE(a, nullptr) << entry.Name;
		EXPECT_EQ(a->shortcut(), entry.Key) << entry.Name;
		EXPECT_EQ(a->shortcutContext(), Qt::WidgetWithChildrenShortcut) << entry.Name;
		EXPECT_TRUE(view->actions().contains(a)) << entry.Name;
		a->trigger();
		EXPECT_TRUE(sameRotation(nav.getViewMatrix(), NavCube::viewRotation(entry.View))) << entry.Name;
		EXPECT_LT((nav.target() - target).norm(), 1e-4f) << entry.Name;
		EXPECT_NEAR(nav.targetDistance(), distance, distance * 1e-4f) << entry.Name;
	}
	// no key is taken twice by the window and the view together: a key of the window works in the view too, and Qt
	// triggers neither of two actions that share a key where both apply
	QList<QAction *> actions = view->actions();
	for (QAction *a : f.window()->findChildren<QAction *>())
		if (!actions.contains(a) && (a->shortcutContext() == Qt::WindowShortcut || a->shortcutContext() == Qt::ApplicationShortcut))
			actions.append(a);
	QHash<QString, QString> keyOwners;
	for (QAction *a : actions)
	{
		const QString name = a->objectName().isEmpty() ? a->text() : a->objectName();
		for (const QKeySequence &key : a->shortcuts())
		{
			if (key.isEmpty())
				continue;
			const QString text = key.toString(QKeySequence::PortableText);
			EXPECT_FALSE(keyOwners.contains(text)) << text.toStdString() << " is the key of " << keyOwners.value(text).toStdString() << " and of " << name.toStdString();
			keyOwners.insert(text, name);
		}
	}
	// (the keys of the window and of the view are among them)
	EXPECT_EQ("saveAction", keyOwners.value(QKeySequence(QKeySequence::Save).toString(QKeySequence::PortableText)).toStdString());
	EXPECT_EQ("viewAction_back", keyOwners.value("Ctrl+1").toStdString());
	EXPECT_EQ("gridAction", keyOwners.value("G").toStdString());
	EXPECT_EQ("nodePageAction", keyOwners.value("Ctrl+Shift+N").toStdString());
	EXPECT_EQ("materialPageAction", keyOwners.value("Ctrl+Shift+M").toStdString());
	// the home view, Home in the view
	QAction *home = action(f, "homeViewAction");
	ASSERT_NE(home, nullptr);
	EXPECT_EQ(home->shortcut(), QKeySequence(Qt::Key_Home));
	home->trigger();
	EXPECT_TRUE(sameCamera(nav.getViewMatrix(), start));
	CMatrix homeCamera;
	CVector homeTarget;
	view->core().homeView(homeCamera, homeTarget);
	EXPECT_TRUE(sameCamera(nav.getViewMatrix(), homeCamera));
	// a panned and zoomed view goes home with its framing
	dragAt(view, CVector2f(placed(view).left() + 3.f, placed(view).top() + placed(view).size() - 3.f), CVector2f(-80.f, 30.f));
	ASSERT_GT((nav.target() - target).norm(), 1e-4f);
	home->trigger();
	EXPECT_TRUE(sameCamera(nav.getViewMatrix(), start));
	EXPECT_LT((nav.target() - target).norm(), 1e-4f);

	// View > Navigation Cube: on by default, kept by the settings, and hidden it neither draws nor takes the pointer
	QAction *shown = action(f, "navigationCubeAction");
	ASSERT_NE(shown, nullptr);
	EXPECT_TRUE(shown->isChecked());
	EXPECT_TRUE(f.settings().navigationCube());
	const CVector2f front = facePoint(view, NavCube::Front);
	shown->setChecked(false);
	EXPECT_FALSE(cube.shown());
	EXPECT_FALSE(f.settings().navigationCube());
	waitFor(60);
	EXPECT_FALSE(view->core().hasOverlay());
	QPoint place;
	EXPECT_TRUE(cube.picture(view->palette(), place).isNull());
	EXPECT_EQ(cube.hitAt(QPointF(front.x, front.y)).Kind, SCubeHit::None);
	// a click where the cube was is the view's: a click on empty space
	clickAt(view, front);
	EXPECT_TRUE(sameCamera(nav.getViewMatrix(), start));
	// the turns still work
	action(f, "viewAction_top")->trigger();
	EXPECT_TRUE(sameRotation(nav.getViewMatrix(), NavCube::viewRotation(NavCube::Top)));
	shown->setChecked(true);
	EXPECT_TRUE(cube.shown());
	EXPECT_TRUE(f.settings().navigationCube());
	waitFor(60);
	EXPECT_TRUE(view->core().hasOverlay());
}

TEST(CUTMtledNavCube, aTurnTakesItsTimeAndAnotherNavigationEndsIt)
{
	CUBE_WINDOW(f);
	NL3D::CNavMouseListener &nav = navigation(f);
	const CMatrix start = nav.getViewMatrix();
	const CVector target = nav.target();
	const float distance = nav.targetDistance();
	cube.setTurnMilliseconds(400);

	// on its way between frames, upright, about the same target at the same distance
	action(f, "viewAction_front")->trigger();
	EXPECT_TRUE(cube.turning());
	EXPECT_TRUE(sameCamera(nav.getViewMatrix(), start)) << "the turn moves with the frames";
	waitFor(150);
	ASSERT_TRUE(cube.turning());
	const CMatrix between = nav.getViewMatrix();
	EXPECT_FALSE(sameRotation(between, start, 1e-3f));
	EXPECT_FALSE(sameRotation(between, NavCube::viewRotation(NavCube::Front), 1e-3f));
	EXPECT_NEAR(between.getI().z, 0.f, 1e-4f);
	EXPECT_LT((nav.target() - target).norm(), 1e-4f);
	EXPECT_NEAR(nav.targetDistance(), distance, distance * 1e-4f);
	ASSERT_TRUE(waitUntil([&cube]() { return !cube.turning(); }, 3000));
	EXPECT_TRUE(sameRotation(nav.getViewMatrix(), NavCube::viewRotation(NavCube::Front)));
	// one step of the view history for the whole turn
	EXPECT_TRUE(nav.viewUndo());
	EXPECT_TRUE(sameCamera(nav.getViewMatrix(), start));

	// the wheel during a turn ends it where it is
	action(f, "viewAction_top")->trigger();
	waitFor(100);
	ASSERT_TRUE(cube.turning());
	const QPoint middle = view->rect().center();
	QWheelEvent wheel(QPointF(middle), QPointF(view->mapToGlobal(middle)), QPoint(), QPoint(0, 120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
	QApplication::sendEvent(view, &wheel);
	waitFor(60);
	EXPECT_FALSE(cube.turning());
	EXPECT_FALSE(sameRotation(nav.getViewMatrix(), NavCube::viewRotation(NavCube::Top), 1e-3f));
	// a turn from the middle of another goes on from where it is: a single step of the history
	action(f, "homeViewAction")->trigger();
	ASSERT_TRUE(waitUntil([&cube]() { return !cube.turning(); }, 3000));
	const CMatrix home = nav.getViewMatrix();
	action(f, "viewAction_right")->trigger();
	waitFor(100);
	action(f, "viewAction_left")->trigger();
	ASSERT_TRUE(waitUntil([&cube]() { return !cube.turning(); }, 3000));
	EXPECT_TRUE(sameRotation(nav.getViewMatrix(), NavCube::viewRotation(NavCube::Left)));
	EXPECT_TRUE(nav.viewUndo());
	EXPECT_TRUE(sameCamera(nav.getViewMatrix(), home));

	// Shift+Z before the first frame of a turn takes its step back and ends it there
	action(f, "viewAction_front")->trigger();
	ASSERT_TRUE(cube.turning());
	EXPECT_TRUE(nav.viewUndo());
	waitFor(100);
	EXPECT_FALSE(cube.turning());
	EXPECT_TRUE(sameCamera(nav.getViewMatrix(), home));

	// a click on the cube while it turns under a pointer held still is a click on what was pressed
	action(f, "viewAction_back")->trigger();
	waitFor(60);
	ASSERT_TRUE(cube.turning());
	const CVector2f held = CVector2f(placed(view).centre());
	const SCubeHit pressed = cube.hitAt(QPointF(held.x, held.y));
	ASSERT_EQ(pressed.Kind, SCubeHit::View);
	pressAt(view, held);
	waitFor(150);
	releaseAt(view, held);
	ASSERT_TRUE(waitUntil([&cube]() { return !cube.turning(); }, 3000));
	EXPECT_TRUE(sameRotation(nav.getViewMatrix(), NavCube::viewRotation(pressed.Target))) << NavCube::viewName(pressed.Target);

	// the second press of a double click on the cube turns nothing: the view turns to what the first click was on
	action(f, "homeViewAction")->trigger();
	ASSERT_TRUE(waitUntil([&cube]() { return !cube.turning(); }, 3000));
	const CVector2f front = facePoint(view, NavCube::Front);
	clickAt(view, front);
	ASSERT_TRUE(cube.turning());
	waitFor(80);
	sendMouse(view, QEvent::MouseButtonDblClick, logical(view, front), Qt::LeftButton, Qt::LeftButton);
	releaseAt(view, front);
	ASSERT_TRUE(waitUntil([&cube]() { return !cube.turning(); }, 3000));
	EXPECT_TRUE(sameRotation(nav.getViewMatrix(), NavCube::viewRotation(NavCube::Front)));

	// a press whose release the view never saw ends at the next move without a button: no orbit with the bare pointer
	cube.setTurnMilliseconds(0);
	const CMatrix still = nav.getViewMatrix();
	pressAt(view, facePoint(view, NavCube::Front));
	ASSERT_TRUE(cube.pressed());
	hoverAt(view, facePoint(view, NavCube::Front) + CVector2f(40.f, 30.f));
	EXPECT_FALSE(cube.pressed());
	hoverAt(view, facePoint(view, NavCube::Front) + CVector2f(80.f, 60.f));
	EXPECT_TRUE(sameCamera(nav.getViewMatrix(), still));
	EXPECT_FALSE(nav.isNavigating());
}

TEST(CUTMtledNavCube, theSceneFrameLeavesTheCubeOutAndTheWindowShowsIt)
{
	CUBE_WINDOW(f);
	const QRect box = boxOf(placed(view));
	const QImage scene = view->grabFrame();
	const QImage shown = view->grabShownFrame();
	ASSERT_FALSE(scene.isNull());
	ASSERT_EQ(scene.size(), shown.size());
	int inside = 0, outside = 0;
	differences(scene, shown, box, inside, outside);
	EXPECT_GT(inside, box.width() * box.height() / 8) << "the cube is in the picture of the view as shown";
	EXPECT_EQ(outside, 0);
	// the frame of the scene is the same with the cube hidden
	action(f, "navigationCubeAction")->setChecked(false);
	differences(scene, view->grabFrame(), box, inside, outside);
	EXPECT_EQ(inside, 0);
	EXPECT_EQ(outside, 0);
	differences(scene, view->grabShownFrame(), box, inside, outside);
	EXPECT_EQ(inside, 0) << "nothing over the view without the cube";
	action(f, "navigationCubeAction")->setChecked(true);
	// the frame the driver draws for the screen holds the same cube as the picture of the window
	view->navigationCube().beforeFrame(view->palette());
	NLMISC::CBitmap frame;
	ASSERT_TRUE(view->core().render(false));
	view->core().readBack(frame);
	differences(CSampleRenderer::toImage(frame), view->grabShownFrame(), box, inside, outside);
	EXPECT_EQ(inside, 0);
	f.window()->grabWindow().save(navCubeReviewDir() + "/window.png");
}

TEST(CUTMtledNavCube, picturesInTheLightAndDarkThemesAt100And200Percent)
{
	struct STheme
	{
		TTheme Theme;
		const char *Name;
	};
	const STheme themes[] = { { ThemeLight, "light" }, { ThemeDark, "dark" } };
	struct SCase
	{
		const char *Name;
		CMatrix Rotation;
		SCubeHit Hover;
		bool Pressed;
	};
	CMatrix threeQuarter;
	{
		const CVector j = CVector(0.55f, 0.65f, -0.55f).normed();
		const CVector i = (j ^ CVector::K).normed();
		threeQuarter.identity();
		threeQuarter.setRot(i, j, i ^ j, true);
	}
	SCubeHit face, edge, corner, home;
	face.Kind = edge.Kind = corner.Kind = SCubeHit::View;
	face.Target = NavCube::Front;
	edge.Target = SCubeView(0, -1, 1);
	corner.Target = SCubeView(-1, -1, 1);
	home.Kind = SCubeHit::Home;
	SCubeOrientation orbit = NavCube::viewOrientation(SCubeView(1, 1, 1));
	orbit.Heading += 0.3f;
	const SCase cases[] = { { "home_view", threeQuarter, SCubeHit(), false }, { "front_face_hovered", threeQuarter, face, false },
		{ "top_front_edge_hovered", threeQuarter, edge, false }, { "corner_pressed", threeQuarter, corner, true },
		{ "front_view", NavCube::viewRotation(NavCube::Front), SCubeHit(), false }, { "top_view", NavCube::viewRotation(NavCube::Top), face, false },
		{ "from_the_back", NavCube::rotationOf(orbit), SCubeHit(), false }, { "home_hovered", NavCube::viewRotation(SCubeView(1, -1, 1)), home, false } };
	const int count = (int)(sizeof(cases) / sizeof(cases[0]));
	// on the default background of the view and on a light one
	const QColor backgrounds[] = { QColor(78, 80, 84), QColor(205, 210, 215) };
	for (const STheme &theme : themes)
	{
		applyTheme(theme.Theme);
		const QPalette palette = QApplication::palette();
		for (int scale = 1; scale <= 2; ++scale)
		{
			CNavCubeLayout layout;
			layout.place(800.f * scale, 600.f * scale, (float)scale);
			const int side = (int)layout.size();
			QImage sheet(side * count, side * 2, QImage::Format_RGB32);
			QPainter painter(&sheet);
			for (int row = 0; row < 2; ++row)
				painter.fillRect(QRect(0, row * side, side * count, side), backgrounds[row]);
			for (int c = 0; c < count; ++c)
			{
				layout.setRotation(cases[c].Rotation);
				const QImage picture = CNavCubeControl::paint(layout, cases[c].Hover, cases[c].Pressed, palette);
				ASSERT_EQ(picture.width(), side);
				int covered = 0;
				for (int y = 0; y < picture.height(); ++y)
					for (int x = 0; x < picture.width(); ++x)
						covered += qAlpha(picture.pixel(x, y)) > 128 ? 1 : 0;
				EXPECT_GT(covered, side * side / 6) << cases[c].Name;
				for (int row = 0; row < 2; ++row)
					painter.drawImage(QPoint(c * side, row * side), picture);
			}
			painter.end();
			const QString file = QString("%1/nav_cube_%2_%3.png").arg(navCubeReviewDir(), QString::fromLatin1(theme.Name)).arg(scale * 100);
			EXPECT_TRUE(sheet.save(file)) << file.toStdString();
		}
	}
	applyTheme(ThemeSystem);
}

// The home button and the axes beside the cube, enlarged for a look at their placement: the cube turned as the home view, the
// front, the top, the right, a view from the back, the front right and one from below, at 100 % (four times enlarged) and at
// 200 % (twice enlarged); and the first row again with the lines of the placement drawn over it: the box, its middle, and the
// column of the centre of the home button and the origin of the axes
TEST(CUTMtledNavCube, picturesOfThePlacementOfTheHomeButtonAndTheAxes)
{
	applyTheme(ThemeDark);
	const QPalette palette = QApplication::palette();
	CMatrix home, fromBack, fromBelow;
	{
		const CVector j = CVector(0.55f, 0.65f, -0.55f).normed();
		const CVector i = (j ^ CVector::K).normed();
		home.identity();
		home.setRot(i, j, i ^ j, true);
	}
	SCubeOrientation orbit = NavCube::viewOrientation(SCubeView(1, 1, 1));
	orbit.Heading += 0.3f;
	fromBack = NavCube::rotationOf(orbit);
	fromBelow = NavCube::viewRotation(SCubeView(-1, -1, -1));
	const CMatrix rotations[] = { home, NavCube::viewRotation(NavCube::Front), NavCube::viewRotation(NavCube::Top), NavCube::viewRotation(NavCube::Right), fromBack,
		NavCube::viewRotation(SCubeView(1, -1, 1)), fromBelow };
	const int count = (int)(sizeof(rotations) / sizeof(rotations[0]));
	const QColor background(78, 80, 84);
	for (int scale = 1; scale <= 2; ++scale)
	{
		const int zoom = 4 / scale;
		CNavCubeLayout layout;
		layout.place(800.f * scale, 600.f * scale, (float)scale);
		const int side = (int)layout.size();
		for (int guides = 0; guides < (scale == 1 ? 2 : 1); ++guides)
		{
			QImage sheet(side * zoom * count, side * zoom, QImage::Format_RGB32);
			sheet.fill(background);
			QPainter painter(&sheet);
			for (int c = 0; c < count; ++c)
			{
				layout.setRotation(rotations[c]);
				const QImage picture = CNavCubeControl::paint(layout, SCubeHit(), false, palette);
				ASSERT_EQ(picture.width(), side);
				painter.drawImage(QPoint(c * side * zoom, 0), picture.scaled(side * zoom, side * zoom, Qt::IgnoreAspectRatio, Qt::FastTransformation));
				if (guides)
				{
					// in the pixels of the enlarged picture, from the box's top left
					const QPointF corner(c * side * zoom, 0);
					const auto at = [&](const NLMISC::CVector2f &p) {
						return corner + QPointF((p.x - layout.left()) * zoom, (p.y - layout.top()) * zoom);
					};
					painter.setPen(QPen(QColor(255, 255, 255, 110), 1));
					painter.drawRect(QRectF(corner, QSizeF(side * zoom - 1, side * zoom - 1)));
					painter.drawLine(at(layout.centre()) - QPointF(side * zoom / 2.0, 0), at(layout.centre()) + QPointF(side * zoom / 2.0, 0));
					painter.drawLine(at(layout.centre()) - QPointF(0, side * zoom / 2.0), at(layout.centre()) + QPointF(0, side * zoom / 2.0));
					painter.setPen(QPen(QColor(255, 210, 60, 200), 1));
					painter.drawLine(QPointF(at(layout.homeCentre()).x(), 0), QPointF(at(layout.homeCentre()).x(), side * zoom));
					painter.setPen(QPen(QColor(90, 220, 255, 200), 1));
					painter.drawLine(QPointF(at(layout.axesOrigin()).x(), 0), QPointF(at(layout.axesOrigin()).x(), side * zoom));
				}
			}
			painter.end();
			const QString file = QString("%1/placement_%2%3.png").arg(navCubeReviewDir()).arg(scale * 100).arg(guides ? QString("_lines") : QString());
			EXPECT_TRUE(sheet.save(file)) << file.toStdString();
		}
	}
	applyTheme(ThemeSystem);
}
