/**
 * \file ut_mtled_notes.test.cpp
 * \brief The notes of a panel (CNoteList): a line each with the mark of its level, the whole text behind it, the texts in full
 * behind Details; the few words of a read-only reason (readOnlyNote); and the long tooltips of the window, wrapped as they are
 * shown (CToolTipWrapper).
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
#include <QHelpEvent>
#include <QLabel>
#include <QMenu>
#include <QPlainTextEdit>
#include <QTabBar>
#include <QToolButton>
#include <QToolTip>
#include <QVBoxLayout>

#include "icons.h"
#include "test_events.h"
#include "ui/note_list.h"
#include "ui/tool_tips.h"
#include "widgets/elided_label.h"

namespace {

QImage markImage(const QPixmap &pixmap)
{
	return pixmap.toImage().convertToFormat(QImage::Format_ARGB32);
}

/// The tooltip the application shows for a point of a widget
QString toolTipAt(QWidget *widget, const QPoint &at)
{
	QToolTip::hideText();
	QHelpEvent help(QEvent::ToolTip, at, widget->mapToGlobal(at));
	QApplication::sendEvent(widget, &help);
	return QToolTip::text();
}

} // namespace

// Errors, then warnings, then information, a line each with its mark: what a line leaves out is its tooltip and that of its mark.
// Details is offered for an error or a warning that says more than its line, and opens every text in full
TEST(CUTMtledNotes, aLineForEachNoteWithTheRestBehindIt)
{
	QWidget panel;
	QVBoxLayout *layout = new QVBoxLayout(&panel);
	CNoteList *list = new CNoteList("notes", &panel);
	layout->addWidget(list);
	layout->addStretch(1);
	panel.resize(300, 400);
	panel.show();
	EXPECT_TRUE(list->isHidden()) << "a list without a note takes no room";
	EXPECT_TRUE(list->fullText().isEmpty());

	QVector<SNote> notes;
	notes << SNote(ProblemInformation, "Shown with its lightmaps", "Lightmaps is on: the view shows the lightmaps.");
	notes << SNote(ProblemError, "Texture 1: 'a.tga' is not found", "Texture 1 of 'Wood': 'a.tga' is not found: choose it again.", "[rule 4] a.tga");
	notes << SNote(ProblemWarning, "The export stops here");
	list->setNotes(notes);
	processEvents();
	EXPECT_TRUE(list->isVisible());
	ASSERT_EQ(QStringList() << "Texture 1: 'a.tga' is not found" << "The export stops here" << "Shown with its lightmaps", list->lines());
	EXPECT_EQ(ProblemError, list->lineLevel(0));
	EXPECT_EQ(ProblemWarning, list->lineLevel(1));
	EXPECT_EQ(ProblemInformation, list->lineLevel(2));
	// the rest of each: the tooltip of the line and of its mark; a line that says everything has the words of its line on its mark
	EXPECT_EQ("Texture 1 of 'Wood': 'a.tga' is not found: choose it again.\n[rule 4] a.tga", list->lineToolTip(0).toStdString());
	EXPECT_EQ(list->lineToolTip(0), list->lineMark(0)->toolTip());
	EXPECT_TRUE(list->lineToolTip(1).isEmpty()) << list->lineToolTip(1).toStdString();
	EXPECT_EQ("The export stops here", list->lineMark(1)->toolTip().toStdString());
	EXPECT_EQ("Lightmaps is on: the view shows the lightmaps.", list->lineToolTip(2).toStdString());
	// the marks: the lights of an error and of a warning, the "i" of information, each another picture
	const QImage error = markImage(list->lineMark(0)->pixmap(Qt::ReturnByValue)), warning = markImage(list->lineMark(1)->pixmap(Qt::ReturnByValue)),
	             information = markImage(list->lineMark(2)->pixmap(Qt::ReturnByValue));
	EXPECT_FALSE(error.isNull());
	EXPECT_NE(error, warning);
	EXPECT_NE(error, information);
	EXPECT_NE(warning, information);
	EXPECT_EQ(markImage(CNoteList::mark(ProblemInformation, list->palette())), information);

	// Details: every text in full, to read and to copy
	ASSERT_TRUE(list->hasDetails());
	EXPECT_TRUE(list->detailsButton()->isVisible());
	EXPECT_FALSE(list->detailsBox()->isVisible());
	list->detailsButton()->click();
	EXPECT_TRUE(list->detailsBox()->isVisible());
	EXPECT_TRUE(list->detailsBox()->isReadOnly());
	EXPECT_TRUE(list->detailsBox()->toPlainText().startsWith(list->lineToolTip(0))) << list->detailsBox()->toPlainText().toStdString();
	EXPECT_TRUE(list->detailsBox()->toPlainText().contains(list->lineToolTip(2)));
	list->detailsButton()->click();
	EXPECT_FALSE(list->detailsBox()->isVisible());

	// a click on a line, and on its mark, shows its tooltip at once
	sendMouse(list->lineLabel(0), QEvent::MouseButtonPress, QPoint(4, 4), Qt::LeftButton, Qt::LeftButton);
	EXPECT_TRUE(QToolTip::text().contains("choose it again")) << QToolTip::text().toStdString();
	QToolTip::hideText();
	sendMouse(list->lineMark(2), QEvent::MouseButtonPress, QPoint(4, 4), Qt::LeftButton, Qt::LeftButton);
	EXPECT_TRUE(QToolTip::text().contains("Lightmaps is on")) << QToolTip::text().toStdString();
	QToolTip::hideText();

	// information alone offers no details: its line has it
	list->setNotes(QVector<SNote>() << notes[0]);
	EXPECT_FALSE(list->hasDetails());
	list->setNotes(QVector<SNote>());
	EXPECT_TRUE(list->isHidden());
	EXPECT_TRUE(list->lines().isEmpty());
}

// Many notes keep the list short: the errors past the last line are counted there, the information becomes one line as soon as
// there are more than two; the tooltip of a count has every text it stands for, and Details all of them
TEST(CUTMtledNotes, manyNotesAreCounted)
{
	CNoteList list("notes");
	QVector<SNote> notes;
	for (int i = 1; i <= CNoteList::MaxLines + 2; ++i)
		notes << SNote(ProblemError, QString("Texture %1 is not found").arg(i), QString("Texture %1 is in no folder.").arg(i));
	notes << SNote(ProblemWarning, "A warning");
	for (int i = 1; i <= CNoteList::MaxInformation + 1; ++i)
		notes << SNote(ProblemInformation, QString("Note %1").arg(i), QString("Note %1 in full.").arg(i));
	list.setNotes(notes);
	ASSERT_EQ(QStringList() << "Texture 1 is not found" << "Texture 2 is not found" << "Texture 3 is not found" << "3 more errors" << "A warning" << "3 notes", list.lines());
	EXPECT_EQ("Texture 4 is in no folder.\n\nTexture 5 is in no folder.\n\nTexture 6 is in no folder.", list.lineToolTip(3).toStdString());
	EXPECT_EQ("Note 1 in full.\n\nNote 2 in full.\n\nNote 3 in full.", list.lineToolTip(5).toStdString());
	EXPECT_TRUE(list.hasDetails());
	for (const SNote &note : notes)
		EXPECT_TRUE(list.detailsBox()->toPlainText().contains(note.full())) << note.full().toStdString();
	// as many as there are lines: each on its own
	notes.erase(notes.begin(), notes.begin() + 2);
	notes.removeLast();
	list.setNotes(notes);
	EXPECT_EQ(CNoteList::MaxLines + 1 + CNoteList::MaxInformation, list.lines().size()) << list.lines().join("\n").toStdString();
}

// A text of many lines, the receivers of a scene that all failed: its tooltip fits a screen and says how many lines are left, and
// Details, offered for that alone, has them all
TEST(CUTMtledNotes, aToolTipOfManyLinesEnds)
{
	CNoteList list("notes");
	QStringList receivers;
	for (int i = 1; i <= 300; ++i)
		receivers << QString("node_%1: out of memory").arg(i);
	list.setNotes(QVector<SNote>() << SNote(ProblemInformation, "A list", receivers.join('\n')));
	const QString tip = list.lineToolTip(0);
	EXPECT_LE(tip.count('\n'), 30);
	EXPECT_TRUE(tip.startsWith("node_1: out of memory\n"));
	EXPECT_TRUE(tip.contains("more lines")) << tip.right(80).toStdString();
	EXPECT_TRUE(list.hasDetails());
	EXPECT_TRUE(list.detailsBox()->toPlainText().endsWith("node_300: out of memory"));
	EXPECT_EQ(list.fullText(), receivers.join('\n'));
}

// The width of a panel does not depend on what its notes say: a line is cut at the width there is
TEST(CUTMtledNotes, theNotesAskForNoWidth)
{
	CNoteList list("notes");
	list.setNotes(QVector<SNote>() << SNote(ProblemWarning, "Short", "More."));
	const int width = list.minimumSizeHint().width();
	list.setNotes(QVector<SNote>() << SNote(ProblemWarning, QString("a name of any length ").repeated(12), "More."));
	EXPECT_EQ(width, list.minimumSizeHint().width());
	list.resize(200, 40);
	list.show();
	processEvents();
	EXPECT_TRUE(list.lineLabel(0)->isElided());
	EXPECT_LE(list.lineLabel(0)->mapTo(&list, QPoint(list.lineLabel(0)->width(), 0)).x(), 200);
}

// A calculation that counts: the lines of the same levels are the same widgets with new texts, under the pointer
TEST(CUTMtledNotes, linesThatCountStay)
{
	CNoteList list("notes");
	list.setNotes(QVector<SNote>() << SNote(ProblemInformation, "Calculating receiver 1 of 4"));
	const QWidget *line = list.lineLabel(0);
	list.setNotes(QVector<SNote>() << SNote(ProblemInformation, "Calculating receiver 2 of 4"));
	EXPECT_EQ(line, list.lineLabel(0));
	EXPECT_EQ("Calculating receiver 2 of 4", list.lineLabel(0)->text().toStdString());
}

// The line of a read-only reason: what is wrong, the file by its name; the reason in full, with the remedy, behind it
TEST(CUTMtledNotes, aReadOnlyReasonInAFewWords)
{
	const struct
	{
		const char *Reason;
		const char *Line;
	} cases[] = {
		{ "'R:/graphics/stuff/chutea.max' is read-only on disk (not checked out?): it is opened read-only. Make it writable.", "'chutea.max' is read-only on disk" },
		{ "The model is loading.", "Read-only: the model is loading" },
		{ "'Wood' is held by '3ds Max's' slot: change it there.", "Read-only: 'Wood' is held by '3ds Max's' slot" },
		{ "FBX files keep nothing", "Read-only: FBX files keep nothing" },
	};
	for (const auto &c : cases)
	{
		const SNote note = readOnlyNote(QString::fromUtf8(c.Reason));
		EXPECT_EQ(ProblemWarning, note.Level);
		EXPECT_EQ(c.Line, note.line().toStdString());
		EXPECT_EQ(c.Reason, note.full().toStdString());
	}
}

// A long tooltip is shown on lines that can be read, whatever shows it (a widget, a menu, a tab): the tooltip that was set stays
// the plain text. A short one, and one with a format of its own, are Qt's
TEST(CUTMtledNotes, longToolTipsAreShownWrapped)
{
	CToolTipWrapper::install();
	CToolTipWrapper::install();
	EXPECT_EQ(1, qApp->findChildren<CToolTipWrapper *>().size());
	const QString sentence = QString("A sentence of a tooltip that says what the control does. ").repeated(4).trimmed();
	const QString formatted = "<b>" + sentence + "</b>";
	EXPECT_EQ("Short", wrappedToolTip("Short").toStdString());
	EXPECT_EQ("One\nTwo", wrappedToolTip("One\nTwo").toStdString());
	EXPECT_EQ(formatted, wrappedToolTip(formatted));
	EXPECT_TRUE(Qt::mightBeRichText(wrappedToolTip("a < b, " + sentence)));
	EXPECT_TRUE(wrappedToolTip("a < b, " + sentence).contains("a &lt; b")) << wrappedToolTip("a < b, " + sentence).toStdString();

	QWidget window;
	QVBoxLayout *layout = new QVBoxLayout(&window);
	QLabel *label = new QLabel("label", &window);
	label->setToolTip(sentence);
	QTabBar *tabs = new QTabBar(&window);
	tabs->addTab("Tab");
	tabs->setTabToolTip(0, sentence);
	layout->addWidget(label);
	layout->addWidget(tabs);
	window.show();
	processEvents();
	EXPECT_EQ(wrappedToolTip(sentence), toolTipAt(label, QPoint(3, 3)));
	EXPECT_EQ(sentence, label->toolTip());
	EXPECT_EQ(wrappedToolTip(sentence), toolTipAt(tabs, tabs->tabRect(0).center()));
	label->setToolTip("Short");
	EXPECT_EQ("Short", toolTipAt(label, QPoint(3, 3)).toStdString());
	QMenu menu;
	menu.addAction("Entry")->setToolTip(sentence);
	menu.setToolTipsVisible(true);
	menu.popup(QPoint(10, 10));
	processEvents();
	EXPECT_EQ(wrappedToolTip(sentence), toolTipAt(&menu, menu.actionGeometry(menu.actions()[0]).center()));
	menu.close();
	QToolTip::hideText();
}
