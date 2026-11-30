/**
 * \file ut_mtled_zone_display.it.cpp
 * \brief The landscape of a scene with patch meshes in the view's display modes: the selection outline, the wireframe,
 * Checker and Textures Off, with the three drivers.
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

#include "integration_support.h"
#include "test_events.h"

#include "doc/document.h"
#include "ui/edit_interfaces.h"
#include "ui/main_window.h"
#include "ui/session_controller.h"
#include "viewport/display_modes.h"
#include "viewport/scene_binding.h"
#include "viewport/viewport_core.h"
#include "viewport/viewport_widget.h"

#include <nel/misc/aabbox.h>
#include <nel/3d/frustum.h>
#include <nel/3d/zone.h>

#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QImage>
#include <QPainter>

#include <algorithm>
#include <cstdlib>
#include <functional>
#include <iostream>

#include <gtest/gtest.h>

namespace {

/// The Matis capital: zones and the buildings on them.
const char *Yrkanis = "landscape/ligo/jungle/max/zonematerial-foret-18_village_a.max";
/// One zone alone.
const char *PlainZone = "landscape/ligo/jungle/max/zonematerial-jungle-1.max";
/// Zones in a folder that names no ecosystem: no tile bank, the zones in checks.
const char *NoBank = "landscape/water/datasreusable/ecume/testzone.max";

const char *driverName(TViewportDriver driver)
{
	return driver == ViewportOpenGl ? "opengl" : driver == ViewportOpenGl3 ? "opengl3"
	                                                                       : "direct3d";
}

QString reviewDir()
{
	const QString dir = QString::fromUtf8(MTLED_REVIEW_APP_OUTPUT) + "/zone_display";
	QDir().mkpath(dir);
	return dir;
}

bool nearColour(const QColor &a, const QColor &b, int tolerance)
{
	return qAbs(a.red() - b.red()) <= tolerance && qAbs(a.green() - b.green()) <= tolerance && qAbs(a.blue() - b.blue()) <= tolerance;
}

/// The pixels of the selection outline's colour in a frame, or in a box of it.
int outlinePixels(const QImage &frame, const QRect &area = QRect())
{
	const NLMISC::CRGBA c = CViewportCore::outlineColour();
	const QColor outline(c.R, c.G, c.B);
	const QRect box = area.isNull() ? frame.rect() : area.intersected(frame.rect());
	int count = 0;
	for (int y = box.top(); y <= box.bottom(); ++y)
		for (int x = box.left(); x <= box.right(); ++x)
			count += nearColour(frame.pixelColor(x, y), outline, 2) ? 1 : 0;
	return count;
}

/// The view nodes of the zones (ZoneViewNodeBase and on, one per zone of the document), and of the other nodes shown.
void viewNodes(CEditorFixture &f, std::vector<quint32> &zones, std::vector<quint32> &meshes)
{
	const NLMTLDOC::CDocument *doc = f.document();
	for (size_t i = 0; doc && i < doc->zones().size(); ++i)
		zones.push_back(ZoneViewNodeBase + (quint32)i);
	for (const std::pair<quint32, QString> &node : f.controller()->scene()->shownNodes())
	{
		if (node.first < ZoneViewNodeBase)
			meshes.push_back(node.first);
	}
}

/// The camera straight above the middle of a box, looking down, the box filling about two thirds of the view's height.
void lookDown(CViewportCore &core, const NLMISC::CAABBox &box)
{
	const NLMISC::CVector centre = box.getCenter();
	const float half = std::max(box.getHalfSize().x, box.getHalfSize().y);
	const float distance = half / tanf((float)(30.0 * NLMISC::Pi / 180.0)) * 1.5f;
	NLMISC::CMatrix camera;
	camera.identity();
	camera.setRot(NLMISC::CVector::I, -NLMISC::CVector::K, NLMISC::CVector::J, true);
	camera.setPos(NLMISC::CVector(centre.x, centre.y, box.getMax().z + distance));
	core.navigation().setMatrix(camera);
	core.navigation().setTarget(NLMISC::CVector(centre.x, centre.y, box.getMin().z));
}

/// Where a point of the world is in a frame of the view.
QPoint pixelOf(CViewportCore &core, const QImage &frame, const NLMISC::CVector &world)
{
	core.updateFrustum();
	const NLMISC::CMatrix view = core.navigation().getViewMatrix().inverted();
	const NLMISC::CVector p = core.frustum().project(view * world);
	return QPoint((int)(p.x * (float)frame.width()), (int)((1.f - p.y) * (float)frame.height()));
}

} // namespace

/// The window on a file of the graphics folder, read where it is (nothing is written).
#define ZONE_DISPLAY_SETUP(f, file)                                                                         \
	if (corpusGraphics().isEmpty())                                                                         \
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";                     \
	{                                                                                                       \
		QString setupError;                                                                                 \
		ASSERT_TRUE((f).start(setupError, false)) << setupError.toStdString();                              \
		if (!(f).viewReady())                                                                               \
			GTEST_SKIP() << (f).window()->viewport()->problem().toStdString();                              \
		ASSERT_TRUE((f).openFile(corpusGraphics() + "/" + (file), setupError)) << setupError.toStdString(); \
		(f).settle(300);                                                                                    \
	}

/// A mesh selected over the landscape is outlined alone: the landscape, which is no instance of the view, is not drawn into
/// the outline's coverage (else the edge of the ground is outlined too).
TEST(CUTMtledZoneDisplay, aMeshOverTheLandscapeIsOutlinedAlone)
{
	for (int d = 0; d < ViewportDriverCount; ++d)
	{
		SCOPED_TRACE(driverName((TViewportDriver)d));
		CEditorFixture f((TViewportDriver)d);
		ZONE_DISPLAY_SETUP(f, Yrkanis);
		CViewportCore &core = f.window()->viewport()->core();
		ASSERT_TRUE(core.hasLandscape());
		CSceneBinding *scene = f.controller()->scene();
		std::vector<quint32> zones, meshes;
		viewNodes(f, zones, meshes);
		ASSERT_FALSE(zones.empty());
		ASSERT_FALSE(meshes.empty());
		// the whole scene, the edge of the ground in the view; a mesh selected
		core.frameAll();
		// the largest mesh of the scene
		quint32 mesh = meshes.front();
		float largest = 0.f;
		for (quint32 node : meshes)
		{
			NLMISC::CAABBox bounds;
			if (scene->boundsOfNodes(QVector<quint32>() << node, bounds) && bounds.getRadius() > largest)
			{
				largest = bounds.getRadius();
				mesh = node;
			}
		}
		f.controller()->selectNodes(std::vector<quint32>(1, f.active()->scene()->nodeOfViewNode(mesh)));
		f.settle(200);
		const QImage withGround = f.frame();
		withGround.save(reviewDir() + QString("/yrkanis_mesh_selected_%1.png").arg(driverName((TViewportDriver)d)));
		EXPECT_EQ(core.outlinedInLastFrame(), 1u);
		const int outlined = outlinePixels(withGround);
		// the same outline with the zones hidden
		for (quint32 zone : zones)
			scene->setNodeVisible(zone, false);
		const QImage withoutGround = f.frame();
		const int alone = outlinePixels(withoutGround);
		std::cout << "[ OUTLINE  ] " << driverName((TViewportDriver)d) << ": " << outlined << " pixels with the ground, " << alone << " without" << std::endl;
		EXPECT_GT(alone, 20);
		EXPECT_LE(outlined, alone + alone / 5 + 40) << "the ground is not outlined with the mesh";
	}
}

/// A zone selected: its outline goes around the zone as its patches cover it (the mesh of its patches, drawn into the
/// outline's coverage alone): seen from above, along the edges of the zone, nothing inside it.
TEST(CUTMtledZoneDisplay, aSelectedZoneIsOutlinedByItsPatches)
{
	for (int d = 0; d < ViewportDriverCount; ++d)
	{
		SCOPED_TRACE(driverName((TViewportDriver)d));
		CEditorFixture f((TViewportDriver)d);
		ZONE_DISPLAY_SETUP(f, PlainZone);
		CViewportCore &core = f.window()->viewport()->core();
		ASSERT_TRUE(core.hasLandscape());
		CSceneBinding *scene = f.controller()->scene();
		std::vector<quint32> zones, meshes;
		viewNodes(f, zones, meshes);
		ASSERT_FALSE(zones.empty());
		const quint32 zone = zones.front();
		NLMISC::CAABBox box;
		ASSERT_TRUE(scene->boundsOfNodes(QVector<quint32>() << zone, box));
		lookDown(core, box);
		const QImage plain = f.frame();
		EXPECT_EQ(outlinePixels(plain), 0) << "nothing selected";
		f.controller()->selectNodes(std::vector<quint32>(1, f.active()->scene()->nodeOfViewNode(zone)));
		f.settle(200);
		const QImage selected = f.frame();
		selected.save(reviewDir() + QString("/plain_zone_selected_%1.png").arg(driverName((TViewportDriver)d)));
		EXPECT_EQ(core.outlinedInLastFrame(), 1u);
		// around what the zone covers: the box of the outline is that of the zone drawn, a pixel or two larger, it runs all
		// around (more pixels than its perimeter) and nothing of it is inside
		const QColor background = plain.pixelColor(0, 0);
		QRect drawn, ring;
		for (int y = 0; y < plain.height(); ++y)
		{
			for (int x = 0; x < plain.width(); ++x)
			{
				if (!nearColour(plain.pixelColor(x, y), background, 6))
					drawn = drawn.united(QRect(x, y, 1, 1));
				const NLMISC::CRGBA c = CViewportCore::outlineColour();
				if (nearColour(selected.pixelColor(x, y), QColor(c.R, c.G, c.B), 2))
					ring = ring.united(QRect(x, y, 1, 1));
			}
		}
		ASSERT_GT(drawn.width(), 100);
		EXPECT_LE(std::abs(ring.left() - drawn.left()), 4) << "left";
		EXPECT_LE(std::abs(ring.right() - drawn.right()), 4) << "right";
		EXPECT_LE(std::abs(ring.top() - drawn.top()), 4) << "top";
		EXPECT_LE(std::abs(ring.bottom() - drawn.bottom()), 4) << "bottom";
		EXPECT_GT(outlinePixels(selected), 2 * (drawn.width() + drawn.height())) << "all around";
		const QRect inside = drawn.adjusted(drawn.width() / 4, drawn.height() / 4, -drawn.width() / 4, -drawn.height() / 4);
		EXPECT_EQ(outlinePixels(selected, inside), 0) << "nothing inside the zone";
		// the zone hidden: no outline
		scene->setNodeVisible(zone, false);
		EXPECT_EQ(outlinePixels(f.frame()), 0) << "a hidden zone has no outline";
	}
}

/// The view's options with a change.
void setOptions(CEditorFixture &f, const std::function<void(SViewportOptions &)> &change)
{
	SViewportOptions options = f.window()->viewportOptions();
	change(options);
	f.window()->setViewportOptions(options);
	f.settle(100);
}

/// The wireframe of a landscape: its tessellation as lines of the wire colour, alone and over the ground (the same lines,
/// nearer by the meshes' part of the distance), and never its own passes drawn as lines in the colours of its tiles.
TEST(CUTMtledZoneDisplay, theWireframeShowsTheTessellationOfTheLandscape)
{
	for (int d = 0; d < ViewportDriverCount; ++d)
	{
		SCOPED_TRACE(driverName((TViewportDriver)d));
		CEditorFixture f((TViewportDriver)d);
		ZONE_DISPLAY_SETUP(f, PlainZone);
		CViewportCore &core = f.window()->viewport()->core();
		ASSERT_TRUE(core.hasLandscape());
		std::vector<quint32> zones, meshes;
		viewNodes(f, zones, meshes);
		ASSERT_FALSE(zones.empty());
		NLMISC::CAABBox box;
		ASSERT_TRUE(f.controller()->scene()->boundsOfNodes(QVector<quint32>() << zones.front(), box));
		lookDown(core, box);
		const QImage shaded = f.frame();
		const QColor background = shaded.pixelColor(0, 0);
		const NLMISC::CRGBA darkRgba = CViewportCore::wireColour(core.options().Background, true), lightRgba = CViewportCore::wireColour(core.options().Background, false);
		const QColor dark(darkRgba.R, darkRgba.G, darkRgba.B), light(lightRgba.R, lightRgba.G, lightRgba.B);

		setOptions(f, [](SViewportOptions &o) { o.Surface = SurfaceWire; });
		const QImage wire = f.frame();
		wire.save(reviewDir() + QString("/plain_zone_wire_%1.png").arg(driverName((TViewportDriver)d)));
		EXPECT_GT(core.landscapeLinesInLastFrame(), 1000u) << "the tessellation's lines";
		int lines = 0, other = 0;
		for (int y = 0; y < wire.height(); ++y)
		{
			for (int x = 0; x < wire.width(); ++x)
			{
				const QColor p = wire.pixelColor(x, y);
				if (nearColour(p, light, 6))
					++lines;
				else if (!nearColour(p, background, 6))
					++other;
			}
		}
		std::cout << "[ WIRE     ] " << driverName((TViewportDriver)d) << ": " << core.landscapeLinesInLastFrame() << " lines, " << lines << " pixels of them, "
		          << other << " of other colours" << std::endl;
		EXPECT_GT(lines, wire.width() * wire.height() / 20) << "the landscape's lines";
		EXPECT_LE(other, lines / 100) << "nothing in the colours of its tiles";

		setOptions(f, [](SViewportOptions &o) { o.Surface = SurfaceShadedWire; });
		const QImage overlay = f.frame();
		overlay.save(reviewDir() + QString("/plain_zone_shaded_wire_%1.png").arg(driverName((TViewportDriver)d)));
		// the lines over the ground on the lines drawn alone, and most of them shown (the ground does not hide them)
		int over = 0, onLines = 0;
		for (int y = 0; y < overlay.height(); ++y)
		{
			for (int x = 0; x < overlay.width(); ++x)
			{
				if (!nearColour(overlay.pixelColor(x, y), dark, 6))
					continue;
				++over;
				onLines += nearColour(wire.pixelColor(x, y), light, 6) ? 1 : 0;
			}
		}
		std::cout << "[ WIRE     ] " << driverName((TViewportDriver)d) << ": " << over << " pixels of lines over the ground, " << onLines << " on the lines alone"
		          << std::endl;
		EXPECT_GT(over, lines / 2) << "the ground does not hide its own lines";
		EXPECT_GE(onLines, over * 95 / 100) << "the same lines";
		// a hidden zone has no lines
		f.controller()->scene()->setNodeVisible(zones.front(), false);
		f.frame();
		EXPECT_EQ(core.landscapeLinesInLastFrame(), 0u);
	}
}

/// The pixels of the ground (not the background) in a frame, those of a red cast (R above G: the checker's orange and
/// magenta, which no jungle tile has), and those without colour (R, G and B within 30: white tiles lit).
void groundColours(const QImage &frame, const QColor &background, int &ground, int &reddish, int &grey)
{
	ground = reddish = grey = 0;
	for (int y = 0; y < frame.height(); ++y)
	{
		for (int x = 0; x < frame.width(); ++x)
		{
			const QColor p = frame.pixelColor(x, y);
			if (nearColour(p, background, 6))
				continue;
			++ground;
			reddish += p.red() > p.green() + 20 ? 1 : 0;
			grey += std::max(p.red(), std::max(p.green(), p.blue())) - std::min(p.red(), std::min(p.green(), p.blue())) < 30 ? 1 : 0;
		}
	}
}

/// The mean lightness of the ground in a frame, 0 to 255.
double groundLightness(const QImage &frame, const QColor &background)
{
	double sum = 0.0;
	int n = 0;
	for (int y = 0; y < frame.height(); ++y)
	{
		for (int x = 0; x < frame.width(); ++x)
		{
			const QColor p = frame.pixelColor(x, y);
			if (nearColour(p, background, 6))
				continue;
			sum += p.lightness();
			++n;
		}
	}
	return n ? sum / n : 0.0;
}

/// Checker and Textures Off on the landscape: its tile textures stand in as on a mesh (the checker at each tile picture's
/// size, white), its tile colours and lighting stay, and the textures come back with Textured.
TEST(CUTMtledZoneDisplay, checkerAndTexturesOffOnTheLandscape)
{
	for (int d = 0; d < ViewportDriverCount; ++d)
	{
		SCOPED_TRACE(driverName((TViewportDriver)d));
		CEditorFixture f((TViewportDriver)d);
		ZONE_DISPLAY_SETUP(f, PlainZone);
		CViewportCore &core = f.window()->viewport()->core();
		ASSERT_TRUE(core.hasLandscape());
		std::vector<quint32> zones, meshes;
		viewNodes(f, zones, meshes);
		ASSERT_FALSE(zones.empty());
		NLMISC::CAABBox box;
		ASSERT_TRUE(f.controller()->scene()->boundsOfNodes(QVector<quint32>() << zones.front(), box));
		lookDown(core, box);
		const QImage textured = f.frame();
		const QColor background = textured.pixelColor(0, 0);
		int ground = 0, reddish = 0, grey = 0;
		groundColours(textured, background, ground, reddish, grey);
		ASSERT_GT(ground, textured.width() * textured.height() / 4);
		EXPECT_TRUE(core.tileStandIns().empty());
		std::cout << "[ TILES    ] " << driverName((TViewportDriver)d) << " textured: " << ground << " ground, " << reddish << " reddish, " << grey << " grey" << std::endl;

		QElapsedTimer clock;
		clock.start();
		setOptions(f, [](SViewportOptions &o) { o.Textures = TexturesChecker; });
		const QImage checker = f.frame();
		const qint64 switched = clock.elapsed();
		checker.save(reviewDir() + QString("/plain_zone_checker_%1.png").arg(driverName((TViewportDriver)d)));
		int checkers = 0;
		for (const NLMISC::CSmartPtr<NL3D::ITexture> &texture : core.tileStandIns())
		{
			const CTileStandInTexture *standIn = dynamic_cast<const CTileStandInTexture *>((const NL3D::ITexture *)texture);
			ASSERT_TRUE(standIn);
			if (standIn->kind() != CTileStandInTexture::Checker)
				continue;
			++checkers;
			// the tile pictures are 128 or 256 a side
			EXPECT_TRUE(standIn->standInWidth() == 128 || standIn->standInWidth() == 256) << standIn->getShareName() << " " << standIn->standInWidth();
		}
		EXPECT_GT(checkers, 0);
		int cGround = 0, cReddish = 0, cGrey = 0;
		groundColours(checker, background, cGround, cReddish, cGrey);
		std::cout << "[ TILES    ] " << driverName((TViewportDriver)d) << " checker: " << core.tileStandIns().size() << " stand-ins (" << checkers << " checkers), "
		          << cGround << " ground, " << cReddish << " reddish, " << cGrey << " grey; " << switched << " ms" << std::endl;
		EXPECT_GT(cReddish, reddish + ground / 10) << "the checker's tones on the ground";

		setOptions(f, [](SViewportOptions &o) { o.Textures = TexturesOff; });
		const QImage off = f.frame();
		off.save(reviewDir() + QString("/plain_zone_textures_off_%1.png").arg(driverName((TViewportDriver)d)));
		int oGround = 0, oReddish = 0, oGrey = 0;
		groundColours(off, background, oGround, oReddish, oGrey);
		const double texturedLight = groundLightness(textured, background), offLight = groundLightness(off, background);
		std::cout << "[ TILES    ] " << driverName((TViewportDriver)d) << " off: " << oGround << " ground, " << oReddish << " reddish, " << oGrey << " grey; lightness "
		          << offLight << " against " << texturedLight << " textured" << std::endl;
		for (const NLMISC::CSmartPtr<NL3D::ITexture> &texture : core.tileStandIns())
		{
			const CTileStandInTexture *standIn = dynamic_cast<const CTileStandInTexture *>((const NL3D::ITexture *)texture);
			ASSERT_TRUE(standIn);
			EXPECT_NE(standIn->kind(), CTileStandInTexture::Checker);
		}
		// the tiles white: the tile colours and the light, much lighter than the dark jungle textures, less coloured
		EXPECT_GT(offLight, texturedLight + 40.0) << "the tile textures are white";
		EXPECT_GT(oGrey, grey + ground / 10) << "less coloured than the textures";
		// close up, the checker's cells on the ground
		setOptions(f, [](SViewportOptions &o) { o.Textures = TexturesChecker; });
		NLMISC::CAABBox close;
		close.setCenter(box.getCenter());
		close.setHalfSize(NLMISC::CVector(8.f, 8.f, box.getHalfSize().z));
		lookDown(core, close);
		f.frame().save(reviewDir() + QString("/plain_zone_checker_close_%1.png").arg(driverName((TViewportDriver)d)));
		setOptions(f, [](SViewportOptions &o) { o.Textures = TexturesOff; });
		f.frame().save(reviewDir() + QString("/plain_zone_textures_off_close_%1.png").arg(driverName((TViewportDriver)d)));
		setOptions(f, [](SViewportOptions &o) { o.Textures = TexturesShown; });
		f.frame().save(reviewDir() + QString("/plain_zone_textured_close_%1.png").arg(driverName((TViewportDriver)d)));
		lookDown(core, box);

		setOptions(f, [](SViewportOptions &o) { o.Textures = TexturesShown; });
		const QImage again = f.frame();
		EXPECT_TRUE(core.tileStandIns().empty());
		int differing = 0;
		for (int y = 0; y < again.height(); ++y)
			for (int x = 0; x < again.width(); ++x)
				differing += nearColour(again.pixelColor(x, y), textured.pixelColor(x, y), 8) ? 0 : 1;
		EXPECT_LE(differing, ground / 100) << "the tile textures again";
	}
}

/// The left button on the ground of a scene of zones: a drag pans the view (the ground is empty space for the pan, as it
/// covers the view), a click selects the zone under the press on its release.
TEST(CUTMtledZoneDisplay, theLeftButtonPansFromTheGroundAndAClickSelectsItsZone)
{
	CEditorFixture f;
	ZONE_DISPLAY_SETUP(f, PlainZone);
	CViewportCore &core = f.window()->viewport()->core();
	std::vector<quint32> zones, meshes;
	viewNodes(f, zones, meshes);
	ASSERT_FALSE(zones.empty());
	NLMISC::CAABBox box;
	ASSERT_TRUE(f.controller()->scene()->boundsOfNodes(QVector<quint32>() << zones.front(), box));
	lookDown(core, box);
	f.frame();
	CViewportWidget *view = f.window()->viewport();
	const QPoint middle(qRound(view->width() / 2.0), qRound(view->height() / 2.0));
	const quint32 patch = f.active()->scene()->nodeOfViewNode(zones.front());
	ASSERT_NE(patch, 0u);
	EXPECT_TRUE(f.active()->scene()->selectedNodes().empty());
	// a drag from the ground pans and selects nothing
	const NLMISC::CMatrix before = core.navigation().getViewMatrix();
	sendMouse(view, QEvent::MouseButtonPress, middle, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
	sendMouse(view, QEvent::MouseMove, middle + QPoint(40, 0), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
	sendMouse(view, QEvent::MouseMove, middle + QPoint(80, 20), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
	sendMouse(view, QEvent::MouseButtonRelease, middle + QPoint(80, 20), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
	f.settle(50);
	EXPECT_GT((core.navigation().getViewMatrix().getPos() - before.getPos()).norm(), 1.f) << "the view pans";
	EXPECT_TRUE(f.active()->scene()->selectedNodes().empty()) << "a pan selects nothing";
	// a click on the ground selects the zone, on the release
	sendMouse(view, QEvent::MouseButtonPress, middle, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
	EXPECT_TRUE(f.active()->scene()->selectedNodes().empty()) << "not on the press: it may be a pan";
	sendMouse(view, QEvent::MouseButtonRelease, middle, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
	f.settle(50);
	EXPECT_EQ(f.active()->scene()->selectedNodes(), std::vector<quint32>(1, patch));
	// Ctrl on the ground takes the zone away at once, as on a node
	sendMouse(view, QEvent::MouseButtonPress, middle, Qt::LeftButton, Qt::LeftButton, Qt::ControlModifier);
	sendMouse(view, QEvent::MouseButtonRelease, middle, Qt::LeftButton, Qt::NoButton, Qt::ControlModifier);
	f.settle(50);
	EXPECT_TRUE(f.active()->scene()->selectedNodes().empty());
}

/// The pictures to look at: Yrkanis and a plain zone, a zone selected, in the outline of its patches' silhouette and, for
/// the comparison, the zone's border as the Zone Painter draws it (lines over everything, painted over the frame here).
TEST(CUTMtledZoneDisplay, reviewPicturesOfTheOutline)
{
	const char *files[] = { Yrkanis, PlainZone };
	for (const char *file : files)
	{
		CEditorFixture f;
		ZONE_DISPLAY_SETUP(f, file);
		const QString name = QFileInfo(QString::fromUtf8(file)).completeBaseName();
		CViewportCore &core = f.window()->viewport()->core();
		std::vector<quint32> zones, meshes;
		viewNodes(f, zones, meshes);
		ASSERT_FALSE(zones.empty());
		const quint32 zone = zones[zones.size() / 2];
		core.frameAll();
		f.settle(200);
		const QImage plain = f.frame();
		f.controller()->selectNodes(std::vector<quint32>(1, f.active()->scene()->nodeOfViewNode(zone)));
		f.settle(200);
		f.frame().save(reviewDir() + "/" + name + "_zone_outline_silhouette.png");
		// the border of the zone: the edges of its patches no other patch of the zone shares
		const std::vector<SPreviewZone> previews = f.active()->previewZones();
		const SPreviewZone *preview = nullptr;
		for (const SPreviewZone &z : previews)
			if (z.Id == zone)
				preview = &z;
		ASSERT_TRUE(preview);
		QImage border = plain;
		QPainter painter(&border);
		const NLMISC::CRGBA c = CViewportCore::outlineColour();
		painter.setPen(QPen(QColor(c.R, c.G, c.B), 2.0));
		for (const NL3D::CPatchInfo &patch : preview->Patches)
		{
			for (int e = 0; e < 4; ++e)
			{
				const NL3D::CPatchInfo::CBindInfo &bind = patch.BindEdges[e];
				if (bind.NPatchs != 0 && bind.ZoneId == preview->ZoneId)
					continue;
				QPoint last;
				for (int i = 0; i <= 16; ++i)
				{
					const float a = (float)i / 16.f;
					const float st[4][2] = { { 0.f, a }, { a, 1.f }, { 1.f, 1.f - a }, { 1.f - a, 0.f } };
					const QPoint at = pixelOf(core, border, patch.Patch.eval(st[e][0], st[e][1]));
					if (i > 0)
						painter.drawLine(last, at);
					last = at;
				}
			}
		}
		painter.end();
		border.save(reviewDir() + "/" + name + "_zone_outline_border.png");
	}
}

/// The pictures to look at in every display mode: Yrkanis from three quarters, a plain zone, the zones without a tile
/// bank (their check pattern), a zone selected; and Yrkanis close up on the ground among its buildings.
TEST(CUTMtledZoneDisplay, reviewPicturesOfTheModes)
{
	const char *files[] = { Yrkanis, PlainZone, NoBank };
	for (const char *file : files)
	{
		CEditorFixture f;
		ZONE_DISPLAY_SETUP(f, file);
		const QString name = QFileInfo(QString::fromUtf8(file)).completeBaseName();
		CViewportCore &core = f.window()->viewport()->core();
		std::vector<quint32> zones, meshes;
		viewNodes(f, zones, meshes);
		ASSERT_FALSE(zones.empty());
		f.controller()->selectNodes(std::vector<quint32>(1, f.active()->scene()->nodeOfViewNode(zones[zones.size() / 2])));
		core.frameAll();
		f.settle(200);
		for (int closeUp = 0; closeUp < (file == Yrkanis ? 2 : 1); ++closeUp)
		{
			if (closeUp)
			{
				// at the height of a person on the ground near the middle of the scene, looking along +Y
				NLMISC::CAABBox box;
				ASSERT_TRUE(core.sceneBounds(box));
				NLMISC::CMatrix camera;
				camera.identity();
				camera.setRot(NLMISC::CVector::I, NLMISC::CVector::J, NLMISC::CVector::K, true);
				const NLMISC::CVector eye(box.getCenter().x, box.getCenter().y - box.getHalfSize().y * 0.3f, box.getCenter().z + 12.f);
				camera.setPos(eye);
				core.navigation().setMatrix(camera);
				core.navigation().setTarget(eye + NLMISC::CVector(0.f, 20.f, -6.f));
			}
			for (int t = 0; t < TextureModeCount; ++t)
			{
				for (int m = 0; m < SurfaceModeCount; ++m)
				{
					setOptions(f, [m, t](SViewportOptions &o) {
						o.Surface = (TSurfaceMode)m;
						o.Textures = (TTextureMode)t;
					});
					f.frame().save(QString("%1/%2%3_%4_%5.png")
					        .arg(reviewDir(), name, closeUp ? QString("_close") : QString(), QString::fromLatin1(surfaceModeName((TSurfaceMode)m)),
					            QString::fromLatin1(textureModeName((TTextureMode)t))));
				}
			}
		}
		setOptions(f, [](SViewportOptions &o) {
			o.Surface = SurfaceShaded;
			o.Textures = TexturesShown;
		});
		EXPECT_FALSE(f.active()->isDirty());
	}
}
