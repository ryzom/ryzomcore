/**
 * \file ut_mtled_notice_bar.test.cpp
 * \brief The notices above the view (CFileNoticeBar, CViewColumn): their order, their buttons beside or under the text, the room the
 * view gives them at once; in the window the file changed on disk and the save that failed, with either page of the panel at the
 * right and with nothing selected.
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
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QStackedWidget>
#include <QToolTip>

#include "editor_settings.h"
#include "memory_document.h"
#include "test_events.h"
#include "test_tree.h"
#include "theme.h"
#include "ui/main_window.h"
#include "ui/material_panel.h"
#include "ui/notice_bar.h"
#include "ui/session_controller.h"

namespace {

SFileNotice notice(const QString &id, TProblemLevel level, const QString &text, const QStringList &actions)
{
	SFileNotice made;
	made.Id = id;
	made.Level = level;
	made.Text = text;
	made.ToolTip = text + " In full.";
	for (const QString &action : actions)
	{
		SFileNotice::SAction one;
		one.Id = action;
		one.Text = action;
		made.Actions << one;
	}
	return made;
}

/// Whether the notices stand at the top of the column of the view at its width, and the view has the rest of it.
void expectAboveTheView(CMainWindow &window)
{
	CFileNoticeBar *bar = window.fileNotices();
	QWidget *view = window.viewportArea(), *column = view->parentWidget();
	ASSERT_EQ(bar->parentWidget(), column);
	EXPECT_TRUE(bar->isVisible());
	EXPECT_EQ(QPoint(0, 0), bar->pos());
	EXPECT_EQ(view->width(), bar->width());
	EXPECT_EQ(column->width(), bar->width());
	EXPECT_EQ(bar->heightForWidth(bar->width()), bar->height());
	EXPECT_EQ(bar->height(), view->y());
	EXPECT_EQ(column->height(), view->y() + view->height());
}

} // namespace

// Errors stand over warnings, each in the order it came; one given again changes in its place; the view under them has its new
// height at once, without a pass of the event loop, and all of the column when the last one goes
TEST(CUTMtledNoticeBar, theNoticesTakeTheirHeightOfTheViewAtOnce)
{
	CFileNoticeBar *bar = new CFileNoticeBar();
	QWidget *view = new QWidget();
	CViewColumn column(bar, view);
	column.resize(600, 400);
	column.show();
	processEvents();
	EXPECT_FALSE(bar->isVisible());
	EXPECT_EQ(QRect(0, 0, 600, 400), view->geometry());

	bar->setNotice(notice("first", ProblemWarning, "The first thing.", { "do", "leave" }));
	EXPECT_EQ(QSize(600, 400 - bar->height()), view->size());
	EXPECT_GT(bar->height(), 20);
	const int one = bar->height();
	bar->setNotice(notice("second", ProblemWarning, "The second thing.", { "do" }));
	bar->setNotice(notice("bad", ProblemError, "What failed.", { "again" }));
	QStringList ids;
	for (const SFileNotice &shown : bar->notices())
		ids << shown.Id;
	EXPECT_EQ(QStringList() << "bad" << "first" << "second", ids);
	EXPECT_EQ(3 * one, bar->height());
	EXPECT_EQ(QRect(0, 3 * one, 600, 400 - 3 * one), view->geometry());

	// the same notice with another text: its place and its buttons stay
	QPushButton *button = bar->row("first")->button("do");
	ASSERT_TRUE(button);
	SFileNotice changed = notice("first", ProblemWarning, "The first thing, changed.", { "do", "leave" });
	changed.Actions[0].Enabled = false;
	bar->setNotice(changed);
	EXPECT_EQ(button, bar->row("first")->button("do"));
	EXPECT_FALSE(button->isEnabled());
	EXPECT_EQ("The first thing, changed.", bar->row("first")->text()->text().toStdString());
	EXPECT_EQ("firstText", bar->row("first")->text()->objectName().toStdString());

	// what a button is said by: the notice and the action
	QStringList pressed;
	QObject::connect(bar, &CFileNoticeBar::triggered, [&pressed, bar](const QString &id, const QString &action) {
		pressed << id + ":" + action;
		bar->clearNotice(id);
	});
	clickAt(bar->row("bad")->button("again"));
	EXPECT_EQ(QStringList() << "bad:again", pressed);
	EXPECT_FALSE(bar->hasNotice("bad"));
	EXPECT_EQ(2 * one, view->y());
	clickAt(bar->row("second")->button("do"));
	bar->clearNotice("first");
	EXPECT_FALSE(bar->isVisible());
	EXPECT_EQ(QRect(0, 0, 600, 400), view->geometry());
}

// In a narrow column the buttons stand under the text, which has the width of the row then; everything stays inside the row, and a
// column that is low gives the view what is left
TEST(CUTMtledNoticeBar, theButtonsGoUnderTheTextInANarrowColumn)
{
	CFileNoticeBar *bar = new CFileNoticeBar();
	QWidget *view = new QWidget();
	CViewColumn column(bar, view);
	column.resize(700, 300);
	column.show();
	bar->setNotice(notice("disk", ProblemWarning, "a_scene_with_a_name.max changed on disk. Overwrite keeps no copy of the version on disk.", { "Reload", "Overwrite" }));
	processEvents();
	CFileNoticeRow *row = bar->row("disk");
	const auto inside = [row]() {
		EXPECT_TRUE(row->rect().contains(row->text()->geometry())) << row->text()->x() << "," << row->text()->y() << " " << row->text()->width() << "x" << row->text()->height();
		for (const char *name : { "Reload", "Overwrite" })
			EXPECT_TRUE(row->rect().contains(row->button(name)->geometry())) << name;
		EXPECT_FALSE(row->text()->geometry().intersects(row->button("Reload")->geometry()));
	};
	inside();
	EXPECT_LT(row->button("Reload")->y(), row->text()->geometry().bottom()) << "beside the text";
	for (int width : { 420, 300, 230, 200 })
	{
		SCOPED_TRACE(width);
		column.resize(width, 300);
		inside();
		EXPECT_EQ(width, bar->width());
		EXPECT_EQ(300, view->y() + view->height());
	}
	EXPECT_GT(row->button("Reload")->y(), row->text()->geometry().bottom()) << "under the text";
	// (the column asks for no more than it did without a notice: a window at its least size does not grow by one)
	EXPECT_EQ(QSize(200, 150), column.minimumSize());
	column.resize(200, 150);
	inside();
	EXPECT_GT(view->height(), 40);
	// a click on the text shows the whole of it at once
	sendMouse(row->text(), QEvent::MouseButtonPress, QPoint(4, 4), Qt::LeftButton, Qt::LeftButton);
	EXPECT_TRUE(QToolTip::text().contains("In full.")) << QToolTip::text().toStdString();
	QToolTip::hideText();
}

// The file changed on disk is said above the view at its width, whichever page the panel at the right shows and whether or not a
// material is selected; the pages of that panel have nothing of it. The view has its new size as soon as the notice is there
TEST(CUTMtledNoticeBar, theFileOnDiskIsSaidAboveTheViewWhateverIsShown)
{
	CScratchDir scratch;
	QSettings store(scratch.filePath("settings.ini"), QSettings::IniFormat);
	CEditorSettings settings(&store);
	makeTestProject(scratch);
	const QString path = scratch.filePath("project/graphics/characters/fyros/fy_hof_armor.max");
	CMemoryDocument *document = createDemoDocument(path);
	CMemorySession session;
	session.addDocument(document);
	CMainWindow window(&settings, ViewportOpenGl);
	window.setSession(&session);
	window.setProject(CProject::stated(scratch.filePath("project"), QString()));
	window.resize(1280, 800);
	window.show();
	QString error;
	ASSERT_TRUE(window.openFile(path, error)) << error.toStdString();
	processEvents(6);
	const QSize whole = window.viewportArea()->size();
	const QSize outer = window.size();
	EXPECT_FALSE(window.fileNotices()->isVisible());
	for (const TTheme theme : { ThemeLight, ThemeDark })
	{
		applyTheme(theme);
		processEvents();
		for (const CMainWindow::TEditPage page : { CMainWindow::PageMaterial, CMainWindow::PageNode })
		{
			for (const bool selected : { true, false })
			{
				SCOPED_TRACE(QString("page %1, %2, theme %3").arg(page).arg(selected ? "a material selected" : "nothing selected").arg(theme).toStdString());
				window.controller()->selectMaterial(selected ? document->findMaterial("stone_wall") : 0);
				window.setEditPage(page);
				processEvents();
				document->simulateDiskChange(true);
				emit window.windowActivated();
				// (no event is processed here: the size is there at once)
				ASSERT_TRUE(window.fileNotices()->hasNotice("diskNotice"));
				expectAboveTheView(window);
				EXPECT_EQ(whole.width(), window.viewportArea()->width());
				EXPECT_EQ(whole.height() - window.fileNotices()->height(), window.viewportArea()->height());
				EXPECT_EQ(outer, window.size());
				CFileNoticeRow *row = window.fileNotices()->row("diskNotice");
				EXPECT_EQ("fy_hof_armor.max changed on disk; it has no edits here.", row->text()->text().toStdString());
				EXPECT_EQ(ProblemWarning, row->notice().Level);
				EXPECT_TRUE(row->button("reloadButton")->isEnabled());
				EXPECT_FALSE(row->button("overwriteButton")->isEnabled()) << "no edits";
				// amber, of the theme in force
				const QColor ground = row->palette().color(QPalette::Window);
				EXPECT_GT(ground.red(), ground.blue() + 30) << ground.name().toStdString();
				EXPECT_EQ(theme == ThemeDark, ground.lightness() < 128) << ground.name().toStdString();
				EXPECT_TRUE(window.materialPanel()->findChild<QWidget *>("reloadButton") == nullptr);
				// Reload is the end of it, on the page that is shown
				document->simulateDiskChange(false);
				clickAt(row->button("reloadButton"));
				EXPECT_FALSE(window.fileNotices()->isVisible());
				EXPECT_EQ(page, window.editPage());
				EXPECT_EQ(whole, window.viewportArea()->size());
			}
		}
	}
	applyTheme(ThemeSystem);
	window.setSession(nullptr);
	window.close();
}
