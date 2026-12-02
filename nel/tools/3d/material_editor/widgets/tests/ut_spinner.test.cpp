/**
 * \file ut_spinner.test.cpp
 * \brief Tests of CSpinner: steps, drags with modifiers, reset, Escape, typing, range, the order of the signals.
 * \author Jan Boon (Kaetemi)
 * \author Claude Sonnet 5.5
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

#include <QApplication>
#include <QElapsedTimer>
#include <QFocusEvent>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QWheelEvent>

#include "test_support.h"
#include "widgets/spinner.h"

using namespace NLMTLUI;
using namespace NLMTLTEST;

namespace {

void connectAll(CSpinner *spinner, CSignalLog *log)
{
	QObject::connect(spinner, &CSpinner::interactionStarted, log, &CSignalLog::started);
	QObject::connect(spinner, &CSpinner::valueChanging, log, &CSignalLog::changingDouble);
	QObject::connect(spinner, &CSpinner::interactionFinished, log, &CSignalLog::finished);
	QObject::connect(spinner, &CSpinner::valueEdited, log, &CSignalLog::editedDouble);
}

/// A spinner 80 x 16 as the rollouts have them, with its log connected
struct SFixture
{
	CSpinner Spinner;
	CSignalLog Log;

	SFixture()
	{
		Spinner.resize(80, 16);
		Spinner.setRange(0, 100);
		Spinner.setSingleStep(1);
		Spinner.setValue(10);
		connectAll(&Spinner, &Log);
	}

	QPoint upArrow() const { return Spinner.upArrowRect().center(); }
	QPoint downArrow() const { return Spinner.downArrowRect().center(); }
};

/// Runs the event loop for a while: the pause that ends a burst
void waitMs(int milliseconds)
{
	QElapsedTimer timer;
	timer.start();
	while (timer.elapsed() < milliseconds)
		QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
}

} // namespace

TEST(CUTMtlSpinner, rangeLimitsTheValueWithoutSignals)
{
	SFixture f;
	f.Spinner.setValue(150);
	EXPECT_EQ(100.0, f.Spinner.value());
	f.Spinner.setValue(-5);
	EXPECT_EQ(0.0, f.Spinner.value());
	f.Spinner.setRange(20, 30);
	EXPECT_EQ(20.0, f.Spinner.value()) << "a new range limits the current value";
	f.Spinner.setRange(40, 10);
	EXPECT_EQ(10.0, f.Spinner.minimum()) << "a reversed range is turned around";
	EXPECT_EQ(40.0, f.Spinner.maximum());
	EXPECT_TRUE(f.Log.lines.isEmpty()) << qPrintable(f.Log.joined());
}

TEST(CUTMtlSpinner, integerKindShowsWholeNumbers)
{
	CSpinner spinner;
	spinner.setKind(CSpinner::Integer);
	spinner.setRange(0, 255);
	spinner.setValue(3.7);
	EXPECT_EQ(4.0, spinner.value());
	EXPECT_EQ(4, spinner.intValue());
	EXPECT_EQ(QStringLiteral("4"), spinner.lineEdit()->text());
	EXPECT_EQ(0, spinner.decimals());
}

TEST(CUTMtlSpinner, floatKindShowsItsDecimals)
{
	CSpinner spinner;
	spinner.setRange(-10, 10);
	spinner.setDecimals(3);
	spinner.setValue(0.01);
	EXPECT_EQ(QStringLiteral("0.010"), spinner.lineEdit()->text());
	spinner.setDecimals(1);
	EXPECT_EQ(QStringLiteral("0.0"), spinner.lineEdit()->text());
	spinner.setValue(-2.25);
	EXPECT_EQ(QStringLiteral("-2.3"), spinner.lineEdit()->text()) << "the field rounds, the value is kept";
	EXPECT_EQ(-2.25, spinner.value());
}

TEST(CUTMtlSpinner, clickOnTheUpArrowStepsOnceAsOneGesture)
{
	SFixture f;
	mousePress(&f.Spinner, f.upArrow());
	mouseRelease(&f.Spinner, f.upArrow());
	EXPECT_EQ(11.0, f.Spinner.value());
	EXPECT_EQ(QStringLiteral("start changing(11) finish(true)"), f.Log.joined());
}

TEST(CUTMtlSpinner, clickOnTheDownArrowStepsDown)
{
	SFixture f;
	mousePress(&f.Spinner, f.downArrow());
	mouseRelease(&f.Spinner, f.downArrow());
	EXPECT_EQ(9.0, f.Spinner.value());
	EXPECT_EQ(QStringLiteral("start changing(9) finish(true)"), f.Log.joined());
}

TEST(CUTMtlSpinner, clickAtTheLimitChangesNothingButStillBracketsTheGesture)
{
	SFixture f;
	f.Spinner.setValue(100);
	mousePress(&f.Spinner, f.upArrow());
	mouseRelease(&f.Spinner, f.upArrow());
	EXPECT_EQ(100.0, f.Spinner.value());
	EXPECT_EQ(QStringLiteral("start finish(true)"), f.Log.joined());
}

TEST(CUTMtlSpinner, stepIsTheScaleOfTheScriptSpinner)
{
	SFixture f;
	f.Spinner.setRange(-10, 10);
	f.Spinner.setDecimals(3);
	f.Spinner.setSingleStep(0.001);
	f.Spinner.setValue(0.01);
	mousePress(&f.Spinner, f.upArrow());
	mouseRelease(&f.Spinner, f.upArrow());
	EXPECT_DOUBLE_EQ(0.011, f.Spinner.value());
	EXPECT_EQ(QStringLiteral("0.011"), f.Spinner.lineEdit()->text());
}

TEST(CUTMtlSpinner, modifiersMakeTheStepFinerOnAClick)
{
	SFixture f;
	f.Spinner.setValue(10);
	mousePress(&f.Spinner, f.upArrow(), Qt::LeftButton, Qt::ControlModifier);
	mouseRelease(&f.Spinner, f.upArrow(), Qt::LeftButton, Qt::ControlModifier);
	EXPECT_DOUBLE_EQ(10.1, f.Spinner.value()) << "Ctrl: a tenth of the step";

	f.Spinner.setValue(10);
	mousePress(&f.Spinner, f.upArrow(), Qt::LeftButton, Qt::AltModifier);
	mouseRelease(&f.Spinner, f.upArrow(), Qt::LeftButton, Qt::AltModifier);
	EXPECT_DOUBLE_EQ(10.01, f.Spinner.value()) << "Alt: a hundredth of the step";
}

TEST(CUTMtlSpinner, anIntegerSpinnerNeverStepsByLessThanOne)
{
	SFixture f;
	f.Spinner.setKind(CSpinner::Integer);
	f.Spinner.setValue(10);
	mousePress(&f.Spinner, f.upArrow(), Qt::LeftButton, Qt::ControlModifier);
	mouseRelease(&f.Spinner, f.upArrow(), Qt::LeftButton, Qt::ControlModifier);
	EXPECT_EQ(11.0, f.Spinner.value());
}

TEST(CUTMtlSpinner, holdingAnArrowRepeats)
{
	SFixture f;
	f.Spinner.setRepeatTiming(5, 5);
	mousePress(&f.Spinner, f.upArrow());
	QElapsedTimer timer;
	timer.start();
	while (timer.elapsed() < 150)
		QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
	EXPECT_GT(f.Spinner.value(), 13.0) << "the step repeats while the button is held";
	EXPECT_TRUE(f.Spinner.isInteracting());
	mouseRelease(&f.Spinner, f.upArrow());
	EXPECT_FALSE(f.Spinner.isInteracting());
	const double held = f.Spinner.value();

	timer.restart();
	while (timer.elapsed() < 60)
		QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
	EXPECT_EQ(held, f.Spinner.value()) << "no more steps after the release";
	EXPECT_TRUE(f.Log.lines.first() == QStringLiteral("start"));
	EXPECT_TRUE(f.Log.lines.last() == QStringLiteral("finish(true)"));
	EXPECT_EQ(1, f.Log.lines.count(QStringLiteral("start")));
	EXPECT_EQ(1, f.Log.lines.count(QStringLiteral("finish(true)")));
}

TEST(CUTMtlSpinner, aShortHoldDoesNotRepeat)
{
	SFixture f;
	f.Spinner.setRepeatTiming(5000, 5);
	mousePress(&f.Spinner, f.upArrow());
	QElapsedTimer timer;
	timer.start();
	while (timer.elapsed() < 50)
		QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
	mouseRelease(&f.Spinner, f.upArrow());
	EXPECT_EQ(11.0, f.Spinner.value());
}

TEST(CUTMtlSpinner, draggingChangesTheValueContinuously)
{
	SFixture f;
	const QPoint start = f.upArrow();
	mousePress(&f.Spinner, start);
	mouseMove(&f.Spinner, start + QPoint(0, -5));
	EXPECT_EQ(16.0, f.Spinner.value()) << "the press stepped to 11, five pixels up are five more steps";
	mouseMove(&f.Spinner, start + QPoint(0, -10));
	EXPECT_EQ(21.0, f.Spinner.value());
	mouseMove(&f.Spinner, start + QPoint(0, 3));
	EXPECT_EQ(8.0, f.Spinner.value()) << "three pixels below the press are three steps below the stepped value";
	mouseRelease(&f.Spinner, start + QPoint(0, 3));
	EXPECT_EQ(QStringLiteral("start changing(11) changing(16) changing(21) changing(8) finish(true)"), f.Log.joined());
	EXPECT_FALSE(f.Spinner.isInteracting());
}

TEST(CUTMtlSpinner, dragIsLimitedToTheRange)
{
	SFixture f;
	const QPoint start = f.upArrow();
	mousePress(&f.Spinner, start);
	mouseMove(&f.Spinner, start + QPoint(0, -500));
	EXPECT_EQ(100.0, f.Spinner.value());
	mouseMove(&f.Spinner, start + QPoint(0, 500));
	EXPECT_EQ(0.0, f.Spinner.value());
	mouseRelease(&f.Spinner, start);
}

TEST(CUTMtlSpinner, aDragThatMovesLessThanTheThresholdIsAHold)
{
	SFixture f;
	const QPoint start = f.upArrow();
	mousePress(&f.Spinner, start);
	mouseMove(&f.Spinner, start + QPoint(0, -1));
	EXPECT_EQ(11.0, f.Spinner.value()) << "one pixel is no drag";
	mouseRelease(&f.Spinner, start + QPoint(0, -1));
	EXPECT_EQ(QStringLiteral("start changing(11) finish(true)"), f.Log.joined());
}

TEST(CUTMtlSpinner, ctrlMakesADragFineAndAltFiner)
{
	SFixture f;
	f.Spinner.setRange(-100, 100);
	f.Spinner.setValue(10);
	QPoint start = f.upArrow();

	mousePress(&f.Spinner, start, Qt::LeftButton, Qt::ControlModifier);
	EXPECT_DOUBLE_EQ(10.1, f.Spinner.value());
	mouseMove(&f.Spinner, start + QPoint(0, -10), Qt::LeftButton, Qt::ControlModifier);
	EXPECT_DOUBLE_EQ(11.1, f.Spinner.value()) << "ten pixels with Ctrl are one step";
	mouseRelease(&f.Spinner, start, Qt::LeftButton, Qt::ControlModifier);

	f.Spinner.setValue(10);
	mousePress(&f.Spinner, start, Qt::LeftButton, Qt::AltModifier);
	mouseMove(&f.Spinner, start + QPoint(0, -10), Qt::LeftButton, Qt::AltModifier);
	EXPECT_DOUBLE_EQ(10.11, f.Spinner.value()) << "ten pixels with Alt are a tenth of a step";
	mouseRelease(&f.Spinner, start, Qt::LeftButton, Qt::AltModifier);
}

TEST(CUTMtlSpinner, changingTheModifierDuringADragDoesNotJump)
{
	SFixture f;
	f.Spinner.setRange(-100, 100);
	f.Spinner.setValue(10);
	const QPoint start = f.upArrow();

	mousePress(&f.Spinner, start);
	mouseMove(&f.Spinner, start + QPoint(0, -10));
	EXPECT_EQ(21.0, f.Spinner.value());
	// Ctrl is pressed: the pixels so far keep their value, the next ones are worth a tenth
	mouseMove(&f.Spinner, start + QPoint(0, -12), Qt::LeftButton, Qt::ControlModifier);
	EXPECT_EQ(21.0, f.Spinner.value());
	mouseMove(&f.Spinner, start + QPoint(0, -22), Qt::LeftButton, Qt::ControlModifier);
	EXPECT_DOUBLE_EQ(22.0, f.Spinner.value());
	// Ctrl released again
	mouseMove(&f.Spinner, start + QPoint(0, -23), Qt::LeftButton);
	EXPECT_DOUBLE_EQ(22.0, f.Spinner.value());
	mouseMove(&f.Spinner, start + QPoint(0, -25), Qt::LeftButton);
	EXPECT_DOUBLE_EQ(24.0, f.Spinner.value());
	mouseRelease(&f.Spinner, start);
}

TEST(CUTMtlSpinner, escapeDuringADragRestoresTheValueFromBeforeTheDrag)
{
	SFixture f;
	const QPoint start = f.upArrow();
	mousePress(&f.Spinner, start);
	mouseMove(&f.Spinner, start + QPoint(0, -10));
	EXPECT_EQ(21.0, f.Spinner.value());
	f.Log.clear();

	keyClick(&f.Spinner, Qt::Key_Escape);
	EXPECT_EQ(10.0, f.Spinner.value());
	EXPECT_EQ(QStringLiteral("changing(10) finish(false)"), f.Log.joined()) << "the live value goes back before the gesture is cancelled";
	EXPECT_FALSE(f.Spinner.isInteracting());

	// the rest of the mouse gesture does nothing
	f.Log.clear();
	mouseMove(&f.Spinner, start + QPoint(0, -20));
	mouseRelease(&f.Spinner, start + QPoint(0, -20));
	EXPECT_EQ(10.0, f.Spinner.value());
	EXPECT_TRUE(f.Log.lines.isEmpty()) << qPrintable(f.Log.joined());

	// and a new gesture works as usual
	mousePress(&f.Spinner, start);
	mouseRelease(&f.Spinner, start);
	EXPECT_EQ(11.0, f.Spinner.value());
}

TEST(CUTMtlSpinner, escapeInTheFieldDuringADragReachesTheSpinnerToo)
{
	SFixture f;
	const QPoint start = f.upArrow();
	mousePress(&f.Spinner, start);
	mouseMove(&f.Spinner, start + QPoint(0, -10));
	keyClick(f.Spinner.lineEdit(), Qt::Key_Escape);
	EXPECT_EQ(10.0, f.Spinner.value());
	EXPECT_EQ(QStringLiteral("start changing(11) changing(21) changing(10) finish(false)"), f.Log.joined());
}

TEST(CUTMtlSpinner, escapeWithoutAGestureDoesNothing)
{
	SFixture f;
	keyClick(&f.Spinner, Qt::Key_Escape);
	EXPECT_TRUE(f.Log.lines.isEmpty());
	EXPECT_EQ(10.0, f.Spinner.value());
}

TEST(CUTMtlSpinner, rightClickOnTheArrowsResetsToTheMinimum)
{
	SFixture f;
	f.Spinner.setRange(-5, 100);
	mousePress(&f.Spinner, f.upArrow(), Qt::RightButton);
	mouseRelease(&f.Spinner, f.upArrow(), Qt::RightButton);
	EXPECT_EQ(-5.0, f.Spinner.value());
	EXPECT_EQ(QStringLiteral("edited(-5)"), f.Log.joined()) << "a reset is one committed change, not a gesture";

	f.Log.clear();
	mousePress(&f.Spinner, f.downArrow(), Qt::RightButton);
	mouseRelease(&f.Spinner, f.downArrow(), Qt::RightButton);
	EXPECT_TRUE(f.Log.lines.isEmpty()) << "already at the minimum";
}

TEST(CUTMtlSpinner, rightClickInTheFieldDoesNotReset)
{
	SFixture f;
	// the field is a child widget; a press that reaches the spinner outside the arrows is ignored
	mousePress(&f.Spinner, QPoint(3, 8), Qt::RightButton);
	EXPECT_EQ(10.0, f.Spinner.value());
	EXPECT_TRUE(f.Log.lines.isEmpty());
}

TEST(CUTMtlSpinner, typedValueIsTakenAtEnter)
{
	SFixture f;
	QLineEdit *edit = f.Spinner.lineEdit();
	edit->selectAll();
	typeText(edit, QStringLiteral("42"));
	EXPECT_EQ(10.0, f.Spinner.value()) << "typing alone changes nothing";
	EXPECT_TRUE(f.Log.lines.isEmpty());
	keyClick(edit, Qt::Key_Return);
	EXPECT_EQ(42.0, f.Spinner.value());
	EXPECT_EQ(QStringLiteral("edited(42)"), f.Log.joined());
}

TEST(CUTMtlSpinner, typedValueIsTakenWhenTheFocusLeaves)
{
	SFixture f;
	QLineEdit *edit = f.Spinner.lineEdit();
	edit->selectAll();
	typeText(edit, QStringLiteral("7"));
	QFocusEvent out(QEvent::FocusOut, Qt::TabFocusReason);
	QApplication::sendEvent(edit, &out);
	EXPECT_EQ(7.0, f.Spinner.value());
	EXPECT_EQ(QStringLiteral("edited(7)"), f.Log.joined());
}

TEST(CUTMtlSpinner, typedValueIsLimitedToTheRange)
{
	SFixture f;
	f.Spinner.setKind(CSpinner::Integer);
	f.Spinner.setRange(0, 255);
	QLineEdit *edit = f.Spinner.lineEdit();
	edit->selectAll();
	typeText(edit, QStringLiteral("300"));
	keyClick(edit, Qt::Key_Return);
	EXPECT_EQ(255.0, f.Spinner.value());
	EXPECT_EQ(QStringLiteral("255"), edit->text());
	EXPECT_EQ(QStringLiteral("edited(255)"), f.Log.joined());
}

TEST(CUTMtlSpinner, aTextThatIsNoNumberIsReplacedByTheValue)
{
	SFixture f;
	QLineEdit *edit = f.Spinner.lineEdit();
	edit->selectAll();
	typeText(edit, QStringLiteral("-"));
	keyClick(edit, Qt::Key_Return);
	EXPECT_EQ(10.0, f.Spinner.value());
	EXPECT_EQ(f.Spinner.lineEdit()->text(), QStringLiteral("10.00"));
	EXPECT_TRUE(f.Log.lines.isEmpty());
}

TEST(CUTMtlSpinner, aTypedValueEqualToTheCurrentOneSignalsNothing)
{
	SFixture f;
	QLineEdit *edit = f.Spinner.lineEdit();
	edit->selectAll();
	typeText(edit, QStringLiteral("10"));
	keyClick(edit, Qt::Key_Return);
	EXPECT_TRUE(f.Log.lines.isEmpty());
}

TEST(CUTMtlSpinner, aMixedSpinnerTakesTheValueItStartsFromAsAnEdit)
{
	SFixture f;
	f.Spinner.setMixed(true);
	QLineEdit *edit = f.Spinner.lineEdit();
	EXPECT_TRUE(edit->text().isEmpty()) << "several values: no number is shown";
	EXPECT_EQ(10.0, f.Spinner.value());
	// a text that is no number leaves it as it was
	typeText(edit, QStringLiteral("-"));
	keyClick(edit, Qt::Key_Return);
	EXPECT_TRUE(f.Spinner.isMixed());
	EXPECT_TRUE(edit->text().isEmpty());
	EXPECT_TRUE(f.Log.lines.isEmpty()) << qPrintable(f.Log.joined());
	// the value it starts from (the first of the values), typed: an edit, and one value from then on
	typeText(edit, QStringLiteral("10"));
	keyClick(edit, Qt::Key_Return);
	EXPECT_EQ(QStringLiteral("edited(10)"), f.Log.joined());
	EXPECT_FALSE(f.Spinner.isMixed());
	EXPECT_EQ(QStringLiteral("10.00"), edit->text());
	// setValue ends it; a click on an arrow starts from the value and ends it
	f.Log.clear();
	f.Spinner.setMixed(true);
	f.Spinner.setValue(20);
	EXPECT_FALSE(f.Spinner.isMixed());
	f.Spinner.setMixed(true);
	mousePress(&f.Spinner, f.upArrow());
	mouseRelease(&f.Spinner, f.upArrow());
	EXPECT_EQ(21.0, f.Spinner.value());
	EXPECT_FALSE(f.Spinner.isMixed());
	EXPECT_EQ(QStringLiteral("start changing(21) finish(true)"), f.Log.joined());
	// a right click on the arrows sets the minimum, even when the value it starts from is the minimum
	f.Log.clear();
	f.Spinner.setValue(0);
	f.Spinner.setMixed(true);
	mousePress(&f.Spinner, f.upArrow(), Qt::RightButton);
	mouseRelease(&f.Spinner, f.upArrow(), Qt::RightButton);
	EXPECT_EQ(QStringLiteral("edited(0)"), f.Log.joined());
	EXPECT_FALSE(f.Spinner.isMixed());
}

TEST(CUTMtlSpinner, aCommaIsADecimalSeparator)
{
	SFixture f;
	f.Spinner.setRange(-10, 10);
	QLineEdit *edit = f.Spinner.lineEdit();
	edit->selectAll();
	typeText(edit, QStringLiteral("1,5"));
	keyClick(edit, Qt::Key_Return);
	EXPECT_DOUBLE_EQ(1.5, f.Spinner.value());
}

TEST(CUTMtlSpinner, escapeInTheFieldDropsTheTypedText)
{
	SFixture f;
	QLineEdit *edit = f.Spinner.lineEdit();
	edit->selectAll();
	typeText(edit, QStringLiteral("55"));
	keyClick(edit, Qt::Key_Escape);
	EXPECT_EQ(QStringLiteral("10.00"), edit->text());
	keyClick(edit, Qt::Key_Return);
	EXPECT_EQ(10.0, f.Spinner.value());
	EXPECT_TRUE(f.Log.lines.isEmpty());
}

TEST(CUTMtlSpinner, upAndDownInTheFieldStepAsOneBurst)
{
	SFixture f;
	f.Spinner.setBurstPause(40);
	QLineEdit *edit = f.Spinner.lineEdit();
	keyClick(edit, Qt::Key_Up);
	keyClick(edit, Qt::Key_Down);
	keyClick(edit, Qt::Key_Down);
	keyClick(edit, Qt::Key_PageUp);
	EXPECT_TRUE(f.Spinner.isInBurst());
	EXPECT_EQ(QStringLiteral("start changing(11) changing(10) changing(9) changing(19)"), f.Log.joined()) << "one gesture";
	// a pause ends it
	waitMs(120);
	EXPECT_FALSE(f.Spinner.isInBurst());
	EXPECT_EQ(QStringLiteral("start changing(11) changing(10) changing(9) changing(19) finish(true)"), f.Log.joined());
	f.Log.clear();
	keyClick(edit, Qt::Key_Up, Qt::ControlModifier);
	f.Spinner.finishBurst();
	EXPECT_EQ(QStringLiteral("start changing(19.1) finish(true)"), f.Log.joined());
}

TEST(CUTMtlSpinner, aStepWhileTypingTakesTheTypedValueFirst)
{
	SFixture f;
	QLineEdit *edit = f.Spinner.lineEdit();
	edit->selectAll();
	typeText(edit, QStringLiteral("50"));
	keyClick(edit, Qt::Key_Up);
	EXPECT_EQ(51.0, f.Spinner.value());
	EXPECT_EQ(QStringLiteral("edited(50) start changing(51)"), f.Log.joined());
	f.Spinner.finishBurst();
}

TEST(CUTMtlSpinner, aBurstEndsWithEnterTheArrowsAndEscapePutsItBack)
{
	SFixture f;
	f.Spinner.setBurstPause(100000);
	QLineEdit *edit = f.Spinner.lineEdit();
	// Enter ends it
	keyClick(edit, Qt::Key_Up);
	keyClick(edit, Qt::Key_Up);
	keyClick(edit, Qt::Key_Return);
	EXPECT_EQ(QStringLiteral("start changing(11) changing(12) finish(true)"), f.Log.joined());
	f.Log.clear();
	// a press on the arrows ends it before the click's own gesture
	keyClick(edit, Qt::Key_Down);
	mousePress(&f.Spinner, f.upArrow());
	mouseRelease(&f.Spinner, f.upArrow());
	EXPECT_EQ(QStringLiteral("start changing(11) finish(true) start changing(12) finish(true)"), f.Log.joined());
	f.Log.clear();
	// Escape puts the value from before the burst back
	keyClick(edit, Qt::Key_Up);
	keyClick(edit, Qt::Key_Up);
	keyClick(edit, Qt::Key_Escape);
	EXPECT_EQ(12.0, f.Spinner.value());
	EXPECT_EQ(QStringLiteral("start changing(13) changing(14) changing(12) finish(false)"), f.Log.joined());
	f.Log.clear();
	// the application ends it (another control is used), and a hidden spinner ends its own
	keyClick(edit, Qt::Key_Up);
	f.Spinner.finishBurst();
	keyClick(edit, Qt::Key_Up);
	f.Spinner.show();
	f.Spinner.hide();
	EXPECT_EQ(QStringLiteral("start changing(13) finish(true) start changing(14) finish(true)"), f.Log.joined());
	EXPECT_FALSE(f.Spinner.isInBurst());
	// a step at the limit starts and ends the bracket without a change
	f.Log.clear();
	f.Spinner.setValue(100);
	keyClick(edit, Qt::Key_Up);
	f.Spinner.finishBurst();
	EXPECT_EQ(QStringLiteral("start finish(true)"), f.Log.joined());
}

TEST(CUTMtlSpinner, wheelStepsOnlyWhileTheSpinnerHasTheFocus)
{
	QWidget window;
	QHBoxLayout *layout = new QHBoxLayout(&window);
	QLineEdit *first = new QLineEdit(&window); // takes the focus when the window opens
	layout->addWidget(first);
	CSpinner *spinner = new CSpinner(&window);
	spinner->setRange(0, 100);
	spinner->setValue(10);
	spinner->setFixedSize(80, 16);
	layout->addWidget(spinner);
	CSignalLog log;
	connectAll(spinner, &log);
	window.show();
	QCoreApplication::processEvents();

	sendWheel(spinner, QPoint(20, 8), 1);
	EXPECT_EQ(10.0, spinner->value()) << "without the focus the wheel belongs to the panel";
	EXPECT_TRUE(log.lines.isEmpty());

	window.activateWindow();
	spinner->lineEdit()->setFocus();
	QCoreApplication::processEvents();
	ASSERT_TRUE(spinner->hasFocus()) << "the offscreen window takes the focus";

	spinner->setBurstPause(40);
	sendWheel(spinner, QPoint(20, 8), 1);
	sendWheel(spinner, QPoint(20, 8), -1);
	sendWheel(spinner, QPoint(20, 8), -1);
	EXPECT_EQ(9.0, spinner->value());
	EXPECT_EQ(QStringLiteral("start changing(11) changing(10) changing(9)"), log.joined()) << "one gesture";
	waitMs(120);
	EXPECT_EQ(QStringLiteral("start changing(11) changing(10) changing(9) finish(true)"), log.joined()) << "ended by the pause";

	log.clear();
	sendWheel(spinner, QPoint(20, 8), 1, Qt::ControlModifier);
	EXPECT_DOUBLE_EQ(9.1, spinner->value());
	// the focus that leaves ends the burst
	first->setFocus();
	QCoreApplication::processEvents();
	EXPECT_EQ(QStringLiteral("start changing(9.1) finish(true)"), log.joined());
}

TEST(CUTMtlSpinner, wheelEventIsLeftAloneWithoutTheFocus)
{
	CSpinner spinner;
	spinner.resize(80, 16);
	QWheelEvent event(QPointF(20, 8), QPointF(20, 8), QPoint(), QPoint(0, 120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
	event.setAccepted(true);
	QApplication::sendEvent(&spinner, &event);
	EXPECT_FALSE(event.isAccepted()) << "ignored, so that the scroll area under it takes the event";
}

TEST(CUTMtlSpinner, aDisabledSpinnerDoesNothing)
{
	SFixture f;
	f.Spinner.setEnabled(false);
	mousePress(&f.Spinner, f.upArrow());
	mouseRelease(&f.Spinner, f.upArrow());
	EXPECT_EQ(10.0, f.Spinner.value());
	EXPECT_TRUE(f.Log.lines.isEmpty());
}

TEST(CUTMtlSpinner, aSecondPressDuringAGestureDoesNotStartANestedOne)
{
	SFixture f;
	mousePress(&f.Spinner, f.upArrow());
	mousePress(&f.Spinner, f.downArrow());
	mouseRelease(&f.Spinner, f.upArrow());
	EXPECT_EQ(1, f.Log.lines.count(QStringLiteral("start")));
	EXPECT_EQ(1, f.Log.lines.count(QStringLiteral("finish(true)")));
}

TEST(CUTMtlSpinner, programmaticSetValueNeverEmitsEditSignals)
{
	SFixture f;
	for (int i = 0; i < 20; ++i)
		f.Spinner.setValue(i * 5);
	EXPECT_TRUE(f.Log.lines.isEmpty());
}

TEST(CUTMtlSpinner, reviewImage)
{
	QWidget panel;
	panel.setFixedSize(300, 120);
	const struct
	{
		const char *Name;
		CSpinner::TKind Kind;
		double Value;
		int Decimals;
	} rows[] = {
		{ "Opacity", CSpinner::Integer, 100, 0 },
		{ "Glossiness", CSpinner::Integer, 10, 0 },
		{ "ZBias", CSpinner::Float, 0.0, 3 },
		{ "Fresnel", CSpinner::Float, 0.15, 2 },
	};
	int y = 8;
	for (const auto &row : rows)
	{
		CSpinner *spinner = new CSpinner(&panel);
		spinner->setKind(row.Kind);
		spinner->setRange(-10, 255);
		spinner->setDecimals(row.Decimals);
		spinner->setValue(row.Value);
		spinner->setGeometry(100, y, 70, 16);
		spinner->show();
		y += 24;
	}
	panel.show();
	QCoreApplication::processEvents();
	saveWidget(&panel, QStringLiteral("spinners"));
	EXPECT_FALSE(panel.grab().isNull());
}
