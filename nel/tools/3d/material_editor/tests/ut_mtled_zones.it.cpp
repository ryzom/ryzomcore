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
#include "doc/path_text.h"
#include "ui/edit_interfaces.h"
#include "ui/lighting_controller.h"
#include "ui/info_split.h"
#include "ui/lighting_panel.h"
#include "shared_widgets/command_log.h"
#include "ui/messages_panel.h"
#include "ui/node_page.h"
#include "ui/note_list.h"
#include "theme.h"
#include "ui/scene_panel.h"
#include "ui/scene_tree_model.h"
#include "ui/session_controller.h"
#include "viewport/lightmap_preview.h"
#include "viewport/scene_binding.h"
#include "ui/main_window.h"
#include "widgets/rollout.h"
#include "widgets/tabbed_panel.h"
#include "viewport/viewport_core.h"
#include "viewport/viewport_widget.h"
#include "viewport/zone_light_preview.h"

#include <nel/misc/aabbox.h>
#include <nel/3d/landscape.h>
#include <nel/misc/time_nl.h>

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTabBar>
#include <QToolButton>
#include <QUndoStack>

#include <algorithm>
#include <cstdlib>
#include <set>
#include <utility>

#include <gtest/gtest.h>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {

/// The Matis capital: one patch brick of three cells, 27 shapes (the city gate, the tree arch at the entrance,
/// among them), many of them XRef'd from the construction files.
const char *Yrkanis = "landscape/ligo/jungle/max/zonematerial-foret-18_village_a.max";
const char *Village = "landscape/ligo/jungle/max/zonematerial-foret-20_village_c.max";
const char *PlainZone = "landscape/ligo/jungle/max/zonematerial-jungle-1.max";
/// Four zones of the zone process, in a folder that names no ecosystem: no tile bank.
const char *NoBank = "landscape/water/datasreusable/ecume/testzone.max";
/// A brick with three frozen neighbour bricks.
const char *FrozenNeighbours = "landscape/ligo/jungle/max/zonespecial-fj_3az.max";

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

/// The panel of the tabs at the bottom with their bar, as the window shows it (the bar alone while the panel is closed)
QImage bottomPicture(CMainWindow *window)
{
	return window->bottomTabsPanel()->grab().toImage();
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

TEST(CUTMtledZones, aSceneOfZonesOnlySaysWhyItListsNoMaterial)
{
	CEditorFixture f;
	ZONES_SETUP(f, PlainZone);
	const CNoteList *empty = f.window()->findChild<CNoteList *>("materialsEmptyNote");
	ASSERT_TRUE(empty);
	EXPECT_TRUE(empty->isVisible());
	ASSERT_EQ(empty->lines().size(), 1);
	EXPECT_EQ(empty->lines()[0], QString("Landscape zones take no materials"));
	EXPECT_EQ(empty->lineLevel(0), ProblemInformation);
	EXPECT_TRUE(empty->lineToolTip(0).contains("No node of this scene takes a material")) << empty->lineToolTip(0).toStdString();
	EXPECT_TRUE(empty->lineToolTip(0).contains("holds elsewhere (3ds Max's Material Editor slots")) << empty->lineToolTip(0).toStdString();
	// the empty text of a scene without a material is not shown beside it
	EXPECT_FALSE(f.window()->findChild<QLabel *>("materialsEmpty")->isVisible());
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
		// (a framed zone fits the height of a view that is wider than it is high: it covers less of its area than of a high view)
		EXPECT_GT(covered, shown.width() * shown.height() / 8);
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

// Landscape Zones of the view filter: the landscape is a category of its own, counted by its entry, shown with the
// exported shapes by the default and the preset; unchecked, nothing of it is drawn or picked and what stands on the
// ground stays, and checked again it is back
TEST(CUTMtledZones, theViewFilterHidesTheLandscape)
{
	CEditorFixture f;
	ZONES_SETUP(f, PlainZone);
	CMainWindow *window = f.window();
	ASSERT_TRUE(window->viewport()->core().hasLandscape());
	quint32 patch = 0;
	const quint32 zone = firstZone(f, patch);
	ASSERT_NE(patch, 0u);
	CSceneBinding *scene = f.controller()->scene();
	IEditorScene *editorScene = f.active()->scene();
	EXPECT_EQ(showBit(ShowZones) | showBit(ShowLigo), editorScene->nodeShowCategories(patch)) << "a patch of a brick is of the landscape and of the ligo cells, not of the exported shapes";
	EXPECT_EQ(ShowExportedOnly, window->viewportOptions().Shown) << "the default shows the landscape";
	EXPECT_TRUE(window->showAction(ShowZones)->text().endsWith("(1)")) << window->showAction(ShowZones)->text().toStdString();
	NLMISC::CAABBox box;
	ASSERT_TRUE(scene->boundsOfNodes(QVector<quint32>() << zone, box));
	window->viewport()->core().frameBox(box);
	f.settle(200);
	const QImage shown = f.frame();
	const QColor background = shown.pixelColor(0, 0);
	const int covered = foregroundPixels(shown, background);
	// (a framed zone fits the height of a view that is wider than it is high: it covers less of its area than of a high view)
	EXPECT_GT(covered, shown.width() * shown.height() / 8);

	// unchecked: nothing of the landscape is drawn or picked
	window->showAction(ShowZones)->trigger();
	EXPECT_EQ(showBit(ShowExported) | showBit(ShowParticles), window->viewportOptions().Shown);
	EXPECT_FALSE(scene->isNodeDrawn(zone));
	const QImage without = f.frame();
	EXPECT_TRUE(without.save(reviewZonesDir() + "/without_zones.png"));
	EXPECT_LT(foregroundPixels(without, background), covered / 100);
	quint32 picked = 0;
	uint index = 0;
	TMaterialId material = 0;
	EXPECT_FALSE(scene->pickPlace(without.width() / 2, without.height() / 2, picked, index, material));

	// the preset of the exported shapes takes it back
	window->showExportedOnlyAction()->trigger();
	EXPECT_TRUE(scene->isNodeDrawn(zone));
	EXPECT_GT(foregroundPixels(f.frame(), background), covered * 9 / 10);
}

// Every patch the view draws has an eye in the Scene panel and is in its flat list: the frozen neighbours of a brick and the
// patches of a file that is no brick, which have no ligo cells, as the patch of the brick
TEST(CUTMtledZones, everyPatchThatIsDrawnHasAnEye)
{
	const char *files[] = { FrozenNeighbours, NoBank };
	for (const char *file : files)
	{
		SCOPED_TRACE(file);
		CEditorFixture f;
		ZONES_SETUP(f, file);
		CScenePanel *panel = f.window()->scenePanel();
		CSceneTreeModel *model = panel->model();
		const NLMTLDOC::CDocument *doc = f.document();
		ASSERT_EQ(4u, doc->zones().size());
		const auto eyeOf = [model](quint32 node) {
			const QModelIndex row = model->indexOfNode(node);
			return row.sibling(row.row(), CSceneTreeModel::ColumnShown);
		};
		for (const NLMTLDOC::SDocZone &zone : doc->zones())
		{
			ASSERT_FALSE(zone.Patches.empty());
			const QModelIndex eye = eyeOf(zone.SceneNode);
			const std::string name = doc->sceneNode(zone.SceneNode)->Name.toStdString();
			ASSERT_TRUE(eye.isValid()) << name;
			EXPECT_TRUE(eye.data(CSceneTreeModel::DrawsRole).toBool()) << name;
			EXPECT_TRUE(eye.data(CSceneTreeModel::ShownRole).toBool()) << name;
			EXPECT_FALSE(eye.data(Qt::ToolTipRole).toString().contains("unchecked")) << name << ": " << eye.data(Qt::ToolTipRole).toString().toStdString();
		}
		panel->setMeshesOnly(true);
		for (const NLMTLDOC::SDocZone &zone : doc->zones())
			EXPECT_TRUE(model->indexOfNode(zone.SceneNode).isValid()) << doc->sceneNode(zone.SceneNode)->Name.toStdString();
		panel->setMeshesOnly(false);
		// Landscape Zones unchecked: no eye, and the place of the eye says which switch it is
		f.window()->showAction(ShowZones)->trigger();
		for (const NLMTLDOC::SDocZone &zone : doc->zones())
		{
			if (doc->sceneNode(zone.SceneNode)->Helpers != 0)
				continue;
			const QModelIndex eye = eyeOf(zone.SceneNode);
			EXPECT_FALSE(eye.data(CSceneTreeModel::DrawsRole).toBool());
			EXPECT_TRUE(eye.data(Qt::ToolTipRole).toString().contains("Landscape Zones is unchecked")) << eye.data(Qt::ToolTipRole).toString().toStdString();
		}
	}
}

// Ligo Zones of the view filter, with each driver: a brick of the ligo export has the cells of its mask drawn on the ground (the
// edges in light green, no numbers), counted by its entry, picked at its edges as its patch node, and not drawn while the
// category is unchecked; a file of the transition scheme has its nine cells, each with the number of its brick on a disc, and a
// cell the export writes no brick of (a patch it leaves out: renamed as a marker) in red, which no node stands behind
TEST(CUTMtledZones, theLigoCellsAreDrawnPickedAndHiddenWithEachDriver)
{
	const auto edges = [](const NLMTLDOC::CDocument *doc) {
		std::set<std::pair<int, int>> cells;
		for (const NLMTLDOC::SDocLigoCell &cell : doc->ligoCells())
			cells.insert(std::make_pair((int)cell.X, (int)cell.Y));
		uint lines = 0;
		for (const std::pair<int, int> &cell : cells)
			lines += 2 + (cells.count(std::make_pair(cell.first, cell.second + 1)) ? 0 : 1) + (cells.count(std::make_pair(cell.first + 1, cell.second)) ? 0 : 1);
		return lines;
	};
	for (int d = 0; d < ViewportDriverCount; ++d)
	{
		SCOPED_TRACE(driverName((TViewportDriver)d));
		{
			CEditorFixture f((TViewportDriver)d);
			ZONES_SETUP(f, PlainZone);
			CMainWindow *window = f.window();
			CViewportCore &core = window->viewport()->core();
			quint32 patch = 0;
			const quint32 zone = firstZone(f, patch);
			ASSERT_NE(patch, 0u);
			CSceneBinding *scene = f.controller()->scene();
			IEditorScene *editorScene = f.active()->scene();
			const NLMTLDOC::CDocument *doc = f.document();
			ASSERT_FALSE(doc->ligoCells().empty());
			EXPECT_EQ(showBit(ShowZones) | showBit(ShowLigo), editorScene->nodeShowCategories(patch)) << "a patch of a brick is of the landscape and of the ligo cells";
			EXPECT_TRUE(window->showAction(ShowLigo)->text().endsWith("(1)")) << window->showAction(ShowLigo)->text().toStdString();
			NLMISC::CAABBox box;
			ASSERT_TRUE(scene->boundsOfNodes(QVector<quint32>() << zone, box));
			core.frameBox(box);
			f.settle(200);
			const QImage before = f.frame();
			EXPECT_EQ(0u, core.helpersDrawn().Helpers) << "not drawn until the category is checked";
			window->showAction(ShowLigo)->trigger();
			core.frameAll();
			f.settle(200);
			const QImage with = f.frame();
			EXPECT_TRUE(with.save(reviewZonesDir() + QString("/ligo_brick_%1.png").arg(driverName((TViewportDriver)d))));
			EXPECT_EQ(1u, core.helpersDrawn().Helpers);
			EXPECT_EQ(0u, core.helpersDrawn().Icons) << "a mask has no numbers";
			EXPECT_EQ(edges(doc), core.helpersDrawn().Lines);
			EXPECT_FALSE(with == before) << "the cells show";
			// a click on an edge of the first cell selects the patch node
			const NLMTLDOC::SDocLigoCell &cell = doc->ligoCells()[0];
			const NLMISC::CVector onEdge(((float)cell.X + 0.5f) * NLMTLDOC::LigoCellSize, (float)cell.Y * NLMTLDOC::LigoCellSize, cell.Z);
			float x = 0.f, y = 0.f, depth = 0.f;
			ASSERT_TRUE(core.helpers().project(onEdge, x, y, depth));
			ASSERT_TRUE(x >= 0.f && y >= 0.f && x < (float)core.width() && y < (float)core.height()) << x << ", " << y;
			f.controller()->selectNodes(std::vector<quint32>());
			f.settle(100);
			f.frame();
			EXPECT_EQ(HelperViewNodeBase + patch, core.helpers().pick((int)x, (int)y));
			f.controller()->clickView(QPoint((int)x, (int)y));
			ASSERT_EQ(1u, editorScene->selectedNodes().size());
			EXPECT_EQ(patch, editorScene->selectedNodes()[0]);
			// the category unchecked: nothing of it is drawn
			window->showAction(ShowLigo)->trigger();
			f.settle(100);
			f.frame();
			EXPECT_EQ(0u, core.helpersDrawn().Helpers);
		}
		{
			CEditorFixture f((TViewportDriver)d);
			ZONES_SETUP(f, "landscape/ligo/jungle/max/zonetransition-foret-jungle-1.max");
			CMainWindow *window = f.window();
			CViewportCore &core = window->viewport()->core();
			CSceneBinding *scene = f.controller()->scene();
			IEditorScene *editorScene = f.active()->scene();
			NLMTLDOC::CDocument *doc = f.document();
			ASSERT_EQ(9u, doc->ligoCells().size());
			EXPECT_TRUE(window->showAction(ShowLigo)->text().endsWith("(9)")) << window->showAction(ShowLigo)->text().toStdString();
			window->setViewportOptions([&] {
				SViewportOptions options = window->viewportOptions();
				options.Shown = showBit(ShowLigo);
				return options;
			}());
			core.frameAll();
			f.settle(200);
			const QImage nine = f.frame();
			EXPECT_TRUE(nine.save(reviewZonesDir() + QString("/ligo_transition_%1.png").arg(driverName((TViewportDriver)d))));
			EXPECT_EQ(9u, core.helpersDrawn().Helpers) << "a helper for the cells of each brick";
			EXPECT_EQ(9u, core.helpersDrawn().Icons) << "the number of each brick";
			EXPECT_EQ(9u * 4u, core.helpersDrawn().Lines) << "four edges for each cell: a cell of another brick is another helper";

			// a patch the export leaves out: the cell of its brick has no node behind it, and is red
			const quint32 patch = doc->zones()[4].SceneNode;
			const int brick = doc->zones()[4].Name.section('-', -1).toInt();
			QString error;
			QStringList said;
			ASSERT_TRUE(doc->renameSceneNode(patch, "[NELLIGO] marker", &error, &said)) << error.toStdString();
			ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
			f.settle(200);
			const QImage eight = f.frame();
			EXPECT_TRUE(eight.save(reviewZonesDir() + QString("/ligo_transition_one_left_out_%1.png").arg(driverName((TViewportDriver)d))));
			EXPECT_EQ(9u, core.helpersDrawn().Helpers);
			EXPECT_EQ(9u, core.helpersDrawn().Icons) << "the cell no brick stands on has its number";
			EXPECT_FALSE(eight == nine) << "its cell is red now";
			const SViewHelper *unbound = nullptr;
			for (const SViewHelper &h : core.helpers().helpers())
			{
				if (h.ViewNode < UnboundLigoViewNodeBase)
					continue;
				EXPECT_EQ(nullptr, unbound) << "one cell";
				unbound = &h;
			}
			ASSERT_TRUE(unbound);
			ASSERT_EQ(1u, unbound->Cells.size());
			EXPECT_TRUE(unbound->Cells[0].Problem);
			EXPECT_EQ(brick, unbound->Cells[0].Number);
			EXPECT_EQ(0u, editorScene->nodeOfViewNode(unbound->ViewNode));
			// (the patch that is left out has no cells: the number of nodes the entry counts is eight)
			EXPECT_TRUE(window->showAction(ShowLigo)->text().endsWith("(8)")) << window->showAction(ShowLigo)->text().toStdString();
			// a click on its disc selects no node
			float x = 0.f, y = 0.f, depth = 0.f;
			const NLMISC::CVector middle(((float)unbound->Cells[0].X + 0.5f) * NLMTLDOC::LigoCellSize, ((float)unbound->Cells[0].Y + 0.5f) * NLMTLDOC::LigoCellSize,
			    unbound->Cells[0].Z);
			ASSERT_TRUE(core.helpers().project(middle, x, y, depth));
			f.controller()->selectNodes(std::vector<quint32>(1, doc->zones()[0].SceneNode));
			f.settle(100);
			f.frame();
			EXPECT_EQ(unbound->ViewNode, core.helpers().pick((int)x, (int)y));
			f.controller()->clickView(QPoint((int)x, (int)y));
			EXPECT_TRUE(editorScene->selectedNodes().empty());
			(void)scene;
		}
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
	EXPECT_TRUE(doc->zoneBankProblem().contains("found only for a scene in landscape/ligo")) << doc->zoneBankProblem().toStdString();
	bool said = false;
	for (const NLMTLDOC::SProblem &problem : doc->messages())
		said = said || problem.Text.contains("The zones are shown in a check pattern");
	EXPECT_TRUE(said);
	// the window says it: in the Messages tab, a warning about the scene; in the log, a warning; in the status bar, a line that
	// leads to the tab (the error line has nothing of it)
	CMessagesPanel *panel = f.window()->messagesPanel();
	int bank = -1;
	for (int i = 0; i < panel->messages().size(); ++i)
		if (panel->messages()[i].Text.startsWith("The zones are shown in a check pattern"))
			bank = i;
	ASSERT_GE(bank, 0) << panel->countText().toStdString();
	EXPECT_EQ(panel->messages()[bank].Level, ProblemWarning);
	EXPECT_EQ(panel->messages()[bank].subject(), QString("Scene"));
	EXPECT_EQ(panel->scene(), QString("testzone.max"));
	QApplication::processEvents();
	bool logged = false;
	for (const NLQT::CCommandLog::SLine &line : f.window()->logPanel()->lines())
		logged = logged || (line.Type == NLMISC::CLog::NL_LOG_WARNING && line.Plain.contains("Load of testzone.max, warning (Scene): The zones are shown in a check pattern"));
	EXPECT_TRUE(logged);
	EXPECT_TRUE(f.window()->loadMessagesButton()->isVisible());
	EXPECT_TRUE(f.window()->messageText().startsWith("testzone.max open: ")) << f.window()->messageText().toStdString();
	EXPECT_FALSE(f.window()->errorText().contains("check pattern")) << f.window()->errorText().toStdString();
	// (a load that leaves messages does not change the tab shown: the Messages tab says them with its count)
	EXPECT_EQ(f.window()->bottomTabs()->currentIndex(), (int)CMainWindow::BottomMaterials);
	EXPECT_TRUE(f.window()->bottomTabs()->tabText(CMainWindow::BottomMessages).startsWith("Messages (")) << f.window()->bottomTabs()->tabText(CMainWindow::BottomMessages).toStdString();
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

/// The mean brightness of the pixels that are not the background, 0 to 255.
double brightness(const QImage &image, const QColor &background)
{
	double sum = 0.0;
	uint count = 0;
	for (int y = 0; y < image.height(); ++y)
	{
		for (int x = 0; x < image.width(); ++x)
		{
			const QColor c = image.pixelColor(x, y);
			if (std::abs(c.red() - background.red()) + std::abs(c.green() - background.green()) + std::abs(c.blue() - background.blue()) <= 12)
				continue;
			sum += qGray(c.rgb());
			++count;
		}
	}
	return count ? sum / count : 0.0;
}

TEST(CUTMtledZones, theLandscapeTakesTheLightsOfTheView)
{
	CEditorFixture f;
	ZONES_SETUP(f, PlainZone);
	CViewportCore &core = f.window()->viewport()->core();
	CSceneBinding *scene = f.controller()->scene();
	NLMISC::CAABBox box;
	ASSERT_TRUE(scene->boundsOfNodes(QVector<quint32>() << ZoneViewNodeBase, box));
	core.frameBox(box);
	// the Sun of the Scene set alone: the sun of the scene, which the landscape takes (automatic lighting)
	CLightingController *lighting = f.window()->lighting();
	SLighting next = lighting->lighting();
	next.setSetEnabled(LightSetView, false);
	next.setSetEnabled(LightSetFile, false);
	next.setSetEnabled(LightSetScene, false);
	next.find("scene.sun")->Enabled = true;
	next.Ambient = NLMISC::CRGBA(40, 40, 40);
	lighting->setLighting(next);
	f.settle(150);
	const QImage lit = f.frame();
	EXPECT_EQ(core.lightingFrame().SunId, "scene.sun");
	EXPECT_FALSE(core.landscapeStaticLighting());
	const uint relights = core.landscapeRelights();
	EXPECT_GE(relights, 1u);
	// the sun from the other side: the slopes that faced it and those that did not change places
	next.find("scene.sun")->Azimuth += 180.f;
	lighting->setLighting(next);
	f.settle(150);
	const QImage turned = f.frame();
	EXPECT_GT(core.landscapeRelights(), relights);
	EXPECT_GT(differingPixels(lit, turned), lit.width() * lit.height() / 20);
	// no sun, no ambient: the ground is black
	next.find("scene.sun")->Enabled = false;
	next.Ambient = NLMISC::CRGBA::Black;
	lighting->setLighting(next);
	f.settle(150);
	const QImage dark = f.frame();
	const QColor background = lit.pixelColor(0, 0);
	EXPECT_LT(brightness(dark, background), brightness(lit, background) / 2.0);
	// a point light reaches it dynamically, within the landscape's reach of dynamic lights (30 m): the camera light
	// 12 m above the ground, looking down
	NL3D::CLandscape *land = core.landscape();
	ASSERT_TRUE(land);
	const NLMISC::CVector top(box.getCenter().x, box.getCenter().y, box.getMax().z + 50.f);
	const NLMISC::CVector bottom(top.x, top.y, box.getMin().z - 50.f);
	const float t = land->getRayCollision(top, bottom);
	ASSERT_LT(t, 1.f) << "no ground under the centre of the zone";
	const NLMISC::CVector ground = top + (bottom - top) * t;
	NLMISC::CMatrix down;
	down.identity();
	down.setRot(NLMISC::CVector::I, -NLMISC::CVector::K, NLMISC::CVector::J, true);
	down.setPos(ground + NLMISC::CVector(0.f, 0.f, 12.f));
	core.navigation().setMatrix(down);
	core.navigation().setTarget(ground);
	f.settle(150);
	const QImage closeDark = f.frame();
	SLight *camera = next.find("view.camera");
	ASSERT_TRUE(camera);
	camera->Enabled = true;
	camera->AttenuationBegin = 5.f;
	camera->AttenuationEnd = 25.f;
	lighting->setLighting(next);
	f.settle(150);
	const QImage pointLit = f.frame();
	EXPECT_GT(brightness(pointLit, background), brightness(closeDark, background) + 10.0);
	lit.save(reviewZonesDir() + "/lighting_sun.png");
	turned.save(reviewZonesDir() + "/lighting_sun_turned.png");
	pointLit.save(reviewZonesDir() + "/lighting_camera_light.png");
}

/// The lumels of a zone of the view below a value.
uint darkLumels(const CViewportCore &core, uint16 zone, uint8 below)
{
	const std::vector<NL3D::CPatchInfo> *patches = core.landscapeZonePatches(zone);
	uint count = 0;
	if (patches)
		for (const NL3D::CPatchInfo &patch : *patches)
			for (uint8 lumel : patch.Lumels)
				count += lumel < below ? 1 : 0;
	return count;
}

TEST(CUTMtledZones, theLightmapPreviewLightsTheLandscapeWithTheShadowsOfTheMeshes)
{
	CEditorFixture f;
	ZONES_SETUP(f, Village);
	CViewportCore &core = f.window()->viewport()->core();
	CSceneBinding *scene = f.controller()->scene();
	const NLMTLDOC::CDocument *doc = f.document();
	ASSERT_EQ(doc->zones().size(), 1u);
	EXPECT_FALSE(doc->zoneCasters().empty());
	// the export's zone holds no lighting
	EXPECT_EQ(darkLumels(core, 1, 255), 0u);
	NLMISC::CAABBox box;
	ASSERT_TRUE(scene->boundsOfNodes(QVector<quint32>() << ZoneViewNodeBase, box));
	core.frameBox(box);
	CLightingController *lighting = f.window()->lighting();
	SLighting next = lighting->lighting();
	next.setSetEnabled(LightSetView, false);
	next.setSetEnabled(LightSetFile, false);
	next.setSetEnabled(LightSetScene, false);
	next.find("scene.sun")->Enabled = true;
	next.Ambient = NLMISC::CRGBA(60, 60, 60);
	lighting->setLighting(next);
	f.settle(150);
	// the ground alone in the pictures, without the markers of the particle systems over the village
	const SViewportOptions options = f.window()->viewportOptions();
	SViewportOptions ground = options;
	ground.Shown = showBit(ShowZones);
	f.window()->setViewportOptions(ground);
	for (const std::pair<quint32, QString> &node : scene->shownNodes())
		scene->setNodeVisible(node.first, false);
	const QImage dynamic = f.frame();

	CZoneLightPreview *preview = f.controller()->zoneLighting();
	next.Lightmaps = true;
	lighting->setLighting(next);
	ASSERT_TRUE(waitUntil([preview]() { return preview->status().State == "done" || preview->status().State == "failed"; }, 900000))
	    << preview->status().State.toStdString();
	EXPECT_EQ(preview->status().State.toStdString(), "done") << preview->status().Failures.join("; ").toStdString();
	EXPECT_EQ(preview->status().Done, 1u);
	EXPECT_GT(preview->status().Casters, 0u);
	// the textures the shadows of the leaves are cut with are found as the view finds them (without them NeL's
	// stand-in pattern casts the shadows), the twigs' (g_brindille.png) among them, by their names in the texture folders of
	// the build workspace
	const QString missing = preview->status().MissingTextures.join(", ");
	EXPECT_TRUE(preview->status().MissingTextures.isEmpty()) << missing.toStdString();
	EXPECT_FALSE(preview->status().Text.contains("shadow texture(s) not found")) << preview->status().Text.toStdString();
	EXPECT_TRUE(preview->status().Text.contains("This scene alone")) << preview->status().Text.toStdString();
	EXPECT_TRUE(preview->status().Text.contains("material edits made since the scene was opened do not change the shadows")) << preview->status().Text.toStdString();
	printf("landscape lit in %.1f s\n", preview->status().Seconds);
	EXPECT_TRUE(core.landscapeStaticLighting());
	// the shadows of the meshes and of the ground itself: lumels well below full light
	EXPECT_GT(darkLumels(core, 1, 128), 100u);
	f.settle(200);
	const QImage lit = f.frame();
	// (the view keeps its size while the status bar says what is calculated: pictures of two sizes differ in every pixel)
	ASSERT_EQ(dynamic.size(), lit.size());
	// the shadows of the village on its ground, which takes a seventh of the picture: 1,654 of 234,060 pixels measured
	EXPECT_GT(differingPixels(dynamic, lit), dynamic.width() * dynamic.height() / 250);
	f.window()->setViewportOptions(options);
	for (const std::pair<quint32, QString> &node : scene->shownNodes())
		scene->setNodeVisible(node.first, true);
	f.settle(100);
	f.frame().save(reviewZonesDir() + "/lightmaps_village_with_meshes.png");
	dynamic.save(reviewZonesDir() + "/lightmaps_village_off.png");
	lit.save(reviewZonesDir() + "/lightmaps_village_on.png");

	// the meshes' own shadows: the same zone lit without them is lighter under them
	std::vector<uint8> before;
	for (const NL3D::CPatchInfo &patch : *core.landscapeZonePatches(1))
		before.insert(before.end(), patch.Lumels.begin(), patch.Lumels.end());
	int ends = 0;
	QObject::connect(preview, &CZoneLightPreview::finished, [&ends](const QString &) { ++ends; });
	preview->setUseCasters(false);
	next.Lightmaps = false;
	lighting->setLighting(next);
	next.Lightmaps = true;
	lighting->setLighting(next);
	ASSERT_TRUE(waitUntil([&ends]() { return ends > 0; }, 900000));
	std::vector<uint8> bare;
	for (const NL3D::CPatchInfo &patch : *core.landscapeZonePatches(1))
		bare.insert(bare.end(), patch.Lumels.begin(), patch.Lumels.end());
	ASSERT_EQ(bare.size(), before.size());
	size_t shaded = 0;
	for (size_t i = 0; i < before.size(); ++i)
		shaded += before[i] + 20 < bare[i] ? 1 : 0;
	EXPECT_GT(shaded, (size_t)200) << "the meshes cast no shadow of their own on the landscape";
	const QImage noCasters = f.frame();
	// the casters without their textures (the shadows of the leaves cut with NeL's stand-in), for the pictures
	preview->setUseCasters(true);
	preview->setUseCasterTextures(false);
	next.Lightmaps = false;
	lighting->setLighting(next);
	next.Lightmaps = true;
	lighting->setLighting(next);
	ends = 0;
	ASSERT_TRUE(waitUntil([&ends]() { return ends > 0; }, 900000));
	EXPECT_GT(preview->status().MissingTextures.size(), 1) << "the child does not tell the textures it cannot open";
	const QImage standIn = f.frame();
	noCasters.save(reviewZonesDir() + "/lightmaps_village_without_casters.png");
	standIn.save(reviewZonesDir() + "/lightmaps_village_casters_without_textures.png");
	preview->setUseCasterTextures(true);
	next.Lightmaps = false;
	lighting->setLighting(next);
	next.Lightmaps = true;
	lighting->setLighting(next);
	ends = 0;
	ASSERT_TRUE(waitUntil([&ends]() { return ends > 0; }, 900000));

	// the sun moved with Lightmaps on: the zone is lit again with the new direction
	ends = 0;
	next.find("scene.sun")->Azimuth += 120.f;
	lighting->setLighting(next);
	ASSERT_TRUE(waitUntil([&ends]() { return ends > 0; }, 900000));
	EXPECT_EQ(preview->status().State.toStdString(), "done") << preview->status().Failures.join("; ").toStdString();
	std::vector<uint8> after;
	for (const NL3D::CPatchInfo &patch : *core.landscapeZonePatches(1))
		after.insert(after.end(), patch.Lumels.begin(), patch.Lumels.end());
	ASSERT_EQ(before.size(), after.size());
	size_t changed = 0;
	for (size_t i = 0; i < before.size(); ++i)
		changed += before[i] != after[i] ? 1 : 0;
	EXPECT_GT(changed, before.size() / 10) << "the sun moved, the lumels did not follow";

	// off: the zone as the export writes it, lit dynamically
	next.Lightmaps = false;
	lighting->setLighting(next);
	f.settle(200);
	EXPECT_FALSE(core.landscapeStaticLighting());
	EXPECT_EQ(darkLumels(core, 1, 255), 0u);
	EXPECT_EQ(preview->status().State.toStdString(), "off");
}

/// A scene of landscape zones alone has no lightmap receiver, and the Lightmaps switch is there for its zones: the menu entry and the
/// switch of the Lighting panel are enabled, turning it on lights the zones, and the status bar and the panel say the landscape's line
/// without the shapes' "none for this scene"
TEST(CUTMtledZones, theLightmapsSwitchLightsTheZonesOfASceneWithoutLightmapReceivers)
{
	CEditorFixture f;
	ZONES_SETUP(f, PlainZone);
	CViewportCore &core = f.window()->viewport()->core();
	CLightingController *lighting = f.window()->lighting();
	ASSERT_TRUE(lighting->lightmapPreview());
	ASSERT_TRUE(f.document()->zoneBank() != nullptr) << f.document()->zoneBankProblem().toStdString();
	// nothing of the shapes to lightmap, the landscape to light
	QString shapes;
	EXPECT_FALSE(lighting->lightmapPreview()->available(&shapes));
	EXPECT_EQ(shapes.toStdString(), "No material of the model has the LightMap shader.");
	QString landscape;
	EXPECT_TRUE(lighting->zoneLightPreview()->available(&landscape)) << landscape.toStdString();
	QString reason;
	EXPECT_TRUE(lighting->lightmapsAvailable(&reason)) << reason.toStdString();
	QAction *action = f.window()->lightmapsAction();
	EXPECT_TRUE(action->isEnabled()) << action->toolTip().toStdString();
	EXPECT_TRUE(action->toolTip().contains("the landscape zones with their lumels")) << action->toolTip().toStdString();
	f.window()->showLightingPanel();
	QApplication::processEvents();
	CLightingPanel *panel = f.window()->lightingPanel();
	EXPECT_TRUE(panel->lightmapsCheck()->isEnabled()) << panel->lightmapsCheck()->toolTip().toStdString();

	// on, from the menu as a user does: the zones are lit
	CZoneLightPreview *preview = f.controller()->zoneLighting();
	EXPECT_EQ(darkLumels(core, 1, 255), 0u);
	action->trigger();
	EXPECT_TRUE(lighting->lighting().Lightmaps);
	ASSERT_TRUE(waitUntil([preview]() { return preview->status().State == "done" || preview->status().State == "failed"; }, 900000))
	    << preview->status().State.toStdString();
	EXPECT_EQ(preview->status().State.toStdString(), "done") << preview->status().Failures.join("; ").toStdString();
	EXPECT_GE(preview->status().Total, 1u);
	EXPECT_EQ(preview->status().Done, preview->status().Total);
	EXPECT_TRUE(preview->status().Failures.isEmpty()) << preview->status().Failures.join("; ").toStdString();
	EXPECT_TRUE(core.landscapeStaticLighting());
	EXPECT_GT(darkLumels(core, 1, 255), 0u) << "the lumels of the zone are not those of a lighting";
	f.settle(100);
	// the status bar and the panel: the landscape's line, without the shapes' "none for this scene"
	const QString bar = f.window()->statusBar()->currentMessage();
	EXPECT_TRUE(bar.startsWith("Landscape: ")) << bar.toStdString();
	EXPECT_FALSE(f.window()->lightmapStatusLabel()->isVisible()) << "nothing runs";
	EXPECT_FALSE(bar.contains("none for this scene")) << bar.toStdString();
	ASSERT_EQ(panel->noteList()->lines().size(), 1) << panel->noteList()->fullText().toStdString();
	const QString line = panel->noteList()->lines()[0];
	EXPECT_EQ(line, preview->status().Label);
	EXPECT_TRUE(line.startsWith("Landscape: ")) << line.toStdString();
	// (what the status bar said at the end is that line)
	EXPECT_EQ(bar.toStdString(), line.toStdString());
	EXPECT_EQ(panel->noteList()->lineToolTip(0), preview->status().Text);
	// (it went well: in the title bar of the rollout, and no section for it)
	EXPECT_EQ(panel->rollout(CLightingPanel::RolloutLightmaps)->remark(), QString("%1 of %1 lit").arg(preview->status().Total));
	EXPECT_FALSE(panel->infoSplit()->isInfoShown());
	panel->rolloutStack()->widget()->grab().save(reviewZonesDir() + "/lightmaps_zones_alone_panel.png");

	// off again: the zone as the export writes it
	action->trigger();
	f.settle(200);
	EXPECT_FALSE(core.landscapeStaticLighting());
	EXPECT_EQ(preview->status().State.toStdString(), "off");
	EXPECT_TRUE(action->isEnabled());
	f.window()->leftTabs()->setCurrentIndex(0);
}

TEST(CUTMtledZones, orbitingRelightsTheLandscapeOnlyAtRest)
{
	// the default lighting: the View Key, which turns with the camera, is the sun
	CEditorFixture f;
	ZONES_SETUP(f, Yrkanis);
	CViewportCore &core = f.window()->viewport()->core();
	f.window()->lighting()->reset();
	f.settle(100);
	EXPECT_EQ(core.lightingFrame().SunId.compare(0, 5, "view."), 0) << core.lightingFrame().SunId;
	const uint before = core.landscapeRelights();
	NL3D::CNavMouseListener &nav = core.navigation();
	const NLMISC::CMatrix start = nav.getViewMatrix();
	const NLMISC::TTime t0 = NLMISC::CTime::getLocalTime();
	const int steps = 20;
	for (int i = 1; i <= steps; ++i)
	{
		NLMISC::CMatrix turn;
		turn.identity();
		turn.rotateZ((float)NLMISC::Pi / 90.f * (float)i);
		NLMISC::CMatrix view = turn * start;
		nav.setMatrix(view);
		f.frame();
	}
	const double msPerFrame = (double)(NLMISC::CTime::getLocalTime() - t0) / steps;
	printf("orbit of Yrkanis: %d frames, %.1f ms per frame, %u relights of the landscape\n", steps, msPerFrame, core.landscapeRelights() - before);
	EXPECT_EQ(core.landscapeRelights(), before) << "a light that turns with the camera lights the landscape again";
}

TEST(CUTMtledZones, aLandscapeLightingThatCannotStartFailsWithTheReason)
{
	CEditorFixture f;
	ZONES_SETUP(f, PlainZone);
	CZoneLightPreview *preview = f.controller()->zoneLighting();
	preview->setExecutable(f.Project.scratch().filePath("no_such_editor.exe"));
	CLightingController *lighting = f.window()->lighting();
	SLighting next = lighting->lighting();
	next.Lightmaps = true;
	lighting->setLighting(next);
	ASSERT_TRUE(waitUntil([preview]() { return preview->status().State == "failed"; }, 30000)) << preview->status().State.toStdString();
	EXPECT_TRUE(preview->status().Failures.join(" ").contains("The landscape lighting could not start: ")) << preview->status().Failures.join(" ").toStdString();
	// the program is the editor itself, whose place on disk the text does not give
	EXPECT_FALSE(preview->status().Failures.join(" ").contains("no_such_editor")) << preview->status().Failures.join(" ").toStdString();
}

// The reason a zone, or the whole run, failed is a file the child process wrote: its text is read as it is, and a file the
// system does not let the editor open is a failure of its own that gives the path and the system's reason
TEST(CUTMtledZones, aFileOfTheLandscapeLightingThatCannotBeOpenedGivesItsPathAndTheSystemsReason)
{
	CScratchDir scratch;
	ASSERT_TRUE(scratch.isValid());
	const QString readable = scratch.filePath("zone0.error");
	{
		QFile out(readable);
		ASSERT_TRUE(out.open(QIODevice::WriteOnly));
		out.write("the patches of the zone have no neighbour");
	}
	QString text, error;
	EXPECT_TRUE(readZoneLightFile(readable, text, error)) << error.toStdString();
	EXPECT_EQ("the patches of the zone have no neighbour", text.toStdString());

	// a file that is there and cannot be opened: held by a handle that shares nothing, or without the permission to read it
	const QString held = scratch.filePath("zone1.error");
	{
		QFile out(held);
		ASSERT_TRUE(out.open(QIODevice::WriteOnly));
		out.write("x");
	}
#ifdef Q_OS_WIN
	HANDLE handle = CreateFileW(reinterpret_cast<const wchar_t *>(QDir::toNativeSeparators(held).utf16()), GENERIC_READ, 0, nullptr, OPEN_EXISTING,
	    FILE_ATTRIBUTE_NORMAL, nullptr);
	ASSERT_NE(INVALID_HANDLE_VALUE, handle);
#else
	ASSERT_TRUE(QFile::setPermissions(held, QFileDevice::Permissions()));
	if (QFile(held).open(QIODevice::ReadOnly))
		GTEST_SKIP() << "the permissions of a file do not keep this user from reading it";
#endif
	text.clear();
	error.clear();
	const bool read = readZoneLightFile(held, text, error);
#ifdef Q_OS_WIN
	CloseHandle(handle);
#endif
	EXPECT_FALSE(read);
	EXPECT_TRUE(text.isEmpty());
	EXPECT_TRUE(error.startsWith("'" + NLMTLDOC::pathInText(held) + "' cannot be opened (")) << error.toStdString();
	EXPECT_FALSE(error.endsWith("()")) << "the system's reason is given: " << error.toStdString();

	// a file that is not there
	const QString missing = scratch.filePath("zone2.error");
	error.clear();
	EXPECT_FALSE(readZoneLightFile(missing, text, error));
	EXPECT_TRUE(error.startsWith("'" + NLMTLDOC::pathInText(missing) + "' cannot be opened (")) << error.toStdString();
}

/// The tabs under the view for review: the messages of a scene of zones without its tile bank and of the jungle zone with its
/// bank, then the log, in the light and the dark theme
// The zones of the view follow the rename of a patch, without a load: the patch of a brick renamed to the name of a marker
// of the ligo export, which that export leaves out, has no zone in the view any more, and its Export line says so; the
// undo gives the zone back, and the view shows it again
TEST(CUTMtledZones, theZonesOfTheViewFollowTheRenameOfAPatch)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(PlainZone, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(PlainZone, error)) << error.toStdString();
	f.settle(300);
	NLMTLDOC::CDocument *doc = f.document();
	CSceneBinding *view = f.controller()->scene();
	quint32 patch = 0;
	const quint32 zone = firstZone(f, patch);
	ASSERT_NE(0u, patch);
	ASSERT_NE(0u, view->instanceOfNode(zone)) << "the view shows the zone of the brick";
	CNodePage *page = f.window()->nodePage();
	f.window()->setEditPage(CMainWindow::PageNode);
	f.controller()->selectNodes(std::vector<quint32>(1, patch));
	f.settle(200);
	EXPECT_TRUE(page->exportLabel()->text().endsWith("the zone brick 'jungle-1'")) << page->exportLabel()->text().toStdString();

	// (the fixture answers the question of the page with yes)
	ASSERT_TRUE(page->requestRename("[NELLIGO] marker"));
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	f.settle(300);
	EXPECT_TRUE(doc->zones().empty());
	EXPECT_EQ(0u, view->instanceOfNode(zone)) << "the view still shows the zone of a patch the export leaves out";
	EXPECT_TRUE(page->exportLabel()->text().contains("no zone: the export does not take this patch")) << page->exportLabel()->text().toStdString();

	doc->undoStack()->undo();
	ASSERT_TRUE(doc->flushRebuild(&error)) << error.toStdString();
	f.settle(300);
	ASSERT_EQ(1u, doc->zones().size());
	EXPECT_NE(0u, view->instanceOfNode(zone)) << "the view does not show the zone the undo gave back";
	EXPECT_TRUE(page->exportLabel()->text().endsWith("the zone brick 'jungle-1'")) << page->exportLabel()->text().toStdString();
	EXPECT_FALSE(doc->isDirty());
}

TEST(CUTMtledZones, reviewPicturesOfTheMessagesAndTheLog)
{
	const char *files[] = { NoBank, PlainZone };
	for (const char *file : files)
	{
		CEditorFixture f;
		ZONES_SETUP(f, file);
		const QString name = QFileInfo(QString::fromUtf8(file)).completeBaseName();
		CMainWindow *window = f.window();
		window->resize(1280, 800);
		f.settle(100);
		window->showBottomTab(CMainWindow::BottomMessages);
		f.settle(100);
		EXPECT_FALSE(window->messagesPanel()->messages().isEmpty()) << name.toStdString();
		bottomPicture(window).save(reviewZonesDir() + QString("/tabs_messages_%1_light.png").arg(name));
		window->showBottomTab(CMainWindow::BottomConsole);
		// two commands of the editor typed in the console, as a user does
		for (const char *command : { "help sleep", "stohr 3725" })
		{
			window->logPanel()->commandInput()->setText(QString::fromLatin1(command));
			QKeyEvent press(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
			QApplication::sendEvent(window->logPanel()->commandInput(), &press);
		}
		window->logPanel()->commandInput()->setText("displayFil");
		f.settle(100);
		EXPECT_TRUE(window->logPanel()->output()->toPlainText().contains("> stohr 3725"));
		bottomPicture(window).save(reviewZonesDir() + QString("/tabs_log_%1_light.png").arg(name));
		applyTheme(ThemeDark);
		f.settle(100);
		bottomPicture(window).save(reviewZonesDir() + QString("/tabs_log_%1_dark.png").arg(name));
		window->showBottomTab(CMainWindow::BottomMessages);
		f.settle(100);
		bottomPicture(window).save(reviewZonesDir() + QString("/tabs_messages_%1_dark.png").arg(name));
		applyTheme(ThemeSystem);
		window->setBottomPanelShown(false);
		f.settle(100);
		bottomPicture(window).save(reviewZonesDir() + QString("/tabs_closed_%1.png").arg(name));
		window->statusBar()->grab().save(reviewZonesDir() + QString("/tabs_status_bar_%1.png").arg(name));
	}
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
