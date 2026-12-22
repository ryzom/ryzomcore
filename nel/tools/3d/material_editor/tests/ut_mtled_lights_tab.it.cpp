/**
 * \file ut_mtled_lights_tab.it.cpp
 * \brief The Lights tab, built as the Material and the Node page: its rollouts, whose controls stay where they are whatever the
 * lightmaps do, the progress in the title bar, the section of what is wrong at its foot and the mark on the tab.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.6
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

#include <gtest/gtest.h>

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QMap>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSet>
#include <QSettings>
#include <QSplitter>
#include <QTabBar>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <iostream>

#include "editor_settings.h"
#include "icons.h"
#include "integration_support.h"
#include "test_events.h"
#include "test_tree.h"
#include "theme.h"
#include "ui/info_split.h"
#include "ui/lighting_controller.h"
#include "ui/lighting_panel.h"
#include "ui/main_window.h"
#include "ui/material_panel.h"
#include "ui/node_page.h"
#include "ui/note_list.h"
#include "ui/panel_frame.h"
#include "ui/session_controller.h"
#include "viewport/lightmap_preview.h"
#include "widgets/rollout.h"
#include "widgets/spinner.h"
#include "widgets/tabbed_panel.h"

namespace {

/// An outdoor building with a sun, an ambient light and lamps, which takes lightmaps.
const char *s_Workshop = "stuff/generique/decors/constructions/gen_bt_atelier.max";

#define NEED_CORPUS()               \
	if (corpusGraphics().isEmpty()) \
	GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed"

QStringList titlesOf(const NLMTLUI::CRolloutStack *stack)
{
	QStringList titles;
	for (int i = 0; i < stack->count(); ++i)
	{
		if (!stack->rolloutAt(i)->isHidden())
			titles << stack->rolloutAt(i)->title();
	}
	return titles;
}

int leftWidth(CMainWindow &window, int width)
{
	QSplitter *upper = window.upperSplitter();
	upper->setSizes(QList<int>() << width << upper->width() - upper->handleWidth() - width);
	processEvents();
	return window.leftTabs()->width();
}

double contrast(const QColor &a, const QColor &b)
{
	const auto luminance = [](const QColor &c) {
		const auto linear = [](double v) { return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
		return 0.2126 * linear(c.redF()) + 0.7152 * linear(c.greenF()) + 0.0722 * linear(c.blueF());
	};
	const double x = luminance(a), y = luminance(b);
	return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
}

} // namespace

// The tab is made of what the two pages are made of: a stack of rollouts from the top of the page, with the same margins, the same
// title bars, and at the foot the section "Notes", which is not there while there is nothing to say. Which rollouts are open is
// kept for the next start, as theirs is, beside theirs
TEST(CUTMtledLightsTab, itIsBuiltAsTheMaterialAndTheNodePage)
{
	CScratchDir scratch;
	QSettings store(scratch.filePath("window.ini"), QSettings::IniFormat);
	{
		CEditorSettings settings(&store);
		CMainWindow window(&settings, ViewportOpenGl);
		window.resize(1280, 800);
		window.show();
		window.showLightingPanel();
		processEvents();
		CLightingPanel *panel = window.lightingPanel();
		EXPECT_EQ(titlesOf(panel->rolloutStack()), QStringList() << "Lighting" << "Lightmaps" << "View Lights" << "Scene Lights" << "File Lights");
		for (int i = 0; i < CLightingPanel::RolloutCount; ++i)
			EXPECT_TRUE(panel->rollout((CLightingPanel::TRollout)i)->isOpen()) << i;
		const CMaterialPanel *material = window.materialPanel();
		EXPECT_EQ(panel->layout()->contentsMargins(), material->layout()->contentsMargins());
		EXPECT_EQ(panel->layout()->spacing(), material->layout()->spacing());
		EXPECT_EQ(panel->rolloutStack()->mapTo(panel, QPoint(0, 0)), QPoint(4, 4)) << "from the top of the page: the tab has no name line";
		EXPECT_EQ(panel->infoSplit()->info()->title(), material->infoSplit()->info()->title());
		EXPECT_EQ(panel->infoSplit()->handleWidth(), material->infoSplit()->handleWidth());
		EXPECT_FALSE(panel->infoSplit()->isInfoShown());
		EXPECT_EQ(panel->infoSplit()->height(), panel->rolloutStack()->height()) << "the rollouts have the whole page";
		// a rollout is as wide as the stack beside its margins, its content as wide as the rollout
		const NLMTLUI::CRollout *lights = panel->rollout(CLightingPanel::RolloutViewLights);
		EXPECT_EQ(lights->content()->width(), panel->rolloutStack()->contentWidth());
		EXPECT_EQ(lights->content()->width(), lights->width() - 2);
		// the fields are those of a page: as high as its spinners, with the caption at their left
		const int field = panel->perModelSpinner()->height();
		EXPECT_EQ(field, qMax(16, panel->fontMetrics().height() + 1));
		EXPECT_EQ(panel->azimuthSpinner("view.key")->height(), field);

		// closed by a click on the title bar
		clickAt(panel->rollout(CLightingPanel::RolloutSceneLights)->titleButton());
		processEvents();
		EXPECT_FALSE(panel->rollout(CLightingPanel::RolloutSceneLights)->isOpen());
		EXPECT_FALSE(panel->lightCheck("scene.sun")->isVisible());
		window.close();
	}
	{
		CEditorSettings settings(&store);
		CMainWindow window(&settings, ViewportOpenGl);
		const CLightingPanel *panel = window.lightingPanel();
		EXPECT_FALSE(panel->rollout(CLightingPanel::RolloutSceneLights)->isOpen()) << "as it was left";
		EXPECT_TRUE(panel->rollout(CLightingPanel::RolloutViewLights)->isOpen());
		EXPECT_TRUE(panel->rollout(CLightingPanel::RolloutLighting)->isOpen()) << "the Node page has a rollout of that name with a state of its own";
	}
}

// The title bar of a rollout says what it shows now, also closed: which light is the sun, how many of its lights are on. Its tooltip
// has the whole of it
TEST(CUTMtledLightsTab, theTitleBarsSayWhatTheRolloutsShow)
{
	CEditorFixture f;
	f.Project.writeLitGltfModel("models/lamps.gltf");
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	CLightingPanel *panel = f.window()->lightingPanel();
	CLightingController *lighting = f.window()->lighting();
	lighting->reset();
	lighting->setLightmaps(false);
	f.window()->showLightingPanel();
	const auto remark = [panel](CLightingPanel::TRollout id) { return panel->rollout(id)->remark().toStdString(); };
	EXPECT_EQ(remark(CLightingPanel::RolloutLighting), "Sun: View Key");
	EXPECT_EQ(remark(CLightingPanel::RolloutLightmaps), "off");
	EXPECT_EQ(remark(CLightingPanel::RolloutViewLights), "2 of 3 on");
	EXPECT_EQ(remark(CLightingPanel::RolloutSceneLights), "0 of 3 on");
	EXPECT_EQ(remark(CLightingPanel::RolloutFileLights), "") << "no scene";
	EXPECT_TRUE(panel->rollout(CLightingPanel::RolloutLighting)->titleButton()->toolTip().contains("a model takes 3 at most"))
	    << panel->rollout(CLightingPanel::RolloutLighting)->titleButton()->toolTip().toStdString();
	ASSERT_TRUE(f.open("models/lamps.gltf", error)) << error.toStdString();
	f.settle();
	EXPECT_EQ(remark(CLightingPanel::RolloutFileLights), "2 of 2 on");
	EXPECT_TRUE(panel->fileMessage()->isHidden());
	EXPECT_FALSE(panel->setCheck(LightSetFile)->isHidden());
	clickAt(panel->lightCheck("scene.sun"));
	clickAt(panel->lightCheck("view.key"));
	EXPECT_EQ(remark(CLightingPanel::RolloutLighting), "Sun: Scene Sun");
	EXPECT_EQ(remark(CLightingPanel::RolloutSceneLights), "1 of 3 on");
	EXPECT_EQ(remark(CLightingPanel::RolloutViewLights), "1 of 3 on");
	clickAt(panel->lightCheck("scene.sun"));
	EXPECT_EQ(remark(CLightingPanel::RolloutLighting), "No sun");
	// Lightmaps on for a scene that has none: said there with its reason, nothing is wrong
	lighting->setLightmaps(true);
	f.settle();
	EXPECT_EQ(remark(CLightingPanel::RolloutLightmaps), "none");
	EXPECT_TRUE(panel->rollout(CLightingPanel::RolloutLightmaps)->titleButton()->toolTip().contains("carries no lightmap scene"))
	    << panel->rollout(CLightingPanel::RolloutLightmaps)->titleButton()->toolTip().toStdString();
	EXPECT_FALSE(panel->infoSplit()->isInfoShown());
	EXPECT_EQ(panel->noticeLevel(), ProblemInformation);
	lighting->setLightmaps(false);
	lighting->reset();
	f.window()->leftTabs()->setCurrentIndex(0);
}

// Nothing in the tab moves by itself: while the lightmaps are switched on, waited for, read, prepared, calculated, done and failed,
// at every turn of the event loop, every rollout and every switch, field and swatch is as far down as it was, and as far from the
// left but for the room of the scroll bar, which comes when the layers no longer fit (as on the pages). The progress runs in the title
// bar of the Lightmaps rollout; the layers come under everything else. The section is there for what is wrong alone, with a light
// on the icon of the tab, also while the Scene tab is shown, and it does not come and go while a calculation runs again
TEST(CUTMtledLightsTab, nothingMovesWhileTheLightmapsAreCalculated)
{
	NEED_CORPUS();
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(s_Workshop, error)) << error.toStdString();
	// (the project exports the folder: its settings are known, and nothing is wrong)
	f.Project.writeWorkspaceProject("common/construction", "ShapeSourceDirectories = [ \"stuff/generique/decors/constructions\" ]\n");
	f.Project.writeWorkspaceProcess("common/construction", "ShapeExportOptExportLighting = 'true'\nShapeExportOptShadow = 'true'\nShapeExportOptLumelSize = '0.25'\nShapeExportOptOversampling = '1'\n");
	ASSERT_TRUE(f.start(error, true, QSize(1280, 1000))) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << "no driver";
	ASSERT_TRUE(f.open(s_Workshop, error)) << error.toStdString();
	CMainWindow *window = f.window();
	window->setBottomPanelShown(false);
	window->showLightingPanel();
	f.settle();
	CLightingPanel *panel = window->lightingPanel();
	CLightmapPreview *preview = f.controller()->lightmaps();
	CLightingController *lighting = window->lighting();
	lighting->setLightmaps(false);
	lighting->reset();
	f.settle();

	// where everything is, by its name, from the top of the rollouts
	const auto places = [panel]() {
		QMap<QString, QRect> places;
		const NLMTLUI::CRolloutStack *stack = panel->rolloutStack();
		for (int i = 0; i < CLightingPanel::RolloutLayers; ++i)
		{
			const NLMTLUI::CRollout *rollout = panel->rollout((CLightingPanel::TRollout)i);
			places[rollout->title()] = QRect(rollout->mapTo(stack->widget(), QPoint(0, 0)), rollout->size());
			for (const QWidget *widget : rollout->content()->findChildren<QWidget *>())
			{
				if (!widget->objectName().isEmpty() && !widget->isHidden() && !widget->objectName().startsWith("qt_"))
					places[widget->objectName()] = QRect(widget->mapTo(stack->widget(), QPoint(0, 0)), widget->size());
			}
		}
		return places;
	};
	const QMap<QString, QRect> first = places();
	const bool barFirst = panel->rolloutStack()->verticalScrollBar()->isVisible();
	bool moved = false;
	EXPECT_GT(first.size(), 60);
	QTabBar *tabs = window->leftTabs()->tabBar();
	const int lightsTab = window->leftTabs()->indexOf(QString("lights"));
	const auto icon = [window, lightsTab]() { return window->leftTabs()->tabIcon(lightsTab).pixmap(QSize(16, 16), 1.0).toImage().convertToFormat(QImage::Format_ARGB32); };
	const QImage plain = Icons::lighting().pixmap(QSize(16, 16), 1.0).toImage().convertToFormat(QImage::Format_ARGB32);
	const QRect tab = tabs->tabRect(lightsTab);
	QStringList words;
	QSet<bool> section;
	const auto look = [&](const char *when, bool atRest = false) {
		const QMap<QString, QRect> now = places();
		const bool bar = panel->rolloutStack()->verticalScrollBar()->isVisible();
		for (QMap<QString, QRect>::const_iterator it = first.constBegin(); it != first.constEnd() && !moved; ++it)
		{
			const QRect place = now.value(it.key());
			// (at rest its size as well)
			moved = place.y() != it.value().y() || (atRest && (place.height() != it.value().height() || (bar == barFirst && place != it.value())));
			if (moved)
				ADD_FAILURE() << when << ": " << it.key().toStdString() << " moved from " << it.value().x() << ", " << it.value().y() << " (" << it.value().width() << " x "
				              << it.value().height() << ") to " << place.x() << ", " << place.y() << " (" << place.width() << " x " << place.height() << ")";
		}
		const QString remark = panel->rollout(CLightingPanel::RolloutLightmaps)->remark();
		if (words.isEmpty() || words.last() != remark)
			words << remark;
		section.insert(panel->infoSplit()->isInfoShown());
	};
	const auto run = [&](const char *when) {
		section.clear();
		lighting->setLightmaps(true);
		look(when);
		EXPECT_TRUE(waitUntil([&]() {
			look(when);
			return !preview->runningWorks() && preview->status().State >= LightmapDone;
		},
		    300000));
		f.settle(100);
		look(when, true);
	};
	run("the first calculation");
	ASSERT_EQ(preview->status().State, LightmapDone) << preview->status().Text.toStdString();
	const uint total = preview->status().Total;
	ASSERT_GT(total, 1u);
	std::cout << "[ REMARKS  ] " << words.join(", ").toStdString() << std::endl;
	EXPECT_EQ(words.first(), QString("waiting"));
	EXPECT_EQ(words.last(), QString("%1 of %1 lit").arg(total));
	EXPECT_GE(words.filter(QRegularExpression(QString("^\\d+ of %1$").arg(total))).size(), 1) << "the progress of the receivers: " << words.join(", ").toStdString();
	EXPECT_EQ(section, QSet<bool>() << false) << "it went well: " << panel->noteList()->fullText().toStdString();
	EXPECT_TRUE(panel->rollout(CLightingPanel::RolloutLightmaps)->titleButton()->toolTip().contains("with the settings of common/construction"))
	    << panel->rollout(CLightingPanel::RolloutLightmaps)->titleButton()->toolTip().toStdString();
	EXPECT_EQ(icon(), plain);
	// the layers, under everything else
	const NLMTLUI::CRollout *layers = panel->rollout(CLightingPanel::RolloutLayers), *file = panel->rollout(CLightingPanel::RolloutFileLights);
	EXPECT_FALSE(layers->isHidden());
	EXPECT_GE(layers->y(), file->y() + file->height());
	EXPECT_EQ(layers->remark(), QString("%1 of %1 on").arg(preview->layers().size()));

	// a receiver fails: the section with the error, a red light on the tab, whatever tab is shown
	lighting->setLightmaps(false);
	f.settle(100);
	look("off again", true);
	EXPECT_TRUE(layers->isHidden());
	preview->setTestReceiverFailure(0, NL3D::CLightmapContext::TestFailException);
	SLight sun = *lighting->lighting().find("scene.sun");
	sun.Azimuth += 10.f;
	lighting->updateLight(sun);
	run("the calculation that fails");
	EXPECT_EQ(panel->noticeLevel(), ProblemError);
	ASSERT_TRUE(panel->infoSplit()->isInfoShown());
	EXPECT_EQ(panel->noteList()->lines().first(), QString("1 receiver failed"));
	EXPECT_EQ(words.last(), QString("%1 of %2 lit").arg(total - 1).arg(total));
	EXPECT_TRUE(panel->infoSplit()->info()->isAncestorOf(panel->noteList()));
	EXPECT_TRUE(panel->infoSplit()->info()->isAncestorOf(panel->summary()));
	const QImage marked = icon();
	EXPECT_NE(marked, plain);
	const QColor light = marked.pixelColor(12, 12);
	EXPECT_GT(light.red(), light.green() + 40) << light.name().toStdString();
	EXPECT_EQ(tabs->tabRect(lightsTab), tab) << "the mark takes no room";
	window->leftTabs()->setCurrentIndex(0);
	f.settle(50);
	EXPECT_EQ(icon(), marked);
	window->showLightingPanel();
	f.settle(50);

	// calculated again, another light on: the section and the mark stay until the calculation says otherwise
	section.clear();
	preview->setTestReceiverFailure(0, NL3D::CLightmapContext::TestFailNone);
	const int finishedBefore = words.size();
	lighting->setSetEnabled(LightSetScene, true);
	EXPECT_TRUE(waitUntil([&]() {
		look("calculated again");
		return words.size() > finishedBefore && !lighting->lightmapsRunning() && !preview->runningWorks();
	},
	    300000));
	EXPECT_TRUE(section.contains(true));
	int changes = 0;
	bool last = true;
	EXPECT_TRUE(waitUntil([&]() {
		changes += panel->infoSplit()->isInfoShown() != last ? 1 : 0;
		last = panel->infoSplit()->isInfoShown();
		return !last;
	},
	    20000))
	    << panel->noteList()->fullText().toStdString();
	EXPECT_EQ(changes, 1);
	EXPECT_EQ(panel->noticeLevel(), ProblemInformation);
	EXPECT_EQ(icon(), plain);
	lighting->setLightmaps(false);
	lighting->reset();
	window->leftTabs()->setCurrentIndex(0);
}

// The section keeps the height the user gives it, for the next start and through the times it is not there, as those of the pages;
// Reset Layout forgets it. Being shown it takes its height of the rollouts and none of the window, however low that is
TEST(CUTMtledLightsTab, theSectionKeepsItsHeightAndNeverMakesTheWindowHigher)
{
	CScratchDir scratch;
	QSettings store(scratch.filePath("window.ini"), QSettings::IniFormat);
	const QVector<SNote> notes = QVector<SNote>() << SNote(ProblemWarning, "Something of the lights.");
	int height = 0;
	{
		CEditorSettings settings(&store);
		CMainWindow window(&settings, ViewportOpenGl);
		window.resize(1280, 800);
		window.show();
		window.showLightingPanel();
		processEvents();
		CInfoSplit *split = window.lightingPanel()->infoSplit();
		const QSize least = window.minimumSizeHint(), panelLeast = window.leftTabs()->minimumSizeHint();
		split->setInfoShown(true);
		processEvents();
		EXPECT_EQ(window.minimumSizeHint(), least) << "the window asks for the same size";
		EXPECT_LE(window.leftTabs()->minimumSizeHint().width(), panelLeast.width());
		EXPECT_EQ(window.size(), QSize(1280, 800));
		// as low as the window goes: both are there
		window.resize(least);
		processEvents();
		EXPECT_EQ(window.size(), least);
		EXPECT_GE(split->info()->height(), 40);
		EXPECT_GE(window.lightingPanel()->rolloutStack()->height(), 40);
		window.resize(1280, 800);
		processEvents();
		// the user's height
		split->setSizes(QList<int>() << split->height() - split->handleWidth() - 150 << 150);
		emit split->splitterMoved(0, 1);
		height = split->info()->height();
		EXPECT_EQ(split->infoHeight(), height);
		split->setInfoShown(false);
		processEvents();
		split->setInfoShown(true);
		processEvents();
		EXPECT_EQ(split->info()->height(), height);
		window.close();
	}
	{
		CEditorSettings settings(&store);
		CMainWindow window(&settings, ViewportOpenGl);
		window.resize(1280, 800);
		window.show();
		window.showLightingPanel();
		CInfoSplit *split = window.lightingPanel()->infoSplit();
		split->setInfoShown(true);
		processEvents();
		EXPECT_EQ(split->info()->height(), height) << "the height of the last window";
		window.resetLayout();
		processEvents();
		EXPECT_EQ(split->infoHeight(), 0);
		EXPECT_LT(split->info()->height(), height);
		window.close();
	}
}

// The least width of the left panel is one, whatever the tab shows (no scene, a file with lights, more of them than fit, Lightmaps
// on), and no more than it was with a scroll bar of the list of the file beside that of the tab. At that width a name is cut in its
// middle, with the whole of it in the tooltip, and the colour of a light opens the Color Selector
TEST(CUTMtledLightsTab, theLeastWidthIsOneWhateverIsShown)
{
	CEditorFixture f;
	f.Project.writeObjModel("props/crate.obj");
	f.Project.writeLitGltfModel("models/lamps.gltf");
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	CMainWindow *window = f.window();
	window->showLightingPanel();
	f.settle();
	const int least = leftWidth(*window, 1);
	std::cout << "[ WIDTH    ] the least width of the left panel: " << least << std::endl;
	const auto sideways = [window](const char *what) {
		QScrollArea *stack = window->lightingPanel()->rolloutStack();
		EXPECT_EQ(stack->horizontalScrollBar()->maximum(), 0) << what;
		EXPECT_LE(stack->widget()->width(), stack->viewport()->width()) << what;
	};
	sideways("no scene");
	for (const char *file : { "props/crate.obj", "models/lamps.gltf" })
	{
		ASSERT_TRUE(f.open(file, error)) << error.toStdString();
		window->lighting()->setLightmaps(true);
		f.settle();
		EXPECT_EQ(leftWidth(*window, 1), least) << file;
		sideways(file);
	}
	window->lighting()->setLightmaps(false);
	// the Scene tab is no wider than that: the width is the Lights tab's
	window->leftTabs()->setCurrentIndex(0);
	f.settle();
	EXPECT_EQ(leftWidth(*window, 1), least);
	window->leftTabs()->setCurrentIndex(0);
}

// The wheel over a drop-down or a field is left to the tab, which scrolls, as on the pages: it changes neither the preset nor a
// direction on its way
TEST(CUTMtledLightsTab, theWheelIsLeftToTheTabAndChangesNothing)
{
	CScratchDir scratch;
	QSettings store(scratch.filePath("window.ini"), QSettings::IniFormat);
	CEditorSettings settings(&store);
	CMainWindow window(&settings, ViewportOpenGl);
	window.resize(1280, 720);
	window.show();
	window.showLightingPanel();
	processEvents();
	CLightingPanel *panel = window.lightingPanel();
	const SLighting before = window.lighting()->lighting();
	for (QWidget *control : { (QWidget *)panel->presetCombo(), (QWidget *)panel->lightmapSettingsCombo(), (QWidget *)panel->azimuthSpinner("view.key") })
	{
		SCOPED_TRACE(control->objectName().toStdString());
		window.setFocus();
		const QPoint at(12, control->height() / 2);
		QWheelEvent wheel(QPointF(at), QPointF(control->mapToGlobal(at)), QPoint(), QPoint(0, -120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
		QApplication::sendEvent(control, &wheel);
		processEvents();
		EXPECT_FALSE(wheel.isAccepted()) << "taken from the tab";
	}
	const SLighting &now = window.lighting()->lighting();
	EXPECT_EQ(window.lighting()->preset(), (int)PresetNeutralStudio);
	EXPECT_EQ(now.LightmapSettings, before.LightmapSettings);
	EXPECT_EQ(now.find("view.key")->Azimuth, before.find("view.key")->Azimuth);
	window.close();
}

// Secondary text (the role of a light, its mark, what a light of the file is) is in the colour the pages have for it, of the theme in
// force, which reads better than the colour of what is disabled. A light that is on and does nothing it was switched on for is in
// the colour of a warning
TEST(CUTMtledLightsTab, secondaryTextHasTheColourOfThePages)
{
	CEditorFixture f;
	f.Project.writeLitGltfModel("models/lamps.gltf");
	QString error;
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	ASSERT_TRUE(f.open("models/lamps.gltf", error)) << error.toStdString();
	f.window()->showLightingPanel();
	CLightingPanel *panel = f.window()->lightingPanel();
	const std::string lamp = f.window()->lighting()->lighting().lightsOf(LightSetFile)[0]->Id;
	QList<QLabel *> labels = { panel->roleLabel("view.key"), panel->lightmapMarker("view.camera"), panel->fileMessage(), panel->summary(),
		panel->findChild<QLabel *>(QString("light_%1_details").arg(QString::fromStdString(lamp))) };
	for (const TTheme theme : { ThemeLight, ThemeDark })
	{
		SCOPED_TRACE(theme);
		applyTheme(theme);
		f.settle(100);
		const QPalette palette = QApplication::palette();
		for (const QLabel *label : labels)
		{
			ASSERT_TRUE(label);
			const QColor text = label->palette().color(QPalette::Active, label->foregroundRole());
			EXPECT_EQ(text.rgba(), palette.color(QPalette::Active, QPalette::PlaceholderText).rgba()) << label->objectName().toStdString();
		}
		// (drawn over the ground of the tab: the placeholder colour may be translucent)
		const auto over = [&palette](QColor c) {
			const QColor ground = palette.color(QPalette::Window);
			return QColor::fromRgbF(c.redF() * c.alphaF() + ground.redF() * (1 - c.alphaF()), c.greenF() * c.alphaF() + ground.greenF() * (1 - c.alphaF()),
			    c.blueF() * c.alphaF() + ground.blueF() * (1 - c.alphaF()));
		};
		const double now = contrast(over(palette.color(QPalette::Active, QPalette::PlaceholderText)), palette.color(QPalette::Window));
		const double disabled = contrast(over(palette.color(QPalette::Disabled, QPalette::WindowText)), palette.color(QPalette::Window));
		std::cout << "[ CONTRAST ] " << (theme == ThemeLight ? "light" : "dark") << ": " << now << ", the disabled colour " << disabled << std::endl;
		EXPECT_GT(now, disabled);
	}
	applyTheme(ThemeSystem);
	f.window()->leftTabs()->setCurrentIndex(0);
}
