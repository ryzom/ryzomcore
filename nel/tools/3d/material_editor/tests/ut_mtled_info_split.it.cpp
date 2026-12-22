/**
 * \file ut_mtled_info_split.it.cpp
 * \brief The section under the rollouts of the Material and the Node page (CInfoSplit): the rollouts start right under the name, at
 * the same place for every material and every selection of nodes of the scenes; what there is to say is at the foot of the page, at
 * the height the user gave it, and is not there when there is nothing; the tab of the page has the mark of what is wrong.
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

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QStackedWidget>
#include <QTabBar>
#include <QToolButton>

#include <set>

#include "doc/document.h"
#include "doc/material_node.h"
#include "editor_settings.h"
#include "icons.h"
#include "integration_support.h"
#include "memory_document.h"
#include "test_events.h"
#include "test_tree.h"
#include "ui/info_split.h"
#include "ui/lighting_controller.h"
#include "ui/main_window.h"
#include "ui/material_panel.h"
#include "ui/material_rollouts.h"
#include "ui/node_page.h"
#include "ui/note_list.h"
#include "ui/panel_frame.h"
#include "ui/session_controller.h"
#include "widgets/rollout.h"
#include "widgets/tabbed_panel.h"

namespace {

/// The top of the first rollout a stack shows, in the window; -1 without one.
int firstRolloutTop(NLMTLUI::CRolloutStack *stack, QWidget *window)
{
	for (int i = 0; i < stack->count(); ++i)
	{
		NLMTLUI::CRollout *rollout = stack->rolloutAt(i);
		if (rollout->isVisible())
			return rollout->mapTo(window, QPoint(0, 0)).y();
	}
	return -1;
}

/// The places the first rollout has been seen at, each with what was shown first there.
struct SPlaces
{
	QMap<int, QString> Tops;
	int Shown = 0;

	void add(int top, const QString &what)
	{
		if (top < 0)
			return;
		++Shown;
		if (!Tops.contains(top))
			Tops.insert(top, what);
	}
	std::string text() const
	{
		QStringList lines;
		for (QMap<int, QString>::const_iterator it = Tops.constBegin(); it != Tops.constEnd(); ++it)
			lines << QString("%1 px: %2").arg(it.key()).arg(it.value());
		return lines.join("\n").toStdString();
	}
};

/// Every material of the open scene on the Material page, then its nodes on the Node page: each alone, and with the first of the scene.
void visitAll(CEditorFixture &f, const QString &scene, SPlaces &materials, SPlaces &nodes)
{
	CMainWindow *window = f.window();
	CMaterialPanel *panel = window->materialPanel();
	NLMTLDOC::CDocument *doc = f.document();
	window->setEditPage(CMainWindow::PageMaterial);
	for (NLMTLDOC::TNodeId id : doc->nodeIds())
	{
		f.controller()->selectMaterial(id);
		QApplication::processEvents();
		const NLMTLDOC::CMaterialNode *node = doc->node(id);
		materials.add(firstRolloutTop(panel->rolloutStack(), window),
		    QString("'%1' of %2 (%3)").arg(node->name(), scene, panel->messageText().section('\n', 0, 0).left(120)));
	}
	window->setEditPage(CMainWindow::PageNode);
	CNodePage *page = window->nodePage();
	const std::vector<NLMTLDOC::TSceneNodeId> ids = doc->sceneNodeIds();
	std::set<std::string> seen;
	for (NLMTLDOC::TSceneNodeId id : ids)
	{
		// (each kind of thing the page says of a node once: a scene has hundreds of nodes)
		const NLMTLDOC::SSceneNode *node = doc->sceneNode(id);
		for (const bool two : { false, true })
		{
			if (!seen.insert(QString("%1|%2|%3|%4").arg(two).arg(node->Kind).arg(node->PropKinds).arg(node->Export).toStdString()).second)
				continue;
			std::vector<quint32> selected(1, (quint32)id);
			if (two && id != ids[0])
				selected.insert(selected.begin(), (quint32)ids[0]);
			f.controller()->selectNodes(selected);
			window->setEditPage(CMainWindow::PageNode);
			QApplication::processEvents();
			nodes.add(firstRolloutTop(page->rolloutStack(), window), QString("%1 of %2: %3").arg(page->nameEdit()->text(), scene, page->exportLabel()->text()));
		}
	}
}

} // namespace

#define NEED_CORPUS()               \
	if (corpusGraphics().isEmpty()) \
	GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed"

// The rollouts of the Material page and the property rows of the Node page do not move with what is selected or with what there is
// to say of it: materials with and without notes, in a Multi/Sub-Object, not on a node, Standard, read-only, with a texture not
// found, with Lightmaps on and off, of a .max file and of a model; one node, two, of kinds of their own
TEST(CUTMtledInfoSplit, theRolloutsAreAtOnePlaceForEveryMaterialAndNode)
{
	NEED_CORPUS();
	SPlaces materials, nodes;
	QString error;
	const QString workshop = "stuff/generique/decors/constructions/gen_bt_atelier.max", sheriff = "stuff/fyros/decors/constructions/fy_cn_sheriff.max";
	{
		CEditorFixture f;
		f.Project.writeObjModel("props/crate.obj");
		f.Project.writeGltfModel("props/quads.gltf");
		for (const QString &file : { workshop, QString(NLMTLCORPUS::StaticMesh), QString(NLMTLCORPUS::Building) })
			ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
		ASSERT_TRUE(f.start(error)) << error.toStdString();
		for (const QString &file : { workshop, QString(NLMTLCORPUS::Building), QString("props/crate.obj"), QString("props/quads.gltf") })
		{
			ASSERT_TRUE(f.open(file, error)) << error.toStdString();
			visitAll(f, QFileInfo(file).fileName(), materials, nodes);
		}
		// Lightmaps on: the line of a LightMap material is another
		ASSERT_TRUE(f.open(workshop, error)) << error.toStdString();
		f.window()->lighting()->setLightmaps(true);
		visitAll(f, "the workshop with Lightmaps on", materials, nodes);
		f.window()->lighting()->setLightmaps(false);
		// read-only on disk; and the texture of a material not found
		const QString path = f.Project.file(NLMTLCORPUS::StaticMesh);
		const QFile::Permissions writable = QFile::permissions(path);
		ASSERT_TRUE(QFile::setPermissions(path, QFile::ReadOwner | QFile::ReadUser | QFile::ReadGroup | QFile::ReadOther));
		ASSERT_TRUE(f.open(NLMTLCORPUS::StaticMesh, error)) << error.toStdString();
		EXPECT_FALSE(f.document()->readOnlyReason().isEmpty());
		visitAll(f, "a file read-only on disk", materials, nodes);
		QFile::setPermissions(path, writable | QFile::WriteOwner | QFile::WriteUser);
	}
	{
		CEditorFixture f;
		ASSERT_TRUE(f.start(error, false)) << error.toStdString();
		for (const QString &file : { sheriff, QString("landscape/ligo/jungle/max/zonematerial-jungle-2_waterfall.max"), QString("sfx/3dsmax_projects/aura_divinity_growth.max") })
		{
			ASSERT_TRUE(f.openFile(corpusGraphics() + "/" + file, error)) << error.toStdString();
			visitAll(f, QFileInfo(file).fileName(), materials, nodes);
		}
	}
	std::cout << materials.Shown << " materials, " << nodes.Shown << " selections of nodes" << std::endl;
	EXPECT_GT(materials.Shown, 60);
	EXPECT_GT(nodes.Shown, 30);
	EXPECT_EQ(1, materials.Tops.size()) << "the first rollout of the Material page is at:\n"
	                                    << materials.text();
	EXPECT_EQ(1, nodes.Tops.size()) << "the first rollout of the Node page is at:\n"
	                                << nodes.text();
}

namespace {

/// A window on the demo document of the memory session, its settings in a scratch file.
class CMemoryWindow
{
public:
	explicit CMemoryWindow(const CScratchDir &scratch)
	    : m_Store(scratch.filePath("settings.ini"), QSettings::IniFormat)
	    , m_Settings(&m_Store)
	    , Window(&m_Settings, ViewportOpenGl)
	{
		const QString path = scratch.filePath("project/graphics/characters/fyros/fy_hof_armor.max");
		Document = createDemoDocument(path);
		m_Session.addDocument(Document);
		Window.setSession(&m_Session);
		Window.setProject(CProject::stated(scratch.filePath("project"), QString()));
		Window.resize(1280, 800);
		Window.show();
		QString error;
		EXPECT_TRUE(Window.openFile(path, error)) << error.toStdString();
		processEvents(6);
	}
	~CMemoryWindow() { Window.setSession(nullptr); }

	void select(const char *material)
	{
		Window.controller()->selectMaterial(Document->findMaterial(material));
		Window.setEditPage(CMainWindow::PageMaterial);
		processEvents();
	}
	CInfoSplit *split() { return Window.materialPanel()->infoSplit(); }
	/// The panel at the right with its two pages, and the index of the tab of the Material page.
	NLMTLUI::CTabbedPanel *tabs() const { return Window.findChild<NLMTLUI::CTabbedPanel *>("materialPanel"); }
	int materialTab() const { return tabs()->indexOf("material"); }

private:
	QSettings m_Store;
	CEditorSettings m_Settings;
	CMemorySession m_Session;

public:
	CMainWindow Window;
	CMemoryDocument *Document = nullptr;
};

/// Moves the handle of a split as the user does.
void dragHandle(QSplitter *split, int delta)
{
	QWidget *handle = split->handle(1);
	const QPoint at(handle->width() / 2, handle->height() / 2);
	sendMouse(handle, QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton);
	sendMouse(handle, QEvent::MouseMove, at + QPoint(0, delta), Qt::NoButton, Qt::LeftButton);
	sendMouse(handle, QEvent::MouseButtonRelease, at + QPoint(0, delta), Qt::LeftButton, Qt::NoButton);
	processEvents();
}

} // namespace

// The section is at the foot of the page while there is something to say of the material, and the rollouts have the whole height
// when there is nothing; the height the user gives it is there again for the next material with a note, after a low window, and in
// the next window; Reset Layout forgets it
TEST(CUTMtledInfoSplit, theSectionHidesWithNothingToSayAndKeepsItsHeight)
{
	CScratchDir scratch;
	makeTestProject(scratch);
	int height = 0;
	{
		CMemoryWindow w(scratch);
		w.Document->setLeveledProblems(w.Document->findMaterial("stone_wall"), QStringList() << "The texture 'a.tga' is not found.", QVector<int>() << ProblemError);
		w.select("stone_wall");
		CInfoSplit *split = w.split();
		CMaterialPanel *panel = w.Window.materialPanel();
		ASSERT_TRUE(split->isInfoShown());
		// under the rollouts, down to the foot of the page
		EXPECT_EQ(panel->rolloutStack()->geometry().bottom() + 1 + split->handleWidth(), split->info()->y());
		EXPECT_EQ(split->height(), split->info()->y() + split->info()->height());
		EXPECT_TRUE(split->info()->isAncestorOf(panel->noteList()));
		EXPECT_TRUE(split->info()->isAncestorOf(panel->useLabel()));
		EXPECT_TRUE(split->info()->isAncestorOf(panel->convertButton()));
		EXPECT_TRUE(split->info()->isAncestorOf(panel->storageSelector()));
		EXPECT_EQ(0, split->infoHeight()) << "nobody gave it a height";
		// nothing between the name and the rollouts
		const int under = panel->nameEdit()->mapTo(panel, QPoint(0, panel->nameEdit()->height())).y();
		EXPECT_LE(split->y() - under, 6);
		const int top = firstRolloutTop(panel->rolloutStack(), &w.Window);

		dragHandle(split, -60);
		height = split->info()->height();
		EXPECT_EQ(height, split->infoHeight());
		EXPECT_EQ(top, firstRolloutTop(panel->rolloutStack(), &w.Window));

		// a material with nothing to say: where it is used is in the tooltip of its name
		w.Document->setLeveledProblems(w.Document->findMaterial("glass"), QStringList(), QVector<int>());
		w.select("glass");
		ASSERT_TRUE(panel->noteList()->notes().isEmpty()) << panel->messageText().toStdString();
		EXPECT_FALSE(split->isInfoShown());
		EXPECT_EQ(split->height(), panel->rolloutStack()->height());
		EXPECT_EQ(top, firstRolloutTop(panel->rolloutStack(), &w.Window));
		if (!panel->useLabel()->text().isEmpty())
			EXPECT_TRUE(panel->nameEdit()->toolTip().startsWith(panel->useLabel()->text())) << panel->nameEdit()->toolTip().toStdString();
		w.select("stone_wall");
		EXPECT_TRUE(split->isInfoShown());
		EXPECT_EQ(height, split->info()->height());

		// a higher window gives its height to the rollouts; a low one takes of the section what it must, and gives it back
		w.Window.resize(1280, 1000);
		processEvents();
		EXPECT_EQ(height, split->info()->height());
		w.Window.resize(1280, 420);
		processEvents();
		EXPECT_GE(panel->rolloutStack()->height(), 100);
		w.Window.resize(1280, 800);
		processEvents();
		EXPECT_EQ(height, split->info()->height());
		w.Window.close();
	}
	{
		CMemoryWindow w(scratch);
		w.Document->setLeveledProblems(w.Document->findMaterial("stone_wall"), QStringList() << "The texture 'a.tga' is not found.", QVector<int>() << ProblemError);
		w.select("stone_wall");
		EXPECT_EQ(height, w.split()->info()->height()) << "the height of the last window";
		w.Window.resetLayout();
		processEvents();
		EXPECT_EQ(0, w.split()->infoHeight());
		EXPECT_LT(w.split()->info()->height(), height);
		w.Window.close();
	}
}

// More than the section holds scrolls in the section: the rollouts keep their own place and scroll bar
TEST(CUTMtledInfoSplit, theSectionScrollsByItself)
{
	CScratchDir scratch;
	makeTestProject(scratch);
	CMemoryWindow w(scratch);
	QStringList problems;
	QVector<int> levels;
	for (int i = 1; i <= 4; ++i)
	{
		problems << QString("Problem %1 of the material, in a sentence that says what is wrong and what to do about it.").arg(i);
		levels << ProblemError;
	}
	w.Document->setLeveledProblems(w.Document->findMaterial("stone_wall"), problems, levels);
	w.select("stone_wall");
	CNoteList *notes = w.Window.materialPanel()->noteList();
	ASSERT_TRUE(notes->hasDetails());
	const int top = firstRolloutTop(w.Window.materialPanel()->rolloutStack(), &w.Window);
	const int height = w.split()->info()->height();
	notes->detailsButton()->click();
	processEvents();
	EXPECT_TRUE(notes->detailsBox()->isVisible());
	EXPECT_EQ(height, w.split()->info()->height()) << "the details open inside the section";
	EXPECT_GT(w.split()->infoScroll()->verticalScrollBar()->maximum(), 0);
	EXPECT_EQ(0, w.split()->infoScroll()->horizontalScrollBar()->maximum());
	EXPECT_EQ(top, firstRolloutTop(w.Window.materialPanel()->rolloutStack(), &w.Window));
	for (const QString &problem : problems)
		EXPECT_TRUE(notes->detailsBox()->toPlainText().contains(problem));
	w.Window.close();
}

// What is wrong is seen from the edge of the window: the icon of the tab of the page has a light of the most serious level, also
// while the other page is shown; none for information. The tab keeps its size
TEST(CUTMtledInfoSplit, theTabHasTheMarkOfWhatIsWrong)
{
	CScratchDir scratch;
	makeTestProject(scratch);
	CMemoryWindow w(scratch);
	// (a material without a texture: nothing else is wrong with it)
	const TMaterialId roof = w.Document->findMaterial("roof_tiles");
	QTabBar *tabs = w.Window.findChild<QTabBar *>("editTabs");
	ASSERT_TRUE(tabs);
	const auto picture = [&w]() { return w.tabs()->tabIcon(w.materialTab()).pixmap(QSize(16, 16), 1.0).toImage().convertToFormat(QImage::Format_ARGB32); };
	const QImage plain = Icons::tabMaterial().pixmap(QSize(16, 16), 1.0).toImage().convertToFormat(QImage::Format_ARGB32);
	const QRect tab = tabs->tabRect(w.materialTab());
	const struct
	{
		TProblemLevel Level;
		bool Red, Amber;
	} cases[] = { { ProblemInformation, false, false }, { ProblemWarning, false, true }, { ProblemError, true, false }, { ProblemInformation, false, false } };
	QImage marks[2];
	for (const auto &c : cases)
	{
		SCOPED_TRACE(c.Level);
		w.Document->setLeveledProblems(roof, QStringList() << "Something of the material.", QVector<int>() << c.Level);
		w.select("glass");
		w.select("roof_tiles");
		EXPECT_EQ(c.Level, w.Window.materialPanel()->noticeLevel());
		EXPECT_EQ(!c.Red && !c.Amber, picture() == plain);
		EXPECT_EQ(tab, tabs->tabRect(w.materialTab()));
		if (c.Red || c.Amber)
		{
			marks[c.Red ? 1 : 0] = picture();
			// (the light is in the lower right corner)
			const QColor light = picture().pixelColor(12, 12);
			EXPECT_GT(light.red(), light.blue() + 40) << light.name().toStdString();
			// parted from the picture under it, which may be of its colour
			EXPECT_GT(qAlpha(plain.pixel(6, 11)), 200);
			EXPECT_LT(qAlpha(picture().pixel(6, 11)), 60);
		}
		// the other page shown: the mark stays on the tab
		w.Window.setEditPage(CMainWindow::PageNode);
		processEvents();
		EXPECT_EQ(!c.Red && !c.Amber, picture() == plain);
	}
	EXPECT_NE(marks[0], marks[1]) << "an error and a warning have marks of their own";
	w.Window.close();
}

// How the view shows a LightMap material is said of every one of them and opens the section for none alone: it would come and go
// between the sub-materials of a building. The tooltip of the name has it, also when Lightmaps is switched
TEST(CUTMtledInfoSplit, howALightMapMaterialIsShownOpensNoSection)
{
	NEED_CORPUS();
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.start(error, false)) << error.toStdString();
	ASSERT_TRUE(f.openFile(corpusGraphics() + "/stuff/fyros/decors/constructions/fy_cn_sheriff.max", error)) << error.toStdString();
	NLMTLDOC::CDocument *doc = f.document();
	CMaterialPanel *panel = f.window()->materialPanel();
	int alone = 0, others = 0;
	TMaterialId shown = 0;
	for (NLMTLDOC::TNodeId id : doc->nodeIds())
	{
		const NLMTLDOC::CMaterialNode *node = doc->node(id);
		if (node->kind() != NLMTLDOC::NodeNel || node->params().iShaderType != NLMTL::ShaderLightMap)
			continue;
		f.controller()->selectMaterial(id);
		const QVector<SNote> notes = panel->noteList()->notes();
		ASSERT_FALSE(notes.isEmpty());
		EXPECT_EQ("Shown without lightmaps: Lightmaps is off", notes.last().Label.toStdString());
		EXPECT_TRUE(panel->nameEdit()->toolTip().contains("Shown without lightmaps: Lightmaps is off")) << panel->nameEdit()->toolTip().toStdString();
		EXPECT_EQ(notes.size() > 1, panel->infoSplit()->isInfoShown()) << node->name().toStdString() << ": " << panel->messageText().toStdString();
		(notes.size() > 1 ? others : alone) += 1;
		shown = notes.size() == 1 ? (TMaterialId)id : shown;
	}
	EXPECT_GT(alone, 5);
	EXPECT_GT(others, 0) << "a missing texture of one of them opens it";
	ASSERT_TRUE(shown);
	f.controller()->selectMaterial(shown);
	f.window()->lighting()->setLightmaps(true);
	EXPECT_TRUE(waitUntil([panel]() { return panel->nameEdit()->toolTip().contains("Shown with its lightmaps"); }, 60000)) << panel->nameEdit()->toolTip().toStdString();
	EXPECT_FALSE(panel->infoSplit()->isInfoShown());
	f.window()->lighting()->setLightmaps(false);
}

// A save that went well leaves nothing on the page: the backup it wrote is no matter of the material. What it did not write is a
// warning there
TEST(CUTMtledInfoSplit, aSaveThatWentWellLeavesNoNote)
{
	NEED_CORPUS();
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.Project.copyCorpusFile(NLMTLCORPUS::Building, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	ASSERT_TRUE(f.open(NLMTLCORPUS::Building, error)) << error.toStdString();
	NLMTLDOC::CDocument *doc = f.document();
	TMaterialId nel = 0;
	for (NLMTLDOC::TNodeId id : doc->nodeIds())
		nel = nel == 0 && doc->node(id)->kind() == NLMTLDOC::NodeNel ? (TMaterialId)id : nel;
	ASSERT_TRUE(nel);
	f.controller()->selectMaterial(nel);
	CMaterialPanel *panel = f.window()->materialPanel();
	const QStringList before = panel->noteList()->lines();
	f.target()->requestEdit(NLMTL::CParamKey(NLMTL::P_bTwoSided), NLMTL::CParamValue::fromBool(!f.target()->params().bTwoSided), SInteraction::single());
	f.window()->saveAction()->trigger();
	EXPECT_FALSE(doc->isDirty()) << f.window()->errorText().toStdString();
	EXPECT_EQ(1, doc->saveFileNotes().size()) << doc->saveNotes().join("; ").toStdString();
	EXPECT_TRUE(QFileInfo::exists(f.Project.file(NLMTLCORPUS::Building) + ".bak"));
	EXPECT_EQ(before, panel->noteList()->lines()) << panel->messageText().toStdString();
	EXPECT_FALSE(panel->messageText().contains("Last save")) << panel->messageText().toStdString();
	EXPECT_TRUE(f.window()->errorText().isEmpty()) << f.window()->errorText().toStdString();
	// a line that needs attention
	panel->setSaveNotes(QStringList("The material 'x' was not written."));
	EXPECT_EQ(QString("Last save: The material 'x' was not written."), panel->noteList()->lines()[0]);
	EXPECT_EQ(ProblemWarning, panel->noteList()->lineLevel(0));
}

// The Node page in the same way: the property rows right under the name; what the export makes of the nodes, their class, the notes
// and the stored properties without an effect at the foot; a rollout that is read on a part of the nodes says so in its title bar and
// not in a row that moves the others
TEST(CUTMtledInfoSplit, theNodePageHasItsRowsUnderTheNameToo)
{
	NEED_CORPUS();
	CEditorFixture f;
	QString error;
	ASSERT_TRUE(f.start(error, false)) << error.toStdString();
	ASSERT_TRUE(f.openFile(corpusGraphics() + "/stuff/fyros/decors/constructions/fy_cn_sheriff.max", error)) << error.toStdString();
	CMainWindow *window = f.window();
	CNodePage *page = window->nodePage();
	NLMTLDOC::CDocument *doc = f.document();
	quint32 mesh = 0, light = 0;
	for (NLMTLDOC::TSceneNodeId id : doc->sceneNodeIds())
	{
		mesh = mesh == 0 && doc->sceneNode(id)->Kind == NLMTLDOC::SceneNodeMesh ? (quint32)id : mesh;
		light = light == 0 && doc->sceneNode(id)->Kind == NLMTLDOC::SceneNodeLight ? (quint32)id : light;
	}
	ASSERT_TRUE(mesh && light);
	f.controller()->selectNodes(std::vector<quint32>(1, mesh));
	window->setEditPage(CMainWindow::PageNode);
	f.settle(100);
	CInfoSplit *split = page->infoSplit();
	ASSERT_TRUE(split->isInfoShown());
	for (QWidget *widget : QList<QWidget *>() << page->exportLabel() << page->kindLabel() << page->noteList())
		EXPECT_TRUE(split->info()->isAncestorOf(widget)) << widget->objectName().toStdString();
	EXPECT_LE(split->y() - (page->nameEdit()->y() + page->nameEdit()->height()), 6);
	NLMTLUI::CRollout *lod = nullptr;
	for (int i = 0; i < page->rolloutStack()->count(); ++i)
		lod = page->rolloutStack()->rolloutAt(i)->title() == "LOD & MRM" ? page->rolloutStack()->rolloutAt(i) : lod;
	ASSERT_TRUE(lod);
	EXPECT_TRUE(lod->remark().isEmpty()) << lod->remark().toStdString();
	const auto rowTop = [page, window]() { return page->control(NLSCENEPROPS::LodDistMax)->mapTo(window, QPoint(0, 0)).y(); };
	const int one = rowTop();

	f.controller()->selectNodes(std::vector<quint32>({ mesh, light }));
	window->setEditPage(CMainWindow::PageNode);
	f.settle(100);
	lod = page->rolloutStack()->rolloutAt(0);
	ASSERT_EQ("LOD & MRM", lod->title().toStdString());
	EXPECT_EQ("1 of 2 nodes", lod->remark().toStdString());
	EXPECT_EQ("Read on 1 of the 2 selected nodes.", lod->titleButton()->toolTip().toStdString());
	EXPECT_EQ(one, rowTop()) << "the rows of the rollout moved";
	// nothing selected: nothing is said
	f.controller()->selectNodes(std::vector<quint32>());
	f.settle(50);
	EXPECT_FALSE(split->isInfoShown());
}
