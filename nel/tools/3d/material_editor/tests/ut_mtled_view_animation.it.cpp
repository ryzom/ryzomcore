/**
 * \file ut_mtled_view_animation.it.cpp
 * \brief The time of the view with files of the graphics checkout: a flare fades in in a still view
 * with each driver, nothing moves by itself while nothing plays, and the Water check of View > While
 * Playing starts and stops the water while the animation plays.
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
#include <QFileInfo>
#include <QImage>
#include <QMenu>
#include <QTimer>
#include <QToolButton>

#include "integration_support.h"
#include "review_support.h"
#include "test_events.h"
#include "ui/main_window.h"
#include "ui/session_controller.h"
#include "viewport/preview_material.h"
#include "viewport/scene_binding.h"
#include "viewport/viewport_core.h"
#include "viewport/viewport_widget.h"
#include "widgets/split_tool_button.h"

#include <nel/misc/aabbox.h>

#include <nel/3d/flare_shape.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/u_instance.h>
#include <nel/3d/u_scene.h>
#include <nel/3d/water_shape.h>

#include <algorithm>
#include <typeinfo>
#include <vector>

#include <gtest/gtest.h>

namespace {

/// A flare with the item it stands for (the flares of the graphics checkout are in the effects)
const char *s_Flare = "sfx/meshtoparticle/flare_preoder_item.max";

#define START_OR_FAIL(f)                                                       \
	{                                                                          \
		QString startError;                                                    \
		ASSERT_TRUE((f).start(startError)) << startError.toStdString();        \
		if (!(f).viewReady())                                                  \
			GTEST_SKIP() << (f).window()->viewport()->problem().toStdString(); \
	}

#define CORPUS_OR_SKIP()            \
	if (corpusGraphics().isEmpty()) \
	GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed"

#define COPY_OR_FAIL(f, file)                                                                \
	{                                                                                        \
		QString copyError;                                                                   \
		ASSERT_TRUE((f).Project.copyCorpusFile(file, copyError)) << copyError.toStdString(); \
	}

#define OPEN_OR_FAIL(f, file)                                              \
	{                                                                      \
		QString openError;                                                 \
		ASSERT_TRUE((f).open(file, openError)) << openError.toStdString(); \
	}

/// The instances of the view whose shape is of a class
template <class TShape>
std::vector<uint32> instancesOf(CViewportCore &core)
{
	std::vector<uint32> ids;
	for (uint32 id : core.instanceIds())
	{
		if (dynamic_cast<TShape *>(core.shape(id)))
			ids.push_back(id);
	}
	return ids;
}

void showInstances(CViewportCore &core, const std::vector<uint32> &ids, bool shown)
{
	for (uint32 id : ids)
		core.setInstanceVisible(id, shown);
}

const char *driverTag(TViewportDriver driver)
{
	return viewportDriverName(driver);
}

/// The light a picture has more than another, summed over its pixels and channels (a flare adds its light)
qint64 addedLight(const QImage &before, const QImage &after)
{
	if (before.size() != after.size())
		return -1;
	const QImage a = before.convertToFormat(QImage::Format_RGB32), b = after.convertToFormat(QImage::Format_RGB32);
	qint64 sum = 0;
	for (int y = 0; y < a.height(); ++y)
	{
		const QRgb *rowA = reinterpret_cast<const QRgb *>(a.constScanLine(y));
		const QRgb *rowB = reinterpret_cast<const QRgb *>(b.constScanLine(y));
		for (int x = 0; x < a.width(); ++x)
		{
			sum += std::max(0, qRed(rowB[x]) - qRed(rowA[x])) + std::max(0, qGreen(rowB[x]) - qGreen(rowA[x])) + std::max(0, qBlue(rowB[x]) - qBlue(rowA[x]));
		}
	}
	return sum;
}

/// Of the box of the pixels a picture has lighter than another, the part whose added light is a quarter of the most
/// added or more
double litFill(const QImage &before, const QImage &after)
{
	if (before.size() != after.size())
		return 1.0;
	const QImage a = before.convertToFormat(QImage::Format_RGB32), b = after.convertToFormat(QImage::Format_RGB32);
	std::vector<int> added((size_t)a.width() * a.height(), 0);
	int most = 0, left = a.width(), right = -1, top = a.height(), bottom = -1;
	for (int y = 0; y < a.height(); ++y)
	{
		const QRgb *rowA = reinterpret_cast<const QRgb *>(a.constScanLine(y));
		const QRgb *rowB = reinterpret_cast<const QRgb *>(b.constScanLine(y));
		for (int x = 0; x < a.width(); ++x)
		{
			const int light = std::max(0, qRed(rowB[x]) - qRed(rowA[x])) + std::max(0, qGreen(rowB[x]) - qGreen(rowA[x])) + std::max(0, qBlue(rowB[x]) - qBlue(rowA[x]));
			added[(size_t)y * a.width() + x] = light;
			most = std::max(most, light);
			if (light > 0)
			{
				left = std::min(left, x);
				right = std::max(right, x);
				top = std::min(top, y);
				bottom = std::max(bottom, y);
			}
		}
	}
	if (right < left)
		return 1.0;
	int bright = 0;
	for (int y = top; y <= bottom; ++y)
	{
		for (int x = left; x <= right; ++x)
			bright += added[(size_t)y * a.width() + x] * 4 >= most ? 1 : 0;
	}
	return (double)bright / ((double)(right - left + 1) * (bottom - top + 1));
}

/// A flare of the graphics checkout fades in while nothing plays, and then holds still: the flares move with the real
/// time in a still view, whatever the animations of the model do
void aFlareFadesInInAStillView(TViewportDriver driver)
{
	CORPUS_OR_SKIP();
	CEditorFixture f(driver);
	COPY_OR_FAIL(f, s_Flare);
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, s_Flare);
	CSceneBinding *scene = f.controller()->scene();
	ASSERT_FALSE(scene->isAnimationPlaying());
	ASSERT_FALSE(f.window()->playAction()->isChecked());
	CViewportCore &core = f.window()->viewport()->core();
	EXPECT_EQ(core.animateFlags(), CViewportCore::StillKinds) << "a still view moves the flares and the fades of the shadows";
	const std::vector<uint32> flares = instancesOf<NL3D::CFlareShape>(core);
	ASSERT_FALSE(flares.empty()) << "the view shows no flare of " << s_Flare;
	float persistence = 0.f;
	for (uint32 id : flares)
		persistence = std::max(persistence, static_cast<NL3D::CFlareShape *>(core.shape(id))->getPersistence());
	// The first flare from the front, from a distance at which it covers a part of the view (a scene of a flare alone
	// is framed from close by: its box is a point)
	const NL3D::CFlareShape *shape = static_cast<NL3D::CFlareShape *>(core.shape(flares.front()));
	const NLMISC::CVector at = core.instance(flares.front()).getMatrix().getPos();
	float distance = 8.f * std::max(shape->getSize(0), 0.01f);
	if (!shape->getFlareAtInfiniteDist())
		distance = std::min(distance, 0.5f * shape->getMaxViewDist());
	NLMISC::CMatrix camera;
	camera.identity();
	camera.setRot(NLMISC::CVector::I, NLMISC::CVector::J, NLMISC::CVector::K, true);
	camera.setPos(at - distance * NLMISC::CVector::J);
	core.navigation().setMatrix(camera);
	core.navigation().setTarget(at);
	// the view draws the flare's own texture, as the path rules find it (the file the flare names, in the effects' maps),
	// not the engine's stand-in for a file it does not find
	const NL3D::ITexture *texture = shape->getTexture(0);
	const CPreviewTextureFile *file = dynamic_cast<const CPreviewTextureFile *>(texture);
	ASSERT_TRUE(file) << "the flare's texture is not the view's: " << (texture ? typeid(*texture).name() : "none");
	EXPECT_TRUE(QFileInfo::exists(QString::fromStdString(file->path()))) << file->path();
	std::cout << "  " << flares.size() << " flare(s), the longest fade " << persistence << " s; the first seen from " << distance << " m (its size "
	          << shape->getSize(0) << ", keeps its size " << shape->getFirstFlareKeepSize() << ", attenuable " << shape->getAttenuable() << ", texture "
	          << file->path() << ")" << std::endl;

	// without the flares, then with them: shown again, a flare starts out of view and fades in over its persistence
	showInstances(core, flares, false);
	f.settle(200);
	const QImage without = f.frame();
	showInstances(core, flares, true);
	f.settle(100);
	const QImage starting = f.frame();
	f.settle((int)(persistence * 1000.f) + 700);
	const QImage faded = f.frame();
	saveReview(without, QString("view_flare_%1_without.png").arg(driverTag(driver)));
	saveReview(faded, QString("view_flare_%1.png").arg(driverTag(driver)));
	const int drawn = differingPixels(without, faded);
	const qint64 light = addedLight(without, faded), early = addedLight(without, starting);
	std::cout << "  the flares change " << drawn << " pixels of the still view, with " << light << " of light; " << early
	          << " a tenth of a second after they show" << std::endl;
	EXPECT_GT(drawn, 30) << "the flare does not show in a still view";
	if (persistence > 0.5f)
		EXPECT_LT(early, light / 2) << "the flare showed at once, without its fade";
	// a glow: its light gathers toward its middle and fades out to the edges of its square; the stand-in of a texture
	// not found adds its grey to the whole square
	const double filled = litFill(without, faded);
	std::cout << "  " << (int)(filled * 100.0) << "% of the square the flare lights takes a quarter of its brightest light or more" << std::endl;
	EXPECT_LT(filled, 0.6) << "the flare lights its square evenly, as the stand-in of a texture not found does";
	// faded in, it holds still, as everything else does while nothing plays
	f.settle(300);
	EXPECT_EQ(differingPixels(faded, f.frame(), 0), 0) << "the still view moves once the flare has faded in";
	EXPECT_FALSE(scene->isAnimationPlaying());
}

} // namespace

TEST(CUTMtledViewAnimation, aFlareFadesInInAStillViewOpenGl)
{
	aFlareFadesInInAStillView(ViewportOpenGl);
}

TEST(CUTMtledViewAnimation, aFlareFadesInInAStillViewOpenGl3)
{
	aFlareFadesInInAStillView(ViewportOpenGl3);
}

TEST(CUTMtledViewAnimation, aFlareFadesInInAStillViewDirect3d)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "Direct3D is a Windows driver";
#endif
	aFlareFadesInInAStillView(ViewportDirect3d);
}

// While nothing plays nothing moves by itself: a waterfall with its water and its animated texture stands still frame
// after frame, as before the view moved its flares with the real time
TEST(CUTMtledViewAnimation, nothingMovesByItselfWhileNothingPlays)
{
	CORPUS_OR_SKIP();
	CEditorFixture f;
	COPY_OR_FAIL(f, NLMTLCORPUS::Waterfall);
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, NLMTLCORPUS::Waterfall);
	CViewportCore &core = f.window()->viewport()->core();
	ASSERT_FALSE(instancesOf<NL3D::CWaterShape>(core).empty()) << "the waterfall shows no water";
	ASSERT_TRUE(f.window()->playAction()->isEnabled()) << "the waterfall has its animation";
	EXPECT_FALSE(f.window()->playAction()->isChecked());
	EXPECT_EQ(core.animateFlags(), CViewportCore::StillKinds);
	f.settle(300);
	const QImage first = f.frame();
	f.settle(800);
	const QImage later = f.frame();
	EXPECT_EQ(differingPixels(first, later, 0), 0) << "the view moves while nothing plays";
	saveReview(later, "view_still_waterfall.png");
}

// The Water check of View > While Playing: the water moves while the animation plays when it is on, stands still when it
// is off, and never moves while nothing plays; the settings keep the check
TEST(CUTMtledViewAnimation, theWaterCheckStartsAndStopsTheWater)
{
	CORPUS_OR_SKIP();
	CEditorFixture f;
	COPY_OR_FAIL(f, NLMTLCORPUS::Waterfall);
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, NLMTLCORPUS::Waterfall);
	CMainWindow *window = f.window();
	CViewportCore &core = window->viewport()->core();
	QAction *play = window->playAction();
	QAction *water = window->whilePlayingAction("water");
	ASSERT_TRUE(water);
	ASSERT_TRUE(play->isEnabled()) << play->toolTip().toStdString();
	EXPECT_TRUE(water->isChecked()) << "the water moves while playing by default";
	EXPECT_EQ(window->playButton()->menu(), window->whilePlayingMenu()) << "the check is under the Play button";
	EXPECT_TRUE(window->whilePlayingMenu()->actions().contains(water));
	// the water alone in the picture: the animation of the waterfall plays on the time of the timeline
	const std::vector<uint32> waters = instancesOf<NL3D::CWaterShape>(core);
	ASSERT_FALSE(waters.empty());
	for (uint32 id : core.instanceIds())
	{
		if (std::find(waters.begin(), waters.end(), id) == waters.end())
			core.setInstanceVisible(id, false);
	}
	NLMISC::CAABBox box;
	ASSERT_TRUE(core.instanceBounds(waters, box));
	core.frameBox(box);
	const auto moves = [&f](int msecs) {
		f.settle(50);
		const QImage before = f.frame();
		f.settle(msecs);
		return differingPixels(before, f.frame(), 0);
	};

	play->setChecked(true);
	ASSERT_TRUE(f.controller()->scene()->isAnimationPlaying());
	EXPECT_NE(core.animateFlags() & NL3D::UScene::AnimateWater, 0u);
	EXPECT_EQ(core.animateFlags() & NL3D::UScene::AnimateAutoAnimations, 0u) << "the animation of the waterfall is its node's, on the timeline";
	const int playing = moves(500);
	EXPECT_GT(playing, 200) << "the water does not move while the animation plays";

	water->setChecked(false);
	EXPECT_EQ(core.animateFlags() & NL3D::UScene::AnimateWater, 0u);
	EXPECT_FALSE(f.settings().whilePlaying("water"));
	EXPECT_EQ(moves(500), 0) << "the water moves with its check off";
	saveReview(f.frame(), "view_water_still_while_playing.png");

	water->setChecked(true);
	EXPECT_TRUE(f.settings().whilePlaying("water"));
	EXPECT_GT(moves(500), 200) << "the water does not move again with its check on";

	play->setChecked(false);
	EXPECT_EQ(core.animateFlags(), CViewportCore::StillKinds);
	EXPECT_EQ(moves(500), 0) << "the water moves while nothing plays";
	std::cout << "  " << playing << " pixels of the water changed in half a second of play" << std::endl;
}

// Play is there whenever something in the view would move while playing: water without an animation plays while its
// check is on; with the check off, and for a model in which nothing moves, the tooltip says why Play is not there
TEST(CUTMtledViewAnimation, playIsThereWhenSomethingWouldMove)
{
	CORPUS_OR_SKIP();
	CEditorFixture f;
	COPY_OR_FAIL(f, NLMTLCORPUS::Water);
	COPY_OR_FAIL(f, NLMTLCORPUS::Building);
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, NLMTLCORPUS::Water);
	CMainWindow *window = f.window();
	CSceneBinding *scene = f.controller()->scene();
	QAction *play = window->playAction();
	QAction *water = window->whilePlayingAction("water");
	ASSERT_TRUE(water);
	ASSERT_FALSE(scene->hasAnimation()) << NLMTLCORPUS::Water << " has an animation: the test needs water without one";
	EXPECT_NE(scene->shownPlayedKinds() & NL3D::UScene::AnimateWater, 0u);
	EXPECT_TRUE(play->isEnabled()) << play->toolTip().toStdString();
	EXPECT_TRUE(play->toolTip().contains("Water")) << play->toolTip().toStdString();
	play->setChecked(true);
	EXPECT_TRUE(scene->isAnimationPlaying());
	EXPECT_NE(window->viewport()->core().animateFlags() & NL3D::UScene::AnimateWater, 0u);

	// the check off: nothing to play, and Play stops
	water->setChecked(false);
	EXPECT_FALSE(play->isEnabled());
	EXPECT_FALSE(play->isChecked());
	EXPECT_FALSE(scene->isAnimationPlaying());
	EXPECT_TRUE(play->toolTip().contains("While Playing") && play->toolTip().contains("Water")) << play->toolTip().toStdString();
	water->setChecked(true);
	EXPECT_TRUE(play->isEnabled());

	// nothing moves in a building
	OPEN_OR_FAIL(f, NLMTLCORPUS::Building);
	ASSERT_FALSE(scene->hasAnimation());
	EXPECT_EQ(scene->shownPlayedKinds(), 0u);
	EXPECT_FALSE(play->isEnabled());
	EXPECT_TRUE(play->toolTip().contains("nothing in it moves by itself")) << play->toolTip().toStdString();
}

// Water that moves by itself and no animation: Play is pressed, then the Water check is taken off in the menu under the
// arrow of the Play button. Play goes grey, as nothing checked can play, and the arrow still opens the menu: the check is
// put back where it was taken off. (The whole button went grey with Play, and the menu could not be opened any more.)
TEST(CUTMtledViewAnimation, theMenuOfPlayStaysReachableWhenNoCheckedKindCanPlay)
{
	CORPUS_OR_SKIP();
	CEditorFixture f;
	COPY_OR_FAIL(f, NLMTLCORPUS::Water);
	COPY_OR_FAIL(f, NLMTLCORPUS::Building);
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, NLMTLCORPUS::Water);
	CMainWindow *window = f.window();
	CSceneBinding *scene = f.controller()->scene();
	QAction *play = window->playAction();
	QAction *water = window->whilePlayingAction("water");
	NLMTLUI::CSplitToolButton *button = window->playButton();
	QMenu *menu = window->whilePlayingMenu();
	ASSERT_TRUE(water);
	ASSERT_EQ(button->menu(), menu);
	ASSERT_FALSE(scene->hasAnimation()) << NLMTLCORPUS::Water << " has an animation: the test needs water without one";
	ASSERT_NE(scene->shownPlayedKinds() & NL3D::UScene::AnimateWater, 0u);
	ASSERT_TRUE(water->isChecked());
	processEvents();
	const QRect arrow = button->menuArrowRect();
	ASSERT_TRUE(arrow.isValid());
	const QPoint onFace(arrow.left() / 2, button->height() / 2);
	// a press on the arrow of the button; then, in the menu it opened, on its Water check (none: the menu is closed).
	// Says whether the menu came up (the press returns when the menu is closed)
	const auto pressArrow = [&](bool clickWater) {
		bool opened = false;
		QTimer::singleShot(0, menu, [&]() {
			opened = menu->isVisible();
			if (opened && clickWater)
				clickAt(menu, menu->actionGeometry(water).center());
			menu->close();
		});
		clickAt(button, arrow.center());
		processEvents();
		return opened;
	};

	// the green Play button
	ASSERT_TRUE(play->isEnabled()) << play->toolTip().toStdString();
	ASSERT_TRUE(button->isEnabled());
	clickAt(button, onFace);
	ASSERT_TRUE(play->isChecked());
	EXPECT_TRUE(scene->isAnimationPlaying());

	// the menu under its arrow: Water taken off
	EXPECT_TRUE(pressArrow(true));
	EXPECT_FALSE(water->isChecked());
	EXPECT_FALSE(play->isEnabled()) << "nothing checked can play";
	EXPECT_FALSE(play->isChecked());
	EXPECT_FALSE(scene->isAnimationPlaying());

	// Play is grey, the menu is still there
	EXPECT_TRUE(button->isEnabled()) << "the Play button is disabled as a whole: the menu under its arrow cannot be opened";
	EXPECT_TRUE(button->faceDisabled());
	saveReview(button->grab().toImage(), "play_button_grey_with_its_menu.png");
	clickAt(button, onFace);
	EXPECT_FALSE(play->isChecked()) << "a click on the grey face played";
	EXPECT_TRUE(pressArrow(false)) << "the arrow of the Play button does not open its menu";

	// Water put back there: Play is there again
	EXPECT_TRUE(pressArrow(true));
	EXPECT_TRUE(water->isChecked());
	EXPECT_TRUE(play->isEnabled());
	EXPECT_TRUE(button->isEnabled());
	EXPECT_FALSE(button->faceDisabled());
	saveReview(button->grab().toImage(), "play_button.png");
	clickAt(button, onFace);
	EXPECT_TRUE(play->isChecked());

	// a model in which nothing can move: nothing for the menu to bring back, the whole button is grey
	OPEN_OR_FAIL(f, NLMTLCORPUS::Building);
	ASSERT_EQ(scene->shownPlayedKinds(), 0u);
	EXPECT_FALSE(play->isEnabled());
	EXPECT_FALSE(button->isEnabled());
}
