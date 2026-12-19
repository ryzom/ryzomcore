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
#include <QToolButton>

#include "integration_support.h"
#include "theme.h"
#include "ui/main_window.h"
#include "ui/materials_panel.h"
#include "ui/scene_panel.h"
#include "ui/session_controller.h"
#include "viewport/viewport_widget.h"
#include "widgets/tabbed_panel.h"

#include "doc/document.h"
#include "doc/material_node.h"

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

} // namespace

TEST(CUTMtledReviewTabs, picturesAt1600)
{
	picturesAt(QSize(1600, 900));
}

TEST(CUTMtledReviewTabs, picturesAt1280)
{
	picturesAt(QSize(1280, 720));
}
