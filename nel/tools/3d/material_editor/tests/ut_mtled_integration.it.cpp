/**
 * \file ut_mtled_integration.it.cpp
 * \brief The editor end to end on real files: the window, the session of the document model, the
 * probe child, the backends and the view drawing into a hidden window. Generated OBJ and glTF models
 * and the in-repository street.max run everywhere; copies of files of the graphics checkout run with
 * NEL_GRAPHICS_DIR and are skipped without it.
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
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QProcess>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QStatusBar>
#include <QUndoGroup>
#include <QUndoStack>

#include "integration_support.h"
#include "project.h"
#include "review_support.h"
#include "test_events.h"
#include "ui/document_binding.h"
#include "ui/info_split.h"
#include "ui/main_window.h"
#include "ui/material_list_model.h"
#include "ui/material_panel.h"
#include "ui/notice_bar.h"
#include "ui/materials_panel.h"
#include "ui/multi_sub_panel.h"
#include "ui/node_page.h"
#include "ui/note_list.h"
#include "ui/scene_panel.h"
#include "ui/sample_cache.h"
#include "ui/session_controller.h"
#include "viewport/scene_binding.h"
#include "viewport/preview_material.h"
#include "viewport/viewport_widget.h"
#include "widgets/color_selector_dialog.h"
#include "widgets/color_swatch.h"
#include "widgets/map_button.h"
#include "widgets/spinner.h"

#include "doc/document.h"
#include "doc/material_node.h"
#include "doc/probe.h"
#include "doc/session.h"
#include "doc/sidecar.h"

#include <gtest/gtest.h>
#include <iostream>
#include <memory>
#include <nel/misc/file.h>
#include <nel/3d/mesh_base.h>
#include <nel/3d/mesh_base_instance.h>
#include <nel/3d/shape.h>
#include <nel/3d/water_shape.h>
#include <nel/misc/aabbox.h>

#include "../../nel_gltf/nel_sidecar_name.h"

using namespace NLMTL;

namespace {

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

QColor background(CEditorFixture &f)
{
	const NLMISC::CRGBA c = f.window()->viewport()->core().options().Background;
	return QColor(c.R, c.G, c.B);
}

QString street()
{
	return QString(MTLED_REPO_SOURCE) + "nel/samples/3d/cluster_viewer/max/street.max";
}

/// Every material of the shown model is listed in the Materials panel (a sub-material in the group of its
/// Multi/Sub-Object).
void expectEveryMaterialListed(CEditorFixture &f)
{
	NLMTLDOC::CDocument *document = f.document();
	ASSERT_TRUE(document);
	for (NLMTLDOC::TNodeId id : document->nodeIds())
		EXPECT_TRUE(f.window()->materialsPanel()->hasMaterial(id)) << document->node(id)->name().toStdString();
}

} // namespace

// ---------------------------------------------------------------------------------------------
// Opening

TEST(CUTMtledIntegration, opensGeneratedModelsAndTheRepositorySample)
{
	CEditorFixture f;
	const QString obj = f.Project.writeObjModel("props/crate.obj");
	f.Project.writeGltfModel("props/pair.gltf");
	QDir().mkpath(f.Project.file("samples"));
	ASSERT_TRUE(QFile::copy(street(), f.Project.file("samples/street.max")));
	START_OR_FAIL(f);

	// nothing loads before a file is opened
	EXPECT_TRUE(f.app()->documents()->documents().empty());

	OPEN_OR_FAIL(f, "props/crate.obj");
	NLMTLDOC::CDocument *crate = f.document();
	ASSERT_TRUE(crate);
	EXPECT_EQ(crate->kind(), NLMTLDOC::DocumentAssimp);
	expectEveryMaterialListed(f);
	EXPECT_NE(f.material("Wood"), 0u);
	EXPECT_NE(f.material("Stone"), 0u);
	const QImage crateFrame = f.frame();
	ASSERT_FALSE(crateFrame.isNull());
	EXPECT_GT(foregroundPixels(crateFrame, background(f)), 2000) << "the crate is drawn";
	EXPECT_TRUE(f.window()->windowTitle().contains("crate.obj"));

	OPEN_OR_FAIL(f, "props/pair.gltf");
	EXPECT_NE(f.material("Red"), 0u);
	EXPECT_NE(f.material("Blue"), 0u);
	EXPECT_GT(foregroundPixels(f.frame(), background(f)), 2000);
	// one scene: the crate is closed
	EXPECT_EQ(f.app()->documents()->documents().size(), 1u);

	OPEN_OR_FAIL(f, "samples/street.max");
	EXPECT_EQ(f.document()->kind(), NLMTLDOC::DocumentMax);
	EXPECT_FALSE(f.document()->shapes().empty());
	EXPECT_GT(foregroundPixels(f.frame(), background(f)), 2000) << "the street is drawn";
	// a .max file is not saved yet: the action says why
	EXPECT_FALSE(f.window()->saveAction()->isEnabled());
	EXPECT_TRUE(f.window()->saveAction()->toolTip().contains(".max")) << f.window()->saveAction()->toolTip().toStdString();
	saveReview(f.window()->grabWindow(), "integration_street.png");
}

// The results of checking files before they load cannot be kept on disk: the window says so once, in its status bar
// and the log, and the files still open
TEST(CUTMtledIntegration, aProbeCacheThatCannotBeWrittenIsSaid)
{
	CEditorFixture f;
	f.Project.writeObjModel("props/crate.obj");
	f.Project.writeGltfModel("props/pair.gltf");
	// a file where the folder of the cache should be
	const QString blocker = f.Project.scratch().filePath("blocker");
	{
		QFile file(blocker);
		ASSERT_TRUE(file.open(QIODevice::WriteOnly));
		file.write("x");
	}
	f.app()->documents()->setProbeCacheFolder(blocker + "/probe");
	START_OR_FAIL(f);
	EXPECT_TRUE(f.window()->errorText().isEmpty());

	OPEN_OR_FAIL(f, "props/crate.obj");
	const QString said = f.window()->errorText();
	EXPECT_TRUE(said.contains(QDir::toNativeSeparators(blocker + "/probe"))) << said.toStdString();
	EXPECT_TRUE(said.contains("checked again")) << said.toStdString();
	// once: another file that is checked says nothing more
	f.window()->clearError();
	OPEN_OR_FAIL(f, "props/pair.gltf");
	EXPECT_TRUE(f.window()->errorText().isEmpty()) << f.window()->errorText().toStdString();
}

TEST(CUTMtledIntegration, opensCorpusFilesOfEveryKind)
{
	CORPUS_OR_SKIP();
	CEditorFixture f;
	const char *files[] = { NLMTLCORPUS::Building, NLMTLCORPUS::StaticMesh, NLMTLCORPUS::Waterfall, NLMTLCORPUS::Water, NLMTLCORPUS::MultiBitmap };
	for (const char *file : files)
		COPY_OR_FAIL(f, file);
	START_OR_FAIL(f);
	for (const char *file : files)
	{
		SCOPED_TRACE(file);
		OPEN_OR_FAIL(f, file);
		NLMTLDOC::CDocument *document = f.document();
		ASSERT_TRUE(document);
		EXPECT_TRUE(document->isLoaded());
		EXPECT_FALSE(document->shapes().empty());
		expectEveryMaterialListed(f);
		const QImage frame = f.frame();
		EXPECT_GT(foregroundPixels(frame, background(f)), 2000) << "the model is drawn";
		saveReview(frame, QString("integration_view_%1.png").arg(QFileInfo(file).completeBaseName()));
	}
}

// ---------------------------------------------------------------------------------------------
// The project of the file

namespace {

/// A quad facing -Y whose material takes a texture by its bare name (found in a texture folder of the build workspace)
void writeTexturedQuad(const QString &path, const QString &texture)
{
	QDir().mkpath(QFileInfo(path).absolutePath());
	QFile mtl(QFileInfo(path).absolutePath() + "/" + QFileInfo(path).completeBaseName() + ".mtl");
	ASSERT_TRUE(mtl.open(QIODevice::WriteOnly | QIODevice::Truncate));
	mtl.write(QString("newmtl Painted\nKd 1 1 1\nmap_Kd %1\n").arg(texture).toUtf8());
	mtl.close();
	QFile obj(path);
	ASSERT_TRUE(obj.open(QIODevice::WriteOnly | QIODevice::Truncate));
	obj.write(QString("mtllib %1.mtl\no Panel\nv -0.5 0 0\nv 0.5 0 0\nv 0.5 0 1\nv -0.5 0 1\nvt 0 0\nvt 1 0\nvt 1 1\nvt 0 1\nvn 0 -1 0\nusemtl Painted\n"
	                  "f 1/1/1 2/2/1 3/3/1 4/4/1\n")
	        .arg(QFileInfo(path).completeBaseName())
	        .toUtf8());
}

/// The mean colour of the pixels that are not the background
QColor meanForeground(const QImage &image, const QColor &background)
{
	qint64 r = 0, g = 0, b = 0, n = 0;
	for (int y = 0; y < image.height(); ++y)
	{
		for (int x = 0; x < image.width(); ++x)
		{
			const QColor c = image.pixelColor(x, y);
			if (std::abs(c.red() - background.red()) + std::abs(c.green() - background.green()) + std::abs(c.blue() - background.blue()) < 24)
				continue;
			r += c.red();
			g += c.green();
			b += c.blue();
			++n;
		}
	}
	return n ? QColor((int)(r / n), (int)(g / n), (int)(b / n)) : QColor();
}

} // namespace

TEST(CUTMtledIntegration, theProjectFollowsTheOpenedFile)
{
	CEditorFixture f;
	// two projects: the same model, its texture of the same name in a texture folder of each, red in one, blue in
	// the other
	writeTexturedQuad(f.Project.file("props/panel.obj"), "paint.png");
	f.Project.writeTexture("textures/paint.png", QColor(220, 40, 30), QColor(200, 30, 20));
	const QString other = f.Project.scratch().filePath("other");
	QDir().mkpath(other + "/.nel");
	QDir().mkpath(other + "/graphics/textures");
	writeTexturedQuad(other + "/graphics/props/panel.obj", "paint.png");
	const QString lists = QString("/") + CIntegrationProject::TextureWorkspaceProject;
	QDir().mkpath(other + "/leveldesign/workspace" + lists);
	ASSERT_TRUE(QFile::copy(f.Project.workspace() + lists + "/directories.py", other + "/leveldesign/workspace" + lists + "/directories.py"));
	QImage blue(32, 32, QImage::Format_RGB32);
	blue.fill(QColor(30, 50, 220));
	ASSERT_TRUE(blue.save(other + "/graphics/textures/paint.png"));
	// no project stated: none in use until a file is opened
	QString error;
	ASSERT_TRUE(f.start(error, false)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	EXPECT_FALSE(f.window()->project().isValid());

	ASSERT_TRUE(f.open("props/panel.obj", error)) << error.toStdString();
	EXPECT_EQ(CProject::normalisePath(f.window()->project().root()), CProject::normalisePath(f.Project.root()));
	EXPECT_TRUE(f.window()->windowTitle().contains("panel.obj"));
	ASSERT_TRUE(f.controller()->selectMaterial(f.material("Painted")));
	const STextureResolution first = f.target()->resolveTexture("paint.png");
	ASSERT_TRUE(first.ok()) << first.Message.toStdString();
	EXPECT_TRUE(CProject::normalisePath(first.Path).startsWith(CProject::normalisePath(f.Project.graphics()), Qt::CaseInsensitive)) << first.Path.toStdString();
	const QColor red = meanForeground(f.frame(), background(f));
	EXPECT_GT(red.red(), red.blue() + 40) << red.name().toStdString();

	// the file of the other project: the session takes that project as a whole before the file loads
	ASSERT_TRUE(f.openFile(other + "/graphics/props/panel.obj", error)) << error.toStdString();
	EXPECT_EQ(CProject::normalisePath(f.window()->project().root()), CProject::normalisePath(other));
	ASSERT_TRUE(f.controller()->selectMaterial(f.material("Painted")));
	const STextureResolution second = f.target()->resolveTexture("paint.png");
	ASSERT_TRUE(second.ok()) << second.Message.toStdString();
	EXPECT_TRUE(CProject::normalisePath(second.Path).startsWith(CProject::normalisePath(other), Qt::CaseInsensitive)) << second.Path.toStdString();
	const QColor shown = meanForeground(f.frame(), background(f));
	EXPECT_GT(shown.blue(), shown.red() + 40) << "the texture of the second project, not the one of the same name before: " << shown.name().toStdString();
	EXPECT_EQ(f.app()->documents()->documents().size(), 1u);

	// and back: the first project's texture again (nothing of the second stays)
	ASSERT_TRUE(f.open("props/panel.obj", error)) << error.toStdString();
	EXPECT_EQ(CProject::normalisePath(f.window()->project().root()), CProject::normalisePath(f.Project.root()));
	const QColor again = meanForeground(f.frame(), background(f));
	EXPECT_GT(again.red(), again.blue() + 40) << again.name().toStdString();
}

/// The largest scene of the graphics checkout in the window: the time to fill the Scene panel, to select a thousand
/// nodes (the tree, the view's flash, the assignment check), and of the assignment check alone. The file is read
/// where it is (nothing is saved).
TEST(CUTMtledIntegration, timingsOfTheLargestScene)
{
	CORPUS_OR_SKIP();
	if (!getenv("NL_MTLED_SCENE_TIMING"))
		GTEST_SKIP() << "NL_MTLED_SCENE_TIMING is not set";
	const QString file = corpusGraphics() + "/landscape/ligo/desert/max/zonematerial-converted-1_mz_city.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.start(error, false)) << error.toStdString();
	ASSERT_TRUE(f.app()->useStatedProject(CProject::stated(CProject::findRoot(corpusGraphics()), corpusGraphics()), &error)) << error.toStdString();
	f.settings().setHighlightSelection(true);
	f.controller()->scene()->setHighlightEnabled(true);
	QElapsedTimer timer;
	timer.start();
	ASSERT_TRUE(f.openFile(file, error, 300000)) << error.toStdString();
	const qint64 opened = timer.elapsed();
	IEditorScene *scene = f.controller()->activeScene();
	ASSERT_TRUE(scene);
	const std::vector<quint32> ids = scene->nodeIds();

	// the tree made again (as at an open, a revert)
	CScenePanel *panel = f.window()->scenePanel();
	timer.restart();
	panel->setScene(scene, f.active()->materials());
	QApplication::processEvents();
	const qint64 fill = timer.elapsed();
	// a filter, and the whole tree unfolded
	timer.restart();
	panel->setFilter("mz");
	QApplication::processEvents();
	const qint64 filter = timer.elapsed();
	panel->setFilter(QString());
	timer.restart();
	panel->expandAllRows();
	QApplication::processEvents();
	const qint64 unfold = timer.elapsed();

	// a thousand nodes selected: the tree, the flash, the actions
	std::vector<quint32> thousand(ids.begin(), ids.begin() + std::min<size_t>(1000, ids.size()));
	timer.restart();
	f.controller()->selectNodes(thousand);
	QApplication::processEvents();
	const qint64 select = timer.elapsed();
	EXPECT_EQ(scene->selectedNodes().size(), thousand.size());
	// the check of the selection for another material
	NLMTLDOC::CDocument *doc = f.document();
	const std::vector<NLMTLDOC::TNodeId> materials = doc->materialList();
	QString reason;
	timer.restart();
	f.controller()->canAssignToSelection(materials.back(), reason);
	const qint64 check = timer.elapsed();
	std::cout << "SCENE-TIMING window " << QFileInfo(file).fileName().toStdString() << ": " << ids.size() << " nodes, open " << opened << " ms, tree " << fill
	          << " ms, filter " << filter << " ms, unfold " << unfold << " ms, select " << thousand.size() << " nodes " << select << " ms, assignment check of the selection "
	          << check << " ms" << std::endl;
	EXPECT_LT(fill, 2000);
	EXPECT_LT(select, 2000);
}

namespace {

/// What the Materials panel shows of the samples of the open file after they were all drawn.
struct SSampleCensus
{
	int Grids = 0;
	int Groups = 0;
	int Slots = 0;
	int Drawn = 0;
	int Failed = 0;
	int Pending = 0;
	int Problems = 0;
	QStringList Reasons;
};

SSampleCensus sampleCensus(CEditorFixture &f)
{
	SSampleCensus census;
	CMaterialsPanel *materials = f.window()->materialsPanel();
	for (CSampleGridView *grid : materials->grids())
	{
		++census.Grids;
		CMaterialListModel *model = grid->slotModel();
		for (int row = 0; row < model->rowCount(); ++row)
		{
			const QModelIndex index = model->index(row);
			++census.Slots;
			switch (model->data(index, CMaterialListModel::SampleStateRole).toInt())
			{
			case CSampleCache::StateDrawn: ++census.Drawn; break;
			case CSampleCache::StateFailed:
				++census.Failed;
				census.Reasons << model->data(index, Qt::DisplayRole).toString() + ": " + f.controller()->samples()->error(model->materialIdAt(row));
				break;
			default: ++census.Pending; break;
			}
			if (!model->data(index, CMaterialListModel::ReadOnlyRole).toBool() && !model->data(index, CMaterialListModel::ProblemRole).toString().isEmpty())
				++census.Problems;
		}
	}
	census.Groups = materials->findChildren<QFrame *>("multiSubGroup").size();
	return census;
}

/// The Materials panel of the open file made again with no sample drawn, then filled from the event loop as the window
/// does: the time to make the panel, to draw every sample, the longest turn of the event loop spent drawing, the
/// memory of the samples, and a scroll through the whole panel; printed as SAMPLE-TIMING.
SSampleCensus fillThePanel(CEditorFixture &f, const QString &label, const QString &pendingPicture = QString())
{
	CMaterialsPanel *materials = f.window()->materialsPanel();
	CSampleCache *samples = f.controller()->samples();
	materials->setSectionOpen(CMaterialsPanel::SectionNotOnNode, true);
	samples->clear();
	samples->resetLongestTurn();
	const int drawnBefore = samples->drawCount();
	QElapsedTimer timer;
	timer.start();
	materials->refresh();
	const qint64 made = timer.elapsed();
	const int asked = samples->pendingCount();
	// the panel before a sample is drawn: each slot shows that its sample waits
	if (!pendingPicture.isEmpty())
	{
		QWidget *frame = f.window()->findChild<QWidget *>("materialsPanel");
		const QString dir = QString::fromUtf8(MTLED_REVIEW_GUIDE_OUTPUT);
		QDir().mkpath(dir);
		EXPECT_TRUE(frame && frame->grab().toImage().save(dir + "/" + pendingPicture, "PNG"));
	}
	timer.restart();
	while (samples->hasPending() && timer.elapsed() < 600000)
		QApplication::processEvents(QEventLoop::AllEvents, 50);
	const qint64 filled = timer.elapsed();
	const int drawn = samples->drawCount() - drawnBefore;
	// a scroll through the panel, a page at a time, every page painted
	QScrollBar *bar = materials->scrollArea()->verticalScrollBar();
	int pages = 0;
	timer.restart();
	for (int value = 0; value <= bar->maximum(); value += qMax(1, bar->pageStep()))
	{
		bar->setValue(value);
		materials->scrollArea()->viewport()->repaint();
		++pages;
	}
	const qint64 scrolled = timer.elapsed();
	bar->setValue(0);
	const SSampleCensus census = sampleCensus(f);
	std::cout << "SAMPLE-TIMING " << label.toStdString() << ": " << census.Slots << " slots in " << census.Grids << " grids (" << census.Groups
	          << " groups), panel made in " << made << " ms; " << asked << " samples asked, " << drawn << " drawn in " << filled << " ms ("
	          << (drawn > 0 ? filled / drawn : 0) << " ms each), longest turn " << samples->longestTurn() << " ms; " << samples->imageCount() << " images, "
	          << samples->imageBytes() / 1024 << " KiB; " << pages << " pages scrolled in " << scrolled << " ms; drawn " << census.Drawn << ", failed "
	          << census.Failed << ", pending " << census.Pending << ", with a problem " << census.Problems << std::endl;
	for (const QString &reason : census.Reasons)
		std::cout << "  failed " << reason.toStdString() << std::endl;
	EXPECT_FALSE(samples->hasPending()) << "the samples were not all drawn in 10 minutes";
	return census;
}

} // namespace

/// The samples of a building of 88 materials: every slot of the Materials panel drawn from the event loop (the slots
/// shown first, the others after them), none left as a picture that waits, the window answering meanwhile.
TEST(CUTMtledIntegration, theSamplesOfAFileFillThePanel)
{
	CORPUS_OR_SKIP();
	const char *sheriff = "stuff/fyros/decors/constructions/fy_cn_sheriff.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(sheriff, error)) << error.toStdString();
	START_OR_FAIL(f);
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	OPEN_OR_FAIL(f, sheriff);
	const SSampleCensus census = fillThePanel(f, "fy_cn_sheriff.max", "materials_panel_pending_1280x800.png");
	EXPECT_EQ(census.Pending, 0);
	EXPECT_EQ(census.Drawn + census.Failed, census.Slots);
	EXPECT_EQ(census.Failed, 0) << census.Reasons.join("; ").toStdString();
	EXPECT_EQ(f.document()->materialList().size(), 88u);
	EXPECT_LT(f.controller()->samples()->longestTurn(), 1000) << "one turn of the event loop drew for a second";

	// the groups of a building start open; one folded by hand stays folded when the panel is made again, and
	// opens to show a sub-material it alone lists when that is selected
	CMaterialsPanel *materials = f.window()->materialsPanel();
	NLMTLDOC::CDocument *doc = f.document();
	TMaterialId multi = 0, sub = 0;
	for (NLMTLDOC::TNodeId id : doc->materialList())
	{
		if (doc->node(id)->kind() != NLMTLDOC::NodeMultiSub)
			continue;
		for (const NLMTLDOC::SSubSlot &slot : doc->node(id)->subSlots())
		{
			if (slot.Child != 0 && materials->placesOf(slot.Child).size() == 1)
			{
				multi = id;
				sub = slot.Child;
				break;
			}
		}
		if (multi != 0)
			break;
	}
	ASSERT_NE(multi, 0u);
	EXPECT_TRUE(materials->isGroupOpen(multi));
	materials->setGroupOpen(multi, false);
	EXPECT_FALSE(materials->placesOf(sub).first().first->isVisibleTo(materials));
	materials->refresh();
	EXPECT_FALSE(materials->isGroupOpen(multi)) << "folded by hand, kept through a rebuild";
	ASSERT_TRUE(f.controller()->selectMaterial(sub));
	EXPECT_TRUE(materials->isGroupOpen(multi)) << "opened to show the material selected";
	EXPECT_TRUE(materials->placesOf(sub).first().first->isVisibleTo(materials));
}

namespace {

const char *s_GridBuilding = "stuff/fyros/decors/constructions/fy_cn_sheriff.max";

/// The grid on a file of the corpus in the window, as View > Grid shows it on the model framed: the points of the lines
/// near the model that the model does not cover show the lines plainly, and the lines have faded into the background
/// at the end of the grid.
void theGridShowsOnACorpusFile(TViewportDriver driver, const char *file)
{
	CEditorFixture f(driver);
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	if (!f.viewReady())
		GTEST_SKIP() << f.window()->viewport()->problem().toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	CViewportCore &core = f.window()->viewport()->core();
	ASSERT_EQ(core.driverType(), driver);
	f.window()->viewport()->frameAll();
	f.window()->gridAction()->setChecked(false);
	f.settle(100);
	const QImage plain = f.frame();
	f.window()->gridAction()->setChecked(true);
	EXPECT_TRUE(f.window()->viewportOptions().Grid) << "the action is the option";
	f.settle(100);
	const QImage grid = f.frame();
	ASSERT_EQ(plain.size(), grid.size());
	saveReview(grid, QString("grid_%1_%2.png").arg(QFileInfo(file).baseName(), QString::fromLatin1(viewportDriverName(driver))));
	const NLMISC::CRGBA back = f.window()->viewportOptions().Background;
	const QColor background(back.R, back.G, back.B);
	const auto alike = [](const QColor &a, const QColor &b, int tolerance) {
		return std::abs(a.red() - b.red()) <= tolerance && std::abs(a.green() - b.green()) <= tolerance && std::abs(a.blue() - b.blue()) <= tolerance;
	};
	float step = 0.f, half = 0.f;
	NLMISC::CVector centre;
	uint lines = 0;
	core.gridLayout(step, centre, half, lines);
	core.updateFrustum();
	const NLMISC::CMatrix view = core.navigation().getViewMatrix().inverted();
	int probed = 0, shown = 0, edges = 0, faded = 0;
	for (int k = -(int)(lines / 2); k <= (int)(lines / 2); ++k)
	{
		for (float t = -half; t <= half; t += step * 0.5f)
		{
			for (int direction = 0; direction < 2; ++direction)
			{
				const NLMISC::CVector world = direction == 0 ? NLMISC::CVector(centre.x + (float)k * step, centre.y + t, 0.f)
				                                             : NLMISC::CVector(centre.x + t, centre.y + (float)k * step, 0.f);
				const NLMISC::CVector local = view * world;
				if (local.y <= core.frustum().Near)
					continue;
				const NLMISC::CVector p = core.frustum().project(local);
				const int x = (int)(p.x * (float)grid.width()), y = (int)((1.f - p.y) * (float)grid.height());
				if (x < 2 || y < 2 || x >= grid.width() - 2 || y >= grid.height() - 2)
					continue;
				// where the model covers the plane, nothing to see
				if (!alike(plain.pixelColor(x, y), background, 0))
					continue;
				const float fade = core.gridFade((world - centre).norm());
				bool line = false, faint = true;
				for (int dy = -1; dy <= 1; ++dy)
				{
					for (int dx = -1; dx <= 1; ++dx)
					{
						const QColor c = grid.pixelColor(x + dx, y + dy);
						line = line || !alike(c, background, 12);
						faint = faint && alike(c, background, 6);
					}
				}
				if (fade < 0.3f)
				{
					++probed;
					shown += line ? 1 : 0;
				}
				else if (fade > 0.98f)
				{
					++edges;
					faded += faint ? 1 : 0;
				}
			}
		}
	}
	std::cout << "GRID " << viewportDriverName(driver) << " " << QFileInfo(file).fileName().toStdString() << ": step " << step << ", " << lines
	          << " lines; " << shown << " of " << probed << " points near the model show a line, " << faded << " of " << edges << " at the end have faded"
	          << std::endl;
	EXPECT_GT(probed, 40) << "the view shows the grid around the model";
	EXPECT_GT(shown, probed * 9 / 10) << "the lines near the model show plainly against the background";
	EXPECT_GT(faded, edges * 9 / 10) << "the lines fade into the background at the end of the grid";
}

} // namespace

TEST(CUTMtledIntegration, theGridShowsAroundABuildingOpenGl)
{
	CORPUS_OR_SKIP();
	theGridShowsOnACorpusFile(ViewportOpenGl, s_GridBuilding);
}

TEST(CUTMtledIntegration, theGridShowsAroundABuildingOpenGl3)
{
	CORPUS_OR_SKIP();
	theGridShowsOnACorpusFile(ViewportOpenGl3, s_GridBuilding);
}

TEST(CUTMtledIntegration, theGridShowsAroundABuildingDirect3d)
{
	CORPUS_OR_SKIP();
	theGridShowsOnACorpusFile(ViewportDirect3d, s_GridBuilding);
}

TEST(CUTMtledIntegration, theGridShowsUnderACharacterOpenGl)
{
	CORPUS_OR_SKIP();
	theGridShowsOnACorpusFile(ViewportOpenGl, NLMTLCORPUS::Character);
}

TEST(CUTMtledIntegration, theGridShowsUnderACharacterOpenGl3)
{
	CORPUS_OR_SKIP();
	theGridShowsOnACorpusFile(ViewportOpenGl3, NLMTLCORPUS::Character);
}

TEST(CUTMtledIntegration, theGridShowsUnderACharacterDirect3d)
{
	CORPUS_OR_SKIP();
	theGridShowsOnACorpusFile(ViewportDirect3d, NLMTLCORPUS::Character);
}

/// The same for the file of the graphics checkout with the most materials, read where it is.
TEST(CUTMtledIntegration, timingsOfTheSamplesOfTheLargestFile)
{
	CORPUS_OR_SKIP();
	if (!getenv("NL_MTLED_SCENE_TIMING"))
		GTEST_SKIP() << "NL_MTLED_SCENE_TIMING is not set";
	const QString file = corpusGraphics() + "/landscape/ligo/desert/max/zonematerial-converted-1_mz_city.max";
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.start(error, false)) << error.toStdString();
	ASSERT_TRUE(f.app()->useStatedProject(CProject::stated(CProject::findRoot(corpusGraphics()), corpusGraphics()), &error)) << error.toStdString();
	ASSERT_TRUE(f.openFile(file, error, 300000)) << error.toStdString();
	std::cout << "SAMPLE-TIMING " << QFileInfo(file).fileName().toStdString() << ": " << f.document()->materialList().size() << " materials" << std::endl;
	const SSampleCensus census = fillThePanel(f, QFileInfo(file).fileName());
	EXPECT_EQ(census.Pending, 0);
	// a file with this many slots in its groups folds every group at first
	CMaterialsPanel *materials = f.window()->materialsPanel();
	NLMTLDOC::CDocument *doc = f.document();
	int groups = 0, open = 0;
	QFrame *first = nullptr;
	for (NLMTLDOC::TNodeId id : doc->materialList())
	{
		if (QFrame *group = materials->groupOf(id))
		{
			++groups;
			open += materials->isGroupOpen(id) ? 1 : 0;
			if (!first || group->y() < first->y())
				first = group;
		}
	}
	EXPECT_GT(groups, 0);
	EXPECT_EQ(open, 0);
	QWidget *content = materials->findChild<QWidget *>("materialsContent");
	// the picture: the first groups, folded
	ASSERT_TRUE(first);
	materials->scrollArea()->ensureWidgetVisible(first, 0, 0);
	materials->scrollArea()->verticalScrollBar()->setValue(first->mapTo(content, QPoint(0, 0)).y() - 30);
	QApplication::processEvents();
	const QString dir = QString::fromUtf8(MTLED_REVIEW_GUIDE_OUTPUT);
	QDir().mkpath(dir);
	EXPECT_TRUE(f.window()->findChild<QWidget *>("materialsPanel")->grab().toImage().save(dir + "/materials_panel_largest_file.png", "PNG"));
	std::cout << "SAMPLE-TIMING " << QFileInfo(file).fileName().toStdString() << ": " << groups << " groups, all folded; the content is " << content->height()
	          << " pixels high" << std::endl;
	EXPECT_EQ(materials->grids().size(), 2) << "a folded group makes its grid when it is first opened";

	// after an assignment that moves no material between the sections the panel stays as it is
	QElapsedTimer timer;
	timer.start();
	EXPECT_FALSE(materials->refreshUses());
	const qint64 uses = timer.elapsed();
	// a group opened the first time makes its grid
	TMaterialId firstMulti = 0;
	for (NLMTLDOC::TNodeId id : doc->materialList())
	{
		if (materials->groupOf(id) == first)
			firstMulti = id;
	}
	ASSERT_NE(firstMulti, 0u);
	timer.restart();
	materials->setGroupOpen(firstMulti, true);
	QApplication::processEvents();
	const qint64 opened = timer.elapsed();
	EXPECT_EQ(materials->grids().size(), 3);
	// a full rebuild, as at an open or a change of the list
	timer.restart();
	materials->refresh();
	QApplication::processEvents();
	const qint64 rebuilt = timer.elapsed();
	std::cout << "SAMPLE-TIMING " << QFileInfo(file).fileName().toStdString() << ": after an assignment " << uses << " ms (nothing made again), a group opened "
	          << opened << " ms, the panel made again " << rebuilt << " ms" << std::endl;
}

// ---------------------------------------------------------------------------------------------
// The crash file

TEST(CUTMtledIntegration, aFileTheLibrariesStopOnLeavesTheSessionAlive)
{
	CEditorFixture f;
	// the switch of the tests stops the probe child as the libraries do on a file
	f.Project.writeObjModel("props/stopped.obj");
	f.Project.writeObjModel("props/crate.obj");
	START_OR_FAIL(f);
	QString error;
	qputenv(NLMTLDOC::ProbeStopVariable, "1");
	EXPECT_FALSE(f.open("props/stopped.obj", error));
	qunsetenv(NLMTLDOC::ProbeStopVariable);
	const QString path = f.Project.file("props/stopped.obj");
	EXPECT_EQ(f.controller()->sceneState(), CSessionController::SceneFailed);
	EXPECT_EQ(f.controller()->scenePath(), path);
	EXPECT_TRUE(f.controller()->sceneDetail().contains("would stop the editor")) << f.controller()->sceneDetail().toStdString();
	EXPECT_TRUE(f.window()->errorText().contains(QFileInfo(path).fileName())) << f.window()->errorText().toStdString();
	EXPECT_EQ(f.active(), (IEditorDocument *)nullptr);
	// the session goes on: the next model opens
	OPEN_OR_FAIL(f, "props/crate.obj");
	EXPECT_NE(f.material("Wood"), 0u);
}

// ---------------------------------------------------------------------------------------------
// Saving, reverting, the disk, closing

namespace {

void editSelfIllum(CEditorFixture &f, const char *material, float value)
{
	const TMaterialId id = f.material(material);
	ASSERT_TRUE(f.controller()->selectMaterial(id));
	IMaterialEditTarget *target = f.target();
	ASSERT_TRUE(target);
	target->requestEdit(CParamKey(P_pSelfIllumAmount), CParamValue::fromFloat(value), SInteraction::single());
	f.settle(30);
}

NLMISC::CSmartPtr<NL3D::IShape> readShape(const QString &path)
{
	NLMISC::CIFile file;
	if (!file.open(path.toUtf8().constData()))
		return nullptr;
	NL3D::CShapeStream stream;
	stream.serial(file);
	return stream.getShapePointer();
}

} // namespace

TEST(CUTMtledIntegration, savesTheSidecarAndMeshExportReadsIt)
{
	CEditorFixture f;
	const QString model = f.Project.writeObjModel("props/crate.obj");
	const QString sidecar = model + ".nel.gltf";
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, "props/crate.obj");
	editSelfIllum(f, "Wood", 0.35f);
	ASSERT_TRUE(f.window()->saveAction()->isEnabled()) << f.window()->saveAction()->toolTip().toStdString();
	EXPECT_TRUE(f.window()->isWindowModified());
	f.window()->saveAction()->trigger();
	EXPECT_TRUE(QFileInfo::exists(sidecar));
	EXPECT_FALSE(f.active()->isDirty());
	EXPECT_FALSE(f.window()->isWindowModified());
	EXPECT_FALSE(f.window()->saveAction()->isEnabled());
	// undoing past the save makes it dirty again, redoing clean
	f.window()->undoAction()->trigger();
	EXPECT_TRUE(f.active()->isDirty());
	EXPECT_TRUE(f.window()->isWindowModified());
	f.window()->redoAction()->trigger();
	EXPECT_FALSE(f.active()->isDirty());

	// loaded again by another session: the same materials
	{
		NLMTLDOC::CSession other;
		other.setProbing(false);
		QString error;
		ASSERT_TRUE(other.useProject(f.Project.root(), f.Project.graphics(), &error)) << error.toStdString();
		NLMTLDOC::CDocument *again = other.open(model, NLMTLDOC::OpenBlocking, &error);
		ASSERT_TRUE(again && again->isLoaded()) << error.toStdString();
		QString difference;
		EXPECT_TRUE(again->contentEquals(*f.document(), &difference)) << difference.toStdString();
	}
	// closed and opened again in the window: the saved value
	ASSERT_TRUE(f.controller()->closeScene());
	EXPECT_EQ(f.active(), (IEditorDocument *)nullptr);
	OPEN_OR_FAIL(f, "props/crate.obj");
	ASSERT_TRUE(f.controller()->selectMaterial(f.material("Wood")));
	EXPECT_FLOAT_EQ(f.params().pSelfIllumAmount, 0.35f);

#ifdef MTLED_MESH_EXPORT_EXE
	// mesh_export builds the model with the sidecar: the edited material as the editor built it; the
	// one nobody edited (Stone) has no entry and is converted as without the sidecar
	auto exportCrate = [&](const QString &folder, bool withSidecar) -> NLMISC::CSmartPtr<NL3D::IShape> {
		QDir().mkpath(folder);
		QProcess process;
		process.setProcessChannelMode(QProcess::MergedChannels);
		QStringList arguments = QStringList() << "-d" << folder;
		if (withSidecar)
			arguments << "--materials" << sidecar;
		process.start(MTLED_MESH_EXPORT_EXE, arguments << model);
		EXPECT_TRUE(process.waitForFinished(120000));
		EXPECT_EQ(process.exitCode(), 0) << QString::fromUtf8(process.readAll()).toStdString();
		return readShape(folder + "/Crate.shape");
	};
	NLMISC::CSmartPtr<NL3D::IShape> shape = exportCrate(f.Project.scratch().filePath("mesh_export"), true);
	NLMISC::CSmartPtr<NL3D::IShape> plain = exportCrate(f.Project.scratch().filePath("mesh_export_plain"), false);
	NL3D::CMeshBase *mesh = dynamic_cast<NL3D::CMeshBase *>((NL3D::IShape *)shape);
	NL3D::CMeshBase *converted = dynamic_cast<NL3D::CMeshBase *>((NL3D::IShape *)plain);
	ASSERT_TRUE(mesh && converted);
	NLMTLDOC::CDocument *document = f.document();
	const NLMTLDOC::SDocShape *crate = nullptr;
	for (const NLMTLDOC::SDocShape &s : document->shapes())
		if (s.Name == "Crate")
			crate = &s;
	ASSERT_TRUE(crate);
	ASSERT_EQ(crate->Materials.size(), (size_t)mesh->getNbMaterial());
	for (uint m = 0; m < mesh->getNbMaterial(); ++m)
	{
		SCOPED_TRACE(m);
		if (crate->Materials[m] == (NLMTLDOC::TNodeId)f.material("Wood"))
		{
			NL3D::CMaterial built;
			ASSERT_TRUE(document->buildMaterial(crate->Materials[m], NLMTLDOC::TexturesAsExported, built));
			EXPECT_EQ(NLMTLDOC::materialBytes(built), NLMTLDOC::materialBytes(mesh->getMaterial(m)));
		}
		else
		{
			EXPECT_EQ(NLMTLDOC::materialBytes(converted->getMaterial(m)), NLMTLDOC::materialBytes(mesh->getMaterial(m)))
			    << "a material nobody edited exports as before the save";
		}
	}
#endif
}

TEST(CUTMtledIntegration, revertDropsTheEdits)
{
	CEditorFixture f;
	f.Project.writeObjModel("props/crate.obj");
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, "props/crate.obj");
	ASSERT_TRUE(f.controller()->selectMaterial(f.material("Wood")));
	const CMaterialParams loaded = f.params();
	const QImage before = f.frame();
	EXPECT_FALSE(f.window()->revertAction()->isEnabled());
	editSelfIllum(f, "Wood", 0.8f);
	EXPECT_GT(differingPixels(f.frame(), before), 200);
	ASSERT_TRUE(f.window()->revertAction()->isEnabled());
	f.window()->revertAction()->trigger();
	f.settle();
	EXPECT_FALSE(f.active()->isDirty());
	EXPECT_EQ(f.active()->undoStack()->count(), 0);
	ASSERT_TRUE(f.controller()->selectMaterial(f.material("Wood")));
	EXPECT_TRUE(f.params() == loaded);
	EXPECT_EQ(differingPixels(f.frame(), before, 0), 0);
	EXPECT_FALSE(f.window()->revertAction()->isEnabled());
}

TEST(CUTMtledIntegration, aFileChangedOnDiskShowsTheBar)
{
	CEditorFixture f;
	const QString model = f.Project.writeObjModel("props/crate.obj");
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, "props/crate.obj");
	editSelfIllum(f, "Wood", 0.5f);
	EXPECT_FALSE(f.window()->fileNotices()->hasNotice("diskNotice"));
	auto touch = [&model]() {
		QFile file(model);
		if (file.open(QIODevice::Append))
			file.write("# changed by another program\n");
	};
	touch();
	const uint32 drawn = f.window()->viewport()->core().height(), wide = f.window()->viewport()->core().width();
	emit f.window()->windowActivated();
	EXPECT_TRUE(f.window()->fileNotices()->hasNotice("diskNotice"));
	// the view is as much lower as the notice is high, and draws at that size at once
	if (f.viewReady())
	{
		EXPECT_EQ(drawn - (uint32)qRound(f.window()->fileNotices()->height() * f.window()->viewport()->devicePixelRatioF()), f.window()->viewport()->core().height());
		EXPECT_EQ(wide, f.window()->viewport()->core().width());
	}
	// a save does not write over it
	f.window()->saveAction()->trigger();
	EXPECT_TRUE(f.active()->isDirty());
	EXPECT_TRUE(f.window()->errorText().contains("changed on disk")) << f.window()->errorText().toStdString();
	EXPECT_FALSE(QFileInfo::exists(model + ".nel.gltf"));
	// Reload drops the edits and takes the file as it is
	clickAt(f.window()->fileNotices()->row("diskNotice")->button("reloadButton"));
	f.settle();
	EXPECT_FALSE(f.active()->isDirty()) << f.window()->errorText().toStdString();
	{
		QString what;
		EXPECT_FALSE(f.document()->changedOnDisk(&what)) << what.toStdString();
		EXPECT_FALSE(f.active()->isChangedOnDisk());
	}
	EXPECT_FALSE(f.window()->fileNotices()->hasNotice("diskNotice")) << f.window()->errorText().toStdString();
	// Overwrite writes the edits over it
	editSelfIllum(f, "Wood", 0.6f);
	touch();
	emit f.window()->windowActivated();
	ASSERT_TRUE(f.window()->fileNotices()->hasNotice("diskNotice"));
	clickAt(f.window()->fileNotices()->row("diskNotice")->button("overwriteButton"));
	EXPECT_FALSE(f.active()->isDirty());
	EXPECT_FALSE(f.window()->fileNotices()->hasNotice("diskNotice"));
	EXPECT_TRUE(QFileInfo::exists(model + ".nel.gltf"));
}

/// What Overwrite does to the version on disk now, by what the backup beside a .max file holds: the Overwrite button
/// says it in its tooltip in every case, and the notice says it too when the version would be replaced without a copy.
TEST(CUTMtledIntegration, theOverwriteSaysWhatBecomesOfTheVersionOnDisk)
{
	CORPUS_OR_SKIP();
	CEditorFixture f;
	COPY_OR_FAIL(f, NLMTLCORPUS::StaticMesh);
	const QString original = corpusGraphics() + "/" + NLMTLCORPUS::StaticMesh;
	const QString model = f.Project.file(NLMTLCORPUS::StaticMesh);
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, NLMTLCORPUS::StaticMesh);
	const NLMTLDOC::TNodeId id = [&f]() {
		for (const NLMTLDOC::TNodeId n : f.document()->nodeIds())
			if (f.document()->node(n)->kind() == NLMTLDOC::NodeNel && f.document()->canEdit(n))
				return n;
		return NLMTLDOC::NoNode;
	}();
	ASSERT_NE(NLMTLDOC::NoNode, id);
	QString error;
	ASSERT_TRUE(f.document()->setParam(id, CParamKey(P_bTwoSided), CParamValue::fromBool(!f.document()->node(id)->params().bTwoSided), 0, &error))
	    << error.toStdString();
	// another program writes the file
	{
		QFile file(model);
		ASSERT_TRUE(file.open(QIODevice::Append));
		file.write("x");
	}
	CMaterialPanel *panel = f.window()->materialPanel();
	const QString bak = model + ".bak";
	QFile::remove(bak);
	struct SCase
	{
		const char *Backup;
		const char *Said;
		bool OnTheBar;
	};
	const SCase cases[] = {
		{ nullptr, "is copied to the backup 'chutea.max.bak' before it is replaced", false },
		{ "not a max file", "The backup 'chutea.max.bak' is not a complete file", false },
		{ "complete", "The version on disk now is replaced without a copy: the backup 'chutea.max.bak'", true },
	};
	for (const SCase &c : cases)
	{
		SCOPED_TRACE(c.Said);
		QFile::remove(bak);
		if (c.Backup && QByteArray(c.Backup) == "complete")
			ASSERT_TRUE(QFile::copy(original, bak));
		else if (c.Backup)
		{
			QFile file(bak);
			ASSERT_TRUE(file.open(QIODevice::WriteOnly));
			file.write(c.Backup);
		}
		emit f.window()->windowActivated();
		ASSERT_TRUE(f.window()->fileNotices()->hasNotice("diskNotice"));
		EXPECT_TRUE(f.window()->fileNotices()->row("diskNotice")->button("overwriteButton")->toolTip().contains(c.Said)) << f.window()->fileNotices()->row("diskNotice")->button("overwriteButton")->toolTip().toStdString();
		// (the bar says in a few words that no copy is kept, the whole behind it)
		EXPECT_EQ(f.window()->fileNotices()->row("diskNotice")->text()->text().contains("Overwrite keeps no copy of the version on disk."), c.OnTheBar) << f.window()->fileNotices()->row("diskNotice")->text()->text().toStdString();
		EXPECT_EQ(f.window()->fileNotices()->row("diskNotice")->text()->toolTip().contains(c.Said), c.OnTheBar) << f.window()->fileNotices()->row("diskNotice")->text()->toolTip().toStdString();
	}
}

namespace {

/// A file made read-only and writable by a test: it is writable again at the end whatever the test does, so that it can be removed.
class CReadOnlySwitch
{
public:
	explicit CReadOnlySwitch(const QString &path)
	    : m_Path(path)
	    , m_Permissions(QFile::permissions(path) | QFile::WriteOwner | QFile::WriteUser)
	{
	}
	~CReadOnlySwitch() { QFile::setPermissions(m_Path, m_Permissions); }
	bool setReadOnly(bool readOnly)
	{
		return QFile::setPermissions(m_Path, readOnly ? QFile::Permissions(QFile::ReadOwner | QFile::ReadUser | QFile::ReadGroup | QFile::ReadOther) : m_Permissions);
	}

private:
	QString m_Path;
	QFile::Permissions m_Permissions;
};

/// The street of the samples of the repository in a project: a .max file every checkout has.
QString copyStreet(CEditorFixture &f)
{
	const QString path = f.Project.file("max/street.max");
	QDir().mkpath(QFileInfo(path).absolutePath());
	EXPECT_TRUE(QFile::copy(QString::fromUtf8(MTLED_REPO_SOURCE) + "nel/samples/3d/cluster_viewer/max/street.max", path));
	QFile::setPermissions(path, QFile::permissions(path) | QFile::WriteOwner | QFile::WriteUser);
	return path;
}

/// The ids of the notices above the view, each with the letter of its level.
QStringList noticesOf(const CMainWindow *window)
{
	QStringList ids;
	for (const SFileNotice &notice : window->fileNotices()->notices())
		ids << notice.Id + (notice.Level == ProblemError ? ":E" : (notice.Level == ProblemWarning ? ":W" : ":I"));
	return ids;
}

} // namespace

// A file that is read-only on disk is said once, for the whole file: a notice above the view without a button, there with either
// page of the panel at the right and with nothing selected, information as the file takes no edits and nothing can be lost. The
// pages of its materials and nodes have nothing of it, nor do their tabs. Once the file can be written it gives way to the notice
// that offers Reload
TEST(CUTMtledIntegration, aFileReadOnlyOnDiskIsSaidOnceAboveTheView)
{
	CEditorFixture f;
	const QString path = copyStreet(f);
	CReadOnlySwitch file(path);
	ASSERT_TRUE(file.setReadOnly(true));
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, "max/street.max");
	NLMTLDOC::CDocument *doc = f.document();
	ASSERT_TRUE(doc && doc->readOnly());
	CMainWindow *window = f.window();
	TMaterialId nel = 0, standard = 0;
	for (NLMTLDOC::TNodeId id : doc->nodeIds())
	{
		if (doc->node(id)->kind() == NLMTLDOC::NodeNel && !nel)
			nel = id;
		if (doc->node(id)->kind() == NLMTLDOC::NodeStandard && !standard)
			standard = id;
	}
	ASSERT_TRUE(nel || standard);
	const quint32 node = (quint32)doc->sceneNodeIds().front();
	const CMaterialPanel *materialPage = window->materialPanel();
	const CNodePage *nodePage = window->nodePage();
	for (const TMaterialId material : { (TMaterialId)0, nel, standard })
	{
		for (const CMainWindow::TEditPage page : { CMainWindow::PageMaterial, CMainWindow::PageNode })
		{
			SCOPED_TRACE(QString("material %1, page %2").arg(material).arg(page).toStdString());
			f.controller()->selectMaterial(material);
			f.controller()->selectNodes(material ? std::vector<quint32>(1, node) : std::vector<quint32>());
			if (material)
				f.controller()->selectMaterial(material);
			window->setEditPage(page);
			f.settle(100);
			emit window->windowActivated();
			EXPECT_EQ(noticesOf(window), QStringList() << "readOnlyNotice:I");
			EXPECT_TRUE(window->fileNotices()->isVisible());
			const CFileNoticeRow *row = window->fileNotices()->row("readOnlyNotice");
			ASSERT_TRUE(row);
			EXPECT_EQ(row->text()->text().toStdString(), "street.max is read-only on disk: it takes no edits.");
			EXPECT_EQ(row->text()->toolTip(), doc->readOnlyReason());
			EXPECT_TRUE(row->notice().Actions.isEmpty()) << "nothing can be done here";
			// nothing of it on the pages, whichever is shown
			EXPECT_FALSE(materialPage->messageText().contains("read-only on disk")) << materialPage->messageText().toStdString();
			EXPECT_FALSE(materialPage->noteList()->fullText().contains("read-only on disk")) << materialPage->noteList()->fullText().toStdString();
			EXPECT_FALSE(nodePage->messageText().contains("read-only on disk")) << nodePage->messageText().toStdString();
			EXPECT_FALSE(nodePage->noteList()->fullText().contains("read-only on disk")) << nodePage->noteList()->fullText().toStdString();
			// (the controls still say why they are off)
			if (material)
				EXPECT_EQ(f.target()->readOnlyReason(), doc->readOnlyReason());
		}
	}

	// checked out: the notice that offers Reload in its place, and nothing once the file is loaded again
	ASSERT_TRUE(file.setReadOnly(false));
	emit window->windowActivated();
	EXPECT_EQ(noticesOf(window), QStringList() << "diskNotice:W");
	clickAt(window->fileNotices()->row("diskNotice")->button("reloadButton"));
	f.settle();
	ASSERT_TRUE(waitUntil([&f]() { return f.document() && f.document()->isLoaded() && !f.document()->reloading(); }, 120000));
	f.settle(100);
	EXPECT_FALSE(f.document()->readOnly());
	EXPECT_TRUE(noticesOf(window).isEmpty()) << noticesOf(window).join(", ").toStdString();
}

// A file that becomes read-only on disk while it is open still takes edits, and none of them can be saved: information while there
// is nothing to save, a warning while there is, until the file can be written again. A File > Save that fails for it says so
// itself, in the place of the warning
TEST(CUTMtledIntegration, aFileThatBecomesReadOnlyIsAWarningWhileItHasEdits)
{
	CORPUS_OR_SKIP();
	CEditorFixture f;
	COPY_OR_FAIL(f, NLMTLCORPUS::Building);
	const QString path = f.Project.file(NLMTLCORPUS::Building), name = QFileInfo(path).fileName();
	CReadOnlySwitch file(path);
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, NLMTLCORPUS::Building);
	NLMTLDOC::CDocument *doc = f.document();
	CMainWindow *window = f.window();
	TMaterialId material = 0;
	for (NLMTLDOC::TNodeId id : doc->nodeIds())
		if (!material && doc->canEdit(id))
			material = id;
	ASSERT_NE(material, 0u);
	ASSERT_TRUE(f.controller()->selectMaterial(material));
	f.settle(100);
	EXPECT_TRUE(noticesOf(window).isEmpty()) << noticesOf(window).join(", ").toStdString();

	ASSERT_TRUE(file.setReadOnly(true));
	emit window->windowActivated();
	EXPECT_EQ(noticesOf(window), QStringList() << "readOnlyNotice:I");
	const auto words = [window, name]() {
		const CFileNoticeRow *row = window->fileNotices()->row("readOnlyNotice");
		return row ? row->text()->text().replace(name, "<file>").toStdString() : std::string();
	};
	EXPECT_EQ(words(), "<file> is read-only on disk: edits cannot be saved.");
	EXPECT_TRUE(window->fileNotices()->row("readOnlyNotice")->text()->toolTip().contains("Make it writable (check it out), then save."));
	const QColor calm = window->fileNotices()->row("readOnlyNotice")->palette().color(QPalette::Window);

	// an edit: it cannot be saved
	f.target()->requestRename("renamed_here");
	f.settle(100);
	ASSERT_TRUE(f.active()->isDirty());
	EXPECT_EQ(noticesOf(window), QStringList() << "readOnlyNotice:W");
	EXPECT_EQ(words(), "<file> is read-only on disk: its edits cannot be saved.");
	EXPECT_NE(window->fileNotices()->row("readOnlyNotice")->palette().color(QPalette::Window), calm) << "on the amber ground of a warning";
	EXPECT_FALSE(window->materialPanel()->messageText().contains("read-only")) << window->materialPanel()->messageText().toStdString();

	// File > Save: the failure alone, with what can be done; dismissed, the warning is there again
	window->saveAction()->trigger();
	f.settle(100);
	EXPECT_EQ(noticesOf(window), QStringList() << "saveNotice:E");
	EXPECT_EQ(window->fileNotices()->row("saveNotice")->text()->text(), name + " was not saved: it is read-only on disk.");
	EXPECT_TRUE(window->fileNotices()->row("saveNotice")->text()->toolTip().contains("make it writable")) << window->fileNotices()->row("saveNotice")->text()->toolTip().toStdString();
	clickAt(window->fileNotices()->row("saveNotice")->button("dismissSaveButton"));
	EXPECT_EQ(noticesOf(window), QStringList() << "readOnlyNotice:W");

	// undone: nothing to save
	f.active()->undoStack()->undo();
	f.settle(100);
	EXPECT_EQ(noticesOf(window), QStringList() << "readOnlyNotice:I");
	f.active()->undoStack()->redo();
	f.settle(100);

	// writable again: nothing is left to say, and the save goes through without a reload
	ASSERT_TRUE(file.setReadOnly(false));
	emit window->windowActivated();
	EXPECT_TRUE(noticesOf(window).isEmpty()) << noticesOf(window).join(", ").toStdString();
	window->saveAction()->trigger();
	f.settle(100);
	EXPECT_FALSE(f.active()->isDirty()) << window->messageText().toStdString();
	EXPECT_TRUE(noticesOf(window).isEmpty()) << noticesOf(window).join(", ").toStdString();

	// a file changed since only the last look, by a program that never had the focus: a save that fails looks again
	f.target()->requestRename("renamed_again");
	f.settle(100);
	ASSERT_TRUE(file.setReadOnly(true));
	EXPECT_TRUE(noticesOf(window).isEmpty());
	window->saveAction()->trigger();
	f.settle(100);
	EXPECT_EQ(noticesOf(window), QStringList() << "saveNotice:E");
	clickAt(window->fileNotices()->row("saveNotice")->button("dismissSaveButton"));
	EXPECT_EQ(noticesOf(window), QStringList() << "readOnlyNotice:W");
	ASSERT_TRUE(file.setReadOnly(false));
	f.active()->undoStack()->undo();
	f.settle(100);
}

TEST(CUTMtledIntegration, aReadOnlyMaxFileMadeWritableIsReloadedForEditing)
{
	CORPUS_OR_SKIP();
	CEditorFixture f;
	COPY_OR_FAIL(f, NLMTLCORPUS::Building);
	const QString path = f.Project.file(NLMTLCORPUS::Building);
	CReadOnlySwitch file(path);
	ASSERT_TRUE(file.setReadOnly(true));
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, NLMTLCORPUS::Building);
	NLMTLDOC::CDocument *doc = f.document();
	ASSERT_TRUE(doc);
	EXPECT_TRUE(doc->readOnly());
	EXPECT_TRUE(doc->readOnlyReason().contains("read-only on disk")) << doc->readOnlyReason().toStdString();
	TMaterialId nel = 0;
	for (NLMTLDOC::TNodeId id : doc->nodeIds())
		if (doc->node(id)->kind() == NLMTLDOC::NodeNel && nel == 0)
			nel = id;
	ASSERT_NE(nel, 0u);
	EXPECT_FALSE(doc->canEdit(nel));
	ASSERT_TRUE(f.controller()->selectMaterial(nel));
	f.settle();
	// said for the file above the view, and nothing is wrong with the material: no section at the foot of its page, no light on the
	// tab, and its controls say why they are off
	EXPECT_TRUE(f.window()->fileNotices()->hasNotice("readOnlyNotice"));
	EXPECT_EQ(f.window()->materialPanel()->noticeLevel(), ProblemInformation);
	EXPECT_FALSE(f.window()->materialPanel()->infoSplit()->isInfoShown()) << f.window()->materialPanel()->messageText().toStdString();
	EXPECT_EQ(f.target()->readOnlyReason(), doc->readOnlyReason());
	// nothing changed yet: nothing to reload
	emit f.window()->windowActivated();
	EXPECT_FALSE(f.window()->fileNotices()->hasNotice("diskNotice"));
	EXPECT_FALSE(f.active()->isChangedOnDisk());

	// checked out: the window that gets the focus back offers Reload, and nothing to overwrite
	ASSERT_TRUE(file.setReadOnly(false));
	emit f.window()->windowActivated();
	ASSERT_TRUE(f.window()->fileNotices()->hasNotice("diskNotice"));
	EXPECT_TRUE(f.active()->isChangedOnDisk());
	EXPECT_TRUE(f.active()->isWritableAgain());
	EXPECT_TRUE(f.window()->fileNotices()->row("diskNotice")->button("overwriteButton") == nullptr) << "nothing is there to overwrite";
	EXPECT_TRUE(f.window()->revertAction()->isEnabled());
	QString what;
	EXPECT_TRUE(doc->writableAgain(&what));
	EXPECT_FALSE(doc->changedOnDisk()) << "the content is the same";
	clickAt(f.window()->fileNotices()->row("diskNotice")->button("reloadButton"));
	f.settle();
	ASSERT_TRUE(waitUntil([&f]() { return f.document() && f.document()->isLoaded() && !f.document()->reloading(); }, 120000));
	doc = f.document();
	EXPECT_FALSE(doc->readOnly()) << doc->readOnlyReason().toStdString();
	EXPECT_FALSE(f.window()->fileNotices()->hasNotice("diskNotice"));
	EXPECT_FALSE(f.active()->isChangedOnDisk());
	// the materials take edits now
	TMaterialId again = 0;
	for (NLMTLDOC::TNodeId id : doc->nodeIds())
		if (doc->node(id)->kind() == NLMTLDOC::NodeNel && again == 0)
			again = id;
	ASSERT_NE(again, 0u);
	EXPECT_TRUE(doc->canEdit(again));
	ASSERT_TRUE(f.controller()->selectMaterial(again));
	f.settle();
	EXPECT_TRUE(f.target()->readOnlyReason().isEmpty()) << f.target()->readOnlyReason().toStdString();
}

TEST(CUTMtledIntegration, theNameFieldOfTheMaterialPanelRenamesAMaterial)
{
	CORPUS_OR_SKIP();
	CEditorFixture f;
	COPY_OR_FAIL(f, NLMTLCORPUS::Building);
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, NLMTLCORPUS::Building);
	NLMTLDOC::CDocument *doc = f.document();
	TMaterialId nel = 0;
	for (NLMTLDOC::TNodeId id : doc->nodeIds())
		if (doc->node(id)->kind() == NLMTLDOC::NodeNel && doc->canEdit(id) && nel == 0)
			nel = id;
	ASSERT_NE(nel, 0u);
	ASSERT_TRUE(f.controller()->selectMaterial(nel));
	f.settle();
	const QString before = doc->node(nel)->name();
	QLineEdit *name = f.window()->materialPanel()->nameEdit();
	ASSERT_TRUE(name);
	EXPECT_EQ(name->text(), before);
	EXPECT_FALSE(name->isReadOnly()) << name->toolTip().toStdString();
	QUndoStack *stack = f.active()->undoStack();
	const int steps = stack->count();

	// typed and Enter: one undo step, the command of the endpoint's material.rename
	name->setFocus();
	name->selectAll();
	typeText(name, "renamed_here");
	keyClick(name, Qt::Key_Return);
	f.settle();
	EXPECT_EQ(doc->node(nel)->name(), QString("renamed_here"));
	EXPECT_EQ(stack->count(), steps + 1);
	EXPECT_EQ(stack->text(stack->count() - 1), QString("Rename '%1' to 'renamed_here'").arg(before));
	EXPECT_TRUE(f.window()->materialPanel()->title().startsWith("renamed_here")) << f.window()->materialPanel()->title().toStdString();
	EXPECT_TRUE(f.active()->isDirty());
	// the Materials grid shows the new name
	SMaterialEntry entry;
	ASSERT_TRUE(f.active()->materials()->entry(nel, entry));
	EXPECT_EQ(entry.Name, QString("renamed_here"));

	// an empty name is refused: the field shows the name the document kept, the status bar says why
	f.window()->statusBar()->clearMessage();
	name->selectAll();
	keyClick(name, Qt::Key_Delete);
	keyClick(name, Qt::Key_Return);
	f.settle();
	EXPECT_EQ(doc->node(nel)->name(), QString("renamed_here"));
	EXPECT_EQ(name->text(), QString("renamed_here"));
	EXPECT_EQ(stack->count(), steps + 1);
	EXPECT_FALSE(f.window()->statusBar()->currentMessage().isEmpty()) << "the reason of the refusal";
	QString refusal;
	EXPECT_FALSE(doc->rename(nel, QString(), &refusal));
	EXPECT_EQ(f.window()->statusBar()->currentMessage(), refusal) << refusal.toStdString();

	// Esc puts the typed name back, nothing is renamed
	name->selectAll();
	typeText(name, "dropped");
	keyClick(name, Qt::Key_Escape);
	EXPECT_EQ(name->text(), QString("renamed_here"));
	EXPECT_EQ(stack->count(), steps + 1);

	// undo: the name back, in the field too
	f.window()->undoAction()->trigger();
	f.settle();
	EXPECT_EQ(doc->node(nel)->name(), before);
	EXPECT_EQ(name->text(), before);
	EXPECT_FALSE(f.active()->isDirty());
}

TEST(CUTMtledIntegration, messagesOfAMaxFileSayWhatToDo)
{
	CORPUS_OR_SKIP();
	CEditorFixture f;
	COPY_OR_FAIL(f, NLMTLCORPUS::Building);
	COPY_OR_FAIL(f, NLMTLCORPUS::Waterfall);
	START_OR_FAIL(f);

	// an empty map slot of a .max file: no map yet, added in the modelling program for now
	OPEN_OR_FAIL(f, NLMTLCORPUS::Building);
	NLMTLDOC::CDocument *doc = f.document();
	TMaterialId material = 0;
	uint empty = 0;
	for (NLMTLDOC::TNodeId id : doc->nodeIds())
	{
		const NLMTLDOC::CMaterialNode *node = doc->node(id);
		if (node->kind() != NLMTLDOC::NodeNel || !doc->canEdit(id) || material != 0)
			continue;
		for (uint s = 0; s < NumTextureSlots && material == 0; ++s)
		{
			if (node->params().Slots[s].Kind == TexMapNone)
			{
				material = id;
				empty = s;
			}
		}
	}
	ASSERT_NE(material, 0u);
	ASSERT_TRUE(f.controller()->selectMaterial(material));
	f.settle();
	QString reason;
	EXPECT_FALSE(f.target()->canChangeTexture(empty, STextureChange::SetFile, reason));
	EXPECT_TRUE(reason.startsWith(QString("Texture %1 has no map:").arg(empty + 1))) << reason.toStdString();
	EXPECT_TRUE(reason.contains("add a Bitmap to the slot in 3ds Max")) << reason.toStdString();
	EXPECT_EQ(f.rollouts()->mapButton(empty)->toolTip(), reason);
	// a click on its button says so in the status bar (the click as the button sends it: a slot that is switched off
	// leaves its button disabled)
	f.window()->statusBar()->clearMessage();
	emit f.rollouts()->mapButton(empty)->selectRequested();
	f.settle();
	EXPECT_EQ(f.window()->statusBar()->currentMessage(), reason);

	// an animated placement: shown and played, its keys not edited yet; no timeline is promised
	OPEN_OR_FAIL(f, NLMTLCORPUS::Waterfall);
	doc = f.document();
	TMaterialId animated = 0;
	uint slot = 0;
	int coord = -1;
	for (NLMTLDOC::TNodeId id : doc->nodeIds())
	{
		const NLMTLDOC::CMaterialNode *node = doc->node(id);
		for (uint s = 0; s < NumTextureSlots && animated == 0; ++s)
		{
			for (int c = 0; c < (int)NumTexMatCoords && animated == 0; ++c)
			{
				if (node->kind() == NLMTLDOC::NodeNel && !node->params().Slots[s].Tracks[c].Keys.empty())
				{
					animated = id;
					slot = s;
					coord = c;
				}
			}
		}
	}
	ASSERT_NE(animated, 0u);
	ASSERT_TRUE(f.controller()->selectMaterial(animated));
	f.settle();
	QWidget *animatedSpinner = nullptr;
	for (int field = 0; field < (int)NumTexFields && !animatedSpinner; ++field)
	{
		if (texFieldInfo((TTexField)field).TrackCoord == coord)
			animatedSpinner = f.rollouts()->control(CParamKey(textureParam(slot), (TTexField)field));
	}
	ASSERT_TRUE(animatedSpinner);
	EXPECT_FALSE(animatedSpinner->isEnabled());
	EXPECT_TRUE(animatedSpinner->toolTip().contains("is animated in the file")) << animatedSpinner->toolTip().toStdString();
	EXPECT_TRUE(animatedSpinner->toolTip().contains("its keys cannot be edited here")) << animatedSpinner->toolTip().toStdString();
	EXPECT_FALSE(animatedSpinner->toolTip().contains("timeline")) << animatedSpinner->toolTip().toStdString();
}

// The map button of a slot that holds a cube map of a .max file does not say "clear it first" (an emptied slot of a .max
// file takes no map again): the editor does not change a cube map of a .max file, it is changed in the modelling program
TEST(CUTMtledIntegration, aCubeMapOfAMaxFileIsChangedInTheModellingProgram)
{
	CEditorFixture f;
	const QString scene = f.Project.file("max/test_scene.max");
	QDir().mkpath(QFileInfo(scene).path());
	ASSERT_TRUE(QFile::copy(QString(MTLED_REPO_SOURCE) + "nel/tools/3d/pipeline_max/test_scene/test_scene.max", scene));
	QFile(scene).setPermissions(QFile(scene).permissions() | QFileDevice::WriteOwner);
	f.Project.writeConfig();
	OPEN_OR_FAIL(f, "max/test_scene.max");
	NLMTLDOC::CDocument *doc = f.document();
	TMaterialId material = 0;
	uint cube = 0;
	for (NLMTLDOC::TNodeId id : doc->nodeIds())
	{
		const NLMTLDOC::CMaterialNode *node = doc->node(id);
		for (uint s = 0; s < NumTextureSlots && material == 0; ++s)
		{
			if (node->kind() == NLMTLDOC::NodeNel && node->params().Slots[s].Kind == TexMapCube)
			{
				material = id;
				cube = s;
			}
		}
	}
	ASSERT_NE(material, 0u) << "the test scene holds a NeL Material with a cube map";
	ASSERT_TRUE(f.controller()->selectMaterial(material));
	f.settle();
	QString reason;
	EXPECT_FALSE(f.target()->canChangeTexture(cube, STextureChange::SetFile, reason));
	EXPECT_TRUE(reason.contains("does not change a cube map of a .max file")) << reason.toStdString();
	EXPECT_TRUE(reason.contains("in 3ds Max")) << reason.toStdString();
	EXPECT_FALSE(reason.contains("clear it first")) << reason.toStdString();
	f.window()->statusBar()->clearMessage();
	emit f.rollouts()->mapButton(cube)->selectRequested();
	f.settle();
	EXPECT_EQ(f.window()->statusBar()->currentMessage(), reason);
	// nor is it cleared: the menu of the button offers it disabled, with the same reason
	QString clearReason;
	EXPECT_FALSE(f.target()->canChangeTexture(cube, STextureChange::Clear, clearReason));
	EXPECT_EQ(clearReason, reason);
	std::unique_ptr<QMenu> menu(f.rollouts()->mapButton(cube)->createMenu());
	ASSERT_FALSE(menu->actions().isEmpty());
	EXPECT_EQ(menu->actions()[0]->text(), QString("Clear"));
	EXPECT_FALSE(menu->actions()[0]->isEnabled());
	EXPECT_EQ(menu->actions()[0]->toolTip(), reason);
}

TEST(CUTMtledIntegration, theNameFieldSaysWhyAMaterialOfAModelFileIsNotRenamed)
{
	CEditorFixture f;
	f.Project.writeObjModel("props/crate.obj");
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, "props/crate.obj");
	ASSERT_TRUE(f.controller()->selectMaterial(f.material("Wood")));
	f.settle();
	QLineEdit *name = f.window()->materialPanel()->nameEdit();
	EXPECT_EQ(name->text(), QString("Wood"));
	EXPECT_TRUE(name->isReadOnly());
	EXPECT_TRUE(name->toolTip().contains("bound to its sidecar entry by its name")) << name->toolTip().toStdString();
	// typing into it does nothing
	typeText(name, "x");
	keyClick(name, Qt::Key_Return);
	EXPECT_EQ(name->text(), QString("Wood"));
	EXPECT_EQ(f.active()->undoStack()->count(), 0);
}

TEST(CUTMtledIntegration, theUnsavedEditsOfTheSceneAreAskedAboutBeforeItGoes)
{
	CEditorFixture f;
	const QString crate = f.Project.writeObjModel("props/crate.obj");
	const QString pair = f.Project.writeGltfModel("props/pair.gltf");
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, "props/crate.obj");
	editSelfIllum(f, "Wood", 0.3f);

	int asked = 0;
	QStringList files;
	CSessionController::TCloseAnswer answer = CSessionController::CloseCancel;
	f.controller()->setCloseQuestion([&](const QStringList &dirty) {
		++asked;
		files = dirty;
		return answer;
	});
	// another file, Cancel: the scene stays with its edits
	QString error;
	EXPECT_FALSE(f.window()->openFile(pair, error));
	EXPECT_EQ(asked, 1);
	EXPECT_EQ(files, QStringList() << "crate.obj");
	f.settle();
	EXPECT_EQ(f.active()->path(), crate);
	EXPECT_TRUE(f.active()->isDirty());
	// Save: the crate is written, then the other file replaces it
	answer = CSessionController::CloseSaveAll;
	OPEN_OR_FAIL(f, "props/pair.gltf");
	EXPECT_EQ(asked, 2);
	EXPECT_TRUE(QFileInfo::exists(crate + ".nel.gltf"));
	EXPECT_EQ(f.app()->documents()->documents().size(), 1u);
	editSelfIllum(f, "Red", 0.4f);

	// the window closing, Cancel: the window stays, the edits too
	answer = CSessionController::CloseCancel;
	QCloseEvent cancel;
	QApplication::sendEvent(f.window(), &cancel);
	EXPECT_FALSE(cancel.isAccepted());
	EXPECT_EQ(asked, 3);
	EXPECT_EQ(files, QStringList() << "pair.gltf");
	EXPECT_TRUE(f.app()->documents()->anyDirty());
	// Discard: closes without writing
	answer = CSessionController::CloseDiscard;
	QCloseEvent discard;
	QApplication::sendEvent(f.window(), &discard);
	EXPECT_TRUE(discard.isAccepted());
	EXPECT_EQ(asked, 4);
	EXPECT_FALSE(QFileInfo::exists(QString::fromStdString(NLGLTF::nelSidecarPathOf(pair.toStdString()))));
	// Save: written, then it closes
	answer = CSessionController::CloseSaveAll;
	QCloseEvent save;
	QApplication::sendEvent(f.window(), &save);
	EXPECT_TRUE(save.isAccepted());
	EXPECT_EQ(asked, 5);
	EXPECT_TRUE(QFileInfo::exists(QString::fromStdString(NLGLTF::nelSidecarPathOf(pair.toStdString()))));
	EXPECT_FALSE(f.app()->documents()->anyDirty());
	// nothing unsaved: no question
	QCloseEvent clean;
	QApplication::sendEvent(f.window(), &clean);
	EXPECT_TRUE(clean.isAccepted());
	EXPECT_EQ(asked, 5);
}

// ---------------------------------------------------------------------------------------------
// Animation

namespace {

/// The material of the shown model whose texture matrix is exported (animated), 0 when none.
TMaterialId animatedMaterial(CEditorFixture &f)
{
	NLMTLDOC::CDocument *doc = f.document();
	for (NLMTLDOC::TNodeId id : doc->nodeIds())
	{
		const NLMTLDOC::CMaterialNode *node = doc->node(id);
		if (node->kind() == NLMTLDOC::NodeNel && node->params().bExportTextureMatrix)
			return id;
	}
	return 0;
}

/// Frames the view on the shapes that show a material.
void frameMaterial(CEditorFixture &f, TMaterialId id)
{
	CViewportCore &core = f.window()->viewport()->core();
	NLMISC::CAABBox box;
	bool any = false;
	for (const QPair<uint32, uint> &place : f.controller()->scene()->placesOf(id))
	{
		NLMISC::CAABBox local;
		core.shape(place.first)->getAABBox(local);
		const NLMISC::CAABBox world = NLMISC::CAABBox::transformAABBox(core.instance(place.first).getMatrix(), local);
		box = any ? NLMISC::CAABBox::computeAABBoxUnion(box, world) : world;
		any = true;
	}
	if (any)
		core.frameBox(box);
}

} // namespace

TEST(CUTMtledIntegration, theWaterfallTextureMoves)
{
	CORPUS_OR_SKIP();
	CEditorFixture f;
	COPY_OR_FAIL(f, NLMTLCORPUS::Waterfall);
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, NLMTLCORPUS::Waterfall);
	QAction *play = f.window()->playAction();
	ASSERT_TRUE(play->isEnabled()) << play->toolTip().toStdString();
	const TMaterialId waterfall = animatedMaterial(f);
	ASSERT_NE(waterfall, 0u);
	frameMaterial(f, waterfall);
	// the water around it moves with the time of the scene on its own (its waves), and so do the splash at its foot and the
	// spray at its top: out of the picture
	f.window()->showAction(ShowParticles)->trigger();
	ASSERT_EQ(0u, f.window()->viewportOptions().Shown & showBit(ShowParticles));
	CViewportCore &core = f.window()->viewport()->core();
	for (uint32 id : core.instanceIds())
	{
		if (dynamic_cast<NL3D::CWaterShape *>(core.shape(id)))
			core.instance(id).hide();
	}
	CSceneBinding *scene = f.controller()->scene();
	double begin = 0.0, end = 0.0;
	ASSERT_TRUE(scene->animationRange(begin, end));
	ASSERT_GT(end, begin);
	const double length = end - begin;

	// the texture moves between two times; at the loop point it is where it started
	scene->evaluateAnimation(0.0);
	const QImage start = f.frame();
	scene->evaluateAnimation(length * 0.25);
	const QImage quarter = f.frame();
	scene->evaluateAnimation(length * 0.5);
	const QImage half = f.frame();
	EXPECT_GT(differingPixels(start, quarter), 200) << "the texture moved";
	EXPECT_GT(differingPixels(quarter, half), 200) << "and moves on";
	scene->evaluateAnimation(length);
	EXPECT_EQ(differingPixels(f.frame(), start, 0), 0) << "the loop point";
	saveReview(quarter, "integration_waterfall_quarter.png");

	// Play: the frames follow the clock; Stop puts the start back
	play->setChecked(true);
	EXPECT_TRUE(scene->isAnimationPlaying());
	const QImage first = f.frame();
	f.settle(qMax(200, (int)(length * 250.0)));
	EXPECT_GT(differingPixels(first, f.frame()), 200) << "playing moves the texture";
	play->setChecked(false);
	EXPECT_FALSE(scene->isAnimationPlaying());
	const QImage stopped = f.frame();
	EXPECT_EQ(differingPixels(stopped, start, 0), 0) << "stopped at the start";
	saveReview(start, "integration_waterfall_start.png");
	saveReview(stopped, "integration_waterfall_stopped.png");
}

TEST(CUTMtledIntegration, aFlashShowsWhileTheAnimationPlays)
{
	CORPUS_OR_SKIP();
	CEditorFixture f;
	COPY_OR_FAIL(f, NLMTLCORPUS::Waterfall);
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, NLMTLCORPUS::Waterfall);
	const TMaterialId waterfall = animatedMaterial(f);
	ASSERT_NE(waterfall, 0u);
	frameMaterial(f, waterfall);
	CViewportCore &core = f.window()->viewport()->core();
	for (uint32 id : core.instanceIds())
	{
		if (dynamic_cast<NL3D::CWaterShape *>(core.shape(id)))
			core.instance(id).hide();
	}
	// the colour the flash mixes toward its own in the materials of the instances that show the material, as the
	// frame left them (emissive for a lit material, the colour for an unlit one)
	CSceneBinding *scene = f.controller()->scene();
	const QVector<QPair<uint32, uint>> places = scene->placesOf(waterfall);
	ASSERT_FALSE(places.isEmpty());
	const auto shownColour = [&core, &places]() {
		NL3D::CMeshBaseInstance *instance = dynamic_cast<NL3D::CMeshBaseInstance *>(core.instance(places.first().first).getObjectPtr());
		if (!instance || places.first().second >= instance->Materials.size())
			return NLMISC::CRGBA(0, 0, 0, 0);
		const NL3D::CMaterial &material = instance->Materials[places.first().second];
		return material.isLighted() ? material.getEmissive() : material.getColor();
	};
	QAction *play = f.window()->playAction();
	play->setChecked(true);
	ASSERT_TRUE(scene->isAnimationPlaying());
	f.frame();
	f.settle(100);
	f.frame();
	const NLMISC::CRGBA before = shownColour();
	// the animated material of the playing nodes keeps the tint the flash gives it frame after frame (the
	// animation of the nodes it flashes holds still while the flash lasts, else it writes its values over the tint)
	scene->setHighlightEnabled(true);
	scene->flash(waterfall);
	ASSERT_TRUE(scene->isFlashing());
	// the frames drawn in the middle of the flash, where its tint is strongest (it rises and falls as a sine),
	// whatever the speed of the driver: each of them is tinted; a slow frame that leaves the middle is not counted
	const qint64 middleStart = CSceneBinding::FlashDuration / 4, middleEnd = CSceneBinding::FlashDuration * 3 / 4;
	int tinted = 0, middle = 0, frames = 0;
	QElapsedTimer timer;
	timer.start();
	while (scene->isFlashing() && timer.elapsed() < 3000)
	{
		const qint64 drawStart = timer.elapsed();
		f.frame();
		const qint64 drawEnd = timer.elapsed();
		const NLMISC::CRGBA now = shownColour();
		++frames;
		if (drawStart >= middleStart && drawEnd <= middleEnd)
		{
			// toward (255, 170, 40)
			++middle;
			tinted += (int)now.R > (int)before.R + 20 || (int)now.B + 20 < (int)before.B ? 1 : 0;
		}
		waitFor(15);
	}
	EXPECT_FALSE(scene->isFlashing());
	ASSERT_GT(middle, 0) << "no frame of " << frames << " was drawn in the middle of the flash";
	EXPECT_EQ(tinted, middle) << tinted << " of the " << middle << " frames in the middle of the flash kept its tint";
	EXPECT_EQ(shownColour(), before) << "the flash ends with the material's own values";
	// and the animation goes on after it
	ASSERT_TRUE(scene->isAnimationPlaying());
	const QImage after = f.frame();
	f.settle(300);
	EXPECT_GT(differingPixels(after, f.frame()), 200) << "the texture moves again";
	play->setChecked(false);
}

TEST(CUTMtledIntegration, aModelWithoutAnimationCannotPlay)
{
	CEditorFixture f;
	f.Project.writeObjModel("props/crate.obj");
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, "props/crate.obj");
	EXPECT_FALSE(f.window()->playAction()->isEnabled());
	EXPECT_FALSE(f.window()->playAction()->toolTip().isEmpty());
	double begin = 0.0, end = 0.0;
	EXPECT_FALSE(f.controller()->scene()->animationRange(begin, end));
}

// ---------------------------------------------------------------------------------------------
// Water

TEST(CUTMtledIntegration, waterEditsShowInTheView)
{
	CORPUS_OR_SKIP();
	CEditorFixture f;
	COPY_OR_FAIL(f, NLMTLCORPUS::Water);
	START_OR_FAIL(f);
	OPEN_OR_FAIL(f, NLMTLCORPUS::Water);
	NLMTLDOC::CDocument *doc = f.document();
	int waterShape = -1;
	for (size_t s = 0; s < doc->shapes().size() && waterShape < 0; ++s)
		if (doc->waterMaterial((int)s) != NLMTLDOC::NoNode)
			waterShape = (int)s;
	ASSERT_GE(waterShape, 0);
	const TMaterialId material = doc->waterMaterial(waterShape);
	ASSERT_TRUE(f.controller()->selectMaterial(material));
	// the view shows the shape made from the parameters, with the files the path rules find
	CSceneBinding *scene = f.controller()->scene();
	CViewportCore &core = f.window()->viewport()->core();
	const uint32 instance = scene->instanceOfNode((quint32)waterShape + 1);
	ASSERT_NE(instance, 0u);
	NL3D::CWaterShape *shown = dynamic_cast<NL3D::CWaterShape *>(core.shape(instance));
	ASSERT_TRUE(shown);
	EXPECT_NE(shown, (NL3D::IShape *)doc->shapes()[waterShape].Shape) << "a shape of the view's own";
	EXPECT_TRUE(dynamic_cast<CPreviewTextureFile *>(shown->getHeightMap(1)) || dynamic_cast<CPlaceholderTexture *>(shown->getHeightMap(1))
	    || dynamic_cast<CPreviewMultiTexture *>(shown->getHeightMap(1)));
	EXPECT_TRUE(f.target()->problems().filter("cannot show the water").isEmpty()) << f.target()->problems().join("\n").toStdString();

	// the sample shows the environment map of the water, not its stages modulated to black
	{
		SMaterialEntry entry;
		ASSERT_TRUE(f.active()->materials()->entry(material, entry));
		CSampleCache *cache = f.controller()->samples();
		cache->sample(material, entry.Revision, 64);
		cache->flush();
		const QImage sample = cache->sample(material, entry.Revision, 64).convertToFormat(QImage::Format_RGB32);
		ASSERT_FALSE(sample.isNull());
		// the middle of the sphere
		const QColor middle = sample.pixelColor(sample.width() / 2, sample.height() / 2);
		EXPECT_GT(middle.red() + middle.green() + middle.blue(), 60) << "the water's sample is near black";
	}

	// an edit of the bump map's scale reaches the view's shape
	const float before = shown->getHeightMapScale(1).x;
	f.target()->requestEdit(CParamKey(P_fBumpUScale), CParamValue::fromFloat(before * 3.f + 0.5f), SInteraction::single());
	f.settle();
	NL3D::CWaterShape *edited = dynamic_cast<NL3D::CWaterShape *>(core.shape(scene->instanceOfNode((quint32)waterShape + 1)));
	ASSERT_TRUE(edited);
	EXPECT_FLOAT_EQ(edited->getHeightMapScale(1).x, before * 3.f + 0.5f);
	// a required map switched off: no water, and the panel says why
	QString refused;
	QObject::connect(f.target(), &IMaterialEditTarget::editRefused, [&refused](const QString &reason) { refused = reason; });
	f.target()->requestEdit(CParamKey(enableSlotParam(5)), CParamValue::fromBool(false), SInteraction::single());
	f.settle();
	EXPECT_TRUE(refused.isEmpty()) << refused.toStdString();
	EXPECT_FALSE(f.params().Slots[5].Enabled);
	EXPECT_EQ(scene->instanceOfNode((quint32)waterShape + 1), 0u);
	EXPECT_FALSE(f.target()->problems().filter("cannot show the water").isEmpty());
	// undone: the water is back as loaded
	f.window()->undoAction()->trigger();
	f.window()->undoAction()->trigger();
	f.settle();
	edited = dynamic_cast<NL3D::CWaterShape *>(core.shape(scene->instanceOfNode((quint32)waterShape + 1)));
	ASSERT_TRUE(edited);
	EXPECT_FLOAT_EQ(edited->getHeightMapScale(1).x, before);
	saveReview(f.window()->grabWindow(), "integration_water.png");
}
