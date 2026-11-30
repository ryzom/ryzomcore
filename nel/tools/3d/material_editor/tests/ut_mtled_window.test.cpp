/**
 * \file ut_mtled_window.test.cpp
 * \brief The main window on the offscreen platform: the proportions of its layout (Scene above
 * Materials on the left, the view, the Material panel), File > Open with its folder and filters, Open
 * Recent, a dropped file, the start page of an empty window, and the containers the panels fill.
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
#include <QComboBox>
#include <QDir>
#include <QDropEvent>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QMenu>
#include <QMimeData>
#include <QPushButton>
#include <QSet>
#include <QSettings>
#include <QSplitter>
#include <QStackedWidget>
#include <QToolButton>
#include <QUndoGroup>
#include <QUndoStack>
#include <QUrl>

#include "editor_settings.h"
#include "memory_document.h"
#include "project.h"
#include "test_events.h"
#include "test_tree.h"
#include "ui/material_panel.h"
#include "ui/materials_panel.h"
#include "ui/main_window.h"
#include "ui/scene_panel.h"
#include "ui/session_controller.h"
#include "viewport/viewport_widget.h"
#include "widgets/rollout.h"

#include <gtest/gtest.h>

namespace {

class CWindowFixture
{
public:
	CWindowFixture()
	    : m_Store(m_Scratch.filePath("settings.ini"), QSettings::IniFormat)
	    , m_Settings(&m_Store)
	{
		makeTestProject(m_Scratch);
	}

	const CScratchDir &scratch() const { return m_Scratch; }
	CEditorSettings &settings() { return m_Settings; }
	CProject project() const { return CProject::stated(m_Scratch.filePath("project"), QString()); }

private:
	CScratchDir m_Scratch;
	QSettings m_Store;
	CEditorSettings m_Settings;
};

void showAt(CMainWindow &window, int width, int height)
{
	window.resize(width, height);
	window.show();
	for (int i = 0; i < 3; ++i)
		QApplication::processEvents();
}

double share(const QList<int> &sizes, int index)
{
	int total = 0;
	for (int size : sizes)
		total += size;
	return total > 0 ? (double)sizes[index] / (double)total : 0.0;
}

void checkProportions(int width, int height)
{
	CWindowFixture fixture;
	CMainWindow window(&fixture.settings(), ViewportOpenGl);
	window.setProject(fixture.project());
	showAt(window, width, height);
	EXPECT_EQ(window.width(), width);
	EXPECT_EQ(window.height(), height);

	// three columns, the left a quarter, the right 30 percent, the view the rest
	const QList<int> columns = window.columnsSplitter()->sizes();
	ASSERT_EQ(columns.size(), 3);
	EXPECT_NEAR(share(columns, 0), 0.25, 0.02);
	EXPECT_NEAR(share(columns, 2), 0.30, 0.02);
	EXPECT_NEAR(share(columns, 1), 0.45, 0.02);
	// what is in the scene above the materials of the scene
	const QList<int> left = window.leftSplitter()->sizes();
	ASSERT_EQ(left.size(), 2);
	EXPECT_NEAR(share(left, 0), 0.55, 0.03);
	EXPECT_EQ(window.leftSplitter()->widget(0)->objectName(), QString("scenePanel"));
	EXPECT_EQ(window.leftSplitter()->widget(1)->objectName(), QString("materialsPanel"));
	// the view fills the centre while Multi/Sub-Object and the timeline are hidden
	EXPECT_FALSE(window.isMultiSubVisible());
	EXPECT_FALSE(window.isTimelineVisible());
	EXPECT_GT(window.viewportArea()->height(), height / 2);

	const QImage picture = window.grab().toImage();
	EXPECT_EQ(picture.size(), QSize(width, height));
	picture.save(QString("%1/window_%2x%3.png").arg(testOutputDir()).arg(width).arg(height));

	// Multi/Sub-Object under the view when shown
	window.setMultiSubVisible(true);
	QApplication::processEvents();
	const QList<int> centre = window.centreSplitter()->sizes();
	ASSERT_EQ(centre.size(), 3);
	EXPECT_GT(centre[0], centre[2]);
	EXPECT_GT(centre[2], height / 6);
	window.grab().save(QString("%1/window_%2x%3_multisub.png").arg(testOutputDir()).arg(width).arg(height));
	window.close();
}

/// A drop of a file on a widget, as a file manager gives it
bool dropFile(QWidget *target, const QString &file)
{
	QMimeData data;
	data.setUrls(QList<QUrl>() << QUrl::fromLocalFile(file));
	QDragEnterEvent enter(QPoint(10, 10), Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
	QApplication::sendEvent(target, &enter);
	if (!enter.isAccepted())
		return false;
	QDropEvent drop(QPointF(10, 10), Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
	QApplication::sendEvent(target, &drop);
	return drop.isAccepted();
}

} // namespace

TEST(CUTMtledWindow, proportionsAt1280x800)
{
	checkProportions(1280, 800);
}

TEST(CUTMtledWindow, proportionsAt1920x1080)
{
	checkProportions(1920, 1080);
}

TEST(CUTMtledWindow, anEmptyWindowSaysHowToOpenAFile)
{
	CWindowFixture fixture;
	CMemorySession session;
	CMainWindow window(&fixture.settings(), ViewportOpenGl);
	window.setSession(&session);
	showAt(window, 1280, 800);
	// no project, no scene: the start page in the centre, the Scene and Materials panels empty
	EXPECT_FALSE(window.project().isValid());
	EXPECT_EQ(window.viewportArea()->currentWidget(), window.startPage());
	EXPECT_EQ(window.startTitle()->text(), QString("No scene is open"));
	EXPECT_TRUE(window.startMessage().contains("File > Open")) << window.startMessage().toStdString();
	EXPECT_TRUE(window.startMessage().contains(".nel")) << window.startMessage().toStdString();
	EXPECT_TRUE(window.scenePanel()->emptyLabel()->isVisible());
	EXPECT_EQ(window.windowTitle(), QString("NeL Material Editor"));
	EXPECT_FALSE(window.closeSceneAction()->isEnabled());
	EXPECT_FALSE(window.saveAction()->isEnabled());
	EXPECT_FALSE(window.assignAction()->isEnabled());
	EXPECT_FALSE(window.assignAction()->toolTip().isEmpty());
	window.grab().save(QString("%1/window_empty.png").arg(testOutputDir()));
	window.setSession(nullptr);
	window.close();
}

namespace {

/// The project rule of the editor for a file: the one found from it, else the refusal with the reason.
class CProjectOfFile : public IProjectResolver
{
public:
	bool checkFile(const QString &file, QString &reason) override
	{
		const CProject project = CProject::ofFile(file);
		reason = project.isValid() ? QString() : project.problem();
		return project.isValid();
	}
	bool useProjectOf(const QString &file, QString &error) override { return checkFile(file, error); }
};

} // namespace

TEST(CUTMtledWindow, longPathsOnTheStartPageAreElidedInTheMiddle)
{
	CWindowFixture fixture;
	CMemorySession session;
	CMainWindow window(&fixture.settings(), ViewportOpenGl);
	window.setSession(&session);
	CProjectOfFile projects;
	window.controller()->setProjectResolver(&projects);
	// a file in no project, deep in folders; and recent files as deep
	const QString deep = "loose/a_folder_with_a_rather_long_name/another_folder_with_a_long_name/and_one_more_folder_of_the_kind/the_last";
	QStringList files;
	for (int i = 0; i < 3; ++i)
	{
		const QString file = fixture.scratch().filePath(QString("%1/barrel_%2.obj").arg(deep).arg(i));
		QDir().mkpath(QFileInfo(file).absolutePath());
		QFile out(file);
		ASSERT_TRUE(out.open(QIODevice::WriteOnly));
		out.write("o barrel\nv 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");
		out.close();
		files << file;
		window.addRecentFile(file);
	}
	showAt(window, 1280, 800);
	QString error;
	EXPECT_FALSE(window.openFile(files.first(), error));
	processEvents();
	const QString native = QDir::toNativeSeparators(files.first());
	// the file on a line of its own, elided in the middle, whole in the tooltip
	QLabel *path = window.startPath();
	EXPECT_TRUE(path->isVisible());
	EXPECT_EQ(path->toolTip(), native);
	EXPECT_NE(path->text(), native);
	EXPECT_TRUE(path->text().contains(QChar(0x2026))) << path->text().toStdString();
	EXPECT_LE(path->fontMetrics().horizontalAdvance(path->text()), path->width());
	EXPECT_TRUE(path->text().endsWith("barrel_0.obj")) << path->text().toStdString();
	// the message names the file by its name, whole in the tooltip; an option is never broken
	EXPECT_TRUE(window.startMessage().contains(native)) << window.startMessage().toStdString();
	EXPECT_FALSE(window.startText()->text().contains(native));
	EXPECT_TRUE(window.startText()->text().contains("'barrel_0.obj' is in no project")) << window.startText()->text().toStdString();
	EXPECT_TRUE(window.startText()->text().contains("<nobr>--graphics</nobr>")) << window.startText()->text().toStdString();
	EXPECT_EQ(window.startText()->toolTip(), window.startMessage());
	// the recent files: a row each, the name and the folder elided in the middle, the path whole in the tooltip
	const QList<QLabel *> rows = window.startRecentRows();
	ASSERT_EQ(rows.size(), 3);
	for (QLabel *row : rows)
	{
		EXPECT_TRUE(row->isVisible());
		EXPECT_TRUE(files.contains(QDir::fromNativeSeparators(row->toolTip()))) << row->toolTip().toStdString();
		EXPECT_TRUE(row->text().contains(QFileInfo(row->toolTip()).fileName())) << row->text().toStdString();
		EXPECT_TRUE(row->text().contains(QChar(0x2026))) << row->text().toStdString();
	}
	window.grab().save(QString("%1/window_long_paths.png").arg(testOutputDir()));
	window.controller()->setProjectResolver(nullptr);
	window.setSession(nullptr);
	window.close();
}

TEST(CUTMtledWindow, fileOpenStartsWhereItShould)
{
	CWindowFixture fixture;
	CMemorySession session;
	const QString path = fixture.scratch().filePath("project/graphics/characters/fyros/fy_hof_armor.max");
	session.addDocument(createDemoDocument(path));
	CMainWindow window(&fixture.settings(), ViewportOpenGl);
	window.setSession(&session);
	showAt(window, 1280, 800);
	QString askedFolder;
	QString askedFilter;
	QString answer;
	window.setFileChooser([&](QWidget *, const QString &folder, const QString &filter) {
		askedFolder = folder;
		askedFilter = filter;
		return answer;
	});
	// no scene, no folder used before, no project stated: the graphics folder of the project of the current folder (the
	// quick start runs the editor from <root>/.nel/tools), found as a file finds its project; else the current folder
	const QSet<QString> folders = { "Q:/quick", "Q:/quick/.nel", "Q:/quick/.nel/tools", "Q:/quick/graphics", "Q:/elsewhere", "Q:/bare", "Q:/bare/.nel",
		"Q:/bare/tools" };
	CProject::SFileSystem disk;
	disk.Exists = [&folders](const QString &path) { return folders.contains(CProject::normalisePath(path)); };
	disk.IsDirectory = disk.Exists;
	disk.CurrentDirectory = "Q:/quick/.nel/tools";
	window.setFileSystem(disk);
	window.openAction()->trigger();
	EXPECT_EQ(askedFolder, QString("Q:/quick/graphics"));
	disk.CurrentDirectory = "Q:/elsewhere";
	window.setFileSystem(disk);
	window.openAction()->trigger();
	EXPECT_EQ(askedFolder, QString("Q:/elsewhere")) << "in no project: the current folder";
	disk.CurrentDirectory = "Q:/bare/tools";
	window.setFileSystem(disk);
	window.openAction()->trigger();
	EXPECT_EQ(askedFolder, QString("Q:/bare/tools")) << "a root without a graphics folder is no project to start in";
	window.setFileSystem(CProject::realFileSystem());
	// the formats the editor reads
	EXPECT_TRUE(askedFilter.contains("*.max"));
	EXPECT_TRUE(askedFilter.contains("*.gltf"));
	EXPECT_TRUE(askedFilter.contains("*.glb"));
	EXPECT_TRUE(askedFilter.contains("*.fbx"));
	// the graphics folder of the project
	window.setProject(fixture.project());
	window.openAction()->trigger();
	EXPECT_EQ(askedFolder, fixture.scratch().filePath("project/graphics"));
	// a file chosen opens, and its folder is the last one used
	answer = path;
	window.openAction()->trigger();
	processEvents(6);
	ASSERT_TRUE(window.controller()->activeDocument());
	EXPECT_EQ(window.controller()->activeDocument()->path(), path);
	EXPECT_EQ(fixture.settings().openFolder(), QFileInfo(path).absolutePath());
	// the folder of the scene that is open
	answer.clear();
	fixture.settings().setOpenFolder(fixture.scratch().filePath("project/graphics/landscape"));
	window.openAction()->trigger();
	EXPECT_EQ(askedFolder, QFileInfo(path).absolutePath());
	// the title names the scene and its folder
	EXPECT_TRUE(window.windowTitle().startsWith("fy_hof_armor.max")) << window.windowTitle().toStdString();
	EXPECT_TRUE(window.windowTitle().contains(QDir::toNativeSeparators("characters/fyros"))) << window.windowTitle().toStdString();
	window.setSession(nullptr);
	window.close();
}

TEST(CUTMtledWindow, openRecentListsTheFilesTheMissingOnesDisabled)
{
	CWindowFixture fixture;
	CMemorySession session;
	const QString a = fixture.scratch().filePath("project/graphics/characters/fyros/fy_hof_armor.max");
	const QString b = fixture.scratch().filePath("project/graphics/landscape/canopy.max");
	const QString gone = fixture.scratch().filePath("project/graphics/landscape/gone.max");
	session.addDocument(createDemoDocument(a));
	session.addDocument(createDemoDocument(b));
	CMainWindow window(&fixture.settings(), ViewportOpenGl);
	window.setSession(&session);
	showAt(window, 1280, 800);
	window.addRecentFile(gone);
	QString error;
	ASSERT_TRUE(window.openFile(a, error)) << error.toStdString();
	processEvents(6);
	ASSERT_TRUE(window.openFile(b, error)) << error.toStdString();
	processEvents(6);
	window.updateRecentMenu();
	// the last opened first; a file that is not there any more disabled, with the reason
	QList<QAction *> entries;
	for (QAction *action : window.recentMenu()->actions())
	{
		if (!action->isSeparator() && action->data().isValid())
			entries << action;
	}
	ASSERT_EQ(entries.size(), 3);
	EXPECT_EQ(QDir::fromNativeSeparators(entries[0]->data().toString()), b);
	EXPECT_EQ(QDir::fromNativeSeparators(entries[1]->data().toString()), a);
	EXPECT_TRUE(entries[0]->isEnabled());
	EXPECT_FALSE(entries[2]->isEnabled());
	EXPECT_TRUE(entries[2]->text().contains("not found")) << entries[2]->text().toStdString();
	EXPECT_TRUE(entries[2]->toolTip().contains("does not exist")) << entries[2]->toolTip().toStdString();
	// an entry opens its file in place of the scene
	entries[1]->trigger();
	processEvents(6);
	ASSERT_TRUE(window.controller()->activeDocument());
	EXPECT_EQ(window.controller()->activeDocument()->path(), a);
	// the start page lists the files that are there
	ASSERT_TRUE(window.controller()->closeScene());
	processEvents();
	EXPECT_EQ(window.viewportArea()->currentWidget(), window.startPage());
	window.grab().save(QString("%1/window_start_recent.png").arg(testOutputDir()));
	window.setSession(nullptr);
	window.close();
}

TEST(CUTMtledWindow, aDroppedFileOpens)
{
	CWindowFixture fixture;
	CMemorySession session;
	const QString path = fixture.scratch().filePath("project/graphics/characters/fyros/fy_hof_armor.max");
	session.addDocument(createDemoDocument(path));
	CMainWindow window(&fixture.settings(), ViewportOpenGl);
	window.setSession(&session);
	showAt(window, 1280, 800);
	// a file the editor does not read is not taken
	EXPECT_FALSE(dropFile(&window, fixture.scratch().filePath("project/graphics/characters/fyros/notes.txt")));
	ASSERT_TRUE(dropFile(&window, path));
	processEvents(6);
	ASSERT_TRUE(window.controller()->activeDocument());
	EXPECT_EQ(window.controller()->activeDocument()->path(), path);
	window.setSession(nullptr);
	window.close();
}

TEST(CUTMtledWindow, panelsForTheLaterStages)
{
	CWindowFixture fixture;
	CMainWindow window(&fixture.settings(), ViewportOpenGl);
	window.setProject(fixture.project());
	showAt(window, 1280, 800);

	// on the offscreen platform the view says why there is no 3D view
	EXPECT_FALSE(CViewportWidget::nativePlatform());
	QApplication::processEvents();
	EXPECT_FALSE(window.viewport()->isReady());
	EXPECT_FALSE(window.viewport()->problem().isEmpty());
	EXPECT_NE(window.viewportArea()->currentWidget(), (QWidget *)window.viewport());

	// the Material panel: title and the rollouts of the script; saving is the File menu's and the toolbar's
	CMaterialPanel *panel = window.materialPanel();
	EXPECT_EQ(panel->title(), QString("No material selected"));
	EXPECT_EQ(panel->rolloutStack()->count(), 8);
	EXPECT_EQ(panel->findChild<QPushButton *>("saveButton"), (QPushButton *)nullptr);
	EXPECT_EQ(panel->findChild<QPushButton *>("revertButton"), (QPushButton *)nullptr);
	EXPECT_FALSE(window.saveAction()->toolTip().isEmpty());
	EXPECT_FALSE(window.revertAction()->toolTip().isEmpty());

	// Multi/Sub-Object and the timeline: containers that show and hide
	window.setMultiSubContent(new QLabel("slots"));
	window.setMultiSubVisible(true);
	EXPECT_TRUE(window.isMultiSubVisible());
	window.setMultiSubVisible(false);
	EXPECT_FALSE(window.isMultiSubVisible());
	window.setTimelineContent(new QLabel("timeline"));
	window.setTimelineVisible(true);
	EXPECT_TRUE(window.isTimelineVisible());

	// undo: the scene's stack in the group, the actions follow it
	QUndoStack stack;
	window.undoGroup()->addStack(&stack);
	window.undoGroup()->setActiveStack(&stack);
	EXPECT_FALSE(window.undoAction()->isEnabled());
	stack.push(new QUndoCommand("edit"));
	EXPECT_TRUE(window.undoAction()->isEnabled());
	window.undoAction()->trigger();
	EXPECT_EQ(stack.index(), 0);
	EXPECT_TRUE(window.redoAction()->isEnabled());
	window.undoGroup()->removeStack(&stack);

	// the texture set selector reaches the view; it counts from 1, as the IDs of a Multi Bitmap do
	ASSERT_EQ(window.textureSetCombo()->count(), 8);
	EXPECT_EQ(window.textureSetCombo()->itemText(0), QString("1"));
	EXPECT_EQ(window.textureSetCombo()->itemText(7), QString("8"));
	window.textureSetCombo()->setCurrentIndex(3);
	EXPECT_EQ(window.textureSetCombo()->currentText(), QString("4"));
	EXPECT_EQ(window.viewport()->core().textureSet(), 3u);

	// View > Grid, checkable, kept by the settings
	EXPECT_TRUE(window.gridAction()->isCheckable());
	window.gridAction()->trigger();
	EXPECT_TRUE(window.viewportOptions().Grid);
	EXPECT_TRUE(fixture.settings().viewportOptions().Grid);
	window.gridAction()->trigger();
	EXPECT_FALSE(fixture.settings().viewportOptions().Grid);

	// the Materials panel takes the document's list, the toolbar the window's actions
	CMemoryDocument document(fixture.scratch().filePath("project/graphics/x.max"));
	const NLMTL::CMaterialParams bark = NLMTL::newMaterialParams("bark");
	const TMaterialId id = document.addMaterial(bark);
	window.materialsPanel()->setList(document.materials());
	QList<quint64> selected;
	QObject::connect(window.materialsPanel(), &CMaterialsPanel::materialSelected, [&selected](quint64 material) { selected.append(material); });
	EXPECT_TRUE(window.materialsPanel()->selectMaterial(id));
	quint64 current = 0;
	EXPECT_TRUE(window.materialsPanel()->selectedMaterial(current));
	EXPECT_EQ(current, id);
	EXPECT_EQ(window.materialsPanel()->assignButton()->defaultAction(), window.assignAction());
	EXPECT_EQ(window.materialsPanel()->removeButton()->defaultAction(), window.removeMaterialAction());
	window.grab().save(QString("%1/window_panels.png").arg(testOutputDir()));
	window.materialsPanel()->setList(nullptr);
	window.close();
}
