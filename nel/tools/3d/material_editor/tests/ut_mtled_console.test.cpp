/**
 * \file ut_mtled_console.test.cpp
 * \brief The tools' console (shared_widgets: NLQT::CCommandLogDisplayer), which the editor's Console tab is: the colours of its
 * lines after the palette as servdash's console derives them, again after a theme change; the bound on its lines; what a line
 * says by default and with the editor's properties, switched for every line kept; lines of another thread taken in one go;
 * a command entered, its output, the history and the completion of the command line.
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

#include <QApplication>
#include <QDir>
#include <QTextBlockFormat>
#include <QKeyEvent>
#include <QLineEdit>
#include <QScrollBar>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextEdit>

#include "shared_widgets/command_log.h"
#include "shared_widgets/common.h"

#include <nel/misc/debug.h>

#include <gtest/gtest.h>

#include <thread>

namespace {

QPalette lightPalette()
{
	QPalette palette(QColor(239, 239, 239));
	palette.setColor(QPalette::Base, Qt::white);
	palette.setColor(QPalette::Text, Qt::black);
	return palette;
}

/// The panoply preview's palette (NLQT::postApplication)
QPalette darkPalette()
{
	QPalette palette(QColor(64, 64, 64));
	palette.setColor(QPalette::Base, QColor(48, 48, 48));
	palette.setColor(QPalette::Text, Qt::white);
	return palette;
}

/// The colour the view gives the message of its line that holds a text (its last fragment); invalid when none
QColor shownColour(NLQT::CCommandLog &log, const QString &text, QColor *stamp = nullptr)
{
	QApplication::processEvents();
	QApplication::processEvents();
	for (QTextBlock block = log.output()->document()->begin(); block.isValid(); block = block.next())
	{
		if (!block.text().contains(text))
			continue;
		QColor last;
		bool first = true;
		for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it)
		{
			const QColor colour = it.fragment().charFormat().foreground().color();
			if (first && stamp)
				*stamp = colour;
			first = false;
			last = colour;
		}
		return last;
	}
	return QColor();
}

void enter(QLineEdit *edit, const QString &text)
{
	edit->setText(text);
	QKeyEvent press(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
	QApplication::sendEvent(edit, &press);
}

void key(QLineEdit *edit, Qt::Key k)
{
	QKeyEvent press(QEvent::KeyPress, k, Qt::NoModifier);
	QApplication::sendEvent(edit, &press);
}

QString reviewConsoleDir()
{
	const QString dir = QString::fromUtf8(MTLED_REVIEW_APP_OUTPUT) + "/console";
	QDir().mkpath(dir);
	return dir;
}

} // namespace

/// The defaults keep what the panoply preview's console did: the source of each line as CWindowDisplayer says it, no time,
/// the widget's font; the lines are bounded at servdash's 5000
TEST(CUTMtledConsole, theDefaultsKeepThePanoplyPreviewsLines)
{
	NLQT::CCommandLogDisplayer log(nullptr);
	EXPECT_EQ(log.maximumLines(), 5000);
	EXPECT_FALSE(log.showTime());
	EXPECT_TRUE(log.showSource());
	EXPECT_FALSE(log.fixedFont());
	EXPECT_EQ(log.output()->objectName(), QString("commandLogOutput"));
	EXPECT_EQ(log.commandInput()->objectName(), QString("commandLogInput"));
	EXPECT_EQ(log.output()->focusPolicy(), Qt::NoFocus);
	EXPECT_TRUE(log.lineWrap());
	EXPECT_EQ(log.output()->lineWrapMode(), QTextEdit::WidgetWidth);
	EXPECT_TRUE(log.hangingIndent());
	EXPECT_TRUE(log.commandInput()->completion());
	EXPECT_EQ(log.commandInput()->placeholderText(), QString("command"));
	nlinfo("A line of the console test with its source");
	QApplication::processEvents();
	ASSERT_FALSE(log.lines().empty());
	const NLQT::CCommandLog::SLine &line = log.lines().back();
	EXPECT_TRUE(line.WithSource.startsWith("INF ")) << line.WithSource.toStdString();
	EXPECT_TRUE(line.WithSource.contains("ut_mtled_console.test.cpp")) << line.WithSource.toStdString();
	EXPECT_TRUE(line.WithSource.endsWith(": A line of the console test with its source")) << line.WithSource.toStdString();
	EXPECT_EQ(line.Plain, QString("INF A line of the console test with its source"));
	EXPECT_EQ(line.Time.size(), 8);
	// shown with where it was logged, without its time, the rest of a wrapped line four characters in
	const QTextBlock shown = log.output()->document()->lastBlock();
	EXPECT_EQ(shown.text(), line.WithSource);
	EXPECT_GT(shown.blockFormat().leftMargin(), 0.0);
	EXPECT_LT(shown.blockFormat().textIndent(), 0.0);
}

/// The colours of the lines follow the palette as servdash's console derives them: NeL's console colours on a light palette,
/// the dark ones brightened on a dark palette; again after a theme change, the time in the dim colour
TEST(CUTMtledConsole, theColoursFollowThePaletteAsServdashsConsole)
{
	// the function, for each type
	const QPalette light = lightPalette();
	const QPalette dark = darkPalette();
	EXPECT_EQ(NLQT::logTypeColor(NLMISC::CLog::LOG_ERROR, light), QColor(0xFF, 0x00, 0x00));
	EXPECT_EQ(NLQT::logTypeColor(NLMISC::CLog::LOG_ASSERT, light), QColor(0xFF, 0x00, 0x00));
	EXPECT_EQ(NLQT::logTypeColor(NLMISC::CLog::NL_LOG_WARNING, light), QColor(0x80, 0x00, 0x00));
	EXPECT_EQ(NLQT::logTypeColor(NLMISC::CLog::NL_LOG_DEBUG, light), QColor(0x80, 0x80, 0x80));
	EXPECT_EQ(NLQT::logTypeColor(NLMISC::CLog::NL_LOG_INFO, light), QColor(Qt::black));
	EXPECT_EQ(NLQT::logTypeColor(NLMISC::CLog::LOG_NO, light), QColor(Qt::black));
	EXPECT_EQ(NLQT::logTypeColor(NLMISC::CLog::LOG_STAT, light), QColor(Qt::black));
	// on a dark palette a dark red sinks: brightened to the lightness 160, its hue kept; red and grey are light enough
	const QColor warning = NLQT::logTypeColor(NLMISC::CLog::NL_LOG_WARNING, dark);
	EXPECT_EQ(warning, QColor::fromHsl(0, 255, 160).toRgb());
	EXPECT_EQ(warning.hslHue(), 0);
	EXPECT_EQ(NLQT::logTypeColor(NLMISC::CLog::LOG_ERROR, dark), QColor(0xFF, 0x00, 0x00));
	EXPECT_EQ(NLQT::logTypeColor(NLMISC::CLog::NL_LOG_DEBUG, dark), QColor(0x80, 0x80, 0x80));
	EXPECT_EQ(NLQT::logTypeColor(NLMISC::CLog::NL_LOG_INFO, dark), QColor(Qt::white));
	// the dim colour halfway between the text and the background
	EXPECT_EQ(NLQT::logDimColor(light), QColor(127, 127, 127));
	EXPECT_EQ(NLQT::logDimColor(dark), QColor(151, 151, 151));

	// the widget's lines, light then dark (a console that is not shown takes the palette when it is)
	NLQT::CCommandLogDisplayer log(nullptr);
	log.resize(500, 200);
	log.show();
	log.setPalette(light);
	log.setShowTime(true);
	nlwarning("A warning of the console test");
	nldebug("A debug line of the console test");
	nlinfo("An information of the console test");
	QColor stamp;
	EXPECT_EQ(shownColour(log, "A warning of the console test", &stamp), QColor(0x80, 0x00, 0x00));
	EXPECT_EQ(stamp, NLQT::logDimColor(light));
	EXPECT_EQ(shownColour(log, "A debug line of the console test"), QColor(0x80, 0x80, 0x80));
	EXPECT_EQ(shownColour(log, "An information of the console test"), QColor(Qt::black));
	EXPECT_TRUE(log.output()->toPlainText().contains("] WRN ")) << "the time before the level";
	log.setPalette(dark);
	QApplication::processEvents();
	EXPECT_EQ(shownColour(log, "A warning of the console test", &stamp), warning);
	EXPECT_EQ(stamp, NLQT::logDimColor(dark));
	EXPECT_EQ(shownColour(log, "An information of the console test"), QColor(Qt::white));
	// a colour set by a palette of the application, as a theme change does
	log.setPalette(QPalette());
	const QPalette before = QApplication::palette();
	QApplication::setPalette(light);
	QApplication::processEvents();
	EXPECT_EQ(shownColour(log, "A warning of the console test"), QColor(0x80, 0x00, 0x00));
	QApplication::setPalette(before);
	QApplication::processEvents();
	// not shown: the palette taken when it is
	log.hide();
	log.setPalette(dark);
	QApplication::processEvents();
	log.show();
	EXPECT_EQ(shownColour(log, "A warning of the console test"), warning);
	log.hide();
}

/// The lines past the bound go, from the view as from the list
TEST(CUTMtledConsole, theLinesAreBounded)
{
	NLQT::CCommandLogDisplayer log(nullptr);
	log.setShowSource(false);
	log.setMaximumLines(10);
	for (int i = 1; i <= 25; ++i)
		nlinfo("Bounded line %d of the console test", i);
	QApplication::processEvents();
	ASSERT_EQ(log.lines().size(), 10u);
	EXPECT_EQ(log.lines().front().Plain, QString("INF Bounded line 16 of the console test"));
	EXPECT_EQ(log.lines().back().Plain, QString("INF Bounded line 25 of the console test"));
	EXPECT_EQ(log.output()->document()->blockCount(), 10);
	EXPECT_TRUE(log.output()->document()->firstBlock().text().contains("Bounded line 16"));
	log.setMaximumLines(4);
	EXPECT_EQ(log.lines().size(), 4u);
	EXPECT_EQ(log.lines().front().Plain, QString("INF Bounded line 22 of the console test"));
}

/// The lines of another thread wait until the widget takes them, all at once and in their order, at its next event; a line of
/// the widget's thread comes after those that wait
TEST(CUTMtledConsole, theLinesOfAnotherThreadComeInOneGo)
{
	NLQT::CCommandLogDisplayer log(nullptr);
	log.setShowSource(false);
	std::thread worker([]() {
		for (int i = 1; i <= 300; ++i)
			nlinfo("Burst line %d of the console test", i);
	});
	worker.join();
	size_t burst = 0;
	for (const NLQT::CCommandLog::SLine &line : log.lines())
		burst += line.Plain.contains("Burst line") ? 1 : 0;
	EXPECT_EQ(burst, 0u) << "taken before the widget's next event";
	nlinfo("A line of the widget's thread after the burst");
	ASSERT_GE(log.lines().size(), 301u);
	EXPECT_EQ(log.lines()[log.lines().size() - 2].Plain, QString("INF Burst line 300 of the console test"));
	EXPECT_EQ(log.lines().back().Plain, QString("INF A line of the widget's thread after the burst"));
	int next = 1;
	for (const NLQT::CCommandLog::SLine &line : log.lines())
		if (line.Plain == QString("INF Burst line %1 of the console test").arg(next))
			++next;
	EXPECT_EQ(next, 301) << "the lines of the burst in their order";
	// and by themselves at the next event
	std::thread second([]() { nlinfo("A line of another thread alone"); });
	second.join();
	QApplication::processEvents();
	EXPECT_EQ(log.lines().back().Plain, QString("INF A line of another thread alone"));
}

/// The switches of what a line says apply to every line kept, as the menu of the log switches them
TEST(CUTMtledConsole, theSwitchesApplyToEveryLineKept)
{
	NLQT::CCommandLogDisplayer log(nullptr);
	log.resize(500, 200);
	log.show();
	nlinfo("A line of the console test for its switches");
	QApplication::processEvents();
	const NLQT::CCommandLog::SLine line = log.lines().back();
	EXPECT_EQ(log.output()->document()->lastBlock().text(), line.WithSource);
	log.setShowSource(false);
	EXPECT_EQ(log.output()->document()->lastBlock().text(), line.Plain);
	log.setShowTime(true);
	EXPECT_EQ(log.output()->document()->lastBlock().text(), "[" + line.Time + "] " + line.Plain);
	log.setHangingIndent(false);
	EXPECT_EQ(log.output()->document()->lastBlock().blockFormat().leftMargin(), 0.0);
	log.setLineWrap(false);
	EXPECT_EQ(log.output()->lineWrapMode(), QTextEdit::NoWrap);
	log.clear();
	EXPECT_TRUE(log.lines().empty());
	EXPECT_TRUE(log.output()->document()->isEmpty());
	log.hide();
}

/// The view shows its end when it is first shown and as lines come; scrolled up, it stays where it is
TEST(CUTMtledConsole, theViewKeepsItsEndWhileItIsThere)
{
	NLQT::CCommandLogDisplayer log(nullptr);
	log.setShowSource(false);
	log.resize(500, 160);
	for (int i = 1; i <= 120; ++i)
		nlinfo("Line %d before the console is shown", i);
	log.show();
	QApplication::processEvents();
	QScrollBar *bar = log.output()->verticalScrollBar();
	EXPECT_GT(bar->maximum(), 0);
	EXPECT_EQ(bar->value(), bar->maximum()) << "a view shown for the first time shows its end";
	nlinfo("A line once shown");
	QApplication::processEvents();
	EXPECT_EQ(bar->value(), bar->maximum());
	bar->setValue(0);
	nlinfo("A line while scrolled up");
	QApplication::processEvents();
	EXPECT_EQ(bar->value(), 0);
	log.hide();
}

/// A command entered runs as a command of the process: the line after "> " and its output in the view; Up and Down go
/// through the commands entered, the line being typed coming back after the last
TEST(CUTMtledConsole, aCommandEnteredRunsAndItsOutputIsShown)
{
	NLQT::CCommandLogDisplayer log(nullptr);
	log.setShowSource(false);
	enter(log.commandInput(), "toUpper console line");
	QApplication::processEvents();
	EXPECT_TRUE(log.commandInput()->text().isEmpty());
	bool echoed = false, output = false;
	for (const NLQT::CCommandLog::SLine &line : log.lines())
	{
		echoed = echoed || line.Plain == "> toUpper console line";
		output = output || line.Plain.contains("CONSOLE LINE");
	}
	EXPECT_TRUE(echoed);
	EXPECT_TRUE(output);
	enter(log.commandInput(), "stohr 3725");
	enter(log.commandInput(), "stohr 3725");
	ASSERT_EQ(log.history().size(), 2) << "the same command twice in a row is kept once";
	log.commandInput()->setText("being typed");
	key(log.commandInput(), Qt::Key_Up);
	EXPECT_EQ(log.commandInput()->text(), QString("stohr 3725"));
	key(log.commandInput(), Qt::Key_Up);
	EXPECT_EQ(log.commandInput()->text(), QString("toUpper console line"));
	key(log.commandInput(), Qt::Key_Down);
	key(log.commandInput(), Qt::Key_Down);
	EXPECT_EQ(log.commandInput()->text(), QString("being typed"));
	// an unknown command says so
	enter(log.commandInput(), "noSuchCommandOfTheConsole");
	QApplication::processEvents();
	EXPECT_TRUE(log.output()->toPlainText().contains("noSuchCommandOfTheConsole")) << log.output()->toPlainText().toStdString();
}

/// The command line completes the names of the commands of the process, as servdash's: the names that fit, Tab taking the
/// current one, Shift+Tab going to the next; once a name is typed, its arguments and help
TEST(CUTMtledConsole, theCommandLineCompletesTheNamesOfTheCommands)
{
	NLQT::CCommandLogDisplayer log(nullptr);
	NLQT::CCommandLineEdit *line = log.commandInput();
	std::vector<NLQT::CCommandLineEdit::SCommand> candidates;
	int index = -1;
	bool naming = false;
	line->setText("toUpp");
	ASSERT_TRUE(line->suggestion(candidates, index, naming));
	EXPECT_TRUE(naming);
	ASSERT_EQ(candidates.size(), 2u);
	EXPECT_EQ(candidates[0].Name, "toUpper");
	EXPECT_EQ(candidates[1].Name, "toUpperAscii");
	EXPECT_EQ(index, 0);
	// Shift+Tab goes to the next, Tab takes it
	QKeyEvent backtab(QEvent::KeyPress, Qt::Key_Backtab, Qt::ShiftModifier);
	QApplication::sendEvent(line, &backtab);
	ASSERT_TRUE(line->suggestion(candidates, index, naming));
	EXPECT_EQ(index, 1);
	QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
	QApplication::sendEvent(line, &tab);
	EXPECT_EQ(line->text(), QString("toUpperAscii "));
	// a name typed: its arguments and its help
	ASSERT_TRUE(line->suggestion(candidates, index, naming));
	EXPECT_FALSE(naming);
	ASSERT_EQ(candidates.size(), 1u);
	EXPECT_EQ(candidates[0].Args, "<string>");
	// a letter case of its own fits too, after those of the case typed
	line->setText("TOUP");
	ASSERT_TRUE(line->suggestion(candidates, index, naming));
	EXPECT_EQ(candidates[0].Name, "toUpper");
	// nothing fits, or the completion is off: Tab is the focus key again
	line->setText("noSuchCommandStart");
	EXPECT_FALSE(line->suggestion(candidates, index, naming));
	line->setText("toUpp");
	line->setCompletion(false);
	EXPECT_FALSE(line->suggestion(candidates, index, naming));
	line->setCompletion(true);
	// the completion as the line draws it, for review
	log.resize(600, 160);
	log.show();
	line->setText("displayF");
	QApplication::processEvents();
	line->grab().save(reviewConsoleDir() + "/console_completion.png");
	log.hide();
}

/// The panoply preview's console as its window shows it: its own palette and style (NLQT::postApplication), the widget's
/// defaults, a few lines of each level and a command, for review
TEST(CUTMtledConsole, reviewPictureOfThePanoplyPreviewsConsole)
{
	const QPalette before = QApplication::palette();
	NLQT::postApplication();
	{
		NLQT::CCommandLogDisplayer log(nullptr);
		log.resize(760, 260);
		nldebug("A debug line, as the panoply preview logs while it starts");
		nlinfo("An information line");
		nlwarning("A warning line");
		enter(log.commandInput(), "help sleep");
		QApplication::processEvents();
		log.grab().save(reviewConsoleDir() + "/console_panoply_preview.png");
	}
	QApplication::setPalette(before);
	QApplication::processEvents();
}
