/**
 * \file ut_mtled_review_tabs.it.cpp
 * \brief Pictures of the window with its tabbed panels, for a look: the test scene open at two sizes, each tab shown.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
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

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMenu>
#include <QPainter>
#include <QScrollArea>
#include <QScrollBar>
#include <QSplitter>
#include <QToolButton>

#include "integration_support.h"
#include "theme.h"
#include "ui/lighting_panel.h"
#include "ui/main_window.h"
#include "ui/material_panel.h"
#include "ui/materials_panel.h"
#include "ui/node_page.h"
#include "ui/scene_panel.h"
#include "ui/session_controller.h"
#include "viewport/viewport_widget.h"
#include "widgets/color_selector_dialog.h"
#include "widgets/color_swatch.h"
#include "widgets/rollout.h"
#include "widgets/tabbed_panel.h"

#include "doc/document.h"
#include "doc/material_node.h"

#include <iostream>

#include <gtest/gtest.h>

namespace {

/// The folder of the pictures: the one MTLED_UI_TABS_OUTPUT names, else ui_tabs in the review folder of the build tree.
QString tabsDir()
{
	const QString named = QString::fromLocal8Bit(qgetenv("MTLED_UI_TABS_OUTPUT"));
	const QString dir = named.isEmpty() ? QString::fromUtf8(MTLED_REVIEW_OUTPUT) + "/ui_tabs" : named;
	QDir().mkpath(dir);
	return dir;
}

void saveWindow(CEditorFixture &f, const QString &name)
{
	f.settle(600);
	f.frame();
	const QImage image = f.window()->grabWindow();
	EXPECT_FALSE(image.isNull()) << name.toStdString();
	EXPECT_TRUE(image.save(tabsDir() + "/" + name, "PNG")) << name.toStdString();
}

/// The test scene of the .max reader open in a window of a size with settings never used, and a picture of each state
/// of the panels.
void picturesAt(const QSize &size)
{
	const QString tag = QString("%1x%2").arg(size.width()).arg(size.height());
	CEditorFixture f;
	const QString scene = f.Project.file("max/test_scene.max");
	QDir().mkpath(QFileInfo(scene).path());
	ASSERT_TRUE(QFile::copy(QString(MTLED_REPO_SOURCE) + "nel/tools/3d/pipeline_max/test_scene/test_scene.max", scene));
	f.Project.writeConfig();
	QString error;
	ASSERT_TRUE(f.start(error, true, size)) << error.toStdString();
	ASSERT_TRUE(f.open("max/test_scene.max", error)) << error.toStdString();
	f.settle(1500);
	CMainWindow *window = f.window();
	// the layout of settings never used: Scene at the left, Materials at the bottom, Material at the right
	saveWindow(f, QString("1_default_%1.png").arg(tag));

	// the Lights tab of the left panel, and the menu of the toolbar's lighting button drawn where it opens (a menu is a
	// window of its own, which a picture of the main window leaves out)
	window->showLightingPanel();
	saveWindow(f, QString("2_lights_%1.png").arg(tag));
	{
		QMenu *menu = window->lightingQuickMenu();
		menu->popup(window->lightingButton()->mapToGlobal(QPoint(0, window->lightingButton()->height())));
		f.settle(300);
		QImage image = window->grabWindow();
		{
			QPainter painter(&image);
			painter.drawPixmap(window->mapFromGlobal(menu->mapToGlobal(QPoint(0, 0))), menu->grab());
		}
		EXPECT_TRUE(image.save(tabsDir() + QString("/2_lights_button_menu_%1.png").arg(tag), "PNG"));
		menu->hide();
	}
	window->leftTabs()->setCurrentName("scene");

	// a node selected: the Node tab
	IEditorScene *editorScene = f.controller()->activeScene();
	ASSERT_TRUE(editorScene != nullptr);
	const std::vector<quint32> nodes = editorScene->nodeIds();
	ASSERT_FALSE(nodes.empty());
	quint32 chosen = nodes.front();
	for (quint32 node : nodes)
	{
		const NLMTLDOC::SSceneNode *entry = editorScene->node(node);
		if (entry && entry->Material != 0 && !entry->Shapes.empty())
		{
			chosen = node;
			break;
		}
	}
	editorScene->selectNodes(std::vector<quint32>(1, chosen));
	window->setEditPage(CMainWindow::PageNode);
	saveWindow(f, QString("3_node_%1.png").arg(tag));

	// a Multi/Sub-Object selected: its slots beside the samples
	NLMTLDOC::CDocument *doc = f.document();
	TMaterialId multi = 0;
	for (NLMTLDOC::TNodeId id : doc->nodeIds())
	{
		if (doc->node(id)->kind() == NLMTLDOC::NodeMultiSub && window->materialsPanel()->hasMaterial(id))
		{
			multi = id;
			break;
		}
	}
	EXPECT_NE(multi, 0u) << "the test scene holds a Multi/Sub-Object";
	if (multi != 0)
	{
		EXPECT_TRUE(f.controller()->selectMaterial(multi));
		window->setEditPage(CMainWindow::PageMaterial);
		saveWindow(f, QString("4_multi_sub_%1.png").arg(tag));
	}

	window->showBottomTab(CMainWindow::BottomMessages);
	saveWindow(f, QString("5_messages_%1.png").arg(tag));
	window->showBottomTab(CMainWindow::BottomConsole);
	saveWindow(f, QString("6_console_%1.png").arg(tag));
	window->setBottomPanelShown(false);
	saveWindow(f, QString("7_collapsed_%1.png").arg(tag));

	// the dark theme: the tabs and their icons on the dark palette, each panel on its second tab
	applyTheme(ThemeDark);
	window->setBottomPanelShown(true);
	window->showBottomTab(CMainWindow::BottomMaterials);
	saveWindow(f, QString("8_dark_%1.png").arg(tag));
	window->showLightingPanel();
	window->setEditPage(CMainWindow::PageNode);
	window->showBottomTab(CMainWindow::BottomMessages);
	saveWindow(f, QString("8_dark_second_tabs_%1.png").arg(tag));
	applyTheme(ThemeSystem);
}

/// The test scene of the .max reader open in the window of a fixture, at a size.
void openTestScene(CEditorFixture &f, const QSize &size)
{
	const QString scene = f.Project.file("max/test_scene.max");
	QDir().mkpath(QFileInfo(scene).path());
	ASSERT_TRUE(QFile::copy(QString(MTLED_REPO_SOURCE) + "nel/tools/3d/pipeline_max/test_scene/test_scene.max", scene));
	f.Project.writeConfig();
	QString error;
	ASSERT_TRUE(f.start(error, true, size)) << error.toStdString();
	ASSERT_TRUE(f.open("max/test_scene.max", error)) << error.toStdString();
	f.settle(1500);
}

/// A Multi/Sub-Object of the open scene that the Materials tab lists; 0 when none.
TMaterialId firstMultiSub(CEditorFixture &f)
{
	NLMTLDOC::CDocument *doc = f.document();
	for (NLMTLDOC::TNodeId id : doc->nodeIds())
	{
		if (doc->node(id)->kind() == NLMTLDOC::NodeMultiSub && f.window()->materialsPanel()->hasMaterial(id))
			return id;
	}
	return 0;
}

/// The Lights tab at the widths of the left panel: as the window gives it, as narrow as the panel goes, and dragged wide; in
/// the light and in the dark theme (lights_rows in the folder of the pictures). Each twice: the top of the tab, and its end
/// with the lights of the file.
void lightsPicturesAt(const QSize &size)
{
	const QString tag = QString("%1x%2").arg(size.width()).arg(size.height());
	QDir().mkpath(tabsDir() + "/lights_rows");
	const struct
	{
		TTheme Theme;
		const char *Name;
	} themes[] = { { ThemeLight, "light" }, { ThemeDark, "dark" } };
	for (const auto &theme : themes)
	{
		applyTheme(theme.Theme);
		{
			CEditorFixture f;
			openTestScene(f, size);
			if (::testing::Test::HasFatalFailure())
				break;
			CMainWindow *window = f.window();
			window->showLightingPanel();
			QSplitter *upper = window->upperSplitter();
			const int total = upper->width() - upper->handleWidth();
			QAbstractScrollArea *scroll = window->findChild<QAbstractScrollArea *>("lightsScroll");
			EXPECT_TRUE(scroll != nullptr);
			const auto save = [&](const char *width) {
				saveWindow(f, QString("lights_rows/%1_%2_%3.png").arg(QString::fromLatin1(theme.Name), tag, QString::fromLatin1(width)));
				if (!scroll)
					return;
				scroll->verticalScrollBar()->setValue(scroll->verticalScrollBar()->maximum());
				saveWindow(f, QString("lights_rows/%1_%2_%3_end.png").arg(QString::fromLatin1(theme.Name), tag, QString::fromLatin1(width)));
				scroll->verticalScrollBar()->setValue(0);
			};
			save("default");
			upper->setSizes(QList<int>() << 1 << total - 1);
			save("minimum");
			upper->setSizes(QList<int>() << 560 << total - 560);
			save("wide");
		}
	}
	applyTheme(ThemeSystem);
}

/// The panels in the dark theme, in a window made while the theme was the dark one (started) and in one made in the light
/// theme and then given the dark one (switched), and in the light theme after a switch back (dark_theme in the folder of the
/// pictures).
void darkThemePictures(bool startedDark)
{
	const QSize size(1280, 720);
	const QString how = startedDark ? "started_dark" : "switched_to_dark";
	QDir().mkpath(tabsDir() + "/dark_theme");
	applyTheme(startedDark ? ThemeDark : ThemeLight);
	{
		CEditorFixture f;
		openTestScene(f, size);
		if (!::testing::Test::HasFatalFailure())
		{
			CMainWindow *window = f.window();
			const TMaterialId multi = firstMultiSub(f);
			EXPECT_NE(multi, 0u);
			if (multi != 0)
				f.controller()->selectMaterial(multi);
			// the Color Selector is made at its first use: before the switch, so that it too is a window given the theme later
			const auto grabColorSelector = [&](const QString &name) {
				window->lightingPanel()->editColour("view.key", 0);
				f.settle(200);
				NLMTLUI::CColorSelectorDialog *selector = NLMTLUI::CColorSelectorDialog::current();
				EXPECT_TRUE(selector != nullptr);
				if (!selector)
					return;
				if (!name.isEmpty())
					EXPECT_TRUE(selector->grab().save(tabsDir() + "/" + name, "PNG")) << name.toStdString();
				selector->close();
				f.settle(100);
			};
			grabColorSelector(QString());
			if (!startedDark)
				applyTheme(ThemeDark);
			// Scene, Materials with Multi/Sub-Object, Material
			saveWindow(f, QString("dark_theme/%1_1_materials.png").arg(how));
			// Lights, Messages, Node
			window->showLightingPanel();
			window->showBottomTab(CMainWindow::BottomMessages);
			window->setEditPage(CMainWindow::PageNode);
			saveWindow(f, QString("dark_theme/%1_2_lights_messages_node.png").arg(how));
			// the Console
			window->showBottomTab(CMainWindow::BottomConsole);
			saveWindow(f, QString("dark_theme/%1_3_console.png").arg(how));
			grabColorSelector(QString("dark_theme/%1_6_color_selector.png").arg(how));
			// and back in the light theme
			applyTheme(ThemeLight);
			window->leftTabs()->setCurrentName("scene");
			window->showBottomTab(CMainWindow::BottomMaterials);
			window->setEditPage(CMainWindow::PageMaterial);
			saveWindow(f, QString("dark_theme/%1_4_back_to_light_materials.png").arg(how));
			window->showLightingPanel();
			window->showBottomTab(CMainWindow::BottomMessages);
			window->setEditPage(CMainWindow::PageNode);
			saveWindow(f, QString("dark_theme/%1_5_back_to_light_lights_messages_node.png").arg(how));
		}
	}
	applyTheme(ThemeSystem);
}

} // namespace

TEST(CUTMtledReviewTabs, picturesOfTheLightsTabAt1600)
{
	lightsPicturesAt(QSize(1600, 900));
}

TEST(CUTMtledReviewTabs, picturesOfTheLightsTabAt1280)
{
	lightsPicturesAt(QSize(1280, 720));
}

TEST(CUTMtledReviewTabs, picturesOfAWindowStartedInTheDarkTheme)
{
	darkThemePictures(true);
}

TEST(CUTMtledReviewTabs, picturesOfAWindowSwitchedToTheDarkTheme)
{
	darkThemePictures(false);
}

TEST(CUTMtledReviewTabs, picturesAt1600)
{
	picturesAt(QSize(1600, 900));
}

TEST(CUTMtledReviewTabs, picturesAt1280)
{
	picturesAt(QSize(1280, 720));
}

// The left panel at the least width its splitter gives it, with a scene open: neither the Scene tab nor the Lights tab has
// anything to scroll to sideways. (The panel at the right: theRightPanelAtItsLeastWidthHasNothingToScrollToSideways.)
TEST(CUTMtledReviewTabs, theLeftPanelAtItsLeastWidthHasNothingToScrollToSideways)
{
	CEditorFixture f;
	openTestScene(f, QSize(1280, 720));
	ASSERT_FALSE(::testing::Test::HasFatalFailure());
	CMainWindow *window = f.window();
	const auto expectNothingSideways = [&](const char *what) {
		SCOPED_TRACE(what);
		window->upperSplitter()->setSizes(QList<int>() << 1 << window->upperSplitter()->width());
		f.settle(300);
		int areas = 0;
		for (QAbstractScrollArea *area : window->leftTabs()->findChildren<QAbstractScrollArea *>())
		{
			if (!area->isVisible())
				continue;
			++areas;
			EXPECT_EQ(area->horizontalScrollBar()->maximum(), 0) << area->metaObject()->className() << " " << area->objectName().toStdString() << ", "
			                                                     << area->viewport()->width() << " wide";
		}
		EXPECT_GE(areas, 1);
	};
	window->leftTabs()->setCurrentName("scene");
	expectNothingSideways("the Scene tab");
	// the filter and the buttons of the Scene panel are whole in it
	for (QWidget *child : window->scenePanel()->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly))
	{
		if (child->isVisible())
			EXPECT_LE(child->x() + child->width(), window->scenePanel()->width()) << child->metaObject()->className() << " " << child->objectName().toStdString();
	}
	window->showLightingPanel();
	expectNothingSideways("the Lights tab");
	window->leftTabs()->setCurrentName("scene");
}

// The panel at the right at the least width its splitter gives it, with the test scene open: the Material tab with a NeL
// Material, a Standard material and a Multi/Sub-Object chosen, and the Node tab with a node of each kind selected, have nothing
// to scroll to sideways, and every control of their rollouts is whole in the width the page shows. The splitter drags the
// panel no narrower, and its least width does not change with the material shown. The least size of the window fits the
// window of 1280 by 720 of the pictures. Pictures of both tabs at that width in the light theme (right_panel in the folder
// of the pictures)
TEST(CUTMtledReviewTabs, theRightPanelAtItsLeastWidthHasNothingToScrollToSideways)
{
	applyTheme(ThemeLight);
	CEditorFixture f;
	openTestScene(f, QSize(1280, 720));
	ASSERT_FALSE(::testing::Test::HasFatalFailure());
	CMainWindow *window = f.window();
	QSplitter *columns = window->columnsSplitter();
	NLMTLUI::CTabbedPanel *panel = window->editTabs();
	QDir().mkpath(tabsDir() + "/right_panel");
	const int least = panel->minimumSizeHint().width();
	const QSize windowLeast = window->minimumSizeHint();
	std::cout << "[ LEAST    ] the panel at the right " << least << " wide; the window " << windowLeast.width() << " x " << windowLeast.height() << std::endl;
	EXPECT_LE(windowLeast.width(), 1280);
	EXPECT_LE(windowLeast.height(), 720);
	// as narrow as the splitter lets it be: the least width of the panel, which is the one of a page without a rollout at
	// least; and for a material of each kind exactly that (a line of the Node page above the rollouts that holds a word
	// wider than them makes the page wider while it shows)
	const auto narrowest = [&](bool sameLeast) {
		columns->setSizes(QList<int>() << columns->width() << 1);
		f.settle(300);
		EXPECT_EQ(panel->width(), panel->minimumSizeHint().width()) << "the splitter drags the panel at the right narrower than it can be";
		EXPECT_GE(panel->width(), least);
		if (sameLeast)
			EXPECT_EQ(panel->width(), least) << "the least width of the panel at the right changes with the material shown";
	};
	const auto expectWhole = [&](NLMTLUI::CRolloutStack *stack, const QString &what, bool sameLeast) {
		SCOPED_TRACE(what.toStdString());
		narrowest(sameLeast);
		ASSERT_TRUE(stack->isVisible());
		ASSERT_GT(stack->count(), 0);
		int areas = 0;
		for (QAbstractScrollArea *area : panel->findChildren<QAbstractScrollArea *>())
		{
			if (!area->isVisible())
				continue;
			++areas;
			EXPECT_EQ(area->horizontalScrollBar()->maximum(), 0) << area->metaObject()->className() << " " << area->objectName().toStdString() << ", "
			                                                     << area->viewport()->width() << " wide";
		}
		EXPECT_GE(areas, 1);
		const int shown = stack->viewport()->width();
		int controls = 0;
		for (int i = 0; i < stack->count(); ++i)
		{
			const NLMTLUI::CRollout *rollout = stack->rolloutAt(i);
			if (!rollout->isVisible())
				continue;
			for (const QWidget *control : rollout->findChildren<QWidget *>())
			{
				if (!control->isVisible() || control->width() <= 0)
					continue;
				++controls;
				const int left = control->mapTo(stack->viewport(), QPoint(0, 0)).x();
				EXPECT_GE(left, 0) << rollout->title().toStdString() << ": " << control->metaObject()->className() << " " << control->objectName().toStdString();
				EXPECT_LE(left + control->width(), shown)
				    << rollout->title().toStdString() << ": " << control->metaObject()->className() << " " << control->objectName().toStdString() << " reaches "
				    << left + control->width() << " of " << shown;
			}
		}
		EXPECT_GT(controls, 0);
	};

	// the Material tab: a material of each kind the scene has
	window->setEditPage(CMainWindow::PageMaterial);
	NLMTLDOC::CDocument *doc = f.document();
	const NLMTLDOC::TNodeKind kinds[] = { NLMTLDOC::NodeNel, NLMTLDOC::NodeStandard, NLMTLDOC::NodeMultiSub };
	const char *kindNames[] = { "nel", "standard", "multi_sub" };
	for (int k = 0; k < 3; ++k)
	{
		TMaterialId chosen = 0;
		for (NLMTLDOC::TNodeId id : doc->nodeIds())
		{
			if (doc->node(id)->kind() == kinds[k] && window->materialsPanel()->hasMaterial(id))
			{
				chosen = id;
				break;
			}
		}
		ASSERT_NE(chosen, 0u) << "the test scene has a material of the kind " << kindNames[k];
		ASSERT_TRUE(f.controller()->selectMaterial(chosen));
		window->setEditPage(CMainWindow::PageMaterial);
		expectWhole(window->materialPanel()->rolloutStack(), QString("the Material tab, a material of the kind %1").arg(kindNames[k]), true);
		saveWindow(f, QString("right_panel/material_%1_least_1280x720.png").arg(kindNames[k]));
	}

	// the Node tab: a node of each kind the scene has (a shape, a light, a helper...), the first of each
	IEditorScene *editorScene = f.controller()->activeScene();
	ASSERT_TRUE(editorScene != nullptr);
	QStringList kindsSeen;
	for (quint32 node : editorScene->nodeIds())
	{
		const NLMTLDOC::SSceneNode *entry = editorScene->node(node);
		if (!entry)
			continue;
		const QString kind = QString::number((int)entry->Kind);
		if (kindsSeen.contains(kind))
			continue;
		kindsSeen.append(kind);
		editorScene->selectNodes(std::vector<quint32>(1, node));
		window->setEditPage(CMainWindow::PageNode);
		f.settle(100);
		if (window->nodePage()->rolloutStack()->count() == 0)
			continue;
		expectWhole(window->nodePage()->rolloutStack(), QString("the Node tab, the node '%1'").arg(entry->Name), false);
		if (kindsSeen.size() == 1)
			saveWindow(f, "right_panel/node_least_1280x720.png");
	}
	EXPECT_GE(kindsSeen.size(), 2);
	applyTheme(ThemeSystem);
}
