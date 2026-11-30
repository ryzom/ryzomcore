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
#include "ui/main_window.h"
#include "viewport/viewport_core.h"
#include "viewport/viewport_widget.h"

#include <nel/misc/aabbox.h>

#include <QDir>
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
