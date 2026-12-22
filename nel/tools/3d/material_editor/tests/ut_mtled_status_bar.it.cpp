/**
 * \file ut_mtled_status_bar.it.cpp
 * \brief The status bar: one message at a time, each thing said once: what passes over what waits, the most serious first; the one
 * line of a load, of a save and of a calculation of lightmaps.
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
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QSettings>
#include <QStatusBar>
#include <QTabBar>
#include <QTimer>
#include <QToolButton>

#include "doc/document.h"
#include "doc/material_node.h"
#include "editor_settings.h"
#include "integration_support.h"
#include "test_events.h"
#include "test_tree.h"
#include "ui/main_window.h"
#include "ui/messages_panel.h"
#include "ui/session_controller.h"
#include "widgets/elided_label.h"

namespace {

/// Every text the status bar shows now, from its left end to its right one.
QStringList shownTexts(CMainWindow *window)
{
	QStringList texts;
	if (!window->statusBar()->currentMessage().isEmpty())
		texts << window->statusBar()->currentMessage();
	for (QWidget *widget : window->statusBar()->findChildren<QWidget *>())
	{
		if (!widget->isVisible())
			continue;
		if (QLabel *label = qobject_cast<QLabel *>(widget))
			texts << label->text();
		else if (NLMTLUI::CElidedLabel *elided = qobject_cast<NLMTLUI::CElidedLabel *>(widget))
			texts << elided->text();
		else if (QToolButton *button = qobject_cast<QToolButton *>(widget))
			texts << button->text();
	}
	texts.removeAll(QString());
	return texts;
}

void writeText(const QString &path, const char *text)
{
	QFile file(path);
	ASSERT_TRUE(file.open(QIODevice::WriteOnly));
	file.write(text);
}

} // namespace

// What waits for the user is there until it is dismissed, the errors before the warnings; what passes stands over it for its time and
// it comes back; one that comes takes the place of what passes. The text has the room of the bar, its buttons beside it
TEST(CUTMtledStatusBar, oneMessageAtATime)
{
	CScratchDir scratch;
	QSettings store(scratch.filePath("settings.ini"), QSettings::IniFormat);
	CEditorSettings settings(&store);
	CMainWindow window(&settings, ViewportOpenGl);
	window.resize(1280, 800);
	window.show();
	processEvents();
	window.statusBar()->clearMessage();
	window.clearError();
	EXPECT_EQ(QStringList(), shownTexts(&window));

	window.showMessage(ProblemWarning, "save", "The first thing.", "The first thing, in full.");
	EXPECT_EQ(QStringList() << "The first thing." << "Dismiss", shownTexts(&window));
	// what passes stands over it
	window.showHint("Passing.", 60000);
	EXPECT_EQ(QStringList("Passing."), shownTexts(&window));
	window.statusBar()->clearMessage();
	EXPECT_EQ(QStringList() << "The first thing." << "Dismiss", shownTexts(&window));
	// what comes to wait is seen at once
	window.showHint("Passing.", 60000);
	window.showError("An error.");
	EXPECT_EQ(QStringList() << "An error." << "+1" << "Dismiss", shownTexts(&window));
	// a later warning stands behind the error; one on the same matter takes the place of the earlier one
	window.showMessage(ProblemWarning, "save", "The second thing.", "The second thing, in full.");
	EXPECT_EQ(QStringList() << "An error." << "+1" << "Dismiss", shownTexts(&window));
	TProblemLevel level;
	EXPECT_EQ("An error.", window.messageText(&level).toStdString());
	EXPECT_EQ(ProblemError, level);
	EXPECT_EQ(QStringList("An error."), window.pendingErrors());
	QToolButton *dismiss = window.findChild<QToolButton *>("dismissError");
	QLabel *mark = window.findChild<QLabel *>("errorIcon");
	const QImage red = mark->pixmap(Qt::ReturnByValue).toImage();
	dismiss->click();
	EXPECT_EQ(QStringList() << "The second thing." << "Dismiss", shownTexts(&window));
	EXPECT_NE(red, mark->pixmap(Qt::ReturnByValue).toImage()) << "a warning has the mark of a warning";
	EXPECT_TRUE(window.errorText().isEmpty()) << "a warning is no error";
	window.clearMessages("save");
	EXPECT_EQ(QStringList(), shownTexts(&window));
	// one that goes by itself
	window.showMessage(ProblemWarning, "load", "For a while.", "For a while.", 60000);
	EXPECT_EQ(QStringList() << "For a while." << "Show" << "Dismiss", shownTexts(&window));
	QTimer *timer = window.findChild<QTimer *>("statusMessageTimer");
	ASSERT_TRUE(timer && timer->isActive());
	timer->start(0);
	processEvents();
	processEvents();
	EXPECT_EQ(QStringList(), shownTexts(&window));

	// the room of the bar: a long text is cut at its end, its buttons right after it and inside the bar
	const int least = window.minimumSizeHint().width();
	window.showError(QString("A long message, ").repeated(40));
	processEvents();
	NLMTLUI::CElidedLabel *text = window.findChild<NLMTLUI::CElidedLabel *>("errorLabel");
	EXPECT_TRUE(text->isElided());
	EXPECT_GT(text->width(), 1000);
	EXPECT_EQ(least, window.minimumSizeHint().width()) << "a long message widens the window";
	EXPECT_LE(dismiss->mapTo(window.statusBar(), QPoint(dismiss->width(), 0)).x(), window.statusBar()->width());
	window.showError("A short one.");
	processEvents();
	EXPECT_FALSE(text->isElided());
	EXPECT_LT(dismiss->mapTo(window.statusBar(), QPoint(0, 0)).x(), 300);
	window.close();
}

// A load with errors is one line: the file once, the counts once, the first problem; Show leads to the rest. One with nothing wrong
// passes. Another scene takes the line away
TEST(CUTMtledStatusBar, aLoadIsOneLine)
{
	CEditorFixture f;
	QString error;
	f.Project.writeObjModel("props/crate.obj");
	writeText(f.Project.file("props/lost.mtl"), "newmtl Bark\nKd 0.5 0.4 0.3\nmap_Kd bark_lost.png\n\nnewmtl Moss\nKd 0.2 0.5 0.2\nmap_Kd moss_lost.png\n");
	writeText(f.Project.file("props/lost.obj"), "mtllib lost.mtl\no Stump\nv 0 0 0\nv 1 0 0\nv 0 1 0\nv 0 0 1\nvt 0 0\nvt 1 0\nvt 0 1\n"
	                                            "vn 0 0 1\nusemtl Bark\nf 1/1/1 2/2/1 3/3/1\nusemtl Moss\nf 1/1/1 3/3/1 4/1/1\n");
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	f.window()->clearError();
	ASSERT_TRUE(f.open("props/crate.obj", error)) << error.toStdString();
	EXPECT_EQ(QStringList("crate.obj open"), shownTexts(f.window()));
	ASSERT_TRUE(f.open("props/lost.obj", error)) << error.toStdString();
	EXPECT_EQ(QStringList() << "lost.obj open: 2 errors. 2 textures of 2 materials are not found." << "Show" << "Dismiss", shownTexts(f.window()));
	EXPECT_EQ(1, shownTexts(f.window()).join(" ").count("lost.obj"));
	// (the whole of it in its tooltip)
	const QString tip = f.window()->findChild<QWidget *>("errorLabel")->toolTip();
	EXPECT_TRUE(tip.contains("bark_lost.png")) << tip.toStdString();
	f.window()->loadMessagesButton()->click();
	EXPECT_EQ((int)CMainWindow::BottomMessages, f.window()->bottomTabs()->currentIndex());
	ASSERT_TRUE(f.open("props/crate.obj", error)) << error.toStdString();
	EXPECT_EQ(QStringList("crate.obj open"), shownTexts(f.window()));
	f.window()->statusBar()->clearMessage();
	EXPECT_EQ(QStringList(), shownTexts(f.window())) << "the message of the scene before is still there";
	// a file that does not open: named once, its place in the tooltip
	writeText(f.Project.file("props/broken.max"), "no scene");
	EXPECT_FALSE(f.open("props/broken.max", error));
	const QString said = shownTexts(f.window()).value(0);
	EXPECT_TRUE(said.startsWith("broken.max cannot be opened: it ")) << said.toStdString();
	EXPECT_EQ(1, said.count("broken.max")) << said.toStdString();
	const QString whole = f.window()->findChild<QWidget *>("errorLabel")->toolTip();
	EXPECT_TRUE(whole.contains("props")) << whole.toStdString();
}

// A save is one line as well: that it went well, with what became of the files, passes; what was not written waits
TEST(CUTMtledStatusBar, aSaveIsOneLine)
{
	{
		CEditorFixture f;
		QString error;
		const QString model = f.Project.writeObjModel("props/crate.obj");
		// an alpha argument that takes RGB: the record of 'Stone' reads and its material does not build
		writeText(model + ".nel.gltf", "{\"asset\":{\"version\":\"2.0\"},\"materials\":[{\"name\":\"Stone\",\"extras\":{\"nel_material_script\":{\"version\":15,\"iAlphaArg0Operand_1\":1}}}]}");
		ASSERT_TRUE(f.start(error)) << error.toStdString();
		ASSERT_TRUE(f.open("props/crate.obj", error)) << error.toStdString();
		f.window()->clearError();
		ASSERT_TRUE(f.controller()->selectMaterial(f.material("Wood")));
		f.target()->requestEdit(NLMTL::CParamKey(NLMTL::P_bTwoSided), NLMTL::CParamValue::fromBool(true), SInteraction::single());
		f.window()->saveAction()->trigger();
		ASSERT_FALSE(f.active()->isDirty()) << f.window()->errorText().toStdString();
		EXPECT_EQ(QStringList() << "crate.obj saved, but the material 'Stone' was not written." << "Dismiss", shownTexts(f.window()));
		TProblemLevel level;
		EXPECT_TRUE(f.window()->messageText(&level).contains("its parameters do not build")) << "the reason is not in the whole of it";
		EXPECT_EQ(ProblemWarning, level);
		EXPECT_TRUE(f.window()->errorText().isEmpty()) << f.window()->errorText().toStdString();
	}
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed for the .max file";
	CEditorFixture f;
	QString error;
	const QString file = NLMTLCORPUS::Building, name = QFileInfo(file).fileName();
	ASSERT_TRUE(f.Project.copyCorpusFile(file, error)) << error.toStdString();
	ASSERT_TRUE(f.start(error)) << error.toStdString();
	ASSERT_TRUE(f.open(file, error)) << error.toStdString();
	f.window()->clearError();
	NLMTLDOC::CDocument *doc = f.document();
	for (NLMTLDOC::TNodeId id : doc->nodeIds())
	{
		if (doc->node(id)->kind() != NLMTLDOC::NodeNel)
			continue;
		f.controller()->selectMaterial(id);
		break;
	}
	const char *said[] = { " saved. The backup '%1.bak' holds the file as it was before this save.", " saved." };
	for (const char *what : said)
	{
		f.target()->requestEdit(NLMTL::CParamKey(NLMTL::P_bTwoSided), NLMTL::CParamValue::fromBool(!f.target()->params().bTwoSided), SInteraction::single());
		f.window()->saveAction()->trigger();
		ASSERT_FALSE(doc->isDirty()) << f.window()->errorText().toStdString();
		EXPECT_EQ(QStringList(name + QString(what).replace("%1", name)), shownTexts(f.window()));
	}
}
