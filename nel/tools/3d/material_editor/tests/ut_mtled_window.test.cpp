/**
 * \file ut_mtled_window.test.cpp
 * \brief The main window on the offscreen platform: the proportions of the sketch, the panels and
 * their seams, the message without a project. Pictures of the window go to the build tree.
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
#include <QLabel>
#include <QListView>
#include <QPushButton>
#include <QSettings>
#include <QSplitter>
#include <QStackedWidget>
#include <QTreeView>
#include <QUndoGroup>
#include <QUndoStack>

#include "editor_settings.h"
#include "project.h"
#include "test_tree.h"
#include "ui/folder_tree_model.h"
#include "ui/material_list_model.h"
#include "ui/material_panel.h"
#include "ui/materials_panel.h"
#include "ui/model_list_model.h"
#include "ui/main_window.h"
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
	CProject project() const { return CProject::discover(m_Scratch.filePath("project"), QString(), QString()); }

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

	// the sketch: three columns, the left a quarter, the right 30 percent, the view the rest
	const QList<int> columns = window.columnsSplitter()->sizes();
	ASSERT_EQ(columns.size(), 3);
	EXPECT_NEAR(share(columns, 0), 0.25, 0.02);
	EXPECT_NEAR(share(columns, 2), 0.30, 0.02);
	EXPECT_NEAR(share(columns, 1), 0.45, 0.02);
	// Browse, Models, Materials stacked
	const QList<int> left = window.leftSplitter()->sizes();
	ASSERT_EQ(left.size(), 3);
	for (int size : left)
		EXPECT_GT(size, height / 6);
	// the view fills the centre while Multi/Sub-Object and the timeline are hidden
	EXPECT_FALSE(window.isMultiSubVisible());
	EXPECT_FALSE(window.isTimelineVisible());
	EXPECT_GT(window.viewportArea()->height(), height / 2);

	const QImage picture = window.grab().toImage();
	EXPECT_EQ(picture.size(), QSize(width, height));
	picture.save(QString("%1/window_%2x%3.png").arg(testOutputDir()).arg(width).arg(height));

	// Multi/Sub-Object under the view when shown, in the proportions of the sketch
	window.setMultiSubVisible(true);
	QApplication::processEvents();
	const QList<int> centre = window.centreSplitter()->sizes();
	ASSERT_EQ(centre.size(), 3);
	EXPECT_GT(centre[0], centre[2]);
	EXPECT_GT(centre[2], height / 6);
	window.grab().save(QString("%1/window_%2x%3_multisub.png").arg(testOutputDir()).arg(width).arg(height));
	window.close();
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

TEST(CUTMtledWindow, browseAndSelect)
{
	CWindowFixture fixture;
	CMainWindow window(&fixture.settings(), ViewportOpenGl);
	QStringList activated;
	QObject::connect(&window, &CMainWindow::modelActivated, [&activated](const QString &path) { activated.append(path); });
	window.setProject(fixture.project());
	showAt(window, 1280, 800);

	// the graphics folder at the top, selected as nothing was before
	EXPECT_EQ(window.folderModel()->rowCount(), 1);
	EXPECT_EQ(window.currentFolder(), fixture.scratch().filePath("project/graphics"));
	EXPECT_EQ(window.modelList()->rowCount(), 0);

	QString error;
	ASSERT_TRUE(window.openPath(fixture.scratch().filePath("project/graphics/characters/fyros"), error)) << error.toStdString();
	EXPECT_EQ(window.modelList()->rowCount(), 4);
	EXPECT_TRUE(activated.isEmpty());
	ASSERT_TRUE(window.selectModel("tree.obj"));
	ASSERT_EQ(activated.size(), 1);
	EXPECT_EQ(activated[0], fixture.scratch().filePath("project/graphics/characters/fyros/tree.obj"));
	EXPECT_EQ(window.currentModel(), activated[0]);

	// a model file given directly
	ASSERT_TRUE(window.openPath(fixture.scratch().filePath("project/graphics/landscape/canopy.max"), error)) << error.toStdString();
	EXPECT_EQ(window.currentFolder(), fixture.scratch().filePath("project/graphics/landscape"));
	EXPECT_EQ(activated.last(), fixture.scratch().filePath("project/graphics/landscape/canopy.max"));

	// refusals name the reason
	EXPECT_FALSE(window.openPath(fixture.scratch().filePath("project/.nel"), error));
	EXPECT_TRUE(error.contains("outside the graphics folder"));
	EXPECT_FALSE(window.openPath(fixture.scratch().filePath("project/graphics/characters/fyros/notes.txt"), error));
	EXPECT_TRUE(error.contains("not a model file"));
	EXPECT_FALSE(window.openPath(fixture.scratch().filePath("project/graphics/missing.max"), error));
	EXPECT_TRUE(error.contains("does not exist"));
	EXPECT_FALSE(window.selectModel("missing.max"));

	// a state mark set by the document shows in Models
	window.setModelState(fixture.scratch().filePath("project/graphics/landscape/canopy.max"), ModelDirty, QString());
	EXPECT_EQ(window.modelList()->fileState(fixture.scratch().filePath("project/graphics/landscape/canopy.max")), ModelDirty);
	window.close();
}

TEST(CUTMtledWindow, noProjectShowsTheRule)
{
	CWindowFixture fixture;
	fixture.scratch().make(QStringList() << "bare/model.max");
	const CProject project = CProject::discover(fixture.scratch().filePath("bare/model.max"), QString(), QString());
	if (project.canBrowse())
		GTEST_SKIP() << "a folder above the build tree contains '.nel'";
	CMainWindow window(&fixture.settings(), ViewportOpenGl);
	window.setProject(project);
	showAt(window, 1280, 800);
	EXPECT_EQ(window.folderModel()->rowCount(), 0);
	EXPECT_EQ(window.modelList()->rowCount(), 0);
	EXPECT_TRUE(window.browseMessage()->isVisible());
	EXPECT_TRUE(window.browseMessage()->text().contains(".nel"));
	EXPECT_TRUE(window.browseMessage()->text().contains("--root"));
	EXPECT_TRUE(window.browseMessage()->text().contains("--graphics"));
	EXPECT_EQ(window.errorText(), project.problem());
	QString error;
	EXPECT_FALSE(window.openPath(fixture.scratch().filePath("bare/model.max"), error));
	window.grab().save(QString("%1/window_no_project.png").arg(testOutputDir()));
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

	// the Material panel: title, the rollouts of the script, Revert and Save follow the actions
	CMaterialPanel *panel = window.materialPanel();
	EXPECT_EQ(panel->title(), QString("No material selected"));
	EXPECT_EQ(panel->rolloutStack()->count(), 8);
	EXPECT_FALSE(panel->saveButton()->isEnabled());
	EXPECT_FALSE(window.saveAction()->toolTip().isEmpty());
	int saves = 0;
	QObject::connect(&window, &CMainWindow::saveRequested, [&saves]() { ++saves; });
	window.saveAction()->setEnabled(true);
	EXPECT_TRUE(panel->saveButton()->isEnabled());
	panel->saveButton()->click();
	EXPECT_EQ(saves, 1);

	// Multi/Sub-Object and the timeline: containers that show and hide
	window.setMultiSubContent(new QLabel("slots"));
	window.setMultiSubVisible(true);
	EXPECT_TRUE(window.isMultiSubVisible());
	window.setMultiSubVisible(false);
	EXPECT_FALSE(window.isMultiSubVisible());
	window.setTimelineContent(new QLabel("timeline"));
	window.setTimelineVisible(true);
	EXPECT_TRUE(window.isTimelineVisible());

	// undo: one stack per document in the group, the actions follow the active one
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

	// the Materials panel takes the document's model
	CPlaceholderMaterialList list;
	CPlaceholderMaterialList::SEntry entry;
	entry.Id = 5;
	entry.Name = "bark";
	entry.Colour = QColor(90, 60, 30);
	list.setEntries(QVector<CPlaceholderMaterialList::SEntry>() << entry);
	window.materialsPanel()->setModel(&list);
	QList<quint64> selected;
	QObject::connect(&window, &CMainWindow::materialSelected, [&selected](quint64 id) { selected.append(id); });
	EXPECT_TRUE(window.materialsPanel()->selectMaterial(5));
	ASSERT_EQ(selected.size(), 1);
	EXPECT_EQ(selected[0], 5u);
	window.grab().save(QString("%1/window_panels.png").arg(testOutputDir()));
	window.materialsPanel()->setModel(window.placeholderMaterials());
	window.close();
}
