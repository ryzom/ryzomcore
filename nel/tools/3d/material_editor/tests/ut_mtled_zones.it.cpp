/**
 * \file ut_mtled_zones.it.cpp
 * \brief The .max scenes with patch meshes: they open, their zones show as landscape, lit and lightmapped.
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

#include "doc/document.h"
#include "ui/edit_interfaces.h"
#include "ui/session_controller.h"
#include "viewport/scene_binding.h"
#include "ui/main_window.h"
#include "viewport/viewport_core.h"
#include "viewport/viewport_widget.h"

#include <nel/misc/aabbox.h>

#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QLabel>

#include <algorithm>

#include <gtest/gtest.h>

namespace {

/// The Matis capital: one patch brick of three cells, 27 shapes (the city gate, the tree arch at the entrance,
/// among them), many of them XRef'd from the construction files.
const char *Yrkanis = "landscape/ligo/jungle/max/zonematerial-foret-18_village_a.max";
const char *Village = "landscape/ligo/jungle/max/zonematerial-foret-20_village_c.max";
const char *PlainZone = "landscape/ligo/jungle/max/zonematerial-jungle-1.max";
/// Four zones of the zone process, in a folder that names no ecosystem: no tile bank.
const char *NoBank = "landscape/water/datasreusable/ecume/testzone.max";

QString reviewZonesDir()
{
	const QString dir = QString::fromUtf8(MTLED_REVIEW_APP_OUTPUT) + "/zones";
	QDir().mkpath(dir);
	return dir;
}

/// The view node of the first zone and its patch node.
quint32 firstZone(CEditorFixture &f, quint32 &patchNode)
{
	const NLMTLDOC::CDocument *doc = f.document();
	patchNode = doc && !doc->zones().empty() ? doc->zones()[0].SceneNode : 0;
	return ZoneViewNodeBase;
}

const char *driverName(TViewportDriver driver)
{
	return driver == ViewportOpenGl ? "opengl" : driver == ViewportOpenGl3 ? "opengl3"
	                                                                       : "direct3d";
}

} // namespace

/// The window on a file of the graphics folder, read where it is (nothing is written): the project follows the file.
#define ZONES_SETUP(f, file)                                                                                \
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

TEST(CUTMtledZones, aCityShowsItsShapesFromAfar)
{
	// the buildings of a zone scene are not drawn past 300 m in the game; the view frames the whole city from
	// further away and draws them all the same
	CEditorFixture f;
	ZONES_SETUP(f, Village);
	CViewportCore &core = f.window()->viewport()->core();
	ASSERT_FALSE(core.instanceIds().empty());
	const NLMISC::CVector eye = core.navigation().getViewMatrix().getPos();
	float farthest = 0.f;
	for (uint32 id : core.instanceIds())
	{
		farthest = std::max(farthest, (core.instance(id).getMatrix().getPos() - eye).norm() - core.shape(id)->getDistMax());
	}
	EXPECT_GT(farthest, 0.f) << "the view frames the city from closer than the shapes' maximum distance: the test proves nothing";
	const QImage frame = f.frame();
	EXPECT_GT(foregroundPixels(frame, frame.pixelColor(0, 0)), frame.width() * frame.height() / 50);
}

TEST(CUTMtledZones, aSceneOfZonesOnlySaysWhyItListsNoMaterial)
{
	CEditorFixture f;
	ZONES_SETUP(f, PlainZone);
	QLabel *empty = f.window()->findChild<QLabel *>("materialsEmpty");
	ASSERT_TRUE(empty);
	EXPECT_TRUE(empty->isVisible());
	EXPECT_TRUE(empty->text().contains("No node of this scene takes a material")) << empty->text().toStdString();
	EXPECT_TRUE(empty->text().contains("held elsewhere") || empty->text().contains("holds elsewhere")) << empty->text().toStdString();
}

TEST(CUTMtledZones, theLandscapeIsDrawnPickedAndHiddenWithEachDriver)
{
	for (int d = 0; d < ViewportDriverCount; ++d)
	{
		SCOPED_TRACE(driverName((TViewportDriver)d));
		CEditorFixture f((TViewportDriver)d);
		ZONES_SETUP(f, PlainZone);
		CViewportCore &core = f.window()->viewport()->core();
		ASSERT_TRUE(core.hasLandscape());
		ASSERT_NE(core.landscape(), nullptr);
		quint32 patch = 0;
		const quint32 zone = firstZone(f, patch);
		ASSERT_NE(patch, 0u);
		CSceneBinding *scene = f.controller()->scene();
		// framed on the zone: the landscape covers the middle of the view
		NLMISC::CAABBox box;
		ASSERT_TRUE(scene->boundsOfNodes(QVector<quint32>() << zone, box));
		EXPECT_GT(box.getHalfSize().x, 40.f);
		core.frameBox(box);
		f.settle(200);
		const QImage shown = f.frame();
		const QColor background = shown.pixelColor(0, 0);
		const int covered = foregroundPixels(shown, background);
		EXPECT_GT(covered, shown.width() * shown.height() / 4);
		shown.save(reviewZonesDir() + QString("/plain_zone_%1.png").arg(driverName((TViewportDriver)d)));
		// a pick at the middle is the patch node
		quint32 picked = 0;
		uint index = 0;
		TMaterialId material = 0;
		ASSERT_TRUE(scene->pickPlace(shown.width() / 2, shown.height() / 2, picked, index, material));
		EXPECT_EQ(picked, zone);
		EXPECT_EQ(f.active()->scene()->nodeOfViewNode(picked), patch);
		EXPECT_EQ(material, 0u);
		// hidden: nothing drawn, nothing picked
		scene->setNodeVisible(zone, false);
		const QImage hidden = f.frame();
		EXPECT_LT(foregroundPixels(hidden, background), covered / 100);
		EXPECT_FALSE(scene->pickPlace(hidden.width() / 2, hidden.height() / 2, picked, index, material));
		scene->setNodeVisible(zone, true);
		EXPECT_GT(foregroundPixels(f.frame(), background), covered * 9 / 10);
	}
}

TEST(CUTMtledZones, withoutATileBankTheZonesShowInChecks)
{
	CEditorFixture f;
	ZONES_SETUP(f, NoBank);
	CViewportCore &core = f.window()->viewport()->core();
	EXPECT_FALSE(core.hasLandscape());
	const NLMTLDOC::CDocument *doc = f.document();
	ASSERT_EQ(doc->zones().size(), 4u);
	EXPECT_TRUE(doc->zoneBankProblem().contains("is not there")) << doc->zoneBankProblem().toStdString();
	bool said = false;
	for (const NLMTLDOC::SProblem &problem : doc->messages())
		said = said || problem.Text.contains("The zones are shown untextured");
	EXPECT_TRUE(said);
	CSceneBinding *scene = f.controller()->scene();
	// the zones alone (the file has a water plane and foam meshes over them)
	for (const std::pair<quint32, QString> &node : scene->shownNodes())
		scene->setNodeVisible(node.first, false);
	NLMISC::CAABBox box;
	ASSERT_TRUE(scene->boundsOfNodes(QVector<quint32>() << ZoneViewNodeBase, box));
	core.frameBox(box);
	f.settle(200);
	const QImage frame = f.frame();
	frame.save(reviewZonesDir() + "/no_bank_zone.png");
	// the checks of a texture not found: many pixels of two colours far apart
	EXPECT_GT(foregroundPixels(frame, frame.pixelColor(0, 0)), frame.width() * frame.height() / 4);
	quint32 picked = 0;
	uint index = 0;
	TMaterialId material = 0;
	ASSERT_TRUE(scene->pickPlace(frame.width() / 2, frame.height() / 2, picked, index, material));
	EXPECT_GE(picked, ZoneViewNodeBase);
}

TEST(CUTMtledZones, reviewPictures)
{
	// the Matis capital, the city gate (the tree arch at the entrance) among its buildings
	const char *files[] = { Yrkanis, Village, PlainZone, "landscape/ligo/jungle/max/zonetransition-foret-jungle-1.max" };
	for (const char *file : files)
	{
		CEditorFixture f;
		ZONES_SETUP(f, file);
		const QString name = QFileInfo(QString::fromUtf8(file)).completeBaseName();
		f.window()->resize(1400, 900);
		f.settle(300);
		f.window()->grabWindow().save(reviewZonesDir() + "/" + name + "_window.png");
		f.frame().save(reviewZonesDir() + "/" + name + "_view.png");
	}
}
