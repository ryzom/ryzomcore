/**
 * \file ut_mtled_review_app.it.cpp
 * \brief Pictures of the editor on files of the graphics checkout, for a person to look at: the
 * whole window with the view's frame in its place at 1280x800 and 1920x1080 (a textured building, a
 * character part, a waterfall), the Material panel with each rollout open, the Multi/Sub-Object
 * panel of a building, and the Select Texture dialog and the Colour Selector opened from a real slot
 * and swatch. They go to review_app in the build tree. Skipped without NEL_GRAPHICS_DIR.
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
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QPushButton>
#include <QPainter>
#include <QTimer>

#include "integration_support.h"
#include "test_events.h"
#include "ui/lighting_controller.h"
#include "ui/lighting_panel.h"
#include "ui/main_window.h"
#include "ui/material_panel.h"
#include "ui/materials_panel.h"
#include "ui/multi_sub_panel.h"
#include "ui/session_controller.h"
#include "viewport/scene_binding.h"
#include "viewport/viewport_widget.h"
#include "widgets/color_selector_dialog.h"
#include "widgets/color_swatch.h"
#include "widgets/map_button.h"
#include "widgets/rollout.h"
#include "widgets/texture_select_dialog.h"

#include "doc/document.h"
#include "doc/material_node.h"

#include <nel/3d/shape.h>

#include <gtest/gtest.h>

using namespace NLMTL;

namespace {

QString reviewAppDir()
{
	const QString dir = QString::fromUtf8(MTLED_REVIEW_APP_OUTPUT);
	QDir().mkpath(dir);
	return dir;
}

void save(const QImage &image, const QString &name)
{
	EXPECT_FALSE(image.isNull()) << name.toStdString();
	EXPECT_TRUE(image.save(reviewAppDir() + "/" + name, "PNG")) << name.toStdString();
}

/// The whole window at a size, the view's frame in its place.
void grabWindowAt(CEditorFixture &f, int width, int height, const QString &name)
{
	f.window()->resize(width, height);
	f.settle(200);
	QString viewError;
	const QImage image = f.window()->grabWindow(&viewError);
	EXPECT_TRUE(viewError.isEmpty()) << viewError.toStdString();
	EXPECT_EQ(image.size(), QSize(qRound(width * f.window()->devicePixelRatioF()), qRound(height * f.window()->devicePixelRatioF())));
	save(image, name);
}

/// The first NeL Material of the shown model (a sub-material included), 0 when none.
TMaterialId firstNelMaterial(CEditorFixture &f, bool withTexture)
{
	NLMTLDOC::CDocument *doc = f.document();
	for (NLMTLDOC::TNodeId id : doc->nodeIds())
	{
		const NLMTLDOC::CMaterialNode *node = doc->node(id);
		if (node->kind() != NLMTLDOC::NodeNel || !doc->canEdit(id))
			continue;
		if (withTexture && node->params().Slots[0].Kind != TexMapBitmap && node->params().Slots[0].Kind != TexMapMultiBitmap)
			continue;
		return id;
	}
	return 0;
}

/// A modal dialog the next exec() shows: grabbed once it settles, then closed.
void grabNextModal(const QString &name, int settleMs)
{
	QTimer *timer = new QTimer();
	QElapsedTimer *clock = new QElapsedTimer();
	clock->start();
	timer->setInterval(50);
	QObject::connect(timer, &QTimer::timeout, [timer, clock, name, settleMs]() {
		QDialog *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
		if (!dialog || clock->elapsed() < settleMs)
		{
			if (clock->elapsed() > 30000)
			{
				timer->stop();
				timer->deleteLater();
				delete clock;
			}
			return;
		}
		save(dialog->grab().toImage(), name);
		timer->stop();
		timer->deleteLater();
		delete clock;
		dialog->reject();
	});
	timer->start();
}

QString reviewLightingDir()
{
	const QString dir = QString::fromUtf8(MTLED_REVIEW_LIGHTING_OUTPUT);
	QDir().mkpath(dir);
	return dir;
}

void saveLighting(const QImage &image, const QString &name)
{
	EXPECT_FALSE(image.isNull()) << name.toStdString();
	EXPECT_TRUE(image.save(reviewLightingDir() + "/" + name, "PNG")) << name.toStdString();
}

/// The lighting setups of the review: the presets and the three-point rig of the Scene set, with the
/// lights of the file off (they are on whenever a model opens), then the presets' default with them.
void reviewLighting(CEditorFixture &f, const QString &model)
{
	CLightingController *lighting = f.window()->lighting();
	struct SSetup
	{
		const char *Name;
		int Preset;
		bool FileLights;
	};
	const SSetup setups[] = { { "neutral", PresetNeutralStudio, false }, { "day", PresetDay, false }, { "dusk", PresetDusk, false }, { "night", PresetNight, false },
		{ "flat", PresetFlat, false }, { "three_point", -1, false }, { "neutral_with_file_lights", PresetNeutralStudio, true } };
	f.window()->resize(1280, 800);
	for (const SSetup &setup : setups)
	{
		lighting->reset();
		if (setup.Preset >= 0)
			lighting->applyPreset((TLightingPreset)setup.Preset);
		SLighting next = lighting->lighting();
		if (setup.Preset < 0)
		{
			next.setSetEnabled(LightSetView, false);
			next.setSetEnabled(LightSetScene, true);
		}
		next.setSetEnabled(LightSetFile, setup.FileLights);
		lighting->setLighting(next);
		f.settle(150);
		QString viewError;
		const QImage image = f.window()->grabWindow(&viewError);
		EXPECT_TRUE(viewError.isEmpty()) << viewError.toStdString();
		saveLighting(image, QString("%1_%2.png").arg(model, QString::fromLatin1(setup.Name)));
	}
	// the panel as it drops down, after a frame of the lights it lists
	lighting->reset();
	f.settle(100);
	f.frame();
	f.window()->showLightingPanel();
	CLightingPopup *popup = f.window()->lightingPopup();
	popup->panel()->refresh();
	f.settle(100);
	const QImage panel = popup->grab().toImage();
	saveLighting(panel, QString("%1_panel.png").arg(model));
	// the window with the panel where it drops down (a popup is a window of its own, which a grab of
	// the main window leaves out)
	QImage window = f.window()->grabWindow();
	{
		QPainter painter(&window);
		painter.drawImage(popup->mapToGlobal(QPoint(0, 0)) - f.window()->mapToGlobal(QPoint(0, 0)), panel);
	}
	saveLighting(window, QString("%1_window_with_panel.png").arg(model));
	popup->hide();
}

#define REVIEW_SETUP(f, file)                                                                  \
	if (corpusGraphics().isEmpty())                                                            \
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";        \
	{                                                                                          \
		QString setupError;                                                                    \
		ASSERT_TRUE((f).Project.copyCorpusFile(file, setupError)) << setupError.toStdString(); \
		ASSERT_TRUE((f).start(setupError)) << setupError.toStdString();                        \
		if (!(f).viewReady())                                                                  \
			GTEST_SKIP() << (f).window()->viewport()->problem().toStdString();                 \
		ASSERT_TRUE((f).open(file, setupError)) << setupError.toStdString();                   \
	}

} // namespace

TEST(CUTMtledReviewApp, building)
{
	CEditorFixture f;
	REVIEW_SETUP(f, NLMTLCORPUS::Building);
	// the textured sub-material in the Material panel, its Multi/Sub-Object below the view
	const TMaterialId material = firstNelMaterial(f, true);
	ASSERT_NE(material, 0u);
	ASSERT_TRUE(f.controller()->selectMaterial(material));
	f.settle(300);
	grabWindowAt(f, 1280, 800, "window_building_1280x800.png");
	grabWindowAt(f, 1920, 1080, "window_building_1920x1080.png");

	// the Material panel with one rollout open at a time
	NLMTLUI::CRolloutStack *stack = f.window()->materialPanel()->rolloutStack();
	f.window()->resize(1280, 1000);
	for (int i = 0; i < stack->count(); ++i)
	{
		if (stack->rolloutAt(i)->isHidden())
			continue;
		for (int j = 0; j < stack->count(); ++j)
			stack->rolloutAt(j)->setOpen(i == j);
		f.settle(80);
		QString title = stack->rolloutAt(i)->title();
		title.replace(' ', '_');
		save(f.window()->findChild<QWidget *>("materialPanel")->grab().toImage(), QString("material_panel_%1.png").arg(title));
	}
	for (int j = 0; j < stack->count(); ++j)
		stack->rolloutAt(j)->setOpen(j == 0);

	// the Multi/Sub-Object panel
	f.window()->resize(1280, 800);
	f.settle(100);
	save(f.window()->findChild<QWidget *>("multiSubPanel")->grab().toImage(), "multi_sub_panel_building.png");

	// the Select Texture dialog from the slot's map button (the real one: the window's chooser)
	f.controller()->setTextureChooser(nullptr);
	for (int j = 0; j < stack->count(); ++j)
		stack->rolloutAt(j)->setOpen(stack->rolloutAt(j)->title() == "NeL Textures");
	f.settle(50);
	NLMTLUI::CMapButton *map = f.rollouts()->mapButton(0);
	ASSERT_TRUE(map && map->isEnabled());
	grabNextModal("select_texture_from_slot.png", 1500);
	clickAt(map, QPoint(map->width() - 12, map->height() / 2));
	f.settle(50);
	EXPECT_FALSE(f.active()->isDirty()) << "the dialog was cancelled";

	// the Colour Selector from the Diffuse swatch
	for (int j = 0; j < stack->count(); ++j)
		stack->rolloutAt(j)->setOpen(j == 0);
	f.settle(50);
	NLMTLUI::CColorSwatch *diffuse = static_cast<NLMTLUI::CColorSwatch *>(f.rollouts()->control(CParamKey(P_cDiffuse)));
	ASSERT_TRUE(diffuse && diffuse->isEnabled());
	clickAt(diffuse);
	f.settle(100);
	NLMTLUI::CColorSelectorDialog *selector = NLMTLUI::CColorSelectorDialog::shared(f.window());
	ASSERT_TRUE(selector->isVisible());
	save(selector->grab().toImage(), "colour_selector_from_swatch.png");
	clickAt(selector->closeButton());
	f.settle(50);
	EXPECT_FALSE(f.active()->isDirty()) << "an unchanged colour is no step";
}

TEST(CUTMtledReviewApp, lightingBuilding)
{
	CEditorFixture f;
	REVIEW_SETUP(f, NLMTLCORPUS::Building);
	reviewLighting(f, "building");
}

TEST(CUTMtledReviewApp, lightingCharacter)
{
	CEditorFixture f;
	REVIEW_SETUP(f, NLMTLCORPUS::Character);
	reviewLighting(f, "character");
}

TEST(CUTMtledReviewApp, lightingFileLights)
{
	// an outdoor building with a sun, an ambient light and lamps of its own
	CEditorFixture f;
	REVIEW_SETUP(f, "stuff/generique/decors/constructions/gen_bt_atelier.max");
	reviewLighting(f, "atelier");
	// the lights of the file alone
	CLightingController *lighting = f.window()->lighting();
	SLighting own = lighting->lighting();
	own.setSetEnabled(LightSetView, false);
	own.setSetEnabled(LightSetScene, false);
	own.Ambient = NLMISC::CRGBA::Black;
	lighting->setLighting(own);
	f.settle(150);
	saveLighting(f.window()->grabWindow(), "atelier_file_lights_only.png");
	f.window()->showLightingPanel();
	lighting->setLighting(own);
	f.frame();
	f.window()->lightingPopup()->panel()->refresh();
	f.settle(100);
	saveLighting(f.window()->lightingPopup()->grab().toImage(), "atelier_panel_file_lights_only.png");
	f.window()->lightingPopup()->hide();
}

TEST(CUTMtledReviewApp, characterPart)
{
	CEditorFixture f;
	REVIEW_SETUP(f, NLMTLCORPUS::Character);
	const TMaterialId material = firstNelMaterial(f, true);
	ASSERT_NE(material, 0u);
	ASSERT_TRUE(f.controller()->selectMaterial(material));
	f.settle(300);
	grabWindowAt(f, 1280, 800, "window_character_1280x800.png");
	grabWindowAt(f, 1920, 1080, "window_character_1920x1080.png");
}

TEST(CUTMtledReviewApp, waterfall)
{
	CEditorFixture f;
	REVIEW_SETUP(f, NLMTLCORPUS::Waterfall);
	// the material whose texture matrix is animated
	NLMTLDOC::CDocument *doc = f.document();
	TMaterialId animated = 0;
	for (NLMTLDOC::TNodeId id : doc->nodeIds())
	{
		const NLMTLDOC::CMaterialNode *node = doc->node(id);
		if (node->kind() == NLMTLDOC::NodeNel && node->params().bExportTextureMatrix && animated == 0)
			animated = id;
	}
	ASSERT_NE(animated, 0u);
	ASSERT_TRUE(f.controller()->selectMaterial(animated));
	// the waterfall, not the whole water around it
	CViewportCore &core = f.window()->viewport()->core();
	NLMISC::CAABBox box;
	bool any = false;
	for (const QPair<uint32, uint> &place : f.controller()->scene()->placesOf(animated))
	{
		NLMISC::CAABBox local;
		core.shape(place.first)->getAABBox(local);
		const NLMISC::CAABBox world = NLMISC::CAABBox::transformAABBox(core.instance(place.first).getMatrix(), local);
		box = any ? NLMISC::CAABBox::computeAABBoxUnion(box, world) : world;
		any = true;
	}
	ASSERT_TRUE(any);
	core.frameBox(box);
	f.settle(300);
	grabWindowAt(f, 1280, 800, "window_waterfall_1280x800.png");
	grabWindowAt(f, 1920, 1080, "window_waterfall_1920x1080.png");
}

TEST(CUTMtledReviewApp, multiBitmap)
{
	CEditorFixture f;
	REVIEW_SETUP(f, NLMTLCORPUS::MultiBitmap);
	NLMTLDOC::CDocument *doc = f.document();
	TMaterialId material = 0;
	uint slot = 0;
	for (NLMTLDOC::TNodeId id : doc->nodeIds())
	{
		const NLMTLDOC::CMaterialNode *node = doc->node(id);
		for (uint s = 0; s < NumTextureSlots && material == 0; ++s)
		{
			if (node->kind() == NLMTLDOC::NodeNel && node->params().Slots[s].Kind == TexMapMultiBitmap)
			{
				material = id;
				slot = s;
			}
		}
	}
	ASSERT_NE(material, 0u) << "the plant has a multi bitmap";
	ASSERT_TRUE(f.controller()->selectMaterial(material));
	f.rollouts()->setMultiBitmapSlot((int)slot);
	NLMTLUI::CRolloutStack *stack = f.window()->materialPanel()->rolloutStack();
	for (int j = 0; j < stack->count(); ++j)
		stack->rolloutAt(j)->setOpen(stack->rolloutAt(j)->title() == "NeL Textures" || stack->rolloutAt(j)->title() == CMaterialRollouts::MultiBitmapTitle);
	f.window()->resize(1280, 1000);
	f.settle(200);
	save(f.window()->findChild<QWidget *>("materialPanel")->grab().toImage(), "material_panel_multi_bitmap.png");
	grabWindowAt(f, 1280, 800, "window_multi_bitmap_1280x800.png");
}
