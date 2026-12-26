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
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QSettings>
#include <QPlainTextEdit>
#include <QSplitter>
#include <QStackedWidget>
#include <QTabBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QStatusBar>
#include <QImage>
#include <QUndoGroup>
#include <QUndoStack>
#include <QUrl>

#include "editor_settings.h"
#include "icons.h"
#include "memory_document.h"
#include "project.h"
#include "test_events.h"
#include "test_tree.h"
#include "shared_widgets/command_log.h"
#include "ui/lighting_panel.h"
#include "ui/material_panel.h"
#include "ui/materials_panel.h"
#include "ui/main_window.h"
#include "widgets/rollout.h"
#include "ui/messages_panel.h"
#include "ui/node_page.h"
#include "ui/note_list.h"
#include "ui/scene_panel.h"
#include "ui/session_controller.h"
#include "theme.h"
#include "widgets/elided_label.h"
#include "widgets/severity_colours.h"
#include "viewport/viewport_widget.h"
#include "widgets/rollout.h"
#include "widgets/spinner.h"
#include "widgets/tabbed_panel.h"

#include <nel/misc/debug.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>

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

/// A click on a tab of a panel, sent to its bar.
void clickTab(NLMTLUI::CTabbedPanel *panel, int index)
{
	const QPoint at = panel->tabBar()->tabRect(index).center();
	QMouseEvent press(QEvent::MouseButtonPress, QPointF(at), QPointF(panel->tabBar()->mapToGlobal(at)), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
	QApplication::sendEvent(panel->tabBar(), &press);
	QMouseEvent release(QEvent::MouseButtonRelease, QPointF(at), QPointF(panel->tabBar()->mapToGlobal(at)), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
	QApplication::sendEvent(panel->tabBar(), &release);
	processEvents();
}

/// Every tab of a panel has an icon, a text and a name.
void expectTabs(NLMTLUI::CTabbedPanel *panel, const QStringList &names, const QStringList &texts)
{
	ASSERT_EQ(panel->count(), (int)names.size());
	for (int i = 0; i < panel->count(); ++i)
	{
		EXPECT_EQ(panel->tabName(i), names[i]);
		EXPECT_TRUE(panel->tabText(i).startsWith(texts[i])) << panel->tabText(i).toStdString();
		EXPECT_FALSE(panel->tabIcon(i).isNull()) << names[i].toStdString();
		EXPECT_FALSE(panel->tabBar()->tabIcon(i).isNull()) << names[i].toStdString();
	}
	EXPECT_EQ(panel->tabBar()->focusPolicy(), Qt::NoFocus) << "a click on a tab leaves the keys to the view";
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

	// the panel at the right 30 percent of the width, at the whole height of the panels
	const QList<int> columns = window.columnsSplitter()->sizes();
	ASSERT_EQ(columns.size(), 2);
	EXPECT_NEAR(share(columns, 1), 0.30, 0.02);
	EXPECT_EQ(window.columnsSplitter()->widget(1)->objectName(), QString("materialPanel"));
	EXPECT_EQ(window.columnsSplitter()->widget(1)->height(), window.columnsSplitter()->height());
	// beside it, the panel of the tabs at the bottom under the others, from the left edge of the window: a good third of the
	// height, the room of two rows of samples at least, and less than the half
	EXPECT_EQ(window.columnsSplitter()->widget(0), (QWidget *)window.bottomSplitter());
	const QList<int> rows = window.bottomSplitter()->sizes();
	ASSERT_EQ(rows.size(), 2);
	EXPECT_TRUE(window.isBottomPanelShown()) << "open on settings never used";
	EXPECT_EQ(window.bottomTabs()->currentIndex(), (int)CMainWindow::BottomMaterials);
	EXPECT_GE(share(rows, 1), 0.34);
	EXPECT_LE(share(rows, 1), 0.46);
	EXPECT_EQ(window.bottomTabsPanel()->mapTo(&window, QPoint(0, 0)).x(), window.columnsSplitter()->mapTo(&window, QPoint(0, 0)).x());
	EXPECT_EQ(window.bottomTabsPanel()->width(), columns[0]);
	// above it the left panel, a quarter of the width of the window, beside the view, which has the rest
	const QList<int> upper = window.upperSplitter()->sizes();
	ASSERT_EQ(upper.size(), 2);
	EXPECT_NEAR((double)upper[0] / window.columnsSplitter()->width(), 0.25, 0.02);
	EXPECT_NEAR((double)upper[1] / window.columnsSplitter()->width(), 0.45, 0.02);
	EXPECT_EQ(window.upperSplitter()->widget(0), (QWidget *)window.leftTabs());
	EXPECT_TRUE(window.upperSplitter()->widget(0)->isAncestorOf(window.scenePanel()));
	// each panel on its first tab: Scene, Materials, Material
	EXPECT_EQ(window.leftTabs()->currentName(), QString("scene"));
	EXPECT_EQ(window.bottomTabsPanel()->currentName(), QString("materials"));
	EXPECT_EQ(window.editTabs()->currentName(), QString("material"));
	EXPECT_TRUE(window.scenePanel()->isVisible());
	EXPECT_TRUE(window.materialsPanel()->isVisible());
	EXPECT_TRUE(window.materialPanel()->isVisible());
	EXPECT_EQ(window.upperSplitter()->widget(1), (QWidget *)window.centreSplitter());
	EXPECT_EQ(window.upperSplitter()->height(), rows[0]);
	// the view fills the centre while the timeline is hidden, and is the largest of the areas
	EXPECT_FALSE(window.isMultiSubVisible());
	EXPECT_FALSE(window.isTimelineVisible());
	ASSERT_EQ(window.centreSplitter()->count(), 2);
	EXPECT_EQ(window.viewportArea()->height(), window.centreSplitter()->height());
	EXPECT_GT(window.viewportArea()->height(), window.bottomTabsPanel()->height());
	EXPECT_GT(window.viewportArea()->width(), upper[0]);

	const QImage picture = window.grab().toImage();
	EXPECT_EQ(picture.size(), QSize(width, height));
	picture.save(QString("%1/window_%2x%3.png").arg(testOutputDir()).arg(width).arg(height));

	// the samples take the whole Materials tab; Multi/Sub-Object comes at their right when shown, and the view keeps its size
	QSplitter *materials = window.materialsSplitter();
	ASSERT_EQ(materials->count(), 2);
	EXPECT_EQ(materials->widget(0)->objectName(), QString("materialsPanel"));
	EXPECT_EQ(materials->widget(1)->objectName(), QString("multiSubPanel"));
	EXPECT_EQ(materials->widget(0)->width(), materials->width());
	const QSize view = window.viewportArea()->size();
	window.setMultiSubVisible(true);
	QApplication::processEvents();
	const QList<int> split = materials->sizes();
	EXPECT_NEAR(share(split, 1), 0.40, 0.03);
	EXPECT_EQ(materials->widget(1)->mapTo(materials, QPoint(0, 0)).x(), split[0] + materials->handleWidth());
	EXPECT_EQ(materials->widget(0)->height(), materials->widget(1)->height());
	EXPECT_EQ(window.viewportArea()->size(), view);
	window.grab().save(QString("%1/window_%2x%3_multisub.png").arg(testOutputDir()).arg(width).arg(height));
	window.setMultiSubVisible(false);
	QApplication::processEvents();
	EXPECT_EQ(materials->widget(0)->width(), materials->width());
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
	EXPECT_EQ(window.startMessage(), QString("Open a .max file or a model (glTF, FBX, OBJ, ...), or drop it on the window."));
	EXPECT_TRUE(window.openAction()->toolTip().contains(".nel")) << window.openAction()->toolTip().toStdString();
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

// A file that does not open is one message, with the file as the window names it, from the menu, the start page and a drop
TEST(CUTMtledWindow, aFileThatDoesNotOpenIsSaidOnce)
{
	CWindowFixture fixture;
	CMemorySession session;
	CMainWindow window(&fixture.settings(), ViewportOpenGl);
	window.setSession(&session);
	window.setProject(fixture.project());
	showAt(window, 1280, 800);
	const QString path = fixture.scratch().filePath("project/graphics/characters/fyros/gone.max");
	const auto makeFile = [&path]() {
		QFile file(path);
		return file.open(QIODevice::WriteOnly) && file.write("x") == 1;
	};
	const auto saidOnce = [&window, &path](const char *from) {
		SCOPED_TRACE(from);
		processEvents(6);
		ASSERT_EQ(1, window.pendingErrors().size()) << window.pendingErrors().join("\n").toStdString();
		EXPECT_TRUE(window.errorText().contains("gone.max' is not a file.")) << window.errorText().toStdString();
		EXPECT_FALSE(window.errorText().contains(QDir::toNativeSeparators(path), Qt::CaseInsensitive)) << window.errorText().toStdString();
		window.clearError();
	};
	ASSERT_TRUE(makeFile());
	window.addRecentFile(path);
	processEvents();
	ASSERT_FALSE(window.recentMenu()->actions().isEmpty());
	QAction *entry = window.recentMenu()->actions().first();
	ASSERT_TRUE(entry->isEnabled());
	ASSERT_TRUE(QFile::remove(path));
	entry->trigger();
	saidOnce("Open Recent");

	ASSERT_TRUE(makeFile());
	window.updateRecentMenu();
	processEvents();
	QLabel *row = window.startPage()->findChild<QLabel *>("startRecentRow");
	ASSERT_TRUE(row);
	ASSERT_TRUE(QFile::remove(path));
	emit row->linkActivated("recent:0");
	saidOnce("the start page");

	ASSERT_TRUE(makeFile());
	ASSERT_TRUE(dropFile(&window, path));
	ASSERT_TRUE(QFile::remove(path));
	saidOnce("a drop");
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
	// (the eight of the script, and the Maps of a Standard material)
	EXPECT_EQ(panel->rolloutStack()->count(), 9);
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

namespace {

/// The type of the log of the line of the Console tab that holds a text; -1 when none
int logType(NLQT::CCommandLogDisplayer *log, const QString &text)
{
	QApplication::processEvents();
	for (const NLQT::CCommandLog::SLine &line : log->lines())
		if (line.Plain.contains(text))
			return (int)line.Type;
	return -1;
}

/// Enter in a line edit, as the keyboard gives it
void pressEnter(QWidget *target)
{
	QKeyEvent press(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
	QApplication::sendEvent(target, &press);
	QKeyEvent release(QEvent::KeyRelease, Qt::Key_Return, Qt::NoModifier);
	QApplication::sendEvent(target, &release);
}

SLoadMessage loadMessage(TProblemLevel level, const QString &text)
{
	SLoadMessage message;
	message.Level = level;
	message.Text = text;
	return message;
}

} // namespace

/// What a load says: one message of each level shows in the Messages tab, the errors first, with the counts, and in the log at
/// its level; the status bar has one line that leads to the tab; nothing opens the panel or moves the view by itself; a line about
/// a node or a material selects it; the list is replaced at the next load and emptied at the close
TEST(CUTMtledWindow, theMessagesOfALoadShowInTheMessagesTabAndTheLog)
{
	CWindowFixture fixture;
	CMemorySession session;
	const QString a = fixture.scratch().filePath("project/graphics/characters/fyros/fy_hof_armor.max");
	const QString b = fixture.scratch().filePath("project/graphics/landscape/canopy.max");
	CMemoryDocument *first = createDemoDocument(a);
	const TMaterialId stone = first->findMaterial("stone_wall");
	ASSERT_NE(stone, 0u);
	SLoadMessage error = loadMessage(ProblemError, "Texture 'stone_wall.tga' is not found in the texture folders of the project.");
	error.Material = stone;
	error.MaterialName = "stone_wall";
	SLoadMessage warning = loadMessage(ProblemWarning, "The zones are shown in a check pattern, without their tiles: no tile bank was found.");
	warning.Detail = "The rule of the tile bank, as the path rules say it in full.";
	SLoadMessage note = loadMessage(ProblemInformation, "Node 'stone_ball' gives no shape: it is a helper.");
	note.Node = "stone_ball";
	first->setLoadMessages(QVector<SLoadMessage>() << error << warning << note);
	session.addDocument(first);
	CMemoryDocument *second = createDemoDocument(b);
	second->setLoadMessages(QVector<SLoadMessage>() << loadMessage(ProblemWarning, "The micro-vegetation of the tiles is not shown."));
	session.addDocument(second);
	CMainWindow window(&fixture.settings(), ViewportOpenGl);
	window.setSession(&session);
	showAt(window, 1280, 800);

	// the tabs at the bottom, their panel open on Materials: the Messages tab beside it, with its own icon while there are none
	CMessagesPanel *panel = window.messagesPanel();
	QTabBar *tabs = window.bottomTabs();
	EXPECT_TRUE(window.isBottomPanelShown());
	EXPECT_TRUE(tabs->isVisible());
	ASSERT_EQ(tabs->count(), 3);
	EXPECT_EQ(tabs->currentIndex(), (int)CMainWindow::BottomMaterials);
	EXPECT_EQ(tabs->tabText(CMainWindow::BottomMaterials), QString("Materials"));
	EXPECT_EQ(tabs->tabText(CMainWindow::BottomMessages), QString("Messages"));
	EXPECT_EQ(tabs->tabText(CMainWindow::BottomConsole), QString("Console"));
	EXPECT_EQ(window.bottomTabsPanel()->tabIcon(CMainWindow::BottomMessages).cacheKey(), Icons::tabMessages().cacheKey());
	EXPECT_FALSE(window.loadMessagesButton()->isVisible());
	EXPECT_EQ(panel->header()->text(), QString("No scene is open."));
	EXPECT_TRUE(panel->headerInfo()->isHidden());
	const int viewHeight = window.viewportArea()->height();

	QString openError;
	ASSERT_TRUE(window.openFile(a, openError)) << openError.toStdString();
	processEvents(6);
	// the three, errors first, counted; the tab shown stays Materials and the view keeps its height: the Messages tab says them
	// from there, with their number and the mark of the worst in place of its icon
	ASSERT_EQ(panel->messages().size(), 3);
	EXPECT_EQ(panel->scene(), QString("fy_hof_armor.max"));
	EXPECT_EQ(panel->countText(), QString("1 error, 1 warning, 1 note"));
	EXPECT_EQ(tabs->tabText(CMainWindow::BottomMessages), QString("Messages (3)"));
	EXPECT_FALSE(tabs->tabIcon(CMainWindow::BottomMessages).isNull());
	EXPECT_NE(window.bottomTabsPanel()->tabIcon(CMainWindow::BottomMessages).cacheKey(), Icons::tabMessages().cacheKey());
	EXPECT_TRUE(window.isBottomPanelShown());
	EXPECT_EQ(tabs->currentIndex(), (int)CMainWindow::BottomMaterials);
	EXPECT_EQ(window.viewportArea()->height(), viewHeight);
	QTreeWidget *tree = panel->tree();
	ASSERT_EQ(tree->topLevelItemCount(), 3);
	EXPECT_EQ(tree->topLevelItem(0)->text(0), QString("Error (1)"));
	EXPECT_EQ(tree->topLevelItem(1)->text(0), QString("Warning (1)"));
	EXPECT_EQ(tree->topLevelItem(2)->text(0), QString("Note (1)"));
	// each line says what it is about
	EXPECT_EQ(tree->topLevelItem(0)->child(0)->text(0), QString("Material 'stone_wall'"));
	EXPECT_EQ(tree->topLevelItem(0)->child(0)->text(1), error.Text);
	EXPECT_EQ(tree->topLevelItem(1)->child(0)->text(0), QString("Scene"));
	EXPECT_TRUE(tree->topLevelItem(1)->child(0)->toolTip(1).contains(warning.Detail));
	EXPECT_EQ(tree->topLevelItem(2)->child(0)->text(0), QString("Node 'stone_ball'"));
	// the head counts them; what the list holds, and that a line leads to its node, is behind the "i" beside it
	EXPECT_EQ(panel->header()->text(), QString("fy_hof_armor.max: 1 error, 1 warning, 1 note"));
	EXPECT_FALSE(panel->headerInfo()->isHidden());
	EXPECT_FALSE(panel->headerInfo()->pixmap(Qt::ReturnByValue).isNull());
	EXPECT_TRUE(panel->headerInfo()->toolTip().contains("The messages of opening the file, as they were then.")) << panel->headerInfo()->toolTip().toStdString();

	// the status bar: one line about the load, with a button that leads to the tab
	EXPECT_EQ(window.errorText().section('\n', 0, 0).toStdString(), "fy_hof_armor.max open: 1 error, 1 warning. Material 'stone_wall': Texture 'stone_wall.tga' is not found in the texture folders of the project.");
	EXPECT_TRUE(window.statusBar()->currentMessage().isEmpty()) << window.statusBar()->currentMessage().toStdString();
	QToolButton *line = window.loadMessagesButton();
	EXPECT_TRUE(line->isVisible());
	EXPECT_EQ(line->text(), QString("Show"));

	// the log: each at its level (an error of a load is a warning of NeL's log that says error)
	NLQT::CCommandLogDisplayer *log = window.logPanel();
	EXPECT_EQ(logType(log, "Load of fy_hof_armor.max, error (Material 'stone_wall'): " + error.Text), (int)NLMISC::CLog::NL_LOG_WARNING);
	EXPECT_EQ(logType(log, "Load of fy_hof_armor.max, warning (Scene): " + warning.Text + " [" + warning.Detail + "]"), (int)NLMISC::CLog::NL_LOG_WARNING);
	EXPECT_EQ(logType(log, "Load of fy_hof_armor.max, note (Node 'stone_ball'): " + note.Text), (int)NLMISC::CLog::NL_LOG_INFO);
	EXPECT_TRUE(log->output()->toPlainText().contains("note (Node 'stone_ball')"));

	// the button of the status bar opens the tab
	line->click();
	processEvents();
	EXPECT_TRUE(window.isBottomPanelShown());
	EXPECT_EQ(tabs->currentIndex(), (int)CMainWindow::BottomMessages);
	EXPECT_EQ(window.bottomPanel()->currentWidget(), panel);
	EXPECT_EQ(window.viewportArea()->height(), viewHeight) << "the panel was open: another tab of it";
	window.grab().save(QString("%1/window_messages_tab.png").arg(testOutputDir()));
	// from a closed panel too
	window.setBottomPanelShown(false);
	window.bottomTabsPanel()->setCurrentIndex(CMainWindow::BottomMaterials);
	processEvents();
	EXPECT_GT(window.viewportArea()->height(), viewHeight);
	line->click();
	processEvents();
	EXPECT_TRUE(window.isBottomPanelShown());
	EXPECT_EQ(tabs->currentIndex(), (int)CMainWindow::BottomMessages);
	EXPECT_EQ(window.viewportArea()->height(), viewHeight);

	// a line about a node selects it in the scene, one about a material selects the material
	tree->setCurrentItem(tree->topLevelItem(2)->child(0));
	processEvents();
	IEditorScene *scene = window.controller()->activeScene();
	ASSERT_TRUE(scene);
	ASSERT_EQ(scene->selectedNodes().size(), 1u);
	EXPECT_EQ(scene->node(scene->selectedNodes().front())->Name, QString("stone_ball"));
	tree->setCurrentItem(tree->topLevelItem(0)->child(0));
	processEvents();
	EXPECT_EQ(window.controller()->selectedMaterial(), stone);

	// the next load replaces them
	ASSERT_TRUE(window.openFile(b, openError)) << openError.toStdString();
	processEvents(6);
	ASSERT_EQ(panel->messages().size(), 1);
	EXPECT_EQ(panel->scene(), QString("canopy.max"));
	EXPECT_EQ(tabs->tabText(CMainWindow::BottomMessages), QString("Messages (1)"));
	EXPECT_EQ(window.messageText().section('\n', 0, 0).toStdString(), "canopy.max open: 1 warning. The micro-vegetation of the tiles is not shown.");
	EXPECT_TRUE(window.errorText().isEmpty()) << window.errorText().toStdString();
	EXPECT_TRUE(line->isVisible());
	EXPECT_EQ(tree->topLevelItemCount(), 1);
	EXPECT_EQ(logType(log, "Load of canopy.max, warning (Scene): The micro-vegetation of the tiles is not shown."), (int)NLMISC::CLog::NL_LOG_WARNING);

	// the close empties them
	ASSERT_TRUE(window.controller()->closeScene());
	processEvents();
	EXPECT_TRUE(panel->messages().isEmpty());
	EXPECT_TRUE(panel->scene().isEmpty());
	EXPECT_EQ(tabs->tabText(CMainWindow::BottomMessages), QString("Messages"));
	EXPECT_EQ(window.bottomTabsPanel()->tabIcon(CMainWindow::BottomMessages).cacheKey(), Icons::tabMessages().cacheKey());
	EXPECT_FALSE(line->isVisible());
	EXPECT_TRUE(window.messageText().isEmpty()) << window.messageText().toStdString();
	EXPECT_EQ(panel->header()->text(), QString("No scene is open."));
	EXPECT_TRUE(panel->headerInfo()->isHidden());
	window.setSession(nullptr);
	window.close();
}

/// The tabs at the bottom keep their place: the bar at the bottom edge, from the left edge of the window to the panel at the right,
/// the panel above it at its own height whether Multi/Sub-Object shows beside the samples or not. A click on the open tab closes
/// the panel, and the left panel and the view take its height; a click on a tab opens it there. The settings keep whether it is
/// open, the tab by its name and its height.
TEST(CUTMtledWindow, theTabsAtTheBottomKeepTheirPlace)
{
	CWindowFixture fixture;
	int openHeight = 0;
	{
		CMainWindow window(&fixture.settings(), ViewportOpenGl);
		window.setProject(fixture.project());
		showAt(window, 1280, 800);
		NLMTLUI::CTabbedPanel *panel = window.bottomTabsPanel();
		QTabBar *tabs = window.bottomTabs();
		QWidget *bar = tabs->parentWidget();
		EXPECT_EQ(bar->objectName(), QString("bottomStrip"));
		expectTabs(panel, QStringList() << "materials" << "messages" << "console", QStringList() << "Materials" << "Messages" << "Console");
		EXPECT_EQ(panel->edge(), NLMTLUI::CTabbedPanel::EdgeSouth);
		EXPECT_EQ(panel->page((int)CMainWindow::BottomMaterials), (QWidget *)window.materialsSplitter());
		EXPECT_EQ(panel->page((int)CMainWindow::BottomMessages), (QWidget *)window.messagesPanel());
		EXPECT_EQ(panel->page((int)CMainWindow::BottomConsole), (QWidget *)window.logPanel());
		// the bar: at the bottom of the panels, from the left edge of the window to the panel at the right
		const int barTop = bar->mapTo(&window, QPoint(0, 0)).y();
		EXPECT_EQ(bar->mapTo(&window, QPoint(0, 0)).x(), window.columnsSplitter()->mapTo(&window, QPoint(0, 0)).x());
		EXPECT_EQ(bar->width(), window.columnsSplitter()->sizes().value(0));
		EXPECT_EQ(barTop + bar->height(), window.columnsSplitter()->mapTo(&window, QPoint(0, window.columnsSplitter()->height())).y());
		EXPECT_EQ(window.editTabs()->height(), window.columnsSplitter()->height()) << "the panel at the right has the whole height";
		// open on Materials
		EXPECT_TRUE(window.isBottomPanelShown());
		EXPECT_EQ(tabs->currentIndex(), (int)CMainWindow::BottomMaterials);
		EXPECT_EQ(window.bottomToggle()->arrowType(), Qt::DownArrow);
		openHeight = panel->height();
		const int viewOpen = window.viewportArea()->height();
		const int sceneOpen = window.upperSplitter()->widget(0)->height();
		EXPECT_EQ(viewOpen, sceneOpen) << "the left panel and the view share the height above the tabs";
		// a click on the open tab closes the panel: the bar stays where it is, the left panel and the view take the height
		QWidget *focus = QApplication::focusWidget();
		clickTab(panel, CMainWindow::BottomMaterials);
		EXPECT_FALSE(window.isBottomPanelShown());
		EXPECT_EQ(window.bottomToggle()->arrowType(), Qt::UpArrow);
		EXPECT_TRUE(bar->isVisible());
		EXPECT_EQ(bar->mapTo(&window, QPoint(0, 0)).y(), barTop) << "the bar moved";
		EXPECT_EQ(panel->height(), bar->height());
		EXPECT_EQ(window.viewportArea()->height(), viewOpen + openHeight - bar->height());
		EXPECT_EQ(window.upperSplitter()->widget(0)->height(), window.viewportArea()->height());
		EXPECT_FALSE(window.bottomSplitter()->handle(1)->isEnabled()) << "nothing to drag while it is closed";
		// a click on the Console tab opens the panel there, at the height it had
		clickTab(panel, CMainWindow::BottomConsole);
		EXPECT_TRUE(window.isBottomPanelShown());
		EXPECT_EQ(tabs->currentIndex(), (int)CMainWindow::BottomConsole);
		EXPECT_EQ(window.bottomPanel()->currentWidget(), window.logPanel());
		EXPECT_EQ(window.bottomToggle()->arrowType(), Qt::DownArrow);
		EXPECT_EQ(bar->mapTo(&window, QPoint(0, 0)).y(), barTop) << "the bar moved";
		EXPECT_EQ(panel->height(), openHeight);
		EXPECT_EQ(window.viewportArea()->height(), viewOpen);
		EXPECT_TRUE(window.bottomSplitter()->handle(1)->isEnabled());
		EXPECT_EQ(QApplication::focusWidget(), focus) << "a tab took the focus";
		// Multi/Sub-Object comes and goes beside the samples: the panel keeps its height, the bar its place, the view its size
		clickTab(panel, CMainWindow::BottomMaterials);
		EXPECT_TRUE(window.isBottomPanelShown());
		const QSize view = window.viewportArea()->size();
		window.setMultiSubVisible(true);
		processEvents();
		EXPECT_EQ(panel->height(), openHeight);
		EXPECT_EQ(bar->mapTo(&window, QPoint(0, 0)).y(), barTop);
		EXPECT_EQ(window.viewportArea()->size(), view);
		window.grab().save(QString("%1/window_tabs_multisub.png").arg(testOutputDir()));
		window.setMultiSubVisible(false);
		processEvents();
		EXPECT_EQ(panel->height(), openHeight);
		EXPECT_EQ(window.viewportArea()->size(), view);
		// the panel made taller by its splitter, then closed from the Console tab with the button at the end of the bar
		clickTab(panel, CMainWindow::BottomConsole);
		const int column = window.bottomSplitter()->height() - window.bottomSplitter()->handleWidth();
		window.bottomSplitter()->setSizes(QList<int>() << column - (openHeight + 40) << openHeight + 40);
		processEvents();
		EXPECT_EQ(panel->height(), openHeight + 40);
		window.bottomToggle()->click();
		processEvents();
		EXPECT_FALSE(window.isBottomPanelShown());
		EXPECT_GT(window.viewportArea()->height(), viewOpen);
		EXPECT_EQ(bar->mapTo(&window, QPoint(0, 0)).y(), barTop);
		window.close();
	}
	EXPECT_FALSE(fixture.settings().bottomPanelShown());
	EXPECT_EQ(fixture.settings().panelTab("bottom"), QString("console"));
	EXPECT_EQ(fixture.settings().bottomPanelHeight(), openHeight + 40);
	{
		// closed as it was left, at its tab; opened again at the height it had
		CMainWindow window(&fixture.settings(), ViewportOpenGl);
		window.setProject(fixture.project());
		showAt(window, 1280, 800);
		EXPECT_FALSE(window.isBottomPanelShown());
		EXPECT_EQ(window.bottomTabs()->currentIndex(), (int)CMainWindow::BottomConsole);
		EXPECT_EQ(window.bottomTabsPanel()->height(), window.bottomTabs()->parentWidget()->height());
		window.setBottomPanelShown(true);
		processEvents();
		EXPECT_EQ(window.bottomTabsPanel()->height(), openHeight + 40);
		// Reset Layout: its height goes back to its share
		window.resetLayout();
		processEvents();
		EXPECT_EQ(window.bottomTabsPanel()->height(), openHeight);
		window.close();
	}
	{
		// a tab name the panel has no tab of (a setting of another version): the first tab, and nothing to complain about
		fixture.settings().setPanelTab("bottom", "timeline");
		fixture.settings().setBottomPanelShown(true);
		CMainWindow window(&fixture.settings(), ViewportOpenGl);
		window.setProject(fixture.project());
		showAt(window, 1280, 800);
		EXPECT_TRUE(window.isBottomPanelShown());
		EXPECT_EQ(window.bottomTabs()->currentIndex(), (int)CMainWindow::BottomMaterials);
		window.close();
	}
}

/// The Console tab is the tools' console: each line with its time and level, without where it was logged, in a font of even widths;
/// a command typed in its line runs at Enter, the line and its output in the log, and Up brings it back
TEST(CUTMtledWindow, theConsoleTabIsTheToolsConsoleWithItsCommandLine)
{
	CWindowFixture fixture;
	CMainWindow window(&fixture.settings(), ViewportOpenGl);
	window.setProject(fixture.project());
	showAt(window, 1280, 800);
	NLQT::CCommandLogDisplayer *log = window.logPanel();
	EXPECT_EQ(window.bottomPanel()->widget(CMainWindow::BottomConsole), log);
	EXPECT_TRUE(log->showTime());
	EXPECT_FALSE(log->showSource());
	EXPECT_TRUE(log->fixedFont());
	EXPECT_TRUE(window.bottomTabs()->tabToolTip(CMainWindow::BottomConsole).contains("command line")) << window.bottomTabs()->tabToolTip(CMainWindow::BottomConsole).toStdString();
	EXPECT_TRUE(log->commandInput()->toolTip().contains("'help' lists the commands")) << log->commandInput()->toolTip().toStdString();
	window.showBottomTab(CMainWindow::BottomConsole);
	processEvents();
	// a line of the log: its time apart, its level and its message
	nlinfo("A line of the window test for the Console tab");
	QApplication::processEvents();
	ASSERT_FALSE(log->lines().empty());
	const NLQT::CCommandLog::SLine &logged = log->lines().back();
	EXPECT_EQ(logged.Plain, QString("INF A line of the window test for the Console tab"));
	EXPECT_EQ(logged.Time.size(), 8) << logged.Time.toStdString();
	// a command of the editor
	log->commandInput()->setText("toUpper console");
	pressEnter(log->commandInput());
	processEvents();
	EXPECT_TRUE(log->commandInput()->text().isEmpty());
	EXPECT_GE(logType(log, "> toUpper console"), 0);
	EXPECT_GE(logType(log, "CONSOLE"), 0);
	EXPECT_TRUE(log->output()->toPlainText().contains("> toUpper console"));
	// Up brings it back
	QKeyEvent up(QEvent::KeyPress, Qt::Key_Up, Qt::NoModifier);
	QApplication::sendEvent(log->commandInput(), &up);
	EXPECT_EQ(log->commandInput()->text(), QString("toUpper console"));
	window.close();
}

namespace {

/// How far a colour is from another, the largest difference of a channel
int colourDistance(const QColor &a, const QColor &b)
{
	return std::max(std::abs(a.red() - b.red()), std::max(std::abs(a.green() - b.green()), std::abs(a.blue() - b.blue())));
}

/// The colour in the middle of a mark (the glossy light of Icons::light, close to its colour there)
QColor markColour(const QIcon &icon)
{
	const QImage image = icon.pixmap(12, 12).toImage();
	return image.pixelColor(image.width() / 2, image.height() / 2);
}

/// The panel of the tabs and their bar, as the window shows them
QImage bottomArea(CMainWindow &window)
{
	return window.bottomTabsPanel()->grab().toImage();
}

} // namespace

/// The editor's severities take colours of their own, apart from NeL's log levels: red errors, amber warnings, notes in the text
/// colour, on the marks of the Messages tab, of its tab, of the status bar's lines and in the Material panel; again after a theme
/// change. Review pictures in the light and the dark theme.
TEST(CUTMtledWindow, theEditorsSeveritiesTakeTheirOwnColoursInBothThemes)
{
	CWindowFixture fixture;
	CMemorySession session;
	const QString path = fixture.scratch().filePath("project/graphics/characters/fyros/fy_hof_armor.max");
	CMemoryDocument *document = createDemoDocument(path);
	const TMaterialId stone = document->findMaterial("stone_wall");
	ASSERT_NE(stone, 0u);
	SLoadMessage error = loadMessage(ProblemError, "Texture 'stone_wall.tga' is not found in the texture folders of the project.");
	error.Material = stone;
	error.MaterialName = "stone_wall";
	SLoadMessage warning = loadMessage(ProblemWarning, "The zones are shown in a check pattern, without their tiles: no tile bank was found.");
	SLoadMessage note = loadMessage(ProblemInformation, "Node 'stone_ball' gives no shape: it is a helper.");
	note.Node = "stone_ball";
	document->setLoadMessages(QVector<SLoadMessage>() << error << warning << note);
	document->setLeveledProblems(stone, QStringList() << "The texture 'stone_wall.tga' is not found." << "The alpha of the diffuse texture is not used by this shader.",
	    QVector<int>() << ProblemError << ProblemWarning);
	session.addDocument(document);
	CMainWindow window(&fixture.settings(), ViewportOpenGl);
	window.setSession(&session);
	showAt(window, 1280, 800);
	QString openError;
	ASSERT_TRUE(window.openFile(path, openError)) << openError.toStdString();
	processEvents(6);
	window.showBottomTab(CMainWindow::BottomMessages);
	window.controller()->selectMaterial(stone);
	window.showError("A message of the status bar's error line.");
	processEvents();
	QTreeWidget *tree = window.messagesPanel()->tree();
	ASSERT_EQ(tree->topLevelItemCount(), 3);
	QLabel *errorIcon = window.findChild<QLabel *>("errorIcon");
	ASSERT_TRUE(errorIcon);
	const CNoteList *notes = window.materialPanel()->noteList();
	// (the errors first, the warning last)
	const int last = notes->lines().size() - 1;
	ASSERT_GE(last, 1);
	ASSERT_EQ(notes->lineLevel(0), ProblemError);
	ASSERT_EQ(notes->lineLevel(last), ProblemWarning);

	const struct STheme
	{
		TTheme Theme;
		const char *Name;
	} themes[2] = { { ThemeLight, "light" }, { ThemeDark, "dark" } };
	for (const STheme &theme : themes)
	{
		SCOPED_TRACE(theme.Name);
		applyTheme(theme.Theme);
		processEvents();
		const QPalette palette = tree->palette();
		const QColor red = NLMTLUI::severityColour(palette, NLMTLUI::TSeverity::Error);
		const QColor amber = NLMTLUI::severityColour(palette, NLMTLUI::TSeverity::Warning);
		// a note: the "i" of information, the same as in the lines of the panels
		const QColor blue = markColour(Icons::information());
		EXPECT_GT(blue.blue(), blue.red() + 40) << blue.name().toStdString();
		EXPECT_LT(colourDistance(markColour(tree->topLevelItem(0)->icon(0)), red), 40) << markColour(tree->topLevelItem(0)->icon(0)).name().toStdString();
		EXPECT_LT(colourDistance(markColour(tree->topLevelItem(1)->icon(0)), amber), 40) << markColour(tree->topLevelItem(1)->icon(0)).name().toStdString();
		EXPECT_LT(colourDistance(markColour(tree->topLevelItem(2)->icon(0)), blue), 10) << markColour(tree->topLevelItem(2)->icon(0)).name().toStdString();
		EXPECT_LT(colourDistance(markColour(window.bottomTabs()->tabIcon(CMainWindow::BottomMessages)), red), 40) << "the tab marks the worst";
		EXPECT_LT(colourDistance(markColour(QIcon(errorIcon->pixmap(Qt::ReturnByValue))), red), 40);
		// the Material panel's error and warning in their colours, each line with the same mark
		EXPECT_EQ(notes->lineLabel(0)->palette().color(QPalette::WindowText).name().toStdString(), red.name().toStdString());
		EXPECT_EQ(notes->lineLabel(last)->palette().color(QPalette::WindowText).name().toStdString(), amber.name().toStdString());
		EXPECT_LT(colourDistance(markColour(QIcon(notes->lineMark(0)->pixmap(Qt::ReturnByValue))), red), 40);
		EXPECT_LT(colourDistance(markColour(QIcon(notes->lineMark(last)->pixmap(Qt::ReturnByValue))), amber), 40);
		bottomArea(window).save(QString("%1/severities_messages_%2.png").arg(testOutputDir(), theme.Name));
		window.statusBar()->grab().save(QString("%1/severities_status_bar_%2.png").arg(testOutputDir(), theme.Name));
		window.materialPanel()->grab(QRect(0, 0, window.materialPanel()->width(), 200)).save(QString("%1/severities_material_panel_%2.png").arg(testOutputDir(), theme.Name));
	}
	applyTheme(ThemeSystem);
	processEvents();
	window.setSession(nullptr);
	window.close();
}

/// The disk of Save and of Save All is the same picture at every size of the icon: the picture of a larger size, brought down
/// to 16 pixels, is close to the one painted at 16 pixels (the parts of the disk keep their place and size in it). The pictures
/// are asked at a device pixel ratio of 1, whatever the screen of the test has: a size is a size in pixels then.
TEST(CUTMtledWindow, theDiskOfSaveIsTheSamePictureAtEverySize)
{
	CWindowFixture fixture;
	const std::pair<const char *, QIcon> icons[] = { { "Save", Icons::save() }, { "Save All", Icons::saveAll() } };
	for (const auto &entry : icons)
	{
		const QImage small = entry.second.pixmap(QSize(16, 16), 1.0).toImage().convertToFormat(QImage::Format_ARGB32);
		ASSERT_EQ(16, small.width()) << entry.first;
		for (int size : { 20, 24, 32, 48 })
		{
			const QImage large = entry.second.pixmap(QSize(size, size), 1.0).toImage();
			ASSERT_EQ(size, large.width()) << entry.first << " at " << size;
			const QImage down = large.scaled(16, 16, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_ARGB32);
			qint64 sum = 0;
			for (int y = 0; y < 16; ++y)
			{
				for (int x = 0; x < 16; ++x)
				{
					const QColor a = small.pixelColor(x, y), b = down.pixelColor(x, y);
					sum += std::abs(a.red() - b.red()) + std::abs(a.green() - b.green()) + std::abs(a.blue() - b.blue()) + std::abs(a.alpha() - b.alpha());
				}
			}
			// the lines of one pixel of the small picture blur when a picture of 20 pixels is brought down (a mean difference
			// near 24 for Save); a disk whose parts are out of place is above 33 at every size
			const double mean = (double)sum / (16 * 16 * 4);
			EXPECT_LT(mean, 30.0) <<"the picture of " << entry.first << " at " << size << " pixels is another one than at 16 pixels (mean difference of a channel "
			                      << mean << ")";
			large.save(QString("%1/icon_%2_%3.png").arg(testOutputDir(), QString(entry.first).toLower().replace(' ', '_')).arg(size));
		}
		small.save(QString("%1/icon_%2_16.png").arg(testOutputDir(), QString(entry.first).toLower().replace(' ', '_')));
	}
}

/// The icons of the tabs of the panels, and the "i" of information, are painted at every size of the tool's icons, each a picture of its own with enough of
/// it drawn to be seen at 16 pixels; the Lights tab has the icon of the lighting. A sheet of them is written for a look: each at
/// 16, 24 and 32 pixels and at 16 pixels enlarged, on a light and on a dark ground.
TEST(CUTMtledWindow, theIconsOfTheTabsArePaintedAtEverySize)
{
	CWindowFixture fixture;
	const std::pair<const char *, QIcon> icons[] = { { "Scene", Icons::tabScene() }, { "Lights", Icons::lighting() }, { "Material", Icons::tabMaterial() },
		{ "Node", Icons::tabNode() }, { "Materials", Icons::tabMaterials() }, { "Messages", Icons::tabMessages() }, { "Console", Icons::tabConsole() },
		{ "Information", Icons::information() } };
	const int count = (int)(sizeof(icons) / sizeof(icons[0]));
	QList<QImage> small;
	for (const auto &entry : icons)
	{
		ASSERT_FALSE(entry.second.isNull()) << entry.first;
		for (int size : { 16, 20, 24, 32, 48 })
		{
			const QImage picture = entry.second.pixmap(QSize(size, size), 1.0).toImage().convertToFormat(QImage::Format_ARGB32);
			ASSERT_EQ(size, picture.width()) << entry.first << " at " << size;
			int drawn = 0;
			for (int y = 0; y < size; ++y)
				for (int x = 0; x < size; ++x)
					drawn += picture.pixelColor(x, y).alpha() > 128 ? 1 : 0;
			EXPECT_GT(drawn, size * size * 3 / 10) << entry.first << " at " << size << ": too little of it is drawn to be seen";
		}
		small.append(entry.second.pixmap(QSize(16, 16), 1.0).toImage().convertToFormat(QImage::Format_ARGB32));
	}
	// each its own picture
	for (int a = 0; a < count; ++a)
	{
		for (int b = a + 1; b < count; ++b)
		{
			int differing = 0;
			for (int y = 0; y < 16; ++y)
				for (int x = 0; x < 16; ++x)
					differing += small[a].pixel(x, y) != small[b].pixel(x, y) ? 1 : 0;
			EXPECT_GT(differing, 60) << icons[a].first << " and " << icons[b].first << " are nearly the same picture at 16 pixels";
		}
	}
	// the sheet
	const int zoom = 6, row = 16 * zoom + 12, column = 16 + 24 + 32 + 16 * zoom + 5 * 10;
	QImage sheet(column * 2, row * count, QImage::Format_ARGB32);
	QPainter painter(&sheet);
	for (int ground = 0; ground < 2; ++ground)
	{
		painter.fillRect(QRect(ground * column, 0, column, sheet.height()), ground == 0 ? QColor(0xF0, 0xF0, 0xF0) : QColor(0x35, 0x35, 0x35));
		for (int i = 0; i < count; ++i)
		{
			int x = ground * column + 10;
			const int y = i * row + 6;
			for (int size : { 16, 24, 32 })
			{
				painter.drawPixmap(x, y, icons[i].second.pixmap(QSize(size, size), 1.0));
				x += size + 10;
			}
			painter.drawImage(x, y, small[i].scaled(16 * zoom, 16 * zoom, Qt::IgnoreAspectRatio, Qt::FastTransformation));
		}
	}
	painter.end();
	EXPECT_TRUE(sheet.save(QString("%1/icons_tabs.png").arg(testOutputDir())));
}

// The left panel has the Scene panel and the Lighting panel behind two upright tabs at the left edge of the window. The Lights
// tab holds the controls of the lighting at the width of the tab, with nothing to scroll to sideways; the settings keep the tab
// shown, by its name
TEST(CUTMtledWindow, theLeftPanelHasTheSceneAndTheLightsBehindTabs)
{
	CWindowFixture fixture;
	{
		CMainWindow window(&fixture.settings(), ViewportOpenGl);
		window.setProject(fixture.project());
		showAt(window, 1280, 800);
		NLMTLUI::CTabbedPanel *tabs = window.leftTabs();
		ASSERT_TRUE(tabs != nullptr);
		EXPECT_EQ(tabs->objectName(), QString("leftPanel"));
		EXPECT_EQ(tabs->edge(), NLMTLUI::CTabbedPanel::EdgeWest);
		expectTabs(tabs, QStringList() << "scene" << "lights", QStringList() << "Scene" << "Lights");
		EXPECT_EQ(tabs->tabBar()->objectName(), QString("leftTabs"));
		EXPECT_EQ(tabs->tabIcon(1).cacheKey(), Icons::lighting().cacheKey()) << "the icon of the lighting button";
		// the strip of the tabs is at the left edge of the window's panels, above the panel of the tabs at the bottom
		EXPECT_EQ(tabs->strip()->mapTo(&window, QPoint(0, 0)).x(), window.columnsSplitter()->mapTo(&window, QPoint(0, 0)).x());
		EXPECT_EQ(tabs->mapTo(&window, QPoint(0, tabs->height())).y() + window.bottomSplitter()->handleWidth(), window.bottomTabsPanel()->mapTo(&window, QPoint(0, 0)).y());
		// Scene first, with the title line of the panel
		EXPECT_EQ(tabs->currentName(), QString("scene"));
		EXPECT_TRUE(tabs->currentPage()->isAncestorOf(window.scenePanel()));
		EXPECT_EQ(tabs->currentPage()->objectName(), QString("scenePanel"));
		EXPECT_TRUE(tabs->isTitleShown());
		EXPECT_EQ(tabs->titleLabel()->text(), QString("Scene"));
		EXPECT_FALSE(window.isLightingPanelShown());

		// the Lights tab: the Lighting panel with its controls, in a scroll area
		clickTab(tabs, 1);
		EXPECT_EQ(tabs->currentName(), QString("lights"));
		EXPECT_EQ(tabs->titleLabel()->text(), QString("Lights"));
		EXPECT_TRUE(window.isLightingPanelShown());
		CLightingPanel *panel = window.lightingPanel();
		ASSERT_TRUE(panel != nullptr);
		EXPECT_EQ(tabs->currentPage(), (QWidget *)panel);
		EXPECT_TRUE(panel->isVisible());
		EXPECT_FALSE(window.scenePanel()->isVisible());
		for (QWidget *control : QList<QWidget *>({ panel->presetCombo(), panel->resetButton(), panel->lightmapsCheck(), panel->setCheck(LightSetView),
		         panel->setCheck(LightSetScene), panel->fileMessage(), panel->lightCheck("view.key"), panel->azimuthSpinner("scene.sun") }))
		{
			ASSERT_TRUE(control != nullptr);
			EXPECT_TRUE(panel->isAncestorOf(control));
			EXPECT_TRUE(control->isVisibleTo(panel));
		}
		QScrollArea *scroll = panel->rolloutStack();
		EXPECT_EQ(scroll->objectName(), QString("lightsScroll"));
		// the rollouts take the width of the tab, which is never narrower than they can be made: nothing to scroll to sideways, at
		// the width the window gives the tab and at the least the splitter lets it have
		EXPECT_EQ(scroll->widget()->width(), scroll->viewport()->width());
		EXPECT_EQ(scroll->horizontalScrollBar()->maximum(), 0);
		window.upperSplitter()->setSizes(QList<int>() << 1 << window.upperSplitter()->width());
		processEvents();
		EXPECT_GE(scroll->viewport()->width(), scroll->widget()->minimumSizeHint().width());
		EXPECT_EQ(scroll->widget()->width(), scroll->viewport()->width());
		EXPECT_EQ(scroll->horizontalScrollBar()->maximum(), 0);
		const QRect spinner(panel->azimuthSpinner("scene.sun")->mapTo(scroll->viewport(), QPoint(0, 0)), panel->azimuthSpinner("scene.sun")->size());
		EXPECT_GE(spinner.left(), 0);
		EXPECT_LE(spinner.right(), scroll->viewport()->width()) << "the last column is inside the tab";
		window.grab().save(QString("%1/window_lights_tab.png").arg(testOutputDir()));
		window.close();
	}
	EXPECT_EQ(fixture.settings().panelTab("left"), QString("lights"));
	{
		// the tab it was left on
		CMainWindow window(&fixture.settings(), ViewportOpenGl);
		window.setProject(fixture.project());
		showAt(window, 1280, 800);
		EXPECT_EQ(window.leftTabs()->currentName(), QString("lights"));
		EXPECT_TRUE(window.isLightingPanelShown());
		clickTab(window.leftTabs(), 0);
		EXPECT_EQ(window.leftTabs()->currentName(), QString("scene"));
		EXPECT_TRUE(window.scenePanel()->isVisible());
		window.close();
	}
	EXPECT_EQ(fixture.settings().panelTab("left"), QString("scene"));
	{
		// a name the panel has no tab of: the first tab
		fixture.settings().setPanelTab("left", "browse");
		CMainWindow window(&fixture.settings(), ViewportOpenGl);
		window.setProject(fixture.project());
		showAt(window, 1280, 800);
		EXPECT_EQ(window.leftTabs()->currentName(), QString("scene"));
		window.close();
	}
}

// The panel at the right has the Material and the Node page behind two upright tabs at its outer edge: a click on a tab, the
// entries of the View menu and setEditPage all show the page, and each says the change once
TEST(CUTMtledWindow, thePanelAtTheRightHasItsPagesBehindTabs)
{
	CWindowFixture fixture;
	CMainWindow window(&fixture.settings(), ViewportOpenGl);
	window.setProject(fixture.project());
	showAt(window, 1280, 800);
	NLMTLUI::CTabbedPanel *tabs = window.editTabs();
	ASSERT_TRUE(tabs != nullptr);
	EXPECT_EQ(tabs->objectName(), QString("materialPanel"));
	EXPECT_EQ(tabs->edge(), NLMTLUI::CTabbedPanel::EdgeEast);
	expectTabs(tabs, QStringList() << "material" << "node", QStringList() << "Material" << "Node");
	EXPECT_EQ(tabs->tabBar()->objectName(), QString("editTabs"));
	EXPECT_EQ(window.findChild<QTabBar *>("editTabs"), tabs->tabBar());
	EXPECT_EQ(tabs->page(tabs->indexOf(QString("material"))), window.materialPanel());
	EXPECT_EQ(tabs->page(tabs->indexOf(QString("node"))), window.nodePage());
	// the strip of the tabs is at the right edge of the window's panels
	EXPECT_EQ(tabs->strip()->mapTo(&window, QPoint(tabs->strip()->width(), 0)).x(), window.columnsSplitter()->mapTo(&window, QPoint(window.columnsSplitter()->width(), 0)).x());
	// the tooltip of a tab is the one of its entry of the View menu, with its key
	EXPECT_EQ(tabs->tabBar()->tabToolTip(tabs->indexOf(QString("node"))), window.editPageAction(CMainWindow::PageNode)->toolTip());
	EXPECT_EQ(tabs->tabBar()->tabToolTip(tabs->indexOf(QString("material"))), window.editPageAction(CMainWindow::PageMaterial)->toolTip());

	QList<int> changes;
	QObject::connect(&window, &CMainWindow::editPageChanged, [&changes](int page) { changes.append(page); });
	EXPECT_EQ(window.editPage(), CMainWindow::PageMaterial);
	EXPECT_EQ(tabs->currentName(), QString("material"));
	EXPECT_TRUE(window.editPageAction(CMainWindow::PageMaterial)->isChecked());
	EXPECT_EQ(tabs->titleLabel()->text(), QString("Material"));

	clickTab(tabs, tabs->indexOf(QString("node")));
	EXPECT_EQ(window.editPage(), CMainWindow::PageNode);
	EXPECT_EQ(tabs->currentPage(), window.nodePage());
	EXPECT_TRUE(window.editPageAction(CMainWindow::PageNode)->isChecked());
	EXPECT_FALSE(window.editPageAction(CMainWindow::PageMaterial)->isChecked());
	EXPECT_EQ(tabs->titleLabel()->text(), QString("Node"));
	EXPECT_EQ(changes, QList<int>() << (int)CMainWindow::PageNode);
	// the same tab again: nothing changes, and the panel does not fold
	clickTab(tabs, tabs->indexOf(QString("node")));
	EXPECT_FALSE(tabs->isFolded());
	EXPECT_EQ(changes.size(), 1);

	window.setEditPage(CMainWindow::PageMaterial);
	EXPECT_EQ(tabs->currentName(), QString("material"));
	EXPECT_EQ(tabs->currentPage(), window.materialPanel());
	EXPECT_TRUE(window.editPageAction(CMainWindow::PageMaterial)->isChecked());
	window.setEditPage(CMainWindow::PageMaterial);
	window.editPageAction(CMainWindow::PageNode)->trigger();
	EXPECT_EQ(tabs->currentName(), QString("node"));
	EXPECT_EQ(changes, QList<int>() << (int)CMainWindow::PageNode << (int)CMainWindow::PageMaterial << (int)CMainWindow::PageNode);
	window.close();
}
